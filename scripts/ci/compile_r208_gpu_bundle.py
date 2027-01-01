#!/usr/bin/env python3
"""Produce and verify the R208 GpuA306Bundle (libQcomGpuA306.a + driver-bundle.json).

Own opt-in channel for the M1/M2a strictly read-only Adreno 306 IOKit shell
(boot-arg y35a_gpu_a306_ro=1 default off, zero MMIO writes, IOService base only
without IOAcceleratorES/IOGLESBundleName). Storage, InputBundle, DisplayBundle,
KeyStoreBundle, AudioBundle, and BatteryBundle channels are not touched.

  check    offline: verify the source closure and print its hashes
  package  offline: bind an existing archive into GpuA306Bundle/driver-bundle.json
  verify   offline: validate bundle archive, manifest, required symbols, and producer SHA-256
  compile  CI (macOS + exact XNU installhdrs): compile, ld -r, archive, nm-audit, and package

Every hash written into driver-bundle.json is computed from bytes on disk at
package/compile time; nothing is copied from a manifest or typed by hand.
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
ROLE = "gpu-a306-ro"
ARCHIVE_NAME = "libQcomGpuA306.a"
BUNDLE_DIR = "GpuA306Bundle"
MANIFEST_NAME = "driver-bundle.json"
SCHEMA = "r208-gpu-a306-bundle-v1"
BOOT_ARG_GATE = "y35a_gpu_a306_ro=1"
COMPILE_SOURCES = (
    "drivers/QcomGpuA306/QcomGpuA306Driver.cpp",
    "drivers/QcomGpuA306/y35a_a306_userclient_core_v1.c",
)
# The v140 core is a C11 source compiled as C++ inside the kernel bundle so
# it shares one toolchain (clang++, -fno-exceptions, -fno-rtti) with the
# driver. The core header is extern "C" guarded, so the symbols are the
# same C names either way.
COMPILE_LANGUAGE = {
    "drivers/QcomGpuA306/y35a_a306_userclient_core_v1.c": "c++",
}
COMPONENTS = {
    "QcomGpuA306": {
        "entry": "drivers/QcomGpuA306/QcomGpuA306Driver.cpp",
        "files": [
            "drivers/QcomGpuA306/QcomGpuA306Driver.cpp",
            "drivers/QcomGpuA306/QcomGpuA306Driver.h",
            "drivers/QcomGpuA306/y35a_a306_gpu_gcc_ro_v1.h",
            "drivers/QcomGpuA306/y35a_a306_cb_ro_verify_v1.h",
            "drivers/QcomGpuA306/y35a_a306_ring_fence_core_v1.h",
            "drivers/QcomGpuA306/y35a_a306_pm4_v1.h",
            "drivers/QcomGpuA306/y35a_a306_userclient_core_v1.c",
            "drivers/QcomGpuA306/y35a_a306_userclient_core_v1.h",
            "drivers/QcomGpuA306/y35a_a306_userclient_contract_v1.h",
            "drivers/QcomGpuA306/y35a_a306_uc_adapter_v1.inc",
            "drivers/QcomGpuA306/y35a_cmdline_bitmap_v1.h",
        ],
        "symbol": "_native_qcom_gpu_a306_stats",
    },
}
REQUIRED_SYMBOLS = sorted(c["symbol"] for c in COMPONENTS.values())
EXPORTED_SYMBOLS = sorted(["_native_qcom_gpu_a306_stats"])
ALLOWED_UNDEFINED_PREFIXES = (
    "__ZN",
    "__ZNK",
    "__ZTV",
    "_IOLog",
    "_IOLock",
    "_lck_mtx_lock",
    "_lck_mtx_unlock",
    "_PE_parse_boot_argn",
    "_PE_boot_args",
    "_gIOKernelConfigTables",
    "_kOSBoolean",
    "_OSMetaClass",
    "_page_size",
    "___stack_chk_fail",
    "___stack_chk_guard",
)
INCLUDE_DIRS = ["drivers/QcomGpuA306"]
CONSUMER_CLI = ["--gpu-driver-archive", "--gpu-driver-manifest"]
PERSONALITY_PATCH = "patches/xnu/0013-qcom-gpu-a306-personality.patch"
WORKFLOW_PATH = ".github/workflows/r208-gpu-validation.yml"
PRODUCER_SCRIPT_PATH = "scripts/ci/compile_r208_gpu_bundle.py"
PERSONALITY_STACK_ANCHOR = "XNU_NATIVE_BATTERY"


def sha256(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def producer_implementation_hashes(repo: Path | None) -> dict[str, str]:
    """Hash the real producer script bytes (and workflow file when present)."""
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
        for rel in config["files"] + [PERSONALITY_PATCH]:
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
        raise SystemExit("GpuA306Bundle source closure incomplete: " + ", ".join(missing))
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
        raise SystemExit(f"GpuA306Bundle archive must be named {ARCHIVE_NAME}")
    if archive.read_bytes()[:8] != b"!<arch>\n":
        raise SystemExit("GpuA306Bundle archive is not an ar archive")
    missing = sorted(set(REQUIRED_SYMBOLS) - symbols)
    if missing:
        raise SystemExit("GpuA306Bundle archive does not export: " + ", ".join(missing))
    patch_record = next((s for s in sources if s["path"] == PERSONALITY_PATCH), None)
    enriched_producer = dict(producer)
    enriched_producer["producer_implementation"] = producer_implementation_hashes(repo)
    enriched_producer["personality_patch"] = patch_record
    enriched_producer["boot_arg_gate"] = BOOT_ARG_GATE
    enriched_producer["zero_mmio_write"] = True
    return {
        "schema": SCHEMA,
        "integration": {
            "role": ROLE,
            "force_load": True,
            "consumer": "scripts/build-xnu-4903-native.py",
            "cli": CONSUMER_CLI,
            "boot_arg_gate": BOOT_ARG_GATE,
            "zero_mmio_write": True,
            "io_accelerator_es_enabled": False,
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
        raise SystemExit(f"GpuA306Bundle schema must be {SCHEMA!r}")
    integ = data.get("integration", {})
    if integ.get("role") != ROLE or integ.get("force_load") is not True:
        raise SystemExit(f"GpuA306Bundle integration role/force_load mismatch")
    if integ.get("boot_arg_gate") != BOOT_ARG_GATE or integ.get("zero_mmio_write") is not True:
        raise SystemExit("GpuA306Bundle safety gate contract mismatch")
    if integ.get("io_accelerator_es_enabled") is not False:
        raise SystemExit("GpuA306Bundle M1/M2a staging must keep io_accelerator_es_enabled=false")
    if data.get("components") != list(COMPONENTS):
        raise SystemExit("GpuA306Bundle components mismatch")
    if data.get("xnu_commit") != XNU_COMMIT:
        raise SystemExit("GpuA306Bundle xnu_commit mismatch")
    if sorted(data.get("required_symbols", [])) != REQUIRED_SYMBOLS:
        raise SystemExit("GpuA306Bundle required_symbols mismatch")
    arch = data.get("archive", {})
    if (not archive_path.is_file() or archive_path.name != ARCHIVE_NAME
            or arch.get("name") != ARCHIVE_NAME
            or archive_path.stat().st_size != arch.get("size")
            or sha256(archive_path) != arch.get("sha256")
            or archive_path.read_bytes()[:8] != b"!<arch>\n"):
        raise SystemExit("GpuA306Bundle archive bytes do not match driver-bundle.json")
    producer = data.get("producer", {})
    if producer.get("boot_arg_gate") != BOOT_ARG_GATE or producer.get("zero_mmio_write") is not True:
        raise SystemExit("GpuA306Bundle producer safety metadata mismatch")
    prod_impl = producer.get("producer_implementation", {})
    if PRODUCER_SCRIPT_PATH not in prod_impl:
        raise SystemExit("GpuA306Bundle producer_implementation missing compiler script hash")
    actual_script_sha = sha256(Path(__file__).resolve())
    if prod_impl[PRODUCER_SCRIPT_PATH] != actual_script_sha:
        raise SystemExit("GpuA306Bundle producer script SHA-256 mismatch")
    if repo is not None:
        if WORKFLOW_PATH in prod_impl:
            wf = repo / WORKFLOW_PATH
            if not wf.is_file() or sha256(wf) != prod_impl[WORKFLOW_PATH]:
                raise SystemExit("GpuA306Bundle producer workflow SHA-256 mismatch")
        for rec in data.get("source_files", []):
            p = repo / rec["path"]
            if not p.is_file() or p.stat().st_size != rec["size"] or sha256(p) != rec["sha256"]:
                raise SystemExit(f"GpuA306Bundle source hash mismatch: {rec['path']}")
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
    objects, steps = [], []
    for rel in COMPILE_SOURCES:
        obj = work / (Path(rel).stem + ".o")
        lang = COMPILE_LANGUAGE.get(rel)
        argv = base + (["-x", lang] if lang else []) + ["-c", str(repo / rel), "-o", str(obj)]
        result = subprocess.run(argv, capture_output=True, text=True, env=env, check=False)
        steps.append({
            "component": "QcomGpuA306",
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
    combined = work / "QcomGpuA306.o"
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
        raise SystemExit("GpuA306Bundle archive does not export: " + ", ".join(missing))
    undefined = archive_undefined_symbols(archive)
    internal_undef = sorted(s for s in undefined if "qcom_gpu_a306" in s)
    if internal_undef:
        raise SystemExit("GpuA306Bundle has unresolved internal symbols: " + ", ".join(internal_undef))
    unexpected = sorted(s for s in undefined if not s.startswith(ALLOWED_UNDEFINED_PREFIXES))
    if unexpected:
        raise SystemExit("GpuA306Bundle has undefined symbols outside allowlist: " + ", ".join(unexpected))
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
        raise SystemExit("GpuA306Bundle archive changed while packaging")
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
        raise SystemExit("GpuA306Bundle archive changed while packaging")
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
