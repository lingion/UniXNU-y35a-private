#!/usr/bin/env python3
"""Build a hash-bound Y35A launchd diagnostic RAM-boot package in CI."""

from __future__ import annotations

import argparse
from contextlib import contextmanager
import hashlib
import json
import os
from pathlib import Path, PurePosixPath
import plistlib
import platform
import re
import shutil
import stat
import struct
import subprocess
import sys
import tempfile


ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "scripts/y35a"))
import package_native

sys.path.insert(0, str(ROOT / "scripts/ci"))
from build_y35a_qcdt import build_qcdt
from build_y35a_tf_apfs_image import (
    extract_root_tree_archive,
    tree_metadata_manifest,
    tree_sha256,
    validate_gpt_apfs,
)
from compile_r208_sdcard import validate_ar_extraction_metadata
from extract_ios12_package_inputs import extract_inputs
from verify_y35a_trustcache import verify_staged_root


PAGE_SIZE = 2048
SCRATCH = 0x90000000
PIN_KERNEL_MAX = 0x3180000
FIRMWARE_VOLUME = "PeaceG16G102.J81J82J85mJ86mJ87mJ96J97OS"
REQUIRED_PACKAGE_COMPONENTS = (
    "entry.bin",
    "boot-args.bin",
    "board.adt",
    "ramdisk-second.bin",
    "trustcache.bin",
)
ALLOWED_NATIVE_MANIFESTS = {
    "ci/native-build-manifest.r208.json",
    "ci/native-build-manifest.r208-fallback-v2.json",
    "ci/native-build-manifest.r208-fallback-v3.json",
    "ci/native-build-manifest.r208-exp30b-v1.json",
    "ci/native-build-manifest.r208-exp40-v1.json",
    "ci/native-build-manifest.r208-exp41-v1.json",
    "ci/native-build-manifest.r208-exp42-v1.json",
    "ci/native-build-manifest.r208-exp43-v1.json",
}
PACKAGE_SOURCE_FILES = (
    ".github/workflows/y35a-ci-package.yml",
    ".github/workflows/unixnu-native-build.yml",
    "ci/manifests/r208-tf-sd-driver.json",
    "ci/native-build-manifest.r208.json",
    "ci/native-source-provenance.r208.json",
    "ci/native-build-manifest.r208-fallback-v2.json",
    "ci/native-source-provenance.r208-fallback-v2.json",
    "patches/xnu/native-y35a-tf-emmc-root-fallback-v2.patch",
    "scripts/ci/verify_r208_fallback_v2_source.py",
    "ci/native-build-manifest.r208-fallback-v3.json",
    "ci/native-source-provenance.r208-fallback-v3.json",
    "ci/native-build-manifest.r208-exp30b-v1.json",
    "ci/native-source-provenance.r208-exp30b-v1.json",
    "ci/native-build-manifest.r208-exp40-v1.json",
    "ci/native-source-provenance.r208-exp40-v1.json",
    "patches/xnu/native-y35a-mountroot-path-probe-v2.patch",
    "ci/native-build-manifest.r208-exp41-v1.json",
    "ci/native-source-provenance.r208-exp41-v1.json",
    "ci/native-build-manifest.r208-exp42-v1.json",
    "ci/native-source-provenance.r208-exp42-v1.json",
    "ci/native-build-manifest.r208-exp43-v1.json",
    "ci/native-source-provenance.r208-exp43-v1.json",
    "patches/xnu/native-y35a-pthread-shim-null-guard-v1.patch",
    "patches/xnu/native-y35a-launchd-window-probe-v1.patch",
    "patches/xnu/native-y35a-sysctl-register-probe-v1.patch",
    "patches/xnu/native-y35a-sysctl-idempotent-v1.patch",
    "patches/xnu/native-y35a-apfs-preroot-provider-v2.patch",
    "scripts/ci/verify_apfs_preroot_source.py",
    "ci/manifests/r208-tf-emmc-root-fallback-v3-candidate.json",
    "patches/xnu/native-y35a-tf-emmc-root-fallback-v3.patch",
    "patches/xnu/native-y35a-phase-a-amfi-pid1.patch",
    "scripts/ci/audit_native_source_pins.py",
    "patches/xnu/native-y35a-data-mount-v2.patch",
    "scripts/ci/verify_r208_fallback_v3_source.py",
    "scripts/ci/verify_r208_native_kernel.py",
    "scripts/ci/run_y35a_prelink.py",
    "ci/y35a-ci-package-manifest.json",
    "ci/manifests/r208-tf-apfs-package-contract.json",
    "scripts/ci/build_y35a_ci_package.py",
    "scripts/ci/build_y35a_tf_root_boot_package.py",
    "scripts/ci/build_y35a_tf_apfs_image.py",
    "scripts/ci/extract_y35a_stock_qcdt.py",
    "scripts/ci/build_y35a_system_apfs_control.py",
    "scripts/ci/build_y35a_qcdt.py",
    "scripts/ci/extract_ios12_package_inputs.py",
    "scripts/unixnu/complzss.py",
    "tools/uncomplzss.py",
    "ci/requirements-prelink.txt",
    "ci/requirements-prelink-build.txt",
    "scripts/ci/patch_xnu_host_tools.py",
    "scripts/ci/prepare_native_inputs.py",
    "scripts/ci/run_native_build.py",
    "scripts/ci/verify_y35a_trustcache.py",
    "scripts/build-xnu-4903-native.py",
    "scripts/stage-ios12-root.py",
    "scripts/unixnu/ipsw.py",
    "scripts/y35a/boot_layout.py",
    "scripts/y35a/make_adt.py",
    "scripts/y35a/package_native.py",
    "scripts/y35a/verify_r208_tf_apfs_package_contract.py",
    "scripts/unixnu/devicetree.py",
    "scripts/unixnu/udif.py",
    "scripts/unixnu/util.py",
)


def sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as source:
        for block in iter(lambda: source.read(1 << 20), b""):
            digest.update(block)
    return digest.hexdigest()


def version_line(executable: Path) -> str:
    result = subprocess.run(
        [str(executable), "--version"], check=False, capture_output=True, text=True,
    )
    output = result.stdout or result.stderr
    if result.returncode:
        raise ValueError(
            f"tool version probe failed ({result.returncode}): {executable}: "
            f"{output.strip() or 'no diagnostic output'}")
    return output.splitlines()[0] if output else "version output unavailable"


def validate_package_toolchain(
    manifest_path: Path,
    config: dict,
    *,
    compiler: Path,
    linker: Path,
    objcopy: Path,
) -> dict:
    manifest = load_json(manifest_path.resolve(strict=True))
    ndk = manifest.get("android_ndk", {})
    expected_revision = config.get("toolchain", {}).get("android_ndk_revision")
    if not expected_revision or ndk.get("revision") != expected_revision:
        raise ValueError("package toolchain Android NDK revision does not match the package manifest")
    ndk_root = Path(ndk.get("root", "")).resolve(strict=True)
    host_tag = ndk.get("host_tag")
    if host_tag not in {"darwin-x86_64", "darwin-arm64"}:
        raise ValueError("package toolchain has an unsupported Android NDK host prebuilt")
    if ndk_root.name != expected_revision or ndk_root.parent.name != "ndk":
        raise ValueError("Android NDK root does not identify the pinned revision")
    tools = manifest.get("tools", {})
    actual_paths = {"clang": compiler, "ld.lld": linker, "llvm-objcopy": objcopy}
    resolved = {}
    for name, expected_path in actual_paths.items():
        record = tools.get(name, {})
        path = expected_path.expanduser().absolute()
        recorded_path = Path(record.get("path", "")).expanduser().absolute()
        if path != recorded_path:
            raise ValueError(f"package toolchain path mismatch for {name}")
        if not path.is_file() or not os.access(path, os.X_OK):
            raise ValueError(f"package tool is not executable: {name}")
        actual_sha = sha256(path)
        if actual_sha != record.get("sha256"):
            raise ValueError(f"package tool SHA-256 mismatch: {name}")
        actual_version = version_line(path)
        if actual_version != record.get("version"):
            raise ValueError(f"package tool version mismatch: {name}")
        resolved_path = path.resolve(strict=True)
        if name != "clang" and resolved_path.relative_to(ndk_root).parts[:4] != (
                "toolchains", "llvm", "prebuilt", host_tag):
            raise ValueError(f"package tool is outside pinned NDK host tools: {name}")
        resolved[name] = {"path": str(path), "sha256": actual_sha, "version": actual_version}
    return {
        "manifest_sha256": sha256(manifest_path),
        "android_ndk_revision": expected_revision,
        "android_ndk_root": str(ndk_root),
        "android_ndk_host_tag": host_tag,
        "tools": resolved,
    }


def load_json(path: Path) -> dict:
    value = json.loads(path.read_text())
    if not isinstance(value, dict):
        raise ValueError(f"expected a JSON object in {path}")
    return value


def require_apfs_preroot_static_gate(native_manifest: dict, verification: dict) -> None:
    contract = native_manifest.get("apfs_preroot_provider")
    if contract is None:
        return
    if (contract.get("version") != 2
            or contract.get("status") != "source-bound-fail-closed-native-candidate"
            or contract.get("failure_policy") != "panic-before-root-selection"
            or contract.get("required_boot_argument") != "y35a-apfs-root=1"):
        raise ValueError("native manifest does not bind the fail-closed APFS pre-root provider contract")
    gate = verification.get("apfs_preroot_provider")
    if (not isinstance(gate, dict)
            or gate.get("status") != "linked-symbols-present-source-failure-gate-passed"
            or gate.get("version") != contract.get("version")
            or gate.get("patch_sha256") != contract.get("patch_sha256")
            or gate.get("required_boot_argument") != contract.get("required_boot_argument")
            or gate.get("failure_policy") != contract.get("failure_policy")
            or gate.get("symbols") != contract.get("required_symbols")
            or gate.get("runtime_qualified") is not False):
        raise ValueError("native kernel artifact lacks the linked APFS provider gate from its manifest")


def require_data_mount_static_gate(native_manifest: dict, verification: dict) -> None:
    contract = native_manifest.get("data_mount")
    if contract is None:
        raise ValueError("native manifest does not bind the Data mount candidate")
    if (contract.get("version") != 2
            or contract.get("status") != "source-bound-native-candidate"
            or contract.get("patch") != "patches/xnu/native-y35a-data-mount-v2.patch"
            or contract.get("resolver_symbol") != "_native_y35a_resolve_apfs_volume"
            or contract.get("mount_symbol") != "_native_y35a_mount_data_before_launchd"
            or contract.get("failure_policy") != "panic-before-launchd"):
        raise ValueError("native manifest does not bind the fail-closed Data mount contract")
    gate = verification.get("data_mount")
    if (not isinstance(gate, dict)
            or gate.get("version") != contract.get("version")
            or gate.get("patch_sha256") != contract.get("patch_sha256")
            or gate.get("resolver_symbol") != contract.get("resolver_symbol")
            or gate.get("mount_symbol") != contract.get("mount_symbol")
            or gate.get("mountpoint") != "/private/var"
            or gate.get("failure_policy") != contract.get("failure_policy")
            or gate.get("runtime_qualified") is not False):
        raise ValueError("native kernel artifact lacks the linked Data mount gate from its manifest")


def validate_native_artifact(
    directory: Path,
    run_id: str,
    head_sha: str,
    native_manifest_path: Path,
) -> tuple[Path, dict, dict]:
    artifact_path = directory / "kernel-artifact.json"
    provenance_path = directory / "build-provenance.json"
    plan_path = directory / "native-build-plan.json"
    artifact = load_json(artifact_path)
    provenance = load_json(provenance_path)
    plan = load_json(plan_path)
    native_manifest_path = native_manifest_path.resolve(strict=True)
    native_manifest = load_json(native_manifest_path)

    if artifact.get("schema") != 2 or artifact.get("status") != "success":
        raise ValueError("native kernel artifact manifest is not a successful schema-2 artifact")
    if str(artifact.get("run_id")) != run_id:
        raise ValueError("kernel artifact run ID does not match the selected Actions run")
    if artifact.get("head_sha") != head_sha:
        raise ValueError("kernel artifact commit does not match the selected Actions run")
    if artifact.get("build_provenance_path") != provenance_path.name:
        raise ValueError("kernel artifact does not name the expected build provenance file")
    if artifact.get("native_build_plan_path") != plan_path.name:
        raise ValueError("kernel artifact does not name the expected native build plan")
    plan_hash = sha256(plan_path)
    if artifact.get("native_build_plan_sha256") != plan_hash:
        raise ValueError("native build plan SHA-256 does not match kernel-artifact.json")
    expected_manifest_hash = sha256(native_manifest_path)
    if (plan.get("ok") is not True
            or plan.get("manifest_sha256") != expected_manifest_hash
            or Path(plan.get("manifest", "")).name != native_manifest_path.name):
        raise ValueError("native build plan does not bind the package's R208 build manifest")

    source_identity = provenance.get("source_identity", {})
    if source_identity.get("commit") != native_manifest.get("source_ref"):
        raise ValueError("native provenance XNU commit does not match the R208 build manifest")
    inputs = provenance.get("inputs", {})
    if inputs.get("driver_contract", {}).get("sha256") != sha256(native_manifest_path):
        raise ValueError("native provenance does not bind the selected R208 driver contract")
    expected_patches = [
        (Path(item["path"]).name, item["sha256"])
        for item in native_manifest.get("patches", [])
    ]
    actual_patches = [
        (Path(item.get("path", "")).name, item.get("sha256"))
        for item in inputs.get("source_diff", [])
    ]
    if actual_patches != expected_patches:
        raise ValueError("native provenance patches do not match the ordered R208 build manifest")
    source_provenance_ref = Path(native_manifest["source_provenance"])
    source_provenance_path = (
        source_provenance_ref if source_provenance_ref.is_absolute()
        else ROOT / source_provenance_ref
    ).resolve(strict=True)
    if inputs.get("source_provenance", {}).get("sha256") != sha256(source_provenance_path):
        raise ValueError("native provenance source contract does not match the R208 build manifest")
    driver_artifact = native_manifest.get("driver_artifact", {})
    driver_archives = inputs.get("driver_archives", [])
    archive_contract = driver_artifact.get("archive", {})
    if isinstance(archive_contract, str):
        archive_contract = {
            "name": archive_contract,
            "path": f"StorageBundle/{archive_contract}",
            "sha256": driver_artifact.get("sha256"),
        }
    if (not isinstance(archive_contract, dict)
            or not isinstance(archive_contract.get("name"), str)
            or not archive_contract["name"]
            or not isinstance(archive_contract.get("path"), str)
            or Path(archive_contract["path"]).name != archive_contract["name"]
            or not isinstance(archive_contract.get("sha256"), str)
            or archive_contract["sha256"] != driver_artifact.get("sha256")
            or ("size" in archive_contract
                and (not isinstance(archive_contract["size"], int)
                     or archive_contract["size"] <= 0))):
        raise ValueError("R208 native manifest archive contract is invalid")
    integration = provenance.get("driver_integration", {})
    producer_implementation = driver_artifact.get("producer_implementation", {})
    expected_producer_paths = {
        "scripts/ci/compile_r208_sdcard.py",
        ".github/workflows/r208-tf-validation.yml",
    }
    if set(producer_implementation) != expected_producer_paths:
        raise ValueError("R208 native manifest does not bind the storage producer implementation")
    for relative_path, expected_sha in producer_implementation.items():
        producer_path = ROOT / relative_path
        if not producer_path.is_file() or sha256(producer_path) != expected_sha:
            raise ValueError(f"current storage producer implementation differs from native manifest: {relative_path}")
    if (len(driver_archives) != 1
            or Path(driver_archives[0].get("path", "")).name != archive_contract.get("name")
            or not driver_archives[0].get("path", "").endswith(
                f"/{archive_contract.get('path', '')}"
            )
            or driver_archives[0].get("sha256") != archive_contract.get("sha256")
            or (driver_archives[0].get("size") is not None
                and "size" in archive_contract
                and driver_archives[0].get("size") != archive_contract.get("size"))):
        raise ValueError("native provenance unified storage archive does not match the R208 build manifest")
    expected_drivers = driver_artifact.get("drivers", [])
    linked_drivers = integration.get("drivers", [])
    composition = driver_artifact.get("composition", {})
    expected_roles = [
        ("QcomSdcard", "tf-storage", ["_native_sdcard_probe_bound", "_native_sdcard_ready",
                                       "_native_sdcard_started"]),
        ("QcomSdcc", "userdata-window", ["_native_sdcc_probe_bound", "_native_sdcc_started",
                                          "_native_sdcc_store_attached"]),
    ]
    expected_role_pairs = [(component, role) for component, role, _ in expected_roles]
    if (integration.get("status") != "passed"
            or integration.get("archive_sha256") != driver_artifact.get("sha256")
            or inputs.get("driver_manifest", {}).get("sha256") != driver_artifact.get("bundle_manifest_sha256")
            or integration.get("components") != [component for component, _, _ in expected_roles]
            or [(item.get("component"), item.get("role")) for item in expected_drivers] != expected_role_pairs
            or [(item.get("component"), item.get("role")) for item in linked_drivers] != expected_role_pairs
            or any(item.get("status") != "passed" or item.get("missing_symbols") != []
                   or item.get("force_load") is not True
                   or item.get("archive_sha256") != driver_artifact.get("sha256")
                   for item in linked_drivers)
            or any(item.get("required_symbols") != sorted(symbols)
                   for item, (_, _, symbols) in zip(expected_drivers, expected_roles))
            or any(item.get("required_symbols") != sorted(symbols)
                   for item, (_, _, symbols) in zip(linked_drivers, expected_roles))):
        raise ValueError("native provenance does not confirm both R208 storage-driver roles")
    composition_inputs = composition.get("input_objects", [])
    composition_output = composition.get("output_object", {})
    payload_member = composition.get("archive_payload_member", {})
    expected_object_paths = [
        "QcomSdcard/QcomSdcard-IOStorage.o", "QcomSdcc/NativeSdcc.o"]
    expected_link_argv = ["xcrun", "ld", "-r", "-arch", "arm64", "-o",
                          composition_output.get("path"), *expected_object_paths]
    expected_archive_argv = ["xcrun", "ar", "-rcs", "StorageBundle/libQcomStorage.a",
                             composition_output.get("path")]
    executed_link = composition.get("executed_link_argv", [])
    executed_archive = composition.get("executed_archive_argv", [])
    if (composition.get("schema_version") != 1
            or [item.get("path") for item in composition_inputs] != expected_object_paths
            or [item.get("object_path") for item in expected_drivers] != expected_object_paths
            or any(item.get("sha256") != driver.get("object_sha256")
                   or item.get("size") != driver.get("object_size")
                   for item, driver in zip(composition_inputs, expected_drivers))
            or composition.get("link_argv") != expected_link_argv
            or composition.get("archive_argv") != expected_archive_argv
            or executed_link[:6] != ["xcrun", "ld", "-r", "-arch", "arm64", "-o"]
            or len(executed_link) != 9
            or not str(executed_link[6]).endswith("/StorageBundle/QcomStorage.o")
            or not str(executed_link[7]).endswith("/" + expected_object_paths[0])
            or not str(executed_link[8]).endswith("/" + expected_object_paths[1])
            or executed_archive[:3] != ["xcrun", "ar", "-rcs"]
            or len(executed_archive) != 5
            or not str(executed_archive[3]).endswith("/StorageBundle/libQcomStorage.a")
            or not str(executed_archive[4]).endswith("/StorageBundle/QcomStorage.o")
            or payload_member.get("name") != "QcomStorage.o"
            or payload_member.get("sha256") != composition_output.get("sha256")
            or payload_member.get("size") != composition_output.get("size")
            or "QcomStorage.o" not in composition.get("archive_members", [])):
        raise ValueError("native manifest does not bind the complete TF/eMMC archive composition")
    try:
        validate_ar_extraction_metadata(payload_member.get("extraction"), payload_member.get("size"))
    except ValueError as error:
        raise ValueError(f"native manifest archive extraction contract is invalid: {error}") from error

    kernel_name = artifact.get("artifact_path")
    if not isinstance(kernel_name, str):
        raise ValueError("kernel artifact manifest is missing artifact_path")
    relative_kernel_path = Path(kernel_name)
    if relative_kernel_path.is_absolute() or ".." in relative_kernel_path.parts:
        raise ValueError("kernel artifact path must stay inside the downloaded artifact")
    kernel = (directory / relative_kernel_path).resolve(strict=True)
    try:
        kernel.relative_to(directory.resolve(strict=True))
    except ValueError as error:
        raise ValueError("kernel artifact path escapes the downloaded artifact") from error
    if not kernel.is_file():
        raise ValueError("kernel artifact directory has no kernel payload")

    kernel_sha256 = sha256(kernel)
    kernel_bytes = kernel.stat().st_size
    if kernel_sha256 != artifact.get("kernel_sha256"):
        raise ValueError("kernel payload SHA-256 does not match kernel-artifact.json")
    if kernel_bytes != artifact.get("kernel_size"):
        raise ValueError("kernel payload size does not match kernel-artifact.json")

    provenance_hash = sha256(provenance_path)
    if artifact.get("build_provenance_sha256") != provenance_hash:
        raise ValueError("build provenance SHA-256 does not match kernel-artifact.json")
    if provenance.get("status") != "complete":
        raise ValueError("native build provenance is not complete")
    verification = provenance.get("kernel_static_verification", {})
    if verification.get("status") != "passed":
        raise ValueError("native kernel static verification did not pass")
    if artifact.get("kernel_static_verification") != verification:
        raise ValueError("kernel artifact manifest does not match static verification provenance")
    require_apfs_preroot_static_gate(native_manifest, verification)
    require_data_mount_static_gate(native_manifest, verification)
    phase_a_contract = native_manifest.get("phase_a_amfi")
    phase_a_static = verification.get("phase_a_amfi")
    if phase_a_contract is not None:
        miniamfi_swap = phase_a_contract.get("status") == "miniamfi-swap-source-bound"
        if (phase_a_contract.get("status") not in
                ("phase-a-hack-source-bound", "miniamfi-swap-source-bound")
                or phase_a_static is None
                or phase_a_static.get("kind") != phase_a_contract.get("status")
                or phase_a_static.get("patch_sha256") != phase_a_contract.get("patch_sha256")
                or phase_a_static.get("policy_name") != phase_a_contract.get("policy_name")
                or phase_a_static.get("allowed_pid") != phase_a_contract.get("allowed_pid")
                or phase_a_static.get("allowed_request") != phase_a_contract.get("allowed_request")
                or phase_a_static.get("output_flags") != phase_a_contract.get("output_flags")
                or phase_a_static.get("other_requests") != phase_a_contract.get("other_requests")
                or phase_a_static.get("vnode_signature_bypass") is not False
                or phase_a_static.get("trustcache_or_ppl_implementation") is not False
                or phase_a_static.get("runtime_qualified") is not False
                or phase_a_contract.get("device_run_allowed") is not False
                or phase_a_contract.get("original_amfi_kext_selected_for_prelink") is not False):
            raise ValueError("native Phase-A AMFI contract is missing or exceeds its bounded HACK")
        if miniamfi_swap and (
                phase_a_contract.get("adhoc_platform_binary_grant") is not True
                or phase_a_static.get("adhoc_platform_binary_grant") is not True):
            raise ValueError("miniamfi swap contract lacks the adhoc platform-binary grant")
    elif provenance.get("build_profile", {}).get("phase_a_amfi") is True:
        raise ValueError("native provenance claims Phase-A AMFI without a manifest contract")
    provenance_kernel = provenance.get("kernel_artifact", {})
    if (provenance_kernel.get("sha256") != kernel_sha256
            or provenance_kernel.get("bytes") != kernel_bytes):
        raise ValueError("build provenance does not bind the downloaded kernel")

    binding = {
        "run_id": run_id,
        "head_sha": head_sha,
        "artifact_manifest_sha256": sha256(artifact_path),
        "provenance_sha256": provenance_hash,
        "native_build_plan_sha256": plan_hash,
        "native_build_manifest_sha256": expected_manifest_hash,
        "kernel_path": kernel.name,
        "kernel_sha256": kernel_sha256,
        "kernel_bytes": kernel_bytes,
    }
    return kernel, binding, provenance


def resolve_native_manifest(path: Path) -> Path:
    resolved = path.resolve(strict=True)
    try:
        relative = resolved.relative_to(ROOT).as_posix()
    except ValueError as error:
        raise ValueError("native build manifest must be inside the checked-out repository") from error
    if relative not in ALLOWED_NATIVE_MANIFESTS:
        raise ValueError(f"unsupported native build manifest: {relative}")
    return resolved


def validate_native_artifact_api_binding(artifact_id: str, artifact_digest: str) -> dict:
    if not re.fullmatch(r"[0-9]+", str(artifact_id)):
        raise ValueError("native artifact ID must be a decimal Actions artifact ID")
    if not re.fullmatch(r"sha256:[0-9a-f]{64}", artifact_digest):
        raise ValueError("native artifact digest must be an exact sha256:<64 lowercase hex> value")
    return {"id": int(artifact_id), "digest": artifact_digest}


def attached_device(output: bytes) -> str:
    result = plistlib.loads(output)
    entities = result.get("system-entities", [])
    for entity in entities:
        value = entity.get("dev-entry")
        if isinstance(value, str) and value.startswith("/dev/"):
            return value
    raise RuntimeError("hdiutil attach did not return a device node")


def find_volume_device(value, volume_name: str) -> str | None:
    if isinstance(value, dict):
        name = value.get("Name") or value.get("VolumeName")
        identifier = value.get("DeviceIdentifier") or value.get("APFSVolumeDisk")
        if name == volume_name and isinstance(identifier, str):
            return identifier.removeprefix("/dev/")
        for child in value.values():
            found = find_volume_device(child, volume_name)
            if found:
                return found
    elif isinstance(value, list):
        for child in value:
            found = find_volume_device(child, volume_name)
            if found:
                return found
    return None


@contextmanager
def mounted_firmware(system_dmg: Path, ramdisk_image: Path, work: Path):
    system_mount = work / "system-root"
    ramdisk_mount = work / "apple-ramdisk-root"
    system_mount.mkdir()
    ramdisk_mount.mkdir()
    system_device = None
    ramdisk_device = None
    system_mounted = False
    ramdisk_mounted = False
    try:
        attached = subprocess.run(
            ["hdiutil", "attach", "-readonly", "-nobrowse", "-nomount", "-plist",
             str(system_dmg)], check=True, capture_output=True,
        )
        system_device = attached_device(attached.stdout)
        apfs = subprocess.run(
            ["diskutil", "apfs", "list", "-plist"], check=True, capture_output=True,
        )
        volume = find_volume_device(plistlib.loads(apfs.stdout), FIRMWARE_VOLUME)
        if volume is None:
            raise RuntimeError(f"APFS volume not found: {FIRMWARE_VOLUME}")
        subprocess.run(
            ["mount_apfs", "-o", "rdonly", f"/dev/{volume}", str(system_mount)],
            check=True,
        )
        system_mounted = True

        attached = subprocess.run(
            ["hdiutil", "attach", "-readonly", "-nobrowse", "-nomount",
             "-imagekey", "diskimage-class=CRawDiskImage", "-plist", str(ramdisk_image)],
            check=True, capture_output=True,
        )
        ramdisk_device = attached_device(attached.stdout)
        subprocess.run(
            ["mount_hfs", "-o", "rdonly", ramdisk_device, str(ramdisk_mount)],
            check=True,
        )
        ramdisk_mounted = True
        system_info = plistlib.loads(subprocess.run(
            ["diskutil", "info", "-plist", str(system_mount)],
            check=True, capture_output=True,
        ).stdout)
        parent = system_info.get("ParentWholeDisk") or system_info.get("ParentWholeDiskDevice")
        if not parent:
            raise RuntimeError("pinned IPSW System volume did not report its parent whole disk")
        whole_info = plistlib.loads(subprocess.run(
            ["diskutil", "info", "-plist", f"/dev/{parent}"],
            check=True, capture_output=True,
        ).stdout)
        yield system_mount, ramdisk_mount, system_info, whole_info
    finally:
        if ramdisk_mounted:
            subprocess.run(["umount", str(ramdisk_mount)], check=False)
        if ramdisk_device:
            subprocess.run(["hdiutil", "detach", "-quiet", ramdisk_device], check=False)
        if system_mounted:
            subprocess.run(["umount", str(system_mount)], check=False)
        if system_device:
            subprocess.run(["hdiutil", "detach", "-quiet", system_device], check=False)


def verify_package_components(directory: Path, manifest: dict) -> dict:
    components = manifest.get("package_components")
    if not isinstance(components, dict):
        raise ValueError("package manifest is missing package component bindings")
    missing = sorted(set(REQUIRED_PACKAGE_COMPONENTS) - components.keys())
    if missing:
        raise ValueError(f"package manifest is missing required components: {missing}")

    verified = {}
    for name, binding in components.items():
        if Path(name).name != name or name in {".", ".."}:
            raise ValueError(f"package component path must be a file name: {name}")
        if not isinstance(binding, dict) or binding.get("path") != name:
            raise ValueError(f"package component binding is missing or misnamed: {name}")
        path = directory / name
        if not path.is_file():
            raise FileNotFoundError(f"package component is missing: {name}")
        size = path.stat().st_size
        digest = sha256(path)
        if size != binding.get("bytes") or digest != binding.get("sha256"):
            raise ValueError(f"package component hash or size mismatch: {name}")
        verified[name] = {"bytes": size, "sha256": digest}
    return verified


def verify_android_container(
    image_path: Path,
    expected_qcdt_sha256: str,
    expected_entry_sha256: str,
    expected_second_sha256: str,
    *,
    allow_empty_second: bool = False,
) -> dict:
    image = image_path.read_bytes()
    if image[:8] != b"ANDROID!":
        raise ValueError("package does not start with an Android boot header")
    if len(image) < PAGE_SIZE:
        raise ValueError("package is shorter than one Android header page")
    kernel_size, kernel_addr, ramdisk_size, ramdisk_addr, second_size, second_addr, tags_addr, page_size, dt_size, _ = struct.unpack_from(
        "<10I", image, 8,
    )
    if page_size != PAGE_SIZE:
        raise ValueError(f"unexpected Android page size: {page_size}")
    if kernel_size > PIN_KERNEL_MAX:
        raise ValueError("kernel domain exceeds the verified lk2nd fork-pin budget")
    if (kernel_addr, ramdisk_size, ramdisk_addr, tags_addr) != (0x80080000, 1, 0x85700000, 0x85800000):
        raise ValueError("Android kernel/ramdisk/tags geometry differs from the Y35A boot contract")
    kernel_offset = page_size
    second_offset = kernel_offset + ((kernel_size + page_size - 1) // page_size) * page_size
    second_offset += ((ramdisk_size + page_size - 1) // page_size) * page_size
    qcdt_offset = second_offset + ((second_size + page_size - 1) // page_size) * page_size
    expected_size = qcdt_offset + ((dt_size + page_size - 1) // page_size) * page_size
    if expected_size != len(image):
        raise ValueError(f"Android header geometry expects {expected_size} bytes, found {len(image)}")
    kernel = image[kernel_offset:kernel_offset + kernel_size]
    if hashlib.sha256(kernel).hexdigest() != expected_entry_sha256:
        raise ValueError("Android kernel domain does not match the generated entry binary")
    second = image[second_offset:second_offset + second_size]
    if hashlib.sha256(second).hexdigest() != expected_second_sha256:
        raise ValueError("Android second domain does not match the generated rootfs")
    if image[kernel_offset + 56:kernel_offset + 60] != b"ARMd":
        raise ValueError("kernel domain is not an AArch64 Image handoff shim")
    if (second_size == 0 and not allow_empty_second) or dt_size == 0:
        raise ValueError("Y35A boot package requires a second-domain rootfs unless external-root mode is enabled, and always requires QCDT")
    qcdt = image[qcdt_offset:qcdt_offset + dt_size]
    if hashlib.sha256(qcdt).hexdigest() != expected_qcdt_sha256:
        raise ValueError("embedded QCDT SHA-256 differs from the generated input")
    selected = package_native.select_device_dt(qcdt)
    entry = struct.unpack_from("<10I", selected, 12)
    if entry[:3] != (206, 8, 23):
        raise ValueError("embedded QCDT does not select the measured Y35A board tuple")
    if second_size == 0:
        if second_addr != 0:
            raise ValueError("empty second domain must have a zero address")
    elif second_addr != SCRATCH + second_offset:
        raise ValueError("second-domain address does not match the shim copy source")
    return {
        "image_sha256": hashlib.sha256(image).hexdigest(),
        "image_bytes": len(image),
        "kernel_bytes": kernel_size,
        "entry_sha256": expected_entry_sha256,
        "second_domain_bytes": second_size,
        "second_domain_sha256": expected_second_sha256,
        "second_domain_address": hex(second_addr),
        "qcdt_bytes": dt_size,
        "qcdt_sha256": hashlib.sha256(qcdt).hexdigest(),
        "board_tuple": list(entry[:3]),
        "static_container_checks": "passed",
    }


def verify_hfs_ramdisk(path: Path) -> dict:
    size = path.stat().st_size
    if size == 0 or size % 4096:
        raise ValueError("HFS+ RAMDisk must be non-empty and 4 KiB aligned")
    with path.open("rb") as image:
        image.seek(0x400)
        signature = image.read(2)
    if signature not in (b"H+", b"HX"):
        raise ValueError("RAMDisk does not contain an HFS+ or HFSX volume header")
    return {
        "sha256": sha256(path),
        "bytes": size,
        "volume_signature": signature.decode("ascii"),
    }


def build_metadata_preserving_root_tree_archive(root_tree: Path, archive_path: Path,
                                                 output_root_tree: Path) -> dict:
    """Create and round-trip a macOS tar carrying root-tree metadata for CI artifacts."""
    tar = shutil.which("tar")
    if not tar:
        raise RuntimeError("macOS bsdtar is required to archive root-tree metadata")
    root_tree = root_tree.resolve(strict=True)
    archive_path = archive_path.resolve()
    archive_path.parent.mkdir(parents=True, exist_ok=True)
    subprocess.run(
        [tar, "--format", "pax", "--xattrs", "--fflags", "--mac-metadata",
         "--numeric-owner", "-cpf", str(archive_path),
         "-C", str(root_tree.parent), root_tree.name],
        check=True,
    )
    source_manifest = tree_metadata_manifest(root_tree)
    with tempfile.TemporaryDirectory(prefix="y35a-root-tree-archive-", dir=archive_path.parent) as temporary:
        extracted = extract_root_tree_archive(archive_path, Path(temporary))
        extracted_manifest = tree_metadata_manifest(extracted)
        if extracted_manifest["tree_sha256"] != source_manifest["tree_sha256"]:
            raise ValueError("root-tree metadata archive round-trip changed the tree hash")
        if output_root_tree.exists():
            raise ValueError(f"refusing to overwrite existing root-tree output: {output_root_tree}")
        shutil.move(str(extracted), str(output_root_tree))
    return {
        **extracted_manifest,
        "path": archive_path.name,
        "bytes": archive_path.stat().st_size,
        "sha256": sha256(archive_path),
        "entries_sha256": hashlib.sha256(
            json.dumps(extracted_manifest["entries"], sort_keys=True, separators=(",", ":")).encode()
        ).hexdigest(),
        "metadata": ["numeric-owner", "posix-mode", "mac-acl", "extended-attributes", "symlinks"],
        "round_trip": "passed",
    }


def inspect_image_path(root: Path, relative: str, *, follow_final: bool) -> dict:
    """Inspect a path in a mounted image namespace without following links on the host."""
    parts = list(PurePosixPath(relative).parts)
    if not parts or PurePosixPath(relative).is_absolute() or any(part in ("", ".", "..") for part in parts):
        raise ValueError(f"invalid image-relative path: {relative!r}")
    pending = list(parts)
    resolved: list[str] = []
    chain = []
    symlinks_seen = 0
    leaf_target = None
    while pending:
        part = pending.pop(0)
        if part == "..":
            if not resolved:
                return {"exists": False, "is_directory": False, "entry_type": "missing",
                        "symlink_target": leaf_target, "symlink_chain": chain,
                        "resolution_status": "escapes-volume"}
            resolved.pop()
            continue
        if part in ("", ".", "/"):
            continue
        candidate = root.joinpath(*resolved, part)
        try:
            mode = candidate.lstat().st_mode
        except FileNotFoundError:
            return {"exists": False, "is_directory": False, "entry_type": "missing",
                    "symlink_target": leaf_target, "symlink_chain": chain,
                    "resolution_status": "missing"}
        except PermissionError as error:
            raise ValueError(f"cannot inspect System image path without permission: {relative}") from error
        if not stat.S_ISLNK(mode):
            resolved.append(part)
            if not pending:
                return {"exists": True, "is_directory": stat.S_ISDIR(mode),
                        "entry_type": "directory" if stat.S_ISDIR(mode) else
                        "file" if stat.S_ISREG(mode) else "other",
                        "symlink_target": leaf_target, "symlink_chain": chain,
                        "resolution_status": "resolved"}
            if not stat.S_ISDIR(mode):
                return {"exists": False, "is_directory": False, "entry_type": "missing",
                        "symlink_target": leaf_target, "symlink_chain": chain,
                        "resolution_status": "not-a-directory"}
            continue

        try:
            target = os.readlink(candidate)
        except PermissionError as error:
            raise ValueError(f"cannot read System image symlink without permission: {relative}") from error
        is_leaf = not pending
        if is_leaf and not follow_final:
            return {"exists": True, "is_directory": False, "entry_type": "symlink",
                    "symlink_target": target, "symlink_chain": chain,
                    "resolution_status": "link"}
        if is_leaf:
            leaf_target = target
        symlinks_seen += 1
        if symlinks_seen > 40:
            return {"exists": False, "is_directory": False, "entry_type": "missing",
                    "symlink_target": leaf_target, "symlink_chain": chain,
                    "resolution_status": "symlink-loop"}
        chain.append({"path": "/".join(resolved + [part]), "target": target})
        target_parts = list(PurePosixPath(target).parts)
        if PurePosixPath(target).is_absolute():
            resolved = []
        pending = target_parts + pending
    return {"exists": True, "is_directory": True, "entry_type": "directory",
            "symlink_target": leaf_target, "symlink_chain": chain,
            "resolution_status": "resolved"}


def inspect_full_system_volume(system_root: Path, expected_identity: dict) -> tuple[dict, dict, dict]:
    """Capture version, critical-file hashes and image-root path metadata while mounted."""
    system_root = system_root.resolve(strict=True)
    version_path = system_root / "System/Library/CoreServices/SystemVersion.plist"
    version = plistlib.loads(version_path.read_bytes())
    if (version.get("ProductVersion") != expected_identity.get("product_version")
            or version.get("ProductBuildVersion") != expected_identity.get("build")):
        raise ValueError("mounted System volume version/build differs from the pinned IPSW")

    critical_paths = (
        "sbin/launchd",
        "usr/lib/dyld",
        "System/Library/CoreServices/SpringBoard.app/SpringBoard",
    )
    critical_files = {}
    for relative in critical_paths:
        path = system_root / relative
        if not path.is_file():
            raise ValueError(f"complete System volume is missing required system binary: {relative}")
        critical_files[relative] = {"bytes": path.stat().st_size, "sha256": sha256(path)}
    writable_state_paths = {}
    for relative in ("private/var", "private/var/db", "private/var/mobile"):
        entry = inspect_image_path(system_root, relative, follow_final=False)
        target = (inspect_image_path(system_root, relative, follow_final=True)
                  if entry["entry_type"] == "symlink" else entry)
        writable_state_paths[relative] = {
            "present": entry["exists"],
            "entry_type": entry["entry_type"],
            "symlink_target": entry["symlink_target"],
            "symlink_chain": target["symlink_chain"],
            "resolved_target_exists": target["exists"],
            "resolved_target_is_directory": target["is_directory"],
            "resolution_status": target["resolution_status"],
        }
    return ({"product_version": version["ProductVersion"],
             "build": version["ProductBuildVersion"]}, critical_files, writable_state_paths)


def validate_writable_state_inventory(inventory: dict, contract: dict) -> None:
    expected = contract.get("paths")
    allowed_types = set(contract.get("allowed_entry_types", []))
    allowed_resolution = set(contract.get("allowed_resolution_status", []))
    if not isinstance(expected, list) or not expected or len(expected) != len(set(expected)):
        raise ValueError("System source manifest has an invalid writable-state path inventory")
    if set(inventory) != set(expected):
        raise ValueError("writable-state path inventory keys differ from the package manifest")
    if not allowed_types or not allowed_resolution:
        raise ValueError("System source manifest has incomplete writable-state enums")
    for path, item in inventory.items():
        if (not isinstance(item, dict)
                or not isinstance(item.get("present"), bool)
                or item.get("entry_type") not in allowed_types
                or item.get("resolution_status") not in allowed_resolution
                or not isinstance(item.get("resolved_target_exists"), bool)
                or not isinstance(item.get("resolved_target_is_directory"), bool)
                or not isinstance(item.get("symlink_chain"), list)):
            raise ValueError(f"invalid writable-state observation for {path}")
        target = item.get("symlink_target")
        if item["entry_type"] == "symlink":
            if not isinstance(target, str):
                raise ValueError(f"symlink target is missing for writable-state path {path}")
        elif target is not None:
            raise ValueError(f"non-symlink writable-state path has a link target: {path}")
        if item["present"] != (item["entry_type"] != "missing"):
            raise ValueError(f"writable-state entry presence disagrees with its type: {path}")
        if not item["present"] and (item["entry_type"] != "missing"
                                     or item["resolved_target_exists"]
                                     or item["resolved_target_is_directory"]):
            raise ValueError(f"missing writable-state path has inconsistent resolution: {path}")
        if (item["entry_type"] == "symlink") != isinstance(target, str):
            raise ValueError(f"writable-state symlink target disagrees with entry type: {path}")
        if item["resolved_target_is_directory"] and not item["resolved_target_exists"]:
            raise ValueError(f"writable-state path is directory but target is absent: {path}")
        if item["resolution_status"] in ("escapes-volume", "symlink-loop", "missing", "not-a-directory") \
                and item["resolved_target_exists"]:
            raise ValueError(f"unresolved writable-state path is marked present: {path}")


def build_full_system_root_source(
    system_dmg: Path,
    firmware_report: dict,
    system_version: dict,
    critical_files: dict,
    writable_state_paths: dict,
    whole_info: dict,
    volume_info: dict,
    partition_map_output: str,
    output_dir: Path,
    writable_state_contract: dict,
    *,
    native_binding: dict,
    package_source_sha: str,
    package_run_id: str,
) -> dict:
    """Export the exact pinned iOS System volume image as a separate source artifact.

    The DMG is hard-linked into the artifact directory so its APFS contents and
    metadata stay byte-identical without allocating a second multi-gigabyte copy.
    """
    system_dmg = system_dmg.resolve(strict=True)
    output_dir = output_dir.resolve()
    if output_dir.exists():
        raise ValueError(f"refusing to overwrite full-system-root artifact directory: {output_dir}")

    identity = firmware_report.get("identity", {})
    expected_identity = {
        "device_class": "j96ap",
        "product_version": "12.4.1",
        "build": "16G102",
        "product": "iPad5,1",
    }
    if any(identity.get(key) != value for key, value in expected_identity.items()):
        raise ValueError("full-system source is not bound to the pinned iOS 12.4.1 16G102 identity")
    component = firmware_report.get("components", {}).get("OS", {})
    source_hash = sha256(system_dmg)
    source_bytes = system_dmg.stat().st_size
    if (source_hash != component.get("sha256") or source_bytes != component.get("size")):
        raise ValueError("System DMG does not match the pinned IPSW component size/hash")

    if (system_version.get("product_version") != identity["product_version"]
            or system_version.get("build") != identity["build"]):
        raise ValueError("mounted System volume version/build differs from the pinned IPSW")
    required_critical = {
        "sbin/launchd", "usr/lib/dyld",
        "System/Library/CoreServices/SpringBoard.app/SpringBoard",
    }
    if set(critical_files) != required_critical:
        raise ValueError("full System volume critical-file inventory is incomplete")
    validate_writable_state_inventory(writable_state_paths, writable_state_contract)

    parent = volume_info.get("ParentWholeDisk") or volume_info.get("ParentWholeDiskDevice")
    if not parent:
        raise ValueError("mounted System volume has no parent whole-disk identifier")
    gpt_apfs = validate_gpt_apfs(
        whole_info, volume_info, partition_map_output, expected_whole_disk=parent,
    )

    output_dir.mkdir(parents=True)
    image_path = output_dir / "system-root.dmg"
    if system_dmg.stat().st_dev != output_dir.stat().st_dev:
        raise ValueError("System DMG and artifact staging directory must share a filesystem for a lossless hard link")
    os.link(system_dmg, image_path)
    if sha256(image_path) != source_hash or image_path.stat().st_size != source_bytes:
        raise ValueError("full-system root source artifact differs from the pinned System DMG")

    report = {
        "schema_version": 2,
        "status": "full-system-volume-source-verified",
        "candidate_kind": "pinned-ios12-system-volume-source",
        "package_source": {
            "commit": package_source_sha,
            "workflow_run_id": str(package_run_id),
        },
        "artifact_name": f"y35a-ios12-system-root-{package_run_id}",
        "native_build": {
            "run_id": str(native_binding.get("run_id")),
            "head_sha": native_binding.get("head_sha"),
            "kernel_sha256": native_binding.get("kernel_sha256"),
        },
        "firmware_identity": identity,
        "source_ipsw": firmware_report.get("ipsw"),
        "source_component": {
            **component,
            "output_path": image_path.name,
            "output_sha256": source_hash,
            "output_bytes": source_bytes,
            "byte_identical_to_pinned_component": True,
        },
        "system_root_image": {
            "path": image_path.name,
            "bytes": source_bytes,
            "sha256": source_hash,
            "format": "byte-identical IPSW OS component containing the pinned APFS System volume",
        },
        "system_version": system_version,
        "critical_system_files": critical_files,
        "writable_state_path_observation": "path metadata only; does not establish writability or a mounted Data volume",
        "writable_state_paths": writable_state_paths,
        "gpt_apfs": gpt_apfs,
        "apfs_volume": {
            "name": volume_info.get("VolumeName"),
            "uuid": volume_info.get("VolumeUUID"),
            "filesystem_type": volume_info.get("FilesystemType"),
        },
        "scope": {
            "system_volume_complete": True,
            "paired_data_volume_present": False,
            "complete_ios_installation": False,
            "springboard_binary_present": True,
            "springboard_runtime_validated": False,
            "device_ready": False,
            "runtime_qualified": False,
            "device_run_allowed": False,
        },
        "qualification": {
            "device_ready": False,
            "runtime_qualified": False,
            "springboard_runtime_validated": False,
            "device_run_allowed": False,
        },
        "limitations": [
            "The IPSW System volume is for j96ap / iPad5,1; Y35A compatibility is unverified.",
            "The IPSW does not provide a paired writable Data volume in this artifact.",
            "This is a source System-volume image, not a Y35A TF card image or boot result.",
        ],
    }
    report_path = output_dir / "system-root-source.json"
    report_path.write_text(json.dumps(report, indent=2, sort_keys=True) + "\n")
    checksums = [image_path, report_path]
    (output_dir / "SHA256SUMS").write_text(
        "".join(f"{sha256(path)}  {path.name}\n" for path in checksums)
    )
    return report


def build_package(args) -> dict:
    config_path = args.config.resolve(strict=True)
    config = load_json(config_path)
    package_toolchain = validate_package_toolchain(
        args.toolchain_manifest, config,
        compiler=args.compiler, linker=args.linker, objcopy=args.objcopy)
    package_scope = config.get("package_scope", {})
    expected_macho_count = package_scope.get("expected_staged_macho_count")
    if package_scope.get("require_all_staged_machos_trusted") is not True:
        raise ValueError("package manifest must require TrustCache coverage for every staged Mach-O")
    if not isinstance(expected_macho_count, int) or isinstance(expected_macho_count, bool) or expected_macho_count < 1:
        raise ValueError("package manifest has an invalid expected staged Mach-O count")
    native_manifest_path = resolve_native_manifest(args.native_manifest)
    native_artifact_api = validate_native_artifact_api_binding(
        args.native_artifact_id, args.native_artifact_digest,
    )
    kernel, native_binding, native_provenance = validate_native_artifact(
        args.native_artifact_dir.resolve(strict=True), args.native_run_id,
        args.native_head_sha, native_manifest_path,
    )
    output = args.output.resolve()
    if output.exists():
        if not output.is_dir() or any(output.iterdir()):
            raise SystemExit(f"Use a new or empty output directory: {output}")
    output.mkdir(parents=True, exist_ok=True)
    shutil.copy2(args.toolchain_manifest.resolve(strict=True), output / "package-toolchain-manifest.json")

    with tempfile.TemporaryDirectory(prefix="y35a-package-", dir=output.parent) as temporary:
        work = Path(temporary)
        firmware_dir = work / "firmware"
        firmware_report = extract_inputs(args.ipsw.resolve(strict=True), firmware_dir, config_path)
        full_system_root_source_report = None
        system_root_contract = config.get("system_root_source", {})

        qcdt_path = work / "y35a.qcdt"
        dts = ROOT / config["board"]["dts_path"]
        qcdt_report = build_qcdt(dts, args.dtc, qcdt_path, args.dtc_revision)

        root_tree = work / "ios12-root"
        with mounted_firmware(
            firmware_dir / "system.dmg", firmware_dir / "restore-ramdisk.hfsx", work,
        ) as (system_root, apple_ramdisk_root, system_volume_info, system_whole_info):
            system_version, critical_system_files, writable_state_paths = inspect_full_system_volume(
                system_root, firmware_report["identity"],
            )
            subprocess.run(
                ["sudo", sys.executable, str(ROOT / "scripts/stage-ios12-root.py"),
                 "--system-root", str(system_root),
                 "--apple-ramdisk-root", str(apple_ramdisk_root),
                 "--out", str(root_tree), "--hfs-image",
                 "--trustcache", str(firmware_dir / "static-trustcache.im4p")],
                check=True,
            )

        system_root_output_dir = getattr(args, "system_root_output_dir", None)
        if system_root_output_dir is not None:
            system_dmg = firmware_dir / "system.dmg"
            pmap = subprocess.run(
                ["hdiutil", "pmap", "-simple", str(system_dmg)],
                check=True, capture_output=True, text=True,
            ).stdout
            full_system_root_source_report = build_full_system_root_source(
                system_dmg,
                firmware_report,
                system_version,
                critical_system_files,
                writable_state_paths,
                system_whole_info,
                system_volume_info,
                pmap,
                Path(system_root_output_dir),
                system_root_contract.get("writable_state_paths", {}),
                native_binding=native_binding,
                package_source_sha=args.package_source_sha,
                package_run_id=args.package_run_id,
            )
            shutil.copy2(
                Path(system_root_output_dir) / "system-root-source.json",
                output / "system-root-source.json",
            )

        root_work = root_tree.with_name(root_tree.name + ".work")
        subprocess.run(
            ["sudo", "chown", "-R", f"{os.getuid()}:{os.getgid()}",
             str(root_tree), str(root_work)],
            check=True,
        )
        root_closure = load_json(root_tree / "CLOSURE.json")
        entries = root_closure.get("entries", {})
        required_entries = {"sbin/launchd", "usr/lib/dyld"}
        missing_entries = sorted(required_entries - entries.keys())
        if missing_entries:
            raise ValueError(f"rootfs closure is missing required boot files: {missing_entries}")
        unresolved_gaps = [gap for gap in root_closure.get("gaps", []) if not gap.get("note")]
        if unresolved_gaps:
            raise ValueError(f"rootfs closure has unresolved dependencies: {unresolved_gaps}")

        trustcache_path = work / "combined-trustcache.bin"
        trustcache_report_path = work / "trustcache-coverage.json"
        trustcache_report = verify_staged_root(
            root_tree,
            root_closure,
            firmware_dir / "restore-trustcache.bin",
            firmware_dir / "static-trustcache.bin",
            trustcache_path,
            expected_macho_count,
        )
        trustcache_report_path.write_text(
            json.dumps(trustcache_report, indent=2, sort_keys=True) + "\n",
        )

        rootfs_path = root_work / "ramdisk-hfs.raw"
        if not rootfs_path.is_file():
            raise FileNotFoundError("root stager did not emit the HFS+ RAMDisk image")
        if not os.access(rootfs_path, os.R_OK):
            raise PermissionError("root-owned RAMDisk image is not readable by the package job")
        rootfs_report = verify_hfs_ramdisk(rootfs_path)

        package_dir = work / "package"
        subprocess.run(
            [sys.executable, str(ROOT / "scripts/y35a/package_native.py"),
             "--kernel", str(kernel), "--qcdt", str(qcdt_path),
             "--directory", str(package_dir), "--ramdisk", str(rootfs_path),
             "--trust-cache", str(trustcache_path),
             "--compiler", str(args.compiler), "--objcopy", str(args.objcopy)],
            check=True,
        )
        image_path = package_dir / "boot3.img"
        package_manifest_path = package_dir / "manifest.json"
        package_manifest = load_json(package_manifest_path)
        components = verify_package_components(package_dir, package_manifest)
        container = verify_android_container(
            image_path,
            qcdt_report["qcdt_sha256"],
            components["entry.bin"]["sha256"],
            components["ramdisk-second.bin"]["sha256"],
        )
        if package_manifest.get("kernel_sha256") != native_binding["kernel_sha256"]:
            raise ValueError("package manifest does not bind the native kernel")
        if package_manifest.get("boot_image_sha256") != container["image_sha256"]:
            raise ValueError("package manifest does not bind boot3.img")

        shutil.copy2(kernel, output / "kernel.macho")
        shutil.copy2(
            args.native_artifact_dir / "kernel-artifact.json",
            output / "native-kernel-artifact.json",
        )
        shutil.copy2(
            args.native_artifact_dir / "build-provenance.json",
            output / "native-build-provenance.json",
        )
        shutil.copy2(
            args.native_artifact_dir / "native-build-plan.json",
            output / "native-build-plan.json",
        )
        shutil.copy2(qcdt_path, output / "y35a.qcdt")
        shutil.copy2(qcdt_path.with_suffix(qcdt_path.suffix + ".json"), output / "y35a.qcdt.json")
        shutil.copy2(firmware_dir / "firmware-inputs.json", output / "firmware-inputs.json")
        shutil.copy2(root_tree / "CLOSURE.json", output / "rootfs-closure.json")
        root_tree_archive = build_metadata_preserving_root_tree_archive(
            root_tree, output / "root-tree.tar", output / "root-tree",
        )
        shutil.copy2(rootfs_path, output / "ramdisk-hfs.raw")
        shutil.copy2(firmware_dir / "restore-trustcache.im4p", output / "restore-trustcache.im4p")
        shutil.copy2(firmware_dir / "restore-trustcache.bin", output / "restore-trustcache.bin")
        shutil.copy2(firmware_dir / "static-trustcache.im4p", output / "static-trustcache.im4p")
        shutil.copy2(firmware_dir / "static-trustcache.bin", output / "static-trustcache.bin")
        shutil.copy2(trustcache_path, output / "combined-trustcache.bin")
        shutil.copy2(trustcache_report_path, output / "trustcache-coverage.json")
        shutil.copy2(image_path, output / "boot3.img")
        shutil.copy2(package_manifest_path, output / "package-manifest.json")
        for name in package_manifest["package_components"]:
            shutil.copy2(package_dir / name, output / name)
        copied_components = verify_package_components(output, package_manifest)
        if copied_components != components:
            raise ValueError("copied package components differ from the validated build directory")
        if sha256(output / "boot3.img") != container["image_sha256"]:
            raise ValueError("copied boot3.img differs from the validated Android container")
        components = copied_components

        root_tree_metadata = {
            "schema_version": 1,
            "archive_path": root_tree_archive["path"],
            "archive_bytes": root_tree_archive["bytes"],
            "archive_sha256": root_tree_archive["sha256"],
            "tree_sha256": root_tree_archive["tree_sha256"],
            "entries_sha256": root_tree_archive["entries_sha256"],
            "entries": root_tree_archive["entries"],
            "metadata": root_tree_archive["metadata"],
            "round_trip": root_tree_archive["round_trip"],
        }
        (output / "root-tree.metadata.json").write_text(
            json.dumps(root_tree_metadata, indent=2, sort_keys=True) + "\n",
        )
        files = {}
        for path in sorted(output.iterdir()):
            if path.is_file():
                record = {"bytes": path.stat().st_size, "sha256": sha256(path)}
                if path.name == "root-tree.metadata.json":
                    record["entries_sha256"] = root_tree_archive["entries_sha256"]
                files[path.name] = record
        report = {
            "schema_version": 1,
            "status": "offline-package-complete",
            "candidate_kind": config["package_scope"]["kind"],
            "native_build": native_binding,
            "native_kernel_artifact_api": {
                **native_artifact_api,
                "run_id": args.native_run_id,
                "head_sha": args.native_head_sha,
                "manifest_path": native_manifest_path.relative_to(ROOT).as_posix(),
                "manifest_sha256": sha256(native_manifest_path),
            },
            "native_build_status": native_provenance["status"],
            "firmware": firmware_report,
            "full_system_root_source": (
                {
                    "artifact_name": full_system_root_source_report["artifact_name"],
                    "image_sha256": full_system_root_source_report["system_root_image"]["sha256"],
                    "image_bytes": full_system_root_source_report["system_root_image"]["bytes"],
                    "report_sha256": sha256(Path(system_root_output_dir) / "system-root-source.json"),
                    "writable_state_path_observation": full_system_root_source_report[
                        "writable_state_path_observation"
                    ],
                    "writable_state_paths": full_system_root_source_report["writable_state_paths"],
                    "scope": full_system_root_source_report["scope"],
                    "qualification": full_system_root_source_report["qualification"],
                }
                if full_system_root_source_report else None
            ),
            "device_tree": qcdt_report,
            "package_source": {
                "commit": args.package_source_sha,
                "workflow_run_id": args.package_run_id,
                "toolchain": {
                    "macos_version": platform.mac_ver()[0],
                    "package_toolchain_manifest": package_toolchain,
                    "dtc_revision": args.dtc_revision,
                    "dtc_sha256": qcdt_report["dtc_sha256"],
                },
                "files": {
                    path: sha256(ROOT / path) for path in PACKAGE_SOURCE_FILES
                },
            },
            "rootfs": {
                "path": "ramdisk-hfs.raw",
                **rootfs_report,
                "closure_sha256": sha256(output / "rootfs-closure.json"),
                "scope": "launchd diagnostic closure",
                "tree_artifact": "root-tree.tar",
                "tree_sha256": root_tree_archive["tree_sha256"],
                "tree_archive": {
                    key: root_tree_archive[key]
                    for key in ("path", "bytes", "sha256", "tree_sha256", "entries_sha256", "entries", "metadata", "round_trip")
                },
            },
            "trust_cache": {
                "restore": firmware_report["restore_trustcache_payload"],
                "static": firmware_report["static_trustcache_payload"],
                "combined": trustcache_report,
            },
            "package": {
                "path": "boot3.img",
                "manifest_sha256": sha256(output / "package-manifest.json"),
                "components": components,
                **container,
            },
            "qualification": {
                "device_run_allowed": False,
                "runtime_qualified": False,
                "springboard_included": False,
                "touch_runtime_validated": False,
                "device_boot": "not-run",
            },
            "files": files,
        }
        provenance_path = output / "package-provenance.json"
        provenance_path.write_text(json.dumps(report, indent=2) + "\n")
        checksum_paths = [path for path in sorted(output.iterdir()) if path.is_file()
                          and path.name != "SHA256SUMS"]
        (output / "SHA256SUMS").write_text(
            "".join(f"{sha256(path)}  {path.name}\n" for path in checksum_paths)
        )
    return report


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native-run-id", required=True)
    parser.add_argument("--native-head-sha", required=True)
    parser.add_argument("--native-artifact-dir", required=True, type=Path)
    parser.add_argument("--native-artifact-id", required=True)
    parser.add_argument("--native-artifact-digest", required=True)
    parser.add_argument("--native-manifest", type=Path,
                        default=ROOT / "ci/native-build-manifest.r208.json")
    parser.add_argument("--package-source-sha", required=True)
    parser.add_argument("--package-run-id", required=True)
    parser.add_argument("--ipsw", required=True, type=Path)
    parser.add_argument("--system-root-output-dir", type=Path,
                        help="optional separate full pinned iOS System-volume source artifact directory")
    parser.add_argument("--dtc", required=True, type=Path)
    parser.add_argument("--dtc-revision", required=True)
    parser.add_argument("--compiler", required=True, type=Path)
    parser.add_argument("--linker", required=True, type=Path)
    parser.add_argument("--objcopy", required=True, type=Path)
    parser.add_argument("--toolchain-manifest", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    parser.add_argument("--tf-apfs-artifact-dir", type=Path)
    parser.add_argument("--tf-apfs-run-json", type=Path)
    parser.add_argument("--tf-apfs-artifact-json", type=Path)
    parser.add_argument("--tf-apfs-run-id")
    parser.add_argument("--tf-apfs-artifact-id", type=int)
    parser.add_argument("--tf-apfs-artifact-digest")
    parser.add_argument("--tf-apfs-head-branch")
    parser.add_argument("--tf-apfs-head-sha")
    parser.add_argument("--tf-apfs-stock-boot", type=Path)
    parser.add_argument("--tf-bundle-output", type=Path)
    parser.add_argument("--config", type=Path,
                        default=ROOT / "ci/y35a-ci-package-manifest.json")
    args = parser.parse_args()
    tf_arguments = (
        args.tf_apfs_artifact_dir, args.tf_apfs_run_json, args.tf_apfs_artifact_json,
        args.tf_apfs_run_id, args.tf_apfs_artifact_id, args.tf_apfs_artifact_digest,
        args.tf_apfs_head_branch, args.tf_apfs_head_sha, args.tf_apfs_stock_boot,
        args.tf_bundle_output,
    )
    if any(value is not None for value in tf_arguments) and not all(
            value is not None for value in tf_arguments):
        raise ValueError("TF/APFS boot bundle inputs must be supplied as a complete set")
    report = build_package(args)
    if all(value is not None for value in tf_arguments):
        from build_y35a_tf_root_boot_package import build_bundle
        tf_bundle = build_bundle(
            package_dir=args.output,
            tf_artifact_dir=args.tf_apfs_artifact_dir,
            run_json=args.tf_apfs_run_json,
            artifact_json=args.tf_apfs_artifact_json,
            run_id=args.tf_apfs_run_id,
            artifact_id=args.tf_apfs_artifact_id,
            artifact_digest=args.tf_apfs_artifact_digest,
            expected_branch=args.tf_apfs_head_branch,
            expected_sha=args.tf_apfs_head_sha,
            package_source_sha=args.package_source_sha,
            stock_boot=args.tf_apfs_stock_boot,
            compiler=args.compiler,
            objcopy=args.objcopy,
            output=args.tf_bundle_output,
        )
        report["tf_apfs_boot_bundle"] = {
            "path": args.tf_bundle_output.name,
            "candidate_kind": tf_bundle["candidate_kind"],
            "status": tf_bundle["status"],
            "bootable": tf_bundle["qualification"]["bootable"],
            "device_run_allowed": tf_bundle["qualification"]["device_run_allowed"],
        }
    print(json.dumps(report, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
