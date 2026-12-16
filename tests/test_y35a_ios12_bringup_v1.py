"""M7 r208-ios12-bringup-v1: lock patch chain, TMARK slots and InputBundle wiring."""
import hashlib
import json
import re
import subprocess
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
M7 = ROOT / "ci/native-build-manifest.r208-ios12-bringup-v1.json"
EXP47 = ROOT / "ci/native-build-manifest.r208-exp47-libpthread-v1.json"
RNB = ROOT / "scripts/ci/run_native_build.py"
WF = ROOT / ".github/workflows/unixnu-native-build.yml"
TMARK_RE = re.compile(r"^\+.*Y35A_TMARK\((0x[0-9A-Fa-f]+)\)", re.M)


def sha(p: Path) -> str:
    return hashlib.sha256(p.read_bytes()).hexdigest()


class IosBringupV1Test(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.m = json.loads(M7.read_text())
        cls.base = json.loads(EXP47.read_text())

    def test_patch_chain_is_exp47_with_v4_and_simplefb(self):
        p, b = self.m["patches"], self.base["patches"]
        self.assertEqual(len(p), 50)
        self.assertEqual([x["order"] for x in p], list(range(50)))
        self.assertEqual(p[4]["path"], "patches/xnu/native-y35a-tf-emmc-root-fallback-v4.patch")
        self.assertEqual(p[48]["path"], "patches/xnu/native-y35a-retained-simplefb-console-v1.patch")
        self.assertEqual(p[49]["path"], "patches/xnu/native-y35a-ios12-targettype-fallback-v1.patch")
        for i in range(48):
            if i != 4:
                self.assertEqual(p[i]["path"], b[i]["path"])
        self.assertNotIn("root-fallback-v3", json.dumps(p))
        for x in p:
            self.assertEqual(sha(ROOT / x["path"]), x["sha256"], x["path"])

    def test_provenance_binding(self):
        prov = ROOT / self.m["source_provenance"]
        self.assertEqual(prov.name, "native-source-provenance.r208-ios12-bringup-v1.json")
        self.assertEqual(sha(prov), self.m["source_provenance_sha256"])

    def test_zero_tmark_collisions(self):
        owner = {}
        for x in self.m["patches"]:
            for slot in set(int(s, 16) for s in TMARK_RE.findall((ROOT / x["path"]).read_text(encoding="latin-1"))):
                self.assertNotIn(slot, owner, f"TMARK {slot:#x} in {x['path']} and {owner.get(slot)}")
                owner[slot] = x["path"]
        simplefb = {s for s, o in owner.items() if "simplefb" in o}
        self.assertTrue(simplefb <= {0xE2, 0xE3, 0xE4}, simplefb)

    def test_sync_exp_manifest_check(self):
        r = subprocess.run([sys.executable, str(ROOT / "scripts/y35a/sync_exp_manifest.py"),
                            "--repo-root", str(ROOT), "--manifest", str(M7), "--check"],
                           capture_output=True, text=True)
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn("RESULT PASS", r.stdout)

    def test_input_driver_artifact_pin(self):
        ida = self.m["input_driver_artifact"]
        self.assertEqual(ida["name"], "r208-input-bundle-49784880654")
        self.assertEqual(ida["run_id"], 49784880654)
        self.assertEqual(ida["archive"]["sha256"],
                         "d978d9a763778019e8f260ca134305eb9f4071c39804ecaf29d3219b2bfb7fdd")
        self.assertEqual(ida["bundle_manifest"]["sha256"],
                         "afec085b989de2b524cf3587e0bedfeac65433298738aa76d6efd44925065f55")

    def test_frozen_manifests_have_no_input_driver(self):
        for f in (ROOT / "ci").glob("native-build-manifest.r208-exp4*.json"):
            self.assertNotIn("input_driver_artifact", json.loads(f.read_text()), f.name)

    def test_run_native_build_input_driver_wiring(self):
        s = RNB.read_text()
        self.assertIn('"--input-driver-archive", type=Path, action="append"', s)
        self.assertIn('"--input-driver-manifest", type=Path', s)
        self.assertIn("--input-driver-* given but manifest has no input_driver_artifact block", s)
        self.assertIn('command.extend(["--input-driver-archive"', s)
        self.assertIn('command.extend(["--input-driver-manifest"', s)

    def test_workflow_input_driver_is_optional(self):
        w = WF.read_text()
        self.assertIn("m.get('input_driver_artifact') is not None", w)
        self.assertEqual(w.count('${INPUT_DRIVER_ARCHIVE:+--input-driver-archive "$INPUT_DRIVER_ARCHIVE"}'), 2)
        self.assertEqual(w.count('${INPUT_DRIVER_MANIFEST:+--input-driver-manifest "$INPUT_DRIVER_MANIFEST"}'), 2)


if __name__ == "__main__":
    unittest.main()
