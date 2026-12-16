"""M7 r208-ios12-bringup-v6: v5's 54-patch chain + order 54 A53 ARMv8.0 Crypto/CRC32 EL0
trap-and-emulate (24 instructions, TMARK 0xF4 count) and ID_AA64ISAR0_EL1-gated commpage /
hw.optional capability masking. v1..v5 stay frozen."""
import hashlib
import json
import platform
import re
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
CI = ROOT / "ci"
V6 = CI / "native-build-manifest.r208-ios12-bringup-v6.json"
V6_PROV = CI / "native-source-provenance.r208-ios12-bringup-v6.json"
FROZEN = {n: (CI / f"native-build-manifest.r208-ios12-bringup-v{n}.json",
              CI / f"native-source-provenance.r208-ios12-bringup-v{n}.json") for n in range(1, 6)}
FROZEN_COUNTS = {1: 50, 2: 51, 3: 53, 4: 53, 5: 54}
V5_PROV_SHA = "954e195830fa"
SYNC = ROOT / "scripts/y35a/sync_exp_manifest.py"
CRYPTO = "patches/xnu/native-y35a-a53-crypto-emul-v1.patch"
STXR = "patches/xnu/native-y35a-a53-stxr-wzr-emul-v1.patch"
HEADER = "osfmk/arm64/y35a_crypto_emul.h"
HARNESS = ROOT / "tests/data/y35a_crypto_emul_test.c"
OPS_ASM = ROOT / "tests/data/y35a_crypto_emul_ops.s"
TMARKS = ["0xEF", "0xF0", "0xF1", "0xF2", "0xF3", "0xF4"]
HAVE_CLANG = bool(shutil.which("clang")) and sys.platform == "darwin"


def sha(p: Path) -> str:
    return hashlib.sha256(p.read_bytes()).hexdigest()


def added_lines(patch: Path):
    return [l[1:] for l in patch.read_bytes().decode("utf-8", "replace").splitlines()
            if l.startswith("+") and not l.startswith("+++")]


def file_from_patch(patch: Path, path: str) -> str:
    """Body of a file the patch creates (new file, --- /dev/null)."""
    text = patch.read_text()
    start = text.index(f"+++ b/{path}\n")
    nxt = text.find("\ndiff --git ", start)
    hunk = text[start:nxt if nxt != -1 else len(text)].splitlines()[1:]
    return "".join(l[1:] + "\n" for l in hunk if l.startswith("+"))


class IosBringupV6Test(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.m = json.loads(V6.read_text())
        cls.prov = json.loads(V6_PROV.read_text())
        cls.frozen = {n: json.loads(p[0].read_text()) for n, p in FROZEN.items()}
        cls.v5 = cls.frozen[5]

    def test_chain_locks_55(self):
        p = self.m["patches"]
        self.assertEqual(len(p), 55)
        self.assertEqual([x["order"] for x in p], list(range(55)))
        self.assertEqual(p[:54], self.v5["patches"])
        self.assertEqual(p[53]["path"], STXR)
        self.assertEqual(p[54], {"order": 54, "path": CRYPTO, "sha256": sha(ROOT / CRYPTO),
                                 "target_tree": "xnu-source"})
        for x in p:
            self.assertEqual(sha(ROOT / x["path"]), x["sha256"], x["path"])

    def test_m7_bringup_metadata(self):
        b = self.m["m7_bringup"]
        self.assertEqual(b["name"], "r208-ios12-bringup-v6")
        self.assertEqual(b["base"], "r208-ios12-bringup-v5")
        self.assertEqual(b["adds"], [CRYPTO])
        self.assertEqual(b["patch_count"], 55)
        self.assertEqual(b["tmarks"], TMARKS)
        self.assertEqual(b["tmark_roles"]["0xF4"], "crypto_crc32_emul_count")
        for t in TMARKS[:-1]:
            self.assertEqual(b["tmark_roles"][t], self.v5["m7_bringup"]["tmark_roles"][t])
        for o in (51, 52, 53, 54):
            self.assertEqual(b[f"order{o}_entry"], self.m["patches"][o])
        self.assertEqual(b["driver_pins"], self.v5["m7_bringup"]["driver_pins"])
        self.assertEqual(b["crypto_emul"]["instructions"], 24)
        self.assertEqual(sum(b["crypto_emul"]["classes"].values()), 24)

    def test_provenance(self):
        self.assertEqual(self.m["source_provenance"], "ci/native-source-provenance.r208-ios12-bringup-v6.json")
        self.assertEqual(self.m["source_provenance_sha256"], sha(V6_PROV))
        self.assertEqual(self.prov["patches"], self.m["patches"])
        self.assertEqual(self.prov["m7_bringup"], self.m["m7_bringup"])
        self.assertEqual(self.m["source_ref"], self.v5["source_ref"])

    def test_commit_e2_driver_pins_inherited(self):
        for key in ("driver_artifact", "input_driver_artifact", "display_driver_artifact",
                    "keystore_driver_artifact", "external_driver_patches", "native_inputs", "build",
                    "static_verification", "apfs_preroot_provider", "data_mount", "phase_a_amfi",
                    "prelink_abi", "libpthread", "exp47_experiment"):
            self.assertEqual(self.m.get(key), self.v5.get(key), key)

    def test_frozen_v1_to_v5(self):
        for n, (mp, pp) in FROZEN.items():
            m = self.frozen[n]
            self.assertEqual(len(m["patches"]), FROZEN_COUNTS[n], n)
            self.assertEqual(m["m7_bringup"]["name"], f"r208-ios12-bringup-v{n}")
            self.assertEqual(m["source_provenance_sha256"], sha(pp), n)
            self.assertNotIn(CRYPTO, [x["path"] for x in m["patches"]], n)
        self.assertTrue(self.v5["source_provenance_sha256"].startswith(V5_PROV_SHA))

    def test_patch_guard_tmark_and_integer_only(self):
        text = (ROOT / CRYPTO).read_text()
        for f in ("osfmk/arm64/sleh.c", "osfmk/arm/commpage/commpage.c", HEADER):
            self.assertIn(f"+++ b/{f}", text)
        add = added_lines(ROOT / CRYPTO)
        joined = "\n".join(add)
        # commpage gets its own guard; the sleh.c hunk lands inside the v5 STXR patch's
        # existing XNU_Y35A_A53 block (anchored on y35a_stx_wzr_emulate).
        self.assertGreaterEqual(joined.count("#if defined(XNU_Y35A_A53) && XNU_Y35A_A53"), 1)
        self.assertIn("@@ y35a_stx_wzr_emulate(", text)
        self.assertIn("#if defined(XNU_Y35A_A53) && XNU_Y35A_A53", (ROOT / STXR).read_text())
        sleh = [l for l in add if "Y35A_STX_TMARK(" in l]
        self.assertEqual(re.findall(r"Y35A_STX_TMARK\((0x[0-9A-F]+)\)", "\n".join(sleh)), ["0xF4"])
        self.assertIn("__atomic_fetch_add(&Y35A_STX_TMARK(0xF4)", joined)
        self.assertIn("get_saved_state_pc(state) + 4", joined)
        self.assertIn("machine.uNeon", joined)
        self.assertIn("ARM_NEON_SAVED_STATE64", joined)
        self.assertIn("ID_AA64ISAR0_EL1", joined)
        for bit in ("kHasARMv8Crypto", "kHasARMv8Crc32", "kHasARMv81Atomics", "gARMv8Crc32", "gARMv81Atomics"):
            self.assertIn(bit, joined)
        # v5 fallback diagnostics (0xF0..0xF3) are untouched: no removed lines.
        self.assertFalse([l for l in text.splitlines() if l.startswith("-") and not l.startswith("---")])
        hdr = file_from_patch(ROOT / CRYPTO, HEADER)
        code = re.sub(r"/\*.*?\*/", "", hdr, flags=re.S)
        for bad in (r"\bfloat\b", r"\bdouble\b", "arm_neon.h", "__asm__", "uint8x16", "vld1"):
            self.assertIsNone(re.search(bad, code), bad)

    @unittest.skipUnless(HAVE_CLANG, "needs clang")
    def test_emulator_kernel_flags_emit_no_fp_simd(self):
        with tempfile.TemporaryDirectory() as td:
            t = Path(td)
            (t / "arm64").mkdir()
            (t / "arm64/y35a_crypto_emul.h").write_text(file_from_patch(ROOT / CRYPTO, HEADER))
            (t / "k.c").write_text(
                "#include <stdint.h>\n#include <arm64/y35a_crypto_emul.h>\n"
                "void v(int o,uint64_t*d,const uint64_t*n,const uint64_t*m){y35a_ce_exec_vec(o,d,n,m);}\n"
                "uint32_t c(int o,uint32_t a,uint64_t x){return y35a_ce_crc(o,a,x);}\n"
                "int dd(uint32_t w){return y35a_ce_decode(w);}\n")
            subprocess.run(["clang", "-arch", "arm64", "-O2", "-mkernel", "-mgeneral-regs-only",
                            "-ffreestanding", "-Wall", "-Wextra", "-Werror", "-Wconversion",
                            "-Wsign-conversion", "-Wshadow", "-I", str(t), "-S", str(t / "k.c"),
                            "-o", str(t / "k.s")], check=True)
            asm = (t / "k.s").read_text()
        insns = [l for l in asm.splitlines() if l.startswith("\t") and not l.startswith("\t.")]
        self.assertTrue(insns)
        self.assertFalse([l for l in insns if re.search(r"\b[qvdsbh]\d+\b|\b(aes|pmull|sha1|sha256|crc32)", l)])

    @unittest.skipUnless(HAVE_CLANG, "needs clang")
    def test_opcode_vectors_and_differential(self):
        with tempfile.TemporaryDirectory() as td:
            t = Path(td)
            (t / "arm64").mkdir()
            (t / "arm64/y35a_crypto_emul.h").write_text(file_from_patch(ROOT / CRYPTO, HEADER))
            subprocess.run(["clang", "-arch", "arm64", "-march=armv8-a+crypto+crc", "-c", str(OPS_ASM),
                            "-o", str(t / "ops.o")], check=True)
            dis = subprocess.run(["xcrun", "llvm-objdump", "-d", str(t / "ops.o")], check=True,
                                 capture_output=True, text=True).stdout
            words = ["".join(reversed(m.group(1).split())) for m in
                     re.finditer(r"^\s+[0-9a-f]+:\s+((?:[0-9a-f]{2} ){4})", dis, re.M)]
            self.assertEqual(words[0], "4e284887")   # aese v7.16b, v4.16b
            self.assertEqual(words[2], "4e286887")   # aesmc v7.16b, v4.16b
            # The brief's 0x4e2868e7 is aesmc v7.16b, v7.16b (Rn=7), kept as an extra reference.
            self.assertIn("4e2868e7", words[24:])
            (t / "words.txt").write_text("\n".join(words[:24]) + "\n")
            cflags = ["-Wall", "-Wextra", "-Werror", "-fsanitize=address,undefined",
                      "-fno-sanitize-recover=all", "-I", str(t)]
            native = platform.machine() == "arm64"
            if native:
                cflags += ["-march=armv8-a+crypto+crc"]
            subprocess.run(["clang"] + cflags + [str(HARNESS), "-o", str(t / "h")], check=True)
            r = subprocess.run([str(t / "h"), str(t / "words.txt")], capture_output=True, text=True)
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn("PASS (0 failures)", r.stdout)
        self.assertIn("decode: 24 positive", r.stdout)
        if native:
            m = re.search(r"hardware differential: (\d+) cases, (\d+) mismatches", r.stdout)
            self.assertIsNotNone(m, r.stdout)
            self.assertGreaterEqual(int(m.group(1)), 1000)
            self.assertEqual(int(m.group(2)), 0)

    def test_sync_exp_manifest_check(self):
        r = subprocess.run([sys.executable, str(SYNC), "--repo-root", str(ROOT), "--manifest", str(V6),
                            "--provenance", str(V6_PROV), "--check"], capture_output=True, text=True)
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn("(55 patches)", r.stdout)


if __name__ == "__main__":
    unittest.main()
