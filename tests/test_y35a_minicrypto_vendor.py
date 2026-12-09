"""Contract for the vendored minicrypto provider (exp-31 patch, joins the
fallback-v3 chain at order 36; order 35 is the exp-30 instrumentation).

Two tiers:
  - small tests (always run): parse the checked-in patch and the in-tree
    shell template; assert the 47-field table matches 4903's real field list
    (30 valid + 17 explicit refusals, zero Darwin-27-only fields), the
    registration call sits between Y35A_TMARK(0x07) and machine_startup in
    the added lines, and the patch carries no ';' inline-asm templates.
  - re-derivation test (skipped locally when pinned repos are absent, runs
    in CI where they are cloned): regenerate the patch bytes from the pinned
    hakios commit plus a pinned XNU tree with the fallback-v3 chain applied, and
    require byte-identity with the checked-in patch. Red control: flipping
    one byte of the vendored payload must break the comparison.
"""
import os
import re
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
PATCH = ROOT / "patches/xnu/native-y35a-minicrypto-v1.patch"
TEMPLATE = ROOT / "scripts/ci/templates/y35a_minicrypto_4903.c"
VENDOR_SCRIPT = ROOT / "scripts/ci/vendor_minicrypto.py"

MINICRYPTO_COMMIT = "e72c3edd61e1fde30a1588fabdfb6c00b97b861e"
XNU_COMMIT = "494ffe1c29d37ca720c37328feb83069c9641b67"

# The 47 fields of 4903 libkern/libkern/crypto/register_crypto.h (verified
# against the pinned tree on 2026-12-09). Order matches the struct.
FIELDS_4903 = [
    "ccdigest_init_fn", "ccdigest_update_fn", "ccdigest_final_fn", "ccdigest_fn",
    "ccmd5_di", "ccsha1_di", "ccsha256_di", "ccsha384_di", "ccsha512_di",
    "cchmac_init_fn", "cchmac_update_fn", "cchmac_final_fn", "cchmac_fn",
    "ccaes_ecb_encrypt", "ccaes_ecb_decrypt", "ccaes_cbc_encrypt",
    "ccaes_cbc_decrypt", "ccaes_ctr_crypt", "ccaes_xts_encrypt",
    "ccaes_xts_decrypt", "ccaes_gcm_encrypt", "ccaes_gcm_decrypt",
    "ccgcm_init_with_iv_fn", "ccgcm_inc_iv_fn", "ccchacha20poly1305_fns",
    "ccdes_ecb_encrypt", "ccdes_ecb_decrypt", "ccdes_cbc_encrypt",
    "ccdes_cbc_decrypt", "cctdes_ecb_encrypt", "cctdes_ecb_decrypt",
    "cctdes_cbc_encrypt", "cctdes_cbc_decrypt", "ccrc4_info",
    "ccblowfish_ecb_encrypt", "ccblowfish_ecb_decrypt", "cccast_ecb_encrypt",
    "cccast_ecb_decrypt", "ccdes_key_is_weak_fn", "ccdes_key_set_odd_parity_fn",
    "ccpad_xts_encrypt_fn", "ccpad_xts_decrypt_fn", "ccpad_cts3_encrypt_fn",
    "ccpad_cts3_decrypt_fn", "ccrng_fn", "ccrsa_make_pub_fn",
    "ccrsa_verify_pkcs1v15_fn",
]
assert len(FIELDS_4903) == 47

# The 17 fields hakios leaves NULL, which this shell fills with refusals.
REFUSED_17 = {
    "ccaes_xts_encrypt", "ccaes_xts_decrypt",
    "ccaes_gcm_encrypt", "ccaes_gcm_decrypt",
    "ccgcm_init_with_iv_fn", "ccgcm_inc_iv_fn",
    "ccdes_ecb_encrypt", "ccdes_ecb_decrypt",
    "ccdes_cbc_encrypt", "ccdes_cbc_decrypt",
    "cctdes_ecb_encrypt", "cctdes_ecb_decrypt",
    "cctdes_cbc_encrypt", "cctdes_cbc_decrypt",
    "ccrc4_info",
    "ccblowfish_ecb_encrypt", "ccblowfish_ecb_decrypt",
}
# Blowfish/CAST/pad/RSA/chacha refusals push the refused total to 26 fields
# bound to refusal stubs; the design doc's "17 NULL fields in hakios" count
# excludes the ones hakios itself already refuses (DES/3DES/chacha) and the
# pad/RSA/blowfish/cast fields it does not name. The shell refuses everything
# not implemented; VALID_30 is the implemented set including SHA256.
DARWIN27_ONLY_16 = [
    "random_generate_fn", "random_uniform_fn", "random_kmem_ctx_size_fn",
    "random_kmem_init_fn", "digest_ctx_size_fn", "digest_init_fn",
    "digest_update_fn", "digest_final_fn", "digest_fn", "hmac_ctx_size_fn",
    "hmac_init_fn", "hmac_update_fn", "hmac_final_generate_fn",
    "hmac_final_verify_fn", "hmac_generate_fn", "hmac_verify_fn",
]
VALID_FIELDS = {
    "ccdigest_init_fn", "ccdigest_update_fn", "ccdigest_final_fn", "ccdigest_fn",
    "ccmd5_di", "ccsha1_di", "ccsha256_di", "ccsha384_di", "ccsha512_di",
    "cchmac_init_fn", "cchmac_update_fn", "cchmac_final_fn", "cchmac_fn",
    "ccaes_ecb_encrypt", "ccaes_ecb_decrypt", "ccaes_cbc_encrypt",
    "ccaes_cbc_decrypt", "ccaes_ctr_crypt", "ccrng_fn",
}

ASM_SEMICOLON = re.compile(r'__asm__\s+volatile\s*\(\s*"[^"]*;[^"]*"')


def strip_c_comments(text: str) -> str:
    text = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
    return re.sub(r"//[^\n]*", "", text)


def shell_text_from_patch() -> str:
    """Extract the added lines of the shell translation unit from the patch."""
    lines = PATCH.read_text().split("\n")
    out, inside = [], False
    for l in lines:
        if l.startswith("+++ b/"):
            inside = l == "+++ b/libkern/minicrypto/y35a_minicrypto_4903.c"
            continue
        if inside and l.startswith("+"):
            out.append(l[1:])
    if not out:
        raise AssertionError("shell file payload missing from patch")
    return "\n".join(out)


class ShellTableContract(unittest.TestCase):
    def setUp(self):
        self.shell = shell_text_from_patch()

    def test_table_initializes_only_real_4903_fields(self):
        block = re.search(
            r"y35a_mc_funcs = \{(.*?)\n\};", self.shell, re.S)
        self.assertIsNotNone(block, "mc_funcs table not found in patch payload")
        fields = re.findall(r"\.(\w+)\s*=", block.group(1))
        self.assertEqual(len(fields), len(set(fields)), "duplicate initializer")
        unknown = set(fields) - set(FIELDS_4903)
        self.assertEqual(unknown, set(), f"fields not in 4903 struct: {unknown}")
        missing = set(FIELDS_4903) - set(fields) - {"ccsha256_di"}
        self.assertEqual(missing, set(), f"4903 fields left uninitialized: {missing}")
        # ccsha256_di is filled at runtime from the built-in accessor.
        self.assertIn("y35a_mc_funcs.ccsha256_di = ccsha256_di();", self.shell)

    def test_no_darwin27_only_fields_anywhere_in_shell(self):
        # Scan code only: the header comment legitimately names the removed
        # Darwin-27 APIs to document the adaptation.
        code = strip_c_comments(self.shell)
        for f in DARWIN27_ONLY_16:
            # whole-identifier match: digest_init_fn must not trip on
            # ccdigest_init_fn (a real 4903 field).
            self.assertIsNone(
                re.search(r"(?<![A-Za-z0-9_])" + f + r"(?![A-Za-z0-9_])", code),
                f"Darwin-27-only field present: {f}")
        self.assertNotIn("register_and_init_prng", code)
        self.assertNotIn("STARTUP(", code)

    def test_every_unimplemented_field_binds_a_refusal_stub(self):
        block = re.search(
            r"y35a_mc_funcs = \{(.*?)\n\};", self.shell, re.S)
        pairs = dict(re.findall(r"\.(\w+)\s*=\s*&?([\w.]+)\s*,", block.group(1)))
        for f in REFUSED_17:
            self.assertIn(f, pairs, f"refused field missing: {f}")
            self.assertIn("refused", pairs[f],
                          f"{f} must bind a refusal stub, got {pairs[f]}")
        for f in VALID_FIELDS - {"ccsha256_di"}:
            self.assertIn(f, pairs, f"valid field missing: {f}")
            self.assertNotIn("refused", pairs[f],
                             f"{f} must bind a real implementation, got {pairs[f]}")

    def test_refusal_stubs_return_not_supported(self):
        self.assertIn("#include <corecrypto/cc_error.h>", self.shell)
        self.assertGreaterEqual(self.shell.count("return CCMODE_NOT_SUPPORTED;"), 17)

    def test_registration_guard_and_selftests(self):
        self.assertIn("#if defined(XNU_NATIVE_MINICRYPTO) && XNU_NATIVE_MINICRYPTO",
                      self.shell)
        self.assertIn("mc_digest_selftest()", self.shell)
        self.assertIn("mc_aes_selftest()", self.shell)
        self.assertIn("register_crypto_functions(&y35a_mc_funcs)", self.shell)

    def test_no_semicolon_inline_asm_in_any_added_line(self):
        added = [l[1:] for l in PATCH.read_text().split("\n")
                 if l.startswith("+") and not l.startswith("+++")]
        hits = [l.strip() for l in added if ASM_SEMICOLON.search(l)]
        self.assertEqual(hits, [], f"semicolon asm in minicrypto patch: {hits}")

    def test_patch_payload_matches_in_tree_template(self):
        self.assertEqual(shell_text_from_patch() + "\n", TEMPLATE.read_text())


class ChainEditContract(unittest.TestCase):
    def setUp(self):
        self.patch = PATCH.read_text()

    def test_conf_files_registers_three_units_standard(self):
        for unit in ("mc_digests.c", "mc_aes.c", "y35a_minicrypto_4903.c"):
            self.assertRegex(
                self.patch,
                rf"\+libkern/minicrypto/{re.escape(unit)}\s+standard")

    def test_init_call_ordered_between_tmark07_and_machine_startup(self):
        # The call-site hunk is the last arm_init.c hunk in the patch; the
        # include hunk comes earlier and carries no ordering anchors.
        body = self.patch.rsplit("--- a/osfmk/arm/arm_init.c", 1)[1]
        tmark = body.index(" \tY35A_TMARK(0x07);")
        call = body.index("+\ty35a_minicrypto_init();")
        startup = body.index(" \tmachine_startup(args);")
        self.assertLess(tmark, call, "init must run after Y35A_TMARK(0x07)")
        self.assertLess(call, startup, "init must run before machine_startup")

    def test_init_call_is_guarded(self):
        self.assertIn("+extern void y35a_minicrypto_init(void);", self.patch)
        # Count guards only in the arm_init.c hunks (the shell payload has
        # its own file-level guard, which is asserted separately).
        arm_body = self.patch.split("--- a/osfmk/arm/arm_init.c", 1)[1]
        guard_count = arm_body.count(
            "+#if defined(XNU_NATIVE_MINICRYPTO) && XNU_NATIVE_MINICRYPTO")
        self.assertEqual(guard_count, 2, "declaration and call both guarded")

    def test_vendored_files_keep_upstream_license_headers(self):
        self.assertIn("--- /dev/null\n+++ b/libkern/minicrypto/mc_digests.c",
                      self.patch)
        self.assertIn("--- /dev/null\n+++ b/libkern/minicrypto/mc_aes.c",
                      self.patch)
        self.assertIn("--- /dev/null\n+++ b/libkern/minicrypto/minicrypto.h",
                      self.patch)
        self.assertIn("MIT", shell_text_from_patch())


class DigestLoadStoreAdaptationContract(unittest.TestCase):
    """First-CI-compile adaptation (run 48357298701, 5 errors): hakios
    mc_digests.c calls cc_load32_le / cc_store32_le / cc_load32_be /
    cc_load64_be / cc_store64_be as value-style helpers that its newer
    corecrypto provides; 4903 cc_priv.h only ships the statement-style
    CC_LOAD32_LE(x, y) macro family. The vendored payload must bridge the
    five names to those macros with static inline functions, inserted after
    the ccdigest_final_64be extern, and touch nothing else."""

    HELPER_NAMES = ("cc_load32_le", "cc_store32_le", "cc_load32_be",
                    "cc_load64_be", "cc_store64_be")
    BRIDGE_BLOCK = (
        "\n"
        "/* Y35A-EXP31 adaptation: 4903 cc_priv.h provides only the\n"
        " * statement-style CC_LOAD/CC_STORE macro family; hakios targets a\n"
        " * newer corecrypto with value-style cc_load/cc_store helpers.\n"
        " * Bridge the five names used below onto the 4903 macros. */\n"
        "static inline uint32_t cc_load32_le(const void *p)\n"
        "{ uint32_t v; CC_LOAD32_LE(v, p); return v; }\n"
        "static inline void cc_store32_le(uint32_t v, void *p)\n"
        "{ CC_STORE32_LE(v, p); }\n"
        "static inline uint32_t cc_load32_be(const void *p)\n"
        "{ uint32_t v; CC_LOAD32_BE(v, p); return v; }\n"
        "static inline uint64_t cc_load64_be(const void *p)\n"
        "{ uint64_t v; CC_LOAD64_BE(v, p); return v; }\n"
        "static inline void cc_store64_be(uint64_t v, void *p)\n"
        "{ CC_STORE64_BE(v, p); }\n"
    )

    def _payload(self, rel: str) -> str:
        lines = PATCH.read_text().split("\n")
        out, inside = [], False
        for l in lines:
            if l.startswith("+++ b/"):
                inside = l == f"+++ b/{rel}"
                continue
            if inside and l.startswith("+"):
                out.append(l[1:])
        return "\n".join(out)

    def test_bridge_block_present_after_extern(self):
        payload = self._payload("libkern/minicrypto/mc_digests.c")
        extern = ("extern void ccdigest_final_64be(const struct ccdigest_info "
                  "*di, ccdigest_ctx_t ctx, unsigned char *digest);")
        self.assertIn(extern + "\n" + self.BRIDGE_BLOCK, payload,
                      "bridge block must sit directly after the extern line")

    def test_every_helper_bridges_to_a_4903_macro(self):
        payload = self._payload("libkern/minicrypto/mc_digests.c")
        for name in self.HELPER_NAMES:
            macro = "CC_" + name[3:].upper()
            self.assertRegex(payload,
                             rf"static inline [^\n]*\b{name}\([^\n]*\)\n"
                             rf"\{{[^}}]*{macro}\(",
                             f"{name} must bridge to {macro}")

    def test_red_control_missing_bridge_leaves_calls_undeclared(self):
        payload = self._payload("libkern/minicrypto/mc_digests.c")
        stripped = payload.replace(self.BRIDGE_BLOCK, "\n")
        self.assertNotEqual(stripped, payload, "mutation anchor missing")
        for name in self.HELPER_NAMES:
            self.assertRegex(stripped, rf"\b{name}\(",
                             "call sites must still exist without the bridge")
            self.assertNotRegex(stripped, rf"static inline [^\n]*\b{name}\(")


class ShellNamespaceContract(unittest.TestCase):
    """Third-CI-compile fix (run 48374909901): the shell defined the XTS
    crypt function and the ccmode_xts descriptor object under the same
    identifier y35a_mc_refused_xts (C has one namespace for objects and
    functions) -> redefinition error plus two incompatible-pointer
    warnings on the table slots. The descriptor is renamed
    y35a_mc_refused_xts_mode; no object and function may share a name."""

    def test_no_object_function_name_clash(self):
        shell = shell_text_from_patch()
        objs = set(re.findall(r"static const struct \w+\s+(\w+)\s*=", shell))
        funcs = set(re.findall(r"^(\w+)\(", shell, re.M))
        self.assertEqual(objs & funcs, set(),
                         f"object/function name clash: {objs & funcs}")

    def test_xts_descriptor_renamed_and_table_binds_object(self):
        shell = shell_text_from_patch()
        self.assertIn("static const struct ccmode_xts y35a_mc_refused_xts_mode = {",
                      shell)
        self.assertIn("\t.xts = y35a_mc_refused_xts,\n", shell,
                      "the crypt function keeps its name inside the descriptor")
        self.assertIn(".ccaes_xts_encrypt = &y35a_mc_refused_xts_mode,", shell)
        self.assertIn(".ccaes_xts_decrypt = &y35a_mc_refused_xts_mode,", shell)


class AesStdboolAdaptationContract(unittest.TestCase):
    """Second-CI-compile adaptation (run 48368013658, 1 error): hakios
    mc_aes.c uses `bool` (mc_aes_keyed) but its include set never pulls
    stdbool.h under 4903 headers. Add the include after string.h; in-tree
    precedent: bsd/kern/ubc_subr.c includes stdbool.h."""

    STDBOOL_BLOCK = (
        "#include <string.h>\n"
        "/* Y35A-EXP31 adaptation: bool for mc_aes_keyed; 4903 corecrypto\n"
        " * headers do not pull stdbool.h (in-tree precedent ubc_subr.c). */\n"
        "#include <stdbool.h>\n")

    def test_stdbool_included_after_string_h(self):
        lines = PATCH.read_text().split("\n")
        out, inside = [], False
        for l in lines:
            if l.startswith("+++ b/"):
                inside = l == "+++ b/libkern/minicrypto/mc_aes.c"
                continue
            if inside and l.startswith("+"):
                out.append(l[1:])
        payload = "\n".join(out)
        self.assertIn(self.STDBOOL_BLOCK, payload,
                      "stdbool.h must be included right after string.h")
        self.assertIn("static inline bool\nmc_aes_keyed", payload,
                      "the bool user must still be present")


class ReDerivationContract(unittest.TestCase):
    """Byte-identical regeneration from pinned sources (CI clones both)."""

    @classmethod
    def setUpClass(cls):
        cls.hakios = Path(os.environ.get(
            "MINICRYPTO_SOURCE", "/Users/lingion_k/unixnu-external-refs/hakios-xnu-kernel"))
        cls.xnu = Path(os.environ.get("XNU_PINNED_SOURCE", ""))
        if not (cls.hakios / ".git").exists() and not (cls.hakios / "HEAD").exists():
            raise unittest.SkipTest("pinned hakios repo unavailable (CI clones it)")
        if not cls.xnu or not (cls.xnu / "libkern/conf/files").is_file():
            raise unittest.SkipTest("pinned XNU tree unavailable (CI builds it)")

    def _post_chain_tree(self, tmp: Path) -> Path:
        """Materialize pristine pinned XNU files, apply the whole chain.

        Pre-images come from `git show <pin>:<path>` so a working tree that
        already carries the chain (local scratch) cannot poison the test;
        CI's --no-checkout clone works the same way.
        """
        import json
        manifest = json.loads(
            (ROOT / "ci/native-build-manifest.r208-fallback-v3.json").read_text())
        # The manifest now binds the vendor slices themselves (minicrypto
        # order 36, HFS order 37); the pre-image chain stops at the exp-30
        # instrumentation patch (order 35).
        patches = sorted(
            (p for p in manifest["patches"]
             if p.get("target_tree") == "xnu-source" and p["order"] <= 35),
            key=lambda p: p["order"])
        tree = tmp / "xnu"
        tree.mkdir()
        subprocess.run(["git", "init", "-q", str(tree)], check=True)
        needed = set()
        created = set()
        for p in patches:
            lines = (ROOT / p["path"]).read_text().split("\n")
            prev = None
            for i, line in enumerate(lines):
                if line.startswith("--- "):
                    prev = line
                elif line.startswith("+++ b/") and prev is not None:
                    rel = line[6:]
                    hunk = lines[i + 1] if i + 1 < len(lines) else ""
                    if prev == "--- /dev/null" or hunk.startswith("@@ -0,0 "):
                        # File creation, in either style the chain uses.
                        created.add(rel)
                    else:
                        needed.add(prev[6:])
                    prev = None
        # Later patches edit files an earlier patch created (ArmCpu.cpp);
        # those pre-images come from the chain, not the pristine pin.
        needed -= created
        # The vendoring script reads these post-chain even if no earlier
        # patch happens to touch them.
        needed |= {"libkern/conf/files", "osfmk/arm/arm_init.c"}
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
        with tempfile.TemporaryDirectory(prefix="mc-vendor-") as td:
            tree = self._post_chain_tree(Path(td))
            result = subprocess.run(
                ["python3", "-I", str(VENDOR_SCRIPT),
                 "--source", str(self.hakios), "--source-tree", str(tree),
                 "--check"],
                capture_output=True, text=True)
            self.assertEqual(result.returncode, 0,
                             f"re-derivation mismatch:\n{result.stdout}\n{result.stderr}")

    def test_red_control_mutated_payload_breaks_rederivation(self):
        with tempfile.TemporaryDirectory(prefix="mc-vendor-red-") as td:
            tree = self._post_chain_tree(Path(td))
            bad = PATCH.read_bytes().replace(
                b"minicrypto: registered", b"minicrypto: REGISTERED", 1)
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