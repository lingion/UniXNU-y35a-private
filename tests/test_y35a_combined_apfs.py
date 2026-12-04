from __future__ import annotations

import importlib.util
import json
from pathlib import Path
import re
import sys
import unittest


ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts/ci"))
SPEC = importlib.util.spec_from_file_location(
    "build_y35a_combined_apfs",
    ROOT / "scripts/ci/build_y35a_combined_apfs.py",
)
MODULE = importlib.util.module_from_spec(SPEC)
assert SPEC.loader is not None
SPEC.loader.exec_module(MODULE)


class CombinedApfsContractTest(unittest.TestCase):
    def contract(self):
        return {
            "kind": "offline-ios12-combined-system-data-apfs",
            "system_volume_name": "IOS12-SYSTEM-CONTROL",
            "data_volume_name": "IOS12-DATA-SEED",
            "partition_layout": "GPTSPUD",
            "filesystem": "APFS",
            "metadata_round_trip_required": True,
            "bootable": False,
            "device_ready": False,
            "device_run_allowed": False,
            "runtime_qualified": False,
            "root_mount_bound": False,
            "physical_card_binding": "pending",
        }

    def test_combined_contract_is_unqualified(self):
        contract = MODULE.validate_combined_contract(self.contract())
        self.assertFalse(contract["bootable"])
        self.assertFalse(contract["device_run_allowed"])
        self.assertEqual(contract["physical_card_binding"], "pending")

    def test_combined_contract_rejects_qualification(self):
        for field in ("bootable", "device_ready", "device_run_allowed", "runtime_qualified", "root_mount_bound"):
            contract = self.contract()
            contract[field] = True
            with self.subTest(field=field), self.assertRaisesRegex(ValueError, "invalid combined"):
                MODULE.validate_combined_contract(contract)

    def test_combined_contract_rejects_wrong_volume_names(self):
        contract = self.contract()
        contract["data_volume_name"] = "IOS12-SYSTEM-CONTROL"
        with self.assertRaisesRegex(ValueError, "invalid combined"):
            MODULE.validate_combined_contract(contract)

    def test_combined_workflow_contract_is_present(self):
        workflow = (ROOT / ".github/workflows/y35a-ci-package.yml").read_text()
        self.assertIn("combined-system-data-apfs:", workflow)
        self.assertIn("Build combined System/Data GPT/APFS image", workflow)
        self.assertIn("y35a-combined-system-data-apfs-${{ github.run_id }}", workflow)
        self.assertIn(".qualification.bootable == false", workflow)
        self.assertIn("combined_system_data_only:", workflow)
        self.assertIn("combined_system_run_id:", workflow)
        self.assertIn("combined_data_run_id:", workflow)

    def test_workflow_dispatch_stays_within_github_input_limit(self):
        workflow = (ROOT / ".github/workflows/y35a-ci-package.yml").read_text()
        dispatch = workflow.split("  workflow_dispatch:\n", 1)[1].split("  workflow_run:\n", 1)[0]
        names = re.findall(r"^      ([a-z0-9_]+):$", dispatch, re.MULTILINE)
        self.assertLessEqual(len(names), 25)
        self.assertEqual(len(names), 25)
        self.assertNotIn("combined_system_artifact_id", names)
        self.assertNotIn("combined_data_artifact_id", names)

    def test_combined_consumes_producer_basenames_and_checksums(self):
        workflow = (ROOT / ".github/workflows/y35a-ci-package.yml").read_text()
        for basename in (
            "y35a-system-root-apfs-control.dmg",
            "y35a-system-root-apfs-control.dmg.json",
            "y35a-system-root-apfs-control.dmg.tree-metadata.json",
            "y35a-system-root-apfs-control.SHA256SUMS",
            "y35a-ios12-data-seed.sparseimage",
            "y35a-ios12-data-seed.sparseimage.json",
            "y35a-ios12-data-seed.sparseimage.tree-metadata.json",
            "y35a-ios12-data-apfs-seed.SHA256SUMS",
        ):
            self.assertIn(basename, workflow)
        self.assertIn("--system-checksums", workflow)
        self.assertIn("--data-checksums", workflow)
        self.assertIn('test "$SYSTEM_SHA" = "$DATA_SHA"', workflow)
        self.assertIn("are mutually exclusive", workflow)
        combined_job = workflow.split("  combined-system-data-apfs:\n", 1)[1]
        combined_job = combined_job.split("  combined-root-control:\n", 1)[0]
        self.assertEqual(combined_job.count("merge-multiple: true"), 2)
        self.assertIn("Check combined input file contract", workflow)
        self.assertIn("Upload combined Data tree diagnostics", workflow)

    def test_combined_builder_has_strict_identity_checks(self):
        source = (ROOT / "scripts/ci/build_y35a_combined_apfs.py").read_text()
        self.assertIn("validate_data_seed_report(data_report)", source)
        self.assertIn("Data seed source binding differs from System source", source)
        self.assertIn("validate_gpt_apfs(", source)
        self.assertIn("_require_uuid", source)
        self.assertIn("verify_artifact_checksums(", source)
        self.assertIn("_restore_system_entry_ownership(", source)
        self.assertIn("restore_target_directory_and_entry_mtimes(system_mount, system_source_tree)", source)
        self.assertIn('diskutil", "enableOwnership", combined_system_device', source)
        self.assertIn("diff[\"ownership_restore_exceptions\"] = system_ownership_restore_exceptions", source)
        self.assertIn("if error.errno != errno.EPERM:", source)

    def test_producer_lineage_rejects_mismatched_producer_head_sha(self):
        manifest_path = ROOT / "ci/y35a-ci-package-manifest.json"
        manifest = json.loads(manifest_path.read_text())
        manifest_sha = MODULE.sha256(manifest_path)
        branch = "codex/unixnu-ci-package-v2"
        producer_sha = "a" * 40

        def report(builder_path, contract_kind, source_tree, target_tree):
            return {
                "builder": {
                    "path": builder_path,
                    "sha256": MODULE.sha256(ROOT / builder_path),
                    "commit": producer_sha,
                },
                "contract": {
                    "path": "ci/y35a-ci-package-manifest.json",
                    "sha256": manifest_sha,
                    "kind": contract_kind,
                },
                "source_system_artifact": {
                    "run_id": "100",
                    "head_sha": "b" * 40,
                    "artifact_id": 200,
                    "artifact_name": "y35a-ios12-system-root-100",
                    "artifact_digest": "sha256:" + "c" * 64,
                    "system_image_sha256": "d" * 64,
                    "source_report_sha256": "e" * 64,
                },
                "source_system_image_sha256": "d" * 64,
                "source_system_report_sha256": "e" * 64,
                "source_system_tree_sha256": source_tree,
                "target_tree_sha256": target_tree,
                "source_path": "private/var",
            }

        system = report(
            "scripts/ci/build_y35a_system_apfs_control.py",
            "offline-system-root-apfs-control", "f" * 64, "1" * 64,
        )
        data_run_sha = "9" * 40
        data = report(
            "scripts/ci/build_y35a_data_apfs_seed.py",
            "offline-ios12-data-apfs-seed", "2" * 64, "3" * 64,
        )
        data["builder"]["commit"] = data_run_sha
        system_run = {"headSha": producer_sha}
        data_run = {"headSha": data_run_sha}
        binding = {
            "head_sha": producer_sha,
            "head_branch": branch,
        }
        with self.assertRaisesRegex(ValueError, "same head SHA"):
            MODULE.validate_producer_lineage(
                system, data, system_run, data_run, binding,
                {**binding, "head_sha": data_run_sha},
                expected_branch=branch,
                contract_path=manifest_path,
                contract=manifest["combined_system_data_apfs"],
                current_manifest=manifest,
            )

    def test_producer_lineage_rejects_stale_manifest_sha(self):
        manifest_path = ROOT / "ci/y35a-ci-package-manifest.json"
        manifest = json.loads(manifest_path.read_text())
        branch = "codex/unixnu-ci-package-v2"
        producer_sha = "a" * 40

        def report(builder_path, contract_kind):
            return {
                "builder": {
                    "path": builder_path,
                    "sha256": MODULE.sha256(ROOT / builder_path),
                    "commit": producer_sha,
                },
                "contract": {
                    "path": "ci/y35a-ci-package-manifest.json",
                    "sha256": "0" * 64,
                    "kind": contract_kind,
                },
            }

        with self.assertRaisesRegex(ValueError, "manifest SHA is stale"):
            MODULE.validate_producer_lineage(
                report("scripts/ci/build_y35a_system_apfs_control.py",
                       "offline-system-root-apfs-control"),
                report("scripts/ci/build_y35a_data_apfs_seed.py",
                       "offline-ios12-data-apfs-seed"),
                {"headSha": producer_sha}, {"headSha": producer_sha},
                {"head_sha": producer_sha, "head_branch": branch},
                {"head_sha": producer_sha, "head_branch": branch},
                expected_branch=branch,
                contract_path=manifest_path,
                contract=manifest["combined_system_data_apfs"],
                current_manifest=manifest,
            )

    def test_apfs_generated_event_entries_are_excluded_without_dropping_source_paths(self):
        source = {
            "entries": [
                {"path": ".", "type": "directory"},
                {"path": "private/var", "type": "directory"},
                {"path": ".fseventsd", "type": "directory"},
                {"path": ".fseventsd/fseventsd-uuid", "type": "file"},
            ],
            "tree_sha256": "stale",
        }
        normalized = MODULE._without_generated_apfs_entries(source)
        self.assertEqual(
            [entry["path"] for entry in normalized["entries"]],
            [".", "private/var"],
        )
        self.assertEqual(normalized["entry_count"], 2)
        self.assertNotEqual(normalized["tree_sha256"], "stale")

    def test_live_store_partition_derives_host_from_store_not_attach_snapshot(self):
        source = (ROOT / "scripts/ci/build_y35a_combined_apfs.py").read_text()
        self.assertIn("def _live_store_partition_for_container(", source)
        self.assertIn("store_partition = _live_store_partition_for_container(after_container)", source)
        self.assertNotIn("store_partition = _store_partition_from_container(whole_id, after_container)", source)
        self.assertIn('whole_id = re.fullmatch(r"(disk[0-9]+)s[0-9]+", store_partition).group(1)', source)

    def test_live_store_partition_rejects_renumbered_multi_store(self):
        container = {
            "PhysicalStores": [
                {"DeviceIdentifier": "disk2s2"},
                {"DeviceIdentifier": "disk9s1"},
            ]
        }
        with self.assertRaisesRegex(ValueError, "do not identify one GPT partition"):
            MODULE._live_store_partition_for_container(container)

    def test_live_store_partition_rejects_non_partition_store(self):
        container = {"PhysicalStores": [{"DeviceIdentifier": "disk2"}]}
        with self.assertRaisesRegex(ValueError, "do not identify one GPT partition"):
            MODULE._live_store_partition_for_container(container)

    def test_builder_replaces_stale_attach_identifier_for_cleanup(self):
        source = (ROOT / "scripts/ci/build_y35a_combined_apfs.py").read_text()
        self.assertIn("attached_devices[attached_devices.index(system_whole_device)] = whole", source)
        self.assertIn("system_whole_device = whole", source)


if __name__ == "__main__":
    unittest.main()
