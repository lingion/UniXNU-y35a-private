#!/usr/bin/env python3
"""Compile one R208 storage driver against an exact public XNU checkout.

The R208 workflow invokes this producer once for each storage component and
combines the resulting manifests into one hash-bound storage-driver bundle.
"""
from __future__ import annotations

import argparse
import datetime
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import shutil


def normalize_ar_timestamps(path: Path) -> None:
    data = bytearray(path.read_bytes())
    if data[:8] != b"!<arch>\n":
        raise SystemExit(f"not an ar archive: {path}")
    offset = 8
    while offset < len(data):
        if offset + 60 > len(data) or data[offset + 58:offset + 60] != b"`\n":
            raise SystemExit(f"malformed ar member header at {offset}: {path}")
        size = int(bytes(data[offset + 48:offset + 58]).decode("ascii").strip())
        data[offset + 16:offset + 28] = b"0           "
        offset += 60 + size + (size & 1)
    if offset != len(data):
        raise SystemExit(f"ar archive has invalid trailing bytes: {path}")
    path.write_bytes(data)


def embedded_kext_abi_probe_source() -> str:
    return (
        "#include <libkern/c++/OSMetaClass.h>\n"
        "#if !defined(CONFIG_EMBEDDED) || CONFIG_EMBEDDED != 1\n"
        "#error CONFIG_EMBEDDED must match the embedded XNU kernel\n"
        "#endif\n"
        "static_assert(APPLE_KEXT_VTABLE_PADDING == 0, \"KEXT vtable padding mismatch\");\n"
        "static_assert(APPLE_KEXT_ALIGN_CONTAINERS == 1, \"KEXT container alignment mismatch\");\n"
    )


def sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def _ar_member_record(archive_path: Path, wanted_name: str) -> tuple[bytes, dict]:
    archive = archive_path.read_bytes()
    if archive[:8] != b"!<arch>\n":
        raise ValueError("unified storage output is not an ar archive")
    offset = 8
    matches: list[tuple[bytes, dict]] = []
    while offset < len(archive):
        header = archive[offset:offset + 60]
        if len(header) != 60 or header[58:60] != b"`\n":
            raise ValueError(f"malformed ar member header at offset {offset}")
        size_field = header[48:58].strip(b" ")
        if not size_field or any(byte < ord("0") or byte > ord("9") for byte in size_field):
            raise ValueError(f"invalid ar member size at offset {offset}")
        declared_size = int(size_field.decode("ascii"))
        if declared_size < 0:
            raise ValueError(f"negative ar member size at offset {offset}")
        payload_start = offset + 60
        payload_end = payload_start + declared_size
        if payload_end > len(archive):
            raise ValueError(f"truncated ar member at offset {offset}")
        name_field = header[:16]
        try:
            encoded_name = name_field.decode("ascii").rstrip(" ")
        except UnicodeDecodeError as error:
            raise ValueError(f"invalid non-ASCII ar member name at offset {offset}") from error
        record = archive[payload_start:payload_end]
        if encoded_name.startswith("#1/"):
            try:
                embedded_name_bytes = int(encoded_name[3:])
            except ValueError as error:
                raise ValueError(f"invalid BSD ar extended name at offset {offset}") from error
            if embedded_name_bytes > declared_size:
                raise ValueError(f"BSD ar name exceeds member size at offset {offset}")
            raw_embedded_name = record[:embedded_name_bytes]
            name_bytes = raw_embedded_name.rstrip(b"\0")
            if b"\0" in name_bytes or raw_embedded_name != name_bytes.ljust(embedded_name_bytes, b"\0"):
                raise ValueError(f"invalid BSD ar member name padding at offset {offset}")
            try:
                record_name = name_bytes.decode("utf-8")
            except UnicodeDecodeError as error:
                raise ValueError(f"invalid BSD ar member name at offset {offset}") from error
            content = record[embedded_name_bytes:]
            name_format = "bsd-extended"
        else:
            embedded_name_bytes = 0
            record_name = encoded_name[:-1] if encoded_name.endswith("/") else encoded_name
            content = record
            name_format = "short"
        if record_name == wanted_name:
            matches.append((content, {
                "name_format": name_format,
                "embedded_name_bytes": embedded_name_bytes,
                "declared_member_size": declared_size,
                "raw_member_payload_size": len(content),
            }))
        next_offset = payload_end + (declared_size & 1)
        if next_offset <= offset:
            raise ValueError(f"ar member parser did not advance at offset {offset}")
        offset = next_offset
        if offset > len(archive):
            raise ValueError("truncated ar alignment byte")
    if offset != len(archive):
        raise ValueError("ar archive has invalid trailing bytes")
    if len(matches) != 1:
        raise ValueError(f"archive must contain exactly one {wanted_name} record")
    return matches[0]


def validate_ar_extraction_metadata(metadata: object, expected_size: int) -> dict:
    if not isinstance(metadata, dict):
        raise ValueError("archive payload extraction metadata is required")
    name_format = metadata.get("name_format")
    embedded_name_bytes = metadata.get("embedded_name_bytes")
    declared_member_size = metadata.get("declared_member_size")
    raw_size = metadata.get("raw_member_payload_size")
    policy = metadata.get("policy")
    normalized_size = metadata.get("normalized_payload_size")
    trimmed_hex = metadata.get("trimmed_padding_hex")
    if (name_format not in {"short", "bsd-extended"}
            or type(embedded_name_bytes) is not int or embedded_name_bytes < 0
            or type(declared_member_size) is not int or declared_member_size <= 0
            or type(raw_size) is not int or raw_size <= 0
            or type(expected_size) is not int or expected_size <= 0
            or type(normalized_size) is not int
            or declared_member_size != embedded_name_bytes + raw_size
            or normalized_size != expected_size):
        raise ValueError("archive extraction metadata has an inconsistent member size/name record")
    exact = (policy == "exact" and raw_size == expected_size and trimmed_hex == "")
    odd_lf = (
        policy == "bsd-extended-odd-member-terminal-lf-v1"
        and name_format == "bsd-extended"
        and embedded_name_bytes > 0
        and expected_size % 2 == 1
        and raw_size == expected_size + 1
        and trimmed_hex == "0a"
    )
    if not (exact or odd_lf):
        raise ValueError("archive extraction metadata uses an unsupported payload normalization policy")
    return metadata


def normalize_ar_member_payload(archive_path: Path, member_name: str, extracted: bytes,
                                expected_size: int, expected_sha256: str) -> tuple[bytes, dict]:
    """Bind ar -x output and account only for the observed BSD odd-member terminal LF."""
    if member_name != "QcomStorage.o":
        raise ValueError("selected archive member name must be exactly QcomStorage.o")
    archive_payload, archive_record = _ar_member_record(archive_path, member_name)
    if extracted != archive_payload:
        raise ValueError("ar -x output differs from the raw archive member record")

    digest = hashlib.sha256(extracted).hexdigest()
    if len(extracted) == expected_size and digest == expected_sha256:
        normalized = extracted
        policy = "exact"
        trimmed_padding_hex = ""
    elif (expected_size % 2 == 1
          and len(extracted) == expected_size + 1
          and archive_record["name_format"] == "bsd-extended"
          and archive_record["declared_member_size"]
          == archive_record["embedded_name_bytes"] + expected_size + 1
          and extracted[-1:] == b"\n"
          and hashlib.sha256(extracted[:-1]).hexdigest() == expected_sha256):
        normalized = extracted[:-1]
        policy = "bsd-extended-odd-member-terminal-lf-v1"
        trimmed_padding_hex = "0a"
    else:
        raise ValueError(
            "archive member does not match the linked object or the pinned BSD ar odd-member terminal-LF rule: "
            f"expected_size={expected_size} expected_sha256={expected_sha256} "
            f"actual_size={len(extracted)} actual_sha256={digest} archive_record={archive_record}"
        )
    metadata = {
        **archive_record,
        "policy": policy,
        "normalized_payload_size": len(normalized),
        "trimmed_padding_hex": trimmed_padding_hex,
    }
    return normalized, validate_ar_extraction_metadata(metadata, expected_size)


def validate_ar_member_binding(archive_path: Path, member_name: str, expected_size: int,
                               expected_sha256: str, expected_extraction: dict) -> None:
    """Independently re-check archive record bytes against its normalized manifest binding."""
    raw_payload, _ = _ar_member_record(archive_path, member_name)
    normalized, extraction = normalize_ar_member_payload(
        archive_path, member_name, raw_payload, expected_size, expected_sha256)
    if (len(normalized) != expected_size
            or hashlib.sha256(normalized).hexdigest() != expected_sha256
            or extraction != expected_extraction):
        raise ValueError("archive payload record does not match its normalized object and extraction metadata")


def run(command: list[str], *, env: dict[str, str] | None = None) -> str:
    result = subprocess.run(command, capture_output=True, text=True, env=env, check=False)
    if result.returncode:
        raise SystemExit(result.stderr.strip() or result.stdout.strip() or "command failed")
    return result.stdout.strip()


def verify_embedded_kext_abi(compile_prefix: list[str], *, env: dict[str, str]) -> dict:
    if "-DCONFIG_EMBEDDED=1" not in compile_prefix:
        raise SystemExit("embedded XNU KEXT ABI gate requires CONFIG_EMBEDDED=1")
    source = embedded_kext_abi_probe_source()
    command = compile_prefix + ["-x", "c++", "-fsyntax-only", "-"]
    result = subprocess.run(command, input=source, capture_output=True, text=True,
                            env=env, check=False)
    if result.returncode:
        raise SystemExit("embedded XNU KEXT ABI compile-time gate failed: " +
                         (result.stderr.strip() or result.stdout.strip()))
    return {
        "status": "passed",
        "config_embedded": 1,
        "apple_kext_vtable_padding": 0,
        "apple_kext_align_containers": 1,
        "probe_source_sha256": hashlib.sha256(source.encode()).hexdigest(),
        "argv": command,
        "stdout": result.stdout,
        "stderr": result.stderr,
    }


def reject_reserved_abi_imports(archive: Path, *, env: dict[str, str]) -> dict:
    output = run(["/usr/bin/xcrun", "nm", "-u", str(archive)], env=env)
    imports = sorted({line.strip() for line in output.splitlines() if "_RESERVED" in line})
    if imports:
        raise SystemExit("storage archive imports embedded-incompatible reserved ABI slots: " +
                         "; ".join(imports))
    return {"status": "passed", "reserved_abi_imports": imports}


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--xnu-source", type=Path, required=True)
    parser.add_argument("--generated-headers", type=Path, required=True)
    parser.add_argument("--iostorage-source", type=Path, required=True)
    parser.add_argument("--repo-root", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--component", choices=("QcomSdcard", "QcomSdcc"),
                        default="QcomSdcard")
    parser.add_argument("--enable-cache-trial-write", action="store_true",
                        help="Opt-in only: compile QcomSdcc with "
                             "Y35A_SDCC_CACHE_TRIAL_VERIFIED=1 (Stage-1 write path). "
                             "Default is off, which keeps CI strictly read-only "
                             "(SdciCore.h default stays 0, byte-identical build).")
    parser.add_argument("--enable-cache-restore", action="store_true",
                        help="Opt-in only: also compile with "
                             "Y35A_SDCC_CACHE_RESTORE_ALLOWED=1 (Stage-2 "
                             "verify-and-restore). Implies --enable-cache-trial-write. "
                             "Default is off.")
    parser.add_argument("--restore-page-include", type=Path, default=None,
                        help="Opt-in only: path to a C header defining the "
                             "verified recovery page bytes for the "
                             "Y35A_SDCC_CACHE_RESTORE_PAGE_INCLUDE macro. Only "
                             "used with --enable-cache-restore. "
                             "Default is None, which leaves the macro "
                             "undefined (byte-identical build, unchanged).")
    args = parser.parse_args()
    if args.enable_cache_restore:
        args.enable_cache_trial_write = True
    if (args.enable_cache_trial_write or args.enable_cache_restore) and args.component != "QcomSdcc":
        raise SystemExit(
            "--enable-cache-trial-write/--enable-cache-restore only apply to "
            "--component QcomSdcc")
    if args.restore_page_include is not None and not args.enable_cache_restore:
        raise SystemExit(
            "--restore-page-include only applies with --enable-cache-restore")

    xnu = args.xnu_source.resolve(strict=True)
    generated = args.generated_headers.resolve(strict=True)
    iostorage = args.iostorage_source.resolve(strict=True)
    repo = args.repo_root.resolve(strict=True)
    component = args.component
    component_config = {
        "QcomSdcard": {
            "source": "drivers/QcomSdcard/NativeSdcard.cpp",
            "include": "drivers/QcomSdcard",
            "define": "-DXNU_NATIVE_SDCARD=1",
            "role": "tf-storage",
            "symbols": ["_native_sdcard_probe_bound", "_native_sdcard_ready",
                        "_native_sdcard_started"],
        },
        "QcomSdcc": {
            "source": "drivers/QcomSdcc/NativeSdcc.cpp",
            "include": "drivers/QcomSdcc",
            "define": "-DXNU_NATIVE_SDCC=1",
            "role": "userdata-window",
            "symbols": ["_native_sdcc_probe_bound", "_native_sdcc_started",
                        "_native_sdcc_store_attached"],
        },
    }[component]
    source = repo / component_config["source"]
    if not source.is_file():
        raise SystemExit(f"missing source: {source}")
    commit = run(["git", "-C", str(xnu), "rev-parse", "HEAD"])
    expected = "494ffe1c29d37ca720c37328feb83069c9641b67"
    if commit != expected:
        raise SystemExit(f"XNU checkout {commit} does not match {expected}")
    iostorage_commit = run(["git", "-C", str(iostorage), "rev-parse", "HEAD"])
    expected_iostorage = "0e637763592184691a0e51a0995f10fa110f0780"
    if iostorage_commit != expected_iostorage:
        raise SystemExit(f"IOStorageFamily checkout {iostorage_commit} does not match {expected_iostorage}")
    iostorage_headers = generated / "r208-iostorage-headers/IOKit/storage"
    iostorage_headers.mkdir(parents=True, exist_ok=True)
    header_names = (
        "IOAppleLabelScheme.h", "IOApplePartitionScheme.h", "IOBlockStorageDevice.h",
        "IOBlockStorageDriver.h", "IOFDiskPartitionScheme.h", "IOFilterScheme.h",
        "IOGUIDPartitionScheme.h", "IOMedia.h", "IOMediaBSDClient.h",
        "IOPartitionScheme.h", "IOStorage.h", "IOStorageDeviceCharacteristics.h",
        "IOStorageProtocolCharacteristics.h", "IOStorageControllerCharacteristics.h",
        "IOStorageCardCharacteristics.h",
    )
    missing = []
    for name in header_names:
        source_header = iostorage / name
        if not source_header.is_file():
            missing.append(str(source_header))
        else:
            shutil.copy2(source_header, iostorage_headers / name)
    if missing:
        raise SystemExit("missing IOStorageFamily headers: " + ", ".join(missing))

    env = os.environ.copy()
    env["DEVELOPER_DIR"] = env.get("DEVELOPER_DIR", "/Applications/Xcode.app/Contents/Developer")
    clang = run(["/usr/bin/xcrun", "--find", "clang++"], env=env)
    sdk = run(["/usr/bin/xcrun", "--sdk", "iphoneos", "--show-sdk-path"], env=env)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    command = [
        clang, "-target", "arm64-apple-ios12.4", "-isysroot", sdk,
        "-std=gnu++17", "-fapple-kext", "-mkernel",
        "-fno-builtin", "-fno-common", "-fno-exceptions", "-fno-rtti",
        "-fno-strict-aliasing", "-mgeneral-regs-only", "-O2", "-Wall", "-Wextra",
        "-Werror", "-Wno-unused-parameter", "-ferror-limit=0",
        "-DARM64_BOARD_CONFIG_T7001", "-Darm64", "-DARM64", "-D__ARM64__",
        "-DLP64", "-D__API__=v4", "-DPLATFORM_iPhoneOS", "-DAPPLE", "-DKERNEL",
        "-DKERNEL_PRIVATE", "-DXNU_KERNEL_PRIVATE", "-DCONFIG_EMBEDDED=1",
        "-DPRIVATE", "-D__MACHO__=1",
        "-DDRIVER_PRIVATE", "-DIOKIT_KERNEL_PRIVATE", "-DIOASSERT=1",
        "-DIOMATCHDEBUG=1", "-DIOALLOCDEBUG=1", component_config["define"],
    ]
    if args.enable_cache_trial_write:
        command.append("-DY35A_SDCC_CACHE_TRIAL_VERIFIED=1")
    if args.enable_cache_restore:
        command.append("-DY35A_SDCC_CACHE_RESTORE_ALLOWED=1")
    if args.restore_page_include is not None:
        page_include = args.restore_page_include.resolve(strict=True)
        command.append(f'-DY35A_SDCC_CACHE_RESTORE_PAGE_INCLUDE="{page_include}"')
    include_roots = [
        xnu / "iokit", xnu / "osfmk", xnu / "bsd", xnu / "libkern",
        xnu / "pexpert", xnu / "EXTERNAL_HEADERS", xnu / "config",
    ]
    generated_roots = [
        generated / "System/Library/Frameworks/Kernel.framework/Headers",
        generated / "System/Library/Frameworks/Kernel.framework/PrivateHeaders",
        generated / "System/Library/Frameworks/IOKit.framework/Headers",
        generated / "System/Library/Frameworks/IOKit.framework/PrivateHeaders",
        generated / "usr/include", generated / "usr/local/include",
    ]
    missing_generated = [str(path) for path in generated_roots
                         if path.name == "Headers" and "Kernel.framework/Headers" in str(path)
                         and not path.is_dir()]
    if missing_generated:
        raise SystemExit("missing required generated Kernel headers: " + ", ".join(missing_generated))
    include_roots += [path for path in generated_roots if path.is_dir()]
    include_roots.append(generated / "r208-iostorage-headers")
    for include in include_roots:
        if not include.is_dir():
            raise SystemExit(f"missing XNU include root: {include}")
        command += ["-isystem", str(include)]
    command += ["-I", str(repo / component_config["include"]), "-c", str(source), "-o", str(args.output)]
    version = run([clang, "--version"], env=env)
    abi_contract = verify_embedded_kext_abi(command[:command.index("-c")], env=env)
    result = subprocess.run(command, capture_output=True, text=True, env=env, check=False)
    report = {
        "component": component,
        "source": str(source), "source_sha256": sha256(source),
        "xnu_source": str(xnu), "xnu_commit": commit,
        "iostorage_source": str(iostorage), "iostorage_commit": iostorage_commit,
        "clang": clang, "clang_version": version, "sdk": sdk,
        "kext_abi": abi_contract,
        "argv": command, "exit_code": result.returncode,
    }
    if result.returncode:
        report["stderr"] = result.stderr
        report["stdout"] = result.stdout
        args.output.with_name("compile-report.json").write_text(json.dumps(report, indent=2) + "\n")
        raise SystemExit("NativeSdcard object compile failed; report preserved")
    report["object"] = {"path": str(args.output), "sha256": sha256(args.output), "size": args.output.stat().st_size}
    args.output.with_name("compile-report.json").write_text(json.dumps(report, indent=2) + "\n")
    print(json.dumps(report, indent=2))
    family_sources = (
        "IOApplePartitionScheme.cpp", "IOBlockStorageDevice.cpp",
        "IOBlockStorageDriver.cpp", "IOFDiskPartitionScheme.cpp",
        "IOFilterScheme.cpp", "IOGUIDPartitionScheme.cpp", "IOMedia.cpp",
        "IOMediaBSDClient.cpp", "IOPartitionScheme.cpp", "IOStorage.cpp",
    ) if component == "QcomSdcard" else ()
    family_objects = []
    support_base = [value for value in command[:command.index("-c")]
                    if value not in ("-Werror", "-std=gnu++17")]
    for name in family_sources:
        source_path = iostorage / name
        object_path = args.output.with_name(name.replace(".cpp", ".o"))
        support_command = support_base + [
            "-std=gnu++14", "-DTARGET_OS_EMBEDDED=1", "-Wno-deprecated-declarations",
            "-c", str(source_path), "-o", str(object_path),
        ]
        support_result = subprocess.run(support_command, capture_output=True, text=True, env=env, check=False)
        if support_result.returncode:
            report["family_compile_failure"] = {"source": str(source_path), "argv": support_command,
                                                  "stderr": support_result.stderr, "stdout": support_result.stdout}
            args.output.with_name("compile-report.json").write_text(json.dumps(report, indent=2) + "\n")
            raise SystemExit("IOStorageFamily base object compile failed; report preserved")
        family_objects.append(object_path)
    combined = (args.output.with_name("QcomSdcard-IOStorage.o") if family_objects
                else args.output)
    if family_objects:
        run(["/usr/bin/xcrun", "ld", "-r", "-arch", "arm64", "-o", str(combined),
             *[str(path) for path in [*family_objects, args.output]]], env=env)
    archive = args.output.with_name(f"lib{component}.a")
    run(["/usr/bin/xcrun", "ar", "-rcs", str(archive), str(combined)], env=env)
    normalize_ar_timestamps(archive)
    try:
        archive_abi = reject_reserved_abi_imports(archive, env=env)
    except SystemExit as error:
        report["archive_kext_abi"] = {"status": "failed", "error": str(error)}
        report["archive"] = {"path": str(archive), "sha256": sha256(archive),
                             "size": archive.stat().st_size}
        args.output.with_name("compile-report.json").write_text(json.dumps(report, indent=2) + "\n")
        raise
    report["archive_kext_abi"] = archive_abi
    report["iostorage_objects"] = [{"path": str(path), "sha256": sha256(path)} for path in family_objects]
    report["combined_object"] = {"path": str(combined), "sha256": sha256(combined), "size": combined.stat().st_size}
    report["archive"] = {"path": str(archive), "sha256": sha256(archive), "size": archive.stat().st_size}
    driver_manifest = {
        "schema_version": 2,
        "component": component,
        "integration": {"role": component_config["role"], "force_load": True,
                         "consumer": "scripts/build-xnu-4903-native.py"},
        "required_symbols": component_config["symbols"],
        "archive": report["archive"],
        "source": {"path": str(source), "sha256": sha256(source)},
        "xnu": {"commit": commit},
        "iostorage": {"commit": iostorage_commit},
        "ci_provenance": {
            "run_id": int(os.environ["GITHUB_RUN_ID"]),
            "artifact_name": os.environ.get(
                "R208_DRIVER_ARTIFACT_NAME",
                f"r208-native-{component.lower()}-{os.environ['GITHUB_RUN_ID']}"),
            "head_sha": os.environ["GITHUB_SHA"],
            "head_branch": os.environ["GITHUB_REF_NAME"],
            "workflow_name": "R208 TF validation",
            "created_at": os.environ.get(
                "R208_PRODUCER_CREATED_AT",
                datetime.datetime.now(datetime.timezone.utc).isoformat()),
        },
        "kext_abi": abi_contract,
        "archive_kext_abi": archive_abi,
        "object": report["object"],
        "combined_object": report["combined_object"],
    }
    driver_manifest_path = args.output.with_name("driver-manifest.json")
    driver_manifest_path.write_text(json.dumps(driver_manifest, indent=2, sort_keys=True) + "\n")
    report["driver_manifest"] = {"path": str(driver_manifest_path), "sha256": sha256(driver_manifest_path)}
    args.output.with_name("compile-report.json").write_text(json.dumps(report, indent=2) + "\n")
    print(json.dumps(report, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
