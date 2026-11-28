#!/usr/bin/env python3
"""Build an unqualified APFS seed from the pinned iOS 12 private/var tree."""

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
    mounted_apfs_volume,
    restore_target_directory_and_entry_mtimes,
    run_checked,
    sha256,
    target_root_chown_command,
    validate_source_binding,
    verify_attached_apfs_volume,
)
from build_y35a_tf_apfs_image import tree_metadata_manifest, validate_gpt_apfs


def parse_image_size(value: str) -> int:
    match = re.fullmatch(r"([1-9][0-9]*)([kmg])", value.lower())
    if not match:
        raise ValueError("minimum_target_image_size must be a positive binary size such as 2g")
    scale = {"k": 1 << 10, "m": 1 << 20, "g": 1 << 30}[match.group(2)]
    return int(match.group(1)) * scale


def validate_data_seed_contract(contract: dict) -> dict:
    if (contract.get("kind") != "offline-ios12-data-apfs-seed"
            or contract.get("source_system_artifact_kind") != "pinned-ios12-system-volume-source"
            or contract.get("source_path") != "private/var"
            or contract.get("partition_layout") != "GPTSPUD"
            or contract.get("filesystem") != "APFS"
            or not isinstance(contract.get("volume_name"), str)
            or not contract["volume_name"]
            or contract.get("metadata_round_trip_required") is not True
            or contract.get("y35a_board_qualified") is not False
            or contract.get("bootable") is not False
            or contract.get("device_ready") is not False
            or contract.get("device_run_allowed") is not False
            or contract.get("runtime_qualified") is not False):
        raise ValueError("invalid Data-seed contract: it must remain a GPT/APFS offline-only artifact")
    parse_image_size(contract.get("minimum_target_image_size", ""))
    reserve = contract.get("apfs_metadata_reserve_bytes")
    minimum_free = contract.get("minimum_free_percent")
    rounding = contract.get("capacity_rounding_bytes")
    if (not isinstance(reserve, int) or isinstance(reserve, bool) or reserve < 0
            or not isinstance(minimum_free, int) or isinstance(minimum_free, bool)
            or not 1 <= minimum_free < 100
            or not isinstance(rounding, int) or isinstance(rounding, bool) or rounding <= 0):
        raise ValueError("invalid Data-seed capacity contract")
    return {
        "volume_name": contract["volume_name"],
        "minimum_capacity_bytes": parse_image_size(contract["minimum_target_image_size"]),
        "apfs_metadata_reserve_bytes": reserve,
        "minimum_free_percent": minimum_free,
        "capacity_rounding_bytes": rounding,
        "partition_layout": contract["partition_layout"],
        "filesystem": contract["filesystem"],
        "bootable": False,
        "device_ready": False,
        "device_run_allowed": False,
        "runtime_qualified": False,
    }


def select_data_seed_capacity(contract: dict, source_file_bytes: int) -> dict:
    normalized = validate_data_seed_contract(contract)
    if not isinstance(source_file_bytes, int) or isinstance(source_file_bytes, bool) or source_file_bytes < 0:
        raise ValueError("private/var source bytes must be a non-negative integer")
    required = source_file_bytes + normalized["apfs_metadata_reserve_bytes"]
    free_percent = normalized["minimum_free_percent"]
    capacity_before_rounding = (required * 100 + (100 - free_percent) - 1) // (100 - free_percent)
    minimum_capacity = normalized["minimum_capacity_bytes"]
    rounding = normalized["capacity_rounding_bytes"]
    capacity = max(minimum_capacity, capacity_before_rounding)
    capacity = ((capacity + rounding - 1) // rounding) * rounding
    if (capacity - required) * 100 < capacity * free_percent:
        capacity += rounding
    if capacity % (1 << 30) == 0:
        size = f"{capacity // (1 << 30)}g"
    elif capacity % (1 << 20) == 0:
        size = f"{capacity // (1 << 20)}m"
    else:
        size = str(capacity)
    return {
        "size": size,
        "capacity_bytes": capacity,
        "minimum_capacity_bytes": minimum_capacity,
        "source_file_bytes": source_file_bytes,
        "apfs_metadata_reserve_bytes": normalized["apfs_metadata_reserve_bytes"],
        "minimum_free_percent": free_percent,
        "rounding_bytes": rounding,
    }


def resolve_private_var_source(system_root: Path) -> Path:
    system_root = system_root.resolve(strict=True)
    private = system_root / "private"
    private_var = private / "var"
    for path in (private, private_var):
        try:
            metadata = path.lstat()
        except FileNotFoundError as error:
            raise ValueError("pinned System source is missing private/var") from error
        if path.is_symlink() or not path.is_dir():
            raise ValueError("private/var must not traverse a symlink; both path components must be real directories")
        try:
            path.resolve(strict=True).relative_to(system_root)
        except ValueError as error:
            raise ValueError("private/var escapes the pinned System volume") from error
        if not metadata.st_mode:
            raise ValueError("private/var contains invalid filesystem metadata")
    return private_var


def validate_data_seed_report(report: dict) -> None:
    if (report.get("schema_version") != 1
            or report.get("status") != "offline-ios12-data-apfs-seed-built"
            or report.get("candidate_kind") != "pinned-j96ap-private-var-data-seed"
            or report.get("source_path") != "private/var"
            or report.get("metadata_round_trip") != "passed"):
        raise ValueError("invalid private/var Data-seed report")
    if report.get("source_tree_sha256") != report.get("target_tree_sha256"):
        raise ValueError("source/target Data tree mismatch")
    source = report.get("source_system_artifact", {})
    if (not str(source.get("run_id", "")).isdecimal()
            or source.get("artifact_name") != f"y35a-ios12-system-root-{source.get('run_id')}"
            or source.get("commit") != source.get("head_sha")
            or not isinstance(source.get("artifact_id"), int)
            or not re.fullmatch(r"[0-9a-f]{40}", str(source.get("head_sha", "")))
            or not re.fullmatch(r"sha256:[0-9a-f]{64}", str(source.get("artifact_digest", "")))
            or not re.fullmatch(r"[0-9a-f]{64}", str(source.get("system_image_sha256", "")))
            or not re.fullmatch(r"[0-9a-f]{64}", str(source.get("source_report_sha256", "")))):
        raise ValueError("Data seed report does not bind the exact System-source artifact")
    image = report.get("target_image", {})
    volume = report.get("target_apfs_volume", {})
    if (not re.fullmatch(r"[0-9a-f]{64}", str(image.get("sha256", "")))
            or not isinstance(image.get("bytes"), int) or image.get("bytes", 0) <= 0
            or not isinstance(image.get("configured_capacity_bytes"), int)
            or image.get("configured_capacity_bytes", 0) <= 0
            or not re.fullmatch(
                r"[0-9A-Fa-f]{8}-[0-9A-Fa-f]{4}-[0-9A-Fa-f]{4}-[0-9A-Fa-f]{4}-[0-9A-Fa-f]{12}",
                str(volume.get("uuid", "")),
            )
            or volume.get("filesystem_type") != "apfs"
            or report.get("gpt_apfs", {}).get("partition_map_type") != "GPT"
            or report.get("gpt_apfs", {}).get("filesystem_type") != "apfs"):
        raise ValueError("Data-seed image is missing its GPT/APFS identity and size binding")
    qualification = report.get("qualification", {})
    if (qualification.get("data_seed_only") is not True
            or qualification.get("system_volume_included") is not False
            or qualification.get("y35a_board_qualified") is not False
            or qualification.get("root_mount_bound") is not False
            or qualification.get("bootable") is not False
            or qualification.get("device_ready") is not False
            or qualification.get("device_run_allowed") is not False
            or qualification.get("runtime_qualified") is not False):
        raise ValueError("Data-seed qualification must remain unqualified")


def validate_data_seed_tree_metadata(metadata: dict, report: dict) -> None:
    entries = metadata.get("entries")
    contract = report.get("tree_metadata_manifest", {})
    if (not isinstance(entries, list) or not entries
            or metadata.get("entry_count") != len(entries)
            or metadata.get("tree_sha256") != report.get("source_tree_sha256")
            or metadata.get("target_tree_sha256") != report.get("target_tree_sha256")
            or metadata.get("entries_sha256") != contract.get("entries_sha256")
            or metadata.get("entries_sha256") != metadata.get("target_entries_sha256")
            or contract.get("target_entries_sha256") != metadata.get("target_entries_sha256")):
        raise ValueError("Data-seed tree metadata does not match the source report")


def _write_checksums(paths: list[Path], destination: Path) -> None:
    records = []
    for path in sorted(paths, key=lambda item: item.name):
        records.append(f"{sha256(path)}  {path.name}\n")
    destination.write_text("".join(records))


def build_data_seed(system_image: Path, system_report_path: Path, output_image: Path, *,
                    package_run_id: str, package_commit: str, builder_commit: str,
                    system_run_record: dict, system_artifact_record: dict,
                    system_artifact_id: int, system_artifact_digest: str,
                    expected_branch: str,
                    contract: dict, contract_path: Path) -> dict:
    if not re.fullmatch(r"[0-9]+", package_run_id):
        raise ValueError("package run ID must be decimal")
    if not re.fullmatch(r"[0-9a-f]{40}", package_commit):
        raise ValueError("package commit must be a full lowercase SHA-1")
    if not re.fullmatch(r"[0-9a-f]{40}", builder_commit):
        raise ValueError("builder commit must be a full lowercase SHA-1")
    normalized = validate_data_seed_contract(contract)
    system_image = system_image.resolve(strict=True)
    system_report_path = system_report_path.resolve(strict=True)
    output_image = output_image.resolve()
    if output_image.exists():
        raise ValueError(f"refusing to overwrite Data seed image: {output_image}")
    output_image.parent.mkdir(parents=True, exist_ok=True)
    source_report, source_binding = validate_source_binding(
        system_image, system_report_path, system_run_record, system_artifact_record,
        source_run_id=package_run_id,
        artifact_id=system_artifact_id,
        artifact_digest=system_artifact_digest,
        expected_branch=expected_branch,
    )
    if system_run_record.get("headSha") != package_commit:
        raise ValueError("System source run commit differs from the selected package commit")
    state_path = source_report.get("writable_state_paths", {}).get("private/var", {})
    if (state_path.get("entry_type") != "directory"
            or state_path.get("present") is not True
            or state_path.get("resolved_target_is_directory") is not True):
        raise ValueError("pinned System source does not expose private/var as a directory")

    work = Path(tempfile.mkdtemp(prefix="y35a-data-apfs-seed-", dir=output_image.parent))
    source_mount = work / "system-source"
    source_device = None
    source_mounted = False
    target_device = None
    target_mounted = False
    create_path = output_image.with_name(output_image.name + ".build.sparseimage")
    if create_path.exists():
        raise ValueError(f"refusing to overwrite Data seed build image: {create_path}")
    try:
        source_device, source_info, source_relation = mounted_apfs_volume(
            system_image, source_mount, readonly=True,
        )
        source_mounted = True
        if (source_info.get("FilesystemType") != "apfs"
                or source_info.get("VolumeName") != source_report.get("apfs_volume", {}).get("name")
                or source_info.get("VolumeUUID") != source_report.get("apfs_volume", {}).get("uuid")):
            raise ValueError("mounted System APFS volume differs from the pinned source report")
        private_var = resolve_private_var_source(source_mount)
        source_tree = tree_metadata_manifest(private_var)
        source_file_bytes = sum(
            entry.get("bytes", 0) for entry in source_tree["entries"] if entry.get("type") == "file"
        )
        capacity_plan = select_data_seed_capacity(contract, source_file_bytes)
        available = os.statvfs(output_image.parent)
        available_bytes = available.f_bavail * available.f_frsize
        required_runner_space = source_file_bytes + normalized["apfs_metadata_reserve_bytes"] + (1 << 30)
        if available_bytes < required_runner_space:
            raise ValueError(
                f"insufficient runner free space: available {available_bytes} bytes, "
                f"required {required_runner_space} bytes for private/var copy and APFS overhead"
            )

        create_result = run_checked([
            "hdiutil", "create", "-size", capacity_plan["size"],
            "-layout", normalized["partition_layout"],
            "-fs", normalized["filesystem"],
            "-volname", normalized["volume_name"],
            "-type", "SPARSE", str(create_path),
        ])
        if not create_path.is_file():
            raise RuntimeError(
                f"hdiutil reported success without creating {create_path}; "
                f"stdout={create_result.stdout}\nstderr={create_result.stderr}"
            )
        attach = run_checked(control_image_attach_command(create_path), text=False)
        target_device = attached_device(attach.stdout)
        entities = plistlib.loads(attach.stdout).get("system-entities", [])
        target_volume = next((item for item in entities if item.get("mount-point")), None)
        if not target_volume:
            raise RuntimeError("hdiutil did not mount the new APFS Data seed volume")
        target_mount = Path(target_volume["mount-point"])
        target_mounted = True
        run_checked([
            "sudo", "-n", "ditto", "--rsrc", "--extattr", "--acl",
            str(private_var), str(target_mount),
        ])
        run_checked(["sync"])
        run_checked(target_root_chown_command(target_mount, source_tree))
        mtime_permission_denied = restore_target_directory_and_entry_mtimes(target_mount, source_tree)
        target_tree = tree_metadata_manifest(target_mount)
        if target_tree["tree_sha256"] != source_tree["tree_sha256"]:
            difference = diff_tree_manifests(source_tree, target_tree)
            difference["mtime_restore_permission_denied"] = mtime_permission_denied
            difference["capacity_plan"] = capacity_plan
            diagnostic_path = output_image.parent / "y35a-data-apfs-seed-diff.json"
            diagnostic_path.write_text(json.dumps(difference, indent=2, sort_keys=True) + "\n")
            raise ValueError(
                "private/var metadata/content changed while copying to the Data seed; "
                f"diagnostic={diagnostic_path.name}; changed_entries={difference['changed_entry_count']}"
            )

        target_info = plistlib.loads(run_checked(
            ["diskutil", "info", "-plist", str(target_mount)], text=False,
        ).stdout)
        target_relation = verify_attached_apfs_volume(target_device, target_info)
        whole_name = target_relation["attached_whole_disk"]
        normalized_volume_info = dict(target_info)
        normalized_volume_info["ParentWholeDisk"] = whole_name
        whole_info = plistlib.loads(run_checked(
            ["diskutil", "info", "-plist", f"/dev/{whole_name}"], text=False,
        ).stdout)
        run_checked(["diskutil", "unmount", "force", str(target_mount)])
        target_mounted = False
        run_checked(["hdiutil", "detach", "-quiet", target_device])
        target_device = None
        partition_map = run_checked(["hdiutil", "pmap", "-simple", str(create_path)]).stdout
        gpt_apfs = validate_gpt_apfs(
            whole_info, normalized_volume_info, partition_map, expected_whole_disk=whole_name,
        )
        run_checked(["diskutil", "unmount", "force", str(source_mount)])
        source_mounted = False
        run_checked(["hdiutil", "detach", "-quiet", source_device])
        source_device = None
        os.replace(create_path, output_image)

        tree_metadata_path = output_image.with_name(output_image.name + ".tree-metadata.json")
        tree_metadata = {
            "schema_version": 1,
            "source_path": "private/var",
            "tree_sha256": source_tree["tree_sha256"],
            "target_tree_sha256": target_tree["tree_sha256"],
            "entries_sha256": hashlib.sha256(
                json.dumps(source_tree["entries"], sort_keys=True, separators=(",", ":")).encode()
            ).hexdigest(),
            "target_entries_sha256": hashlib.sha256(
                json.dumps(target_tree["entries"], sort_keys=True, separators=(",", ":")).encode()
            ).hexdigest(),
            "source_file_bytes": source_file_bytes,
            "entry_count": len(source_tree["entries"]),
            "entries": source_tree["entries"],
        }
        tree_metadata_path.write_text(json.dumps(tree_metadata, indent=2, sort_keys=True) + "\n")
        tree_metadata_sha = sha256(tree_metadata_path)
        report = {
            "schema_version": 1,
            "status": "offline-ios12-data-apfs-seed-built",
            "candidate_kind": "pinned-j96ap-private-var-data-seed",
            "builder": {
                "path": "scripts/ci/build_y35a_data_apfs_seed.py",
                "sha256": sha256(Path(__file__).resolve()),
                "commit": builder_commit,
            },
            "contract": {
                "path": contract_path.relative_to(Path(__file__).resolve().parents[2]).as_posix(),
                "sha256": sha256(contract_path),
                "kind": contract["kind"],
            },
            "source_system_artifact": {
                **source_binding,
                "commit": package_commit,
                "system_image_sha256": source_report["system_root_image"]["sha256"],
                "system_image_bytes": source_report["system_root_image"]["bytes"],
                "source_report_sha256": sha256(system_report_path),
            },
            "source_system_apfs_relation": source_relation,
            "source_path": "private/var",
            "source_tree_sha256": source_tree["tree_sha256"],
            "source_file_bytes": source_file_bytes,
            "image_capacity_plan": capacity_plan,
            "runner_free_space_bytes_at_preflight": available_bytes,
            "target_image": {
                "path": output_image.name,
                "bytes": output_image.stat().st_size,
                "sha256": sha256(output_image),
                "configured_capacity_bytes": capacity_plan["capacity_bytes"],
                "format": "UDSP GPTSPUD APFS",
            },
            "target_apfs_volume": {
                "name": target_info.get("VolumeName"),
                "uuid": target_info.get("VolumeUUID"),
                "filesystem_type": target_info.get("FilesystemType"),
            },
            "target_image_apfs_relation": target_relation,
            "gpt_apfs": gpt_apfs,
            "target_tree_sha256": target_tree["tree_sha256"],
            "tree_metadata_manifest": {
                "path": tree_metadata_path.name,
                "sha256": tree_metadata_sha,
                "bytes": tree_metadata_path.stat().st_size,
                "entry_count": len(source_tree["entries"]),
                "entries_sha256": tree_metadata["entries_sha256"],
                "target_entries_sha256": tree_metadata["target_entries_sha256"],
            },
            "metadata_round_trip": "passed",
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
            "limitations": [
                "The Data seed is derived from the pinned j96ap System private/var tree, not a Y35A device Data capture.",
                "No XNU /private/var mount path, root selection, physical card, or eMMC fallback is qualified.",
                "This Data seed is a separate APFS image, not combined with the System root image.",
            ],
        }
        validate_data_seed_tree_metadata(tree_metadata, report)
        validate_data_seed_report(report)
        report_path = output_image.with_name(output_image.name + ".json")
        report_path.write_text(json.dumps(report, indent=2, sort_keys=True) + "\n")
        binding_path = output_image.with_name(output_image.name + ".json.binding.json")
        report_sha = sha256(report_path)
        binding_path.write_text(json.dumps({
            "schema_version": 1,
            "report_path": report_path.name,
            "report_sha256": report_sha,
            "source_system_run_id": package_run_id,
            "source_system_commit": package_commit,
        }, indent=2, sort_keys=True) + "\n")
        sums_path = output_image.parent / "y35a-ios12-data-apfs-seed.SHA256SUMS"
        _write_checksums([output_image, report_path, binding_path, tree_metadata_path], sums_path)
        report["report_path"] = report_path.name
        report["report_sha256"] = report_sha
        report["report_binding_path"] = binding_path.name
        return report
    finally:
        if target_mounted and target_device:
            subprocess.run(["diskutil", "unmount", "force", str(target_mount)], check=False)
        if target_device:
            subprocess.run(["hdiutil", "detach", "-quiet", target_device], check=False)
        if source_mounted and source_device:
            subprocess.run(["diskutil", "unmount", "force", str(source_mount)], check=False)
        if source_device:
            subprocess.run(["hdiutil", "detach", "-quiet", source_device], check=False)
        shutil.rmtree(work, ignore_errors=True)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--system-image", type=Path, required=True)
    parser.add_argument("--system-report", type=Path, required=True)
    parser.add_argument("--system-run-json", type=Path, required=True)
    parser.add_argument("--system-artifact-json", type=Path, required=True)
    parser.add_argument("--package-run-id", required=True)
    parser.add_argument("--package-commit", required=True)
    parser.add_argument("--system-artifact-id", type=int, required=True)
    parser.add_argument("--system-artifact-digest", required=True)
    parser.add_argument("--expected-branch", required=True)
    parser.add_argument("--builder-commit", required=True)
    parser.add_argument("--manifest", type=Path, default=Path("ci/y35a-ci-package-manifest.json"))
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    manifest_path = args.manifest.resolve(strict=True)
    manifest = json.loads(manifest_path.read_text())
    report = build_data_seed(
        args.system_image, args.system_report, args.output,
        package_run_id=args.package_run_id,
        package_commit=args.package_commit,
        builder_commit=args.builder_commit,
        system_run_record=json.loads(args.system_run_json.read_text()),
        system_artifact_record=json.loads(args.system_artifact_json.read_text()),
        system_artifact_id=args.system_artifact_id,
        system_artifact_digest=args.system_artifact_digest,
        expected_branch=args.expected_branch,
        contract=manifest.get("data_apfs_seed", {}),
        contract_path=manifest_path,
    )
    print(json.dumps(report, indent=2, sort_keys=True))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
