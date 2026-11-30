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
SHA256_RE = re.compile(r"^[0-9a-f]{64}$")


def _require_sha256(value: object, label: str) -> str:
    if not isinstance(value, str) or not SHA256_RE.fullmatch(value):
        raise ValueError(f"{label} must be a lowercase SHA-256")
    return value


def validate_combined_gpt_apfs_relation(combined: dict) -> dict:
    """Recheck the GPT/APFS and physical-store relation at the consumer boundary."""
    relation = combined.get("gpt_apfs")
    if not isinstance(relation, dict):
        raise ValueError("combined report lacks GPT/APFS relation")
    partition_map = str(relation.get("partition_map_type", "")).upper()
    filesystem = str(relation.get("filesystem_type", "")).upper()
    if partition_map not in {"GPT", "GUID_PARTITION_SCHEME"}:
        raise ValueError("combined report does not prove a GPT partition map")
    if "APFS" not in filesystem and "APFS" not in str(relation.get("volume_content", "")).upper():
        raise ValueError("combined report does not prove an APFS volume")
    whole = str(relation.get("whole_disk", "")).removeprefix("/dev/")
    expected = str(relation.get("expected_whole_disk", "")).removeprefix("/dev/")
    parent = str(relation.get("volume_parent_whole_disk", "")).removeprefix("/dev/")
    volume = str(relation.get("volume_device", "")).removeprefix("/dev/")
    stores = relation.get("physical_stores")
    store_partition = str(relation.get("store_partition", "")).removeprefix("/dev/")
    if (not whole or not expected or not parent or not volume
            or whole != expected or parent != expected or volume == expected):
        raise ValueError("combined GPT/APFS relation has inconsistent disk identities")
    if (not isinstance(stores, list) or len(stores) != 1
            or not isinstance(stores[0], str)
            or stores[0].removeprefix("/dev/") != store_partition
            or not store_partition.startswith(expected + "s")):
        raise ValueError("combined APFS physical store is not one partition of the expected GPT disk")
    return {
        "partition_map_type": relation["partition_map_type"],
        "filesystem_type": relation.get("filesystem_type"),
        "whole_disk": whole,
        "volume_device": volume,
        "volume_parent_whole_disk": parent,
        "expected_whole_disk": expected,
        "physical_stores": [store_partition],
        "store_partition": store_partition,
    }


def validate_offline_qualification(combined: dict) -> dict:
    qualification = combined.get("qualification")
    required = {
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
    if not isinstance(qualification, dict) or any(
        qualification.get(field) != value for field, value in required.items()
    ):
        raise ValueError("combined report does not have the complete offline qualification")
    return dict(qualification)


def validate_combined_input_provenance(combined: dict) -> dict:
    lineage = combined.get("producer_lineage")
    inputs = combined.get("input_provenance")
    if not isinstance(lineage, dict) or not isinstance(inputs, dict):
        raise ValueError("combined report lacks producer lineage or input provenance")
    producer_sha = _require_sha256(lineage.get("source_system_tree_sha256"), "System source tree SHA-256")
    data_sha = _require_sha256(lineage.get("data_source_tree_sha256"), "Data source tree SHA-256")
    if lineage.get("producer_head_sha") != lineage.get("system_builder", {}).get("commit"):
        raise ValueError("combined producer lineage has inconsistent System producer SHA")
    if lineage.get("producer_head_sha") != lineage.get("data_builder", {}).get("commit"):
        raise ValueError("combined producer lineage has inconsistent Data producer SHA")
    for label in ("system", "data"):
        record = inputs.get(label)
        if not isinstance(record, dict):
            raise ValueError(f"combined input provenance lacks {label} inputs")
        for field in ("image", "report", "report_binding", "tree_metadata", "checksums"):
            if not isinstance(record.get(field), dict):
                raise ValueError(f"combined {label} input provenance lacks {field}")
            _require_sha256(record[field].get("sha256"), f"combined {label} {field} SHA-256")
        _require_sha256(record["tree_metadata"].get("tree_sha256"),
                        f"combined {label} tree SHA-256")
    if (inputs["system"]["image"].get("sha256") != combined.get("system_image_sha256")
            or inputs["data"]["image"].get("sha256") != combined.get("data_image_sha256")
            or inputs["system"]["tree_metadata"].get("tree_sha256")
            != combined.get("source_tree_sha256")
            or inputs["data"]["tree_metadata"].get("tree_sha256")
            != combined.get("data_tree_sha256")):
        raise ValueError("combined input provenance does not match report hashes")
    return {
        "producer_head_sha": lineage["producer_head_sha"],
        "source_system_tree_sha256": producer_sha,
        "data_source_tree_sha256": data_sha,
        "system_input_hashes": inputs["system"],
        "data_input_hashes": inputs["data"],
    }


def verify_checksum_manifest(path: Path, expected: dict[str, str]) -> None:
    records = {}
    for line in path.read_text().splitlines():
        fields = line.split(maxsplit=1)
        if len(fields) != 2 or not SHA256_RE.fullmatch(fields[0]):
            raise ValueError("combined SHA256SUMS is malformed")
        name = fields[1].lstrip("*")
        if Path(name).name != name or name in records:
            raise ValueError("combined SHA256SUMS has an unsafe or duplicate path")
        records[name] = fields[0]
    if records != expected:
        raise ValueError("combined SHA256SUMS does not bind exactly the combined outputs")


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
    if combined.get("status") != "offline-ios12-combined-system-data-apfs-built":
        raise ValueError("combined image is not the expected unqualified control artifact")
    qualification = validate_offline_qualification(combined)
    gpt_relation = validate_combined_gpt_apfs_relation(combined)
    input_provenance = validate_combined_input_provenance(combined)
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
    shared_relation = combined.get("shared_container_relation", {})
    if (not isinstance(shared_relation, dict)
            or not UUID_RE.fullmatch(str(shared_relation.get("container_uuid", "")))
            or shared_relation.get("container_uuid") != combined.get("gpt_apfs", {}).get("container_uuid")):
        raise ValueError("combined APFS container relation is missing")
    if (shared_relation.get("physical_stores") != gpt_relation.get("physical_stores")
            or shared_relation.get("store_partition") != gpt_relation.get("store_partition")):
        raise ValueError("combined APFS image must use one physical store")
    target = combined.get("target_image", {})
    if (target.get("path") != combined_image.name
            or target.get("bytes") != combined_image.stat().st_size
            or target.get("sha256") != sha256(combined_image)):
        raise ValueError("combined image bytes do not match its report")
    verify_checksum_manifest(combined_sums, {
        combined_image.name: sha256(combined_image),
        combined_report.name: sha256(combined_report),
        combined_binding.name: sha256(combined_binding),
    })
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
            "container_uuid": shared_relation["container_uuid"],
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
        "qualification": qualification,
        "producer_lineage": input_provenance,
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
