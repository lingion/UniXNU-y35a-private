#!/usr/bin/env python3
"""Produce the R208 DisplayBundle (libQcomDisplay.a + driver-bundle.json).

Own opt-in channel for the Phase-2 IOMobileFramebuffer shell; the storage
and InputBundle channels are not touched. Mirrors compile_r208_input_bundle.

  check    offline: verify the source closure and print its hashes
  package  offline: bind an existing archive into DisplayBundle/driver-bundle.json
  compile  CI (macOS + exact XNU installhdrs): compile, archive, nm-audit and package
"""
from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
import importlib.util
import os
import subprocess
import sys

XNU_COMMIT = "494ffe1c29d37ca720c37328feb83069c9641b67"
ROLE = "display-framebuffer"
ARCHIVE_NAME = "libQcomDisplay.a"
BUNDLE_DIR = "DisplayBundle"
MANIFEST_NAME = "driver-bundle.json"
SCHEMA = "r208-display-bundle-v1"
COMPONENTS = {
    "QcomDisplay": {
        "entry": "drivers/QcomDisplay/NativeDisplay.cpp",
        "files": ["drivers/QcomDisplay/NativeDisplay.cpp",
                  "drivers/QcomDisplay/NativeDisplay.h",
                  "drivers/QcomDisplay/DisplayCore.h",
                  "drivers/QcomDisplay/BacklightPwmDswBridge.h",
                  "drivers/QcomDisplay/display_sleep_wake_contract.h",
                  "drivers/QcomDisplay/pd1502_dtb10_backlight_pwm_ro_spec.h"],
        "symbol": "_native_display_started",
        "personality": "patches/arm-driver-4903/0008-qcom-display-personality.patch",
    },
    "QcomIOSurface": {
        "entry": "drivers/QcomIOSurface/NativeIOSurfaceRoot.cpp",
        "files": ["drivers/QcomIOSurface/NativeIOSurfaceRoot.cpp",
                  "drivers/QcomIOSurface/NativeIOSurfaceRoot.h",
                  "drivers/QcomIOSurface/IOSurfaceCore.h"],
        "symbol": "_native_iosurface_started",
        "personality": "patches/arm-driver-4903/0009-qcom-iosurface-personality.patch",
    },
}
REQUIRED_SYMBOLS = sorted(c["symbol"] for c in COMPONENTS.values())
# Every extern "C" marker in NativeDisplay.cpp; the CI producer proves all are exported.
EXPORTED_SYMBOLS = sorted(["_native_display_started", "_native_display_tmark_e5",
                           "_native_display_tmark_e6", "_native_display_swaps",
                           "_native_display_rejects", "_native_display_last_selector",
                           "_native_display_dropped_layers",
                           "_native_iosurface_started", "_native_iosurface_creates",
                           "_native_iosurface_creates_sb", "_native_iosurface_creates_bb",
                           "_native_iosurface_creates_other",
                           "_native_iosurface_rejects", "_native_iosurface_last_selector"])
INCLUDE_DIRS = ["drivers/QcomDisplay", "drivers/QcomIOSurface"]
CONSUMER_CLI = ["--display-driver-archive", "--display-driver-manifest"]
PERSONALITY_PATCH = "patches/arm-driver-4903/0008-qcom-display-personality.patch"
PERSONALITY_PATCHES = [c["personality"] for c in COMPONENTS.values()]


def sha256(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def source_closure(repo: Path) -> list[dict]:
    missing, records = [], []
    for component, config in COMPONENTS.items():
        for rel in config["files"] + [config["personality"]]:
            path = repo / rel
            if not path.is_file():
                missing.append(rel)
                continue
            records.append({"component": component, "path": rel,
                            "sha256": sha256(path), "size": path.stat().st_size})
    if missing:
        raise SystemExit("DisplayBundle source closure incomplete: " + ", ".join(missing))
    return records


def archive_defined_symbols(archive: Path) -> set[str]:
    result = subprocess.run(["/usr/bin/xcrun", "nm", "-g", "-U", "-j", str(archive)],
                            capture_output=True, text=True, check=False)
    if result.returncode:
        raise SystemExit(f"nm failed on {archive}: {result.stderr.strip()}")
    return {line.strip() for line in result.stdout.splitlines() if line.strip()}


def _input_helpers():
    path = Path(__file__).resolve().with_name("compile_r208_input_bundle.py")
    spec = importlib.util.spec_from_file_location("compile_r208_input_bundle", path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def build_manifest(archive: Path, sources: list[dict], *, symbols: set[str],
                   producer: dict | None = None) -> dict:
    if archive.name != ARCHIVE_NAME:
        raise SystemExit(f"DisplayBundle archive must be named {ARCHIVE_NAME}")
    if archive.read_bytes()[:8] != b"!<arch>\n":
        raise SystemExit("DisplayBundle archive is not an ar archive")
    missing = sorted(set(REQUIRED_SYMBOLS) - symbols)
    if missing:
        raise SystemExit("DisplayBundle archive does not export: " + ", ".join(missing))
    return {"schema": SCHEMA,
            "integration": {"role": ROLE, "force_load": True,
                            "consumer": "scripts/build-xnu-4903-native.py", "cli": CONSUMER_CLI},
            "components": list(COMPONENTS), "required_symbols": REQUIRED_SYMBOLS,
            "xnu_commit": XNU_COMMIT,
            "archive": {"name": archive.name, "size": archive.stat().st_size,
                        "sha256": sha256(archive)},
            "source_files": sources, "producer": producer or {"mode": "package"}}


def cmd_compile(args) -> int:
    helpers = _input_helpers()
    repo, xnu = args.repo_root.resolve(strict=True), args.xnu_source.resolve(strict=True)
    generated = args.generated_headers.resolve(strict=True)
    sources = source_closure(repo)
    env = os.environ.copy()
    env.setdefault("DEVELOPER_DIR", "/Applications/Xcode.app/Contents/Developer")
    commit = helpers._run(["git", "-C", str(xnu), "rev-parse", "HEAD"], env)
    if commit != XNU_COMMIT:
        raise SystemExit(f"XNU checkout {commit} does not match {XNU_COMMIT}")
    clang = helpers._run(["/usr/bin/xcrun", "--find", "clang++"], env)
    sdk = helpers._run(["/usr/bin/xcrun", "--sdk", "iphoneos", "--show-sdk-path"], env)
    work = args.output / "objects"
    work.mkdir(parents=True, exist_ok=True)
    base = helpers.compile_flags(xnu, generated, repo, sdk, clang)
    for rel in INCLUDE_DIRS:
        base += ["-I", str(repo / rel)]
    objs, steps = [], []
    for component, config in COMPONENTS.items():
        obj = work / f"{component}.o"
        argv = base + ["-c", str(repo / config["entry"]), "-o", str(obj)]
        result = subprocess.run(argv, capture_output=True, text=True, env=env, check=False)
        steps.append({"component": component, "argv": argv, "exit_code": result.returncode,
                      "stderr": result.stderr})
        if result.returncode:
            (args.output / "compile-report.json").write_text(json.dumps(steps, indent=2) + "\n")
            raise SystemExit(f"{component} compile failed; report preserved")
        objs.append(obj)
    archive = work / ARCHIVE_NAME
    archive.unlink(missing_ok=True)
    helpers._run(["/usr/bin/xcrun", "ar", "-rcs", str(archive)] + [str(o) for o in objs], env)
    helpers.normalize_ar_timestamps(archive)
    symbols = archive_defined_symbols(archive)
    missing = sorted(set(EXPORTED_SYMBOLS) - symbols)
    if missing:
        raise SystemExit("DisplayBundle archive does not export: " + ", ".join(missing))
    producer = {"mode": "compile", "clang": clang,
                "clang_version": helpers._run([clang, "--version"], env), "sdk": sdk,
                "objects": [{"path": o.name, "sha256": sha256(o)} for o in objs],
                "exported_symbols": EXPORTED_SYMBOLS,
                "steps": [{"component": st["component"], "exit_code": 0} for st in steps]}
    manifest = build_manifest(archive, sources, symbols=symbols, producer=producer)
    bundle = args.output / BUNDLE_DIR
    bundle.mkdir(parents=True, exist_ok=True)
    (bundle / ARCHIVE_NAME).write_bytes(archive.read_bytes())
    if sha256(bundle / ARCHIVE_NAME) != manifest["archive"]["sha256"]:
        raise SystemExit("DisplayBundle archive changed while packaging")
    path = bundle / MANIFEST_NAME
    path.write_text(json.dumps(manifest, indent=2, sort_keys=True) + "\n")
    print(path)
    return 0


def cmd_check(args) -> int:
    print(json.dumps(source_closure(args.repo_root.resolve(strict=True)), indent=2))
    return 0


def cmd_package(args) -> int:
    repo = args.repo_root.resolve(strict=True)
    archive = args.archive.resolve(strict=True)
    symbols = set(args.assume_symbols) if args.assume_symbols else archive_defined_symbols(archive)
    manifest = build_manifest(archive, source_closure(repo), symbols=symbols)
    bundle = args.output / BUNDLE_DIR
    bundle.mkdir(parents=True, exist_ok=True)
    (bundle / ARCHIVE_NAME).write_bytes(archive.read_bytes())
    path = bundle / MANIFEST_NAME
    path.write_text(json.dumps(manifest, indent=2, sort_keys=True) + "\n")
    print(path)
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
    package.add_argument("--assume-symbols", nargs="*")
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
