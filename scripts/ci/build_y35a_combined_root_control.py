#!/usr/bin/env python3
"""Bind a native RAM package to a combined System/Data APFS control artifact."""

from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
import re


UUID_RE = re.compile(
    r"^[0-9A-Fa-f]{8}-[0-9A-Fa-f]{4}-[0-9A-Fa-f]{4}-"
    r"[0-9A-Fa-f]{4}-[0-9A-Fa-f]{12}$"
)
SHA_RE = re.compile(r"^[0-9a-f]{64}$")
ARTIFACT_DIGEST_RE = re.compile(r"^sha256:[0-9a-f]{64}$")


def sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1 << 20), b""):
            digest.update(block)
    return digest.hexdigest()


def artifact_binding(record: dict, *, run_id: str, name: str,
                     artifact_id: int, digest: str, head_sha: str,
                     branch: str) -> dict:
    workflow_run = record.get("workflow_run", {})
    if (record.get("id") != artifact_id
            or record.get("name") != name
            or record.get("digest") != digest
            or record.get("expired") is not False
            or workflow_run.get("id") != int(run_id)
            or workflow_run.get("head_sha") != head_sha
            or workflow_run.get("head_branch") != branch
            or not ARTIFACT_DIGEST_RE.fullmatch(digest)):
        raise ValueError(f"artifact binding mismatch: {name}")
    return {
        "run_id": run_id,
        "head_sha": head_sha,
        "head_branch": branch,
        "artifact_id": artifact_id,
        "artifact_name": name,
        "artifact_digest": digest,
    }


def _find(root: Path, name: str) -> Path:
    matches = sorted(root.rglob(name))
    if len(matches) != 1:
        raise ValueError(f"expected exactly one {name}, found {len(matches)}")
    return matches[0]


def build(*, combined_dir: Path, package_dir: Path,
          combined_artifact: dict, package_artifact: dict,
          run_id: str, head_sha: str, branch: str,
          combined_artifact_id: int, combined_artifact_digest: str,
          package_artifact_id: int, package_artifact_digest: str,
          output: Path) -> dict:
    combined_dir = combined_dir.resolve(strict=True)
    package_dir = package_dir.resolve(strict=True)
    combined_image = _find(combined_dir, "y35a-combined-system-data-apfs.dmg")
    combined_report = _find(combined_dir, "y35a-combined-system-data-apfs.dmg.json")
    combined_binding = _find(combined_dir, "y35a-combined-system-data-apfs.dmg.json.binding.json")
    combined_sums = _find(combined_dir, "y35a-combined-system-data-apfs.SHA256SUMS")
    boot3 = _find(package_dir, "boot3.img")
    package_report = _find(package_dir, "package-provenance.json")
    package_manifest = _find(package_dir, "package-manifest.json")

    combined = json.loads(combined_report.read_text())
    package = json.loads(package_report.read_text())
    if (combined.get("status") != "offline-ios12-combined-system-data-apfs-built"
            or combined.get("qualification", {}).get("bootable") is not False
            or combined.get("qualification", {}).get("device_run_allowed") is not False
            or combined.get("qualification", {}).get("root_mount_bound") is not False
            or combined.get("qualification", {}).get("emmc_fallback_bound") is not False):
        raise ValueError("combined image is not the expected unqualified control artifact")
    if (package.get("status") != "offline-package-complete"
            or package.get("candidate_kind") != "launchd-diagnostic-ramboot"
            or package.get("qualification", {}).get("device_run_allowed") is not False
            or package.get("qualification", {}).get("runtime_qualified") is not False):
        raise ValueError("RAM package is not the expected unqualified diagnostic package")
    volumes = combined.get("volumes", {})
    system = volumes.get("system", {})
    data = volumes.get("data", {})
    for label, volume in (("System", system), ("Data", data)):
        if not isinstance(volume.get("uuid"), str) or not UUID_RE.fullmatch(volume["uuid"]):
            raise ValueError(f"{label} volume UUID is missing or malformed")
        if not SHA_RE.fullmatch(str(volume.get("tree_sha256", ""))):
            raise ValueError(f"{label} tree SHA-256 is missing or malformed")
    if system["uuid"].upper() == data["uuid"].upper():
        raise ValueError("System and Data volume UUIDs must differ")
    if combined.get("shared_container_relation", {}).get("container_uuid") is None:
        raise ValueError("combined APFS container relation is missing")
    if len(combined.get("shared_container_relation", {}).get("physical_stores", [])) != 1:
        raise ValueError("combined APFS image must use one physical store")
    target = combined.get("target_image", {})
    if (target.get("path") != combined_image.name
            or target.get("bytes") != combined_image.stat().st_size
            or target.get("sha256") != sha256(combined_image)):
        raise ValueError("combined image bytes do not match its report")
    package_native = package.get("native_build", {})
    if not package_native.get("run_id") or not package_native.get("head_sha"):
        raise ValueError("RAM package lacks native build provenance")

    combined_binding_record = artifact_binding(
        combined_artifact, run_id=run_id,
        name=f"y35a-combined-system-data-apfs-{run_id}",
        artifact_id=combined_artifact_id, digest=combined_artifact_digest,
        head_sha=head_sha, branch=branch,
    )
    package_binding = artifact_binding(
        package_artifact, run_id=run_id, name=f"y35a-ramboot-{run_id}",
        artifact_id=package_artifact_id, digest=package_artifact_digest,
        head_sha=head_sha, branch=branch,
    )
    report_binding = json.loads(combined_binding.read_text())
    if (report_binding.get("report_path") != combined_report.name
            or report_binding.get("report_sha256") != sha256(combined_report)):
        raise ValueError("combined report binding sidecar does not match report bytes")

    result = {
        "schema_version": 1,
        "status": "offline-combined-system-data-root-control-bound",
        "candidate_kind": "combined-system-data-launchd-diagnostic-control",
        "package_source": {"run_id": run_id, "head_sha": head_sha, "head_branch": branch},
        "combined_artifact": combined_binding_record,
        "package_artifact": package_binding,
        "combined_image": {
            "sha256": sha256(combined_image), "bytes": combined_image.stat().st_size,
            "report_sha256": sha256(combined_report),
            "binding_sha256": sha256(combined_binding),
            "checksums_sha256": sha256(combined_sums),
            "container_uuid": combined["shared_container_relation"]["container_uuid"],
            "system_volume_uuid": system["uuid"],
            "data_volume_uuid": data["uuid"],
            "system_tree_sha256": system["tree_sha256"],
            "data_tree_sha256": data["tree_sha256"],
        },
        "diagnostic_package": {
            "boot3_sha256": sha256(boot3), "boot3_bytes": boot3.stat().st_size,
            "manifest_sha256": sha256(package_manifest),
            "provenance_sha256": sha256(package_report),
            "native_run_id": package_native["run_id"],
            "native_head_sha": package_native["head_sha"],
        },
        "qualification": {
            "bootable": False, "runtime_qualified": False,
            "device_run_allowed": False, "root_mount_bound": False,
            "physical_card_binding": "pending", "emmc_fallback_bound": False,
        },
        "limitations": [
            "The combined image and RAM package are separate offline artifacts.",
            "XNU root selection and /private/var mount are not linked or runtime-qualified.",
            "TF card binding, eMMC fallback and Y35A device boot remain unverified.",
        ],
    }
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_text(json.dumps(result, indent=2, sort_keys=True) + "\n")
    (output.parent / "SHA256SUMS").write_text(f"{sha256(output)}  {output.name}\n")
    return result


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--combined-dir", type=Path, required=True)
    parser.add_argument("--package-dir", type=Path, required=True)
    parser.add_argument("--combined-artifact-json", type=Path, required=True)
    parser.add_argument("--package-artifact-json", type=Path, required=True)
    parser.add_argument("--run-id", required=True)
    parser.add_argument("--head-sha", required=True)
    parser.add_argument("--branch", required=True)
    parser.add_argument("--combined-artifact-id", type=int, required=True)
    parser.add_argument("--combined-artifact-digest", required=True)
    parser.add_argument("--package-artifact-id", type=int, required=True)
    parser.add_argument("--package-artifact-digest", required=True)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    result = build(
        combined_dir=args.combined_dir, package_dir=args.package_dir,
        combined_artifact=json.loads(args.combined_artifact_json.read_text()),
        package_artifact=json.loads(args.package_artifact_json.read_text()),
        run_id=args.run_id, head_sha=args.head_sha, branch=args.branch,
        combined_artifact_id=args.combined_artifact_id,
        combined_artifact_digest=args.combined_artifact_digest,
        package_artifact_id=args.package_artifact_id,
        package_artifact_digest=args.package_artifact_digest,
        output=args.output,
    )
    print(json.dumps(result, indent=2, sort_keys=True))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
