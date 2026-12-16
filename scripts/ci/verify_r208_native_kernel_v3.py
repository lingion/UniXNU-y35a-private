#!/usr/bin/env python3
"""Verify the linked R208 kernel against its build and forced-driver provenance."""
from __future__ import annotations

import argparse
import hashlib
import json
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

REPO_ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO_ROOT / "scripts/y35a"))
sys.path.insert(0, str(REPO_ROOT / "scripts/ci"))
from boot_layout import parse_macho  # noqa: E402
from compile_r208_sdcard import normalize_ar_member_payload  # noqa: E402


def tree_sha256(root: Path) -> str:
    root = root.resolve(strict=True)
    digest = hashlib.sha256()
    for item in sorted(root.rglob("*"), key=lambda path: path.relative_to(root).as_posix()):
        relative = item.relative_to(root).as_posix().encode("utf-8")
        mode = item.lstat().st_mode
        kind = b"L" if item.is_symlink() else b"D" if item.is_dir() else b"F"
        digest.update(kind)
        digest.update(struct.pack(">I", len(relative)))
        digest.update(relative)
        digest.update(struct.pack(">I", mode & 0o777))
        if item.is_symlink():
            digest.update(os.readlink(item).encode("utf-8"))
        elif item.is_file():
            digest.update(hashlib.sha256(item.read_bytes()).digest())
        elif not item.is_dir():
            raise ValueError(f"unsupported staged XNU filesystem entry: {item}")
    return digest.hexdigest()


def staged_patch_matches(path: object, relative_path: str) -> bool:
    """Match an applied patch after the staging prefix is added to its filename."""
    normalized = str(path).replace("\\", "/").rstrip("/")
    expected = relative_path.replace("\\", "/").lstrip("./")
    if not normalized or not expected:
        return False
    basename = expected.rsplit("/", 1)[-1]
    staged_basename = normalized.rsplit("/", 1)[-1]
    if staged_basename == basename:
        return True
    # stage_source_tree prefixes patches with their ordered input index, e.g.
    # `06-native-y35a-phase-a-amfi-pid1.patch`.
    prefix, separator, suffix = staged_basename.partition("-")
    return separator == "-" and prefix.isdigit() and suffix == basename


FALLBACK_PATCH_FAMILY = (
    "patches/xnu/native-y35a-tf-emmc-root-fallback-v3.patch",
    # M7 (r208-ios12-bringup-v1): v4 supersedes v3 under the same
    # XNU_Y35A_STORAGE_FALLBACK macro (stale boot-uuid-media drop + direct
    # IOMedia UUID match). Exactly one family member may be declared.
    "patches/xnu/native-y35a-tf-emmc-root-fallback-v4.patch",
)


def fallback_v3_is_applied(provenance: dict) -> bool:
    """Require exactly one fallback-family patch to be declared and staged by digest."""
    source_patches = provenance.get("inputs", {}).get("source_diff", []) or []
    hits = []
    for candidate in FALLBACK_PATCH_FAMILY:
        candidate_suffix = "/" + candidate
        for item in source_patches:
            if (isinstance(item, dict)
                    and str(item.get("path", "")).replace("\\", "/").endswith(
                        (candidate, candidate_suffix))):
                hits.append((candidate, item))
    if len(hits) > 1:
        raise ValueError("fallback-v3 source patch is declared more than once")
    if not hits:
        return False
    relative_path, declared_item = hits[0]
    declared = [declared_item]
    patch_sha = declared[0].get("sha256")
    if (not isinstance(patch_sha, str) or len(patch_sha) != 64
            or any(ch not in "0123456789abcdef" for ch in patch_sha)):
        raise ValueError("fallback-v3 source patch has no valid SHA-256")

    basename = relative_path.rsplit("/", 1)[1]
    staged_patches = provenance.get("staging", {}).get("applied_patches", [])
    applied = [
        item for item in staged_patches
        if isinstance(item, dict)
        and staged_patch_matches(item.get("path", ""), relative_path)
        and item.get("sha256") == patch_sha
    ]
    if len(applied) != 1:
        raise ValueError("fallback-v3 source patch is not uniquely bound to staged applied patches")
    return True


def require_apfs_preroot_symbols(required_symbols: list[str], kernel_symbols: set[str]) -> list[str]:
    if (not isinstance(required_symbols, list) or not required_symbols
            or any(not isinstance(item, str) or not item for item in required_symbols)
            or len(set(required_symbols)) != len(required_symbols)):
        raise ValueError("APFS pre-root provider contract lacks linked witness symbols")
    missing = sorted(set(required_symbols) - kernel_symbols)
    if missing:
        raise ValueError("final kernel is missing APFS pre-root provider symbols: "
                         + ", ".join(missing))
    return list(required_symbols)


def verify_storage_bundle_composition(bundle: dict, bundle_root: Path, archive_path: Path, *,
                                     archive_members: list[str] | None = None,
                                     archive_member_payload: bytes | None = None) -> None:
    """Check the exact producer implementation and object-to-archive byte chain."""
    expected_implementation = {
        "scripts/ci/compile_r208_sdcard.py",
        ".github/workflows/r208-tf-validation.yml",
    }
    implementation = bundle.get("producer_implementation", {})
    if set(implementation) != expected_implementation:
        raise ValueError("storage bundle does not bind the expected producer implementation")
    for relative, expected_sha in implementation.items():
        source = REPO_ROOT / relative
        if not source.is_file() or hashlib.sha256(source.read_bytes()).hexdigest() != expected_sha:
            raise ValueError(f"storage producer implementation differs from current source: {relative}")

    composition = bundle.get("composition", {})
    if composition.get("schema_version") != 1:
        raise ValueError("storage bundle lacks a supported object-composition manifest")
    expected_paths = ["QcomSdcard/QcomSdcard-IOStorage.o", "QcomSdcc/NativeSdcc.o"]
    input_objects = composition.get("input_objects", [])
    drivers = bundle.get("drivers", [])
    if ([item.get("path") for item in input_objects] != expected_paths
            or [item.get("object_path") for item in drivers] != expected_paths):
        raise ValueError("storage composition does not bind the ordered TF/eMMC object pair")
    for index, (record, driver) in enumerate(zip(input_objects, drivers)):
        relative = Path(str(record.get("path", "")))
        if relative.is_absolute() or ".." in relative.parts:
            raise ValueError(f"storage composition object path escapes bundle at entry {index}")
        path = bundle_root / relative
        if (not path.is_file() or path.stat().st_size != record.get("size")
                or hashlib.sha256(path.read_bytes()).hexdigest() != record.get("sha256")
                or driver.get("object_sha256") != record.get("sha256")
                or driver.get("object_size") != record.get("size")):
            raise ValueError(f"storage composition input object mismatch at entry {index}")
        report_record = driver.get("compile_report", {})
        report_relative = Path(str(report_record.get("path", "")))
        if report_relative.is_absolute() or ".." in report_relative.parts:
            raise ValueError(f"storage compile report path escapes bundle at entry {index}")
        report_path = bundle_root / report_relative
        if (not report_path.is_file() or report_path.stat().st_size != report_record.get("size")
                or hashlib.sha256(report_path.read_bytes()).hexdigest() != report_record.get("sha256")):
            raise ValueError(f"storage compile report mismatch at entry {index}")
        report = json.loads(report_path.read_text())
        object_field = "combined_object" if driver.get("component") == "QcomSdcard" else "object"
        report_object = report.get(object_field, {})
        if (report.get("component") != driver.get("component")
                or report.get("source_sha256") != driver.get("source_sha256")
                or report.get("xnu_commit") != driver.get("xnu_commit")
                or report.get("iostorage_commit") != driver.get("iostorage_commit")
                or Path(str(report_object.get("path", ""))).name != relative.name
                or report_object.get("sha256") != record.get("sha256")
                or report_object.get("size") != record.get("size")):
            raise ValueError(f"storage compile report does not bind driver object at entry {index}")

    output = composition.get("output_object", {})
    output_relative = Path(str(output.get("path", "")))
    if output_relative.is_absolute() or ".." in output_relative.parts:
        raise ValueError("combined storage object path escapes bundle")
    output_path = bundle_root / output_relative
    if (not output_path.is_file() or output_path.stat().st_size != output.get("size")
            or hashlib.sha256(output_path.read_bytes()).hexdigest() != output.get("sha256")):
        raise ValueError("combined storage object bytes differ from composition manifest")
    expected_link_argv = ["xcrun", "ld", "-r", "-arch", "arm64", "-o",
                          output.get("path"), *expected_paths]
    expected_archive_argv = ["xcrun", "ar", "-rcs", bundle.get("archive", {}).get("path"),
                             output.get("path")]
    executed_link = composition.get("executed_link_argv", [])
    executed_archive = composition.get("executed_archive_argv", [])
    if (composition.get("link_argv") != expected_link_argv
            or composition.get("archive_argv") != expected_archive_argv
            or executed_link[:6] != ["xcrun", "ld", "-r", "-arch", "arm64", "-o"]
            or len(executed_link) != 9
            or not str(executed_link[6]).endswith("/StorageBundle/QcomStorage.o")
            or not str(executed_link[7]).endswith("/" + expected_paths[0])
            or not str(executed_link[8]).endswith("/" + expected_paths[1])
            or executed_archive[:3] != ["xcrun", "ar", "-rcs"]
            or len(executed_archive) != 5
            or not str(executed_archive[3]).endswith("/StorageBundle/libQcomStorage.a")
            or not str(executed_archive[4]).endswith("/StorageBundle/QcomStorage.o")):
        raise ValueError("storage object composition command does not match the bound inputs")

    if archive_members is None:
        members_result = subprocess.run(["xcrun", "ar", "-t", str(archive_path)],
                                        capture_output=True, text=True, check=False)
        if members_result.returncode:
            raise ValueError(members_result.stderr.strip() or "cannot list unified storage archive")
        archive_members = [name.rstrip("/") for name in members_result.stdout.splitlines()]
    if archive_members != composition.get("archive_members"):
        raise ValueError("unified storage archive member list differs from composition manifest")
    payload_record = composition.get("archive_payload_member", {})
    payload_members = [name for name in archive_members if not name.startswith("__.SYMDEF")]
    payload_name = str(payload_record.get("name", ""))
    if (payload_members != ["QcomStorage.o"] or payload_name != "QcomStorage.o"
            or payload_record.get("sha256") != output.get("sha256")
            or payload_record.get("size") != output.get("size")):
        raise ValueError("unified storage archive payload is not the bound combined object")
    if archive_member_payload is None:
        with tempfile.TemporaryDirectory() as extract_dir:
            payload_result = subprocess.run(["xcrun", "ar", "-x", str(archive_path), payload_name],
                                            cwd=extract_dir, capture_output=True, check=False)
            if payload_result.returncode:
                raise ValueError(payload_result.stderr.decode(errors="replace")
                                 or "cannot extract combined object from unified archive")
            extracted_path = Path(extract_dir) / payload_name.rstrip("/")
            if not extracted_path.is_file():
                raise ValueError("ar extraction did not emit the selected combined object")
            archive_member_payload = extracted_path.read_bytes()
    normalized_payload, extraction_record = normalize_ar_member_payload(
        archive_path, payload_name, archive_member_payload,
        output.get("size"), output.get("sha256"))
    if payload_record.get("extraction") != extraction_record:
        raise ValueError("archive payload extraction metadata differs from the bound manifest")
    if (len(normalized_payload) != output.get("size")
            or hashlib.sha256(normalized_payload).hexdigest() != output.get("sha256")):
        raise ValueError("archive QcomStorage.o payload differs from the bound combined object")


def verify(kernel: Path, provenance_path: Path, driver_manifest_path: Path,
           staged_source_path: Path, *, nm_symbols: set[str] | None = None,
           archive_symbols: set[str] | None = None,
           archive_members: list[str] | None = None,
           archive_member_payload: bytes | None = None) -> dict:
    kernel = kernel.resolve(strict=True)
    provenance_path = provenance_path.resolve(strict=True)
    driver_manifest_path = driver_manifest_path.resolve(strict=True)
    staged_source_path = staged_source_path.resolve(strict=True)
    provenance = json.loads(provenance_path.read_text())
    driver_manifest = json.loads(driver_manifest_path.read_text())

    if provenance.get("status") not in {"prepared", "running", "failed", "complete"}:
        raise ValueError(f"unexpected native build terminal status: {provenance.get('status')!r}")
    if provenance.get("source_identity", {}).get("commit") != "494ffe1c29d37ca720c37328feb83069c9641b67":
        raise ValueError("kernel provenance does not bind pinned XNU 4903 source")
    if provenance.get("build_profile", {}).get("y35a_a53") is not True:
        raise ValueError("kernel was not built with Y35A A53 profile")
    if "-DXNU_Y35A_A53=1" not in provenance.get("build_profile", {}).get("other_cflags", []):
        raise ValueError("Y35A A53 macro is absent from recorded build flags")
    phase_a_enabled = provenance.get("build_profile", {}).get("phase_a_amfi") is True
    phase_a_macro_enabled = "-DXNU_Y35A_PHASE_A_AMFI=1" in provenance.get(
        "build_profile", {}).get("other_cflags", [])
    if phase_a_enabled != phase_a_macro_enabled:
        raise ValueError("Phase-A AMFI profile and compile flag disagree")
    build_profile = provenance.get("build_profile", {})
    linked_driver_flags = set(build_profile.get("other_cflags", []))
    if not {"-DXNU_NATIVE_SDCC=1", "-DXNU_NATIVE_SDCARD=1"}.issubset(linked_driver_flags):
        raise ValueError("native build omitted one or more storage-driver personality defines")
    personality_source = staged_source_path / "iokit/KernelConfigTables.cpp"
    if not personality_source.is_file():
        raise ValueError("staged XNU source lacks the storage personality table")
    personality_text = personality_source.read_text(errors="replace")
    if "NativeSdcc" not in personality_text or "NativeSdcard" not in personality_text:
        raise ValueError("staged kernel personalities do not register both storage drivers")
    fallback_v3_present = fallback_v3_is_applied(provenance)
    fallback_macro = "-DXNU_Y35A_STORAGE_FALLBACK=1"
    if fallback_v3_present and (
            build_profile.get("y35a_storage_fallback") is not True
            or fallback_macro not in build_profile.get("other_cflags", [])):
        raise ValueError("fallback-v3 source patch is present but its build macro is not enabled")
    if not fallback_v3_present and (
            build_profile.get("y35a_storage_fallback") is True
            or fallback_macro in build_profile.get("other_cflags", [])):
        raise ValueError("fallback build macro is enabled without the fallback-v3 source patch")
    applied_patches = provenance.get("staging", {}).get("applied_patches", [])
    # exp-31 vendored slices: patch application and activation flag must
    # agree in both directions (same discipline as the fallback-v3 macro).
    vendor_slices = []
    for label, relative, flag, profile_key, symbols in (
        ("minicrypto", "patches/xnu/native-y35a-minicrypto-v1.patch",
         "-DXNU_NATIVE_MINICRYPTO=1", "native_minicrypto",
         {"_y35a_minicrypto_init", "_mc_md5_di"}),
        ("HFS root", "patches/xnu/native-y35a-hfs-root-v1.patch",
         "-DXNU_NATIVE_HFS=1", "native_hfs",
         {"_hfs_vfsops", "_y35a_hfs_register"}),
        ("miniamfi", "patches/xnu/native-y35a-miniamfi-v1.patch",
         "-DXNU_NATIVE_MINIAMFI=1", "native_miniamfi",
         {"_miniamfi_entitlement_boolean", "_miniamfi_entitlement_present"}),
        ("trust_cache", "patches/xnu/native-y35a-trustcache-runtime-4903-v1.patch",
         "-DXNU_NATIVE_TRUST_CACHE=1", "native_trust_cache",
         {"_trust_cache_init", "_lookup_in_static_trust_cache",
          "_lookup_in_trust_cache_module", "_y35a_trust_cache_reject_reason"}),
        # exp47: statically force-loaded libpthread-330.250.2; registration entry must link.
        ("libpthread", "patches/xnu/native-y35a-libpthread-static-register-v1.patch",
         "-DXNU_Y35A_LIBPTHREAD=1", "native_libpthread",
         {"_pthread_start"}),
    ):
        suffix = "/" + relative
        declared = [item for item in provenance.get("inputs", {}).get("source_diff", [])
                    if isinstance(item, dict)
                    and str(item.get("path", "")).replace("\\", "/").endswith((relative, suffix))]
        if len(declared) > 1:
            raise ValueError(f"{label} slice patch is declared more than once")
        present = False
        if declared:
            patch_sha = declared[0].get("sha256")
            applied = [item for item in applied_patches
                       if isinstance(item, dict)
                       and staged_patch_matches(item.get("path", ""), relative)
                       and item.get("sha256") == patch_sha]
            if len(applied) != 1:
                raise ValueError(f"{label} slice patch is not uniquely bound to staged applied patches")
            present = True
        enabled = (build_profile.get(profile_key) is True
                   and flag in build_profile.get("other_cflags", []))
        if present and not enabled:
            raise ValueError(f"{label} slice patch is present but its activation flag is not enabled")
        if enabled and not present:
            raise ValueError(f"{label} slice activation flag is enabled without its source patch")
        if present:
            vendor_slices.append((label, symbols))
    prelink_relative = "patches/xnu/native-y35a-prelink-abi-v1.patch"
    prelink_suffix = "/" + prelink_relative
    prelink_patch = next((item for item in applied_patches
                          if str(item.get("path", "")).replace("\\", "/").endswith(
                              (prelink_relative, prelink_suffix))), None)
    prelink_symbols = {
        "_kalloc_sparse_prelink_index_version",
        "_native_prelink_security_init_version",
    }
    # exp-30b fourth piece (design rev6.9 section 2 / run plan Rulings 2-4):
    # when this build records a source_provenance input (run_native_build.py
    # forwards the selected manifest's source_provenance to the builder), the
    # expected in-repo provenance is resolved from that record, never a fixed
    # fallback-v3 file. Containment, staged-copy sha closure and content
    # contracts stay. Builds without the record keep the legacy fixed pin.
    source_provenance_input = provenance.get("inputs", {}).get("source_provenance", {})
    recorded_provenance_path = source_provenance_input.get("path")
    if recorded_provenance_path is None:
        source_provenance_path = REPO_ROOT / "ci/native-source-provenance.r208-fallback-v3.json"
    else:
        if not isinstance(recorded_provenance_path, str) or not recorded_provenance_path:
            raise ValueError("native build provenance lacks its recorded source_provenance input path")
        source_provenance_path = Path(recorded_provenance_path)
        if not source_provenance_path.is_absolute():
            source_provenance_path = REPO_ROOT / source_provenance_path
        source_provenance_path = source_provenance_path.resolve()
        try:
            source_provenance_path.relative_to(REPO_ROOT.resolve())
        except ValueError:
            raise ValueError(
                "native build source_provenance path escapes repository root: "
                f"{recorded_provenance_path}") from None
        if not source_provenance_path.is_file():
            raise ValueError("native build source_provenance file is missing from the repository: "
                             f"{recorded_provenance_path}")
    source_provenance = json.loads(source_provenance_path.read_text())
    phase_a_contract = None
    apfs_preroot_contract = None
    data_mount_contract = None
    if phase_a_enabled:
        source_provenance_input = provenance.get("inputs", {}).get("source_provenance", {})
        source_provenance_copy = Path(provenance.get("run_root", "")) / "inputs/source-provenance.json"
        expected_source_provenance_sha = source_provenance_input.get("sha256")
        if (not source_provenance_copy.is_file() or not expected_source_provenance_sha
                or hashlib.sha256(source_provenance_copy.read_bytes()).hexdigest()
                != expected_source_provenance_sha
                or hashlib.sha256(source_provenance_copy.read_bytes()).hexdigest()
                != hashlib.sha256(source_provenance_path.read_bytes()).hexdigest()):
            raise ValueError("Phase-A source provenance snapshot does not match its pinned bytes")
        staged_source_provenance = json.loads(source_provenance_copy.read_text())
        phase_a_contract = staged_source_provenance.get("phase_a_amfi")
        if not isinstance(phase_a_contract, dict):
            raise ValueError("Phase-A profile is enabled without a source-bound policy contract")
        native_manifest_patches = staged_source_provenance.get("patches", [])
        phase_patch_records = [item for item in native_manifest_patches
                               if item.get("path") == phase_a_contract.get("patch")
                               and item.get("sha256") == phase_a_contract.get("patch_sha256")]
        if len(phase_patch_records) != 1:
            raise ValueError("Phase-A patch is not uniquely pinned by source provenance")
        if source_provenance.get("phase_a_amfi") != phase_a_contract:
            raise ValueError("Phase-A AMFI contract differs between manifest and source provenance")
        apfs_preroot_contract = staged_source_provenance.get("apfs_preroot_provider")
        if (not isinstance(apfs_preroot_contract, dict)
                or source_provenance.get("apfs_preroot_provider") != apfs_preroot_contract
                or apfs_preroot_contract.get("version") != 2
                or apfs_preroot_contract.get("status") !=
                "source-bound-fail-closed-native-candidate"
                or apfs_preroot_contract.get("required_boot_argument") != "y35a-apfs-root=1"
                or apfs_preroot_contract.get("failure_policy") != "panic-before-root-selection"):
            raise ValueError("APFS pre-root provider contract is not the pinned fail-closed v2 form")
        data_mount_contract = staged_source_provenance.get("data_mount")
        if (not isinstance(data_mount_contract, dict)
                or source_provenance.get("data_mount") != data_mount_contract
                or data_mount_contract.get("version") != 2
                or data_mount_contract.get("status") != "source-bound-native-candidate"
                or data_mount_contract.get("patch") !=
                "patches/xnu/native-y35a-data-mount-v2.patch"
                or data_mount_contract.get("resolver_symbol") !=
                "_native_y35a_resolve_apfs_volume"
                or data_mount_contract.get("mount_symbol") !=
                "_native_y35a_mount_data_before_launchd"
                or data_mount_contract.get("failure_policy") != "panic-before-launchd"):
            raise ValueError("Data mount contract is not the pinned fail-closed native form")
        data_patch_path = data_mount_contract.get("patch")
        data_patch_sha = data_mount_contract.get("patch_sha256")
        data_patch_records = [item for item in staged_source_provenance.get("patches", [])
                              if item.get("path") == data_patch_path
                              and item.get("sha256") == data_patch_sha]
        declared_data_patches = [
            item for item in provenance.get("inputs", {}).get("source_diff", [])
            if isinstance(item, dict)
            and str(item.get("path", "")).replace("\\", "/").endswith(str(data_patch_path))
            and item.get("sha256") == data_patch_sha
        ]
        staged_data_patches = [
            item for item in provenance.get("staging", {}).get("applied_patches", [])
            if isinstance(item, dict)
            and staged_patch_matches(item.get("path", ""), str(data_patch_path))
            and item.get("sha256") == data_patch_sha
        ]
        if (len(data_patch_records) != 1 or len(declared_data_patches) != 1
                or len(staged_data_patches) != 1):
            raise ValueError("Data mount patch is not uniquely bound to the staged native source")
        provider_patch_path = apfs_preroot_contract.get("patch")
        provider_patch_sha = apfs_preroot_contract.get("patch_sha256")
        provider_patch_records = [item for item in staged_source_provenance.get("patches", [])
                                  if item.get("path") == provider_patch_path
                                  and item.get("sha256") == provider_patch_sha]
        declared_provider_patches = [
            item for item in provenance.get("inputs", {}).get("source_diff", [])
            if isinstance(item, dict)
            and str(item.get("path", "")).replace("\\", "/").endswith(str(provider_patch_path))
            and item.get("sha256") == provider_patch_sha
        ]
        staged_provider_patches = [
            item for item in provenance.get("staging", {}).get("applied_patches", [])
            if isinstance(item, dict)
            and staged_patch_matches(item.get("path", ""), str(provider_patch_path))
            and item.get("sha256") == provider_patch_sha
        ]
        if (len(provider_patch_records) != 1 or len(declared_provider_patches) != 1
                or len(staged_provider_patches) != 1):
            raise ValueError("APFS provider v2 patch is not uniquely bound to the staged native source")
        if "-DXNU_Y35A_PHASE_A_AMFI=1" not in linked_driver_flags:
            raise ValueError("Phase-A AMFI profile macro is absent from recorded build flags")
        # Dual-form contract (order-39 miniamfi swap): the legacy PID1 stub
        # form stays verbatim for exp-30b-era builds; the swap form binds
        # the daemon-launch semantics (allow-all 0x1ff, adhoc platform-bit
        # grant through the nine-argument signature hook) and must carry
        # the vendored entitlements slice macro in the same build.
        miniamfi_swap = phase_a_contract.get("status") == "miniamfi-swap-source-bound"
        if miniamfi_swap:
            if (phase_a_contract.get("version") != 2
                    or phase_a_contract.get("policy_name") != "AMFI"
                    or phase_a_contract.get("allowed_pid") != "any"
                    or phase_a_contract.get("allowed_request") != [90, 96, 102]
                    or phase_a_contract.get("output_flags") != 511
                    or phase_a_contract.get("adhoc_platform_binary_grant") is not True
                    or phase_a_contract.get("other_requests") != "ENOPOLICY"
                    or phase_a_contract.get("vnode_signature_bypass") is not False
                    or phase_a_contract.get("trustcache_or_ppl_implementation") is not (build_profile.get("native_trust_cache") is True)
                    or phase_a_contract.get("original_amfi_kext_selected_for_prelink") is not False
                    or phase_a_contract.get("device_run_allowed") is not False):
                raise ValueError("miniamfi swap contract exceeds its bounded source-bound scope")
            if "-DXNU_NATIVE_MINIAMFI=1" not in linked_driver_flags:
                raise ValueError("miniamfi swap contract is recorded without the vendored entitlements macro")
        elif (phase_a_contract.get("status") != "phase-a-hack-source-bound"
                or phase_a_contract.get("policy_name") != "AMFI"
                or phase_a_contract.get("allowed_pid") != 1
                or phase_a_contract.get("allowed_request") != 90
                or phase_a_contract.get("output_flags") != 255
                or phase_a_contract.get("other_requests") != "ENOPOLICY"
                or phase_a_contract.get("vnode_signature_bypass") is not False
                or phase_a_contract.get("trustcache_or_ppl_implementation") is not False
                or phase_a_contract.get("original_amfi_kext_selected_for_prelink") is not False
                or phase_a_contract.get("device_run_allowed") is not False):
            raise ValueError("Phase-A AMFI contract exceeds its explicitly bounded HACK scope")
        phase_patch_path = phase_a_contract.get("patch")
        phase_patch_sha = phase_a_contract.get("patch_sha256")
        phase_patch = Path(str(phase_patch_path))
        if (phase_patch.is_absolute() or ".." in phase_patch.parts
                or not phase_patch_sha or len(phase_patch_sha) != 64):
            raise ValueError("Phase-A AMFI patch identity is invalid")
        ordered_phase_patches = [item for item in native_manifest_patches
                                 if item.get("path") == phase_patch_path
                                 and item.get("sha256") == phase_patch_sha]
        if len(ordered_phase_patches) != 1:
            raise ValueError("Phase-A AMFI patch is not uniquely bound by the native manifest")
        declared_phase_patches = [
            item for item in provenance.get("inputs", {}).get("source_diff", [])
            if isinstance(item, dict)
            and str(item.get("path", "")).replace("\\", "/").endswith(str(phase_patch_path))
            and item.get("sha256") == phase_patch_sha
        ]
        staged_phase_patches = [
            item for item in provenance.get("staging", {}).get("applied_patches", [])
            if isinstance(item, dict)
            and staged_patch_matches(item.get("path", ""), str(phase_patch_path))
            and item.get("sha256") == phase_patch_sha
        ]
        if len(declared_phase_patches) != 1 or len(staged_phase_patches) != 1:
            raise ValueError("Phase-A AMFI patch is not uniquely bound to the staged native source")
        policy_source = staged_source_path / "bsd/kern/kern_phase_a_amfi.c"
        startup_source = staged_source_path / "osfmk/kern/startup.c"
        if not policy_source.is_file() or not startup_source.is_file():
            raise ValueError("staged XNU source lacks the Phase-A AMFI implementation or init callsite")
        policy_text = policy_source.read_text(errors="replace")
        startup_text = startup_source.read_text(errors="replace")
        initmach_offset = startup_text.find("mac_policy_initmach();")
        phase_init_offset = startup_text.find("y35a_phase_a_amfi_init();", initmach_offset)
        if (initmach_offset < 0 or phase_init_offset < 0
                or startup_text.count("y35a_phase_a_amfi_init();") != 1
                or phase_init_offset <= initmach_offset):
            raise ValueError("Phase-A AMFI registration is not called exactly once after mac_policy_initmach")
        if miniamfi_swap:
            for required in (
                    "call != Y35A_MINIAMFI_CHECK_DYLD_POLICY",
                    "return ENOPOLICY;",
                    "uint64_t output = Y35A_MINIAMFI_DYLD_OUTPUT_ALLOW_ALL;",
                    "#define Y35A_MINIAMFI_DYLD_OUTPUT_ALLOW_ALL  0x1ffULL",
                    ".mpo_vnode_check_signature = y35a_phase_a_amfi_vnode_check_signature",
                    "*cs_flags |= CS_PLATFORM_BINARY;",
                    '.mpc_name = "AMFI"',
                    "mac_policy_register(&y35a_phase_a_amfi_conf"):
                if required not in policy_text:
                    raise ValueError(f"miniamfi swap source lacks bounded behavior: {required}")
            if "proc_pid(p) != 1" in policy_text:
                raise ValueError("miniamfi swap source still gates the dyld answer to PID 1")
            if policy_text.count('.mpc_name = "AMFI"') != 1:
                raise ValueError("miniamfi swap source registers AMFI more than once")
        else:
            for required in (
                    "proc_pid(p) != 1",
                    "call != Y35A_PHASE_A_AMFI_DYLD_POLICY",
                    "return ENOPOLICY;",
                    "uint64_t output = 0xff;",
                    '.mpc_name = "AMFI"',
                    "mac_policy_register(&y35a_phase_a_amfi_conf"):
                if required not in policy_text:
                    raise ValueError(f"Phase-A AMFI source lacks bounded behavior: {required}")
            if "mpo_vnode_check_signature" in policy_text or "CS_PLATFORM_BINARY" in policy_text:
                raise ValueError("Phase-A AMFI source contains an out-of-scope vnode/platform bypass")
    if not provenance.get("staged_inputs", {}).get("source_tree_after_compatibility_sha256"):
        raise ValueError("final staged source tree hash is missing")
    if staged_source_path != Path(provenance.get("run_root", ""), "src").resolve(strict=True):
        raise ValueError("static verifier source root is not the staged source for this build")
    if tree_sha256(staged_source_path) != provenance["staged_inputs"]["source_tree_after_compatibility_sha256"]:
        raise ValueError("staged XNU tree bytes differ from build provenance")
    diff = provenance.get("staged_inputs", {}).get("source_compatibility_diff", {})
    if not diff.get("sha256") or not isinstance(diff.get("bytes"), int):
        raise ValueError("staged source compatibility diff is not bound")
    diff_path = Path(provenance["run_root"]) / "inputs/staged-source-compatibility.diff"
    if (not diff_path.is_file() or diff_path.stat().st_size != diff["bytes"]
            or hashlib.sha256(diff_path.read_bytes()).hexdigest() != diff["sha256"]):
        raise ValueError("staged source compatibility diff does not match its provenance")

    steps = {step.get("name"): step for step in provenance.get("steps", [])}
    for name in ("installhdrs", "build"):
        if steps.get(name, {}).get("status") != "passed" or steps[name].get("exit_code") != 0:
            raise ValueError(f"native build step {name} is not recorded as passed")

    artifact = provenance.get("kernel_artifact", {})
    digest = hashlib.sha256(kernel.read_bytes()).hexdigest()
    if artifact.get("sha256") != digest or artifact.get("bytes") != kernel.stat().st_size:
        raise ValueError("kernel bytes do not match build provenance")
    image = kernel.read_bytes()
    layout = parse_macho(image)

    integration = provenance.get("driver_integration", {})
    if integration.get("status") != "passed":
        raise ValueError("build provenance does not contain a passed storage-driver link gate")
    input_archives = provenance.get("inputs", {}).get("driver_archives", [])
    drivers = driver_manifest.get("drivers")
    if isinstance(drivers, list):
        expected_driver_contract = [
            ("QcomSdcard", "tf-storage", {
                "_native_sdcard_probe_bound", "_native_sdcard_started", "_native_sdcard_ready"}),
            ("QcomSdcc", "userdata-window", {
                "_native_sdcc_probe_bound", "_native_sdcc_started", "_native_sdcc_store_attached"}),
        ]
        actual_driver_contract = [
            (item.get("component"), item.get("role"), set(item.get("required_symbols", [])))
            for item in drivers
        ]
        if actual_driver_contract != expected_driver_contract:
            raise ValueError("driver bundle does not bind the exact R208 TF/eMMC symbol contracts")
        archive_record = driver_manifest.get("archive", {})
        archive_rel = Path(str(archive_record.get("path", "")))
        if archive_rel.is_absolute() or ".." in archive_rel.parts:
            raise ValueError("unified storage archive path escapes its bound bundle")
        archive_path = driver_manifest_path.parent / archive_rel
        if not archive_path.is_file():
            raise ValueError("unified storage archive is missing from its bundle")
        archive_sha = hashlib.sha256(archive_path.read_bytes()).hexdigest()
        if (archive_sha != archive_record.get("sha256")
                or archive_path.stat().st_size != archive_record.get("size")):
            raise ValueError("unified storage archive bytes differ from the bundle manifest")
        archive_result = subprocess.run(["xcrun", "nm", "-u", str(archive_path)],
                                        capture_output=True, text=True, check=False)
        if archive_result.returncode:
            raise ValueError(archive_result.stderr.strip() or "storage archive nm failed")
        reserved = sorted(line.strip() for line in archive_result.stdout.splitlines() if "_RESERVED" in line)
        if reserved:
            raise ValueError("unified storage archive imports reserved KEXT ABI slots: " + ", ".join(reserved))
        if archive_symbols is None:
            defined_result = subprocess.run(["xcrun", "nm", "-g", "-j", str(archive_path)],
                                            capture_output=True, text=True, check=False)
            if defined_result.returncode:
                raise ValueError(defined_result.stderr.strip() or "storage archive symbol inventory failed")
            archive_symbols = set(defined_result.stdout.splitlines())
        required_archive_symbols = set().union(*(item[2] for item in expected_driver_contract))
        missing_archive_symbols = sorted(required_archive_symbols - archive_symbols)
        if missing_archive_symbols:
            raise ValueError("unified storage archive lacks required driver symbols: "
                             + ", ".join(missing_archive_symbols))
        if not isinstance(integration.get("drivers"), list) or len(integration["drivers"]) != len(drivers):
            raise ValueError("build provenance does not contain every storage-driver role")
        archive_expected = archive_record.get("sha256")
        if (len(input_archives) != 1 or input_archives[0].get("sha256") != archive_expected):
            raise ValueError("kernel build did not consume the unified storage archive")
        consumed_archive_name = Path(str(input_archives[0].get("path", ""))).name
        if consumed_archive_name and consumed_archive_name != archive_record.get("name"):
            raise ValueError("kernel build consumed a storage archive other than the bound unified bundle")
        verify_storage_bundle_composition(
            driver_manifest, driver_manifest_path.parent, archive_path,
            archive_members=archive_members, archive_member_payload=archive_member_payload)
        if (not archive_expected or integration.get("archive_sha256") != archive_expected
                or integration.get("components") != [item.get("component") for item in drivers]):
            raise ValueError("kernel integration does not bind the unified archive and ordered components")
        for index, (driver, linked) in enumerate(zip(drivers, integration["drivers"])):
            if (linked.get("archive_sha256") != archive_expected
                    or linked.get("component") != driver.get("component")
                    or linked.get("role") != driver.get("role")
                    or linked.get("force_load") is not True
                    or linked.get("required_symbols") != driver.get("required_symbols")
                    or linked.get("status") != "passed"
                    or linked.get("missing_symbols") != []):
                raise ValueError(f"kernel build did not consume verified driver bundle entry {index}")
    else:
        if (integration.get("role") != "tf-storage" or integration.get("force_load") is not True
                or integration.get("missing_symbols") != []):
            raise ValueError("build provenance does not contain a passed TF-storage force-load gate")
        archive_expected = driver_manifest.get("archive", {}).get("sha256")
        if len(input_archives) != 1 or input_archives[0].get("sha256") != archive_expected:
            raise ValueError("kernel build did not consume the archive bound by driver manifest")
        consumed_archive_name = Path(str(input_archives[0].get("path", ""))).name
        bound_archive_name = driver_manifest.get("archive", {}).get("name")
        if consumed_archive_name and bound_archive_name and consumed_archive_name != bound_archive_name:
            raise ValueError("kernel build consumed an archive other than the manifest-bound driver archive")
    driver_manifest_input = provenance.get("inputs", {}).get("driver_manifest", {})
    if driver_manifest_input.get("sha256") != hashlib.sha256(driver_manifest_path.read_bytes()).hexdigest():
        raise ValueError("driver manifest differs from the native build input snapshot")

    if nm_symbols is None:
        result = subprocess.run(["xcrun", "nm", "-g", "-j", str(kernel)],
                                capture_output=True, text=True, check=False)
        if result.returncode:
            raise ValueError(result.stderr.strip() or "xcrun nm failed")
        nm_symbols = set(result.stdout.splitlines())
    if phase_a_contract is not None:
        required_phase_a_symbols = {
            "_y35a_phase_a_amfi_init",
            "_y35a_phase_a_amfi_syscall",
            "_mac_policy_register",
        }
        # The vnode signature hook is static in the shell (no nm symbol);
        # its linkage is covered by the vendored entitlement symbols in the
        # miniamfi vendor slice check below.
        missing_phase_a_symbols = sorted(required_phase_a_symbols - nm_symbols)
        if missing_phase_a_symbols:
            raise ValueError("final kernel is missing Phase-A AMFI symbols: "
                             + ", ".join(missing_phase_a_symbols))
    apfs_preroot_symbols: list[str] = []
    if apfs_preroot_contract is not None:
        apfs_preroot_symbols = require_apfs_preroot_symbols(
            apfs_preroot_contract.get("required_symbols"), nm_symbols)
    data_mount_symbols: list[str] = []
    if data_mount_contract is not None:
        required_data_symbols = {
            "_native_y35a_resolve_apfs_volume",
            "_native_y35a_mount_data_before_launchd",
        }
        missing_data_symbols = sorted(required_data_symbols - nm_symbols)
        if missing_data_symbols:
            raise ValueError("final kernel is missing Data mount symbols: "
                             + ", ".join(missing_data_symbols))
        data_mount_symbols = sorted(required_data_symbols)
    for label, symbols in vendor_slices:
        missing_vendor = sorted(symbols - nm_symbols)
        if missing_vendor:
            raise ValueError(f"final kernel is missing {label} slice symbols: "
                             + ", ".join(missing_vendor))
    if prelink_patch is not None:
        patch_sha = prelink_patch.get("sha256")
        if patch_sha != "558deb072e71a66501354e7d1bbfe1321e662ca081a12a0c0fe62cdc1eb69c41":
            raise ValueError("prelink ABI patch has an unexpected SHA-256")
        missing_prelink = sorted(prelink_symbols - nm_symbols)
        if missing_prelink:
            raise ValueError("final kernel is missing prelink ABI symbols: "
                             + ", ".join(missing_prelink))
    if isinstance(drivers, list):
        symbol_results = []
        for driver in drivers:
            required = set(driver.get("required_symbols", []))
            missing = sorted(required - nm_symbols)
            if not required or missing:
                raise ValueError(f"final kernel is missing {driver.get('role')} symbols: "
                                 + ", ".join(missing))
            symbol_results.append({"component": driver["component"], "role": driver["role"],
                                   "required_symbols": sorted(required), "missing_symbols": []})
    else:
        required = set(integration.get("required_symbols", []))
        missing = sorted(required - nm_symbols)
        if not required or missing:
            raise ValueError("final kernel is missing TF-storage symbols: " + ", ".join(missing))
        symbol_results = [{"role": integration["role"], "required_symbols": sorted(required),
                           "missing_symbols": []}]

    return {
        "ok": True,
        "kernel_sha256": digest,
        "kernel_bytes": kernel.stat().st_size,
        "mach_o": {"cputype": 0x0100000C, "filetype": 2,
                   "base": hex(layout["base"]), "entry": hex(layout["entry"])},
        "xnu_commit": provenance["source_identity"]["commit"],
        "driver_archive_sha256": archive_expected,
        "driver_symbols": symbol_results,
        "missing_driver_symbols": [],
        "phase_a_amfi": (dict({
            "kind": phase_a_contract["status"],
            "patch_sha256": phase_a_contract["patch_sha256"],
            "policy_name": phase_a_contract["policy_name"],
            "allowed_pid": phase_a_contract["allowed_pid"],
            "allowed_request": phase_a_contract["allowed_request"],
            "output_flags": phase_a_contract["output_flags"],
            "other_requests": phase_a_contract["other_requests"],
            "vnode_signature_bypass": False,
            "trustcache_or_ppl_implementation": (build_profile.get("native_trust_cache") is True),
            "runtime_qualified": False,
        }, **({"adhoc_platform_binary_grant": True} if miniamfi_swap else {}))
            if phase_a_contract is not None else None),
        "apfs_preroot_provider": ({
            "version": apfs_preroot_contract["version"],
            "status": "linked-symbols-present-source-failure-gate-passed",
            "patch_sha256": apfs_preroot_contract["patch_sha256"],
            "required_boot_argument": apfs_preroot_contract["required_boot_argument"],
            "failure_policy": apfs_preroot_contract["failure_policy"],
            "symbols": apfs_preroot_symbols,
            "runtime_qualified": False,
        } if apfs_preroot_contract is not None else None),
        "data_mount": ({
            "version": data_mount_contract.get("version", 1),
            "status": "linked-symbols-present-source-failure-gate-passed",
            "patch_sha256": data_mount_contract["patch_sha256"],
            "resolver_symbol": data_mount_contract["resolver_symbol"],
            "mount_symbol": data_mount_contract["mount_symbol"],
            "symbols": data_mount_symbols,
            "mountpoint": data_mount_contract["mountpoint"],
            "failure_policy": data_mount_contract["failure_policy"],
            "runtime_qualified": False,
        } if data_mount_contract is not None else None),
        "prelink_abi": ({"version": 1, "symbols": sorted(prelink_symbols),
                         "missing_symbols": []} if prelink_patch is not None else None),
        "native_steps": {name: steps[name]["status"] for name in ("installhdrs", "build")},
        "staged_source_sha256": provenance["staged_inputs"]["source_tree_after_compatibility_sha256"],
    }


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--kernel", type=Path, required=True)
    parser.add_argument("--provenance", type=Path, required=True)
    parser.add_argument("--driver-manifest", type=Path, required=True)
    parser.add_argument("--staged-source", type=Path, required=True)
    args = parser.parse_args()
    try:
        result = verify(args.kernel, args.provenance, args.driver_manifest, args.staged_source)
    except (OSError, ValueError, KeyError, json.JSONDecodeError) as error:
        print(json.dumps({"ok": False, "failure": str(error)}, indent=2))
        return 1
    print(json.dumps(result, indent=2, sort_keys=True))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
