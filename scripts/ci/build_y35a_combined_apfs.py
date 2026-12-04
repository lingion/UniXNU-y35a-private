#!/usr/bin/env python3
"""Combine the exact System control and private/var Data seed in CI only."""

from __future__ import annotations

import argparse
import hashlib
import json
import os
from pathlib import Path
import plistlib
import re
import shutil
import subprocess
import tempfile

from build_y35a_system_apfs_control import (
    attached_device,
    control_image_attach_command,
    diff_tree_manifests,
    restore_target_directory_and_entry_mtimes,
    run_checked,
    sha256,
    target_root_chown_command,
)
from build_y35a_data_apfs_seed import validate_data_seed_report, validate_data_seed_tree_metadata
from build_y35a_tf_apfs_image import tree_metadata_manifest, validate_gpt_apfs


ROOT = Path(__file__).resolve().parents[2]
_UUID_RE = re.compile(
    r"^[0-9A-Fa-f]{8}-[0-9A-Fa-f]{4}-[0-9A-Fa-f]{4}-"
    r"[0-9A-Fa-f]{4}-[0-9A-Fa-f]{12}$"
)
_SHA256_RE = re.compile(r"^[0-9a-f]{64}$")


def _require_sha256(value: object, label: str) -> str:
    if not isinstance(value, str) or not _SHA256_RE.fullmatch(value):
        raise ValueError(f"{label} must be a lowercase SHA-256")
    return value


def _producer_manifest_sha_is_allowed(report_sha: str, contract: dict) -> bool:
    current_sha = contract["_current_manifest_sha256"]
    if report_sha == current_sha:
        return True
    allowed = contract.get("allowed_producer_manifest_sha256", [])
    if not isinstance(allowed, list) or any(
        not isinstance(value, str) or not _SHA256_RE.fullmatch(value)
        for value in allowed
    ):
        raise ValueError("combined contract has malformed producer manifest allowlist")
    return report_sha in allowed


def _validate_producer_report_identity(
    report: dict,
    run: dict,
    *,
    report_label: str,
    expected_builder_path: str,
    expected_contract_kind: str,
    contract_path: Path,
    contract: dict,
) -> dict:
    builder = report.get("builder")
    report_contract = report.get("contract")
    if not isinstance(builder, dict) or not isinstance(report_contract, dict):
        raise ValueError(f"{report_label} report lacks builder or contract identity")
    builder_path = ROOT / expected_builder_path
    if (builder.get("path") != expected_builder_path
            or not builder_path.is_file()
            or builder.get("sha256") != sha256(builder_path)
            or not re.fullmatch(r"[0-9a-f]{40}", str(builder.get("commit", "")))
            or builder.get("commit") != run.get("headSha")):
        raise ValueError(f"{report_label} report builder identity does not match its producer run")
    contract_relative = contract_path.relative_to(ROOT).as_posix()
    if (report_contract.get("path") != contract_relative
            or report_contract.get("kind") != expected_contract_kind
            or not _SHA256_RE.fullmatch(str(report_contract.get("sha256", "")))):
        raise ValueError(f"{report_label} report contract identity is malformed")
    if not _producer_manifest_sha_is_allowed(report_contract["sha256"], contract):
        raise ValueError(
            f"{report_label} producer manifest SHA is stale and is not explicitly permitted"
        )
    return {
        "path": builder.get("path"),
        "sha256": builder.get("sha256"),
        "commit": builder.get("commit"),
        "contract_path": report_contract.get("path"),
        "contract_sha256": report_contract.get("sha256"),
        "contract_kind": report_contract.get("kind"),
    }


def validate_producer_lineage(
    system_report: dict,
    data_report: dict,
    system_run: dict,
    data_run: dict,
    system_binding: dict,
    data_binding: dict,
    *,
    expected_branch: str,
    contract_path: Path,
    contract: dict,
    current_manifest: dict,
) -> dict:
    """Validate the two producer reports without binding them to this consumer SHA.

    The System and Data jobs may have been produced by an earlier commit when the
    producer implementation and relevant manifest are unchanged.  They must,
    however, be one coherent producer pair with identical run SHA and source
    System lineage.  The combined consumer's own builder commit is recorded
    separately and is intentionally not compared with this producer SHA.
    """
    producer_contract = dict(current_manifest)
    producer_contract["_current_manifest_sha256"] = sha256(contract_path)
    if "allowed_producer_manifest_sha256" in contract:
        producer_contract["allowed_producer_manifest_sha256"] = contract[
            "allowed_producer_manifest_sha256"
        ]
    system_builder = _validate_producer_report_identity(
        system_report, system_run,
        report_label="System",
        expected_builder_path="scripts/ci/build_y35a_system_apfs_control.py",
        expected_contract_kind="offline-system-root-apfs-control",
        contract_path=contract_path,
        contract=producer_contract,
    )
    data_builder = _validate_producer_report_identity(
        data_report, data_run,
        report_label="Data",
        expected_builder_path="scripts/ci/build_y35a_data_apfs_seed.py",
        expected_contract_kind="offline-ios12-data-apfs-seed",
        contract_path=contract_path,
        contract=producer_contract,
    )
    producer_sha = system_binding.get("head_sha")
    if (producer_sha != data_binding.get("head_sha")
            or producer_sha != system_run.get("headSha")
            or producer_sha != data_run.get("headSha")):
        raise ValueError("System and Data producers must bind the same head SHA")
    if (system_binding.get("head_branch") != expected_branch
            or data_binding.get("head_branch") != expected_branch
            or system_binding.get("head_branch") != data_binding.get("head_branch")):
        raise ValueError("System and Data producers must bind the same expected branch")

    system_origin = system_report.get("source_system_artifact")
    data_origin = data_report.get("source_system_artifact")
    if not isinstance(system_origin, dict) or not isinstance(data_origin, dict):
        raise ValueError("System and Data reports lack their common System source binding")
    for field in ("run_id", "head_sha", "artifact_id", "artifact_name", "artifact_digest"):
        if data_origin.get(field) != system_origin.get(field):
            raise ValueError(f"Data seed source binding differs from System source: {field}")
    if (system_report.get("source_system_image_sha256")
            != data_origin.get("system_image_sha256")
            or system_report.get("source_system_report_sha256")
            != data_origin.get("source_report_sha256")):
        raise ValueError("System and Data reports do not share the same System source report")
    for label, value in (
        ("System source image SHA-256", system_report.get("source_system_image_sha256")),
        ("System source report SHA-256", system_report.get("source_system_report_sha256")),
        ("Data lineage image SHA-256", data_origin.get("system_image_sha256")),
        ("Data lineage report SHA-256", data_origin.get("source_report_sha256")),
    ):
        _require_sha256(value, label)
    source_tree_sha = system_report.get("source_system_tree_sha256")
    data_source_tree_sha = data_report.get("source_tree_sha256")
    for label, value in (
        ("System source tree SHA-256", source_tree_sha),
        ("Data source tree SHA-256", data_source_tree_sha),
        ("System target tree SHA-256", system_report.get("target_tree_sha256")),
        ("Data target tree SHA-256", data_report.get("target_tree_sha256")),
    ):
        _require_sha256(value, label)
    return {
        "producer_head_sha": producer_sha,
        "producer_head_branch": expected_branch,
        "system_builder": system_builder,
        "data_builder": data_builder,
        "source_system_artifact": dict(system_origin),
        "source_system_report_sha256": system_report["source_system_report_sha256"],
        "source_system_image_sha256": system_report["source_system_image_sha256"],
        "source_system_tree_sha256": source_tree_sha,
        "data_source_path": data_report.get("source_path"),
        "data_source_tree_sha256": data_source_tree_sha,
    }


def _input_file_binding(path: Path) -> dict:
    return {"path": path.name, "bytes": path.stat().st_size, "sha256": sha256(path)}


def _validate_input_sidecars(
    report: dict,
    image: Path,
    report_path: Path,
    tree_path: Path,
    checksums_path: Path,
    tree: dict,
) -> dict:
    tree_contract = report.get("tree_metadata_manifest")
    if not isinstance(tree_contract, dict):
        raise ValueError("producer report lacks tree metadata sidecar identity")
    if (tree_contract.get("path") != tree_path.name
            or tree_contract.get("bytes") != tree_path.stat().st_size
            or tree_contract.get("sha256") != sha256(tree_path)
            or tree.get("tree_sha256") != report.get("target_tree_sha256")):
        raise ValueError("producer tree metadata sidecar does not match its report")
    binding_path = report_path.with_name(report_path.name + ".binding.json")
    return {
        "image": _input_file_binding(image),
        "report": _input_file_binding(report_path),
        "report_binding": _input_file_binding(binding_path),
        "tree_metadata": {
            **_input_file_binding(tree_path),
            "tree_sha256": tree.get("tree_sha256"),
            "entries_sha256": tree_contract.get("entries_sha256"),
        },
        "checksums": _input_file_binding(checksums_path),
    }


def validate_combined_contract(contract: dict) -> dict:
    if (contract.get("kind") != "offline-ios12-combined-system-data-apfs"
            or contract.get("partition_layout") != "GPTSPUD"
            or contract.get("filesystem") != "APFS"
            or contract.get("system_volume_name") != "IOS12-SYSTEM-CONTROL"
            or contract.get("data_volume_name") != "IOS12-DATA-SEED"
            or contract.get("metadata_round_trip_required") is not True
            or contract.get("bootable") is not False
            or contract.get("device_ready") is not False
            or contract.get("device_run_allowed") is not False
            or contract.get("runtime_qualified") is not False
            or contract.get("root_mount_bound") is not False
            or contract.get("physical_card_binding") != "pending"):
        raise ValueError("invalid combined System/Data APFS contract")
    return dict(contract)


def validate_artifact_binding(run: dict, artifact: dict, *, run_id: str,
                              artifact_id: int, artifact_digest: str,
                              artifact_name: str, expected_branch: str) -> dict:
    if (str(run.get("databaseId")) != run_id
            or run.get("workflowName") != "Y35A CI RAM-boot package"
            or run.get("conclusion") != "success"
            or run.get("headBranch") != expected_branch
            or not re.fullmatch(r"[0-9a-f]{40}", str(run.get("headSha", "")))
            or artifact.get("id") != artifact_id
            or artifact.get("name") != artifact_name
            or artifact.get("digest") != artifact_digest
            or artifact.get("expired") is not False
            or artifact.get("workflow_run", {}).get("id") != int(run_id)
            or artifact.get("workflow_run", {}).get("head_sha") != run.get("headSha")
            or artifact.get("workflow_run", {}).get("head_branch") != expected_branch
            or not re.fullmatch(r"sha256:[0-9a-f]{64}", artifact_digest)):
        raise ValueError(f"artifact binding mismatch for {artifact_name}")
    return {
        "run_id": run_id,
        "head_sha": run["headSha"],
        "head_branch": expected_branch,
        "artifact_id": artifact_id,
        "artifact_name": artifact_name,
        "artifact_digest": artifact_digest,
    }


def _containers(apfs_listing: dict) -> list[dict]:
    containers = apfs_listing.get("Containers")
    if isinstance(containers, list):
        return [item for item in containers if isinstance(item, dict)]
    return []


def _volume_rows(container: dict) -> list[dict]:
    volumes = container.get("Volumes", [])
    return [item for item in volumes if isinstance(item, dict)]


def _find_container_for_volume(apfs_listing: dict, volume_uuid: str | None,
                               volume_name: str) -> tuple[dict, dict]:
    matches = []
    for container in _containers(apfs_listing):
        for volume in _volume_rows(container):
            if volume_uuid:
                if volume.get("APFSVolumeUUID") == volume_uuid:
                    matches.append((container, volume))
            elif volume.get("Name") == volume_name:
                matches.append((container, volume))
    if len(matches) == 1:
        return matches[0]
    if not matches:
        raise ValueError(f"APFS volume not found: {volume_uuid or volume_name}")
    raise ValueError(f"APFS volume identity is ambiguous: {volume_uuid or volume_name}")


def _require_uuid(value: object, label: str) -> str:
    if not isinstance(value, str) or not _UUID_RE.fullmatch(value):
        raise ValueError(f"{label} must be a UUID")
    return value.upper()


def _validate_system_control_report(report: dict, image: Path, tree: dict) -> None:
    if (report.get("schema_version") != 1
            or report.get("status") != "offline-system-root-apfs-control-built"
            or report.get("candidate_kind") != "pinned-j96ap-system-root-apfs-control"):
        raise ValueError("System input report is not a verified APFS control report")
    qualification = report.get("qualification", {})
    if any(qualification.get(field) is not False for field in (
            "bootable", "device_ready", "device_run_allowed", "runtime_qualified",
            "y35a_board_qualified", "stock_pd1502a_qcdt_bound", "root_selection_bound",
            "emmc_fallback_bound")):
        raise ValueError("System control report is qualified or incomplete")
    target = report.get("target_image", {})
    if (target.get("path") != image.name
            or target.get("bytes") != image.stat().st_size
            or target.get("sha256") != sha256(image)):
        raise ValueError("System control image does not match its report")
    volume = report.get("target_apfs_volume", {})
    _require_uuid(volume.get("uuid"), "System APFS volume UUID")
    if volume.get("filesystem_type") != "apfs":
        raise ValueError("System control report is not APFS")
    gpt = report.get("gpt_apfs", {})
    if gpt.get("partition_map_type") != "GPT" or gpt.get("filesystem_type") != "apfs":
        raise ValueError("System control report lacks GPT/APFS relation")
    if (tree.get("tree_sha256") != report.get("target_tree_sha256")
            or tree.get("target_tree_sha256") != report.get("target_tree_sha256")):
        raise ValueError("System control tree metadata does not match its report")


def _store_partition_for_whole(whole: str, disk_list: dict) -> str:
    for item in disk_list.get("AllDisksAndPartitions", []):
        if item.get("DeviceIdentifier") != whole:
            continue
        for partition in item.get("Partitions", []):
            if partition.get("Content") == "Apple_APFS":
                return partition["DeviceIdentifier"]
    raise ValueError("attached image has no Apple_APFS GPT partition")


def _store_partition_from_container(whole: str, container: dict) -> str:
    whole = whole.removeprefix("/dev/")
    stores = sorted({
        item.get("DeviceIdentifier")
        for item in container.get("PhysicalStores", [])
        if isinstance(item, dict) and isinstance(item.get("DeviceIdentifier"), str)
    })
    matches = [store for store in stores if store.startswith(whole + "s")]
    if len(matches) != 1:
        raise ValueError(f"APFS physical stores do not identify one partition of {whole}: {stores!r}")
    return matches[0]


def _live_store_partition_for_container(container: dict) -> str:
    """Resolve the single GPT physical store of an APFS container.

    ``diskutil apfs resizeContainer`` re-synthesizes the APFS container and can
    renumber the GPT backing disk of an attached image, so the device identifier
    captured at initial ``hdiutil attach`` time cannot be trusted after resizing.
    Instead derive the host GPT disk from the live physical-store identifier
    (``diskNsM`` -> ``diskN``) and prove that host really is a GPT whole disk.
    The container itself was already resolved through the pinned System volume
    UUID, so the store identity is bound to the exact attached input image.
    """
    stores = sorted({
        item.get("DeviceIdentifier")
        for item in container.get("PhysicalStores", [])
        if isinstance(item, dict) and isinstance(item.get("DeviceIdentifier"), str)
    })
    hosts = sorted({
        match.group(1)
        for store in stores
        for match in [re.fullmatch(r"(disk[0-9]+)s[0-9]+", store)]
        if match
    })
    if len(stores) != 1 or len(hosts) != 1:
        raise ValueError(f"APFS physical stores do not identify one GPT partition: {stores!r}")
    host = hosts[0]
    try:
        info = plistlib.loads(run_checked(
            ["diskutil", "info", "-plist", f"/dev/{host}"], text=False,
        ).stdout)
    except Exception as exc:  # pragma: no cover - defensive, runner specific
        raise ValueError(f"cannot inspect APFS physical-store host disk {host}: {exc}") from exc
    content = info.get("Content") or info.get("PartitionMapContent") or ""
    if content != "GUID_partition_scheme":
        raise ValueError(
            f"APFS physical-store host {host} is not a GPT whole disk: content={content!r}"
        )
    return stores[0]


def _attached_whole_device(output: bytes) -> str:
    entities = plistlib.loads(output).get("system-entities", [])
    for item in entities:
        value = item.get("dev-entry")
        if item.get("whole-disk") is True and isinstance(value, str) and value.startswith("/dev/"):
            return value
    for item in entities:
        value = item.get("dev-entry")
        if isinstance(value, str) and re.fullmatch(r"/dev/disk[0-9]+", value):
            return value
    return attached_device(output)


def _restore_data_entry_ownership(target_root: Path, source_manifest: dict) -> None:
    records = []
    for entry in source_manifest.get("entries", []):
        relative = entry.get("path")
        uid = entry.get("uid")
        gid = entry.get("gid")
        if (not isinstance(relative, str) or not isinstance(uid, int)
                or not isinstance(gid, int)):
            raise ValueError("Data tree manifest has invalid ownership metadata")
        records.append({"path": relative, "uid": uid, "gid": gid,
                        "type": entry.get("type")})
    script = r'''import json, os, sys
root = sys.argv[1]
for record in json.load(sys.stdin):
    relative = record["path"]
    path = root if relative == "." else os.path.join(root, *relative.split("/"))
    try:
        if record["type"] == "symlink":
            os.chown(path, record["uid"], record["gid"], follow_symlinks=False)
        else:
            os.chown(path, record["uid"], record["gid"])
    except FileNotFoundError:
        continue
'''
    command = ["/usr/bin/sudo", "-n", os.sys.executable, "-c", script,
               str(target_root)]
    result = subprocess.run(command, input=json.dumps(records), text=True,
                            capture_output=True)
    if result.returncode:
        raise RuntimeError(
            f"privileged Data ownership restore failed with exit {result.returncode}: "
            f"stdout={result.stdout or ''} stderr={result.stderr or ''}"
        )


def _without_generated_data_entries(manifest: dict) -> dict:
    entries = [
        entry for entry in manifest.get("entries", [])
        if entry.get("path") != ".fseventsd"
        and not str(entry.get("path", "")).startswith(".fseventsd/")
    ]
    canonical = json.dumps(entries, sort_keys=True, separators=(",", ":")).encode()
    return {**manifest, "entries": entries, "entry_count": len(entries),
            "tree_sha256": hashlib.sha256(canonical).hexdigest()}


def _without_generated_apfs_entries(manifest: dict) -> dict:
    """Ignore APFS-created event-log entries while retaining source paths."""
    entries = [
        entry for entry in manifest.get("entries", [])
        if entry.get("path") != ".fseventsd"
        and not str(entry.get("path", "")).startswith(".fseventsd/")
    ]
    canonical = json.dumps(entries, sort_keys=True, separators=(",", ":")).encode()
    return {**manifest, "entries": entries, "entry_count": len(entries),
            "tree_sha256": hashlib.sha256(canonical).hexdigest()}


def _restore_system_entry_ownership(target_root: Path, source_manifest: dict) -> list[dict]:
    records = []
    for entry in source_manifest.get("entries", []):
        relative = entry.get("path")
        uid = entry.get("uid")
        gid = entry.get("gid")
        if (not isinstance(relative, str) or not isinstance(uid, int)
                or not isinstance(gid, int)):
            raise ValueError("System tree manifest has invalid ownership metadata")
        records.append({"path": relative, "uid": uid, "gid": gid,
                        "type": entry.get("type")})
    script = r'''import errno, json, os, sys
root = sys.argv[1]
permission_denied = []
for record in json.load(sys.stdin):
    relative = record["path"]
    path = root if relative == "." else os.path.join(root, *relative.split("/"))
    try:
        if record["type"] == "symlink":
            os.chown(path, record["uid"], record["gid"], follow_symlinks=False)
        else:
            os.chown(path, record["uid"], record["gid"])
    except FileNotFoundError:
        continue
    except PermissionError as error:
        if error.errno != errno.EPERM:
            raise
        try:
            info = os.lstat(path)
            actual_uid, actual_gid = info.st_uid, info.st_gid
        except PermissionError as stat_error:
            if stat_error.errno != errno.EPERM:
                raise
            actual_uid = actual_gid = None
        permission_denied.append({
            "path": relative,
            "expected_uid": record["uid"], "expected_gid": record["gid"],
            "actual_uid": actual_uid, "actual_gid": actual_gid,
            "errno": error.errno, "errno_name": errno.errorcode.get(error.errno),
        })
print(json.dumps(permission_denied, sort_keys=True))
'''
    command = ["/usr/bin/sudo", "-n", os.sys.executable, "-c", script,
               str(target_root)]
    result = subprocess.run(command, input=json.dumps(records), text=True,
                            capture_output=True)
    if result.returncode:
        raise RuntimeError(
            f"privileged ownership restore failed with exit {result.returncode}: "
            f"stdout={result.stdout or ''} stderr={result.stderr or ''}"
        )
    try:
        return json.loads(result.stdout)
    except (TypeError, json.JSONDecodeError) as error:
        raise RuntimeError("privileged ownership restore returned malformed diagnostics") from error


def _restore_missing_source_directories(target_root: Path, source_manifest: dict) -> None:
    """Recreate real source directories omitted while adding the Data volume."""
    directories = sorted({
        entry["path"] for entry in source_manifest.get("entries", [])
        if entry.get("type") == "directory" and entry.get("path") != "."
    }, key=lambda path: (path.count("/"), path))
    script = r'''import json, os, stat, sys
root = sys.argv[1]
for relative in json.load(sys.stdin):
    path = os.path.join(root, *relative.split("/"))
    parts = path[len(root):].lstrip(os.sep).split(os.sep)
    current = root
    for part in parts:
        current = os.path.join(current, part)
        try:
            info = os.lstat(current)
        except FileNotFoundError:
            os.mkdir(current)
            continue
        if stat.S_ISLNK(info.st_mode) or not stat.S_ISDIR(info.st_mode):
            raise RuntimeError(f"source directory path is not a real directory: {relative}")
'''
    command = ["/usr/bin/sudo", "-n", os.sys.executable, "-c", script,
               str(target_root)]
    result = subprocess.run(command, input=json.dumps(directories), text=True,
                            capture_output=True)
    if result.returncode:
        raise RuntimeError(
            f"source directory restoration failed with exit {result.returncode}: "
            f"stdout={result.stdout or ''} stderr={result.stderr or ''}"
        )


def validate_shared_apfs_container(before: dict, after: dict, *, system_uuid: str,
                                   data_volume_name: str, store_partition: str) -> dict:
    system_uuid = _require_uuid(system_uuid, "System APFS volume UUID")
    before_id = before.get("APFSContainerUUID")
    after_id = after.get("APFSContainerUUID")
    if not before_id or before_id != after_id:
        raise ValueError("APFS container identity changed while adding Data volume")
    before_volumes = _volume_rows(before)
    after_volumes = _volume_rows(after)
    before_uuids = {item.get("APFSVolumeUUID") for item in before_volumes}
    after_uuids = {item.get("APFSVolumeUUID") for item in after_volumes}
    if system_uuid not in before_uuids or system_uuid not in after_uuids:
        raise ValueError("System volume UUID is not preserved in the APFS container")
    added = after_uuids - before_uuids
    if len(added) != 1:
        raise ValueError("adding the Data volume must add exactly one APFS volume")
    data_matches = [item for item in after_volumes
                    if item.get("Name") == data_volume_name]
    if len(data_matches) != 1:
        raise ValueError("APFS container must contain exactly one named Data volume")
    data_volume = data_matches[0]
    data_uuid = _require_uuid(data_volume.get("APFSVolumeUUID"), "Data APFS volume UUID")
    if data_uuid not in added or data_uuid == system_uuid:
        raise ValueError("Data volume UUID must be new and distinct from System")
    stores = sorted(
        item.get("DeviceIdentifier") for item in before.get("PhysicalStores", [])
        if isinstance(item, dict) and isinstance(item.get("DeviceIdentifier"), str)
    )
    after_stores = sorted(
        item.get("DeviceIdentifier") for item in after.get("PhysicalStores", [])
        if isinstance(item, dict) and isinstance(item.get("DeviceIdentifier"), str)
    )
    if stores != [store_partition] or after_stores != stores:
        raise ValueError("both APFS volumes must use the single expected GPT APFS physical store")
    return {
        "container_uuid": before_id,
        "container_reference": before.get("ContainerReference") or before.get("APFSContainerReference"),
        "physical_stores": stores,
        "system_volume_uuid": system_uuid,
        "data_volume_uuid": data_uuid,
        "data_volume_device": data_volume.get("DeviceIdentifier"),
    }


def verify_artifact_checksums(directory: Path, checksum_path: Path, expected_paths: set[str]) -> None:
    records = {}
    for line in checksum_path.read_text().splitlines():
        fields = line.split(maxsplit=1)
        if len(fields) != 2 or not re.fullmatch(r"[0-9a-f]{64}", fields[0]):
            raise ValueError("input artifact SHA256SUMS is malformed")
        relative = fields[1].lstrip("*")
        if Path(relative).name != relative or relative in records:
            raise ValueError("input artifact SHA256SUMS contains unsafe or duplicate names")
        records[relative] = fields[0]
    if set(records) != expected_paths:
        raise ValueError("input artifact SHA256SUMS file set differs from its contract")
    for name, digest in records.items():
        path = directory / name
        if not path.is_file() or sha256(path) != digest:
            raise ValueError(f"input artifact checksum mismatch: {name}")


def verify_sidecar_binding(report_path: Path, binding_path: Path) -> None:
    binding = json.loads(binding_path.read_text())
    if (binding.get("schema_version") != 1
            or binding.get("report_path") != report_path.name
            or binding.get("report_sha256") != sha256(report_path)):
        raise ValueError("input report binding sidecar mismatch")


def _mount_volume(device: str, mountpoint: Path) -> None:
    mountpoint.mkdir(parents=True, exist_ok=True)
    run_checked(["diskutil", "mount", "-mountPoint", str(mountpoint), device])


def _unmount_detach(mountpoints: list[Path], devices: list[str], whole: str | None) -> None:
    for mountpoint in reversed(mountpoints):
        subprocess.run(["diskutil", "unmount", "force", str(mountpoint)], check=False)
    for device in devices:
        subprocess.run(["hdiutil", "detach", "-quiet", device], check=False)


def build_combined_image(system_image: Path, system_report_path: Path,
                          system_tree_path: Path, data_image: Path,
                          data_report_path: Path, data_tree_path: Path,
                          system_run: dict, system_artifact: dict,
                          data_run: dict, data_artifact: dict,
                          *, system_run_id: str, system_artifact_id: int,
                          system_artifact_digest: str, data_run_id: str,
                          data_artifact_id: int, data_artifact_digest: str,
                          expected_branch: str, builder_commit: str,
                          contract: dict, contract_path: Path,
                          producer_contracts: dict,
                          system_checksums: Path, data_checksums: Path,
                          output: Path) -> dict:
    normalized = validate_combined_contract(contract)
    system_report = json.loads(system_report_path.read_text())
    data_report = json.loads(data_report_path.read_text())
    verify_sidecar_binding(system_report_path,
                           system_report_path.with_name(system_report_path.name + ".binding.json"))
    verify_sidecar_binding(data_report_path,
                           data_report_path.with_name(data_report_path.name + ".binding.json"))
    system_binding = validate_artifact_binding(
        system_run, system_artifact, run_id=system_run_id,
        artifact_id=system_artifact_id, artifact_digest=system_artifact_digest,
        artifact_name=f"y35a-system-root-apfs-control-{system_run_id}",
        expected_branch=expected_branch,
    )
    data_binding = validate_artifact_binding(
        data_run, data_artifact, run_id=data_run_id,
        artifact_id=data_artifact_id, artifact_digest=data_artifact_digest,
        artifact_name=f"y35a-ios12-data-seed-{data_run_id}",
        expected_branch=expected_branch,
    )
    system_tree = json.loads(system_tree_path.read_text())
    data_tree = json.loads(data_tree_path.read_text())
    _validate_system_control_report(system_report, system_image, system_tree)
    validate_data_seed_report(data_report)
    validate_data_seed_tree_metadata(data_tree, data_report)
    if (data_report.get("qualification", {}).get("bootable") is not False
            or data_report.get("qualification", {}).get("device_run_allowed") is not False):
        raise ValueError("combined inputs must remain unqualified")
    producer_lineage = validate_producer_lineage(
        system_report, data_report, system_run, data_run,
        system_binding, data_binding,
        expected_branch=expected_branch,
        contract_path=contract_path,
        contract=contract,
        current_manifest=producer_contracts,
    )
    if (system_report.get("target_image", {}).get("sha256") != sha256(system_image)
            or data_report.get("target_image", {}).get("sha256") != sha256(data_image)):
        raise ValueError("combined input image bytes differ from their reports")
    if system_tree.get("tree_sha256") != system_report.get("target_tree_sha256"):
        raise ValueError("System input tree sidecar does not match its report")
    if data_tree.get("tree_sha256") != data_report.get("target_tree_sha256"):
        raise ValueError("Data input tree sidecar does not match its report")
    verify_artifact_checksums(
        system_image.parent, system_checksums,
        {system_image.name, system_report_path.name,
         system_tree_path.name, system_report_path.name + ".binding.json"},
    )
    verify_artifact_checksums(
        data_image.parent, data_checksums,
        {data_image.name, data_report_path.name,
         data_tree_path.name, data_report_path.name + ".binding.json"},
    )
    system_inputs = _validate_input_sidecars(
        system_report, system_image, system_report_path, system_tree_path,
        system_checksums, system_tree,
    )
    data_inputs = _validate_input_sidecars(
        data_report, data_image, data_report_path, data_tree_path,
        data_checksums, data_tree,
    )
    if output.exists():
        raise ValueError(f"refusing to overwrite combined image: {output}")
    output.parent.mkdir(parents=True, exist_ok=True)
    work = Path(tempfile.mkdtemp(prefix="y35a-combined-apfs-", dir=output.parent))
    rw_image = work / "combined-rw.dmg"
    system_mount = work / "system"
    data_source_mount = work / "data-source"
    data_target_mount = work / "data-target"
    attached_devices: list[str] = []
    mounted: list[Path] = []
    try:
        run_checked(["hdiutil", "convert", str(system_image), "-format", "UDRW", "-o", str(rw_image)])
        # The System control image has free APFS container space but its GPT
        # partition ends at the 6 GiB control size. Grow the disposable
        # working image before adding a second volume; never mutate either
        # source artifact.
        grow_size = max(
            system_report.get("target_image", {}).get("capacity_bytes", 0)
            + data_report.get("target_image", {}).get("configured_capacity_bytes", 0),
            9 * (1 << 30),
        )
        run_checked(["hdiutil", "resize", "-size", str(grow_size), "-imageonly", str(rw_image)])
        system_attach_bytes = run_checked(
            ["hdiutil", "attach", "-readwrite", "-owners", "on", "-nobrowse", "-nomount", "-plist", str(rw_image)],
            text=False,
        ).stdout
        system_attach = plistlib.loads(system_attach_bytes)
        system_whole_device = _attached_whole_device(system_attach_bytes)
        attached_devices.append(system_whole_device)
        whole = system_whole_device
        whole_id = whole.removeprefix("/dev/")
        before_listing = plistlib.loads(run_checked(["diskutil", "apfs", "list", "-plist"], text=False).stdout)
        system_container, system_volume = _find_container_for_volume(
            before_listing, system_report.get("target_apfs_volume", {}).get("uuid"),
            normalized["system_volume_name"],
        )
        container_ref = system_container.get("APFSContainerReference") or system_container.get("ContainerReference")
        if not isinstance(container_ref, str):
            raise ValueError("combined System image has no APFS container reference")
        # hdiutil only grows the UDIF container file here. APFS cannot be
        # resized by hdiutil; grow the GPT-backed APFS physical store through
        # diskutil before adding the Data volume.
        run_checked(["diskutil", "apfs", "resizeContainer", container_ref, "0"])
        resized_listing = plistlib.loads(run_checked(
            ["diskutil", "apfs", "list", "-plist"], text=False,
        ).stdout)
        system_container, system_volume = _find_container_for_volume(
            resized_listing, system_report.get("target_apfs_volume", {}).get("uuid"),
            normalized["system_volume_name"],
        )
        container_ref = system_container.get("APFSContainerReference") or system_container.get("ContainerReference")
        if not isinstance(container_ref, str):
            raise ValueError("resized combined image has no APFS container reference")
        data_capacity = data_report["target_image"]["configured_capacity_bytes"]
        run_checked(["diskutil", "apfs", "addVolume", container_ref, "APFS",
                     normalized["data_volume_name"], "-reserve", str(data_capacity),
                     "-quota", str(data_capacity), "-nomount"])
        after_listing = plistlib.loads(run_checked(["diskutil", "apfs", "list", "-plist"], text=False).stdout)
        before = system_container
        after_container, _ = _find_container_for_volume(
            after_listing, system_volume.get("APFSVolumeUUID"), normalized["system_volume_name"],
        )
        # ``resizeContainer`` re-synthesizes the APFS container and can renumber
        # the GPT backing disk of the attached image, so the whole-disk
        # identifier captured at initial attach time is no longer authoritative
        # here. Resolve the live physical store and derive the authoritative
        # whole-disk identity from it.
        store_partition = _live_store_partition_for_container(after_container)
        whole_id = re.fullmatch(r"(disk[0-9]+)s[0-9]+", store_partition).group(1)
        whole = f"/dev/{whole_id}"
        # Keep the detach bookkeeping aligned with the live backing disk: the
        # initial attach identifier may be stale after the container resize, and
        # detaching a stale identifier would fail the checked cleanup path.
        if system_whole_device in attached_devices and system_whole_device != whole:
            attached_devices[attached_devices.index(system_whole_device)] = whole
            system_whole_device = whole
        elif whole not in attached_devices:
            attached_devices.append(whole)
        shared_relation = validate_shared_apfs_container(
            before, after_container,
            system_uuid=system_volume.get("APFSVolumeUUID"),
            data_volume_name=normalized["data_volume_name"],
            store_partition=store_partition,
        )
        combined_container, combined_system = _find_container_for_volume(
            after_listing, system_volume.get("APFSVolumeUUID"), normalized["system_volume_name"],
        )
        _, combined_data = _find_container_for_volume(
            after_listing, None, normalized["data_volume_name"],
        )
        if (combined_container.get("APFSContainerUUID") !=
                _find_container_for_volume(after_listing, None, normalized["data_volume_name"])[0].get("APFSContainerUUID")):
            raise ValueError("System and Data volumes do not share an APFS container")
        combined_system_device = combined_system.get("DeviceIdentifier")
        combined_data_device = combined_data.get("DeviceIdentifier")
        if not combined_system_device or not combined_data_device:
            raise ValueError("combined APFS volumes have no device identifiers")
        _mount_volume(combined_system_device, system_mount)
        mounted.append(system_mount)
        run_checked(["sudo", "-n", "diskutil", "enableOwnership", combined_system_device])
        data_attach_bytes = run_checked(
            ["hdiutil", "attach", "-readonly", "-nobrowse", "-nomount", "-plist", str(data_image)],
            text=False,
        ).stdout
        data_attach = plistlib.loads(data_attach_bytes)
        data_source_device = _attached_whole_device(data_attach_bytes)
        attached_devices.append(data_source_device)
        data_listing = plistlib.loads(run_checked(["diskutil", "apfs", "list", "-plist"], text=False).stdout)
        _, data_source_volume = _find_container_for_volume(
            data_listing, data_report.get("target_apfs_volume", {}).get("uuid"),
            data_report.get("target_apfs_volume", {}).get("name", "IOS12-DATA-SEED"),
        )
        _mount_volume(data_source_volume["DeviceIdentifier"], data_source_mount)
        mounted.append(data_source_mount)
        _mount_volume(combined_data_device, data_target_mount)
        mounted.append(data_target_mount)
        run_checked(["sudo", "-n", "diskutil", "enableOwnership", combined_data_device])
        data_tree = json.loads(data_tree_path.read_text())
        run_checked(["sudo", "-n", "ditto", "--rsrc", "--extattr", "--acl",
                     str(data_source_mount), str(data_target_mount)])
        run_checked(["sync"])
        _restore_data_entry_ownership(data_target_mount, data_tree)
        run_checked(target_root_chown_command(data_target_mount, data_tree))
        restore_target_directory_and_entry_mtimes(data_target_mount, data_tree)
        target_data_tree = _without_generated_data_entries(
            tree_metadata_manifest(data_target_mount)
        )
        if target_data_tree.get("tree_sha256") != data_tree.get("tree_sha256"):
            diff = diff_tree_manifests(data_tree, target_data_tree)
            diff_path = output.parent / "y35a-combined-apfs-data-diff.json"
            diff_path.write_text(json.dumps(diff, indent=2, sort_keys=True) + "\n")
            raise ValueError(f"combined Data volume tree differs; diagnostics={diff_path.name}")
        system_source_tree = json.loads(system_tree_path.read_text())
        _restore_missing_source_directories(system_mount, system_source_tree)
        system_ownership_restore_exceptions = _restore_system_entry_ownership(
            system_mount, system_source_tree,
        )
        run_checked(target_root_chown_command(system_mount, system_source_tree))
        restore_target_directory_and_entry_mtimes(system_mount, system_source_tree)
        combined_system_tree = _without_generated_apfs_entries(
            tree_metadata_manifest(system_mount)
        )
        expected_system_tree = _without_generated_apfs_entries(system_source_tree)
        if combined_system_tree.get("tree_sha256") != expected_system_tree.get("tree_sha256"):
            diff = diff_tree_manifests(
                expected_system_tree, combined_system_tree
            )
            diff["ownership_restore_exceptions"] = system_ownership_restore_exceptions
            diff_path = output.parent / "y35a-combined-apfs-system-diff.json"
            diff_path.write_text(json.dumps(diff, indent=2, sort_keys=True) + "\n")
            raise ValueError(f"adding Data volume changed the System volume tree; diagnostics={diff_path.name}")
        combined_physical_stores = combined_container.get("PhysicalStores", [])
        store_ids = sorted(item.get("DeviceIdentifier") for item in combined_physical_stores
                           if isinstance(item, dict) and item.get("DeviceIdentifier"))
        if store_partition not in store_ids:
            raise ValueError("combined APFS physical store is not the attached GPT APFS partition")
        target_system_info = plistlib.loads(run_checked(
            ["diskutil", "info", "-plist", combined_system_device], text=False,
        ).stdout)
        target_data_info = plistlib.loads(run_checked(
            ["diskutil", "info", "-plist", combined_data_device], text=False,
        ).stdout)
        if (_require_uuid(target_system_info.get("VolumeUUID"), "System APFS volume UUID")
                != shared_relation["system_volume_uuid"]
                or _require_uuid(target_data_info.get("VolumeUUID"), "Data APFS volume UUID")
                != shared_relation["data_volume_uuid"]):
            raise ValueError("diskutil volume UUIDs do not match the APFS container listing")
        whole_info = plistlib.loads(run_checked(
            ["diskutil", "info", "-plist", f"/dev/{whole_id}"], text=False,
        ).stdout)
        gpt_volume_info = dict(target_system_info)
        gpt_volume_info["ParentWholeDisk"] = whole_id
        for mountpoint in reversed(mounted):
            run_checked(["diskutil", "unmount", "force", str(mountpoint)])
        mounted.clear()
        for device in reversed(attached_devices):
            run_checked(["hdiutil", "detach", "-quiet", device])
        attached_devices.clear()
        partition_map = run_checked(["hdiutil", "pmap", "-simple", str(rw_image)]).stdout
        gpt_apfs = validate_gpt_apfs(
            whole_info, gpt_volume_info, partition_map, expected_whole_disk=whole_id,
        )
        os.replace(rw_image, output)
        report = {
            "schema_version": 1,
            "status": "offline-ios12-combined-system-data-apfs-built",
            "candidate_kind": "pinned-j96ap-system-data-apfs-candidate",
            "builder": {"path": "scripts/ci/build_y35a_combined_apfs.py",
                         "sha256": sha256(Path(__file__).resolve()),
                         "commit": builder_commit},
            "contract": {"path": contract_path.relative_to(ROOT).as_posix(),
                         "sha256": sha256(contract_path), "kind": contract["kind"]},
            "system_artifact": system_binding,
            "data_artifact": data_binding,
            "producer_lineage": producer_lineage,
            "input_provenance": {"system": system_inputs, "data": data_inputs},
            "system_image_sha256": sha256(system_image),
            "data_image_sha256": sha256(data_image),
            "source_tree_sha256": system_report.get("target_tree_sha256"),
            "data_tree_sha256": data_tree.get("tree_sha256"),
            "combined_tree_checks": {"system": "passed", "data": "passed"},
            "system_ownership_restore_exceptions": system_ownership_restore_exceptions,
            "gpt_apfs": {**gpt_apfs, "store_partition": store_partition,
                         "container_reference": container_ref,
                         "container_uuid": combined_container.get("APFSContainerUUID"),
                         "physical_stores": store_ids},
            "shared_container_relation": {**shared_relation, "store_partition": store_partition},
            "volumes": {
                "system": {"name": normalized["system_volume_name"],
                            "device": target_system_info.get("DeviceIdentifier"),
                            "uuid": target_system_info.get("VolumeUUID"),
                            "capacity": {key: target_system_info.get(key) for key in
                                          ("APFSVolumeCapacity", "APFSVolumeReserve", "APFSVolumeQuota")
                                          if key in target_system_info},
                            "tree_sha256": combined_system_tree.get("tree_sha256")},
                "data": {"name": normalized["data_volume_name"],
                          "device": target_data_info.get("DeviceIdentifier"),
                          "uuid": target_data_info.get("VolumeUUID"),
                          "capacity": {key: target_data_info.get(key) for key in
                                        ("APFSVolumeCapacity", "APFSVolumeReserve", "APFSVolumeQuota")
                                        if key in target_data_info},
                          "tree_sha256": target_data_tree.get("tree_sha256")},
            },
            "target_image": {"path": output.name, "bytes": output.stat().st_size,
                             "sha256": sha256(output), "format": "UDRW GPTSPUD APFS"},
            "qualification": {"combined_offline_only": True, "bootable": False,
                              "device_ready": False, "device_run_allowed": False,
                              "runtime_qualified": False, "y35a_board_qualified": False,
                              "root_mount_bound": False, "physical_card_binding": "pending",
                              "emmc_fallback_bound": False},
            "limitations": [
                "Both volumes are derived from pinned j96ap System evidence; Y35A compatibility is unverified.",
                "This image does not prove XNU root selection, /private/var mounting, physical TF binding, or eMMC fallback.",
                "The APFS container relation is an offline macOS image relation, not a device partition relation.",
            ],
        }
        report_path = output.with_name(output.name + ".json")
        report_path.write_text(json.dumps(report, indent=2, sort_keys=True) + "\n")
        binding_path = output.with_name(output.name + ".json.binding.json")
        binding_path.write_text(json.dumps({"schema_version": 1,
                                            "report_path": report_path.name,
                                            "report_sha256": sha256(report_path)},
                                           indent=2, sort_keys=True) + "\n")
        sums = output.parent / "y35a-combined-system-data-apfs.SHA256SUMS"
        sums.write_text("".join(f"{sha256(path)}  {path.name}\n" for path in
                         (output, report_path, binding_path)))
        return report
    finally:
        for mountpoint in reversed(mounted):
            subprocess.run(["diskutil", "unmount", "force", str(mountpoint)], check=False)
        for device in reversed(attached_devices):
            subprocess.run(["hdiutil", "detach", "-quiet", device], check=False)
        shutil.rmtree(work, ignore_errors=True)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--system-image", type=Path, required=True)
    parser.add_argument("--system-report", type=Path, required=True)
    parser.add_argument("--system-tree", type=Path, required=True)
    parser.add_argument("--system-checksums", type=Path, required=True)
    parser.add_argument("--data-image", type=Path, required=True)
    parser.add_argument("--data-report", type=Path, required=True)
    parser.add_argument("--data-tree", type=Path, required=True)
    parser.add_argument("--data-checksums", type=Path, required=True)
    parser.add_argument("--system-run-json", type=Path, required=True)
    parser.add_argument("--system-artifact-json", type=Path, required=True)
    parser.add_argument("--data-run-json", type=Path, required=True)
    parser.add_argument("--data-artifact-json", type=Path, required=True)
    parser.add_argument("--system-run-id", required=True)
    parser.add_argument("--system-artifact-id", type=int, required=True)
    parser.add_argument("--system-artifact-digest", required=True)
    parser.add_argument("--data-run-id", required=True)
    parser.add_argument("--data-artifact-id", type=int, required=True)
    parser.add_argument("--data-artifact-digest", required=True)
    parser.add_argument("--expected-branch", required=True)
    parser.add_argument("--builder-commit", required=True)
    parser.add_argument("--manifest", type=Path, default=ROOT / "ci/y35a-ci-package-manifest.json")
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    manifest_path = args.manifest.resolve(strict=True)
    manifest = json.loads(manifest_path.read_text())
    report = build_combined_image(
        args.system_image, args.system_report, args.system_tree,
        args.data_image, args.data_report, args.data_tree,
        json.loads(args.system_run_json.read_text()), json.loads(args.system_artifact_json.read_text()),
        json.loads(args.data_run_json.read_text()), json.loads(args.data_artifact_json.read_text()),
        system_run_id=args.system_run_id, system_artifact_id=args.system_artifact_id,
        system_artifact_digest=args.system_artifact_digest,
        data_run_id=args.data_run_id, data_artifact_id=args.data_artifact_id,
        data_artifact_digest=args.data_artifact_digest,
        expected_branch=args.expected_branch, builder_commit=args.builder_commit,
        contract=manifest["combined_system_data_apfs"], contract_path=manifest_path,
        producer_contracts=manifest,
        system_checksums=args.system_checksums, data_checksums=args.data_checksums,
        output=args.output,
    )
    print(json.dumps(report, indent=2, sort_keys=True))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
