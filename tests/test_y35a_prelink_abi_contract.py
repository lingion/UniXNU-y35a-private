from __future__ import annotations

import hashlib
import json
from pathlib import Path
import unittest


ROOT = Path(__file__).resolve().parents[1]
PATCH = ROOT / "patches/xnu/native-y35a-prelink-abi-v1.patch"
MANIFEST = ROOT / "ci/native-build-manifest.r208-fallback-v3.json"
PROVENANCE = ROOT / "ci/native-source-provenance.r208-fallback-v3.json"
PACKAGE_WORKFLOW = ROOT / ".github/workflows/y35a-ci-package.yml"
PRELINK_RUNNER = ROOT / "scripts/ci/run_y35a_prelink.py"


class Y35APrelinkAbiContractTests(unittest.TestCase):
    def test_prelink_abi_is_bound_to_the_ordered_source_patch(self):
        manifest = json.loads(MANIFEST.read_text())
        provenance = json.loads(PROVENANCE.read_text())
        expected = {
            "version": 1,
            "symbols": [
                "_kalloc_sparse_prelink_index_version",
                "_native_prelink_security_init_version",
            ],
            "patch": "patches/xnu/native-y35a-prelink-abi-v1.patch",
            "patch_sha256": hashlib.sha256(PATCH.read_bytes()).hexdigest(),
            "status": "source-bound-native-gate",
        }
        self.assertEqual(manifest["prelink_abi"], expected)
        self.assertEqual(provenance["prelink_abi"], expected)
        entries = [item for item in manifest["patches"] if item["path"] == expected["patch"]]
        self.assertEqual(entries, [{
            "order": 5,
            "path": expected["patch"],
            "sha256": expected["patch_sha256"],
            "target_tree": "xnu-source",
        }])

    def test_patch_exports_both_version_words_and_keeps_them_live(self):
        patch = PATCH.read_text()
        self.assertIn('__attribute__((used, visibility("default")))', patch)
        self.assertIn("const volatile uint32_t kalloc_sparse_prelink_index_version = 1;", patch)
        self.assertIn("const volatile uint32_t native_prelink_security_init_version = 1;", patch)

    def test_prelink_workflow_rejects_native_artifacts_from_another_commit(self):
        workflow = PACKAGE_WORKFLOW.read_text()
        self.assertIn("ref: ${{ needs.validate.outputs.package_source_sha }}", workflow)
        self.assertIn("PACKAGE_SOURCE_SHA: ${{ needs.validate.outputs.package_source_sha }}", workflow)
        self.assertIn('test "$NATIVE_SHA" = "$PACKAGE_SOURCE_SHA"', workflow)
        self.assertIn('and .headSha == $sha', workflow)

    def test_prelink_tool_checkout_is_pinned_and_uses_actions_checkout(self):
        workflow = PACKAGE_WORKFLOW.read_text()
        self.assertIn("repository: UniXNU/XnuPrelink", workflow)
        self.assertIn("ref: f876e3ee62e18fc06653dd75ed7dafcfb3950ac0", workflow)
        self.assertNotIn("git clone", workflow)

    def test_prelink_workflow_selects_every_requested_root(self):
        workflow = PACKAGE_WORKFLOW.read_text()
        for root in (
                "com.apple.driver.AppleARMPlatform",
                "com.apple.driver.AppleMobileFileIntegrity",
                "com.apple.filesystems.apfs"):
            self.assertIn(f"--root {root}", workflow)
        self.assertIn("--early-security-init com.apple.driver.AppleMobileFileIntegrity=", workflow)

    def test_prelink_dispatch_uses_an_existing_input_and_validates_internal_provenance(self):
        workflow = PACKAGE_WORKFLOW.read_text()
        self.assertIn("inputs.native_manifest_path == 'prelink-diagnostic'", workflow)
        self.assertIn("native_manifest_path: ${{ inputs.native_manifest_path == 'prelink-diagnostic'", workflow)
        self.assertIn("prelink-diagnostic:\n    needs: validate", workflow)
        self.assertIn("inputs.native_manifest_path != 'prelink-diagnostic'", workflow)
        self.assertIn("validate_native_artifact(", workflow)
        self.assertIn("ci/native-build-manifest.r208-fallback-v3.json", workflow)

    def test_prelink_mode_is_exclusive_and_flattens_exact_artifact_contents(self):
        workflow = PACKAGE_WORKFLOW.read_text()
        self.assertIn("Reject unrelated package modes for prelink diagnostic", workflow)
        self.assertIn('prelink-diagnostic cannot be combined with $field', workflow)
        self.assertIn("merge-multiple: true", workflow)
        self.assertIn('OUTPUT_ROOT="$RUNNER_TEMP/y35a-prelink-artifacts"', workflow)
        self.assertIn('> "$OUTPUT_ROOT/dispatch-inputs.json"', workflow)
        self.assertIn('path: ${{ runner.temp }}/y35a-prelink-artifacts', workflow)
        self.assertIn("if-no-files-found: error", workflow)

    def test_diagnostic_report_binds_native_artifact_and_stays_unqualified(self):
        runner = PRELINK_RUNNER.read_text()
        for field in (
                '"run_id": int(args.native_run_id)',
                '"head_branch": args.native_head_branch',
                '"head_sha": args.native_head_sha',
                '"artifact_id": int(args.native_artifact_id)',
                '"artifact_digest": args.native_artifact_digest',
                '"device_ready": False',
                '"root_selection_status": "unverified"',
                '"root_mount_bound": False',
                '"card_binding": {"status": "pending"}',
                '"emmc_fallback_bound": False'):
            self.assertIn(field, runner)
        self.assertIn('report["status"] = "failed"', runner)
        self.assertLess(runner.index('if (candidate_report.get("candidate_sha256")'),
                        runner.index('report["status"] = "passed"'))
        self.assertIn('candidate_report.get("loadable") is not False', runner)
        self.assertIn('candidate_report.get("runtime_qualified") is not False', runner)
        self.assertIn('"candidate_kind": "offline-prelink-diagnostic"', runner)


if __name__ == "__main__":
    unittest.main()
