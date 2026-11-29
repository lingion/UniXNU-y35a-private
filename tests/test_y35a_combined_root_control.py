from pathlib import Path
import unittest


ROOT = Path(__file__).resolve().parents[1]


class CombinedRootControlContractTest(unittest.TestCase):
    def test_builder_binds_both_volume_uuids_and_stays_unqualified(self):
        source = (ROOT / "scripts/ci/build_y35a_combined_root_control.py").read_text()
        for field in (
            '"system_volume_uuid"', '"data_volume_uuid"',
            '"system_tree_sha256"', '"data_tree_sha256"',
            '"device_run_allowed": False', '"root_mount_bound": False',
            '"emmc_fallback_bound": False',
        ):
            self.assertIn(field, source)

    def test_workflow_has_same_run_consumer_after_both_producers(self):
        workflow = (ROOT / ".github/workflows/y35a-ci-package.yml").read_text()
        self.assertIn("combined-root-control:", workflow)
        self.assertIn("needs: [validate, package, combined-system-data-apfs]", workflow)
        self.assertIn("y35a-combined-system-data-apfs-${{ github.run_id }}", workflow)
        self.assertIn("y35a-ramboot-${{ github.run_id }}", workflow)
        self.assertIn("y35a-combined-root-control-${{ github.run_id }}", workflow)


if __name__ == "__main__":
    unittest.main()
