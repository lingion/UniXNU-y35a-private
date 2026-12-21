import hashlib
import json
from pathlib import Path
import unittest


ROOT = Path(__file__).resolve().parents[1]
PATCH = ROOT / "patches/xnu/native-y35a-tf-emmc-root-fallback-v3.patch"
CANDIDATE = ROOT / "ci/manifests/r208-tf-emmc-root-fallback-v3-candidate.json"
MANIFEST = ROOT / "ci/native-build-manifest.r208-fallback-v3.json"
PROVENANCE = ROOT / "ci/native-source-provenance.r208-fallback-v3.json"


class TfEmmcRootFallbackV3PatchTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.patch_text = PATCH.read_text()
        cls.candidate = json.loads(CANDIDATE.read_text())
        cls.manifest = json.loads(MANIFEST.read_text())
        cls.provenance = json.loads(PROVENANCE.read_text())

    def test_candidate_hash_and_ordered_patch_chain_are_bound(self):
        digest = hashlib.sha256(PATCH.read_bytes()).hexdigest()
        self.assertEqual(self.candidate["patch"]["sha256"], digest)
        self.assertEqual(self.manifest["fallback_candidate"]["path"],
                         "patches/xnu/native-y35a-tf-emmc-root-fallback-v3.patch")
        self.assertEqual(self.manifest["fallback_candidate"]["sha256"], digest)
        patches = self.manifest["patches"]
        self.assertEqual(sum(item["path"] == self.manifest["fallback_candidate"]["path"]
                             for item in patches), 1)
        self.assertFalse(any(item["path"].endswith("fallback-v2.patch") for item in patches))
        self.assertIn("--y35a-storage-fallback", self.manifest["build"]["flags"])
        self.assertEqual(self.provenance["patches"], patches)

    def test_uuid_service_wait_is_bounded_and_returns_to_setconf(self):
        bsd_patch, iokit_patch = self.patch_text.split(
            "--- a/iokit/bsddev/IOKitBSDInit.cpp", 1)
        declaration_hunk = iokit_patch.index("@@ -399,")
        root_selector_hunk = iokit_patch.index("@@ -453,")
        self.assertLess(declaration_hunk, root_selector_hunk)
        self.assertIn("y35aBoundedRootWait = native_y35a_tf_root_selected && matching", iokit_patch)
        self.assertIn("native_y35a_tf_root_selected && matching", iokit_patch)
        self.assertIn("++y35aRootWaitAttempts >= 3", iokit_patch)
        self.assertIn("return kIOReturnNotFound", iokit_patch)
        initial_read = bsd_patch.index("err = IOFindBSDRoot")
        fallback = bsd_patch.index("IOY35ARequestEmmcRootFallback()", initial_read)
        default_root = bsd_patch.index("setting rootdevice to 'sd0a'")
        self.assertLess(initial_read, fallback)
        self.assertLess(fallback, default_root)

    def test_mountroot_failure_reselects_emmc_once_and_repeated_failure_fails_closed(self):
        mountroot = self.patch_text.index("vfs_mountroot()")
        switch = self.patch_text.index("IOY35ARequestEmmcRootFallback()", mountroot)
        self.assertGreater(switch, mountroot)
        self.assertIn("native_y35a_emmc_fallback_active", self.patch_text)
        self.assertIn("single fallback attempt", self.patch_text)
        self.assertIn("without emmc-boot-uuid", self.patch_text)

    def test_candidate_requires_the_tf_and_emmc_selectors(self):
        self.assertEqual(self.candidate["tf_selector"], "boot-uuid")
        self.assertEqual(self.candidate["emmc_selector"], "emmc-boot-uuid")
        self.assertEqual(self.candidate["bounded_wait_attempts"], 3)
        self.assertEqual(self.candidate["device_run_allowed"], False)
        driver = self.manifest["driver_artifact"]
        producer = driver["ci_provenance"]
        self.assertEqual(driver["archive"]["name"], "libQcomStorage.a")
        self.assertEqual(driver["archive"]["sha256"], "f4a0027dbcd788492d988e47aa50465cb533c5260c880d59f1b5e2ddd37fc4ec")
        self.assertGreater(driver["archive"]["size"], 0)
        self.assertIsInstance(driver["run_id"], int)
        self.assertGreater(driver["run_id"], 0)
        self.assertIsInstance(driver["artifact_id"], int)
        self.assertGreater(driver["artifact_id"], 0)
        self.assertRegex(driver["artifact_zip_digest"], r"^sha256:[0-9a-f]{64}$")
        self.assertRegex(driver["bundle_manifest_sha256"], r"^[0-9a-f]{64}$")
        self.assertEqual(driver["run_id"], producer["run_id"])
        self.assertEqual(driver["name"], producer["artifact_name"])
        self.assertEqual(driver["head_sha"], producer["head_sha"])
        self.assertEqual(driver["head_branch"], producer["head_branch"])
        self.assertEqual(
            [(item["order"], item["component"], item["role"])
             for item in driver["drivers"]],
            [(0, "QcomSdcard", "tf-storage"), (1, "QcomSdcc", "userdata-window")],
        )
        self.assertEqual(driver["composition"]["archive_payload_member"]["name"], "QcomStorage.o")

    def test_candidate_is_not_the_production_manifest(self):
        production = (ROOT / "ci/native-build-manifest.r208.json").read_text()
        self.assertNotIn("native-y35a-tf-emmc-root-fallback-v3.patch", production)

    def test_mountroot_retry_is_guarded_to_one_attempt(self):
        guard = "if (!storageFallbackAttempted && IOY35ARequestEmmcRootFallback()) {"
        self.assertEqual(self.patch_text.count(guard), 1)
        start = self.patch_text.index(guard)
        self.assertLess(self.patch_text.index("storageFallbackAttempted = FALSE"), start)
        taken = self.patch_text.index("storageFallbackAttempted = TRUE", start)
        self.assertLess(taken, self.patch_text.index("setconf();", start))

    def test_helper_rejects_a_second_attempt_before_reading_the_uuid(self):
        start = self.patch_text.index("+IOY35ARequestEmmcRootFallback(void)")
        positions = [self.patch_text.index(fragment, start) for fragment in (
            "if (!native_y35a_tf_root_selected)",
            "if (native_y35a_emmc_fallback_active)",
            'PE_parse_boot_argn("emmc-boot-uuid"',
            "native_y35a_emmc_fallback_active = TRUE",
        )]
        self.assertEqual(positions, sorted(positions))

    def test_fallback_publishes_the_uuid_before_swapping_the_matcher(self):
        start = self.patch_text.index(
            "if (native_y35a_emmc_fallback_active && !matching) {")
        positions = [self.patch_text.index(fragment, start) for fragment in (
            'publishResource("boot-uuid", fallbackUUID)',
            "fallbackUUID->release()",
            "matching = IOUUIDMatching()",
            'mediaProperty = "boot-uuid-media"',
        )]
        self.assertEqual(positions, sorted(positions))

    def test_ci_manifests_use_v3_except_the_frozen_fallback_v2_manifest(self):
        prefix = "patches/xnu/native-y35a-tf-emmc-root-fallback"
        for path in sorted((ROOT / "ci").glob("native-build-manifest*.json")):
            used = [item["path"] for item in json.loads(path.read_text()).get("patches", [])
                    if item.get("path", "").startswith(prefix)]
            if path.name.endswith("r208-fallback-v2.json"):
                version = "-v2"
            elif path.name.endswith(("r208-ios12-bringup-v1.json", "r208-ios12-bringup-v2.json",
                                        "r208-ios12-bringup-v3.json", "r208-ios12-bringup-v4.json",
                                        "r208-ios12-bringup-v5.json", "r208-ios12-bringup-v6.json",
                                        "r208-ios12-bringup-v7.json", "r208-ios12-bringup-v8.json",
                                        "r208-ios12-bringup-v9.json", "r208-ios12-bringup-v10.json",
                                        "r208-ios12-bringup-v11.json",
                                        "r208-ios12-bringup-v12.json",
                                        "r208-ios12-bringup-v13.json",
                                        "r208-ios12-bringup-v14.json",
                                        "r208-ios12-bringup-v15.json",
                                        "r208-ios12-bringup-v16.json",
                                        "r208-ios12-bringup-v17.json",
                                        "r208-ios12-bringup-v18.json",
                                        "r208-ios12-bringup-v19.json",
                                        "r208-ios12-bringup-v20.json",
                                        "r208-ios12-bringup-v21.json",
                                        "r208-ios12-bringup-v22.json",
                                        "r208-ios12-bringup-v23.json",
                                        "r208-ios12-bringup-v24.json",
                                        "r208-ios12-bringup-v25.json",
                                        "r208-ios12-bringup-v26.json",
                                        "r208-ios12-bringup-v27.json",
                                        "r208-ios12-bringup-v28.json",
                                        "r208-ios12-bringup-v29.json",
                                        "r208-ios12-bringup-v30.json",
                                        "r208-ios12-bringup-v31.json",
                                        "r208-ios12-bringup-v32.json",
                                        "r208-ios12-bringup-v33.json",
                                        "r208-ios12-bringup-v34.json",
                                        "r208-ios12-bringup-v35.json",
                                        "r208-ios12-bringup-v36.json",
                                        "r208-ios12-bringup-v37.json",
                                        "r208-ios12-bringup-v38.json",
                                        "r208-ios12-bringup-v39.json",
                                        "r208-ios12-bringup-v40.json",
                                        "r208-ios12-bringup-v41.json",
                                        "r208-ios12-bringup-v42.json",
                                        "r208-ios12-bringup-v43.json",
                                        "r208-ios12-bringup-v44.json",
                                        "r208-ios12-bringup-v45.json",
                                        "r208-ios12-bringup-v46.json",
                                        "r208-ios12-bringup-v47.json",
                                        "r208-ios12-bringup-v48.json",
                                        "r208-ios12-bringup-v49.json")):
                version = "-v4"  # M7 iOS12 bringup (v1..v28) replaces order 4 v3 -> v4 (W5-1)
            else:
                version = "-v3"
            with self.subTest(manifest=path.name):
                self.assertIn(used, ([], [prefix + version + ".patch"]))


if __name__ == "__main__":
    unittest.main()
