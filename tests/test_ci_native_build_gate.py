from __future__ import annotations

import copy
import importlib.util
import json
from pathlib import Path
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[1]
SPEC = importlib.util.spec_from_file_location(
    "run_native_build", ROOT / "scripts/ci/run_native_build.py")
MODULE = importlib.util.module_from_spec(SPEC)
assert SPEC.loader is not None
SPEC.loader.exec_module(MODULE)


class NativeBuildGateTests(unittest.TestCase):
    def test_plan_workflow_fails_when_native_plan_command_fails(self):
        workflow = (ROOT / ".github/workflows/unixnu-native-build.yml").read_text()
        step_start = workflow.index("      - name: Validate native manifest and print command")
        step_end = workflow.index("      - name: Run native build", step_start)
        plan_step = workflow[step_start:step_end]
        strict_mode = plan_step.index("set -euo pipefail")
        command = plan_step.index("python scripts/ci/run_native_build.py")
        pipeline = plan_step.index("--plan-only | tee")
        self.assertLess(strict_mode, command)
        self.assertLess(command, pipeline)

    def test_static_verifier_args_are_appended_once(self):
        command = ["python3", "build.py"]
        MODULE.append_static_verifier_args(command, Path("verify.py"), "a" * 64)
        self.assertEqual(command.count("--static-verifier"), 1)
        self.assertEqual(command.count("--static-verifier-sha256"), 1)
        with self.assertRaisesRegex(ValueError, "must not be duplicated"):
            MODULE.append_static_verifier_args(command, Path("verify.py"), "a" * 64)

    def test_static_verifier_must_match_pinned_source_hash(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            verifier = root / "verify.py"
            verifier.write_text("print('verified')\n")
            manifest = {"static_verification": {
                "script": "verify.py", "sha256": MODULE.sha256(verifier)}}
            path, digest = MODULE.validate_static_verifier(manifest, root)
            self.assertEqual(path, verifier)
            self.assertEqual(digest, MODULE.sha256(verifier))
            manifest["static_verification"]["sha256"] = "0" * 64
            with self.assertRaisesRegex(SystemExit, "SHA-256 does not match"):
                MODULE.validate_static_verifier(manifest, root)

    def test_source_provenance_must_match_ordered_manifest_and_dependencies(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            source_path = root / "source.json"
            patches = [{"order": 0, "target_tree": "xnu-source", "path": "p.patch", "sha256": "a" * 64}]
            source = {
                "source": {"commit": "xnu-pin"},
                "patches": patches,
                "external_driver_patches": [],
                "source_diff": None,
                "kernel_dependency_versions": {
                    "libdispatch": "dispatch-pin", "libplatform": "platform-pin"},
                "native_input_commits": {
                    "availability": "availability-commit", "libdispatch": "dispatch-commit",
                    "libplatform": "platform-commit", "llvm": "llvm-commit", "libc": "libc-commit"},
                "static_verification": {"script": "verify.py", "sha256": "z" * 64},
            }
            source_path.write_text(json.dumps(source))
            verifier = root / "verify.py"
            verifier.write_text("print('fixture')\n")
            source["static_verification"]["sha256"] = MODULE.sha256(verifier)
            source_path.write_text(json.dumps(source))
            manifest = {
                "source_ref": "xnu-pin", "source_provenance": "source.json",
                "source_provenance_sha256": MODULE.sha256(source_path),
                "static_verification": {"script": "verify.py", "sha256": MODULE.sha256(verifier)},
                "patches": patches,
                "external_driver_patches": [],
                "native_inputs": {
                    "availability_commit": "availability-commit",
                    "libdispatch_tag": "dispatch-pin", "libdispatch_commit": "dispatch-commit",
                    "libplatform_tag": "platform-pin", "libplatform_commit": "platform-commit",
                    "llvm_commit": "llvm-commit", "libc_commit": "libc-commit"},
            }
            self.assertEqual(MODULE.validate_native_provenance(manifest, root), source)
            manifest["patches"][0]["sha256"] = "b" * 64
            with self.assertRaisesRegex(SystemExit, "ordered XNU patch list"):
                MODULE.validate_native_provenance(manifest, root)

    def test_phase_a_amfi_requires_matching_bounded_source_contract(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            verifier = root / "verify.py"
            verifier.write_text("print('fixture')\n")
            bound_patch_sha = "a" * 64
            phase_patch = {
                "order": 0,
                "target_tree": "xnu-source",
                "path": "patches/xnu/native-y35a-phase-a-amfi-pid1.patch",
                "sha256": bound_patch_sha,
            }
            phase_contract = {
                "version": 1,
                "status": "phase-a-hack-source-bound",
                "patch": phase_patch["path"],
                "patch_sha256": bound_patch_sha,
                "policy_name": "AMFI",
                "allowed_request": 90,
                "allowed_pid": 1,
                "output_flags": 255,
                "other_requests": "ENOPOLICY",
                "vnode_signature_bypass": False,
                "trustcache_or_ppl_implementation": False,
                "original_amfi_kext_selected_for_prelink": False,
                "device_run_allowed": False,
            }
            source = {
                "source": {"commit": "xnu-pin"},
                "patches": [phase_patch],
                "external_driver_patches": [],
                "source_diff": None,
                "kernel_dependency_versions": {
                    "libdispatch": "dispatch-pin", "libplatform": "platform-pin"},
                "native_input_commits": {
                    "availability": "availability-commit", "libdispatch": "dispatch-commit",
                    "libplatform": "platform-commit", "llvm": "llvm-commit", "libc": "libc-commit"},
                "static_verification": {"script": "verify.py", "sha256": MODULE.sha256(verifier)},
                "phase_a_amfi": copy.deepcopy(phase_contract),
            }
            source_path = root / "source.json"
            source_path.write_text(json.dumps(source))
            manifest = {
                "source_ref": "xnu-pin",
                "source_provenance": "source.json",
                "source_provenance_sha256": MODULE.sha256(source_path),
                "static_verification": {"script": "verify.py", "sha256": MODULE.sha256(verifier)},
                "patches": copy.deepcopy([phase_patch]),
                "external_driver_patches": [],
                "build": {"flags": ["--phase-a-amfi"]},
                "phase_a_amfi": copy.deepcopy(phase_contract),
                "native_inputs": {
                    "availability_commit": "availability-commit",
                    "libdispatch_tag": "dispatch-pin", "libdispatch_commit": "dispatch-commit",
                    "libplatform_tag": "platform-pin", "libplatform_commit": "platform-commit",
                    "llvm_commit": "llvm-commit", "libc_commit": "libc-commit"},
            }
            self.assertEqual(MODULE.validate_native_provenance(manifest, root), source)
            source["phase_a_amfi"]["status"] = "pin-audit-pending"
            source["phase_a_amfi"]["patch_sha256"] = "0" * 64
            source["patches"][0]["sha256"] = "0" * 64
            source_path.write_text(json.dumps(source))
            manifest["phase_a_amfi"]["status"] = "pin-audit-pending"
            manifest["phase_a_amfi"]["patch_sha256"] = "0" * 64
            manifest["patches"][0]["sha256"] = "0" * 64
            manifest["source_provenance_sha256"] = MODULE.sha256(source_path)
            with self.assertRaisesRegex(SystemExit, "pins are pending"):
                MODULE.validate_native_provenance(manifest, root)
            source["phase_a_amfi"]["status"] = "phase-a-hack-source-bound"
            source["phase_a_amfi"]["patch_sha256"] = bound_patch_sha
            source["patches"][0]["sha256"] = bound_patch_sha
            source_path.write_text(json.dumps(source))
            manifest["phase_a_amfi"]["status"] = "phase-a-hack-source-bound"
            manifest["phase_a_amfi"]["patch_sha256"] = bound_patch_sha
            manifest["patches"][0]["sha256"] = bound_patch_sha
            manifest["source_provenance_sha256"] = MODULE.sha256(source_path)
            source["phase_a_amfi"]["allowed_pid"] = 2
            source_path.write_text(json.dumps(source))
            manifest["source_provenance_sha256"] = MODULE.sha256(source_path)
            with self.assertRaisesRegex(SystemExit, "contracts differ"):
                MODULE.validate_native_provenance(manifest, root)

    def test_prepared_input_manifest_must_match_every_pinned_dependency(self):
        with tempfile.TemporaryDirectory() as temp:
            path = Path(temp) / "native-inputs.json"
            expected = {
                "availability_tag": "availability-pin", "availability_commit": "availability-commit",
                "libdispatch_tag": "dispatch-pin", "libdispatch_commit": "dispatch-commit",
                "libplatform_tag": "platform-pin", "libplatform_commit": "platform-commit",
                "llvm_commit": "llvm-commit",
                "libc_commit": "libc-commit",
            }
            data = {
                "source": {"xnu_commit": "xnu-pin", **expected},
                "trees": {"fakeroot_sha256": "a" * 64, "sdk_overlay_sha256": "b" * 64,
                          "xcrun_wrapper_sha256": "c" * 64},
            }
            path.write_text(json.dumps(data))
            roots = [Path(temp) / name for name in ("fakeroot", "sdk", "wrapper")]
            for root in roots[:2]:
                root.mkdir()
            roots[2].write_text("wrapper")
            roots[2].chmod(0o755)
            data["paths"] = dict(zip(("fakeroot", "sdk_overlay", "xcrun_wrapper"),
                                     map(str, roots)))
            data["trees"] = {
                "fakeroot_sha256": MODULE.tree_sha256(roots[0]),
                "sdk_overlay_sha256": MODULE.tree_sha256(roots[1]),
                "xcrun_wrapper_sha256": MODULE.sha256(roots[2]),
            }
            path.write_text(json.dumps(data))
            MODULE.validate_native_inputs_manifest(
                path, expected, source_ref="xnu-pin", fakeroot=roots[0],
                sdk_overlay=roots[1], xcrun_wrapper=roots[2])
            data["source"]["libplatform_tag"] = "wrong-pin"
            path.write_text(json.dumps(data))
            with self.assertRaisesRegex(SystemExit, "prepared native input versions"):
                MODULE.validate_native_inputs_manifest(
                    path, expected, source_ref="xnu-pin", fakeroot=roots[0],
                    sdk_overlay=roots[1], xcrun_wrapper=roots[2])


if __name__ == "__main__":
    unittest.main()
