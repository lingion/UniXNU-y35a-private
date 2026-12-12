"""Contract for the miniamfi AMFI swap (order 39, joins the fallback-v3
chain after the exp-30b instrumentation at order 38).

Two tiers, mirroring tests/test_y35a_minicrypto_vendor.py:
  - small tests (always run): parse the chain-final kern_phase_a_amfi.c
    from the checked-in patches and assert the daemon-launch semantics
    (no PID1 gate, request 0x5a answers 0x1ff, the vnode signature hook
    grants CS_PLATFORM_BINARY to adhoc signatures), the vendored cpp
    segment byte-identity against the pinned hakios commit modulo the
    two recorded adaptations (include insertion, OSUnserializeXML cast),
    the four-define compat bridge,
    the 4903 nine-argument signature prototype, registration ordering,
    and the manifest/provenance binding of order 39.
  - re-derivation test (skipped locally when the pinned repos are absent,
    runs in CI where they are cloned): regenerate the order-39 patch from
    the pinned hakios commit plus a pristine pinned XNU tree with chain
    orders 0-38 applied, and require byte-identity. Red control: flipping
    one byte of the vendored payload must break the comparison.
"""
import json
import os
import re
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
ORDER6_PATCH = ROOT / "patches/xnu/native-y35a-phase-a-amfi-pid1.patch"
PATCH = ROOT / "patches/xnu/native-y35a-miniamfi-v1.patch"
TEMPLATE = ROOT / "scripts/ci/templates/y35a_miniamfi_4903.c"
VENDOR_SCRIPT = ROOT / "scripts/ci/vendor_miniamfi.py"
MANIFEST = ROOT / "ci/native-build-manifest.r208-fallback-v3.json"

MINIAMFI_COMMIT = "e72c3edd61e1fde30a1588fabdfb6c00b97b861e"
XNU_COMMIT = "494ffe1c29d37ca720c37328feb83069c9641b67"
CPP_TARGET = "libkern/amfi/miniamfi_entitlements.cpp"
COMPAT_TARGET = "libkern/amfi/y35a_amfi_compat_4903.h"

# Recorded adaptation 1 of 2: the compat bridge include is inserted
# directly after the string.h include (minicrypto stdbool precedent).
COMPAT_INCLUDE_ANCHOR = "#include <string.h>\n"
COMPAT_INCLUDE_BLOCK = (
    "/* Y35A miniamfi adaptation: 4903 lacks KERN_NOT_FOUND and the\n"
    " * kalloc_data/kfree_data/Z_WAITOK zalloc API; bridge them onto the\n"
    " * 4903 kalloc/kfree KPI (vendored body below stays byte-exact). */\n"
    '#include "y35a_amfi_compat_4903.h"\n')

# Recorded adaptation 2 of 2: explicit (OSString **)NULL cast on the
# OSUnserializeXML call (4903 declares two overloads; bare NULL is
# ambiguous, native run 48955496806). Call semantics stay upstream.
UNSERIALIZE_CALL_ANCHOR = "OSUnserializeXML(text, NULL)"
UNSERIALIZE_CALL_FIXED = "OSUnserializeXML(text, (OSString **)NULL)"


def expected_vendored_cpp(upstream: str) -> str:
    """Upstream pin bytes plus the two recorded adaptations, in order."""
    text = upstream.replace(
        COMPAT_INCLUDE_ANCHOR, COMPAT_INCLUDE_ANCHOR + COMPAT_INCLUDE_BLOCK)
    return text.replace(UNSERIALIZE_CALL_ANCHOR, UNSERIALIZE_CALL_FIXED)

EXPECTED_PHASE_CONTRACT = {
    "version": 2,
    "status": "miniamfi-swap-source-bound",
    "patch": "patches/xnu/native-y35a-miniamfi-v1.patch",
    "policy_name": "AMFI",
    "allowed_request": [90, 96, 102],
    "allowed_pid": "any",
    "output_flags": 511,
    "adhoc_platform_binary_grant": True,
    "other_requests": "ENOPOLICY",
    "vnode_signature_bypass": False,
    "trustcache_or_ppl_implementation": False,
    "original_amfi_kext_selected_for_prelink": False,
    "device_run_allowed": False,
}


def patch_added_lines(rel: str) -> str:
    """Added lines of one file segment of the order-39 patch."""
    lines = PATCH.read_text().split("\n")
    out, inside = [], False
    for line in lines:
        if line.startswith("+++ b/"):
            inside = line == f"+++ b/{rel}"
            continue
        if inside and line.startswith("+"):
            out.append(line[1:])
    if not out:
        raise AssertionError(f"{rel} payload missing from the order-39 patch")
    return "\n".join(out)


def chain_final_policy_text() -> str:
    """The chain-final bsd/kern/kern_phase_a_amfi.c body.

    Order 6 creates the 48-line stub; order 39 swaps its body in place.
    Before order 39 lands this is the stub itself, so the daemon-launch
    assertions below are red against the current chain.
    """
    stub = ORDER6_PATCH.read_text().split(
        "+++ b/bsd/kern/kern_phase_a_amfi.c", 1)[1]
    lines = [line[1:] for line in stub.split("\n") if line.startswith("+")]
    if not PATCH.is_file():
        return "\n".join(lines)
    out = []
    inside = False
    for line in PATCH.read_text().split("\n"):
        if line.startswith("+++ b/"):
            inside = line == "+++ b/bsd/kern/kern_phase_a_amfi.c"
            continue
        if not inside:
            continue
        if line.startswith("+"):
            out.append(line[1:])
        elif line.startswith(" "):
            out.append(line[1:])
        elif line.startswith("-"):
            continue
    if not out:
        raise AssertionError("order-39 patch lacks the kern_phase_a_amfi.c swap hunk")
    return "\n".join(out)


def strip_c_comments(text: str) -> str:
    text = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
    return re.sub(r"//[^\n]*", "", text)


class DaemonLaunchContract(unittest.TestCase):
    """Static equivalent of 'the narrow stub refuses launchd's children':
    the chain-final policy must answer every pid, grant the platform bit
    to adhoc signatures, and keep the fail-closed registration."""

    def setUp(self):
        self.policy = chain_final_policy_text()
        self.code = strip_c_comments(self.policy)

    def test_pid1_gate_is_gone(self):
        self.assertNotIn(
            "proc_pid(p) != 1", self.code,
            "chain-final AMFI policy still gates the dyld answer to PID 1; "
            "launchd's daemon children would keep getting ENOPOLICY")

    def test_dyld_request_answers_allow_all_0x1ff(self):
        self.assertIn("0x5a", self.code)
        self.assertIn("0x1ff", self.code,
                      "request 0x5a must answer the allow-all mask 0x1ff, "
                      "not the PID1 stub constant 0xff")
        self.assertNotIn("uint64_t output = 0xff;", self.code)

    def test_signature_hook_grants_platform_binary_to_adhoc(self):
        self.assertIn(".mpo_vnode_check_signature = ", self.code,
                      "the AMFI policy must hook mpo_vnode_check_signature; "
                      "launchd decides platform binaries through CS_PLATFORM_BINARY")
        self.assertIn(".mpo_policy_syscall = y35a_phase_a_amfi_syscall", self.code)
        self.assertRegex(
            self.code,
            r"\*cs_flags \|= CS_SIGNED;\s*\n\s*if \(\*cs_flags & CS_ADHOC\) \{\s*\n"
            r"\s*\*cs_flags \|= CS_PLATFORM_BINARY;")

    def test_bootarg_state_and_constraint_match_requests(self):
        self.assertIn("0x60", self.code)
        self.assertIn("0x86", self.code)
        self.assertIn("0x66", self.code)
        self.assertIn("uint32_t matched = 0;", self.code)

    def test_unknown_requests_still_enopolicy_and_init_fails_closed(self):
        self.assertIn("return ENOPOLICY;", self.code)
        self.assertIn("mac_policy_register(&y35a_phase_a_amfi_conf", self.code)
        self.assertIn("Y35A Phase-A AMFI policy registration failed", self.code)
        self.assertIn('.mpc_name = "AMFI"', self.code)

    def test_exactly_one_amfi_registration_across_the_chain(self):
        # R3: a second mpc_name "AMFI" registrant would EEXIST-panic.
        # The swap replaces the stub body, it does not add a second file.
        self.assertEqual(self.code.count('.mpc_name = "AMFI"'), 1)
        if PATCH.is_file():
            self.assertNotIn("--- /dev/null\n+++ b/bsd/kern/kern_phase_a_amfi.c",
                             PATCH.read_text(),
                             "order 39 must swap the order-6 file in place, "
                             "never re-create it")

    def test_shell_has_no_darwin27_residue(self):
        for token in ("STARTUP(", "__startup_func", "proc_getpid",
                      "TUNABLE(", "amfi_t", "amfi_interface_register",
                      "inject_strict"):
            self.assertNotIn(token, self.code,
                             f"Darwin-27-only residue in the 4903 shell: {token}")

    def test_signature_hook_uses_the_4903_nine_argument_prototype(self):
        match = re.search(
            r"y35a_phase_a_amfi_vnode_check_signature\((.*?)\)\s*\n\{",
            self.code, re.S)
        self.assertIsNotNone(match, "signature hook definition not found")
        params = [p.strip() for p in match.group(1).split(",")]
        self.assertEqual(len(params), 9,
                         f"4903 mpo_vnode_check_signature_t takes 9 arguments, "
                         f"got {len(params)}: {params}")
        self.assertNotIn("unsigned int platform", match.group(1))


class VendoredEntitlementsContract(unittest.TestCase):
    """The vendored cpp segment must equal the pinned upstream bytes with
    exactly two recorded adaptations (compat include insertion, explicit
    OSUnserializeXML NULL cast)."""

    @classmethod
    def setUpClass(cls):
        cls.hakios = Path(os.environ.get(
            "MINIAMFI_SOURCE", os.environ.get(
                "MINICRYPTO_SOURCE",
                "/Users/lingion_k/unixnu-external-refs/hakios-xnu-kernel")))
        if not (cls.hakios / ".git").exists():
            raise unittest.SkipTest("pinned hakios repo unavailable (CI clones it)")
        result = subprocess.run(
            ["git", "-C", str(cls.hakios), "show",
             f"{MINIAMFI_COMMIT}:security/amfi/miniamfi_entitlements.cpp"],
            capture_output=True)
        if result.returncode:
            raise unittest.SkipTest("pinned miniamfi source unavailable")
        cls.upstream = result.stdout.decode("utf-8")

    def test_order39_patch_exists(self):
        self.assertTrue(
            PATCH.is_file(),
            "patches/xnu/native-y35a-miniamfi-v1.patch is missing; the "
            "miniamfi swap has not landed")

    def test_cpp_segment_is_byte_exact_modulo_the_recorded_adaptations(self):
        payload = patch_added_lines(CPP_TARGET) + "\n"
        anchor_count = self.upstream.count(COMPAT_INCLUDE_ANCHOR)
        self.assertEqual(anchor_count, 1, "upstream string.h anchor drifted")
        call_count = self.upstream.count(UNSERIALIZE_CALL_ANCHOR)
        self.assertEqual(call_count, 1, "upstream OSUnserializeXML anchor drifted")
        expected = expected_vendored_cpp(self.upstream)
        self.assertEqual(payload, expected,
                         "vendored cpp differs from pin bytes beyond the "
                         "two recorded adaptations")

    def test_original_description_header_preserved_verbatim(self):
        payload = patch_added_lines(CPP_TARGET)
        header = self.upstream.split("*/", 1)[0] + "*/"
        self.assertTrue(payload.startswith(header),
                        "the APSL-2.0 upstream file header must stay verbatim")

    def test_red_control_one_byte_flip_breaks_identity(self):
        payload = patch_added_lines(CPP_TARGET) + "\n"
        expected = expected_vendored_cpp(self.upstream)
        index = expected.index("kern_return_t")
        mutated = expected[:index] + "K" + expected[index + 1:]
        self.assertNotEqual(mutated, payload,
                            "a one-byte mutation must break the byte comparison")


class OverloadDisambiguationContract(unittest.TestCase):
    """Symptom lock for native run 48955496806: 4903 OSUnserialize.h
    declares two OSUnserializeXML overloads (:67 (const char*, OSString**)
    and :93 (const char*, size_t, OSString**)); the upstream bare-NULL
    second argument converts to both and the call at cpp:61 fails to
    compile as ambiguous. The vendored payload must carry the explicit
    (OSString **)NULL cast (recorded adaptation 2)."""

    def test_no_bare_null_two_arg_unserialize_call(self):
        payload = patch_added_lines(CPP_TARGET)
        self.assertNotIn(
            "OSUnserializeXML(text, NULL)", payload,
            "bare-NULL two-arg OSUnserializeXML call is ambiguous against "
            "the 4903 overload pair (OSString** vs size_t); native run "
            "48955496806 failed compiling miniamfi_entitlements.cpp:61")

    def test_unserialize_call_casts_null_to_osstring_ptr_ptr(self):
        payload = patch_added_lines(CPP_TARGET)
        self.assertIn(
            "parsed = OSUnserializeXML(text, (OSString **)NULL);", payload,
            "the call must select the (const char*, OSString**) overload "
            "explicitly, preserving the upstream errorString=NULL semantics")


class CompatBridgeContract(unittest.TestCase):
    def setUp(self):
        self.header = patch_added_lines(COMPAT_TARGET)

    def test_guarded_by_the_native_miniamfi_macro(self):
        self.assertIn("#if defined(XNU_NATIVE_MINIAMFI) && XNU_NATIVE_MINIAMFI",
                      self.header)

    def test_exactly_four_bridge_defines(self):
        # The include guard is a #define too; only the bridge macros count.
        defines = [name for name in re.findall(r"^#define\s+(\w+)", self.header, re.M)
                   if name != "_Y35A_AMFI_COMPAT_4903_H_"]
        self.assertEqual(sorted(defines),
                         sorted(["KERN_NOT_FOUND", "Z_WAITOK",
                                 "kalloc_data", "kfree_data"]))
        self.assertIn("#define KERN_NOT_FOUND KERN_FAILURE", self.header)
        self.assertIn("#define kalloc_data(size, flags) kalloc(size)", self.header)
        self.assertIn("#define kfree_data(addr, size) kfree(addr, size)", self.header)
        self.assertIn("#define Z_WAITOK 0", self.header)


class ShellTemplateContract(unittest.TestCase):
    def test_patch_payload_matches_in_tree_template(self):
        self.assertEqual(patch_added_lines("bsd/kern/kern_phase_a_amfi.c") + "\n",
                         TEMPLATE.read_text())

    def test_shell_keeps_order6_symbols_and_dual_macros(self):
        shell = TEMPLATE.read_text()
        self.assertIn("#if defined(XNU_Y35A_PHASE_A_AMFI) && XNU_Y35A_PHASE_A_AMFI",
                      shell)
        self.assertIn("y35a_phase_a_amfi_init(void)", shell)
        self.assertIn(
            "y35a_phase_a_amfi_syscall(__unused struct proc *p, int call, user_addr_t arg)",
            shell)
        self.assertIn("miniamfi_entitlement_boolean", shell)
        self.assertIn("miniamfi_entitlement_string", shell)
        self.assertIn("miniamfi_entitlement_present", shell)


class ChainEditContract(unittest.TestCase):
    def test_libkern_conf_registers_the_cpp_standard(self):
        patch = PATCH.read_text()
        self.assertIn("--- a/libkern/conf/files\n+++ b/libkern/conf/files", patch)
        self.assertRegex(
            patch,
            r"\+libkern/amfi/miniamfi_entitlements\.cpp\s+standard")
        # The registration anchors on the minicrypto line added at order 36.
        body = patch.split("+++ b/libkern/conf/files", 1)[1].split("--- a/", 1)[0]
        self.assertIn(" libkern/minicrypto/y35a_minicrypto_4903.c\tstandard", body)

    def test_order6_segments_stay_untouched(self):
        # R4: the hfs order-37 patch uses the order-6 bsd/conf/files line as
        # context; startup.c carries four later chain edits. Order 39 must
        # edit neither file (comment mentions of the paths are fine; diff
        # headers are the contract).
        patch = PATCH.read_text()
        for rel in ("bsd/conf/files", "osfmk/kern/startup.c"):
            self.assertNotIn(f"--- a/{rel}", patch)
            self.assertNotIn(f"+++ b/{rel}", patch)

    def test_registration_order_lock_on_the_chain_final_startup(self):
        startup = ORDER6_PATCH.read_text().split("+++ b/osfmk/kern/startup.c", 1)[1]
        initmach = startup.index("mac_policy_initmach();")
        phase_init = startup.index("y35a_phase_a_amfi_init();", initmach)
        self.assertLess(initmach, phase_init)
        self.assertEqual(startup.count("+\ty35a_phase_a_amfi_init();"), 1)


class ManifestBindingContract(unittest.TestCase):
    def test_order39_is_last_and_sha_bound_in_both_files(self):
        import hashlib
        manifest = json.loads(MANIFEST.read_text())
        provenance = json.loads((ROOT / manifest["source_provenance"]).read_text())
        rel = "patches/xnu/native-y35a-miniamfi-v1.patch"
        digest = hashlib.sha256(PATCH.read_bytes()).hexdigest()
        for patches in (manifest["patches"], provenance["patches"]):
            matches = [p for p in patches if p["path"] == rel]
            self.assertEqual(len(matches), 1)
            self.assertEqual(matches[0]["order"], 39)
            self.assertEqual(matches[0]["target_tree"], "xnu-source")
            self.assertEqual(matches[0]["sha256"], digest)
            self.assertEqual(patches[-1]["path"], rel)

    def test_phase_contract_evolved_in_manifest_and_provenance(self):
        manifest = json.loads(MANIFEST.read_text())
        provenance = json.loads((ROOT / manifest["source_provenance"]).read_text())
        import hashlib
        expected = dict(EXPECTED_PHASE_CONTRACT)
        expected["patch_sha256"] = hashlib.sha256(PATCH.read_bytes()).hexdigest()
        self.assertEqual(manifest["phase_a_amfi"], expected)
        self.assertEqual(provenance["phase_a_amfi"], expected)

    def test_activation_flag_and_source_pin(self):
        manifest = json.loads(MANIFEST.read_text())
        provenance = json.loads((ROOT / manifest["source_provenance"]).read_text())
        self.assertIn("--native-miniamfi", manifest["build"]["flags"])
        self.assertEqual(manifest["native_inputs"]["miniamfi_source_commit"],
                         MINIAMFI_COMMIT)
        self.assertEqual(provenance["native_input_commits"]["miniamfi"],
                         MINIAMFI_COMMIT)


class ReDerivationContract(unittest.TestCase):
    """Byte-identical regeneration from pinned sources (CI clones both)."""

    @classmethod
    def setUpClass(cls):
        cls.hakios = Path(os.environ.get(
            "MINIAMFI_SOURCE", os.environ.get(
                "MINICRYPTO_SOURCE",
                "/Users/lingion_k/unixnu-external-refs/hakios-xnu-kernel")))
        cls.xnu = Path(os.environ.get("XNU_PINNED_SOURCE", ""))
        if not (cls.hakios / ".git").exists():
            raise unittest.SkipTest("pinned hakios repo unavailable (CI clones it)")
        if not cls.xnu or not (cls.xnu / "libkern/conf/files").is_file():
            raise unittest.SkipTest("pinned XNU tree unavailable (CI builds it)")

    def _post_chain_tree(self, tmp: Path) -> Path:
        """Pristine pinned pre-images plus chain orders 0-38; order 39 is
        the subject of verification and is not applied."""
        manifest = json.loads(MANIFEST.read_text())
        patches = sorted(
            (p for p in manifest["patches"]
             if p.get("target_tree") == "xnu-source" and p["order"] <= 38),
            key=lambda p: p["order"])
        tree = tmp / "xnu"
        tree.mkdir()
        subprocess.run(["git", "init", "-q", str(tree)], check=True)
        needed, created = set(), set()
        for p in patches:
            # latin-1: the hfs slice carries non-UTF8 bytes (same recipe
            # as verify_y35a_vendor_provenance.post_chain_tree).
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
        needed |= {"libkern/conf/files"}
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
        with tempfile.TemporaryDirectory(prefix="miniamfi-vendor-") as td:
            tree = self._post_chain_tree(Path(td))
            result = subprocess.run(
                ["python3", "-I", str(VENDOR_SCRIPT),
                 "--source", str(self.hakios), "--source-tree", str(tree),
                 "--check"],
                capture_output=True, text=True)
            self.assertEqual(result.returncode, 0,
                             f"re-derivation mismatch:\n{result.stdout}\n{result.stderr}")

    def test_full_chain_applies_through_order39(self):
        with tempfile.TemporaryDirectory(prefix="miniamfi-chain-") as td:
            tree = self._post_chain_tree(Path(td))
            result = subprocess.run(
                ["git", "-C", str(tree), "apply", "--check", str(PATCH)],
                capture_output=True, text=True)
            self.assertEqual(result.returncode, 0,
                             f"order-39 apply --check failed: {result.stderr}")

    def test_red_control_mutated_payload_breaks_rederivation(self):
        with tempfile.TemporaryDirectory(prefix="miniamfi-vendor-red-") as td:
            tree = self._post_chain_tree(Path(td))
            bad = PATCH.read_bytes().replace(
                b"miniamfi_entitlement_boolean", b"miniamfi_entitlement_Boolean", 1)
            self.assertNotEqual(bad, PATCH.read_bytes(), "mutation anchor missing")
            bad_path = Path(td) / "mutated.patch"
            bad_path.write_bytes(bad)
            result = subprocess.run(
                ["python3", "-I", str(VENDOR_SCRIPT),
                 "--source", str(self.hakios), "--source-tree", str(tree),
                 "--check", "--out", str(bad_path)],
                capture_output=True, text=True)
            self.assertEqual(result.returncode, 1,
                             "mutated patch must fail the byte-identity gate")


if __name__ == "__main__":
    unittest.main()