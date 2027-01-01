#!/usr/bin/env python3
"""Produce the R208 touch/HID InputBundle (libQcomInput.a + driver-bundle.json).

The bundle is the opt-in second driver channel of build-xnu-4903-native.py:
one unified archive holding QcomQupI2c, QcomTouch and HidShim4903, bound by a
manifest that validate_input_driver_manifest() accepts. The storage bundle
produced by compile_r208_sdcard.py is not touched.

Subcommands:
  check    offline: verify the source closure and print its hashes
  package  offline: bind an existing archive into InputBundle/driver-bundle.json
  compile  CI (macOS + exact XNU): compile, archive, audit and package
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys

XNU_COMMIT = "494ffe1c29d37ca720c37328feb83069c9641b67"
ROLE = "touch-input"
ARCHIVE_NAME = "libQcomInput.a"
BUNDLE_DIR = "InputBundle"
MANIFEST_NAME = "driver-bundle.json"
SCHEMA = "r208-input-bundle-v1"
K7_FLAG = "-DY35A_K7_TELEMETRY=1"
HID_BUTTON_SOURCES = (
    "drivers/HidShim4903/Y35aPhysicalKeys.cpp",
    "drivers/HidShim4903/Y35aPhysButtonsGlue_v2.cpp",
)
# Order is part of the consumer contract (INPUT_DRIVER_COMPONENTS).
COMPONENTS = {
    "QcomQupI2c": {
        "entry": "drivers/QcomQupI2c/NativeQupI2c.cpp",
        "files": ["drivers/QcomQupI2c/NativeQupI2c.cpp", "drivers/QcomQupI2c/NativeQupI2c.h",
                  "drivers/QcomQupI2c/I2cCore.h", "drivers/QcomQupI2c/RpmSmdCore.h",
                  "drivers/QcomQupI2c/y35a_qup6_ro_snapshot.h", "drivers/QcomQupI2c/y35a_tfa9897_ro_core.h",
                  "drivers/QcomQupI2c/y35a_spmi_unclocked_ro_guard_v1.h",
                  "drivers/QcomQupI2c/y35a_cmdline_bitmap_v1.h"],
        "symbol": "_native_qup_i2c_started",
    },
    "QcomTouch": {
        "entry": "drivers/QcomTouch/NativeHidDigitizer.cpp",
        "files": ["drivers/QcomTouch/NativeHidDigitizer.cpp", "drivers/QcomTouch/NativeHidDigitizer.h",
                  "drivers/QcomTouch/RmiCore.h", "drivers/QcomTouch/DigitizerBoot.h",
                  "drivers/QcomTouch/y35a_buttons_bridge_v2.h",
                  "drivers/QcomTouch/y35a_phys_buttons_core_v2.h",
                  "drivers/QcomTouch/y35a_vkey_home_hit_v2.h",
                  "drivers/QcomTouch/y35a_leftkey_recents_v1.h"],
        "symbol": "_native_hid_digitizer_started",
    },
    "HidShim4903": {
        "entry": "drivers/HidShim4903/IOHIDDevice4903.cpp",
        "files": ["drivers/HidShim4903/IOHIDDevice4903.cpp",
                  "drivers/HidShim4903/IOKit/hid/IOHIDDevice.h",
                  "drivers/HidShim4903/HidEventCore.h",
                  "drivers/HidShim4903/HidEventWire12.h",
                  "drivers/HidShim4903/HidShimEventService.h",
                  "drivers/HidShim4903/HidShimEventService.cpp",
                  "drivers/HidShim4903/Y35aPhysButtonsGlue_v2.h",
                  *HID_BUTTON_SOURCES,
                  "drivers/HidShim4903/y35a_m7_boot_mask_v2.h",
                  "drivers/HidShim4903/y35a_m7_probe_dispatch_v1.h",
                  "drivers/HidShim4903/Y35aButtonsHwReadAdapter_v1.h",
                  "drivers/HidShim4903/y35a_phys_buttons_bootarg_v1.h",
                  "drivers/HidShim4903/y35a_ctl_inject_selectors_v1.h"],
        "symbol": "_native_hid_shim_started",
        # Phase B (IOHID-PHASEB-DESIGN.md 2/4): event service + shared ring.
        "extra_symbols": ["_native_hid_event_service_started"],
    },
}
REQUIRED_SYMBOLS = sorted([c["symbol"] for c in COMPONENTS.values()]
                          + [s for c in COMPONENTS.values() for s in c.get("extra_symbols", [])])
INCLUDE_DIRS = ["drivers/HidShim4903", "drivers/QcomQupI2c", "drivers/QcomTouch"]


def sha256_bytes(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def sha256(path: Path) -> str:
    return sha256_bytes(path.read_bytes())


def source_closure(repo: Path) -> list[dict]:
    missing, records = [], []
    for component, config in COMPONENTS.items():
        for rel in config["files"]:
            path = repo / rel
            if not path.is_file():
                missing.append(rel)
                continue
            records.append({"component": component, "path": rel,
                            "sha256": sha256(path), "size": path.stat().st_size})
    if missing:
        raise SystemExit("InputBundle source closure incomplete: " + ", ".join(missing))
    return records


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


def check_symbols(defined: set[str]) -> None:
    missing = sorted(set(REQUIRED_SYMBOLS) - defined)
    if missing:
        raise SystemExit("InputBundle archive does not export: " + ", ".join(missing))


def archive_defined_symbols(archive: Path) -> set[str]:
    result = subprocess.run(["/usr/bin/xcrun", "nm", "-g", "-U", "-j", str(archive)],
                            capture_output=True, text=True, check=False)
    if result.returncode:
        raise SystemExit(f"nm failed on {archive}: {result.stderr.strip()}")
    return {line.strip() for line in result.stdout.splitlines() if line.strip()}


def build_manifest(archive: Path, sources: list[dict], *, symbols: set[str],
                   producer: dict | None = None) -> dict:
    if archive.name != ARCHIVE_NAME:
        raise SystemExit(f"InputBundle archive must be named {ARCHIVE_NAME}")
    if archive.read_bytes()[:8] != b"!<arch>\n":
        raise SystemExit("InputBundle archive is not an ar archive")
    check_symbols(symbols)
    return {
        "schema": SCHEMA,
        "integration": {"role": ROLE, "force_load": True,
                        "consumer": "scripts/build-xnu-4903-native.py",
                        "cli": ["--input-driver-archive", "--input-driver-manifest"]},
        "components": list(COMPONENTS),
        "required_symbols": REQUIRED_SYMBOLS,
        "xnu_commit": XNU_COMMIT,
        "archive": {"name": archive.name, "size": archive.stat().st_size,
                    "sha256": sha256(archive)},
        "source_files": sources,
        "producer": producer or {"mode": "package"},
    }


def write_bundle(output: Path, archive: Path, manifest: dict) -> Path:
    bundle = output / BUNDLE_DIR
    bundle.mkdir(parents=True, exist_ok=True)
    target = bundle / ARCHIVE_NAME
    if archive.resolve() != target.resolve():
        target.write_bytes(archive.read_bytes())
    if sha256(target) != manifest["archive"]["sha256"]:
        raise SystemExit("InputBundle archive changed while packaging")
    path = bundle / MANIFEST_NAME
    path.write_text(json.dumps(manifest, indent=2, sort_keys=True) + "\n")
    return path


def _run(command: list[str], env: dict[str, str]) -> str:
    result = subprocess.run(command, capture_output=True, text=True, env=env, check=False)
    if result.returncode:
        raise SystemExit(result.stderr.strip() or result.stdout.strip() or "command failed")
    return result.stdout.strip()


def compile_flags(xnu: Path, generated: Path, repo: Path, sdk: str, clang: str,
                  *, k7_telemetry: bool = False) -> list[str]:
    flags = [clang, "-target", "arm64-apple-ios12.4", "-isysroot", sdk, "-std=gnu++17",
             "-fapple-kext", "-mkernel", "-fno-builtin", "-fno-common", "-fno-exceptions",
             "-fno-rtti", "-fno-strict-aliasing", "-mgeneral-regs-only", "-O2", "-Wall",
             "-Wextra", "-Werror", "-Wno-unused-parameter", "-ferror-limit=0",
             "-DARM64_BOARD_CONFIG_T7001", "-Darm64", "-DARM64", "-D__ARM64__", "-DLP64",
             "-D__API__=v4", "-DPLATFORM_iPhoneOS", "-DAPPLE", "-DKERNEL", "-DKERNEL_PRIVATE",
             "-DXNU_KERNEL_PRIVATE", "-DCONFIG_EMBEDDED=1", "-DPRIVATE", "-D__MACHO__=1",
             "-DDRIVER_PRIVATE", "-DIOKIT_KERNEL_PRIVATE", "-DIOASSERT=1"]
    if k7_telemetry:
        flags.append(K7_FLAG)
    roots = [xnu / n for n in ("iokit", "osfmk", "bsd", "libkern", "pexpert",
                               "EXTERNAL_HEADERS", "config")]
    roots += [p for p in (generated / "System/Library/Frameworks/Kernel.framework/Headers",
                          generated / "System/Library/Frameworks/Kernel.framework/PrivateHeaders",
                          generated / "usr/include") if p.is_dir()]
    for root in roots:
        if not root.is_dir():
            raise SystemExit(f"missing XNU include root: {root}")
        flags += ["-isystem", str(root)]
    # HidShim first so <IOKit/hid/IOHIDDevice.h> resolves to the Phase-A shim.
    for rel in INCLUDE_DIRS:
        flags += ["-I", str(repo / rel)]
    return flags


def compile_units():
    # IOHIDDevice4903.cpp already includes HidShimEventService.cpp.
    for component, config in COMPONENTS.items():
        yield component, config["entry"], f"{component}.o"
    for source in HID_BUTTON_SOURCES:
        yield "HidShim4903", source, Path(source).stem + ".o"


def check_mask_linkage(archive: Path, defined: set[str], env: dict[str, str]) -> None:
    # XNU force-loads both archives. AUX v18 owns the entire codec.
    codec = {"_y35a_m7_parse_v2", "_y35a_m7_encode_v2", "_y35a_m7_decode_v2"}
    overlap = defined & codec
    if overlap:
        raise SystemExit("InputBundle defines AUX symbols: " + ", ".join(sorted(overlap)))
    imports = _run(["/usr/bin/xcrun", "nm", "-u", "-j", str(archive)], env)
    if codec.intersection(imports.split()) != {"_y35a_m7_parse_v2"}:
        raise SystemExit("InputBundle must import only _y35a_m7_parse_v2 from the M7 codec")


def cmd_compile(args) -> int:
    repo, xnu = args.repo_root.resolve(strict=True), args.xnu_source.resolve(strict=True)
    generated = args.generated_headers.resolve(strict=True)
    sources = source_closure(repo)
    env = os.environ.copy()
    env.setdefault("DEVELOPER_DIR", "/Applications/Xcode.app/Contents/Developer")
    commit = _run(["git", "-C", str(xnu), "rev-parse", "HEAD"], env)
    if commit != XNU_COMMIT:
        raise SystemExit(f"XNU checkout {commit} does not match {XNU_COMMIT}")
    clang = _run(["/usr/bin/xcrun", "--find", "clang++"], env)
    sdk = _run(["/usr/bin/xcrun", "--sdk", "iphoneos", "--show-sdk-path"], env)
    work = args.output / "objects"
    work.mkdir(parents=True, exist_ok=True)
    k7_telemetry = env.get("Y35A_K7_TELEMETRY") == "1"
    base = compile_flags(xnu, generated, repo, sdk, clang, k7_telemetry=k7_telemetry)
    objects, steps = [], []
    for component, source, filename in compile_units():
        obj = work / filename
        argv = base + ["-c", str(repo / source), "-o", str(obj)]
        result = subprocess.run(argv, capture_output=True, text=True, env=env, check=False)
        steps.append({"component": component, "source": source, "argv": argv,
                      "exit_code": result.returncode, "stderr": result.stderr})
        if result.returncode:
            (args.output / "compile-report.json").write_text(json.dumps(steps, indent=2) + "\n")
            if result.stderr:
                sys.stderr.write(result.stderr + "\n")
            raise SystemExit(f"{source} compile failed; report preserved")
        objects.append(obj)
    if k7_telemetry:
        report = args.output / "compile-report.json"
        report.write_text(json.dumps(steps, indent=2) + "\n")
        recorded = json.loads(report.read_text())
        if recorded != steps or len(recorded) != 5 or len({s["source"] for s in recorded}) != 5:
            raise SystemExit("K7 compile report must cover all five InputBundle units")
        for step in recorded:
            argv = step["argv"]
            flags = [arg for arg in argv if "Y35A_K7_TELEMETRY" in arg]
            if flags != [K7_FLAG] or argv[-4:-2] != ["-c", str(repo / step["source"])]:
                raise SystemExit(f"Invalid K7 compile arguments for {step['source']}")
    combined = work / "QcomInput.o"
    _run(["/usr/bin/xcrun", "ld", "-r", "-arch", "arm64", "-o", str(combined),
          *map(str, objects)], env)
    archive = work / ARCHIVE_NAME
    archive.unlink(missing_ok=True)
    _run(["/usr/bin/xcrun", "ar", "-rcs", str(archive), str(combined)], env)
    normalize_ar_timestamps(archive)
    producer = {"mode": "compile", "clang": clang,
                "clang_version": _run([clang, "--version"], env), "sdk": sdk,
                "objects": [{"path": o.name, "sha256": sha256(o)} for o in objects + [combined]],
                "steps": [{k: s[k] for k in ("component", "source", "exit_code")} for s in steps]}
    if k7_telemetry:
        producer["compile_argv"] = [s["argv"] for s in steps]
    defined = archive_defined_symbols(archive)
    check_mask_linkage(archive, defined, env)
    manifest = build_manifest(archive, sources, symbols=defined, producer=producer)
    print(write_bundle(args.output, archive, manifest))
    return 0


def cmd_package(args) -> int:
    repo = args.repo_root.resolve(strict=True)
    archive = args.archive.resolve(strict=True)
    symbols = (set(args.assume_symbols) if args.assume_symbols
               else archive_defined_symbols(archive))
    manifest = build_manifest(archive, source_closure(repo), symbols=symbols)
    print(write_bundle(args.output, archive, manifest))
    return 0


def cmd_check(args) -> int:
    print(json.dumps(source_closure(args.repo_root.resolve(strict=True)), indent=2))
    return 0


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = parser.add_subparsers(dest="command", required=True)
    check = sub.add_parser("check")
    check.add_argument("--repo-root", type=Path, required=True)
    check.set_defaults(func=cmd_check)
    package = sub.add_parser("package")
    package.add_argument("--repo-root", type=Path, required=True)
    package.add_argument("--archive", type=Path, required=True)
    package.add_argument("--output", type=Path, required=True)
    package.add_argument("--assume-symbols", nargs="*",
                         help="offline tests only: symbol inventory instead of nm")
    package.set_defaults(func=cmd_package)
    comp = sub.add_parser("compile")
    comp.add_argument("--repo-root", type=Path, required=True)
    comp.add_argument("--xnu-source", type=Path, required=True)
    comp.add_argument("--generated-headers", type=Path, required=True)
    comp.add_argument("--output", type=Path, required=True)
    comp.set_defaults(func=cmd_compile)
    args = parser.parse_args(argv)
    return args.func(args)


if __name__ == "__main__":
    sys.exit(main())
