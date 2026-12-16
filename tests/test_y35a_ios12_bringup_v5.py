"""M7 r208-ios12-bringup-v5: v4's 53-patch chain + order 53 A53 STXR/STLXR/STXP/STLXP Rs==WZR
EL0 emulation (TMARK 0xEF count, 0xF0..0xF3 pc/esr/instr/lr). v1/v2/v3/v4 stay frozen."""
import hashlib
import json
import re
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
CI = ROOT / "ci"
V5 = CI / "native-build-manifest.r208-ios12-bringup-v5.json"
V5_PROV = CI / "native-source-provenance.r208-ios12-bringup-v5.json"
V4 = CI / "native-build-manifest.r208-ios12-bringup-v4.json"
V4_PROV = CI / "native-source-provenance.r208-ios12-bringup-v4.json"
V3 = CI / "native-build-manifest.r208-ios12-bringup-v3.json"
V3_PROV = CI / "native-source-provenance.r208-ios12-bringup-v3.json"
V2 = CI / "native-build-manifest.r208-ios12-bringup-v2.json"
V2_PROV = CI / "native-source-provenance.r208-ios12-bringup-v2.json"
V1 = CI / "native-build-manifest.r208-ios12-bringup-v1.json"
V1_PROV = CI / "native-source-provenance.r208-ios12-bringup-v1.json"
SYNC = ROOT / "scripts/y35a/sync_exp_manifest.py"
STXR = "patches/xnu/native-y35a-a53-stxr-wzr-emul-v1.patch"
TMARKS = ["0xEF", "0xF0", "0xF1", "0xF2", "0xF3"]
V4_PROV_SHA = "ae4422a2027f"

# (asm, nbytes, pair, release); nbytes 0 => must NOT be decoded
CASES = [
    ("stxrb wzr, w0, [x9]", 1, 0, 0), ("stxrh wzr, w0, [x9]", 2, 0, 0),
    ("stxr wzr, w0, [x9]", 4, 0, 0), ("stxr wzr, x0, [x9]", 8, 0, 0),
    ("stlxrb wzr, w0, [x9]", 1, 0, 1), ("stlxrh wzr, w0, [x9]", 2, 0, 1),
    ("stlxr wzr, w0, [x9]", 4, 0, 1), ("stlxr wzr, x0, [x9]", 8, 0, 1),
    ("stxp wzr, w0, w1, [x9]", 8, 1, 0), ("stxp wzr, x0, x1, [x9]", 16, 1, 0),
    ("stlxp wzr, w0, w1, [x9]", 8, 1, 1), ("stlxp wzr, x0, x1, [x9]", 16, 1, 1),
    ("stxr wzr, w0, [sp]", 4, 0, 0), ("stlxp wzr, x3, x4, [sp]", 16, 1, 1),
    ("stxrb w0, w1, [x9]", 0, 0, 0), ("stxr w0, x1, [x9]", 0, 0, 0),
    ("stlxr w0, w1, [x9]", 0, 0, 0), ("stxp w0, x1, x2, [x9]", 0, 0, 0),
    ("stlxp w0, w1, w2, [x9]", 0, 0, 0), ("ldxr w0, [x9]", 0, 0, 0),
    ("ldxr x0, [x9]", 0, 0, 0), ("ldxrb w0, [x9]", 0, 0, 0),
    ("ldaxr x0, [x9]", 0, 0, 0), ("ldxp x0, x1, [x9]", 0, 0, 0),
    ("ldaxp w0, w1, [x9]", 0, 0, 0), ("stlr x0, [x9]", 0, 0, 0),
    ("ldar x0, [x9]", 0, 0, 0),
]


def sha(p: Path) -> str:
    return hashlib.sha256(p.read_bytes()).hexdigest()


def added_lines(patch: Path):
    return [l[1:] for l in patch.read_bytes().decode("utf-8", "replace").splitlines() if l.startswith("+") and not l.startswith("+++")]


class IosBringupV5Test(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.m = json.loads(V5.read_text())
        cls.prov = json.loads(V5_PROV.read_text())
        cls.v4 = json.loads(V4.read_text())
        cls.v3 = json.loads(V3.read_text())
        cls.v2 = json.loads(V2.read_text())
        cls.v1 = json.loads(V1.read_text())

    def test_chain_locks_54(self):
        p = self.m["patches"]
        self.assertEqual(len(p), 54)
        self.assertEqual([x["order"] for x in p], list(range(54)))
        self.assertEqual(p[:53], self.v4["patches"])
        self.assertEqual(p[53], {"order": 53, "path": STXR, "sha256": sha(ROOT / STXR),
                                 "target_tree": "xnu-source"})
        for x in p:
            self.assertEqual(x["target_tree"], "xnu-source")
            self.assertEqual(sha(ROOT / x["path"]), x["sha256"], x["path"])

    def test_m7_bringup_metadata(self):
        b = self.m["m7_bringup"]
        self.assertEqual(b["name"], "r208-ios12-bringup-v5")
        self.assertEqual(b["base"], "r208-ios12-bringup-v4")
        self.assertEqual(b["adds"], [STXR])
        self.assertEqual(b["patch_count"], 54)
        self.assertEqual(b["tmarks"], TMARKS)
        self.assertEqual(b["order51_entry"], self.m["patches"][51])
        self.assertEqual(b["order52_entry"], self.m["patches"][52])
        self.assertEqual(b["order53_entry"], self.m["patches"][53])
        self.assertEqual(b["driver_pins"], self.v4["m7_bringup"]["driver_pins"])

    def test_provenance(self):
        self.assertEqual(self.m["source_provenance"], "ci/native-source-provenance.r208-ios12-bringup-v5.json")
        self.assertEqual(self.m["source_provenance_sha256"], sha(V5_PROV))
        self.assertEqual(self.prov["patches"], self.m["patches"])
        self.assertEqual(self.prov["m7_bringup"], self.m["m7_bringup"])
        self.assertEqual(self.m["source_ref"], self.v4["source_ref"])

    def test_all_four_driver_pins_inherited_from_v4(self):
        for key in ("driver_artifact", "input_driver_artifact", "display_driver_artifact",
                    "keystore_driver_artifact", "external_driver_patches", "native_inputs", "build",
                    "static_verification", "apfs_preroot_provider", "data_mount", "phase_a_amfi",
                    "prelink_abi", "libpthread"):
            self.assertEqual(self.m[key], self.v4[key], key)

    def test_patch_guard_and_tmarks(self):
        text = (ROOT / STXR).read_text()
        self.assertIn("+++ b/osfmk/arm64/sleh.c", text)
        add = added_lines(ROOT / STXR)
        self.assertGreaterEqual(sum("#if defined(XNU_Y35A_A53) && XNU_Y35A_A53" in l for l in add), 3)
        self.assertEqual(sum("#if" in l for l in add), sum("#endif" in l for l in add))
        slots = {int(s, 16) for s in re.findall(r"Y35A_STX_TMARK\((0x[0-9A-F]+)\)", "\n".join(add))}
        self.assertEqual(slots, {int(t, 16) for t in TMARKS})
        joined = "\n".join(add)
        self.assertIn("0xF000ULL", joined)
        self.assertIn('"dmb ish"', joined)
        self.assertIn("copyout(", joined)
        self.assertIn("get_saved_state_pc(state) + 4", joined)
        for other in self.m["patches"][:53]:
            otext = "\n".join(added_lines(ROOT / other["path"]))
            for t in ("0xEF)", "0xF0)", "0xF1)", "0xF2)", "0xF3)"):
                self.assertNotIn("8ULL * " + t, otext, other["path"])

    def test_frozen_v1_v2_v3_v4(self):
        self.assertEqual(len(self.v1["patches"]), 50)
        self.assertEqual(len(self.v2["patches"]), 51)
        self.assertEqual(len(self.v3["patches"]), 53)
        self.assertEqual(len(self.v4["patches"]), 53)
        self.assertEqual(self.v4["m7_bringup"]["name"], "r208-ios12-bringup-v4")
        self.assertTrue(self.v4["source_provenance_sha256"].startswith(V4_PROV_SHA))
        for m, pv in ((self.v1, V1_PROV), (self.v2, V2_PROV), (self.v3, V3_PROV), (self.v4, V4_PROV)):
            self.assertEqual(m["source_provenance_sha256"], sha(pv))
            self.assertNotIn(STXR, [x["path"] for x in m["patches"]])

    @unittest.skipUnless(shutil.which("clang") and sys.platform == "darwin", "needs clang -arch arm64")
    def test_decoder_masks_against_clang_opcodes(self):
        add = "\n".join(added_lines(ROOT / STXR))
        start = add.index("#define Y35A_STX_SINGLE_MASK")
        dec = add[start:add.index("static uint64_t", start)]
        dec = re.sub(r"#define Y35A_STX_TMARK\(slot\) \\\n[^\n]*\n", "", dec)
        with tempfile.TemporaryDirectory() as td:
            t = Path(td)
            (t / "s.s").write_text("\t.text\n" + "".join(f"\t{c[0]}\n" for c in CASES))
            subprocess.run(["clang", "-arch", "arm64", "-c", str(t / "s.s"), "-o", str(t / "s.o")], check=True)
            dis = subprocess.run(["xcrun", "llvm-objdump", "-d", str(t / "s.o")], check=True,
                                 capture_output=True, text=True).stdout
            words = ["".join(reversed(m.group(1).split())) for m in
                     re.finditer(r"^\s+[0-9a-f]+:\s+((?:[0-9a-f]{2} ){4})", dis, re.M)]
            self.assertEqual(len(words), len(CASES))
            src = ("#include <stdint.h>\n#include <stdio.h>\n#include <stdlib.h>\n" + dec +
                   "int main(int c, char **v) { int p, r; int i; for (i = 1; i < c; i++) {"
                   " unsigned n = y35a_stx_wzr_decode((uint32_t)strtoul(v[i], NULL, 16), &p, &r);"
                   " printf(\"%u %d %d\\n\", n, n ? p : 0, n ? r : 0); } return 0; }\n")
            (t / "d.c").write_text(src)
            subprocess.run(["clang", "-Wall", "-Wextra", "-Werror", "-O2", str(t / "d.c"), "-o", str(t / "d")],
                           check=True)
            out = subprocess.run([str(t / "d")] + words, check=True, capture_output=True, text=True).stdout
        got = [tuple(int(x) for x in ln.split()) for ln in out.splitlines()]
        self.assertEqual(got, [(c[1], c[2], c[3]) for c in CASES])

    def test_sync_exp_manifest_check(self):
        r = subprocess.run([sys.executable, str(SYNC), "--repo-root", str(ROOT), "--manifest", str(V5),
                            "--provenance", str(V5_PROV), "--check"], capture_output=True, text=True)
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn("(54 patches)", r.stdout)


if __name__ == "__main__":
    unittest.main()
