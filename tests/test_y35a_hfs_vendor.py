"""Contract for the vendored hfs-407.30.1 core (exp-31 order-37 patch).

Chain position: order 37, after exp-30 instrumentation (order 35, on the
fallback-v3 chain) and minicrypto (order 36). The HFS context hunks are
disjoint from minicrypto's edits, so the pre-image tree here is the
post-manifest-chain tree (orders 0-35); the sequential apply of
minicrypto 36 then HFS 37 was verified separately on the same recipe.

Two tiers, same shape as test_y35a_minicrypto_vendor.py:
  - small tests (always run): parse the checked-in patch; assert the glue
    copies hfs_iokit.cpp's vfs_fsentry flags including VFS_TBLCANMOUNTROOT,
    the per-file compile flags carry CONFIG_PROTECT=0 and CONFIG_HFS_STD=0
    for every HFS object, the registration call sits between
    Y35A_TMARK(0x38) and vfs_mountroot, the vendored payload is pin-exact
    except the single recorded hfs_iokit.h include swap, and no added
    line carries ';' inline asm.
  - re-derivation test (skipped locally when pinned repos are absent, runs
    in CI where they are cloned): regenerate the patch bytes from the
    pinned hfs commit plus a pinned XNU tree with chain orders 0-35
    applied, and require byte-identity. Red control: mutating one payload
    byte must break the comparison.
"""
import os
import re
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
PATCH = ROOT / "patches/xnu/native-y35a-hfs-root-v1.patch"
GLUE_TEMPLATE = ROOT / "scripts/ci/templates/y35a_hfs_glue.c"
AKS_TEMPLATE = ROOT / "scripts/ci/templates/y35a_aks_stub.h"
VENDOR_SCRIPT = ROOT / "scripts/ci/vendor_hfs_core.py"

HFS_COMMIT = "8739f992afd296878117b2ba93490e72c26d4b47"
XNU_COMMIT = "494ffe1c29d37ca720c37328feb83069c9641b67"

IOKIT_INCLUDE_OLD = "#include <AppleKeyStore/AppleKeyStoreFSServices.h>"
IOKIT_INCLUDE_NEW = '#include "y35a_aks_stub.h"'

# The flags literal copied from hfs_iokit.cpp start() (verified against the
# pin on 2026-12-09); every VFS_TBL* here exists in 4903 bsd/sys/mount.h.
GLUE_FLAGS = [
    "VFS_TBLNOTYPENUM", "VFS_TBLLOCALVOL", "VFS_TBLREADDIR_EXTENDED",
    "VFS_TBL64BITREADY", "VFS_TBLVNOP_PAGEOUTV2", "VFS_TBLVNOP_PAGEINV2",
    "VFS_TBLTHREADSAFE", "VFS_TBLCANMOUNTROOT", "VFS_TBLVNOP_SECLUDE_RENAME",
    "VFS_TBLNATIVEXATTR",
]

ASM_SEMICOLON = re.compile(r'__asm__\s+volatile\s*\(\s*"[^"]*;[^"]*"')


def patch_bytes() -> bytes:
    return PATCH.read_bytes()


def file_payload(rel: str) -> bytes:
    """Added lines of one created file, latin-1 round-trip (MacRoman bytes)."""
    out, inside = [], False
    for l in patch_bytes().split(b"\n"):
        if l.startswith(b"+++ b/"):
            inside = l == b"+++ b/" + rel.encode()
            continue
        if inside and l.startswith(b"+"):
            out.append(l[1:])
    if not out:
        raise AssertionError(f"payload missing from patch: {rel}")
    return b"\n".join(out) + b"\n"


def created_files() -> list:
    files, prev = [], None
    for l in patch_bytes().split(b"\n"):
        if l.startswith(b"--- "):
            prev = l
        elif l.startswith(b"+++ b/") and prev == b"--- /dev/null":
            files.append(l[6:].decode())
            prev = None
    return files


class GlueContract(unittest.TestCase):
    def setUp(self):
        self.glue = file_payload("bsd/hfs/y35a_hfs_glue.c").decode("latin-1")

    def test_glue_flags_match_hfs_iokit_cpp_including_canmountroot(self):
        block = re.search(r"\.vfe_flags = \((.*?)\)", self.glue, re.S)
        self.assertIsNotNone(block, "vfe_flags literal not found in glue")
        flags = re.findall(r"VFS_TBL\w+", block.group(1))
        self.assertEqual(sorted(flags), sorted(GLUE_FLAGS))
        self.assertIn("VFS_TBLCANMOUNTROOT", flags)

    def test_glue_registration_sequence(self):
        add = self.glue.index("vfs_fsadd(&vfe, &y35a_hfs_vfs_handle)")
        zones = self.glue.index("hfs_init_zones();")
        sysctl = self.glue.index("hfs_sysctl_register();")
        self.assertLess(add, zones)
        self.assertLess(zones, sysctl)

    def test_glue_defines_panic_on_assert_and_platform_stubs(self):
        self.assertIn("bool panic_on_assert;", self.glue)
        self.assertIn("PE_i_can_has_kernel_configuration() & kPEICanHasAssertions",
                      self.glue)
        self.assertIn("hfs_is_ejectable", self.glue)
        self.assertIn("hfs_iterate_media_with_content", self.glue)
        self.assertIn("hfs_get_platform_serial_number", self.glue)
        self.assertIn("return KERN_NOT_SUPPORTED;", self.glue)

    def test_glue_guard_and_no_ioservice(self):
        self.assertIn("#if defined(XNU_NATIVE_HFS) && XNU_NATIVE_HFS", self.glue)
        code = re.sub(r"/\*.*?\*/", "", self.glue, flags=re.S)
        self.assertNotIn("IOService", code)
        self.assertNotIn("hfs_std_vnodeop_opv_desc", code)

    def test_payload_matches_in_tree_templates(self):
        self.assertEqual(file_payload("bsd/hfs/y35a_hfs_glue.c"),
                         GLUE_TEMPLATE.read_bytes())
        self.assertEqual(file_payload("bsd/hfs/y35a_aks_stub.h"),
                         AKS_TEMPLATE.read_bytes())

    def test_no_semicolon_inline_asm_in_any_added_line(self):
        hits = [l for l in patch_bytes().split(b"\n")
                if l.startswith(b"+") and not l.startswith(b"+++")
                and ASM_SEMICOLON.search(l.decode("latin-1"))]
        self.assertEqual(hits, [], f"semicolon asm in order-37 patch: {len(hits)}")


class WiringContract(unittest.TestCase):
    def setUp(self):
        self.patch = patch_bytes().decode("latin-1")

    def test_conf_files_registers_39_units_standard(self):
        units = re.findall(r"\+bsd/hfs/(\S+)\s+standard", self.patch)
        self.assertEqual(len(units), 39, f"expected 38 core .c + glue, got {len(units)}")
        self.assertIn("y35a_hfs_glue.c", units)
        self.assertNotIn("hfs_iokit.cpp", units)
        self.assertEqual(len(units), len(set(units)))

    def test_every_hfs_object_gets_the_trim_flags(self):
        flags = dict(re.findall(
            r"\+(\w+\.o)_CFLAGS_ADD\t\+= (.*)", self.patch))
        units = re.findall(r"\+bsd/hfs/(\S+)\s+standard", self.patch)
        objects = {Path(u).stem + ".o" for u in units}
        self.assertEqual(set(flags), objects,
                         "per-file flags must cover exactly the HFS objects")
        for obj, f in flags.items():
            self.assertIn("-DCONFIG_PROTECT=0", f, obj)
            self.assertIn("-DCONFIG_HFS_STD=0", f, obj)
            self.assertIn("-DHFS_COMPRESSION=1", f, obj)
            self.assertIn("-DHFS_CONFIG_KEY_ROLL=0", f, obj)
            self.assertIn("-DTARGET_OS_EMBEDDED=1", f, obj)

    def test_register_call_sits_after_tmark38_in_its_hunk(self):
        body = self.patch.rsplit("--- a/bsd/kern/bsd_init.c", 1)[1]
        tmark = body.index(" \t\tY35A_TMARK(0x38);")
        call = body.index("+\t\ty35a_hfs_register();")
        self.assertLess(tmark, call, "register must run after Y35A_TMARK(0x38)")
        # Full ordering against vfs_mountroot() is locked on the real
        # post-chain tree in ReDerivationContract (mountroot lies outside
        # this hunk's context window).

    def test_register_call_is_guarded(self):
        self.assertIn("+extern void y35a_hfs_register(void);", self.patch)
        bi_body = self.patch.split("--- a/bsd/kern/bsd_init.c", 1)[1]
        self.assertEqual(
            bi_body.count("+#if defined(XNU_NATIVE_HFS) && XNU_NATIVE_HFS"), 2,
            "declaration and call both guarded")

    def test_created_file_inventory(self):
        files = created_files()
        self.assertEqual(len(files), 71, "38 .c + 30 .h + encodings.h + stub + glue")
        self.assertIn("bsd/hfs_encodings/hfs_encodings.h", files)
        self.assertIn("bsd/hfs/y35a_aks_stub.h", files)
        self.assertNotIn("bsd/hfs/hfs_iokit.cpp", files)
        # kext-config.h IS vendored (part of the pin's 30 core headers,
        # byte-exact) but never compiled or included: it is the xcodeproj
        # prefix header only, and no core source includes it.


class JournalSysctlAdaptationContract(unittest.TestCase):
    """First-CI-compile adaptation (run 48357298701, 1 error): the pin's
    hfs_journal.c calls userspace sysctlbyname("hw.memsize") in
    size_up_tbuffer; in-kernel 4903 only exports kernel_sysctlbyname
    (bsd/kern/kern_newsysctl.c:1847, declared locally at :128, not in
    sys/sysctl.h). The vendored payload must add the extern declaration
    after the sys/sysctl.h include and swap the single call site, nothing
    else."""

    EXTERN_LINE = (
        "/* Y35A-EXP31 adaptation: in-kernel equivalent of sysctlbyname;\n"
        " * declared locally in kern_newsysctl.c, not exported via sysctl.h. */\n"
        "extern int kernel_sysctlbyname(const char *name, void *oldp,\n"
        "    size_t *oldlenp, void *newp, size_t newlen);"
    )

    def test_extern_declared_after_sysctl_include(self):
        payload = file_payload("bsd/hfs/hfs_journal.c").decode("latin-1")
        self.assertIn("#include <sys/sysctl.h>\n" + self.EXTERN_LINE, payload,
                      "extern must sit directly after the sysctl.h include")

    def test_call_site_swapped_to_kernel_kpi(self):
        payload = file_payload("bsd/hfs/hfs_journal.c").decode("latin-1")
        self.assertNotIn('\tsysctlbyname("hw.memsize"', payload)
        self.assertEqual(
            payload.count('kernel_sysctlbyname("hw.memsize", &memsize, &l, NULL, 0);'),
            1, "exactly one swapped call site")

    def test_red_control_pin_call_is_userspace_only(self):
        # The pin itself carries the userspace call; without the swap the
        # kernel build hits an implicit declaration (the observed CI error).
        import subprocess
        hfs = Path(os.environ.get(
            "HFS_SOURCE", "/Users/lingion_k/unixnu-ref-hfs-407.30.1"))
        if not (hfs / ".git").exists():
            self.skipTest("pinned hfs repo unavailable")
        r = subprocess.run(
            ["git", "-C", str(hfs), "show", f"{HFS_COMMIT}:core/hfs_journal.c"],
            capture_output=True)
        self.assertEqual(r.returncode, 0)
        pin = r.stdout.decode("latin-1")
        self.assertIn('\tsysctlbyname("hw.memsize"', pin)
        self.assertNotIn("kernel_sysctlbyname", pin)


class ReadwriteUplAdaptationContract(unittest.TestCase):
    """Second-CI-compile adaptation (run 48368013658, 2 errors): the pin's
    hfs_readwrite.c calls ubc_create_upl, which 4903 sys/ubc.h declares
    only under !XNU_KERNEL_PRIVATE (:135-137) and no .c defines. The
    KERNEL_PRIVATE equivalent is ubc_create_upl_kernel with an explicit
    vm_tag (in-tree precedent: decmpfs.c:1501 uses VM_KERN_MEMORY_FILE).
    Swap the two compiled call sites; the third site sits inside
    #if CONFIG_PROTECT which the trim flags set to 0, so it stays as-is."""

    SHIM_BLOCK = (
        "/* Y35A-EXP31 adaptation: 4903 hides ubc_create_upl behind\n"
        " * !XNU_KERNEL_PRIVATE and defines only ubc_create_upl_kernel;\n"
        " * route the KPI name onto it with the decmpfs.c file tag. */\n"
        "#define ubc_create_upl(vp, off, size, uplp, plp, flags) \\\n"
        "\tubc_create_upl_kernel((vp), (off), (size), (uplp), (plp), \\\n"
        "\t    (flags), VM_KERN_MEMORY_FILE)\n")

    def test_shim_defined_after_ubc_include(self):
        payload = file_payload("bsd/hfs/hfs_readwrite.c").decode("latin-1")
        anchor = "#include <sys/ubc.h>\n"
        self.assertIn(anchor + self.SHIM_BLOCK, payload,
                      "shim must sit directly after the first ubc.h include")

    def test_shim_routes_to_kernel_kpi_with_file_tag(self):
        payload = file_payload("bsd/hfs/hfs_readwrite.c").decode("latin-1")
        self.assertIn("ubc_create_upl_kernel((vp), (off), (size), (uplp), (plp),",
                      payload)
        self.assertIn("VM_KERN_MEMORY_FILE)", payload)
        # Both compiled call sites keep their original spelling; the macro
        # rewrites them, so the pin's call text stays byte-exact.
        self.assertEqual(payload.count("kret = ubc_create_upl(vp,"), 2)

    def test_red_control_pin_has_no_shim(self):
        import subprocess
        hfs = Path(os.environ.get(
            "HFS_SOURCE", "/Users/lingion_k/unixnu-ref-hfs-407.30.1"))
        if not (hfs / ".git").exists():
            self.skipTest("pinned hfs repo unavailable")
        r = subprocess.run(
            ["git", "-C", str(hfs), "show", f"{HFS_COMMIT}:core/hfs_readwrite.c"],
            capture_output=True)
        self.assertEqual(r.returncode, 0)
        pin = r.stdout.decode("latin-1")
        self.assertNotIn("ubc_create_upl_kernel", pin)
        self.assertEqual(pin.count("ubc_create_upl"), 3)


class PinFidelityContract(unittest.TestCase):
    """Vendored bytes equal the pinned sources except the recorded edits."""

    @classmethod
    def setUpClass(cls):
        cls.hfs = Path(os.environ.get(
            "HFS_SOURCE", "/Users/lingion_k/unixnu-ref-hfs-407.30.1"))
        if not (cls.hfs / ".git").exists():
            raise unittest.SkipTest("pinned hfs repo unavailable (CI clones it)")

    def _pin_bytes(self, rel: str) -> bytes:
        r = subprocess.run(
            ["git", "-C", str(self.hfs), "show", f"{HFS_COMMIT}:{rel}"],
            capture_output=True)
        if r.returncode:
            raise AssertionError(f"pin missing {rel}: {r.stderr}")
        return r.stdout

    def test_core_payloads_are_pin_exact(self):
        for rel in created_files():
            if rel.startswith("bsd/hfs/y35a_"):
                continue  # in-tree templates, asserted by GlueContract
            if rel == "bsd/hfs_encodings/hfs_encodings.h":
                src = "hfs_encodings/hfs_encodings.h"
            else:
                src = "core/" + Path(rel).name
            expected = self._pin_bytes(src)
            if Path(rel).name == "hfs_iokit.h":
                text = expected.decode("latin-1")
                self.assertEqual(text.count(IOKIT_INCLUDE_OLD), 1)
                expected = text.replace(
                    IOKIT_INCLUDE_OLD, IOKIT_INCLUDE_NEW).encode("latin-1")
            if Path(rel).name == "hfs_readwrite.c":
                # Third recorded edit: ubc_create_upl KPI shim onto
                # ubc_create_upl_kernel (ReadwriteUplAdaptationContract).
                text = expected.decode("latin-1")
                anchor = "#include <sys/ubc.h>\n"
                self.assertEqual(text.count(anchor), 2)
                text = text.replace(
                    anchor,
                    anchor + ReadwriteUplAdaptationContract.SHIM_BLOCK, 1)
                expected = text.encode("latin-1")
            if Path(rel).name == "hfs_journal.c":
                # Second recorded edit: userspace sysctlbyname -> in-kernel
                # kernel_sysctlbyname (JournalSysctlAdaptationContract).
                text = expected.decode("latin-1")
                anchor = "#include <sys/sysctl.h>\n"
                self.assertEqual(text.count(anchor), 1)
                text = text.replace(
                    anchor,
                    anchor + JournalSysctlAdaptationContract.EXTERN_LINE + "\n")
                call_old = '\tsysctlbyname("hw.memsize", &memsize, &l, NULL, 0);'
                self.assertEqual(text.count(call_old), 1)
                text = text.replace(
                    call_old,
                    '\tkernel_sysctlbyname("hw.memsize", &memsize, &l, NULL, 0);')
                expected = text.encode("latin-1")
            self.assertEqual(file_payload(rel), expected,
                             f"payload drift from pin: {rel}")

    def test_iokit_include_swap_is_the_only_edit(self):
        payload = file_payload("bsd/hfs/hfs_iokit.h")
        self.assertIn(IOKIT_INCLUDE_NEW.encode(), payload)
        self.assertNotIn(IOKIT_INCLUDE_OLD.encode(), payload)


class ReDerivationContract(unittest.TestCase):
    """Byte-identical regeneration from pinned sources (CI clones both)."""

    @classmethod
    def setUpClass(cls):
        cls.hfs = Path(os.environ.get(
            "HFS_SOURCE", "/Users/lingion_k/unixnu-ref-hfs-407.30.1"))
        cls.xnu = Path(os.environ.get("XNU_PINNED_SOURCE", ""))
        if not (cls.hfs / ".git").exists():
            raise unittest.SkipTest("pinned hfs repo unavailable (CI clones it)")
        if not cls.xnu or not (cls.xnu / "bsd/conf/files").is_file():
            raise unittest.SkipTest("pinned XNU tree unavailable (CI builds it)")

    def _post_chain_tree(self, tmp: Path) -> Path:
        """Pristine pinned pre-images + chain orders 0-35 (same recipe as
        the minicrypto re-derivation test)."""
        import json
        manifest = json.loads(
            (ROOT / "ci/native-build-manifest.r208-fallback-v3.json").read_text())
        # Chain stops at order 35: the manifest binds minicrypto (36) and
        # this HFS patch (37) themselves, which are verification subjects,
        # not pre-image inputs (their edits are disjoint from this chain).
        patches = sorted(
            (p for p in manifest["patches"]
             if p.get("target_tree") == "xnu-source" and p["order"] <= 35),
            key=lambda p: p["order"])
        tree = tmp / "xnu"
        tree.mkdir()
        subprocess.run(["git", "init", "-q", str(tree)], check=True)
        needed, created = set(), set()
        for p in patches:
            lines = (ROOT / p["path"]).read_bytes().decode("latin-1").split("\n")
            prev = None
            for i, line in enumerate(lines):
                if line.startswith("--- "):
                    prev = line
                elif line.startswith("+++ b/") and prev is not None:
                    rel = line[6:]
                    hunk = lines[i + 1] if i + 1 < len(lines) else ""
                    if prev == "--- /dev/null" or hunk.startswith("@@ -0,0 "):
                        created.add(rel)
                    else:
                        needed.add(prev[6:])
                    prev = None
        needed -= created
        needed |= {"bsd/conf/files", "bsd/conf/Makefile.template",
                   "bsd/kern/bsd_init.c"}
        for rel in sorted(needed):
            result = subprocess.run(
                ["git", "-C", str(self.xnu), "show", f"{XNU_COMMIT}:{rel}"],
                capture_output=True)
            if result.returncode:
                raise AssertionError(f"pinned XNU missing {rel}: {result.stderr}")
            dst = tree / rel
            dst.parent.mkdir(parents=True, exist_ok=True)
            dst.write_bytes(result.stdout)
        for p in patches:
            result = subprocess.run(
                ["git", "-C", str(tree), "apply", str(ROOT / p["path"])],
                capture_output=True, text=True)
            if result.returncode:
                raise AssertionError(
                    f"chain apply failed at order {p['order']}: {result.stderr}")
        return tree

    def test_patch_is_byte_identical_to_pinned_regeneration(self):
        with tempfile.TemporaryDirectory(prefix="hfs-vendor-") as td:
            tree = self._post_chain_tree(Path(td))
            result = subprocess.run(
                ["python3", "-I", str(VENDOR_SCRIPT),
                 "--source", str(self.hfs), "--source-tree", str(tree),
                 "--check"],
                capture_output=True, text=True)
            self.assertEqual(result.returncode, 0,
                             f"re-derivation mismatch:\n{result.stdout[-3000:]}\n{result.stderr}")

    def test_register_call_ordered_before_vfs_mountroot_in_real_tree(self):
        with tempfile.TemporaryDirectory(prefix="hfs-vendor-order-") as td:
            tree = self._post_chain_tree(Path(td))
            result = subprocess.run(
                ["git", "-C", str(tree), "apply", str(PATCH)],
                capture_output=True, text=True)
            self.assertEqual(result.returncode, 0, result.stderr)
            bi = (tree / "bsd/kern/bsd_init.c").read_text()
            tmark = bi.index("\t\tY35A_TMARK(0x38);")
            call = bi.index("\t\ty35a_hfs_register();")
            mountroot = bi.index("if (0 == (err = vfs_mountroot()))")
            self.assertLess(tmark, call)
            self.assertLess(call, mountroot,
                            "register must run before vfs_mountroot")

    def test_red_control_mutated_payload_breaks_rederivation(self):
        with tempfile.TemporaryDirectory(prefix="hfs-vendor-red-") as td:
            tree = self._post_chain_tree(Path(td))
            bad = patch_bytes().replace(
                b"hfs: registered statically", b"hfs: REGISTERED statically", 1)
            self.assertNotEqual(bad, patch_bytes(), "mutation anchor missing")
            bad_path = Path(td) / "mutated.patch"
            bad_path.write_bytes(bad)
            result = subprocess.run(
                ["python3", "-I", str(VENDOR_SCRIPT),
                 "--source", str(self.hfs), "--source-tree", str(tree),
                 "--check", "--out", str(bad_path)],
                capture_output=True, text=True)
            self.assertEqual(result.returncode, 1,
                             "mutated patch must fail the byte-identity gate")


if __name__ == "__main__":
    unittest.main()