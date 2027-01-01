#!/usr/bin/env python3
"""Plan or run the exact UniXNU native build described by a JSON manifest."""

from __future__ import annotations

import argparse
import hashlib
import json
import os
import subprocess
from pathlib import Path
import sys
sys.path.insert(0, str(Path(__file__).resolve().parent))
from compile_r208_sdcard import validate_ar_extraction_metadata


def sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def tree_sha256(path: Path) -> str:
    root = path.resolve(strict=True)
    if not root.is_dir():
        raise SystemExit(f"native input is not a directory: {root}")
    digest = hashlib.sha256()
    for item in sorted(root.rglob("*"), key=lambda value: value.relative_to(root).as_posix()):
        relative = item.relative_to(root).as_posix().encode("utf-8")
        mode = item.lstat().st_mode
        kind = b"L" if item.is_symlink() else b"D" if item.is_dir() else b"F"
        digest.update(kind)
        digest.update(len(relative).to_bytes(4, "big"))
        digest.update(relative)
        digest.update((mode & 0o777).to_bytes(4, "big"))
        if item.is_symlink():
            digest.update(os.readlink(item).encode("utf-8"))
        elif item.is_file():
            digest.update(bytes.fromhex(sha256(item)))
        elif not item.is_dir():
            raise SystemExit(f"unsupported native input entry: {item}")
    return digest.hexdigest()


def resolve(root: Path, value: str | None, label: str = "path") -> Path | None:
    if not value:
        return None
    path = Path(value)
    if path.is_absolute():
        raise SystemExit(f"native manifest {label} must be repository-relative: {value}")
    resolved = (root / path).resolve()
    try:
        resolved.relative_to(root.resolve())
    except ValueError as error:
        raise SystemExit(f"native manifest {label} escapes repository root: {value}") from error
    return root / path


def validate_native_provenance(manifest: dict, repo_root: Path) -> dict:
    source_provenance_path = resolve(repo_root, manifest.get("source_provenance"), "source_provenance")
    if source_provenance_path is None or not source_provenance_path.is_file():
        raise SystemExit("native source provenance is missing")
    source_provenance = json.loads(source_provenance_path.read_text())
    phase_a_contract = manifest.get("phase_a_amfi")
    if (isinstance(phase_a_contract, dict)
            and phase_a_contract.get("status") == "pin-audit-pending"):
        raise SystemExit("Phase-A AMFI source pins are pending; native build is prohibited")
    actual_provenance_sha = sha256(source_provenance_path)
    if actual_provenance_sha != manifest.get("source_provenance_sha256"):
        raise SystemExit(
            "native source provenance SHA-256 does not match native build manifest: "
            f"expected {manifest.get('source_provenance_sha256')!r}, actual {actual_provenance_sha}"
        )
    source = source_provenance.get("source", {})
    if source.get("commit") != manifest.get("source_ref"):
        raise SystemExit("native source provenance commit does not match source_ref")
    expected_patches = [
        {key: item.get(key) for key in ("order", "target_tree", "path", "sha256")}
        for item in manifest.get("patches", [])
    ]
    provenance_patches = [
        {key: item.get(key) for key in ("order", "target_tree", "path", "sha256")}
        for item in source_provenance.get("patches", [])
    ]
    if provenance_patches != expected_patches:
        raise SystemExit("ordered XNU patch list differs from source provenance")
    expected_external = manifest.get("external_driver_patches", [])
    actual_external = source_provenance.get("external_driver_patches", [])
    normalized_external = lambda entries: [
        {key: item.get(key) for key in ("scope", "path", "sha256")}
        for item in entries
    ]
    if normalized_external(actual_external) != normalized_external(expected_external):
        raise SystemExit("external driver patch list differs from source provenance")
    if source_provenance.get("source_diff") is not None:
        raise SystemExit("native source provenance unexpectedly includes a source diff")
    dependencies = source_provenance.get("kernel_dependency_versions", {})
    native_inputs = manifest.get("native_inputs", {})
    dependency_map = {
        "libdispatch": native_inputs.get("libdispatch_tag"),
        "libplatform": native_inputs.get("libplatform_tag"),
    }
    if dependencies != dependency_map:
        raise SystemExit("kernel dependency versions differ from native build manifest")
    commit_map = {
        "availability": native_inputs.get("availability_commit"),
        "libdispatch": native_inputs.get("libdispatch_commit"),
        "libplatform": native_inputs.get("libplatform_commit"),
        "llvm": native_inputs.get("llvm_commit"),
        "libc": native_inputs.get("libc_commit"),
    }
    # exp-31 vendored slices: pins are optional so older candidates keep
    # validating, but when present they must match the provenance map.
    for key, field in (("minicrypto", "minicrypto_source_commit"),
                       ("hfs", "hfs_source_commit"),
                       ("miniamfi", "miniamfi_source_commit")):
        if native_inputs.get(field) is not None:
            commit_map[key] = native_inputs[field]
    if source_provenance.get("native_input_commits") != commit_map:
        raise SystemExit("native input commits differ from source provenance")
    expected_prelink = manifest.get("prelink_abi")
    if expected_prelink is not None and source_provenance.get("prelink_abi") != expected_prelink:
        raise SystemExit("prelink ABI contract differs from source provenance")
    for contract_name in ("apfs_preroot_provider", "data_mount"):
        manifest_contract = manifest.get(contract_name)
        provenance_contract = source_provenance.get(contract_name)
        if manifest_contract is None and provenance_contract is None:
            continue
        if isinstance(manifest_contract, dict) and isinstance(provenance_contract, dict):
            comparable_manifest = {key: value for key, value in manifest_contract.items()
                                   if key not in {"linked_status", "runtime_status"}}
            comparable_provenance = {key: value for key, value in provenance_contract.items()
                                     if key not in {"linked_status", "runtime_status"}}
            if comparable_manifest != comparable_provenance:
                raise SystemExit(f"{contract_name} contract differs from native source provenance")

    provider = manifest.get("apfs_preroot_provider")
    data_mount = manifest.get("data_mount")
    if provider is not None and (provider.get("version") != 2
            or provider.get("patch") != "patches/xnu/native-y35a-apfs-preroot-provider-v2.patch"
            or provider.get("status") != "source-bound-fail-closed-native-candidate"
            or provider.get("device_run_allowed") is not False):
        raise SystemExit("native APFS provider contract is not the bounded v2 candidate")
    if data_mount is not None and (data_mount.get("version") != 2
            or data_mount.get("patch") != "patches/xnu/native-y35a-data-mount-v2.patch"
            or data_mount.get("status") != "source-bound-native-candidate"
            or data_mount.get("device_run_allowed") is not False):
        raise SystemExit("native Data mount contract is not the bounded v2 candidate")
    provenance_phase_a = source_provenance.get("phase_a_amfi")
    phase_a_enabled = "--phase-a-amfi" in manifest.get("build", {}).get("flags", [])
    if phase_a_enabled:
        if not isinstance(phase_a_contract, dict) or provenance_phase_a != phase_a_contract:
            raise SystemExit("Phase-A AMFI manifest and source-provenance contracts differ")
        if (phase_a_contract.get("patch") is None
                or phase_a_contract.get("patch_sha256") is None
                or phase_a_contract.get("device_run_allowed") is not False
                or phase_a_contract.get("original_amfi_kext_selected_for_prelink") is not False):
            raise SystemExit("Phase-A AMFI contract is incomplete or exceeds offline scope")
        if (phase_a_contract.get("status") not in
                ("phase-a-hack-source-bound", "miniamfi-swap-source-bound")
                or set(phase_a_contract.get("patch_sha256", "")) == {"0"}):
            raise SystemExit("Phase-A AMFI source pins are pending; native build is prohibited")
        phase_patch = {item.get("path"): item.get("sha256")
                       for item in manifest.get("patches", [])}
        if phase_patch.get(phase_a_contract.get("patch")) != phase_a_contract.get("patch_sha256"):
            raise SystemExit("Phase-A AMFI patch is not bound by the ordered patch list")
    elif phase_a_contract is not None or provenance_phase_a is not None:
        raise SystemExit("Phase-A AMFI contract is present without its explicit build flag")
    static_contract = manifest.get("static_verification", {})
    static_path = resolve(repo_root, static_contract.get("script"), "static_verification.script")
    if (source_provenance.get("static_verification", {}).get("script")
            != static_contract.get("script")
            or source_provenance.get("static_verification", {}).get("sha256")
            != static_contract.get("sha256")
            or static_path is None or not static_path.is_file()
            or sha256(static_path) != static_contract.get("sha256")):
        raise SystemExit("candidate-specific static verifier does not match source provenance")
    return source_provenance


def validate_native_inputs_manifest(
    path: Path, expected: dict, *, source_ref: str,
    fakeroot: Path, sdk_overlay: Path, xcrun_wrapper: Path,
) -> dict:
    if not path.is_file():
        raise SystemExit(f"native inputs manifest is missing: {path}")
    data = json.loads(path.read_text())
    actual = data.get("source", {})
    expected_values = {
        "xnu_commit": source_ref,
        "availability_tag": expected.get("availability_tag"),
        "availability_commit": expected.get("availability_commit"),
        "libdispatch_tag": expected.get("libdispatch_tag"),
        "libdispatch_commit": expected.get("libdispatch_commit"),
        "libplatform_tag": expected.get("libplatform_tag"),
        "libplatform_commit": expected.get("libplatform_commit"),
        "llvm_commit": expected.get("llvm_commit"),
        "libc_commit": expected.get("libc_commit"),
    }
    if actual != expected_values:
        raise SystemExit(
            "prepared native input versions do not match manifest: "
            f"expected {expected_values}, found {actual}"
        )
    for key in ("fakeroot_sha256", "sdk_overlay_sha256", "xcrun_wrapper_sha256"):
        value = data.get("trees", {}).get(key)
        if not isinstance(value, str) or len(value) != 64:
            raise SystemExit(f"native inputs manifest has invalid {key}")
    actual_paths = {
        "fakeroot": fakeroot.resolve(strict=True),
        "sdk_overlay": sdk_overlay.resolve(strict=True),
        "xcrun_wrapper": xcrun_wrapper.resolve(strict=True),
    }
    for key, actual_path in actual_paths.items():
        recorded = Path(data.get("paths", {}).get(key, "")).resolve(strict=True)
        if recorded != actual_path:
            raise SystemExit(f"prepared native input path mismatch: {key}")
    if not os.access(xcrun_wrapper, os.X_OK):
        raise SystemExit("prepared xcrun wrapper is not executable")
    actual_trees = {
        "fakeroot_sha256": tree_sha256(fakeroot),
        "sdk_overlay_sha256": tree_sha256(sdk_overlay),
        "xcrun_wrapper_sha256": sha256(xcrun_wrapper),
    }
    if any(data.get("trees", {}).get(key) != value for key, value in actual_trees.items()):
        raise SystemExit("prepared native input tree hash does not match its manifest")
    return data


def validate_static_verifier(manifest: dict, repo_root: Path) -> tuple[Path, str]:
    contract = manifest.get("static_verification", {})
    path = resolve(repo_root, contract.get("script"), "static_verification.script")
    expected = contract.get("sha256")
    if path is None or not path.is_file() or not expected:
        raise SystemExit("native static verifier path and SHA-256 are required")
    actual = sha256(path)
    if actual != expected:
        raise SystemExit("native static verifier SHA-256 does not match native manifest")
    return path, actual


def append_static_verifier_args(command: list[str], verifier: Path, digest: str) -> None:
    """Append the candidate verifier contract exactly once."""
    if "--static-verifier" in command or "--static-verifier-sha256" in command:
        raise ValueError("static verifier arguments must not be duplicated")
    command.extend(["--static-verifier", str(verifier),
                    "--static-verifier-sha256", digest])


LIBPTHREAD_REVISION = "b4b8795e1d4030f45efe04947773b265240ce03c"


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--manifest", type=Path, required=True)
    parser.add_argument("--source-root", type=Path, required=True)
    parser.add_argument("--run-root", type=Path, required=True)
    parser.add_argument("--developer-dir", type=Path, required=True)
    parser.add_argument("--repo-root", type=Path, default=Path.cwd())
    parser.add_argument("--source-ref", required=True)
    parser.add_argument("--native-inputs-manifest", type=Path, required=True)
    parser.add_argument("--driver-run-id", required=True, type=int)
    parser.add_argument("--driver-artifact-name", required=True)
    parser.add_argument("--driver-head-branch", required=True)
    parser.add_argument("--plan-only", action="store_true")
    parser.add_argument("--earlylog-default-on", type=int, choices=(0, 1), default=0,
                        help="explicit v144 earlylog default opt-in, forwarded only when 1")
    parser.add_argument("--fakeroot", type=Path)
    parser.add_argument("--sdk-overlay", type=Path)
    parser.add_argument("--xcrun-wrapper", type=Path)
    parser.add_argument("--driver-archive", type=Path, action="append")
    parser.add_argument("--driver-manifest", type=Path)
    parser.add_argument("--input-driver-archive", type=Path, action="append",
                        help="M7: touch/HID InputBundle archive; required iff manifest has input_driver_artifact")
    parser.add_argument("--input-driver-manifest", type=Path,
                        help="M7: InputBundle driver-bundle.json; required iff manifest has input_driver_artifact")
    parser.add_argument("--display-driver-archive", type=Path, action="append",
                        help="W8-3: QcomDisplay DisplayBundle archive; required iff manifest has display_driver_artifact")
    parser.add_argument("--display-driver-manifest", type=Path,
                        help="W8-3: DisplayBundle driver-bundle.json; required iff manifest has display_driver_artifact")
    parser.add_argument("--keystore-driver-archive", type=Path, action="append",
                        help="W10-4: QcomKeyStore KeyStoreBundle archive; required iff manifest has keystore_driver_artifact")
    parser.add_argument("--keystore-driver-manifest", type=Path,
                        help="W10-4: KeyStoreBundle driver-bundle.json; required iff manifest has keystore_driver_artifact")
    parser.add_argument("--audio-driver-archive", type=Path, action="append",
                        help="QcomAudio AudioBundle archive; required iff manifest has audio_driver_artifact")
    parser.add_argument("--audio-driver-manifest", type=Path,
                        help="AudioBundle driver-bundle.json; required iff manifest has audio_driver_artifact")
    parser.add_argument("--battery-driver-archive", type=Path, action="append",
                        help="QcomBattery BatteryBundle archive; required iff manifest has battery_driver_artifact")
    parser.add_argument("--battery-driver-manifest", type=Path,
                        help="BatteryBundle driver-bundle.json; required iff manifest has battery_driver_artifact")
    parser.add_argument("--gpu-driver-archive", type=Path, action="append",
                        help="QcomGpuA306 GpuA306Bundle archive; required iff manifest has gpu_driver_artifact")
    parser.add_argument("--gpu-driver-manifest", type=Path,
                        help="GpuA306Bundle driver-bundle.json; required iff manifest has gpu_driver_artifact")
    parser.add_argument("--camera-driver-archive", type=Path, action="append",
                        help="QcomCamera CameraBundle archive; required iff manifest has camera_driver_artifact")
    parser.add_argument("--camera-driver-manifest", type=Path,
                        help="CameraBundle driver-bundle.json; required iff manifest has camera_driver_artifact")
    parser.add_argument("--wifi-driver-archive", type=Path, action="append",
                        help="QcomWcnssWifi WifiBundle archive; required iff manifest has wifi_driver_artifact")
    parser.add_argument("--wifi-driver-manifest", type=Path,
                        help="WifiBundle driver-bundle.json; required iff manifest has wifi_driver_artifact")
    parser.add_argument("--aux-lib-archive", type=Path,
                        help="Y35A aux-lib v6 probe archive (libY35aAux.a); optional opt-in link hook passed "
                             "straight through to build-xnu-4903-native.py, default off when omitted")
    parser.add_argument("--aux-lib-sha256",
                        help="expected SHA-256 of --aux-lib-archive; optional opt-in, forwarded verbatim "
                             "to build-xnu-4903-native.py via --aux-lib-sha256, default off when omitted")
    parser.add_argument("--libpthread-source", type=Path,
                        help="exp47: libpthread-330.250.2 checkout; required iff manifest has libpthread")
    args = parser.parse_args()

    repo_root = args.repo_root.resolve()
    manifest_path = args.manifest.resolve()
    manifest = json.loads(manifest_path.read_text())
    failures: list[str] = []
    for key in ("source_ref", "source_provenance", "native_inputs", "driver_artifact",
                "static_verification", "patches", "build"):
        if key not in manifest:
            failures.append(f"missing manifest field: {key}")
    patches = manifest.get("patches", [])
    if not isinstance(patches, list) or not patches:
        failures.append("patches must be a non-empty ordered list")
    if not args.source_root.is_dir():
        failures.append(f"source root missing: {args.source_root}")
    if not args.developer_dir.is_dir():
        failures.append(f"developer dir missing: {args.developer_dir}")
    for name, value in (
        ("--fakeroot", args.fakeroot), ("--sdk-overlay", args.sdk_overlay),
        ("--xcrun-wrapper", args.xcrun_wrapper),
        ("--driver-manifest", args.driver_manifest),
    ):
        if value is None:
            failures.append(f"{name} is required for the R208 native build contract")
    if not args.driver_archive:
        failures.append("at least one --driver-archive is required for the R208 native build contract")
    libpthread_patch_paths: list[Path] = []
    lp = manifest.get("libpthread")
    if lp is not None:
        if not isinstance(lp, dict):
            failures.append("manifest libpthread must be an object")
            lp = {}
        if lp.get("source_commit") != LIBPTHREAD_REVISION:
            failures.append("manifest libpthread.source_commit is not the pinned 330.250.2 commit")
        if args.libpthread_source is None or not args.libpthread_source.is_dir():
            failures.append("manifest libpthread block requires an existing --libpthread-source")
        else:
            head = subprocess.run(["git", "-C", str(args.libpthread_source), "rev-parse", "HEAD"],
                                  capture_output=True, text=True, check=False).stdout.strip()
            if head != LIBPTHREAD_REVISION:
                failures.append("--libpthread-source HEAD does not match pinned libpthread commit")
        for item in lp.get("patches", []):
            path = resolve(repo_root, item.get("path"), "libpthread.patches.path")
            if path is None or not path.is_file() or sha256(path) != item.get("sha256"):
                failures.append(f"libpthread patch missing or sha256 mismatch: {item.get('path')}")
            else:
                libpthread_patch_paths.append(path)
        producer = lp.get("producer", {})
        producer_path = repo_root / str(producer.get("path", ""))
        if not producer_path.is_file() or sha256(producer_path) != producer.get("sha256"):
            failures.append("libpthread producer script missing or sha256 mismatch")
    elif args.libpthread_source is not None:
        failures.append("--libpthread-source given but manifest has no libpthread block")
    ida = manifest.get("input_driver_artifact")
    if ida is not None:
        if not isinstance(ida, dict):
            failures.append("manifest input_driver_artifact must be an object")
            ida = {}
        archives = args.input_driver_archive or []
        if len(archives) != 1 or args.input_driver_manifest is None:
            failures.append("manifest input_driver_artifact requires exactly one --input-driver-archive and --input-driver-manifest")
        else:
            pin = ida.get("archive", {})
            a = archives[0]
            if (not a.is_file() or a.name != pin.get("name") or a.stat().st_size != pin.get("size")
                    or sha256(a) != pin.get("sha256")):
                failures.append("--input-driver-archive bytes do not match manifest input_driver_artifact.archive")
            mf = args.input_driver_manifest
            if not mf.is_file() or sha256(mf) != ida.get("bundle_manifest", {}).get("sha256"):
                failures.append("--input-driver-manifest sha256 does not match manifest input_driver_artifact.bundle_manifest")
    elif args.input_driver_archive or args.input_driver_manifest is not None:
        failures.append("--input-driver-* given but manifest has no input_driver_artifact block")
    dda = manifest.get("display_driver_artifact")
    if dda is not None:
        if not isinstance(dda, dict):
            failures.append("manifest display_driver_artifact must be an object")
            dda = {}
        for key in ("name", "head_sha", "artifact_zip_digest"):
            if not isinstance(dda.get(key), str) or not dda.get(key):
                failures.append(f"manifest display_driver_artifact.{key} is required")
        for key in ("run_id", "artifact_id"):
            if not isinstance(dda.get(key), int):
                failures.append(f"manifest display_driver_artifact.{key} must be an integer")
        archives = args.display_driver_archive or []
        if len(archives) != 1 or args.display_driver_manifest is None:
            failures.append("manifest display_driver_artifact requires exactly one --display-driver-archive and --display-driver-manifest")
        else:
            pin = dda.get("archive", {}) if isinstance(dda.get("archive"), dict) else {}
            a = archives[0]
            if (not a.is_file() or a.name != "libQcomDisplay.a" or a.name != pin.get("name")
                    or a.stat().st_size != pin.get("size") or sha256(a) != pin.get("sha256")):
                failures.append("--display-driver-archive bytes do not match manifest display_driver_artifact.archive")
            mf = args.display_driver_manifest
            bm = dda.get("bundle_manifest", {}) if isinstance(dda.get("bundle_manifest"), dict) else {}
            if not mf.is_file() or sha256(mf) != bm.get("sha256"):
                failures.append("--display-driver-manifest sha256 does not match manifest display_driver_artifact.bundle_manifest")
    elif args.display_driver_archive or args.display_driver_manifest is not None:
        failures.append("--display-driver-* given but manifest has no display_driver_artifact block")
    kda = manifest.get("keystore_driver_artifact")
    if kda is not None:
        if not isinstance(kda, dict):
            failures.append("manifest keystore_driver_artifact must be an object")
            kda = {}
        for key in ("name", "head_sha", "artifact_zip_digest"):
            if not isinstance(kda.get(key), str) or not kda.get(key):
                failures.append(f"manifest keystore_driver_artifact.{key} is required")
        for key in ("run_id", "artifact_id"):
            if not isinstance(kda.get(key), int):
                failures.append(f"manifest keystore_driver_artifact.{key} must be an integer")
        archives = args.keystore_driver_archive or []
        if len(archives) != 1 or args.keystore_driver_manifest is None:
            failures.append("manifest keystore_driver_artifact requires exactly one --keystore-driver-archive and --keystore-driver-manifest")
        else:
            pin = kda.get("archive", {}) if isinstance(kda.get("archive"), dict) else {}
            a = archives[0]
            if (not a.is_file() or a.name != "libQcomKeyStore.a" or a.name != pin.get("name")
                    or a.stat().st_size != pin.get("size") or sha256(a) != pin.get("sha256")):
                failures.append("--keystore-driver-archive bytes do not match manifest keystore_driver_artifact.archive")
            mf = args.keystore_driver_manifest
            bm = kda.get("bundle_manifest", {}) if isinstance(kda.get("bundle_manifest"), dict) else {}
            if not mf.is_file() or sha256(mf) != bm.get("sha256"):
                failures.append("--keystore-driver-manifest sha256 does not match manifest keystore_driver_artifact.bundle_manifest")
    elif args.keystore_driver_archive or args.keystore_driver_manifest is not None:
        failures.append("--keystore-driver-* given but manifest has no keystore_driver_artifact block")
    ada = manifest.get("audio_driver_artifact")
    if ada is not None:
        if not isinstance(ada, dict):
            failures.append("manifest audio_driver_artifact must be an object")
            ada = {}
        for key in ("name", "head_sha", "artifact_zip_digest"):
            if not isinstance(ada.get(key), str) or not ada.get(key):
                failures.append(f"manifest audio_driver_artifact.{key} is required")
        for key in ("run_id", "artifact_id"):
            if not isinstance(ada.get(key), int):
                failures.append(f"manifest audio_driver_artifact.{key} must be an integer")
        archives = args.audio_driver_archive or []
        if len(archives) != 1 or args.audio_driver_manifest is None:
            failures.append("manifest audio_driver_artifact requires exactly one --audio-driver-archive and --audio-driver-manifest")
        else:
            pin = ada.get("archive", {}) if isinstance(ada.get("archive"), dict) else {}
            a = archives[0]
            if (not a.is_file() or a.name != "libQcomAudio.a" or a.name != pin.get("name")
                    or a.stat().st_size != pin.get("size") or sha256(a) != pin.get("sha256")):
                failures.append("--audio-driver-archive bytes do not match manifest audio_driver_artifact.archive")
            mf = args.audio_driver_manifest
            bm = ada.get("bundle_manifest", {}) if isinstance(ada.get("bundle_manifest"), dict) else {}
            if not mf.is_file() or sha256(mf) != bm.get("sha256"):
                failures.append("--audio-driver-manifest sha256 does not match manifest audio_driver_artifact.bundle_manifest")
    elif args.audio_driver_archive or args.audio_driver_manifest is not None:
        failures.append("--audio-driver-* given but manifest has no audio_driver_artifact block")
    bda = manifest.get("battery_driver_artifact")
    if bda is not None:
        if not isinstance(bda, dict):
            failures.append("manifest battery_driver_artifact must be an object")
            bda = {}
        for key in ("name", "head_sha", "artifact_zip_digest"):
            if not isinstance(bda.get(key), str) or not bda.get(key):
                failures.append(f"manifest battery_driver_artifact.{key} is required")
        for key in ("run_id", "artifact_id"):
            if not isinstance(bda.get(key), int):
                failures.append(f"manifest battery_driver_artifact.{key} must be an integer")
        archives = args.battery_driver_archive or []
        if len(archives) != 1 or args.battery_driver_manifest is None:
            failures.append("manifest battery_driver_artifact requires exactly one --battery-driver-archive and --battery-driver-manifest")
        else:
            pin = bda.get("archive", {}) if isinstance(bda.get("archive"), dict) else {}
            a = archives[0]
            if (not a.is_file() or a.name != "libQcomBattery.a" or a.name != pin.get("name")
                    or a.stat().st_size != pin.get("size") or sha256(a) != pin.get("sha256")):
                failures.append("--battery-driver-archive bytes do not match manifest battery_driver_artifact.archive")
            mf = args.battery_driver_manifest
            bm = bda.get("bundle_manifest", {}) if isinstance(bda.get("bundle_manifest"), dict) else {}
            if not mf.is_file() or sha256(mf) != bm.get("sha256"):
                failures.append("--battery-driver-manifest sha256 does not match manifest battery_driver_artifact.bundle_manifest")
    elif args.battery_driver_archive or args.battery_driver_manifest is not None:
        failures.append("--battery-driver-* given but manifest has no battery_driver_artifact block")
    gda = manifest.get("gpu_driver_artifact")
    if gda is not None:
        if not isinstance(gda, dict):
            failures.append("manifest gpu_driver_artifact must be an object")
            gda = {}
        for key in ("name", "head_sha", "artifact_zip_digest"):
            if not isinstance(gda.get(key), str) or not gda.get(key):
                failures.append(f"manifest gpu_driver_artifact.{key} is required")
        for key in ("run_id", "artifact_id"):
            if not isinstance(gda.get(key), int):
                failures.append(f"manifest gpu_driver_artifact.{key} must be an integer")
        archives = args.gpu_driver_archive or []
        if len(archives) != 1 or args.gpu_driver_manifest is None:
            failures.append("manifest gpu_driver_artifact requires exactly one --gpu-driver-archive and --gpu-driver-manifest")
        else:
            pin = gda.get("archive", {}) if isinstance(gda.get("archive"), dict) else {}
            a = archives[0]
            if (not a.is_file() or a.name != "libQcomGpuA306.a" or a.name != pin.get("name")
                    or a.stat().st_size != pin.get("size") or sha256(a) != pin.get("sha256")):
                failures.append("--gpu-driver-archive bytes do not match manifest gpu_driver_artifact.archive")
            mf = args.gpu_driver_manifest
            bm = gda.get("bundle_manifest", {}) if isinstance(gda.get("bundle_manifest"), dict) else {}
            if not mf.is_file() or sha256(mf) != bm.get("sha256"):
                failures.append("--gpu-driver-manifest sha256 does not match manifest gpu_driver_artifact.bundle_manifest")
    elif args.gpu_driver_archive or args.gpu_driver_manifest is not None:
        failures.append("--gpu-driver-* given but manifest has no gpu_driver_artifact block")
    cda = manifest.get("camera_driver_artifact")
    if cda is not None:
        if not isinstance(cda, dict):
            failures.append("manifest camera_driver_artifact must be an object")
            cda = {}
        for key in ("name", "head_sha", "artifact_zip_digest"):
            if not isinstance(cda.get(key), str) or not cda.get(key):
                failures.append(f"manifest camera_driver_artifact.{key} is required")
        for key in ("run_id", "artifact_id"):
            if not isinstance(cda.get(key), int):
                failures.append(f"manifest camera_driver_artifact.{key} must be an integer")
        archives = args.camera_driver_archive or []
        if len(archives) != 1 or args.camera_driver_manifest is None:
            failures.append("manifest camera_driver_artifact requires exactly one --camera-driver-archive and --camera-driver-manifest")
        else:
            pin = cda.get("archive", {}) if isinstance(cda.get("archive"), dict) else {}
            a = archives[0]
            if (not a.is_file() or a.name != "libQcomCamera.a" or a.name != pin.get("name")
                    or a.stat().st_size != pin.get("size") or sha256(a) != pin.get("sha256")):
                failures.append("--camera-driver-archive bytes do not match manifest camera_driver_artifact.archive")
            mf = args.camera_driver_manifest
            bm = cda.get("bundle_manifest", {}) if isinstance(cda.get("bundle_manifest"), dict) else {}
            if not mf.is_file() or sha256(mf) != bm.get("sha256"):
                failures.append("--camera-driver-manifest sha256 does not match manifest camera_driver_artifact.bundle_manifest")
    elif args.camera_driver_archive or args.camera_driver_manifest is not None:
        failures.append("--camera-driver-* given but manifest has no camera_driver_artifact block")
    wda = manifest.get("wifi_driver_artifact")
    if wda is not None:
        if not isinstance(wda, dict):
            failures.append("manifest wifi_driver_artifact must be an object")
            wda = {}
        for key in ("name", "head_sha", "artifact_zip_digest"):
            if not isinstance(wda.get(key), str) or not wda.get(key):
                failures.append(f"manifest wifi_driver_artifact.{key} is required")
        for key in ("run_id", "artifact_id"):
            if not isinstance(wda.get(key), int):
                failures.append(f"manifest wifi_driver_artifact.{key} must be an integer")
        archives = args.wifi_driver_archive or []
        if len(archives) != 1 or args.wifi_driver_manifest is None:
            failures.append("manifest wifi_driver_artifact requires exactly one --wifi-driver-archive and --wifi-driver-manifest")
        else:
            pin = wda.get("archive", {}) if isinstance(wda.get("archive"), dict) else {}
            a = archives[0]
            if (not a.is_file() or a.name != "libQcomWcnssWifi.a" or a.name != pin.get("name")
                    or a.stat().st_size != pin.get("size") or sha256(a) != pin.get("sha256")):
                failures.append("--wifi-driver-archive bytes do not match manifest wifi_driver_artifact.archive")
            mf = args.wifi_driver_manifest
            bm = wda.get("bundle_manifest", {}) if isinstance(wda.get("bundle_manifest"), dict) else {}
            if not mf.is_file() or sha256(mf) != bm.get("sha256"):
                failures.append("--wifi-driver-manifest sha256 does not match manifest wifi_driver_artifact.bundle_manifest")
    elif args.wifi_driver_archive or args.wifi_driver_manifest is not None:
        failures.append("--wifi-driver-* given but manifest has no wifi_driver_artifact block")
    if manifest.get("source_ref") != args.source_ref:
        failures.append("workflow source_ref does not match native manifest")
    if not isinstance(manifest.get("driver_artifact"), dict):
        failures.append("native manifest driver_artifact must be an object")
    else:
        pinned_driver = manifest["driver_artifact"]
        if pinned_driver.get("run_id") != args.driver_run_id:
            failures.append("selected driver run ID does not match native manifest")
        if pinned_driver.get("name") != args.driver_artifact_name:
            failures.append("selected driver artifact name does not match native manifest")
        if pinned_driver.get("head_branch") != args.driver_head_branch:
            failures.append("selected driver artifact branch does not match native manifest")
        if isinstance(pinned_driver.get("drivers"), list):
            composition = pinned_driver.get("composition", {})
            payload = composition.get("archive_payload_member", {})
            if payload.get("name") != "QcomStorage.o":
                failures.append("native manifest must bind the exact QcomStorage.o archive member name")
            try:
                validate_ar_extraction_metadata(payload.get("extraction"), payload.get("size"))
            except ValueError as error:
                failures.append(f"native manifest archive extraction metadata is invalid: {error}")
            producer_identity = pinned_driver.get("ci_provenance", {})
            expected_producer_identity = {
                "run_id": pinned_driver.get("run_id"),
                "artifact_name": pinned_driver.get("name"),
                "head_sha": pinned_driver.get("head_sha"),
                "head_branch": args.driver_head_branch,
                "workflow_name": "R208 TF validation",
            }
            if any(producer_identity.get(key) != value
                   for key, value in expected_producer_identity.items()):
                failures.append("storage bundle producer identity does not match native manifest")
            producer_implementation = pinned_driver.get("producer_implementation", {})
            expected_implementation_paths = {
                "scripts/ci/compile_r208_sdcard.py",
                ".github/workflows/r208-tf-validation.yml",
            }
            if set(producer_implementation) != expected_implementation_paths:
                failures.append("native manifest must bind the exact storage producer implementation")
            for relative_path, expected_sha in producer_implementation.items():
                implementation_path = repo_root / relative_path
                if (not implementation_path.is_file()
                        or sha256(implementation_path) != expected_sha):
                    failures.append(f"current storage producer implementation differs from bundle: {relative_path}")
            for item in pinned_driver["drivers"]:
                source = repo_root / str(item.get("source_path", ""))
                if not source.is_file() or sha256(source) != item.get("source_sha256"):
                    failures.append(f"current {item.get('component')} source does not match pinned driver artifact")
                for source_path, expected_sha in item.get("source_files", {}).items():
                    input_path = repo_root / source_path
                    if not input_path.is_file() or sha256(input_path) != expected_sha:
                        failures.append(f"current storage source input does not match bundle: {source_path}")
        else:
            driver_source = repo_root / "drivers/QcomSdcard/NativeSdcard.cpp"
            if not driver_source.is_file() or sha256(driver_source) != pinned_driver.get("source_sha256"):
                failures.append("current NativeSdcard source does not match pinned driver artifact")

    patch_paths: list[Path] = []
    for index, item in enumerate(patches if isinstance(patches, list) else []):
        if not isinstance(item, dict):
            failures.append(f"patches[{index}] must be an object")
            continue
        if item.get("order") != index:
            failures.append(f"patches[{index}].order must equal {index}")
        if item.get("target_tree") != "xnu-source":
            failures.append(f"patches[{index}].target_tree must be xnu-source")
        path = resolve(repo_root, item.get("path"), f"patches[{index}].path")
        if path is None or not path.is_file():
            failures.append(f"patches[{index}] missing: {item.get('path')}")
            continue
        actual = sha256(path)
        expected = item.get("sha256")
        if expected and actual != expected:
            failures.append(f"patches[{index}] sha256 mismatch")
        patch_paths.append(path)

    if failures:
        print(json.dumps({"ok": False, "failures": failures}, indent=2))
        return 1

    if not args.source_root.is_dir():
        print(json.dumps({"ok": False, "failures": [f"source root missing: {args.source_root}"]}, indent=2))
        return 1
    actual_source = subprocess.run(
        ["git", "-C", str(args.source_root), "rev-parse", "HEAD"],
        capture_output=True, text=True, check=False,
    )
    if actual_source.returncode or actual_source.stdout.strip() != manifest["source_ref"]:
        print(json.dumps({"ok": False, "failures": ["XNU checkout does not match manifest source_ref"]}, indent=2))
        return 1
    try:
        source_provenance = validate_native_provenance(manifest, repo_root)
        static_verifier, static_verifier_sha = validate_static_verifier(manifest, repo_root)
        native_inputs = validate_native_inputs_manifest(
            args.native_inputs_manifest.resolve(strict=True), manifest["native_inputs"],
            source_ref=manifest["source_ref"], fakeroot=args.fakeroot,
            sdk_overlay=args.sdk_overlay, xcrun_wrapper=args.xcrun_wrapper)
        if not isinstance(native_inputs, dict):
            raise SystemExit("native inputs manifest is invalid")
        static_verifier, static_verifier_sha = validate_static_verifier(manifest, repo_root)
    except (OSError, ValueError, json.JSONDecodeError, SystemExit) as error:
        print(json.dumps({"ok": False, "failures": [str(error)]}, indent=2))
        return 1

    build = manifest["build"]
    command = [
        "python3",
        str(repo_root / "scripts/build-xnu-4903-native.py"),
        "--source",
        str(args.source_root),
        "--run-root",
        str(args.run_root),
        "--developer-dir",
        str(args.developer_dir),
        "--jobs",
        str(build.get("jobs", 4)),
    ]
    if manifest.get("source_diff"):
        command.extend(["--source-diff", str(resolve(repo_root, manifest["source_diff"], "source_diff"))])
    else:
        command.append("--no-source-diff")
    for path in patch_paths:
        command.extend(["--patch", str(path)])
    for flag in build.get("flags", []):
        command.append(str(flag))
    if args.earlylog_default_on == 1:
        if not manifest_path.name.startswith("native-build-manifest.r208-ios12-bringup-v144-"):
            raise SystemExit("earlylog default opt-in requires a versioned v144 manifest")
        command.extend(["--earlylog-default-on", "1"])
    if build.get("expected_sha256"):
        command.extend(["--expected-sha256", str(build["expected_sha256"])])
    if build.get("manifest"):
        command.extend(["--manifest", str(resolve(repo_root, build["manifest"], "build.manifest"))])
    if manifest.get("source_provenance"):
        command.extend(["--source-provenance", str(resolve(repo_root, manifest["source_provenance"], "source_provenance"))])
    if args.fakeroot:
        command.extend(["--fakeroot", str(args.fakeroot.resolve())])
    if args.sdk_overlay:
        command.extend(["--sdk-overlay", str(args.sdk_overlay.resolve())])
    if args.xcrun_wrapper:
        command.extend(["--xcrun-wrapper", str(args.xcrun_wrapper.resolve())])
    for archive in (args.driver_archive or []):
        command.extend(["--driver-archive", str(archive.resolve())])
    if args.driver_manifest:
        command.extend(["--driver-manifest", str(args.driver_manifest.resolve())])
    if args.driver_archive:
        command.extend(["--driver-contract", str(manifest_path)])
    if ida is not None:
        for archive in (args.input_driver_archive or []):
            command.extend(["--input-driver-archive", str(archive.resolve())])
        if args.input_driver_manifest:
            command.extend(["--input-driver-manifest", str(args.input_driver_manifest.resolve())])
    if dda is not None:
        for archive in (args.display_driver_archive or []):
            command.extend(["--display-driver-archive", str(archive.resolve())])
        if args.display_driver_manifest:
            command.extend(["--display-driver-manifest", str(args.display_driver_manifest.resolve())])
    if kda is not None:
        for archive in (args.keystore_driver_archive or []):
            command.extend(["--keystore-driver-archive", str(archive.resolve())])
        if args.keystore_driver_manifest:
            command.extend(["--keystore-driver-manifest", str(args.keystore_driver_manifest.resolve())])
    if ada is not None:
        for archive in (args.audio_driver_archive or []):
            command.extend(["--audio-driver-archive", str(archive.resolve())])
        if args.audio_driver_manifest:
            command.extend(["--audio-driver-manifest", str(args.audio_driver_manifest.resolve())])
    if bda is not None:
        for archive in (args.battery_driver_archive or []):
            command.extend(["--battery-driver-archive", str(archive.resolve())])
        if args.battery_driver_manifest:
            command.extend(["--battery-driver-manifest", str(args.battery_driver_manifest.resolve())])
    if gda is not None:
        for archive in (args.gpu_driver_archive or []):
            command.extend(["--gpu-driver-archive", str(archive.resolve())])
        if args.gpu_driver_manifest:
            command.extend(["--gpu-driver-manifest", str(args.gpu_driver_manifest.resolve())])
    if cda is not None:
        for archive in (args.camera_driver_archive or []):
            command.extend(["--camera-driver-archive", str(archive.resolve())])
        if args.camera_driver_manifest:
            command.extend(["--camera-driver-manifest", str(args.camera_driver_manifest.resolve())])
    if wda is not None:
        for archive in (args.wifi_driver_archive or []):
            command.extend(["--wifi-driver-archive", str(archive.resolve())])
        if args.wifi_driver_manifest:
            command.extend(["--wifi-driver-manifest", str(args.wifi_driver_manifest.resolve())])
    if args.aux_lib_archive:
        command.extend(["--aux-lib-archive", str(args.aux_lib_archive.resolve())])
    if args.aux_lib_archive and args.aux_lib_sha256:
        command.extend(["--aux-lib-sha256", args.aux_lib_sha256])
    if args.aux_lib_archive:
        subprocess.run(["python3", str(Path(__file__).resolve().parent / "gate_aux_lib_platform.py"),
                         str(args.aux_lib_archive.resolve())], check=True, stdout=sys.stderr)
    if lp is not None and args.libpthread_source is not None:
        command.extend(["--libpthread-source", str(args.libpthread_source.resolve())])
        for path in libpthread_patch_paths:
            command.extend(["--libpthread-patch", str(path)])
    append_static_verifier_args(command, static_verifier, static_verifier_sha)

    report = {
        "ok": True,
        "manifest": str(manifest_path),
        "manifest_sha256": sha256(manifest_path),
        "source_root": str(args.source_root),
        "developer_dir": str(args.developer_dir),
        "source_ref": manifest["source_ref"],
        "source_provenance_sha256": sha256(resolve(repo_root, manifest["source_provenance"], "source_provenance")),
        "native_inputs_manifest": str(args.native_inputs_manifest.resolve()),
        "native_inputs_manifest_sha256": sha256(args.native_inputs_manifest.resolve()),
        "driver_artifact": manifest["driver_artifact"],
        "driver_head_branch": manifest["driver_artifact"].get("head_branch"),
        "driver_manifest_sha256": sha256(args.driver_manifest.resolve()) if args.driver_manifest else None,
        "driver_archives": [{"path": str(path.resolve()), "sha256": sha256(path.resolve())}
                            for path in (args.driver_archive or [])],
        "input_driver_archives": [{"path": str(path.resolve()), "sha256": sha256(path.resolve())}
                                  for path in (args.input_driver_archive or [])],
        "input_driver_manifest_sha256": (sha256(args.input_driver_manifest.resolve())
                                         if args.input_driver_manifest else None),
        **({"display_driver_archives": [{"path": str(p.resolve()), "sha256": sha256(p.resolve())}
                                        for p in (args.display_driver_archive or [])],
            "display_driver_manifest_sha256": (sha256(args.display_driver_manifest.resolve())
                                               if args.display_driver_manifest else None)}
           if dda is not None else {}),
        **({"keystore_driver_archives": [{"path": str(p.resolve()), "sha256": sha256(p.resolve())}
                                        for p in (args.keystore_driver_archive or [])],
            "keystore_driver_manifest_sha256": (sha256(args.keystore_driver_manifest.resolve())
                                               if args.keystore_driver_manifest else None)}
           if kda is not None else {}),
        **({"audio_driver_archives": [{"path": str(p.resolve()), "sha256": sha256(p.resolve())}
                                      for p in (args.audio_driver_archive or [])],
            "audio_driver_manifest_sha256": (sha256(args.audio_driver_manifest.resolve())
                                             if args.audio_driver_manifest else None)}
           if ada is not None else {}),
        **({"battery_driver_archives": [{"path": str(p.resolve()), "sha256": sha256(p.resolve())}
                                        for p in (args.battery_driver_archive or [])],
            "battery_driver_manifest_sha256": (sha256(args.battery_driver_manifest.resolve())
                                               if args.battery_driver_manifest else None)}
           if bda is not None else {}),
        **({"gpu_driver_archives": [{"path": str(p.resolve()), "sha256": sha256(p.resolve())}
                                    for p in (args.gpu_driver_archive or [])],
            "gpu_driver_manifest_sha256": (sha256(args.gpu_driver_manifest.resolve())
                                           if args.gpu_driver_manifest else None)}
           if gda is not None else {}),
        **({"camera_driver_archives": [{"path": str(p.resolve()), "sha256": sha256(p.resolve())}
                                       for p in (args.camera_driver_archive or [])],
            "camera_driver_manifest_sha256": (sha256(args.camera_driver_manifest.resolve())
                                              if args.camera_driver_manifest else None)}
           if cda is not None else {}),
        **({"wifi_driver_archives": [{"path": str(p.resolve()), "sha256": sha256(p.resolve())}
                                     for p in (args.wifi_driver_archive or [])],
            "wifi_driver_manifest_sha256": (sha256(args.wifi_driver_manifest.resolve())
                                            if args.wifi_driver_manifest else None)}
           if wda is not None else {}),
        "aux_lib_archive_sha256": (sha256(args.aux_lib_archive.resolve())
                                   if args.aux_lib_archive else None),
        "static_verifier": str(static_verifier),
        "static_verifier_sha256": static_verifier_sha,
        "patches": [{"path": str(path), "sha256": sha256(path)} for path in patch_paths],
        "command": command,
        "plan_only": args.plan_only,
    }
    print(json.dumps(report, indent=2))
    if args.plan_only:
        return 0
    args.run_root.parent.mkdir(parents=True, exist_ok=True)
    subprocess.run(command, check=True)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
