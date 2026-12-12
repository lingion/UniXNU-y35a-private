#!/usr/bin/env python3
"""Report or verify candidate-native SHA-256 pins without modifying the worktree.

The script is intended to run in GitHub Actions when local UniXNU hashing is
prohibited. For pending candidates it predicts the exact manifest/provenance
hashes after binding the Phase-A and APFS pre-root provider patches and static
verifier to the bytes present in the commit. For already source-bound
candidates it verifies every stored pin and reports the same canonical hashes.
"""

from __future__ import annotations

import argparse
import copy
import hashlib
import json
from pathlib import Path


def sha256_bytes(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def sha256_file(path: Path) -> str:
    return sha256_bytes(path.read_bytes())


def repository_path(root: Path, value: str) -> Path:
    relative = Path(value)
    if relative.is_absolute() or ".." in relative.parts:
        raise ValueError(f"repository input path is not relative and contained: {value}")
    path = (root / relative).resolve(strict=True)
    if root not in path.parents:
        raise ValueError(f"repository input escapes its root: {value}")
    if not path.is_file():
        raise ValueError(f"repository input is not a file: {value}")
    return path


def audit(manifest_path: Path, repo_root: Path) -> dict:
    repo_root = repo_root.resolve(strict=True)
    manifest_path = manifest_path.resolve(strict=True)
    manifest = json.loads(manifest_path.read_text())
    provenance_path = repository_path(repo_root, manifest["source_provenance"])
    provenance = json.loads(provenance_path.read_text())

    phase_a = copy.deepcopy(manifest.get("phase_a_amfi"))
    provenance_phase_a = copy.deepcopy(provenance.get("phase_a_amfi"))
    if not isinstance(phase_a, dict) or not isinstance(provenance_phase_a, dict):
        raise ValueError("candidate manifest and provenance must both define phase_a_amfi")
    if phase_a != provenance_phase_a:
        raise ValueError("candidate manifest and provenance Phase-A contracts differ before pin audit")
    phase_status = phase_a.get("status")
    # The order-39 miniamfi swap binds a second source-bound form; the
    # pending transition still lands on the legacy PID1 form.
    if phase_status not in ("pin-audit-pending", "phase-a-hack-source-bound",
                            "miniamfi-swap-source-bound"):
        raise ValueError("Phase-A pin status must be pending or source-bound")
    phase_pending = phase_status == "pin-audit-pending"

    patch_path = phase_a.get("patch")
    verifier_path = manifest.get("static_verification", {}).get("script")
    if not isinstance(patch_path, str) or not isinstance(verifier_path, str):
        raise ValueError("candidate patch and static-verifier paths are required")
    patch_sha = sha256_file(repository_path(repo_root, patch_path))
    verifier_sha = sha256_file(repository_path(repo_root, verifier_path))

    provider = copy.deepcopy(manifest.get("apfs_preroot_provider"))
    provenance_provider = copy.deepcopy(provenance.get("apfs_preroot_provider"))
    if not isinstance(provider, dict) or not isinstance(provenance_provider, dict):
        raise ValueError("candidate manifest and provenance must both define apfs_preroot_provider")
    if provider != provenance_provider:
        raise ValueError("candidate manifest and provenance APFS provider contracts differ before pin audit")
    provider_status = provider.get("status")
    if (provider.get("version") != 2
            or provider_status not in ("pin-audit-pending", "source-bound-fail-closed-native-candidate")
            or provider.get("required_boot_argument") != "y35a-apfs-root=1"
            or provider.get("failure_policy") != "panic-before-root-selection"):
        raise ValueError("APFS provider must be fail-closed v2 with pending or source-bound pins")
    provider_pending = provider_status == "pin-audit-pending"
    if phase_pending != provider_pending:
        raise ValueError("Phase-A and APFS provider pins must transition together")
    provider_patch_path = provider.get("patch")
    if not isinstance(provider_patch_path, str):
        raise ValueError("APFS provider patch path is required")
    provider_patch_sha = sha256_file(repository_path(repo_root, provider_patch_path))

    data_mount = copy.deepcopy(manifest.get("data_mount"))
    provenance_data_mount = copy.deepcopy(provenance.get("data_mount"))
    if not isinstance(data_mount, dict) or not isinstance(provenance_data_mount, dict):
        raise ValueError("candidate manifest and provenance must both define data_mount")
    if data_mount != provenance_data_mount:
        raise ValueError("candidate manifest and provenance Data mount contracts differ")
    data_mount_status = data_mount.get("status")
    if data_mount_status not in ("pin-audit-pending-source-candidate",
                                 "source-bound-native-candidate"):
        raise ValueError("Data mount status must be pending or source-bound")
    data_mount_patch_path = data_mount.get("patch")
    if not isinstance(data_mount_patch_path, str):
        raise ValueError("Data mount patch path is required")
    data_mount_patch_sha = sha256_file(repository_path(repo_root, data_mount_patch_path))

    for value, label in ((manifest, "manifest"), (provenance, "provenance")):
        contract = value["phase_a_amfi"]
        matching = [item for item in value.get("patches", []) if item.get("path") == patch_path]
        if len(matching) != 1:
            raise ValueError(f"{label} must contain the Phase-A patch exactly once")
        if phase_pending:
            contract["patch_sha256"] = patch_sha
            contract["status"] = "phase-a-hack-source-bound"
            matching[0]["sha256"] = patch_sha
        elif (contract.get("patch_sha256") != patch_sha
              or contract.get("status") not in ("phase-a-hack-source-bound",
                                                "miniamfi-swap-source-bound")
              or matching[0].get("sha256") != patch_sha):
            raise ValueError(f"{label} Phase-A source-bound patch pin does not match the current source")
        provider_contract = value["apfs_preroot_provider"]
        provider_matching = [item for item in value.get("patches", [])
                             if item.get("path") == provider_patch_path]
        if len(provider_matching) != 1:
            raise ValueError(f"{label} must contain the APFS provider patch exactly once")
        if provider_pending:
            provider_contract["patch_sha256"] = provider_patch_sha
            provider_contract["status"] = "source-bound-fail-closed-native-candidate"
            provider_matching[0]["sha256"] = provider_patch_sha
        elif (provider_contract.get("patch_sha256") != provider_patch_sha
              or provider_contract.get("status") != "source-bound-fail-closed-native-candidate"
              or provider_matching[0].get("sha256") != provider_patch_sha):
            raise ValueError(f"{label} APFS provider source-bound patch pin does not match the current source")
        data_contract = value["data_mount"]
        data_matching = [item for item in value.get("patches", [])
                         if item.get("path") == data_mount_patch_path]
        if len(data_matching) != 1:
            raise ValueError(f"{label} must contain the Data mount patch exactly once")
        if data_mount_status == "pin-audit-pending-source-candidate":
            data_contract["patch_sha256"] = data_mount_patch_sha
            data_contract["status"] = "source-bound-native-candidate"
            data_matching[0]["sha256"] = data_mount_patch_sha
        elif (data_contract.get("patch_sha256") != data_mount_patch_sha
              or data_contract.get("status") != "source-bound-native-candidate"
              or data_matching[0].get("sha256") != data_mount_patch_sha):
            raise ValueError(f"{label} Data mount source-bound patch pin does not match the current source")
        static = value.get("static_verification", {})
        if static.get("script") != verifier_path:
            raise ValueError(f"{label} static-verifier path differs from the native manifest")
        if phase_pending:
            static["sha256"] = verifier_sha
        elif static.get("sha256") != verifier_sha:
            raise ValueError(f"{label} static-verifier pin does not match the current source")

    # The tracked JSON files are formatted with Python's standard two-space
    # serializer. Refuse formatting drift so the predicted byte hash cannot
    # silently differ from a manually applied pin update.
    provenance_original = provenance_path.read_text()
    manifest_original = manifest_path.read_text()
    if (json.dumps(json.loads(provenance_original), indent=2) + "\n") != provenance_original:
        raise ValueError("source provenance is not in the canonical two-space JSON format")
    if (json.dumps(json.loads(manifest_original), indent=2) + "\n") != manifest_original:
        raise ValueError("native manifest is not in the canonical two-space JSON format")

    provenance_bytes = (json.dumps(provenance, indent=2) + "\n").encode("utf-8")
    provenance_sha = sha256_bytes(provenance_bytes)
    if phase_pending:
        manifest["source_provenance_sha256"] = provenance_sha
    elif manifest.get("source_provenance_sha256") != provenance_sha:
        raise ValueError("source-bound provenance SHA does not match the canonical provenance file")
    manifest_bytes = (json.dumps(manifest, indent=2) + "\n").encode("utf-8")
    return {
        "schema": 1,
        "status": "audit-only-not-applied" if phase_pending else "source-bound-verified",
        "manifest_path": manifest_path.relative_to(repo_root).as_posix(),
        "source_provenance_path": manifest["source_provenance"],
        "expected_pins": {
            "phase_a_status": ("phase-a-hack-source-bound" if phase_pending
                               else phase_status),
            "phase_a_patch_sha256": patch_sha,
            "apfs_preroot_provider_status": "source-bound-fail-closed-native-candidate",
            "apfs_preroot_provider_patch_sha256": provider_patch_sha,
            "data_mount_status": "source-bound-native-candidate",
            "data_mount_patch_sha256": data_mount_patch_sha,
            "static_verifier_sha256": verifier_sha,
            "source_provenance_sha256": provenance_sha,
            "native_manifest_sha256": sha256_bytes(manifest_bytes),
        },
        "qualification": {
            "native_build_executed": False,
            "kernel_artifact_produced": False,
            "device_run_allowed": False,
        },
    }


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--manifest", type=Path, required=True)
    parser.add_argument("--repo-root", type=Path, default=Path.cwd())
    args = parser.parse_args()
    print(json.dumps(audit(args.manifest, args.repo_root), indent=2, sort_keys=True))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
