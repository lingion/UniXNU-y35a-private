from pathlib import Path
import json
import unittest
import importlib.util


ROOT = Path(__file__).resolve().parents[1]
PATCH = ROOT / "patches/xnu/native-y35a-apfs-preroot-provider-v2.patch"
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
        self.assertIn('vfsinit < explicit-y35a-apfs-root-provider-check < bsd_autoconf < vfs_mountroot < mountroot_post_hook', source)
        self.assertIn('native_apfs_preroot_mountroot = (uintptr_t)entry->vfc_mountroot;', source)
        self.assertIn('native_apfs_preroot_vfsflags & VFC_VFSCANMOUNTROOT', source)
        self.assertIn('"failure_policy": "panic-before-root-selection-when-explicit-y35a-apfs-root-provider-is-invalid"', source)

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

    def test_provider_registration_capability_matrix_fails_closed(self):
        self.assertTrue(MODULE.apfs_registration_is_root_capable(
            load_succeeded=True, match_count=1, vfsops_present=True,
            mountroot_present=True, scan_mountroot=False))
        self.assertTrue(MODULE.apfs_registration_is_root_capable(
            load_succeeded=True, match_count=1, vfsops_present=True,
            mountroot_present=False, scan_mountroot=True))
        invalid_states = (
            {"load_succeeded": False, "match_count": 1, "vfsops_present": True,
             "mountroot_present": True, "scan_mountroot": False},
            {"load_succeeded": True, "match_count": 0, "vfsops_present": True,
             "mountroot_present": True, "scan_mountroot": False},
            {"load_succeeded": True, "match_count": 2, "vfsops_present": True,
             "mountroot_present": True, "scan_mountroot": False},
            {"load_succeeded": True, "match_count": 1, "vfsops_present": False,
             "mountroot_present": True, "scan_mountroot": False},
            {"load_succeeded": True, "match_count": 1, "vfsops_present": True,
             "mountroot_present": False, "scan_mountroot": False},
        )
        for state in invalid_states:
            with self.subTest(state=state):
                self.assertFalse(MODULE.apfs_registration_is_root_capable(**state))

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

    def test_explicit_apfs_root_mode_fails_closed_before_autoconf(self):
        valid = '''
        bsd_init(void) {
          vfsinit();
          if (PE_parse_boot_argn("y35a-apfs-root", &native_apfs_preroot_required,
              sizeof(native_apfs_preroot_required))) {
            native_apfs_preroot_provider_load();
            if (native_apfs_preroot_root_capable != 1) {
              panic("Y35A required APFS root provider unavailable ", status);
            }
          }
          bsd_autoconf();
          vfs_mountroot();
          mountroot_post_hook();
        }
        bsdinit_task(void) { }
        '''
        MODULE.require_fail_closed_root_mode(valid)

    def test_explicit_apfs_root_mode_rejects_missing_failure_action(self):
        valid = '''
        bsd_init(void) {
          vfsinit();
          if (PE_parse_boot_argn("y35a-apfs-root", &native_apfs_preroot_required,
              sizeof(native_apfs_preroot_required))) {
            native_apfs_preroot_provider_load();
            if (native_apfs_preroot_root_capable != 1) { }
          }
          bsd_autoconf();
          vfs_mountroot();
          mountroot_post_hook();
        }
        bsdinit_task(void) { }
        '''
        with self.assertRaisesRegex(ValueError, "fail-closed"):
            MODULE.require_fail_closed_root_mode(valid)

    def test_provider_load_and_failure_action_must_remain_inside_explicit_apfs_root_guard(self):
        source = '''
        bsd_init(void) {
          vfsinit();
          if (PE_parse_boot_argn("y35a-apfs-root", &native_apfs_preroot_required,
              sizeof(native_apfs_preroot_required))) {
            native_apfs_preroot_provider_load();
          }
          if (native_apfs_preroot_root_capable != 1) { }
          bsd_autoconf();
          vfs_mountroot();
          mountroot_post_hook();
        }
        bsdinit_task(void) { }
        '''
        with self.assertRaisesRegex(ValueError, "fail-closed"):
            MODULE.require_fail_closed_root_mode(source)

    def test_native_manifest_and_provenance_bind_the_candidate_patch(self):
        manifest = json.loads(MANIFEST.read_text())
        provenance = json.loads(PROVENANCE.read_text())
        path = "patches/xnu/native-y35a-apfs-preroot-provider-v2.patch"
        expected = {
            "order": 7,
            "path": path,
            "sha256": next(item["sha256"] for item in manifest["patches"]
                           if item["path"] == path),
            "target_tree": "xnu-source",
        }
        self.assertEqual(next(item for item in manifest["patches"] if item["path"] == path), expected)
        self.assertEqual(next(item for item in provenance["patches"] if item["path"] == path), expected)
        self.assertEqual(manifest["patches"], provenance["patches"])
        contract = manifest["apfs_preroot_provider"]
        self.assertEqual(contract, provenance["apfs_preroot_provider"])
        self.assertEqual(contract["version"], 2)
        self.assertIn(contract["status"], (
            "pin-audit-pending", "source-bound-fail-closed-native-candidate"))
        self.assertEqual(contract["patch"], path)
        self.assertEqual(contract["patch_sha256"], expected["sha256"])
        self.assertFalse(contract["load_allow_defer"])
        self.assertEqual(contract["required_boot_argument"], "y35a-apfs-root=1")
        self.assertEqual(contract["failure_policy"], "panic-before-root-selection")
        self.assertEqual(contract["required_symbols"], [
            "_native_apfs_preroot_load_status",
            "_native_apfs_preroot_match_count",
            "_native_apfs_preroot_root_capable",
            "_native_apfs_preroot_required",
        ])
        self.assertEqual(contract["linked_status"], "unverified")
        self.assertFalse(contract["device_run_allowed"])


if __name__ == "__main__":
    unittest.main()
