#!/usr/bin/env python3
"""Produce and verify the R208 RtcVibSensorsBundle (libPd1502RtcVibSensorsRo.a + driver-bundle.json).

Own opt-in channel for the strictly read-only PD1502 RTC/vibrator/sensor
IOService shell (Pd1502RtcVibSensorsRoDevice, boot-arg y35a_rtc_vib_ro=1
default off, zero MMIO writes, zero RTC writes, zero vibrator enables, zero
I2C/SPMI transactions, zero mappings, zero DMA, zero IRQs). All other bundle
channels remain untouched.

  check    offline: verify the source closure and print its hashes
  package  offline: bind an existing archive into RtcVibSensorsBundle/driver-bundle.json
  verify   offline: validate bundle archive, manifest, required symbols, and producer SHA-256
  compile  CI (macOS + exact XNU installhdrs): compile, ld -r, archive, nm-audit, and package

Every hash written into driver-bundle.json is computed from bytes on disk at
package/compile time; nothing is copied from a manifest or typed by hand.

The 4903 native builder does not yet consume this channel; RtcVibSensorsBundle
is a standalone, self-contained CI product with a declared future consumer CLI.
"""
from __future__ import annotations

import argparse
import hashlib
import importlib.util
import json
import os
from pathlib import Path
import subprocess
import sys

XNU_COMMIT = "494ffe1c29d37ca720c37328feb83069c9641b67"
ROLE = "rtc-vib-sensors-ro"
ARCHIVE_NAME = "libPd1502RtcVibSensorsRo.a"
BUNDLE_DIR = "RtcVibSensorsBundle"
MANIFEST_NAME = "driver-bundle.json"
SCHEMA = "r208-rtc-vib-sensors-bundle-v1"
BOOT_ARG_GATE = "y35a_rtc_vib_ro=1"
PROVENANCE = "UNVERIFIED_ON_PD1502"
COMPILE_SOURCES = (
    "drivers/Pd1502RtcVibSensorsRo/Pd1502RtcVibSensorsRoDevice.cpp",
)
COMPONENTS = {
    "Pd1502RtcVibSensorsRo": {
        "entry": "drivers/Pd1502RtcVibSensorsRo/Pd1502RtcVibSensorsRoDevice.cpp",
        "files": [
            "drivers/Pd1502RtcVibSensorsRo/Pd1502RtcVibSensorsRoDevice.cpp",
            "drivers/Pd1502RtcVibSensorsRo/Pd1502RtcVibSensorsRoDevice.h",
            "drivers/Pd1502RtcVibSensorsRo/Pd1502RtcVibSensorsRoCore.h",
            "drivers/Pd1502RtcVibSensorsRo/pd1502_rtc_vib_sensors_ro_spec.h",
        ],
        "symbol": "_native_pd1502_rtc_vib_sensors_ro_stats",
    },
}
REQUIRED_SYMBOLS = sorted(c["symbol"] for c in COMPONENTS.values())
EXPORTED_SYMBOLS = sorted(["_native_pd1502_rtc_vib_sensors_ro_stats"])
ALLOWED_UNDEFINED_PREFIXES = (
    "__ZN",
    "__ZNK",
    "__ZTV",
    "__ZTI",
    "__ZTS",
    "_IOLock",
    "_PE_parse_boot_argn",
    "_lck_mtx_lock",
    "_lck_mtx_unlock",
    "_memcmp",
    "_memset",
    "___memcpy_chk",
    "___stack_chk_fail",
    "___stack_chk_guard",
)
INCLUDE_DIRS = ["drivers/Pd1502RtcVibSensorsRo"]
CONSUMER_CLI = ["--rtc-vib-driver-archive", "--rtc-vib-driver-manifest"]
WORKFLOW_PATH = ".github/workflows/r208-rtc-vib-sensors-ro-validation.yml"
PRODUCER_SCRIPT_PATH = "scripts/ci/compile_r208_rtc_vib_sensors_bundle.py"
VERIFIED_FIELDS = ["rtc", "vibrator", "sensors", "vkeys"]


def sha256(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def producer_implementation_hashes(repo: Path | None) -> dict[str, str]:
    self_path = Path(__file__).resolve()
    hashes: dict[str, str] = {PRODUCER_SCRIPT_PATH: sha256(self_path)}
    if repo is not None:
        wf = repo / WORKFLOW_PATH
        if wf.is_file():
            hashes[WORKFLOW_PATH] = sha256(wf)
    return hashes


def source_closure(repo: Path) -> list[dict]:
    missing, records = [], []
    for component, config in COMPONENTS.items():
        for rel in config["files"]:
            path = repo / rel
            if not path.is_file():
                missing.append(rel)
                continue
            records.append({
                "component": component,
                "path": rel,
                "sha256": sha256(path),
                "size": path.stat().st_size,
            })
    if missing:
        raise SystemExit("RtcVibSensorsBundle source closure incomplete: " + ", ".join(missing))
    return records


def archive_defined_symbols(archive: Path) -> set[str]:
    result = subprocess.run(["/usr/bin/xcrun", "nm", "-g", "-U", "-j", str(archive)],
                            capture_output=True, text=True, check=False)
    if result.returncode:
        raise SystemExit(f"nm failed on {archive}: {result.stderr.strip()}")
    return {
        line.strip()
        for line in result.stdout.splitlines()
        if line.strip() and not line.strip().endswith(":")
    }


def archive_undefined_symbols(archive: Path) -> set[str]:
    result = subprocess.run(["/usr/bin/xcrun", "nm", "-u", "-j", str(archive)],
                            capture_output=True, text=True, check=False)
    if result.returncode:
        raise SystemExit(f"nm -u failed on {archive}: {result.stderr.strip()}")
    return {
        line.strip()
        for line in result.stdout.splitlines()
        if line.strip() and not line.strip().endswith(":")
    }


def _input_helpers():
    path = Path(__file__).resolve().with_name("compile_r208_input_bundle.py")
    spec = importlib.util.spec_from_file_location("compile_r208_input_bundle", path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def build_manifest(archive: Path, sources: list[dict], *, symbols: set[str],
                   producer: dict, repo: Path | None = None) -> dict:
    if archive.name != ARCHIVE_NAME:
        raise SystemExit(f"RtcVibSensorsBundle archive must be named {ARCHIVE_NAME}")
    if archive.read_bytes()[:8] != b"!<arch>\n":
        raise SystemExit("RtcVibSensorsBundle archive is not an ar archive")
    missing = sorted(set(REQUIRED_SYMBOLS) - symbols)
    if missing:
        raise SystemExit("RtcVibSensorsBundle archive does not export: " + ", ".join(missing))
    enriched_producer = dict(producer)
    enriched_producer["producer_implementation"] = producer_implementation_hashes(repo)
    enriched_producer["boot_arg_gate"] = BOOT_ARG_GATE
    enriched_producer["zero_mmio_write"] = True
    enriched_producer["zero_rtc_write"] = True
    return {
        "schema": SCHEMA,
        "integration": {
            "role": ROLE,
            "force_load": True,
            "consumer": None,
            "consumer_status": "STANDALONE_NOT_WIRED",
            "cli": CONSUMER_CLI,
            "boot_arg_gate": BOOT_ARG_GATE,
            "zero_mmio_write": True,
            "zero_rtc_write": True,
            "zero_bus_transaction": True,
            "zero_vibrator_enable": True,
            "silicon_provenance": PROVENANCE,
            "verified": 0,
            "verified_fields": VERIFIED_FIELDS,
        },
        "components": list(COMPONENTS),
        "required_symbols": REQUIRED_SYMBOLS,
        "xnu_commit": XNU_COMMIT,
        "archive": {
            "name": archive.name,
            "size": archive.stat().st_size,
            "sha256": sha256(archive),
        },
        "source_files": sources,
        "producer": enriched_producer,
    }


def verify_bundle(manifest_path: Path, archive_path: Path,
                  *, repo: Path | None = None) -> dict:
    data = json.loads(manifest_path.read_text(encoding="utf-8"))
    if data.get("schema") != SCHEMA:
        raise SystemExit(f"RtcVibSensorsBundle schema must be {SCHEMA!r}")
    integ = data.get("integration", {})
    if integ.get("role") != ROLE or integ.get("force_load") is not True:
        raise SystemExit("RtcVibSensorsBundle integration role/force_load mismatch")
    if (integ.get("consumer") is not None
            or integ.get("consumer_status") != "STANDALONE_NOT_WIRED"):
        raise SystemExit("RtcVibSensorsBundle is standalone until a consumer is wired")
    if integ.get("cli") != CONSUMER_CLI:
        raise SystemExit("RtcVibSensorsBundle consumer CLI mismatch")
    if integ.get("boot_arg_gate") != BOOT_ARG_GATE or integ.get("zero_mmio_write") is not True:
        raise SystemExit("RtcVibSensorsBundle safety gate contract mismatch")
    if integ.get("zero_rtc_write") is not True or integ.get("zero_bus_transaction") is not True:
        raise SystemExit("RtcVibSensorsBundle zero-write metadata mismatch")
    if integ.get("zero_vibrator_enable") is not True or integ.get("verified") != 0:
        raise SystemExit("RtcVibSensorsBundle silicon safety metadata mismatch")
    if integ.get("verified_fields") != VERIFIED_FIELDS:
        raise SystemExit("RtcVibSensorsBundle verified_fields mismatch")
    if integ.get("silicon_provenance") != PROVENANCE:
        raise SystemExit("RtcVibSensorsBundle silicon provenance mismatch")
    if data.get("components") != list(COMPONENTS):
        raise SystemExit("RtcVibSensorsBundle components mismatch")
    if data.get("xnu_commit") != XNU_COMMIT:
        raise SystemExit("RtcVibSensorsBundle xnu_commit mismatch")
    if sorted(data.get("required_symbols", [])) != REQUIRED_SYMBOLS:
        raise SystemExit("RtcVibSensorsBundle required_symbols mismatch")
    arch = data.get("archive", {})
    if (not archive_path.is_file() or archive_path.name != ARCHIVE_NAME
            or arch.get("name") != ARCHIVE_NAME
            or archive_path.stat().st_size != arch.get("size")
            or sha256(archive_path) != arch.get("sha256")
            or archive_path.read_bytes()[:8] != b"!<arch>\n"):
        raise SystemExit("RtcVibSensorsBundle archive bytes do not match driver-bundle.json")
    producer = data.get("producer", {})
    if (producer.get("boot_arg_gate") != BOOT_ARG_GATE
            or producer.get("zero_mmio_write") is not True
            or producer.get("zero_rtc_write") is not True):
        raise SystemExit("RtcVibSensorsBundle producer safety metadata mismatch")
    prod_impl = producer.get("producer_implementation", {})
    if PRODUCER_SCRIPT_PATH not in prod_impl:
        raise SystemExit("RtcVibSensorsBundle producer_implementation missing compiler script hash")
    if prod_impl[PRODUCER_SCRIPT_PATH] != sha256(Path(__file__).resolve()):
        raise SystemExit("RtcVibSensorsBundle producer script SHA-256 mismatch")
    if repo is not None:
        if WORKFLOW_PATH in prod_impl:
            wf = repo / WORKFLOW_PATH
            if not wf.is_file() or sha256(wf) != prod_impl[WORKFLOW_PATH]:
                raise SystemExit("RtcVibSensorsBundle producer workflow SHA-256 mismatch")
        for rec in data.get("source_files", []):
            p = repo / rec["path"]
            if not p.is_file() or p.stat().st_size != rec["size"] or sha256(p) != rec["sha256"]:
                raise SystemExit(f"RtcVibSensorsBundle source hash mismatch: {rec['path']}")
    return {"ok": True, "schema": SCHEMA, "role": ROLE, "archive_sha256": arch["sha256"]}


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
    # XNU's own header roots (osfmk/mach and osfmk/libsa string.h) and the
    # generated MIG header root are needed exactly as the kext build sees them.
    base += ["-isystem", str(generated), "-isystem", str(xnu),
             "-isystem", str(xnu / "osfmk/libsa")]
    objects, steps = [], []
    for rel in COMPILE_SOURCES:
        obj = work / (Path(rel).stem + ".o")
        argv = base + ["-c", str(repo / rel), "-o", str(obj)]
        result = subprocess.run(argv, capture_output=True, text=True, env=env, check=False)
        steps.append({
            "component": "Pd1502RtcVibSensorsRo",
            "source": rel,
            "argv": argv,
            "exit_code": result.returncode,
            "stderr": result.stderr,
        })
        if result.returncode:
            (args.output / "compile-report.json").write_text(json.dumps(steps, indent=2) + "\n")
            if result.stderr:
                sys.stderr.write(result.stderr + "\n")
            raise SystemExit(f"{rel} compile failed; report preserved")
        objects.append(obj)
    combined = work / "Pd1502RtcVibSensorsRoDevice.o"
    helpers._run(
        ["/usr/bin/xcrun", "ld", "-r", "-arch", "arm64", "-o", str(combined), *map(str, objects)],
        env,
    )
    archive = work / ARCHIVE_NAME
    if archive.exists():
        raise SystemExit(f"Refusing to overwrite existing archive: {archive}")
    helpers._run(["/usr/bin/xcrun", "ar", "-rcs", str(archive), str(combined)], env)
    helpers.normalize_ar_timestamps(archive)
    symbols = archive_defined_symbols(archive)
    missing = sorted(set(EXPORTED_SYMBOLS) - symbols)
    if missing:
        raise SystemExit("RtcVibSensorsBundle archive does not export: " + ", ".join(missing))
    undefined = archive_undefined_symbols(archive)
    internal_undef = sorted(s for s in undefined if "pd1502" in s)
    if internal_undef:
        raise SystemExit("RtcVibSensorsBundle has unresolved internal symbols: " + ", ".join(internal_undef))
    unexpected = sorted(s for s in undefined if not s.startswith(ALLOWED_UNDEFINED_PREFIXES))
    if unexpected:
        raise SystemExit("RtcVibSensorsBundle has undefined symbols outside allowlist: " + ", ".join(unexpected))
    producer = {
        "mode": "compile",
        "clang": clang,
        "clang_version": helpers._run([clang, "--version"], env),
        "sdk": sdk,
        "objects": [{"path": o.name, "sha256": sha256(o)} for o in objects + [combined]],
        "exported_symbols": EXPORTED_SYMBOLS,
        "undefined_symbols": sorted(undefined),
        "steps": [{k: s[k] for k in ("component", "source", "exit_code")} for s in steps],
    }
    manifest = build_manifest(archive, sources, symbols=symbols, producer=producer, repo=repo)
    bundle = args.output / BUNDLE_DIR
    bundle.mkdir(parents=True, exist_ok=True)
    (bundle / ARCHIVE_NAME).write_bytes(archive.read_bytes())
    if sha256(bundle / ARCHIVE_NAME) != manifest["archive"]["sha256"]:
        raise SystemExit("RtcVibSensorsBundle archive changed while packaging")
    path = bundle / MANIFEST_NAME
    path.write_text(json.dumps(manifest, indent=2, sort_keys=True) + "\n")
    verify_bundle(path, bundle / ARCHIVE_NAME, repo=repo)
    print(path)
    return 0


def cmd_check(args) -> int:
    print(json.dumps(source_closure(args.repo_root.resolve(strict=True)), indent=2))
    return 0


def cmd_package(args) -> int:
    repo = args.repo_root.resolve(strict=True)
    archive = args.archive.resolve(strict=True)
    symbols = set(args.assume_symbols) if args.assume_symbols else archive_defined_symbols(archive)
    manifest = build_manifest(
        archive, source_closure(repo), symbols=symbols, producer={"mode": "package"}, repo=repo
    )
    bundle = args.output / BUNDLE_DIR
    bundle.mkdir(parents=True, exist_ok=True)
    (bundle / ARCHIVE_NAME).write_bytes(archive.read_bytes())
    if sha256(bundle / ARCHIVE_NAME) != manifest["archive"]["sha256"]:
        raise SystemExit("RtcVibSensorsBundle archive changed while packaging")
    path = bundle / MANIFEST_NAME
    path.write_text(json.dumps(manifest, indent=2, sort_keys=True) + "\n")
    verify_bundle(path, bundle / ARCHIVE_NAME, repo=repo)
    print(path)
    return 0


def cmd_verify(args) -> int:
    repo = args.repo_root.resolve(strict=True) if args.repo_root else None
    result = verify_bundle(args.manifest.resolve(strict=True), args.archive.resolve(strict=True), repo=repo)
    print(json.dumps(result, indent=2))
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
    verify = sub.add_parser("verify")
    verify.add_argument("--manifest", type=Path, required=True)
    verify.add_argument("--archive", type=Path, required=True)
    verify.add_argument("--repo-root", type=Path)
    verify.set_defaults(func=cmd_verify)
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
