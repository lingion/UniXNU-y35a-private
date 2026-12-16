#!/usr/bin/env python3
"""Produce the R208 DisplayBundle (libQcomDisplay.a + driver-bundle.json).

Own opt-in channel for the Phase-2 IOMobileFramebuffer shell; the storage
and InputBundle channels are not touched. Mirrors compile_r208_input_bundle.

  check    offline: verify the source closure and print its hashes
  package  offline: bind an existing archive into DisplayBundle/driver-bundle.json
"""
from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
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
                  "drivers/QcomDisplay/DisplayCore.h"],
        "symbol": "_native_display_started",
    },
}
REQUIRED_SYMBOLS = sorted(c["symbol"] for c in COMPONENTS.values())
PERSONALITY_PATCH = "patches/arm-driver-4903/0008-qcom-display-personality.patch"


def sha256(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def source_closure(repo: Path) -> list[dict]:
    missing, records = [], []
    for component, config in COMPONENTS.items():
        for rel in config["files"] + [PERSONALITY_PATCH]:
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


def build_manifest(archive: Path, sources: list[dict], *, symbols: set[str]) -> dict:
    if archive.name != ARCHIVE_NAME:
        raise SystemExit(f"DisplayBundle archive must be named {ARCHIVE_NAME}")
    if archive.read_bytes()[:8] != b"!<arch>\n":
        raise SystemExit("DisplayBundle archive is not an ar archive")
    missing = sorted(set(REQUIRED_SYMBOLS) - symbols)
    if missing:
        raise SystemExit("DisplayBundle archive does not export: " + ", ".join(missing))
    return {"schema": SCHEMA,
            "integration": {"role": ROLE, "force_load": True, "consumer": None},
            "components": list(COMPONENTS), "required_symbols": REQUIRED_SYMBOLS,
            "xnu_commit": XNU_COMMIT,
            "archive": {"name": archive.name, "size": archive.stat().st_size,
                        "sha256": sha256(archive)},
            "source_files": sources, "producer": {"mode": "package"}}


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
    args = parser.parse_args(argv)
    return args.func(args)


if __name__ == "__main__":
    sys.exit(main())
