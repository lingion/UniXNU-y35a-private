from __future__ import annotations

import importlib.util
import json
from pathlib import Path
import sys
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts/ci"))
SPEC = importlib.util.spec_from_file_location(
    "build_y35a_data_apfs_seed",
    ROOT / "scripts/ci/build_y35a_data_apfs_seed.py",
)
MODULE = importlib.util.module_from_spec(SPEC)
assert SPEC.loader is not None
SPEC.loader.exec_module(MODULE)


class DataApfsSeedContractTest(unittest.TestCase):
    def contract(self):
        return {
            "kind": "offline-ios12-data-apfs-seed",
            "source_system_artifact_kind": "pinned-ios12-system-volume-source",
            "source_path": "private/var",
            "minimum_target_image_size": "2g",
            "apfs_metadata_reserve_bytes": 536870912,
            "minimum_free_percent": 10,
            "capacity_rounding_bytes": 1073741824,
            "partition_layout": "GPTSPUD",
            "filesystem": "APFS",
            "volume_name": "IOS12-DATA-SEED",
            "metadata_round_trip_required": True,
            "y35a_board_qualified": False,
            "bootable": False,
            "device_ready": False,
            "device_run_allowed": False,
            "runtime_qualified": False,
        }

    def report(self):
        return {
            "schema_version": 1,
            "status": "offline-ios12-data-apfs-seed-built",
            "candidate_kind": "pinned-j96ap-private-var-data-seed",
            "source_system_artifact": {
                "run_id": "46170560072",
                "head_sha": "a" * 40,
                "commit": "a" * 40,
                "artifact_id": 15273247981,
                "artifact_name": "y35a-ios12-system-root-46170560072",
                "artifact_digest": "sha256:" + "a" * 64,
                "system_image_sha256": "b" * 64,
                "source_report_sha256": "f" * 64,
            },
            "source_path": "private/var",
            "source_tree_sha256": "c" * 64,
            "target_tree_sha256": "c" * 64,
            "metadata_round_trip": "passed",
            "target_image": {
                "path": "y35a-ios12-data-seed.sparseimage",
                "bytes": 2 * 1024**3 + 4096,
                "sha256": "d" * 64,
                "configured_capacity_bytes": 2 * 1024**3,
            },
            "target_apfs_volume": {
                "name": "IOS12-DATA-SEED",
                "uuid": "334ED633-D7ED-4975-BC04-D58277677BFA",
                "filesystem_type": "apfs",
            },
            "gpt_apfs": {"partition_map_type": "GPT", "filesystem_type": "apfs"},
            "qualification": {
                "data_seed_only": True,
                "system_volume_included": False,
                "y35a_board_qualified": False,
                "root_mount_bound": False,
                "bootable": False,
                "device_ready": False,
                "device_run_allowed": False,
                "runtime_qualified": False,
            },
        }

    def test_contract_requires_nonbootable_single_data_seed_scope(self):
        validated = MODULE.validate_data_seed_contract(self.contract())
        self.assertEqual(validated["volume_name"], "IOS12-DATA-SEED")
        self.assertFalse(validated["bootable"])

    def test_repository_manifest_pins_the_same_nonbootable_data_seed_contract(self):
        manifest = json.loads((ROOT / "ci/y35a-ci-package-manifest.json").read_text())
        contract = manifest["data_apfs_seed"]
        self.assertEqual(MODULE.validate_data_seed_contract(contract)["volume_name"],
                         "IOS12-DATA-SEED")
        self.assertEqual(contract["source_path"], "private/var")
        self.assertFalse(contract["bootable"])

    def test_contract_rejects_bootable_or_device_ready_claims(self):
        for field in ("bootable", "device_ready", "device_run_allowed", "runtime_qualified"):
            contract = self.contract()
            contract[field] = True
            with self.subTest(field=field), self.assertRaisesRegex(ValueError, "invalid Data-seed contract"):
                MODULE.validate_data_seed_contract(contract)

    def test_capacity_plan_preserves_reserve_and_minimum_free_space(self):
        contract = self.contract()
        plan = MODULE.select_data_seed_capacity(contract, 256 * 1024**2)
        self.assertEqual(plan["size"], "2g")
        required = plan["source_file_bytes"] + plan["apfs_metadata_reserve_bytes"]
        self.assertLessEqual(required * 100, plan["capacity_bytes"] * 90)
        self.assertEqual(plan["capacity_bytes"] % plan["rounding_bytes"], 0)

    def test_capacity_plan_rounds_up_when_source_crosses_free_space_boundary(self):
        contract = self.contract()
        plan = MODULE.select_data_seed_capacity(contract, 2 * 1024**3)
        self.assertGreater(plan["capacity_bytes"], 2 * 1024**3)
        required = plan["source_file_bytes"] + plan["apfs_metadata_reserve_bytes"]
        self.assertLessEqual(required * 100, plan["capacity_bytes"] * 90)

    def test_private_var_source_must_be_a_real_directory_inside_system_root(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            (root / "private/var/db").mkdir(parents=True)
            # The resolver canonicalises the System root (macOS: /var -> /private/var).
            self.assertEqual(MODULE.resolve_private_var_source(root), root.resolve() / "private/var")

    def test_private_var_source_rejects_symlink_components(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            outside = root / "outside"
            outside.mkdir()
            (outside / "var").mkdir()
            (root / "private").symlink_to(outside, target_is_directory=True)
            with self.assertRaisesRegex(ValueError, "private/var must not traverse a symlink"):
                MODULE.resolve_private_var_source(root)

    def test_seed_report_requires_source_tree_round_trip_and_unqualified_flags(self):
        report = self.report()
        MODULE.validate_data_seed_report(report)
        report["target_tree_sha256"] = "e" * 64
        with self.assertRaisesRegex(ValueError, "source/target Data tree mismatch"):
            MODULE.validate_data_seed_report(report)

    def test_seed_report_requires_the_canonical_system_image_hash_field(self):
        report = self.report()
        report["source_system_artifact"].pop("system_image_sha256")
        report["source_system_artifact"]["image_sha256"] = "b" * 64
        with self.assertRaisesRegex(ValueError, "exact System-source artifact"):
            MODULE.validate_data_seed_report(report)

    def test_seed_report_rejects_y35a_or_boot_qualification(self):
        for field in ("y35a_board_qualified", "root_mount_bound", "bootable", "device_ready",
                      "device_run_allowed", "runtime_qualified"):
            report = self.report()
            report["qualification"][field] = True
            with self.subTest(field=field), self.assertRaisesRegex(ValueError, "must remain unqualified"):
                MODULE.validate_data_seed_report(report)

    def test_tree_metadata_uses_the_producer_tree_sha_field(self):
        report = self.report()
        entries = [{"path": ".", "type": "directory"}]
        manifest = {
            "tree_sha256": "c" * 64,
            "target_tree_sha256": "c" * 64,
            "entries_sha256": "e" * 64,
            "target_entries_sha256": "e" * 64,
            "entry_count": 1,
            "entries": entries,
        }
        report["tree_metadata_manifest"] = {
            "entries_sha256": "e" * 64,
            "target_entries_sha256": "e" * 64,
        }
        MODULE.validate_data_seed_tree_metadata(manifest, report)
        manifest["source_tree_sha256"] = manifest.pop("tree_sha256")
        with self.assertRaisesRegex(ValueError, "tree metadata does not match"):
            MODULE.validate_data_seed_tree_metadata(manifest, report)

    def test_workflow_has_an_independent_data_seed_dispatch_path(self):
        workflow = (ROOT / ".github/workflows/y35a-ci-package.yml").read_text()
        data_seed_job = workflow.split("  data-apfs-seed:\n", 1)[1].split(
            "\n  combined-system-data-apfs:", 1
        )[0]
        self.assertIn("system_data_seed_only:", workflow)
        self.assertIn("data-apfs-seed:", workflow)
        self.assertIn("Build private/var APFS Data seed", workflow)
        self.assertIn("y35a-ios12-data-seed-${{ github.run_id }}", workflow)
        self.assertIn("inputs.system_data_seed_only != true", workflow)
        self.assertIn("compression-level: 6", workflow)
        self.assertIn(".tree_sha256 == $source", workflow)
        self.assertNotIn(".source_tree_sha256 == $source", workflow)
        self.assertIn('select(.name == "package" and .conclusion == "success")', data_seed_job)
        self.assertNotIn('select(.name == "data-apfs-seed"', data_seed_job)

if __name__ == "__main__":
    unittest.main()
