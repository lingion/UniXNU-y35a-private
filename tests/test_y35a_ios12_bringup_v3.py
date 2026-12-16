"""M7 r208-ios12-bringup-v3: 53-patch chain = v2 + A53 icache coherency (51) + fb24 Device align (52)."""
import hashlib
import json
import subprocess
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
CI = ROOT / "ci"
V3 = CI / "native-build-manifest.r208-ios12-bringup-v3.json"
V3_PROV = CI / "native-source-provenance.r208-ios12-bringup-v3.json"
V2 = CI / "native-build-manifest.r208-ios12-bringup-v2.json"
V2_PROV = CI / "native-source-provenance.r208-ios12-bringup-v2.json"
V1 = CI / "native-build-manifest.r208-ios12-bringup-v1.json"
SYNC = ROOT / "scripts/y35a/sync_exp_manifest.py"
ICACHE = "patches/xnu/native-y35a-a53-icache-coherency-v1.patch"
FB24 = "patches/xnu/native-y35a-fb24-device-align-v1.patch"
SIMPLEFB = "patches/xnu/native-y35a-retained-simplefb-console-v1.patch"


def sha(p: Path) -> str:
    return hashlib.sha256(p.read_bytes()).hexdigest()


class IosBringupV3Test(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.m = json.loads(V3.read_text())
        cls.prov = json.loads(V3_PROV.read_text())
        cls.v2 = json.loads(V2.read_text())
        cls.v1 = json.loads(V1.read_text())

    def test_chain_is_v2_plus_51_52(self):
        p = self.m["patches"]
        self.assertEqual(len(p), 53)
        self.assertEqual([x["order"] for x in p], list(range(53)))
        self.assertEqual(p[:51], self.v2["patches"])
        self.assertEqual(p[51]["path"], ICACHE)
        self.assertEqual(p[52]["path"], FB24)
        for x in p:
            self.assertEqual(x["target_tree"], "xnu-source")
            self.assertEqual(sha(ROOT / x["path"]), x["sha256"], x["path"])

    def test_m7_bringup_metadata(self):
        b = self.m["m7_bringup"]
        self.assertEqual(b["name"], "r208-ios12-bringup-v3")
        self.assertEqual(b["base"], "r208-ios12-bringup-v2")
        self.assertEqual([(a["order"], a["patch"]) for a in b["adds"]],
                         [(51, Path(ICACHE).name), (52, Path(FB24).name)])
        self.assertEqual(b["adds"][0]["tmark"], [])
        self.assertEqual(b["adds"][1]["tmark"], ["0xE4"])
        self.assertEqual(b["order51_entry"], self.m["patches"][51])
        self.assertEqual(b["order52_entry"], self.m["patches"][52])
        # 0xE4 is the retained-simplefb milestone that order 52 unblocks; it stays in the chain.
        self.assertIn(SIMPLEFB, [x["path"] for x in self.m["patches"]])
        self.assertIn("Y35A_FB_MARK(0xE4)", (ROOT / SIMPLEFB).read_text())

    def test_icache_patch_content(self):
        t = (ROOT / ICACHE).read_text()
        self.assertIn("CleanPoU_DcacheRegion(vaddr, PAGE_SIZE);", t)
        self.assertIn("InvalidatePoU_Icache();", t)
        self.assertIn("LEXT(CleanPoC_DcacheRegion)", t)
        self.assertIn("LEXT(FlushPoC_DcacheRegion)", t)
        self.assertTrue(t.count("!(defined(XNU_Y35A_A53) && XNU_Y35A_A53)") >= 2)

    def test_fb24_patch_content(self):
        t = (ROOT / FB24).read_text()
        self.assertIn("volatile unsigned char *where;", t)
        self.assertIn("flags = VM_WIMG_WCOMB;", t)

    def test_provenance(self):
        self.assertEqual(self.m["source_provenance"], "ci/native-source-provenance.r208-ios12-bringup-v3.json")
        self.assertEqual(self.m["source_provenance_sha256"], sha(V3_PROV))
        self.assertEqual(self.prov["patches"], self.m["patches"])
        self.assertEqual(self.prov["m7_bringup"], self.m["m7_bringup"])
        self.assertEqual(self.m["source_ref"], "494ffe1c29d37ca720c37328feb83069c9641b67")

    def test_driver_pins_inherited_from_v2(self):
        for key in ("driver_artifact", "input_driver_artifact", "display_driver_artifact",
                    "external_driver_patches", "native_inputs", "build", "static_verification"):
            self.assertEqual(self.m[key], self.v2[key], key)
        self.assertEqual(self.m["input_driver_artifact"]["run_id"], 49825603528)
        self.assertEqual(self.m["display_driver_artifact"]["run_id"], 49825603811)
        self.assertNotIn("keystore_driver_artifact", self.m)

    def test_frozen_v1_v2_integrity(self):
        self.assertEqual(len(self.v1["patches"]), 50)
        self.assertEqual(len(self.v2["patches"]), 51)
        self.assertEqual(self.v2["m7_bringup"]["name"], "r208-ios12-bringup-v2")
        self.assertEqual(self.v2["source_provenance_sha256"], sha(V2_PROV))
        self.assertNotIn(ICACHE, [x["path"] for x in self.v2["patches"]])
        self.assertNotIn(FB24, [x["path"] for x in self.v2["patches"]])

    def test_sync_exp_manifest_check(self):
        r = subprocess.run([sys.executable, str(SYNC), "--repo-root", str(ROOT), "--manifest", str(V3),
                            "--provenance", str(V3_PROV), "--check"], capture_output=True, text=True)
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn("(53 patches)", r.stdout)


if __name__ == "__main__":
    unittest.main()
