"""M7 r208-ios12-bringup-v2: 51-patch chain, Phase-C InputBundle, DisplayBundle, runner choice."""
import hashlib
import json
import re
import subprocess
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
V2 = ROOT / "ci/native-build-manifest.r208-ios12-bringup-v2.json"
V2_PROV = ROOT / "ci/native-source-provenance.r208-ios12-bringup-v2.json"
V1 = ROOT / "ci/native-build-manifest.r208-ios12-bringup-v1.json"
WF = ROOT / ".github/workflows/unixnu-native-build.yml"
SYNC = ROOT / "scripts/y35a/sync_exp_manifest.py"
SANDBOX = "patches/xnu/native-y35a-sandbox-allow-stub-v1.patch"
HEAD_D = "7d0f5a57cd829f153c53be7ad57a8f75895778c8"
TMARK_RE = re.compile(r"^\+.*Y35A_(?:SBX_)?TMARK\((0x[0-9A-Fa-f]+)\)", re.M)


def sha(p: Path) -> str:
    return hashlib.sha256(p.read_bytes()).hexdigest()


class IosBringupV2Test(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.m = json.loads(V2.read_text())
        cls.v1 = json.loads(V1.read_text())
        cls.wf = WF.read_text()

    def test_chain_is_v1_plus_sandbox_stub(self):
        p, b = self.m["patches"], self.v1["patches"]
        self.assertEqual(len(b), 50)
        self.assertEqual(len(p), 51)
        self.assertEqual([x["order"] for x in p], list(range(51)))
        self.assertEqual(p[:50], b)
        self.assertEqual(p[50]["path"], SANDBOX)
        self.assertEqual(p[50]["target_tree"], "xnu-source")
        for x in p:
            self.assertEqual(sha(ROOT / x["path"]), x["sha256"], x["path"])

    def test_sandbox_stub_tmarks(self):
        text = (ROOT / SANDBOX).read_text()
        marks = {m.upper().replace("0X", "0x") for m in TMARK_RE.findall(text)}
        self.assertTrue({"0xEB", "0xEC"} <= marks, marks)
        self.assertEqual(self.m["m7_bringup"]["adds"][0]["tmark"], ["0xEB", "0xEC"])
        self.assertEqual(self.m["m7_bringup"]["base"], "r208-ios12-bringup-v1")

    def test_static_verification_and_provenance(self):
        self.assertEqual(self.m["static_verification"]["script"], "scripts/ci/verify_r208_native_kernel_v3.py")
        self.assertEqual(self.m["source_provenance"], "ci/native-source-provenance.r208-ios12-bringup-v2.json")
        self.assertEqual(self.m["source_provenance_sha256"], sha(V2_PROV))
        self.assertEqual(json.loads(V2_PROV.read_text())["patches"], self.m["patches"])

    def test_input_driver_artifact_pinned_to_phasec(self):
        a = self.m["input_driver_artifact"]
        self.assertEqual(a["run_id"], 49825603528)
        self.assertEqual(a["artifact_id"], 17013516093)
        self.assertEqual(a["name"], "r208-input-bundle-49825603528")
        self.assertEqual(a["head_sha"], HEAD_D)
        self.assertEqual(a["artifact_zip_digest"],
                         "sha256:0e436987dae46f90af5d38e3a85a709ef57628ff9c46a0c15bf998e35a128625")
        self.assertEqual(a["archive"], {"name": "libQcomInput.a", "path": "libQcomInput.a",
                                        "sha256": "429842b81f1b3d0cc16fa108f596d33a222e2112d39e16c237d1f407fe03c7ab",
                                        "size": 76488})
        self.assertEqual(a["bundle_manifest"]["sha256"],
                         "3effee143a1525f38834b4e2fde2cacd51044616fdd56b03eceec48776d2def4")

    def test_display_driver_artifact_pinned(self):
        a = self.m["display_driver_artifact"]
        self.assertEqual(a["run_id"], 49825603811)
        self.assertEqual(a["artifact_id"], 17013517089)
        self.assertEqual(a["name"], "r208-display-bundle-49825603811")
        self.assertEqual(a["head_sha"], HEAD_D)
        self.assertEqual(a["artifact_zip_digest"],
                         "sha256:18a27f6f9a545edfdb717fd25a740d240ed7f63bff1a6e1d3cf828c402f69cd4")
        self.assertEqual(a["archive"], {"name": "libQcomDisplay.a", "path": "libQcomDisplay.a",
                                        "sha256": "487a0c4a8b4eddd6b634db1b17dd5a0fc368d46b392481e2b89328c807539573",
                                        "size": 38440})
        self.assertEqual(a["bundle_manifest"]["sha256"],
                         "0b02553f55e06ef840803d81f08b58ca87f4aaab630ea8ab74bd57d30f4935d3")

    def test_v1_untouched_shape(self):
        self.assertNotIn("display_driver_artifact", self.v1)
        self.assertEqual(self.v1["input_driver_artifact"]["run_id"], 49784880654)

    def test_sync_exp_manifest_check(self):
        r = subprocess.run([sys.executable, str(SYNC), "--repo-root", str(ROOT), "--manifest", str(V2), "--check"],
                           capture_output=True, text=True)
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn("(51 patches)", r.stdout)

    def test_workflow_runner_choice(self):
        block = self.wf.split("      runner:\n", 1)[1].split("\npermissions:", 1)[0]
        self.assertIn("required: false", block)
        self.assertIn("default: macos-15\n", block)
        self.assertIn("type: choice", block)
        self.assertEqual(re.findall(r"^\s+- (macos-[\w-]+)$", block, re.M), ["macos-15", "macos-15-intel"])
        self.assertIn("runs-on: ${{ inputs.runner || 'macos-15' }}", self.wf)
        self.assertNotIn("runs-on: macos-15\n", self.wf)

    def test_workflow_passes_input_and_display_flags(self):
        for flag in ("--input-driver-archive", "--input-driver-manifest",
                     "--display-driver-archive", "--display-driver-manifest"):
            self.assertEqual(self.wf.count(flag), 2, flag)


if __name__ == "__main__":
    unittest.main()
