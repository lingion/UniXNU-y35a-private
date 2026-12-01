from pathlib import Path
import json
import unittest
import importlib.util


ROOT = Path(__file__).resolve().parents[1]
PATCH = ROOT / "patches/xnu/native-y35a-apfs-preroot-provider-v1.patch"
SCRIPT = ROOT / "scripts/ci/verify_apfs_preroot_source.py"
MANIFEST = ROOT / "ci/native-build-manifest.r208-fallback-v3.json"
PROVENANCE = ROOT / "ci/native-source-provenance.r208-fallback-v3.json"
SPEC = importlib.util.spec_from_file_location("verify_apfs_preroot_source", SCRIPT)
MODULE = importlib.util.module_from_spec(SPEC)
assert SPEC.loader is not None
SPEC.loader.exec_module(MODULE)


class ApfsPrerootSourceContractTest(unittest.TestCase):
    def test_candidate_is_bounded_to_the_two_source_files(self):
        patch = PATCH.read_text()
        self.assertEqual(
            patch.count("--- a/"),
            2,
        )
        self.assertIn("--- a/libkern/OSKextLib.cpp", patch)
        self.assertIn("--- a/bsd/kern/bsd_init.c", patch)
        self.assertNotIn("IOUserClient.cpp", patch)

    def test_wrapper_is_non_deferred_and_root_capability_is_checked(self):
        patch = PATCH.read_text()
        for needle in (
            "OSKextLoadKextWithIdentifierNoDefer",
            "false, false",
            "kOSKextExcludeNone",
            "kOSKextExcludeAll",
            '"com.apple.filesystems.apfs"',
            "entry->vfc_mountroot",
            "native_apfs_preroot_mountroot != 0",
            "VFC_VFSCANMOUNTROOT",
        ):
            self.assertIn(needle, patch)

    def test_source_gate_rejects_post_root_only_placement(self):
        source = SCRIPT.read_text()
        self.assertIn('vfsinit < apfs-provider-load < bsd_autoconf < vfs_mountroot < mountroot_post_hook', source)
        self.assertIn('native_apfs_preroot_mountroot = (uintptr_t)entry->vfc_mountroot;', source)
        self.assertIn('native_apfs_preroot_vfsflags & VFC_VFSCANMOUNTROOT', source)

    def test_non_deferred_wrapper_rejects_default_deferred_call(self):
        valid = """
        kern_return_t OSKextLoadKextWithIdentifierNoDefer(const char *bundle_id) {
            return OSKext::loadKextWithIdentifier(bundle_id, false, false,
                kOSKextExcludeNone, kOSKextExcludeAll, NULL);
        }
        """
        MODULE.require_non_deferred_wrapper(valid)
        deferred = valid.replace("bundle_id, false, false", "bundle_id")
        with self.assertRaisesRegex(ValueError, "explicit non-deferred"):
            MODULE.require_non_deferred_wrapper(deferred)

    def test_root_mount_capability_rejects_ops_only_registration(self):
        valid = (
            "if (native_apfs_preroot_load_status == KERN_SUCCESS && "
            "native_apfs_preroot_match_count == 1 && "
            "native_apfs_preroot_vfsops != 0 && "
            "(native_apfs_preroot_mountroot != 0 || "
            "(native_apfs_preroot_vfsflags & VFC_VFSCANMOUNTROOT) != 0)) { "
            "native_apfs_preroot_root_capable = 1;"
        )
        MODULE.require_apfs_root_capability(valid)
        ops_only = "if (native_apfs_preroot_vfsops != 0) { native_apfs_preroot_root_capable = 1;"
        with self.assertRaisesRegex(ValueError, "root-mount capability"):
            MODULE.require_apfs_root_capability(ops_only)

    def test_pre_root_order_rejects_mountroot_post_hook(self):
        valid = """
        bsd_init(void) {
          vfsinit();
          native_apfs_preroot_provider_load();
          bsd_autoconf();
          vfs_mountroot();
          mountroot_post_hook();
        }
        bsdinit_task(void) { }
        """
        MODULE.require_pre_root_order(valid)
        late = valid.replace(
            "vfsinit();\n          native_apfs_preroot_provider_load();\n          bsd_autoconf();",
            "vfsinit();\n          bsd_autoconf();\n          native_apfs_preroot_provider_load();",
        )
        with self.assertRaisesRegex(ValueError, "pre-root order"):
            MODULE.require_pre_root_order(late)

    def test_native_manifest_and_provenance_bind_the_candidate_patch(self):
        manifest = json.loads(MANIFEST.read_text())
        provenance = json.loads(PROVENANCE.read_text())
        patch_sha = "c9cdfadc2e626f248fc3493c38cb1b0f35799af90cac988779900cbfd52e3762"
        path = "patches/xnu/native-y35a-apfs-preroot-provider-v1.patch"
        expected = {
            "order": 7,
            "path": path,
            "sha256": patch_sha,
            "target_tree": "xnu-source",
        }
        self.assertEqual(manifest["patches"][-1], expected)
        self.assertEqual(provenance["patches"][-1], expected)
        self.assertEqual(manifest["patches"], provenance["patches"])
        contract = manifest["apfs_preroot_provider"]
        self.assertEqual(contract["patch"], path)
        self.assertEqual(contract["patch_sha256"], patch_sha)
        self.assertFalse(contract["load_allow_defer"])
        self.assertEqual(contract["linked_status"], "unverified")
        self.assertFalse(contract["device_run_allowed"])


if __name__ == "__main__":
    unittest.main()
