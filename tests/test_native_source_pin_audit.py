from __future__ import annotations

import hashlib
import json
from pathlib import Path
import tempfile
import unittest

from scripts.ci.audit_native_source_pins import audit


class NativeSourcePinAuditTests(unittest.TestCase):
    def test_tracked_text_check_is_only_declared_in_the_actions_validation_job(self):
        root = Path(__file__).resolve().parents[1]
        workflow = root / ".github/workflows/unixnu-validation.yml"
        text = workflow.read_text()
        self.assertIn("- name: Check tracked text", text)
        self.assertIn("set -euo pipefail", text)
        self.assertIn("PUSH_BASE_SHA: ${{ github.event.before }}", text)
        self.assertIn('git diff --check "$PUSH_BASE_SHA" "$GITHUB_SHA"', text)
        self.assertIn('git diff --check "${GITHUB_SHA}^" "$GITHUB_SHA"', text)

    def test_local_git_inventory_commands_are_separate_by_contract(self):
        root = Path(__file__).resolve().parents[1]
        sop = (root / "docs/sop/UNIXNU-EXECUTION-SOP.md").read_text()
        skill = (root / "docs/skills/unixnu-evidence-gate/SKILL.md").read_text()
        self.assertIn("不得将多个命令用 `;`、`&&` 或其他 shell 控制符串联", sop)
        self.assertIn("one command per tool call is required", skill)

    def test_reports_closed_candidate_pins_without_mutating_inputs(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            patch = root / "patches/phase-a.patch"
            provider_patch = root / "patches/apfs-provider.patch"
            data_mount_patch = root / "patches/data-mount.patch"
            verifier = root / "scripts/verify.py"
            provenance_path = root / "ci/provenance.json"
            manifest_path = root / "ci/manifest.json"
            for directory in (patch.parent, verifier.parent,
                              provenance_path.parent, manifest_path.parent):
                directory.mkdir(parents=True, exist_ok=True)
            patch.write_text("phase-a-source\n")
            provider_patch.write_text("apfs-provider-source\n")
            data_mount_patch.write_text("data-mount-source\n")
            verifier.write_text("static-verifier\n")
            patch_sha = hashlib.sha256(patch.read_bytes()).hexdigest()
            provider_patch_sha = hashlib.sha256(provider_patch.read_bytes()).hexdigest()
            data_mount_patch_sha = hashlib.sha256(data_mount_patch.read_bytes()).hexdigest()
            verifier_sha = hashlib.sha256(verifier.read_bytes()).hexdigest()
            phase = {"status": "pin-audit-pending",
                     "patch": "patches/phase-a.patch", "patch_sha256": "0" * 64}
            provider = {
                "version": 2,
                "status": "pin-audit-pending",
                "patch": "patches/apfs-provider.patch",
                "patch_sha256": "0" * 64,
                "required_boot_argument": "y35a-apfs-root=1",
                "failure_policy": "panic-before-root-selection",
            }
            data_mount = {
                "version": 1,
                "status": "pin-audit-pending-source-candidate",
                "patch": "patches/data-mount.patch",
                "patch_sha256": "0" * 64,
                "resolver_symbol": "_native_y35a_resolve_apfs_volume",
                "mount_symbol": "_native_y35a_mount_data_before_launchd",
                "mountpoint": "/private/var",
                "failure_policy": "panic-before-launchd",
            }
            pins = {
                "source": {"commit": "xnu-pin"},
                "patches": [
                    {"order": 0, "path": phase["patch"], "sha256": "0" * 64},
                    {"order": 1, "path": provider["patch"], "sha256": "0" * 64},
                    {"order": 2, "path": data_mount["patch"], "sha256": "0" * 64},
                ],
                "phase_a_amfi": phase,
                "apfs_preroot_provider": provider,
                "data_mount": data_mount,
                "static_verification": {"script": "scripts/verify.py", "sha256": "0" * 64},
            }
            provenance_path.write_text(json.dumps(pins, indent=2) + "\n")
            manifest = {
                "source_provenance": "ci/provenance.json",
                "source_provenance_sha256": "0" * 64,
                "patches": [
                    {"order": 0, "path": phase["patch"], "sha256": "0" * 64},
                    {"order": 1, "path": provider["patch"], "sha256": "0" * 64},
                    {"order": 2, "path": data_mount["patch"], "sha256": "0" * 64},
                ],
                "phase_a_amfi": phase,
                "apfs_preroot_provider": provider,
                "data_mount": data_mount,
                "static_verification": {"script": "scripts/verify.py", "sha256": "0" * 64},
            }
            manifest_path.write_text(json.dumps(manifest, indent=2) + "\n")
            original_manifest = manifest_path.read_bytes()
            original_provenance = provenance_path.read_bytes()

            report = audit(manifest_path, root)

            self.assertEqual(report["status"], "audit-only-not-applied")
            self.assertEqual(report["expected_pins"]["phase_a_status"],
                             "phase-a-hack-source-bound")
            self.assertEqual(report["expected_pins"]["phase_a_patch_sha256"], patch_sha)
            self.assertEqual(report["expected_pins"]["apfs_preroot_provider_status"],
                             "source-bound-fail-closed-native-candidate")
            self.assertEqual(report["expected_pins"]["apfs_preroot_provider_patch_sha256"],
                             provider_patch_sha)
            self.assertEqual(report["expected_pins"]["data_mount_status"],
                             "source-bound-native-candidate")
            self.assertEqual(report["expected_pins"]["data_mount_patch_sha256"],
                             data_mount_patch_sha)
            self.assertEqual(report["expected_pins"]["static_verifier_sha256"], verifier_sha)
            self.assertEqual(manifest_path.read_bytes(), original_manifest)
            self.assertEqual(provenance_path.read_bytes(), original_provenance)
            self.assertFalse(report["qualification"]["native_build_executed"])

            for value in (manifest, pins):
                phase_contract = value["phase_a_amfi"]
                phase_contract["status"] = "phase-a-hack-source-bound"
                phase_contract["patch_sha256"] = patch_sha
                provider_contract = value["apfs_preroot_provider"]
                provider_contract["status"] = "source-bound-fail-closed-native-candidate"
                provider_contract["patch_sha256"] = provider_patch_sha
                data_contract = value["data_mount"]
                data_contract["status"] = "source-bound-native-candidate"
                data_contract["patch_sha256"] = data_mount_patch_sha
                value["static_verification"]["sha256"] = verifier_sha
                for item in value["patches"]:
                    if item["path"] == phase["patch"]:
                        item["sha256"] = patch_sha
                    elif item["path"] == provider["patch"]:
                        item["sha256"] = provider_patch_sha
                    elif item["path"] == data_mount["patch"]:
                        item["sha256"] = data_mount_patch_sha
            provenance_path.write_text(json.dumps(pins, indent=2) + "\n")
            manifest["source_provenance_sha256"] = hashlib.sha256(
                provenance_path.read_bytes()).hexdigest()
            manifest_path.write_text(json.dumps(manifest, indent=2) + "\n")
            source_bound_manifest = manifest_path.read_bytes()
            source_bound_provenance = provenance_path.read_bytes()

            bound_report = audit(manifest_path, root)

            self.assertEqual(bound_report["status"], "source-bound-verified")
            self.assertEqual(bound_report["expected_pins"]["phase_a_patch_sha256"], patch_sha)
            self.assertEqual(bound_report["expected_pins"]["apfs_preroot_provider_patch_sha256"],
                             provider_patch_sha)
            self.assertEqual(manifest_path.read_bytes(), source_bound_manifest)
            self.assertEqual(provenance_path.read_bytes(), source_bound_provenance)

            stale_pin = "f" * 64
            manifest["phase_a_amfi"]["patch_sha256"] = stale_pin
            pins["phase_a_amfi"]["patch_sha256"] = stale_pin
            for value in (manifest, pins):
                for item in value["patches"]:
                    if item["path"] == phase["patch"]:
                        item["sha256"] = stale_pin
            provenance_path.write_text(json.dumps(pins, indent=2) + "\n")
            manifest["source_provenance_sha256"] = hashlib.sha256(
                provenance_path.read_bytes()).hexdigest()
            manifest_path.write_text(json.dumps(manifest, indent=2) + "\n")
            with self.assertRaisesRegex(ValueError, "Phase-A source-bound patch pin"):
                audit(manifest_path, root)

    def test_rejects_absolute_or_escaping_manifest_paths(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            (root / "ci").mkdir()
            manifest_path = root / "ci/manifest.json"
            provenance_path = root / "ci/provenance.json"
            provenance_path.write_text(json.dumps({}))
            manifest_path.write_text(json.dumps({"source_provenance": "/tmp/provenance.json"}))
            with self.assertRaisesRegex(ValueError, "relative and contained"):
                audit(manifest_path, root)


        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            (root / "patches").mkdir()
            (root / "scripts").mkdir()
            (root / "ci").mkdir()
            (root / "patches/phase-a.patch").write_text("patch\n")
            (root / "scripts/verify.py").write_text("verify\n")
            phase = {"patch": "patches/phase-a.patch", "patch_sha256": "0" * 64}
            provenance = {
                "phase_a_amfi": {**phase, "allowed_pid": 1},
                "patches": [{"path": phase["patch"], "sha256": "0" * 64}],
                "apfs_preroot_provider": {
                    "version": 2,
                    "status": "pin-audit-pending",
                    "patch": "patches/apfs-provider.patch",
                    "patch_sha256": "0" * 64,
                    "required_boot_argument": "y35a-apfs-root=1",
                    "failure_policy": "panic-before-root-selection",
                },
                "static_verification": {"script": "scripts/verify.py"},
            }
            provenance_path = root / "ci/provenance.json"
            provenance_path.write_text(json.dumps(provenance))
            manifest = {
                "source_provenance": "ci/provenance.json",
                "phase_a_amfi": {**phase, "allowed_pid": 2},
                "apfs_preroot_provider": provenance["apfs_preroot_provider"],
                "static_verification": {"script": "scripts/verify.py"},
                "patches": [{"path": phase["patch"], "sha256": "0" * 64}],
            }
            manifest_path = root / "ci/manifest.json"
            manifest_path.write_text(json.dumps(manifest))
            with self.assertRaisesRegex(ValueError, "contracts differ"):
                audit(manifest_path, root)


if __name__ == "__main__":
    unittest.main()
