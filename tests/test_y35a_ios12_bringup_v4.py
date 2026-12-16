"""M7 r208-ios12-bringup-v4: v3's 53-patch chain + full Commit E-2 4-bundle driver pins
(TF storage, Phase-C input, Display+IOSurface 0xED, KeyStore 0xEE). v1/v2/v3 stay frozen."""
import hashlib
import json
import subprocess
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
CI = ROOT / "ci"
V4 = CI / "native-build-manifest.r208-ios12-bringup-v4.json"
V4_PROV = CI / "native-source-provenance.r208-ios12-bringup-v4.json"
V3 = CI / "native-build-manifest.r208-ios12-bringup-v3.json"
V3_PROV = CI / "native-source-provenance.r208-ios12-bringup-v3.json"
V2 = CI / "native-build-manifest.r208-ios12-bringup-v2.json"
V2_PROV = CI / "native-source-provenance.r208-ios12-bringup-v2.json"
V1 = CI / "native-build-manifest.r208-ios12-bringup-v1.json"
V1_PROV = CI / "native-source-provenance.r208-ios12-bringup-v1.json"
SYNC = ROOT / "scripts/y35a/sync_exp_manifest.py"
ICACHE = "patches/xnu/native-y35a-a53-icache-coherency-v1.patch"
FB24 = "patches/xnu/native-y35a-fb24-device-align-v1.patch"
E2_HEAD = "4128331185fa6cc7f10c073fd4e08a43c21b6b57"
BRANCH = "codex/unixnu-ci-package-v2"



def sha(p: Path) -> str:
    return hashlib.sha256(p.read_bytes()).hexdigest()


class IosBringupV4Test(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.m = json.loads(V4.read_text())
        cls.prov = json.loads(V4_PROV.read_text())
        cls.v3 = json.loads(V3.read_text())
        cls.v2 = json.loads(V2.read_text())
        cls.v1 = json.loads(V1.read_text())

    def test_chain_is_exact_v3_53(self):
        p = self.m["patches"]
        self.assertEqual(len(p), 53)
        self.assertEqual([x["order"] for x in p], list(range(53)))
        self.assertEqual(p, self.v3["patches"])
        self.assertEqual(p[51]["path"], ICACHE)
        self.assertEqual(p[52]["path"], FB24)
        for x in p:
            self.assertEqual(x["target_tree"], "xnu-source")
            self.assertEqual(sha(ROOT / x["path"]), x["sha256"], x["path"])

    def test_m7_bringup_metadata(self):
        b = self.m["m7_bringup"]
        self.assertEqual(b["name"], "r208-ios12-bringup-v4")
        self.assertEqual(b["base"], "r208-ios12-bringup-v3")
        self.assertEqual(b["adds"], [])
        self.assertEqual(b["patch_count"], 53)
        self.assertEqual(b["order51_entry"], self.m["patches"][51])
        self.assertEqual(b["order52_entry"], self.m["patches"][52])
        pins = b["driver_pins"]
        self.assertEqual(pins["commit"], E2_HEAD)
        self.assertEqual((pins["storage_run_id"], pins["input_run_id"], pins["display_run_id"],
                          pins["keystore_run_id"]), (49857590893, 49857591071, 49857591191, 49857591222))
        self.assertEqual(pins["tmarks"], {"display_iosurface": "0xED", "keystore": "0xEE"})

    def test_provenance(self):
        self.assertEqual(self.m["source_provenance"], "ci/native-source-provenance.r208-ios12-bringup-v4.json")
        self.assertEqual(self.m["source_provenance_sha256"], sha(V4_PROV))
        self.assertEqual(self.prov["patches"], self.m["patches"])
        self.assertEqual(self.prov["m7_bringup"], self.m["m7_bringup"])
        self.assertEqual(self.m["source_ref"], self.v3["source_ref"])

    def _common(self, pin, name, run, aid, size, digest, wf, archive, asha, asize, bsha):
        self.assertEqual(pin["name"], name)
        self.assertEqual(pin["run_id"], run)
        self.assertEqual(pin["artifact_id"], aid)
        self.assertEqual(pin["artifact_size_bytes"], size)
        self.assertEqual(pin["artifact_zip_digest"], digest)
        self.assertEqual(pin["head_sha"], E2_HEAD)
        self.assertEqual(pin["head_branch"], BRANCH)
        self.assertEqual(pin["workflow_name"], wf)
        self.assertEqual(pin["archive"], {"name": archive, "path": archive, "sha256": asha, "size": asize})
        self.assertEqual(pin["bundle_manifest"], {"path": "driver-bundle.json", "sha256": bsha})

    def test_input_pin(self):
        self._common(self.m["input_driver_artifact"], "r208-input-bundle-49857591071", 49857591071,
                     17029035497, 28479,
                     "sha256:411dc1c4c7ce921cdfef048713022e648a5615420c11a1d44327a4ac6ecdc82d",
                     "R208 input validation", "libQcomInput.a",
                     "429842b81f1b3d0cc16fa108f596d33a222e2112d39e16c237d1f407fe03c7ab", 76488,
                     "3effee143a1525f38834b4e2fde2cacd51044616fdd56b03eceec48776d2def4")

    def test_display_iosurface_pin(self):
        pin = self.m["display_driver_artifact"]
        self._common(pin, "r208-display-bundle-49857591191", 49857591191, 17028655806, 34508,
                     "sha256:39b9f28b684ff140fadba3286552e8c07435bd8f705d8bce7f370311a8ea93eb",
                     "R208 display validation", "libQcomDisplay.a",
                     "17a12c5bb53b2196fa0cd9d1a6477427f2997b18459c82a6c94b2969fc07b880", 97728,
                     "88cc4de2502b3da53f9c5188b4966e594e7d68f8ecafab5dd2eca2ecce4f9ac8")
        self.assertEqual(pin["components"], ["QcomDisplay", "QcomIOSurface"])

    def test_keystore_pin(self):
        pin = self.m["keystore_driver_artifact"]
        self._common(pin, "r208-keystore-bundle-49857591222", 49857591222, 17028149020, 9634,
                     "sha256:d480724048e46158a316e2ea81254e1a8efd9c8aa9bd508e88ef4f80e48397da",
                     "R208 keystore validation", "libQcomKeyStore.a",
                     "11e2329176b4645c276826cddbc1e9849c461a32d336b1d61be19ae3166010b6", 29224,
                     "691f65fb6639f7be79d0d1f16862c302512f1398948c0a44c1339cad92c0453f")
        self.assertEqual(pin["components"], ["QcomKeyStore"])

    def test_storage_pin(self):
        d = self.m["driver_artifact"]
        self.assertEqual(d["run_id"], 49857590893)
        self.assertEqual(d["name"], "r208-native-storage-drivers-49857590893")
        self.assertEqual(d["artifact_id"], 17029740582)
        self.assertEqual(d["artifact_size_bytes"], 426934)
        self.assertEqual(d["artifact_zip_digest"],
                         "sha256:369e4c35c49a06d2469923a1558c65e318f78c849b6eef6f56f16ad4aba50155")
        self.assertEqual(d["bundle_manifest_sha256"],
                         "49425a7d866f82d2677022511183e11dd727928d239c03bd624f5227c7663265")
        self.assertEqual((d["head_sha"], d["head_branch"]), (E2_HEAD, BRANCH))
        self.assertEqual(d["ci_provenance"]["run_id"], 49857590893)
        self.assertEqual(d["ci_provenance"]["head_sha"], E2_HEAD)
        self.assertEqual(d["archive"]["sha256"], d["sha256"])
        self.assertEqual(d["archive"]["size"], d["size"])
        self.assertEqual([x["component"] for x in d["drivers"]], ["QcomSdcard", "QcomSdcc"])
        for rel, h in d["producer_implementation"].items():
            self.assertEqual(sha(ROOT / rel), h, rel)

    def test_non_driver_blocks_inherited_from_v3(self):
        for key in ("external_driver_patches", "native_inputs", "build", "static_verification",
                    "apfs_preroot_provider", "data_mount", "phase_a_amfi", "prelink_abi", "libpthread"):
            self.assertEqual(self.m[key], self.v3[key], key)

    def test_frozen_v1_v2_v3_integrity(self):
        self.assertEqual(len(self.v1["patches"]), 50)
        self.assertEqual(len(self.v2["patches"]), 51)
        self.assertEqual(len(self.v3["patches"]), 53)
        self.assertEqual(self.v3["m7_bringup"]["name"], "r208-ios12-bringup-v3")
        self.assertEqual(self.v3["source_provenance_sha256"], sha(V3_PROV))
        self.assertEqual(self.v2["source_provenance_sha256"], sha(V2_PROV))
        self.assertEqual(self.v1["source_provenance_sha256"], sha(V1_PROV))
        self.assertEqual(self.v3["input_driver_artifact"]["run_id"], 49825603528)
        self.assertEqual(self.v3["display_driver_artifact"]["run_id"], 49825603811)
        self.assertEqual(self.v3["driver_artifact"]["run_id"], 49402261478)
        for m in (self.v1, self.v2, self.v3):
            self.assertNotIn("keystore_driver_artifact", m)

    def test_sync_exp_manifest_check(self):
        r = subprocess.run([sys.executable, str(SYNC), "--repo-root", str(ROOT), "--manifest", str(V4),
                            "--provenance", str(V4_PROV), "--check"], capture_output=True, text=True)
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn("(53 patches)", r.stdout)


if __name__ == "__main__":
    unittest.main()
