from pathlib import Path
import importlib.util
import json
import re
import unittest


ROOT = Path(__file__).resolve().parents[1]
SPEC = importlib.util.spec_from_file_location(
    "build_y35a_combined_root_control",
    ROOT / "scripts/ci/build_y35a_combined_root_control.py",
)
MODULE = importlib.util.module_from_spec(SPEC)
assert SPEC.loader is not None
SPEC.loader.exec_module(MODULE)


class CombinedRootControlContractTest(unittest.TestCase):
    def assert_conclusion_only_in_job_selects(self, resolver, allowed_selects):
        """Producer-job qualification (e5d5f51): conclusion checks are allowed
        only inside the exact producer job-select filters; any remaining
        aggregate parent-run conclusion clause (standalone line or inline in a
        run-level jq expression) must be absent. The workflow jq spells the
        same predicate with or without inner spaces around == and |."""
        stripped = re.sub(r'\s*([=|]+)\s*', r'\1', resolver)
        for select in allowed_selects:
            normalized = re.sub(r'\s*([=|]+)\s*', r'\1', select)
            self.assertIn(normalized, stripped)
            stripped = stripped.replace(normalized, "")
        self.assertNotRegex(stripped, r'and\s*\.conclusion\s*==\s*"success"')

    def test_conclusion_guard_rejects_standalone_and_inline_aggregate_checks(self):
        job_select = 'select(.name == "package" and .conclusion == "success")'
        standalone = job_select + '\n            and .conclusion == "success"\n'
        inline = (
            job_select
            + '\n.databaseId == ($id|tonumber) and .conclusion == "success"'
            + ' and .headBranch == $branch\n'
        )
        for bad in (standalone, inline):
            with self.assertRaises(AssertionError):
                self.assert_conclusion_only_in_job_selects(bad, (job_select,))
        self.assert_conclusion_only_in_job_selects(job_select, (job_select,))
    def test_builder_binds_both_volume_uuids_and_stays_unqualified(self):
        source = (ROOT / "scripts/ci/build_y35a_combined_root_control.py").read_text()
        for field in (
            '"system_volume_uuid"', '"data_volume_uuid"',
            '"system_tree_sha256"', '"data_tree_sha256"',
            '"device_run_allowed": False', '"root_mount_bound": False',
            '"emmc_fallback_bound": False',
        ):
            self.assertIn(field, source)

    def test_gpt_apfs_relation_rejects_missing_parent_or_wrong_store(self):
        relation = {
            "partition_map_type": "GPT",
            "filesystem_type": "apfs",
            "whole_disk": "disk6",
            "expected_whole_disk": "disk6",
            "volume_parent_whole_disk": "disk6",
            "volume_device": "disk6s1",
            "physical_stores": ["disk6s1"],
            "store_partition": "disk6s1",
        }
        valid = {"gpt_apfs": relation}
        self.assertEqual(
            MODULE.validate_combined_gpt_apfs_relation(valid)["store_partition"],
            "disk6s1",
        )
        broken = json.loads(json.dumps(valid))
        broken["gpt_apfs"]["volume_parent_whole_disk"] = "disk7"
        with self.assertRaisesRegex(ValueError, "inconsistent disk identities"):
            MODULE.validate_combined_gpt_apfs_relation(broken)

        broken = json.loads(json.dumps(valid))
        broken["gpt_apfs"]["physical_stores"] = ["disk7s1"]
        with self.assertRaisesRegex(ValueError, "physical store"):
            MODULE.validate_combined_gpt_apfs_relation(broken)

    def test_offline_qualification_rejects_any_upgrade_field(self):
        qualification = {
            "combined_offline_only": True,
            "bootable": False,
            "device_ready": False,
            "runtime_qualified": False,
            "device_run_allowed": False,
            "y35a_board_qualified": False,
            "root_mount_bound": False,
            "emmc_fallback_bound": False,
            "physical_card_binding": "pending",
        }
        MODULE.validate_offline_qualification({"qualification": qualification})
        forbidden_fields = (
            "bootable",
            "device_ready",
            "runtime_qualified",
            "device_run_allowed",
            "y35a_board_qualified",
            "root_mount_bound",
            "emmc_fallback_bound",
            "physical_card_binding",
        )
        for field in forbidden_fields:
            broken = {"qualification": dict(qualification)}
            broken["qualification"][field] = True
            with self.subTest(field=field), self.assertRaisesRegex(
                ValueError, "complete offline qualification"
            ):
                MODULE.validate_offline_qualification(broken)

    def test_workflow_has_same_run_consumer_after_both_producers(self):
        workflow = (ROOT / ".github/workflows/y35a-ci-package.yml").read_text()
        self.assertIn("combined-root-control:", workflow)
        self.assertIn("needs: [validate, package, combined-system-data-apfs]", workflow)
        self.assertIn("y35a-combined-system-data-apfs-${{ github.run_id }}", workflow)
        self.assertIn("y35a-ramboot-${{ github.run_id }}", workflow)
        self.assertIn("y35a-combined-root-control-${{ github.run_id }}", workflow)

    def test_same_run_resolver_does_not_require_parent_run_conclusion(self):
        workflow = (ROOT / ".github/workflows/y35a-ci-package.yml").read_text()
        resolver_start = workflow.index("- name: Resolve same-run package and combined artifacts")
        resolver_end = workflow.index("- name: Download exact same-run package and combined image", resolver_start)
        resolver = workflow[resolver_start:resolver_end]
        self.assert_conclusion_only_in_job_selects(resolver, (
            'select(.name == "package" and .conclusion == "success")',
            'select(.name == "combined-system-data-apfs" and .conclusion == "success")',
        ))

    def test_artifact_consumers_use_producer_job_conclusions(self):
        workflow = (ROOT / ".github/workflows/y35a-ci-package.yml").read_text()
        root_tree_start = workflow.index("- name: Validate root-tree dispatch inputs")
        native_start = workflow.index("- name: Resolve native manifest selection", root_tree_start)
        root_tree_resolver = workflow[root_tree_start:native_start]
        self.assert_conclusion_only_in_job_selects(root_tree_resolver, (
            'select(.name == "package" and .conclusion == "success")',
        ))

        # Both System-source resolvers consume y35a-ios12-system-root-<run>,
        # which is uploaded by the package job; the qualified producer job is
        # therefore "package" in both windows. Windows end at the next job.
        for start_marker, end_marker, producer in (
            ("- name: Resolve exact System-source run and artifact\n", "  data-apfs-seed:", "package"),
            ("- name: Resolve exact System-source run and artifact for Data seed", "  combined-system-data-apfs:", "package"),
        ):
            start = workflow.index(start_marker)
            end = workflow.index(end_marker, start)
            resolver = workflow[start:end]
            self.assert_conclusion_only_in_job_selects(resolver, (
                f'select(.name == "{producer}" and .conclusion == "success")',
            ))


if __name__ == "__main__":
    unittest.main()
