#!/usr/bin/env python3
"""Build a prepared XNU 4903 diagnostic tree with the local Xcode toolchain.

This Y35A-specific runner is intentionally isolated from the Linux/container
builder. It always creates a new run directory, preserves all failed runs, and
records source, patch, SDK, fakeroot, command, environment, and artifact hashes.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile


ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts/ci"))
from compile_r208_sdcard import validate_ar_member_binding  # noqa: E402

XNU_TAG = "xnu-4903.270.47"
XNU_COMMIT = "494ffe1c29d37ca720c37328feb83069c9641b67"
Y35A_M7_DISPATCH_FLAG = "-DXNU_Y35A_M7_DISPATCH_V1=1"
Y35A_GOAL5_RO_FLAG = "-DY35A_GOAL5_RO=1"
Y35A_EARLYLOG_DEFAULT_ON_V144_FLAG = "-DY35A_EARLYLOG_DEFAULT_ON_V144=1"
KERNEL_TEXT_BASE = 0xFFFF_FFF0_0700_4000
MACHO_MAGIC_64 = 0xFEEDFACF
CPU_TYPE_ARM64 = 0x0100000C
MH_EXECUTE = 2
LC_SEGMENT_64 = 0x19

EVIDENCE = ROOT / "evidence/y35a-20261102/boot3-20261106/phase-r68e7-store-boundary-v5-20261111"
DEFAULT_SOURCE = ROOT / "upstream-refresh/2026-11-11/sources/xnu-ios12/repo"
DEFAULT_SOURCE_DIFF = EVIDENCE / "kernel/source-worktree-diff.patch"
DEFAULT_SOURCE_PROVENANCE = EVIDENCE / "kernel/build-input-provenance.json"
DEFAULT_NATIVE_ROOT = Path("/tmp/xnu4903-r68e7-v5-native-20261111")
DEFAULT_FAKEROOT = DEFAULT_NATIVE_ROOT / "fakeroot"
DEFAULT_SDK_OVERLAY = DEFAULT_NATIVE_ROOT / "compat/overlay-iPhoneOS18.5.sdk"
DEFAULT_XCRUN_WRAPPER = DEFAULT_NATIVE_ROOT / "compat/bin/xcrun-overlay"
DRIVER_INTEGRATION_ROLE = "userdata-window"
DRIVER_REQUIRED_SYMBOLS = {
    "_native_sdcc_probe_bound",
    "_native_sdcc_started",
    "_native_sdcc_store_attached",
}
DRIVER_REQUIRED_SYMBOLS_BY_ROLE = {
    "userdata-window": DRIVER_REQUIRED_SYMBOLS,
    "tf-storage": {
        "_native_sdcard_probe_bound",
        "_native_sdcard_started",
        "_native_sdcard_ready",
    },
}

INPUT_DRIVER_ROLE = "touch-input"
INPUT_DRIVER_COMPONENTS = ["QcomQupI2c", "QcomTouch", "HidShim4903"]
# Phase-A baseline: always mandatory (pinned r208-input-bundle-49784880654 declares exactly these).
INPUT_DRIVER_BASELINE_SYMBOLS = frozenset({
    "_native_qup_i2c_started",
    "_native_hid_digitizer_started",
    "_native_hid_shim_started",
})
# Phase-B additions: enforced fail-closed (nm on libQcomInput.a) whenever a bundle declares
# them or --require-input-phaseb is passed.
INPUT_DRIVER_PHASEB_SYMBOLS = frozenset({
    "_native_hid_event_service_started",
})
INPUT_DRIVER_KNOWN_SYMBOLS = INPUT_DRIVER_BASELINE_SYMBOLS | INPUT_DRIVER_PHASEB_SYMBOLS
# Full contract emitted by the current producer (compile_r208_input_bundle.py).
INPUT_DRIVER_REQUIRED_SYMBOLS = set(INPUT_DRIVER_KNOWN_SYMBOLS)
INPUT_DRIVER_SYMBOL_KEYS = ("required_symbols", "extra_symbols", "symbols")
# W8-3: optional third channel, the QcomDisplay IOMobileFramebuffer shell (DisplayBundle).
DISPLAY_DRIVER_ROLE = "display-framebuffer"
DISPLAY_DRIVER_SCHEMA = "r208-display-bundle-v1"
DISPLAY_DRIVER_COMPONENTS = ["QcomDisplay", "QcomIOSurface"]
DISPLAY_DRIVER_ARCHIVE = "libQcomDisplay.a"
DISPLAY_DRIVER_BASELINE_SYMBOLS = frozenset({"_native_display_started", "_native_iosurface_started"})
# Every extern "C" marker exported by drivers/QcomDisplay/NativeDisplay.cpp.
DISPLAY_DRIVER_KNOWN_SYMBOLS = frozenset({
    "_native_display_started", "_native_display_tmark_e5", "_native_display_tmark_e6",
    "_native_display_swaps", "_native_display_rejects", "_native_display_last_selector",
    "_native_display_dropped_layers",
    # W10-3: QcomIOSurface (IOCoreSurfaceRoot, TMARK 0xED) rides in the same archive.
    "_native_iosurface_started", "_native_iosurface_creates", "_native_iosurface_rejects",
    "_native_iosurface_last_selector",
    # Per-pid create counts, so the fixed IOLog ring cannot hide whether
    # SpringBoard ever created a surface.
    "_native_iosurface_creates_sb", "_native_iosurface_creates_bb",
    "_native_iosurface_creates_other",
})
# W10-4: optional fourth channel, the QcomKeyStore AppleKeyStore stand-in (KeyStoreBundle, TMARK 0xEE).
KEYSTORE_DRIVER_ROLE = "keystore-applekeystore"
KEYSTORE_DRIVER_SCHEMA = "r208-keystore-bundle-v1"
KEYSTORE_DRIVER_COMPONENTS = ["QcomKeyStore"]
KEYSTORE_DRIVER_ARCHIVE = "libQcomKeyStore.a"
KEYSTORE_DRIVER_BASELINE_SYMBOLS = frozenset({"_native_keystore_started"})
# Every extern "C" marker exported by drivers/QcomKeyStore/NativeKeyStore.cpp.
KEYSTORE_DRIVER_KNOWN_SYMBOLS = frozenset({
    "_native_keystore_started", "_native_keystore_tmark_ee", "_native_keystore_clients",
    "_native_keystore_calls", "_native_keystore_rejects", "_native_keystore_last_selector",
})
# Fifth channel: zero-MMIO QcomAudio null-sink stand-in (AudioBundle, TMARK 0xE0,
# boot-arg y35a_audio_nullsink=1 default off).
AUDIO_DRIVER_ROLE = "audio-null-sink"
AUDIO_DRIVER_SCHEMA = "r208-audio-bundle-v1"
AUDIO_DRIVER_COMPONENTS = ["QcomAudio"]
AUDIO_DRIVER_ARCHIVE = "libQcomAudio.a"
AUDIO_DRIVER_BASELINE_SYMBOLS = frozenset({"_native_qcom_audio_stats"})
AUDIO_DRIVER_KNOWN_SYMBOLS = frozenset({
    "_native_qcom_audio_stats",
})
# Sixth channel: read-only QcomBattery IOPMPowerSource stand-in (BatteryBundle,
# boot-arg y35a_batt_ro=1 default off).
BATTERY_DRIVER_ROLE = "battery-powersource"
BATTERY_DRIVER_SCHEMA = "r208-battery-bundle-v1"
BATTERY_DRIVER_COMPONENTS = ["QcomBattery"]
BATTERY_DRIVER_ARCHIVE = "libQcomBattery.a"
BATTERY_DRIVER_BASELINE_SYMBOLS = frozenset({"_native_qcom_battery_stats"})
BATTERY_DRIVER_KNOWN_SYMBOLS = frozenset({
    "_native_qcom_battery_stats",
})
# Seventh channel (staging validation): strictly read-only Adreno 306 shell
# (GpuA306Bundle, boot-arg y35a_gpu_a306_ro=1 default off, no IOAcceleratorES).
GPU_DRIVER_ROLE = "gpu-a306-ro"
GPU_DRIVER_SCHEMA = "r208-gpu-a306-bundle-v1"
GPU_DRIVER_COMPONENTS = ["QcomGpuA306"]
GPU_DRIVER_ARCHIVE = "libQcomGpuA306.a"
GPU_DRIVER_BASELINE_SYMBOLS = frozenset({"_native_qcom_gpu_a306_stats"})
GPU_DRIVER_KNOWN_SYMBOLS = frozenset({"_native_qcom_gpu_a306_stats"})
# Eighth channel (staging validation): strictly read-only CAMSS/CCI/ISP/VFE
# shell (CameraBundle, boot-arg y35a_cam_ro=1 default off).
CAMERA_DRIVER_ROLE = "camera-ro"
CAMERA_DRIVER_SCHEMA = "r208-camera-bundle-v1"
CAMERA_DRIVER_COMPONENTS = ["QcomCamera"]
CAMERA_DRIVER_ARCHIVE = "libQcomCamera.a"
CAMERA_DRIVER_BASELINE_SYMBOLS = frozenset({"_native_qcom_camera_stats"})
CAMERA_DRIVER_KNOWN_SYMBOLS = frozenset({"_native_qcom_camera_stats"})
# Ninth channel (staging validation): strictly read-only WCNSS IOService shell
# (WifiBundle, boot-arg y35a_wifi_ro=1 default off).
WIFI_DRIVER_ROLE = "wcnss-wifi-ro"
WIFI_DRIVER_SCHEMA = "r208-wifi-bundle-v1"
WIFI_DRIVER_COMPONENTS = ["QcomWcnssWifi"]
WIFI_DRIVER_ARCHIVE = "libQcomWcnssWifi.a"
WIFI_DRIVER_BASELINE_SYMBOLS = frozenset({"_native_qcom_wcnss_ro_stats"})
WIFI_DRIVER_KNOWN_SYMBOLS = frozenset({"_native_qcom_wcnss_ro_stats"})
# Y35A aux-lib v6: pure link-hook default archive name (no kernel call sites yet,
# so unlike KeyStore this has no KNOWN_SYMBOLS/BASELINE_SYMBOLS contract gate).
AUX_LIB_DRIVER_ARCHIVE = "libY35aAux.a"


def sha256_file(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def tree_sha256(path: Path) -> str:
    """Hash relative names, file bytes, symlink targets, and executable modes."""
    root = path.resolve(strict=True)
    if not root.is_dir():
        raise SystemExit(f"input tree is not a directory: {root}")
    digest = hashlib.sha256()
    for item in sorted(root.rglob("*"), key=lambda value: value.relative_to(root).as_posix()):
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
            digest.update(bytes.fromhex(sha256_file(item)))
        elif not item.is_dir():
            raise SystemExit(f"unsupported filesystem entry in build input: {item}")
    return digest.hexdigest()


def _git_output(source: Path, *args: str) -> str:
    result = subprocess.run(
        ["git", "-C", str(source), *args], capture_output=True, text=True, check=False
    )
    if result.returncode:
        detail = result.stderr.strip() or result.stdout.strip()
        raise SystemExit(f"git {' '.join(args)} failed for {source}: {detail}")
    return result.stdout.strip()


def validate_source_tree(
    source: Path, *, expected_tag: str = XNU_TAG, expected_commit: str = XNU_COMMIT
) -> dict[str, str]:
    source = source.resolve(strict=True)
    if not (source / "makedefs/MakeInc.def").is_file():
        raise SystemExit(f"not an XNU source tree: {source}")
    commit = _git_output(source, "rev-parse", "HEAD")
    tag = _git_output(source, "describe", "--tags", "--exact-match", "HEAD")
    status = _git_output(source, "status", "--porcelain=v1", "--untracked-files=all")
    if tag != expected_tag or commit != expected_commit:
        raise SystemExit(
            f"source must be clean {expected_tag} ({expected_commit}); found {tag} ({commit})"
        )
    if status:
        raise SystemExit(f"source tree is not clean; refusing to snapshot it: {source}")
    return {"tag": tag, "commit": commit, "status": "clean"}


def allocate_run_root(
    *, explicit: Path | None = None, parent: Path | None = None
) -> Path:
    """Create a new output directory; never reuse, truncate, or delete one."""
    if explicit is not None:
        requested = Path(explicit).expanduser()
        reject_external_build_path(requested, "run root")
        if requested.exists() or requested.is_symlink():
            raise SystemExit(f"run root already exists; refusing to reuse it: {requested}")
        resolved = requested.resolve(strict=False)
        try:
            resolved.relative_to(ROOT.resolve())
        except ValueError:
            pass
        else:
            raise SystemExit(f"run root must be outside the repository: {resolved}")
        resolved.parent.mkdir(parents=True, exist_ok=True)
        resolved.mkdir()
        return resolved

    parent = Path(parent or "/tmp").expanduser().resolve(strict=True)
    reject_external_build_path(parent, "run parent")
    try:
        parent.relative_to(ROOT.resolve())
    except ValueError:
        pass
    else:
        raise SystemExit(f"run parent must be outside the repository: {parent}")
    parent.mkdir(parents=True, exist_ok=True)
    return Path(tempfile.mkdtemp(prefix="xnu4903-native-", dir=parent))


def stage_source_tree(source: Path, destination: Path, patches: list[Path], *, on_progress=None) -> str:
    """Copy the pinned clean tree, then apply patches only to the private copy."""
    source = source.resolve(strict=True)
    destination = Path(destination)
    if destination.exists() or destination.is_symlink():
        raise SystemExit(f"staged source already exists; refusing to overwrite: {destination}")

    def report(event: dict[str, object]) -> None:
        if on_progress is not None:
            on_progress(event)

    report({"phase": "source-copy", "status": "running", "source": str(source),
            "destination": str(destination)})
    try:
        shutil.copytree(source, destination, symlinks=True, copy_function=shutil.copy2)
    except BaseException as error:
        partial_digest = None
        if destination.exists():
            try:
                partial_digest = tree_sha256(destination)
            except (OSError, SystemExit):
                pass
        report({"phase": "source-copy", "status": "failed", "error_type": type(error).__name__,
                "error": str(error), "partial_tree_sha256": partial_digest})
        raise
    report({"phase": "source-copy", "status": "copied",
            "staged_tree_sha256": tree_sha256(destination)})
    applied = []
    for patch in patches:
        patch = Path(patch).resolve(strict=True)
        if not patch.is_file():
            raise SystemExit(f"source patch is not a file: {patch}")
        try:
            for operation in ("--check", ""):
                command = ["git", "-C", str(destination), "apply"]
                if operation:
                    command.append(operation)
                command.extend(("--binary", str(patch)))
                result = subprocess.run(command, capture_output=True, text=True, check=False)
                if result.returncode:
                    detail = result.stderr.strip() or result.stdout.strip()
                    raise SystemExit(
                        f"git apply {patch.name} {operation or ''} failed: {detail}"
                    )
        except BaseException as error:
            partial_digest = None
            try:
                partial_digest = tree_sha256(destination)
            except (OSError, SystemExit):
                pass
            report({"phase": "source-patch", "status": "failed", "patch": str(patch),
                    "patch_sha256": sha256_file(patch), "error_type": type(error).__name__,
                    "error": str(error), "applied_patches": applied,
                    "partial_tree_sha256": partial_digest})
            raise
        patch_record = {"path": str(patch), "sha256": sha256_file(patch)}
        applied.append(patch_record)
        report({"phase": "source-patch", "status": "patch-applied",
                "patch": patch_record, "applied_patches": list(applied)})
    return tree_sha256(destination)


def patch_genassym_for_clang(source: Path) -> dict[str, str]:
    """Apply the proven 4903 genassym source fix to the staged XNU tree."""
    genassym = source / "osfmk/arm64/genassym.c"
    gen_text = genassym.read_text()
    old_forms = (r'.ascii \"%0\"" : : "n"', r'.ascii \"%0\"" : : "i"')
    replacement = r'.ascii \"#%0\"" : : "i"'
    if replacement not in gen_text:
        for old in old_forms:
            if old in gen_text:
                genassym.write_text(gen_text.replace(old, replacement))
                break
        else:
            raise SystemExit(f"{genassym}: unsupported DECLARE() form")
    return {"genassym": str(genassym.relative_to(source)), "status": "passed"}


def patch_monotonic_header(source: Path) -> dict[str, str]:
    """Guard ARM monotonic declarations when T7001 does not enable MT_CORE_NFIXED."""
    header = source / "osfmk/machine/monotonic.h"
    text = header.read_text()
    guard = "#if defined(MT_CORE_NFIXED)\n"
    if guard in text:
        return {"header": str(header.relative_to(source)), "status": "already-applied"}
    arch_end = "#error unsupported architecture\n#endif\n\n"
    body_start = "#include <stdatomic.h>\n#include <stdbool.h>\n#include <stdint.h>\n"
    body_end = "int mt_microstackshot_start_arch(uint64_t period);\n"
    for anchor in (arch_end, body_start, body_end):
        if anchor not in text:
            raise SystemExit(f"{header}: monotonic guard anchor missing: {anchor.splitlines()[0]}")
    text = text.replace(arch_end, arch_end + guard, 1)
    text = text.replace(body_end, body_end + "#endif /* defined(MT_CORE_NFIXED) */\n", 1)
    header.write_text(text)
    return {"header": str(header.relative_to(source)), "status": "patched"}

def make_step_command(
    target: str,
    *,
    run_root: Path,
    source: Path,
    fakeroot: Path,
    overlay: Path,
    make: Path,
    host_sdkroot: Path,
    toolchain: Path,
    memory_bytes: int,
    physical_cpu_count: int,
    logical_cpu_count: int,
    jobs: int,
    host_os_version: str,
    y35a_a53: bool = False,
    y35a_low_vector: bool = False,
    phase_a_amfi: bool = False,
    y35a_storage_fallback: bool = False,
    native_minicrypto: bool = False,
    native_hfs: bool = False,
    native_miniamfi: bool = False,
    native_trust_cache: bool = False,
    y35a_m7_dispatch_v1: bool = False,
    y35a_goal5_ro: bool = False,
    earlylog_default_on: int = 0,
    driver_archives: list[Path] | None = None,
    input_driver_archives: list[Path] | None = None,
    libpthread_archive: Path | None = None,
    display_driver_archives: list[Path] | None = None,
    keystore_driver_archives: list[Path] | None = None,
    audio_driver_archives: list[Path] | None = None,
    battery_driver_archives: list[Path] | None = None,
    gpu_driver_archives: list[Path] | None = None,
    camera_driver_archives: list[Path] | None = None,
    wifi_driver_archives: list[Path] | None = None,
    aux_lib_archive: Path | None = None,
) -> list[str]:
    if target not in ("installhdrs", "build"):
        raise ValueError(f"unsupported XNU make target: {target}")
    if jobs < 1:
        raise ValueError("jobs must be positive")
    other_cflags = ["-DXNU_NATIVE_EARLY_FAULT=1", "-DOS_FIREHOSE_SPI=1"]
    if y35a_a53:
        other_cflags.append("-DXNU_Y35A_A53=1")
    if y35a_low_vector:
        other_cflags.append("-DXNU_Y35A_LOW_VECTOR=1")
    if phase_a_amfi:
        other_cflags.append("-DXNU_Y35A_PHASE_A_AMFI=1")
    if y35a_storage_fallback:
        other_cflags.append("-DXNU_Y35A_STORAGE_FALLBACK=1")
    # exp-31 vendored slices: the shell/glue translation units are guarded;
    # these defines activate their init/register calls.
    if native_minicrypto:
        other_cflags.append("-DXNU_NATIVE_MINICRYPTO=1")
    if native_hfs:
        other_cflags.append("-DXNU_NATIVE_HFS=1")
    if native_miniamfi:
        other_cflags.append("-DXNU_NATIVE_MINIAMFI=1")
    if native_trust_cache:
        other_cflags.append("-DXNU_NATIVE_TRUST_CACHE=1")
    if y35a_m7_dispatch_v1:
        other_cflags.append(Y35A_M7_DISPATCH_FLAG)
    if y35a_goal5_ro:
        other_cflags.append(Y35A_GOAL5_RO_FLAG)
    if earlylog_default_on == 1:
        other_cflags.append(Y35A_EARLYLOG_DEFAULT_ON_V144_FLAG)
    if driver_archives:
        other_cflags.extend(("-DXNU_NATIVE_SDCC=1", "-DXNU_NATIVE_SDCARD=1"))
    if input_driver_archives:
        other_cflags.append("-DXNU_NATIVE_TOUCH=1")
    if display_driver_archives:
        other_cflags.append("-DXNU_NATIVE_DISPLAY=1")
    if keystore_driver_archives:
        other_cflags.append("-DXNU_NATIVE_KEYSTORE=1")
    if audio_driver_archives:
        other_cflags.append("-DXNU_NATIVE_AUDIO=1")
    if battery_driver_archives:
        other_cflags.append("-DXNU_NATIVE_BATTERY=1")
    if gpu_driver_archives:
        other_cflags.append("-DXNU_NATIVE_GPU_A306=1")
    if camera_driver_archives:
        other_cflags.append("-DXNU_NATIVE_CAMERA=1")
    if wifi_driver_archives:
        other_cflags.append("-DXNU_NATIVE_WCNSS_WIFI=1")
    # default off: only set when --aux-lib-archive is passed.
    if aux_lib_archive:
        other_cflags.append("-DXNU_NATIVE_Y35A_AUX=1")
    # exp47: statically linked libpthread-330.250.2 component (order 47 registration).
    if libpthread_archive:
        other_cflags.append("-DXNU_Y35A_LIBPTHREAD=1")
    command = [
        str(make), f"-j{jobs}", "-C", str(source), target,
        f"SDKROOT={overlay}", f"SDKROOT_RESOLVED={overlay}",
        f"HOST_SDKROOT={host_sdkroot}", f"HOST_SDKROOT_RESOLVED={host_sdkroot}",
        "SDKVERSION=12.4", "PLATFORM=iPhoneOS", "ARCH_CONFIGS=ARM64",
        "MACHINE_CONFIGS=T7001", "KERNEL_CONFIGS=DEVELOPMENT",
        "ARCH_STRING_FOR_CURRENT_MACHINE_CONFIG=arm64",
        f"XCRUN={run_root / 'compat/bin/xcrun'}",
        "EMBEDDED_DEVICE_MAP=/usr/bin/true", "CTFCONVERT=/usr/bin/true",
        "CTFMERGE=/usr/bin/true", "CTFINSERT=/usr/bin/true",
        "TIGHTBEAMC=tightbeamc-not-supported",
        f"HOST_CC={toolchain / 'bin/clang'}",
        f"MIG={toolchain / 'bin/mig'}", f"MIGCOM={toolchain / 'libexec/migcom'}",
        f"HOST_CODESIGN_ALLOCATE={toolchain / 'bin/codesign_allocate'}",
        "HOST_CODESIGN=/usr/bin/codesign", f"HOST_OS_VERSION={host_os_version}",
        f"MEMORY_SIZE={memory_bytes}",
        f"SYSCTL_HW_PHYSICALCPU={physical_cpu_count}",
        f"SYSCTL_HW_LOGICALCPU={logical_cpu_count}",
        f"MAKEJOBS=--jobs={jobs}",
        f"OBJROOT={run_root / 'obj'}", f"SYMROOT={run_root / 'sym'}",
        f"DSTROOT={run_root / 'dst'}", "BUILD_DSYM=0", "BUILD_LTO=0",
        "BOUND_CHECKS=0", "BUILD_WERROR=0",
    ]
    if target == "build":
        force_loads = [
            f"-Wl,-force_load,{path}"
            for path in [*(driver_archives or []), *(input_driver_archives or []),
                         *(display_driver_archives or []), *(keystore_driver_archives or []),
                         *(audio_driver_archives or []),
                         *(battery_driver_archives or []),
                         *(gpu_driver_archives or []),
                         *(camera_driver_archives or []),
                         *(wifi_driver_archives or []),
                         *([aux_lib_archive] if aux_lib_archive else [])]
        ]
        if libpthread_archive:
            force_loads.append(f"-Wl,-force_load,{libpthread_archive}")
        command.extend((
            "OTHER_CFLAGS=" + " ".join(other_cflags),
            "RC_PROJECT_CONFIG=RELEASE_ARM64_T7001",
            "LD_KERNEL_LIBS=" + " ".join([
                f"-Wl,-force_load,{fakeroot / 'usr/local/lib/kernel/libcc_kext.a'}",
                *force_loads,
            ]),
        ))
    return command


def validate_driver_manifest(
    manifest_path: Path,
    archive_paths: list[Path],
    *,
    expected: dict[str, object] | None = None,
) -> dict:
    data = json.loads(manifest_path.read_text())
    drivers = data.get("drivers")
    if isinstance(drivers, list):
        if len(archive_paths) != 1:
            raise SystemExit("storage driver bundle must be delivered as one unified archive")
        archive = data.get("archive", {})
        archive_path = archive_paths[0]
        archive_rel = Path(str(archive.get("path", "")))
        if (archive_rel.is_absolute() or ".." in archive_rel.parts
                or archive_path.resolve() != (manifest_path.parent / archive_rel).resolve()):
            raise SystemExit("unified storage archive path does not match its bundle manifest")
        if (archive_path.name != archive.get("name")
                or archive_path.stat().st_size != archive.get("size")
                or sha256_file(archive_path) != archive.get("sha256")):
            raise SystemExit("unified storage archive bytes do not match its bundle manifest")
        if [item.get("order") for item in drivers] != [0, 1]:
            raise SystemExit("storage driver bundle must contain exactly two ordered roles")
        if [(item.get("component"), item.get("role")) for item in drivers] != [
                ("QcomSdcard", "tf-storage"), ("QcomSdcc", "userdata-window")]:
            raise SystemExit("storage driver bundle roles/components are not the R208 TF/eMMC pair")
        if [item.get("order") for item in drivers] != list(range(len(drivers))):
            raise SystemExit("storage driver bundle order must be unique and contiguous")
        if len({item.get("role") for item in drivers}) != len(drivers):
            raise SystemExit("storage driver bundle roles must be unique")
        bundle_ci = data.get("ci_provenance", {})
        if not isinstance(bundle_ci.get("run_id"), int) or not bundle_ci.get("head_sha"):
            raise SystemExit("storage driver bundle lacks producer run/commit provenance")
        producer_implementation = data.get("producer_implementation", {})
        required_implementation_paths = {
            "scripts/ci/compile_r208_sdcard.py",
            ".github/workflows/r208-tf-validation.yml",
        }
        if set(producer_implementation) != required_implementation_paths:
            raise SystemExit("storage bundle does not bind the expected producer implementation files")
        bundle_root = manifest_path.parent
        if expected is not None:
            bundle_root = manifest_path.parent

        composition = data.get("composition", {})
        if composition.get("schema_version") != 1:
            raise SystemExit("storage bundle lacks a supported object-composition manifest")
        expected_object_paths = [
            "QcomSdcard/QcomSdcard-IOStorage.o", "QcomSdcc/NativeSdcc.o"]
        input_objects = composition.get("input_objects", [])
        if [item.get("path") for item in input_objects] != expected_object_paths:
            raise SystemExit("storage bundle composition does not bind the ordered driver objects")
        for index, (composition_input, driver) in enumerate(zip(input_objects, drivers)):
            if (composition_input.get("sha256") != driver.get("object_sha256")
                    or composition_input.get("size") != driver.get("object_size")):
                raise SystemExit(f"storage composition input does not match driver role {index}")
        combined_object = composition.get("output_object", {})
        payload_member = composition.get("archive_payload_member", {})
        combined_rel = Path(str(combined_object.get("path", "")))
        if combined_rel.is_absolute() or ".." in combined_rel.parts:
            raise SystemExit("combined storage object path escapes its bundle")
        combined_path = bundle_root / combined_rel
        payload_name = payload_member.get("name")
        try:
            validate_ar_member_binding(archive_path, payload_name, payload_member.get("size"),
                                       payload_member.get("sha256"), payload_member.get("extraction"))
        except (OSError, TypeError, ValueError) as error:
            raise SystemExit(f"unified archive payload record verification failed: {error}") from error
        expected_link_argv = ["xcrun", "ld", "-r", "-arch", "arm64", "-o",
                              combined_object.get("path"), *expected_object_paths]
        expected_archive_argv = ["xcrun", "ar", "-rcs", archive.get("path"),
                                 combined_object.get("path")]
        executed_link_argv = composition.get("executed_link_argv", [])
        executed_archive_argv = composition.get("executed_archive_argv", [])
        payload_name = str(payload_member.get("name", ""))
        if (payload_name.rstrip("/") != "QcomStorage.o"
                or payload_member.get("sha256") != combined_object.get("sha256")
                or payload_member.get("size") != combined_object.get("size")
                or composition.get("link_argv") != expected_link_argv
                or composition.get("archive_argv") != expected_archive_argv
                or executed_link_argv[:6] != ["xcrun", "ld", "-r", "-arch", "arm64", "-o"]
                or len(executed_link_argv) != 9
                or not str(executed_link_argv[6]).endswith("/StorageBundle/QcomStorage.o")
                or not str(executed_link_argv[7]).endswith("/" + expected_object_paths[0])
                or not str(executed_link_argv[8]).endswith("/" + expected_object_paths[1])
                or executed_archive_argv[:3] != ["xcrun", "ar", "-rcs"]
                or len(executed_archive_argv) != 5
                or not str(executed_archive_argv[3]).endswith("/StorageBundle/libQcomStorage.a")
                or not str(executed_archive_argv[4]).endswith("/StorageBundle/QcomStorage.o")
                or composition.get("archive_members", []).count("QcomStorage.o") != 1):
            raise SystemExit("storage archive does not bind the combined-object payload")
        if (not combined_path.is_file()
                or combined_path.stat().st_size != combined_object.get("size")
                or sha256_file(combined_path) != combined_object.get("sha256")):
            raise SystemExit("combined storage object bytes differ from composition manifest")
        for index, item in enumerate(drivers):
            role = item.get("role")
            required = DRIVER_REQUIRED_SYMBOLS_BY_ROLE.get(role)
            if required is None:
                raise SystemExit(f"unsupported storage driver bundle role {role!r}")
            if item.get("force_load") is not True:
                raise SystemExit(f"storage driver bundle entry {index} must require force_load=true")
            if item.get("required_symbols") != sorted(required):
                raise SystemExit(f"storage driver required symbol contract mismatch at entry {index}")
            if item.get("xnu_commit") != XNU_COMMIT:
                raise SystemExit(f"storage driver XNU commit mismatch at entry {index}")
            if item.get("object_path") != expected_object_paths[index]:
                raise SystemExit(f"storage driver object path mismatch at entry {index}")
            object_rel = Path(str(item.get("object_path", "")))
            if object_rel.is_absolute() or ".." in object_rel.parts:
                raise SystemExit(f"storage driver object path escapes its bundle at entry {index}")
            object_path = bundle_root / object_rel
            if (not object_path.is_file()
                    or object_path.stat().st_size != item.get("object_size")
                    or sha256_file(object_path) != item.get("object_sha256")):
                raise SystemExit(f"storage driver object bytes differ from bundle entry {index}")
            report_record = item.get("compile_report", {})
            report_rel = Path(str(report_record.get("path", "")))
            if report_rel.is_absolute() or ".." in report_rel.parts:
                raise SystemExit(f"storage compile report path escapes its bundle at entry {index}")
            report_path = bundle_root / report_rel
            if (not report_path.is_file()
                    or report_path.stat().st_size != report_record.get("size")
                    or sha256_file(report_path) != report_record.get("sha256")):
                raise SystemExit(f"storage compile report bytes differ from bundle entry {index}")
            driver_manifest_rel = Path(str(item.get("driver_manifest", "")))
            if driver_manifest_rel.is_absolute() or ".." in driver_manifest_rel.parts:
                raise SystemExit(f"invalid storage driver manifest path at entry {index}")
            component_manifest_path = bundle_root / driver_manifest_rel
            if (not component_manifest_path.is_file()
                    or sha256_file(component_manifest_path) != item.get("driver_manifest_sha256")):
                raise SystemExit(f"storage driver producer manifest SHA missing at entry {index}")
            component_manifest = json.loads(component_manifest_path.read_text())
            component_integration = component_manifest.get("integration", {})
            object_field = "combined_object" if item.get("component") == "QcomSdcard" else "object"
            component_abi = component_manifest.get("kext_abi", {})
            component_archive_abi = component_manifest.get("archive_kext_abi", {})
            expected_abi = {
                "status": "passed", "config_embedded": 1,
                "apple_kext_vtable_padding": 0, "apple_kext_align_containers": 1,
            }
            if (component_manifest.get("component") != item.get("component")
                    or component_integration.get("role") != role
                    or component_integration.get("force_load") is not True
                    or component_manifest.get("required_symbols") != sorted(required)
                    or component_manifest.get("source", {}).get("sha256") != item.get("source_sha256")
                    or component_manifest.get(object_field, {}).get("sha256") != item.get("object_sha256")
                    or component_manifest.get(object_field, {}).get("size") != item.get("object_size")
                    or component_manifest.get("xnu", {}).get("commit") != item.get("xnu_commit")
                    or component_manifest.get("iostorage", {}).get("commit") != item.get("iostorage_commit")
                    or any(component_abi.get(key) != value for key, value in expected_abi.items())
                    or component_archive_abi.get("status") != "passed"
                    or component_archive_abi.get("reserved_abi_imports") != []
                    or component_manifest.get("ci_provenance") != bundle_ci):
                raise SystemExit(f"storage driver producer manifest mismatch at entry {index}")
            if item.get("ci_provenance") != bundle_ci:
                raise SystemExit(f"storage driver entry producer provenance mismatch at entry {index}")
        if expected is not None:
            expected_entries = expected.get("drivers")
            if not isinstance(expected_entries, list) or len(expected_entries) != len(drivers):
                raise SystemExit("storage driver bundle entry count does not match native manifest")
            expected_fields = ("order", "component", "role", "required_symbols", "object_sha256",
                               "driver_manifest", "driver_manifest_sha256", "source_sha256",
                               "xnu_commit", "iostorage_commit", "ci_provenance", "source_path",
                               "source_files", "force_load", "object_path", "object_size",
                               "compile_report")
            for index, (actual_entry, expected_entry) in enumerate(zip(drivers, expected_entries)):
                if any(actual_entry.get(key) != expected_entry.get(key) for key in expected_fields):
                    raise SystemExit(f"storage driver bundle contract mismatch at entry {index}")
            expected_archive = expected.get("archive", {})
            if isinstance(expected_archive, dict):
                archive_name = expected_archive.get("name")
                archive_sha = expected_archive.get("sha256")
                archive_size = expected_archive.get("size")
            else:
                archive_name = expected_archive
                archive_sha = expected.get("sha256")
                archive_size = expected.get("size")
            if (archive.get("name") != archive_name
                    or archive.get("sha256") != archive_sha
                    or archive.get("size") != archive_size):
                raise SystemExit("unified storage archive does not match native build manifest")
            expected_ci = expected.get("ci_provenance", {})
            if data.get("ci_provenance") != expected_ci:
                raise SystemExit("storage driver producer provenance does not match native manifest")
            if data.get("producer_implementation") != expected.get("producer_implementation"):
                raise SystemExit("storage producer implementation does not match native manifest")
            if composition != expected.get("composition"):
                raise SystemExit("storage object composition does not match native manifest")
            expected_run_fields = {
                "run_id": expected.get("run_id"), "artifact_name": expected.get("name"),
                "head_sha": expected.get("head_sha"), "head_branch": expected.get("head_branch"),
                "workflow_name": "R208 TF validation",
            }
            if any(bundle_ci.get(key) != value for key, value in expected_run_fields.items()):
                raise SystemExit("storage driver bundle producer identity differs from native manifest")
            if sha256_file(manifest_path) != expected.get("bundle_manifest_sha256"):
                raise SystemExit("storage driver bundle manifest SHA-256 does not match native manifest")
        return data

    integration = data.get("integration", {})
    role = integration.get("role")
    if role not in DRIVER_REQUIRED_SYMBOLS_BY_ROLE:
        raise SystemExit(
            f"unsupported driver manifest role {role!r}; "
            f"expected one of {sorted(DRIVER_REQUIRED_SYMBOLS_BY_ROLE)}"
        )
    if integration.get("force_load") is not True:
        raise SystemExit("driver manifest must require force_load=true")
    archive = data.get("archive", {})
    archive_sha = archive.get("sha256")
    if not archive_sha or len(archive_paths) != 1:
        raise SystemExit("driver manifest must bind exactly one archive")
    actual = sha256_file(archive_paths[0])
    if actual != archive_sha:
        raise SystemExit(
            f"driver archive SHA-256 {actual} does not match manifest {archive_sha}"
        )
    if archive_paths[0].name != Path(archive.get("path", archive_paths[0].name)).name:
        raise SystemExit("driver archive filename does not match its producer manifest")
    if expected is not None:
        expected_archive = expected.get("sha256")
        if actual != expected_archive:
            raise SystemExit("driver archive SHA-256 does not match native build manifest")
        if archive_paths[0].name != expected.get("archive"):
            raise SystemExit("driver archive name does not match native build manifest")
        expected_ci = {
            "run_id": expected.get("run_id"),
            "artifact_name": expected.get("name"),
            "head_sha": expected.get("head_sha"),
            "head_branch": expected.get("head_branch"),
            "workflow_name": "R208 TF validation",
        }
        actual_ci = data.get("ci_provenance", {})
        for key, value in expected_ci.items():
            if value is not None and actual_ci.get(key) != value:
                raise SystemExit(f"driver producer {key} does not match native build manifest")
        expected_source = {
            "sha256": expected.get("source_sha256"),
            "xnu_commit": expected.get("xnu_commit"),
            "iostorage_commit": expected.get("iostorage_commit"),
        }
        actual_source = {
            "sha256": data.get("source", {}).get("sha256"),
            "xnu_commit": data.get("xnu", {}).get("commit"),
            "iostorage_commit": data.get("iostorage", {}).get("commit"),
        }
        if actual_source != expected_source:
            raise SystemExit("driver source/XNU/IOStorage provenance does not match native build manifest")
        if sha256_file(manifest_path) != expected.get("driver_manifest_sha256"):
            raise SystemExit("driver manifest SHA-256 does not match native build manifest")
        abi = data.get("kext_abi", {})
        expected_abi = {
            "status": "passed", "config_embedded": 1,
            "apple_kext_vtable_padding": 0, "apple_kext_align_containers": 1,
        }
        if any(abi.get(key) != value for key, value in expected_abi.items()):
            raise SystemExit("driver KEXT ABI contract does not match embedded XNU ABI")
        archive_abi = data.get("archive_kext_abi", {})
        if archive_abi.get("status") != "passed" or archive_abi.get("reserved_abi_imports") != []:
            raise SystemExit("driver archive has no passing reserved-slot ABI audit")
    return data


def audit_driver_kernel(kernel: Path, manifest: dict) -> dict:
    """Prove the force-loaded driver symbols survived the link."""
    result = subprocess.run(
        ["xcrun", "nm", "-g", "-j", str(kernel)],
        capture_output=True, text=True, check=False,
    )
    if result.returncode:
        detail = result.stderr.strip() or result.stdout.strip()
        raise SystemExit(f"kernel symbol inventory failed: {detail}")
    symbols = set(result.stdout.splitlines())
    entries = manifest.get("drivers")
    if isinstance(entries, list):
        audited = []
        for entry in entries:
            role = entry["role"]
            required = DRIVER_REQUIRED_SYMBOLS_BY_ROLE.get(role)
            if required is None:
                raise SystemExit(f"unsupported driver integration role: {role!r}")
            missing = sorted(required - symbols)
            if missing:
                raise SystemExit(f"force-loaded {role} driver symbols missing from kernel: "
                                 + ", ".join(missing))
            if entry.get("force_load") is not True:
                raise SystemExit(f"storage role {role} is not marked force_load=true")
            audited.append({"component": entry["component"], "role": role,
                            "archive_sha256": manifest["archive"]["sha256"],
                            "force_load": entry["force_load"],
                            "required_symbols": sorted(required), "missing_symbols": [],
                            "status": "passed"})
        return {"status": "passed", "archive_sha256": manifest["archive"]["sha256"],
                "components": [item["component"] for item in audited], "drivers": audited}

    role = manifest["integration"]["role"]
    required = DRIVER_REQUIRED_SYMBOLS_BY_ROLE.get(role)
    if required is None:
        raise SystemExit(f"unsupported driver integration role: {role!r}")
    missing = sorted(required - symbols)
    if missing:
        raise SystemExit(f"force-loaded {role} driver symbols missing from kernel: "
                         + ", ".join(missing))
    return {"role": role, "force_load": manifest["integration"]["force_load"],
            "required_symbols": sorted(required), "missing_symbols": missing,
            "status": "passed"}


def load_driver_integration(
    archive_paths: list[Path], manifest_path: Path | None,
    *, expected: dict[str, object] | None = None,
) -> dict | None:
    if archive_paths and manifest_path is None:
        raise SystemExit("--driver-archive requires --driver-manifest")
    if manifest_path is not None and not archive_paths:
        raise SystemExit("--driver-manifest requires --driver-archive")
    if manifest_path is None:
        return None
    return validate_driver_manifest(
        manifest_path.resolve(strict=True), archive_paths, expected=expected)


def input_archive_defined_symbols(archive: Path) -> set[str]:
    """Defined external symbols of the InputBundle archive (fail-closed)."""
    result = subprocess.run(["xcrun", "nm", "-g", "-U", "-j", str(archive)],
                            capture_output=True, text=True, check=False)
    if result.returncode:
        detail = result.stderr.strip() or result.stdout.strip()
        raise SystemExit(f"input driver archive symbol inventory failed: {detail}")
    return {line.strip() for line in result.stdout.splitlines() if line.strip()}


def input_driver_required_symbols(data: dict, *, require_phaseb: bool = False) -> list[str]:
    """Effective symbol contract: baseline always, plus every declared/forced Phase-B symbol."""
    declared: list[str] = []
    for key in INPUT_DRIVER_SYMBOL_KEYS:
        value = data.get(key)
        if value is None:
            continue
        if not isinstance(value, list) or not all(isinstance(item, str) for item in value):
            raise SystemExit(f"input driver {key} must be a list of symbol names")
        declared.extend(value)
    listed = data.get("required_symbols")
    if not isinstance(listed, list) or listed != sorted(set(listed)):
        raise SystemExit("input driver required symbol contract mismatch: "
                         "required_symbols must be a sorted unique list")
    missing_baseline = sorted(INPUT_DRIVER_BASELINE_SYMBOLS - set(listed))
    if missing_baseline:
        raise SystemExit("input driver required symbol contract mismatch: baseline missing "
                         + ", ".join(missing_baseline))
    unknown = sorted(set(declared) - INPUT_DRIVER_KNOWN_SYMBOLS)
    if unknown:
        raise SystemExit("input driver required symbol contract mismatch: unknown symbols "
                         + ", ".join(unknown))
    required = set(INPUT_DRIVER_BASELINE_SYMBOLS) | set(declared)
    if require_phaseb:
        required |= INPUT_DRIVER_PHASEB_SYMBOLS
    return sorted(required)


def validate_input_driver_manifest(manifest_path: Path, archive_paths: list[Path],
                                   *, require_phaseb: bool = False) -> dict:
    """Bind the touch/HID InputBundle: one archive, one role, fixed component order."""
    data = json.loads(manifest_path.read_text())
    if len(archive_paths) != 1:
        raise SystemExit("input driver bundle must be delivered as one unified archive")
    integration = data.get("integration", {})
    if integration.get("role") != INPUT_DRIVER_ROLE:
        raise SystemExit(f"input driver bundle role must be {INPUT_DRIVER_ROLE!r}")
    if integration.get("force_load") is not True:
        raise SystemExit("input driver bundle must require force_load=true")
    if data.get("components") != INPUT_DRIVER_COMPONENTS:
        raise SystemExit("input driver bundle components are not the QUP/RMI4/HID triple")
    required = input_driver_required_symbols(data, require_phaseb=require_phaseb)
    if data.get("xnu_commit") != XNU_COMMIT:
        raise SystemExit("input driver XNU commit mismatch")
    archive = data.get("archive", {})
    archive_path = archive_paths[0]
    if (archive_path.name != archive.get("name")
            or archive_path.stat().st_size != archive.get("size")
            or sha256_file(archive_path) != archive.get("sha256")):
        raise SystemExit("input driver archive bytes do not match its bundle manifest")
    if set(required) - INPUT_DRIVER_BASELINE_SYMBOLS:
        # Phase-B contract: prove every required symbol is defined in libQcomInput.a.
        missing = sorted(set(required) - input_archive_defined_symbols(archive_path))
        if missing:
            raise SystemExit("input driver archive does not define required symbols: "
                             + ", ".join(missing))
    data = dict(data)
    data["effective_required_symbols"] = required
    return data


def load_input_driver_integration(archive_paths: list[Path],
                                  manifest_path: Path | None,
                                  *, require_phaseb: bool = False) -> dict | None:
    if require_phaseb and manifest_path is None:
        raise SystemExit("--require-input-phaseb requires --input-driver-manifest")
    if archive_paths and manifest_path is None:
        raise SystemExit("--input-driver-archive requires --input-driver-manifest")
    if manifest_path is not None and not archive_paths:
        raise SystemExit("--input-driver-manifest requires --input-driver-archive")
    if manifest_path is None:
        return None
    return validate_input_driver_manifest(manifest_path.resolve(strict=True), archive_paths,
                                          require_phaseb=require_phaseb)


def audit_input_driver_kernel(kernel: Path, manifest: dict) -> dict:
    result = subprocess.run(["xcrun", "nm", "-g", "-j", str(kernel)],
                            capture_output=True, text=True, check=False)
    if result.returncode:
        raise SystemExit(f"kernel symbol inventory failed: {result.stderr.strip()}")
    if manifest.get("effective_required_symbols"):
        required = set(manifest["effective_required_symbols"])
    elif "required_symbols" in manifest:
        required = set(input_driver_required_symbols(manifest))
    else:
        required = set(INPUT_DRIVER_REQUIRED_SYMBOLS)  # no declaration: strictest contract
    missing = sorted(required - set(result.stdout.splitlines()))
    if missing:
        raise SystemExit("force-loaded touch-input symbols missing from kernel: "
                         + ", ".join(missing))
    return {"status": "passed", "role": INPUT_DRIVER_ROLE,
            "archive_sha256": manifest["archive"]["sha256"],
            "components": list(INPUT_DRIVER_COMPONENTS),
            "required_symbols": sorted(required), "missing_symbols": []}


def display_archive_defined_symbols(archive: Path) -> set[str]:
    """Defined external symbols of the DisplayBundle archive (fail-closed)."""
    result = subprocess.run(["xcrun", "nm", "-g", "-U", "-j", str(archive)],
                            capture_output=True, text=True, check=False)
    if result.returncode:
        detail = result.stderr.strip() or result.stdout.strip()
        raise SystemExit(f"display driver archive symbol inventory failed: {detail}")
    return {line.strip() for line in result.stdout.splitlines() if line.strip()}


def display_driver_required_symbols(data: dict) -> list[str]:
    listed = data.get("required_symbols")
    if (not isinstance(listed, list) or not all(isinstance(s, str) for s in listed)
            or listed != sorted(set(listed))):
        raise SystemExit("display driver required_symbols must be a sorted unique list")
    missing = sorted(DISPLAY_DRIVER_BASELINE_SYMBOLS - set(listed))
    if missing:
        raise SystemExit("display driver required symbol contract mismatch: baseline missing "
                         + ", ".join(missing))
    unknown = sorted(set(listed) - DISPLAY_DRIVER_KNOWN_SYMBOLS)
    if unknown:
        raise SystemExit("display driver required symbol contract mismatch: unknown symbols "
                         + ", ".join(unknown))
    return sorted(set(listed) | DISPLAY_DRIVER_BASELINE_SYMBOLS)


def validate_display_driver_manifest(manifest_path: Path, archive_paths: list[Path]) -> dict:
    """Bind the QcomDisplay DisplayBundle: one archive, one role, nm-proven symbols."""
    data = json.loads(manifest_path.read_text())
    if len(archive_paths) != 1:
        raise SystemExit("display driver bundle must be delivered as one archive")
    if data.get("schema") != DISPLAY_DRIVER_SCHEMA:
        raise SystemExit(f"display driver bundle schema must be {DISPLAY_DRIVER_SCHEMA!r}")
    integration = data.get("integration", {})
    if integration.get("role") != DISPLAY_DRIVER_ROLE:
        raise SystemExit(f"display driver bundle role must be {DISPLAY_DRIVER_ROLE!r}")
    if integration.get("force_load") is not True:
        raise SystemExit("display driver bundle must require force_load=true")
    if data.get("components") != DISPLAY_DRIVER_COMPONENTS:
        raise SystemExit("display driver bundle components must be exactly QcomDisplay, QcomIOSurface")
    if data.get("xnu_commit") != XNU_COMMIT:
        raise SystemExit("display driver XNU commit mismatch")
    required = display_driver_required_symbols(data)
    archive = data.get("archive", {})
    archive_path = archive_paths[0]
    if (archive_path.name != DISPLAY_DRIVER_ARCHIVE or archive_path.name != archive.get("name")
            or archive_path.stat().st_size != archive.get("size")
            or sha256_file(archive_path) != archive.get("sha256")):
        raise SystemExit("display driver archive bytes do not match its bundle manifest")
    missing = sorted(set(required) - display_archive_defined_symbols(archive_path))
    if missing:
        raise SystemExit("display driver archive does not define required symbols: "
                         + ", ".join(missing))
    data = dict(data)
    data["effective_required_symbols"] = required
    return data


def load_display_driver_integration(archive_paths: list[Path],
                                    manifest_path: Path | None) -> dict | None:
    if archive_paths and manifest_path is None:
        raise SystemExit("--display-driver-archive requires --display-driver-manifest")
    if manifest_path is not None and not archive_paths:
        raise SystemExit("--display-driver-manifest requires --display-driver-archive")
    if manifest_path is None:
        return None
    return validate_display_driver_manifest(manifest_path.resolve(strict=True), archive_paths)


def audit_display_driver_kernel(kernel: Path, manifest: dict) -> dict:
    result = subprocess.run(["xcrun", "nm", "-g", "-j", str(kernel)],
                            capture_output=True, text=True, check=False)
    if result.returncode:
        raise SystemExit(f"kernel symbol inventory failed: {result.stderr.strip()}")
    required = set(manifest.get("effective_required_symbols")
                   or display_driver_required_symbols(manifest))
    missing = sorted(required - set(result.stdout.splitlines()))
    if missing:
        raise SystemExit("force-loaded display-framebuffer symbols missing from kernel: "
                         + ", ".join(missing))
    return {"status": "passed", "role": DISPLAY_DRIVER_ROLE,
            "archive_sha256": manifest["archive"]["sha256"],
            "components": list(DISPLAY_DRIVER_COMPONENTS),
            "required_symbols": sorted(required), "missing_symbols": []}


def keystore_archive_defined_symbols(archive: Path) -> set[str]:
    """Defined external symbols of the KeyStoreBundle archive (fail-closed)."""
    result = subprocess.run(["xcrun", "nm", "-g", "-U", "-j", str(archive)],
                            capture_output=True, text=True, check=False)
    if result.returncode:
        detail = result.stderr.strip() or result.stdout.strip()
        raise SystemExit(f"keystore driver archive symbol inventory failed: {detail}")
    return {line.strip() for line in result.stdout.splitlines() if line.strip()}


def keystore_driver_required_symbols(data: dict) -> list[str]:
    listed = data.get("required_symbols")
    if (not isinstance(listed, list) or not all(isinstance(s, str) for s in listed)
            or listed != sorted(set(listed))):
        raise SystemExit("keystore driver required_symbols must be a sorted unique list")
    missing = sorted(KEYSTORE_DRIVER_BASELINE_SYMBOLS - set(listed))
    if missing:
        raise SystemExit("keystore driver required symbol contract mismatch: baseline missing "
                         + ", ".join(missing))
    unknown = sorted(set(listed) - KEYSTORE_DRIVER_KNOWN_SYMBOLS)
    if unknown:
        raise SystemExit("keystore driver required symbol contract mismatch: unknown symbols "
                         + ", ".join(unknown))
    return sorted(set(listed) | KEYSTORE_DRIVER_BASELINE_SYMBOLS)


def validate_keystore_driver_manifest(manifest_path: Path, archive_paths: list[Path]) -> dict:
    """Bind the QcomKeyStore KeyStoreBundle: one archive, one role, nm-proven symbols."""
    data = json.loads(manifest_path.read_text())
    if len(archive_paths) != 1:
        raise SystemExit("keystore driver bundle must be delivered as one archive")
    if data.get("schema") != KEYSTORE_DRIVER_SCHEMA:
        raise SystemExit(f"keystore driver bundle schema must be {KEYSTORE_DRIVER_SCHEMA!r}")
    integration = data.get("integration", {})
    if integration.get("role") != KEYSTORE_DRIVER_ROLE:
        raise SystemExit(f"keystore driver bundle role must be {KEYSTORE_DRIVER_ROLE!r}")
    if integration.get("force_load") is not True:
        raise SystemExit("keystore driver bundle must require force_load=true")
    if data.get("components") != KEYSTORE_DRIVER_COMPONENTS:
        raise SystemExit("keystore driver bundle components must be exactly QcomKeyStore")
    if data.get("xnu_commit") != XNU_COMMIT:
        raise SystemExit("keystore driver XNU commit mismatch")
    required = keystore_driver_required_symbols(data)
    archive = data.get("archive", {})
    archive_path = archive_paths[0]
    if (archive_path.name != KEYSTORE_DRIVER_ARCHIVE or archive_path.name != archive.get("name")
            or archive_path.stat().st_size != archive.get("size")
            or sha256_file(archive_path) != archive.get("sha256")):
        raise SystemExit("keystore driver archive bytes do not match its bundle manifest")
    missing = sorted(set(required) - keystore_archive_defined_symbols(archive_path))
    if missing:
        raise SystemExit("keystore driver archive does not define required symbols: "
                         + ", ".join(missing))
    data = dict(data)
    data["effective_required_symbols"] = required
    return data


def load_keystore_driver_integration(archive_paths: list[Path],
                                    manifest_path: Path | None) -> dict | None:
    if archive_paths and manifest_path is None:
        raise SystemExit("--keystore-driver-archive requires --keystore-driver-manifest")
    if manifest_path is not None and not archive_paths:
        raise SystemExit("--keystore-driver-manifest requires --keystore-driver-archive")
    if manifest_path is None:
        return None
    return validate_keystore_driver_manifest(manifest_path.resolve(strict=True), archive_paths)


def audit_keystore_driver_kernel(kernel: Path, manifest: dict) -> dict:
    result = subprocess.run(["xcrun", "nm", "-g", "-j", str(kernel)],
                            capture_output=True, text=True, check=False)
    if result.returncode:
        raise SystemExit(f"kernel symbol inventory failed: {result.stderr.strip()}")
    required = set(manifest.get("effective_required_symbols")
                   or keystore_driver_required_symbols(manifest))
    missing = sorted(required - set(result.stdout.splitlines()))
    if missing:
        raise SystemExit("force-loaded keystore-applekeystore symbols missing from kernel: "
                         + ", ".join(missing))
    return {"status": "passed", "role": KEYSTORE_DRIVER_ROLE,
            "archive_sha256": manifest["archive"]["sha256"],
            "components": list(KEYSTORE_DRIVER_COMPONENTS),
            "required_symbols": sorted(required), "missing_symbols": []}


def audio_archive_defined_symbols(archive: Path) -> set[str]:
    """Defined external symbols of the AudioBundle archive (fail-closed)."""
    result = subprocess.run(["xcrun", "nm", "-g", "-U", "-j", str(archive)],
                            capture_output=True, text=True, check=False)
    if result.returncode:
        detail = result.stderr.strip() or result.stdout.strip()
        raise SystemExit(f"audio driver archive symbol inventory failed: {detail}")
    return {line.strip() for line in result.stdout.splitlines() if line.strip()}


def audio_driver_required_symbols(data: dict) -> list[str]:
    listed = data.get("required_symbols")
    if (not isinstance(listed, list) or not all(isinstance(s, str) for s in listed)
            or listed != sorted(set(listed))):
        raise SystemExit("audio driver required_symbols must be a sorted unique list")
    missing = sorted(AUDIO_DRIVER_BASELINE_SYMBOLS - set(listed))
    if missing:
        raise SystemExit("audio driver required symbol contract mismatch: baseline missing "
                         + ", ".join(missing))
    unknown = sorted(set(listed) - AUDIO_DRIVER_KNOWN_SYMBOLS)
    if unknown:
        raise SystemExit("audio driver required symbol contract mismatch: unknown symbols "
                         + ", ".join(unknown))
    return sorted(set(listed) | AUDIO_DRIVER_BASELINE_SYMBOLS)


def validate_audio_driver_manifest(manifest_path: Path, archive_paths: list[Path]) -> dict:
    """Bind the QcomAudio AudioBundle: one archive, one role, nm-proven symbols."""
    data = json.loads(manifest_path.read_text())
    if len(archive_paths) != 1:
        raise SystemExit("audio driver bundle must be delivered as one archive")
    if data.get("schema") != AUDIO_DRIVER_SCHEMA:
        raise SystemExit(f"audio driver bundle schema must be {AUDIO_DRIVER_SCHEMA!r}")
    integration = data.get("integration", {})
    if integration.get("role") != AUDIO_DRIVER_ROLE:
        raise SystemExit(f"audio driver bundle role must be {AUDIO_DRIVER_ROLE!r}")
    if integration.get("force_load") is not True:
        raise SystemExit("audio driver bundle must require force_load=true")
    if data.get("components") != AUDIO_DRIVER_COMPONENTS:
        raise SystemExit("audio driver bundle components must be exactly QcomAudio")
    if data.get("xnu_commit") != XNU_COMMIT:
        raise SystemExit("audio driver XNU commit mismatch")
    required = audio_driver_required_symbols(data)
    archive = data.get("archive", {})
    archive_path = archive_paths[0]
    if (archive_path.name != AUDIO_DRIVER_ARCHIVE or archive_path.name != archive.get("name")
            or archive_path.stat().st_size != archive.get("size")
            or sha256_file(archive_path) != archive.get("sha256")):
        raise SystemExit("audio driver archive bytes do not match its bundle manifest")
    missing = sorted(set(required) - audio_archive_defined_symbols(archive_path))
    if missing:
        raise SystemExit("audio driver archive does not define required symbols: "
                         + ", ".join(missing))
    data = dict(data)
    data["effective_required_symbols"] = required
    return data


def load_audio_driver_integration(archive_paths: list[Path],
                                  manifest_path: Path | None) -> dict | None:
    if archive_paths and manifest_path is None:
        raise SystemExit("--audio-driver-archive requires --audio-driver-manifest")
    if manifest_path is not None and not archive_paths:
        raise SystemExit("--audio-driver-manifest requires --audio-driver-archive")
    if manifest_path is None:
        return None
    return validate_audio_driver_manifest(manifest_path.resolve(strict=True), archive_paths)


def audit_audio_driver_kernel(kernel: Path, manifest: dict) -> dict:
    result = subprocess.run(["xcrun", "nm", "-g", "-j", str(kernel)],
                            capture_output=True, text=True, check=False)
    if result.returncode:
        raise SystemExit(f"kernel symbol inventory failed: {result.stderr.strip()}")
    required = set(manifest.get("effective_required_symbols")
                   or audio_driver_required_symbols(manifest))
    missing = sorted(required - set(result.stdout.splitlines()))
    if missing:
        raise SystemExit("force-loaded audio-null-sink symbols missing from kernel: "
                         + ", ".join(missing))
    return {"status": "passed", "role": AUDIO_DRIVER_ROLE,
            "archive_sha256": manifest["archive"]["sha256"],
            "components": list(AUDIO_DRIVER_COMPONENTS),
            "required_symbols": sorted(required), "missing_symbols": []}


def battery_archive_defined_symbols(archive: Path) -> set[str]:
    """Defined external symbols of the BatteryBundle archive (fail-closed)."""
    result = subprocess.run(["xcrun", "nm", "-g", "-U", "-j", str(archive)],
                            capture_output=True, text=True, check=False)
    if result.returncode:
        detail = result.stderr.strip() or result.stdout.strip()
        raise SystemExit(f"battery driver archive symbol inventory failed: {detail}")
    return {line.strip() for line in result.stdout.splitlines() if line.strip()}


def battery_driver_required_symbols(data: dict) -> list[str]:
    listed = data.get("required_symbols")
    if (not isinstance(listed, list) or not all(isinstance(s, str) for s in listed)
            or listed != sorted(set(listed))):
        raise SystemExit("battery driver required_symbols must be a sorted unique list")
    missing = sorted(BATTERY_DRIVER_BASELINE_SYMBOLS - set(listed))
    if missing:
        raise SystemExit("battery driver required symbol contract mismatch: baseline missing "
                         + ", ".join(missing))
    unknown = sorted(set(listed) - BATTERY_DRIVER_KNOWN_SYMBOLS)
    if unknown:
        raise SystemExit("battery driver required symbol contract mismatch: unknown symbols "
                         + ", ".join(unknown))
    return sorted(set(listed) | BATTERY_DRIVER_BASELINE_SYMBOLS)


def validate_battery_driver_manifest(manifest_path: Path, archive_paths: list[Path]) -> dict:
    """Bind the QcomBattery BatteryBundle: one archive, one role, nm-proven symbols."""
    data = json.loads(manifest_path.read_text())
    if len(archive_paths) != 1:
        raise SystemExit("battery driver bundle must be delivered as one archive")
    if data.get("schema") != BATTERY_DRIVER_SCHEMA:
        raise SystemExit(f"battery driver bundle schema must be {BATTERY_DRIVER_SCHEMA!r}")
    integration = data.get("integration", {})
    if integration.get("role") != BATTERY_DRIVER_ROLE:
        raise SystemExit(f"battery driver bundle role must be {BATTERY_DRIVER_ROLE!r}")
    if integration.get("force_load") is not True:
        raise SystemExit("battery driver bundle must require force_load=true")
    if data.get("components") != BATTERY_DRIVER_COMPONENTS:
        raise SystemExit("battery driver bundle components must be exactly QcomBattery")
    if data.get("xnu_commit") != XNU_COMMIT:
        raise SystemExit("battery driver XNU commit mismatch")
    required = battery_driver_required_symbols(data)
    archive = data.get("archive", {})
    archive_path = archive_paths[0]
    if (archive_path.name != BATTERY_DRIVER_ARCHIVE or archive_path.name != archive.get("name")
            or archive_path.stat().st_size != archive.get("size")
            or sha256_file(archive_path) != archive.get("sha256")):
        raise SystemExit("battery driver archive bytes do not match its bundle manifest")
    missing = sorted(set(required) - battery_archive_defined_symbols(archive_path))
    if missing:
        raise SystemExit("battery driver archive does not define required symbols: "
                         + ", ".join(missing))
    data = dict(data)
    data["effective_required_symbols"] = required
    return data


def load_battery_driver_integration(archive_paths: list[Path],
                                    manifest_path: Path | None) -> dict | None:
    if archive_paths and manifest_path is None:
        raise SystemExit("--battery-driver-archive requires --battery-driver-manifest")
    if manifest_path is not None and not archive_paths:
        raise SystemExit("--battery-driver-manifest requires --battery-driver-archive")
    if manifest_path is None:
        return None
    return validate_battery_driver_manifest(manifest_path.resolve(strict=True), archive_paths)


def audit_battery_driver_kernel(kernel: Path, manifest: dict) -> dict:
    result = subprocess.run(["xcrun", "nm", "-g", "-j", str(kernel)],
                            capture_output=True, text=True, check=False)
    if result.returncode:
        raise SystemExit(f"kernel symbol inventory failed: {result.stderr.strip()}")
    required = set(manifest.get("effective_required_symbols")
                   or battery_driver_required_symbols(manifest))
    missing = sorted(required - set(result.stdout.splitlines()))
    if missing:
        raise SystemExit("force-loaded battery-powersource symbols missing from kernel: "
                         + ", ".join(missing))
    return {"status": "passed", "role": BATTERY_DRIVER_ROLE,
            "archive_sha256": manifest["archive"]["sha256"],
            "components": list(BATTERY_DRIVER_COMPONENTS),
            "required_symbols": sorted(required), "missing_symbols": []}


def _single_bundle_defined_symbols(archive: Path, label: str) -> set[str]:
    result = subprocess.run(["xcrun", "nm", "-g", "-U", "-j", str(archive)],
                            capture_output=True, text=True, check=False)
    if result.returncode:
        detail = result.stderr.strip() or result.stdout.strip()
        raise SystemExit(f"{label} driver archive symbol inventory failed: {detail}")
    return {
        line.strip()
        for line in result.stdout.splitlines()
        if line.strip() and not line.strip().endswith(":")
    }


def gpu_archive_defined_symbols(archive: Path) -> set[str]:
    return _single_bundle_defined_symbols(archive, "gpu")


def camera_archive_defined_symbols(archive: Path) -> set[str]:
    return _single_bundle_defined_symbols(archive, "camera")


def validate_gpu_driver_manifest(manifest_path: Path, archive_paths: list[Path]) -> dict:
    """Bind the QcomGpuA306 GpuA306Bundle (M1/M2a RO staging, no IOAcceleratorES)."""
    data = json.loads(manifest_path.read_text())
    if len(archive_paths) != 1:
        raise SystemExit("gpu driver bundle must be delivered as one archive")
    if data.get("schema") != GPU_DRIVER_SCHEMA:
        raise SystemExit(f"gpu driver bundle schema must be {GPU_DRIVER_SCHEMA!r}")
    integration = data.get("integration", {})
    if integration.get("role") != GPU_DRIVER_ROLE or integration.get("force_load") is not True:
        raise SystemExit("gpu driver bundle role/force_load mismatch")
    if (integration.get("boot_arg_gate") != "y35a_gpu_a306_ro=1"
            or integration.get("zero_mmio_write") is not True
            or integration.get("io_accelerator_es_enabled") is not False):
        raise SystemExit("gpu driver bundle safety contract mismatch")
    if data.get("components") != GPU_DRIVER_COMPONENTS:
        raise SystemExit("gpu driver bundle components must be exactly QcomGpuA306")
    if data.get("xnu_commit") != XNU_COMMIT:
        raise SystemExit("gpu driver XNU commit mismatch")
    listed = data.get("required_symbols")
    if (not isinstance(listed, list) or not all(isinstance(s, str) for s in listed)
            or listed != sorted(set(listed))
            or not GPU_DRIVER_BASELINE_SYMBOLS.issubset(listed)
            or not set(listed).issubset(GPU_DRIVER_KNOWN_SYMBOLS)):
        raise SystemExit("gpu driver required_symbols contract mismatch")
    archive = data.get("archive", {})
    archive_path = archive_paths[0]
    if (archive_path.name != GPU_DRIVER_ARCHIVE or archive_path.name != archive.get("name")
            or archive_path.stat().st_size != archive.get("size")
            or sha256_file(archive_path) != archive.get("sha256")):
        raise SystemExit("gpu driver archive bytes do not match its bundle manifest")
    required = sorted(set(listed) | GPU_DRIVER_BASELINE_SYMBOLS)
    missing = sorted(set(required) - gpu_archive_defined_symbols(archive_path))
    if missing:
        raise SystemExit("gpu driver archive does not define required symbols: " + ", ".join(missing))
    data = dict(data)
    data["effective_required_symbols"] = required
    return data


def validate_camera_driver_manifest(manifest_path: Path, archive_paths: list[Path]) -> dict:
    """Bind the QcomCamera CameraBundle (M0/M1 RO staging, zero MMIO/I2C write)."""
    data = json.loads(manifest_path.read_text())
    if len(archive_paths) != 1:
        raise SystemExit("camera driver bundle must be delivered as one archive")
    if data.get("schema") != CAMERA_DRIVER_SCHEMA:
        raise SystemExit(f"camera driver bundle schema must be {CAMERA_DRIVER_SCHEMA!r}")
    integration = data.get("integration", {})
    if integration.get("role") != CAMERA_DRIVER_ROLE or integration.get("force_load") is not True:
        raise SystemExit("camera driver bundle role/force_load mismatch")
    if (integration.get("boot_arg_gate") != "y35a_cam_ro=1"
            or integration.get("zero_mmio_write") is not True):
        raise SystemExit("camera driver bundle safety contract mismatch")
    if data.get("components") != CAMERA_DRIVER_COMPONENTS:
        raise SystemExit("camera driver bundle components must be exactly QcomCamera")
    if data.get("xnu_commit") != XNU_COMMIT:
        raise SystemExit("camera driver XNU commit mismatch")
    listed = data.get("required_symbols")
    if (not isinstance(listed, list) or not all(isinstance(s, str) for s in listed)
            or listed != sorted(set(listed))
            or not CAMERA_DRIVER_BASELINE_SYMBOLS.issubset(listed)
            or not set(listed).issubset(CAMERA_DRIVER_KNOWN_SYMBOLS)):
        raise SystemExit("camera driver required_symbols contract mismatch")
    archive = data.get("archive", {})
    archive_path = archive_paths[0]
    if (archive_path.name != CAMERA_DRIVER_ARCHIVE or archive_path.name != archive.get("name")
            or archive_path.stat().st_size != archive.get("size")
            or sha256_file(archive_path) != archive.get("sha256")):
        raise SystemExit("camera driver archive bytes do not match its bundle manifest")
    required = sorted(set(listed) | CAMERA_DRIVER_BASELINE_SYMBOLS)
    missing = sorted(set(required) - camera_archive_defined_symbols(archive_path))
    if missing:
        raise SystemExit("camera driver archive does not define required symbols: " + ", ".join(missing))
    data = dict(data)
    data["effective_required_symbols"] = required
    return data


def load_gpu_driver_integration(archive_paths: list[Path],
                                manifest_path: Path | None) -> dict | None:
    if archive_paths and manifest_path is None:
        raise SystemExit("--gpu-driver-archive requires --gpu-driver-manifest")
    if manifest_path is not None and not archive_paths:
        raise SystemExit("--gpu-driver-manifest requires --gpu-driver-archive")
    if manifest_path is None:
        return None
    return validate_gpu_driver_manifest(manifest_path.resolve(strict=True), archive_paths)


def audit_gpu_driver_kernel(kernel: Path, manifest: dict) -> dict:
    result = subprocess.run(["xcrun", "nm", "-g", "-j", str(kernel)],
                            capture_output=True, text=True, check=False)
    if result.returncode:
        raise SystemExit(f"kernel symbol inventory failed: {result.stderr.strip()}")
    required = set(manifest.get("effective_required_symbols") or GPU_DRIVER_BASELINE_SYMBOLS)
    present = {line.strip() for line in result.stdout.splitlines() if line.strip()}
    missing = sorted(required - present)
    if missing:
        raise SystemExit("force-loaded gpu-a306-ro symbols missing from kernel: " + ", ".join(missing))
    return {"status": "passed", "role": GPU_DRIVER_ROLE,
            "archive_sha256": manifest["archive"]["sha256"],
            "components": list(GPU_DRIVER_COMPONENTS),
            "required_symbols": sorted(required), "missing_symbols": []}


def load_camera_driver_integration(archive_paths: list[Path],
                                   manifest_path: Path | None) -> dict | None:
    if archive_paths and manifest_path is None:
        raise SystemExit("--camera-driver-archive requires --camera-driver-manifest")
    if manifest_path is not None and not archive_paths:
        raise SystemExit("--camera-driver-manifest requires --camera-driver-archive")
    if manifest_path is None:
        return None
    return validate_camera_driver_manifest(manifest_path.resolve(strict=True), archive_paths)


def audit_camera_driver_kernel(kernel: Path, manifest: dict) -> dict:
    result = subprocess.run(["xcrun", "nm", "-g", "-j", str(kernel)],
                            capture_output=True, text=True, check=False)
    if result.returncode:
        raise SystemExit(f"kernel symbol inventory failed: {result.stderr.strip()}")
    required = set(manifest.get("effective_required_symbols") or CAMERA_DRIVER_BASELINE_SYMBOLS)
    present = {line.strip() for line in result.stdout.splitlines() if line.strip()}
    missing = sorted(required - present)
    if missing:
        raise SystemExit("force-loaded camera-ro symbols missing from kernel: " + ", ".join(missing))
    return {"status": "passed", "role": CAMERA_DRIVER_ROLE,
            "archive_sha256": manifest["archive"]["sha256"],
            "components": list(CAMERA_DRIVER_COMPONENTS),
            "required_symbols": sorted(required), "missing_symbols": []}


def wifi_archive_defined_symbols(archive: Path) -> set[str]:
    return _single_bundle_defined_symbols(archive, "wifi")


def validate_wifi_driver_manifest(manifest_path: Path, archive_paths: list[Path]) -> dict:
    """Bind the QcomWcnssWifi WifiBundle (M0/M1 RO IOService shell, zero MMIO)."""
    data = json.loads(manifest_path.read_text())
    if len(archive_paths) != 1:
        raise SystemExit("wifi driver bundle must be delivered as one archive")
    if data.get("schema") != WIFI_DRIVER_SCHEMA:
        raise SystemExit(f"wifi driver bundle schema must be {WIFI_DRIVER_SCHEMA!r}")
    integration = data.get("integration", {})
    if integration.get("role") != WIFI_DRIVER_ROLE or integration.get("force_load") is not True:
        raise SystemExit("wifi driver bundle role/force_load mismatch")
    if (integration.get("boot_arg_gate") != "y35a_wifi_ro=1"
            or integration.get("zero_mmio_write") is not True):
        raise SystemExit("wifi driver bundle safety contract mismatch")
    if data.get("components") != WIFI_DRIVER_COMPONENTS:
        raise SystemExit("wifi driver bundle components must be exactly QcomWcnssWifi")
    if data.get("xnu_commit") != XNU_COMMIT:
        raise SystemExit("wifi driver XNU commit mismatch")
    listed = data.get("required_symbols")
    if (not isinstance(listed, list) or not all(isinstance(s, str) for s in listed)
            or listed != sorted(set(listed))
            or not WIFI_DRIVER_BASELINE_SYMBOLS.issubset(listed)
            or not set(listed).issubset(WIFI_DRIVER_KNOWN_SYMBOLS)):
        raise SystemExit("wifi driver required_symbols contract mismatch")
    archive = data.get("archive", {})
    archive_path = archive_paths[0]
    if (archive_path.name != WIFI_DRIVER_ARCHIVE or archive_path.name != archive.get("name")
            or archive_path.stat().st_size != archive.get("size")
            or sha256_file(archive_path) != archive.get("sha256")):
        raise SystemExit("wifi driver archive bytes do not match its bundle manifest")
    required = sorted(set(listed) | WIFI_DRIVER_BASELINE_SYMBOLS)
    missing = sorted(set(required) - wifi_archive_defined_symbols(archive_path))
    if missing:
        raise SystemExit("wifi driver archive does not define required symbols: " + ", ".join(missing))
    data = dict(data)
    data["effective_required_symbols"] = required
    return data


def load_wifi_driver_integration(archive_paths: list[Path],
                                 manifest_path: Path | None) -> dict | None:
    if archive_paths and manifest_path is None:
        raise SystemExit("--wifi-driver-archive requires --wifi-driver-manifest")
    if manifest_path is not None and not archive_paths:
        raise SystemExit("--wifi-driver-manifest requires --wifi-driver-archive")
    if manifest_path is None:
        return None
    return validate_wifi_driver_manifest(manifest_path.resolve(strict=True), archive_paths)


def audit_wifi_driver_kernel(kernel: Path, manifest: dict) -> dict:
    result = subprocess.run(["xcrun", "nm", "-g", "-j", str(kernel)],
                            capture_output=True, text=True, check=False)
    if result.returncode:
        raise SystemExit(f"kernel symbol inventory failed: {result.stderr.strip()}")
    required = set(manifest.get("effective_required_symbols") or WIFI_DRIVER_BASELINE_SYMBOLS)
    present = {line.strip() for line in result.stdout.splitlines() if line.strip()}
    missing = sorted(required - present)
    if missing:
        raise SystemExit("force-loaded wcnss-wifi-ro symbols missing from kernel: " + ", ".join(missing))
    return {"status": "passed", "role": WIFI_DRIVER_ROLE,
            "archive_sha256": manifest["archive"]["sha256"],
            "components": list(WIFI_DRIVER_COMPONENTS),
            "required_symbols": sorted(required), "missing_symbols": []}


def _capture(command: list[str], *, env: dict[str, str] | None = None) -> str:
    result = subprocess.run(command, capture_output=True, text=True, check=False, env=env)
    if result.returncode:
        detail = result.stderr.strip() or result.stdout.strip()
        raise SystemExit(f"command failed: {' '.join(command)}: {detail}")
    return result.stdout.strip()


def reject_external_build_path(path: Path, label: str) -> None:
    """Compilation stays on the internal disk; external volumes are offload-only.

    resolve() follows the macOS ``/Volumes/<boot volume>`` symlink back to ``/``,
    so a path that still starts with ``/Volumes`` is a real external volume.
    """
    resolved = Path(path).expanduser().resolve(strict=False)
    if len(resolved.parts) > 2 and resolved.parts[1] == "Volumes":
        raise SystemExit(
            f"{label} resolves onto external volume {resolved}; compile on the internal "
            "disk and move finished artifacts to /Volumes afterwards"
        )


def _xcode_inputs(developer_dir: Path) -> dict[str, object]:
    developer_dir = developer_dir.resolve(strict=True)
    reject_external_build_path(developer_dir, "developer dir")
    selected_env = os.environ.copy()
    selected_env["DEVELOPER_DIR"] = str(developer_dir)
    xcrun = Path("/usr/bin/xcrun")
    version_lines = _capture(
        [str(developer_dir / "usr/bin/xcodebuild"), "-version"],
        env=selected_env,
    ).splitlines()
    iphoneos = Path(_capture(
        [str(xcrun), "--sdk", "iphoneos", "--show-sdk-path"], env=selected_env))
    iphoneos_version = _capture(
        [str(xcrun), "--sdk", "iphoneos", "--show-sdk-version"], env=selected_env)
    macosx = Path(_capture(
        [str(xcrun), "--sdk", "macosx", "--show-sdk-path"], env=selected_env))
    if version_lines[:2] != ["Xcode 16.4", "Build version 16F6"]:
        raise SystemExit(f"expected Xcode 16.4 (16F6); found {version_lines}")
    if iphoneos_version != "18.5":
        raise SystemExit(f"expected iPhoneOS SDK 18.5; found {iphoneos_version}")
    toolchain = developer_dir / "Toolchains/XcodeDefault.xctoolchain/usr"
    required_tools = (
        developer_dir / "usr/bin/make", toolchain / "bin/clang", toolchain / "bin/clang++",
        toolchain / "bin/mig", toolchain / "libexec/migcom", toolchain / "bin/codesign_allocate",
    )
    missing = [str(path) for path in required_tools if not path.is_file()]
    if missing:
        raise SystemExit("Xcode toolchain is missing required files: " + ", ".join(missing))
    memory = int(_capture(["/usr/sbin/sysctl", "-n", "hw.memsize"]))
    physical = int(_capture(["/usr/sbin/sysctl", "-n", "hw.physicalcpu"]))
    logical = int(_capture(["/usr/sbin/sysctl", "-n", "hw.logicalcpu"]))
    host_version = _capture(["/usr/bin/sw_vers", "-productVersion"])
    return {
        "xcode_version": version_lines,
        "iphoneos_sdk": str(iphoneos),
        "iphoneos_sdk_version": iphoneos_version,
        "macosx_sdk": str(macosx),
        "developer_dir": str(developer_dir),
        "toolchain": str(toolchain),
        "memory_bytes": memory,
        "physical_cpu_count": physical,
        "logical_cpu_count": logical,
        "host_os_version": host_version,
    }


def _validate_build_inputs(fakeroot: Path, overlay: Path, xcrun_wrapper: Path) -> None:
    required = (
        fakeroot / "usr/include/sys/_symbol_aliasing.h",
        fakeroot / "usr/local/libexec/availability.pl",
        fakeroot / "usr/local/lib/kernel/libcc_kext.a",
        overlay / "SDKSettings.plist",
        overlay / "usr/local/libexec/availability.pl",
        overlay / "usr/local/lib/kernel/libfirehose_kernel.a",
        overlay / "usr/local/include/kernel/os/firehose_buffer_private.h",
        xcrun_wrapper,
    )
    missing = [str(path) for path in required if not path.exists()]
    if missing:
        raise SystemExit("native build inputs are missing: " + ", ".join(missing))
    dangling = [str(path) for path in overlay.rglob("*")
                if path.is_symlink() and not path.exists()]
    if dangling:
        raise SystemExit("SDK overlay contains dangling symlinks: " + ", ".join(dangling))


def _copy_tree(source: Path, destination: Path) -> None:
    if destination.exists() or destination.is_symlink():
        raise SystemExit(f"destination already exists; refusing to overwrite: {destination}")
    shutil.copytree(source, destination, symlinks=True, copy_function=shutil.copy2)


def _write_json(path: Path, value: object) -> None:
    temporary = path.with_name(path.name + ".tmp")
    temporary.write_text(json.dumps(value, indent=2, sort_keys=True) + "\n")
    os.replace(temporary, path)


def _run_logged(name: str, command: list[str], *, cwd: Path, env: dict[str, str],
                log_path: Path, provenance: dict[str, object]) -> None:
    step = {"name": name, "argv": command, "cwd": str(cwd), "log": str(log_path), "status": "running"}
    steps = provenance.setdefault("steps", [])
    steps.append(step)
    _write_json(Path(provenance["run_root"]) / "build-provenance.json", provenance)
    try:
        with log_path.open("wb") as log:
            result = subprocess.run(command, cwd=cwd, env=env, stdout=log,
                                    stderr=subprocess.STDOUT, check=False)
    except BaseException as error:
        step["status"] = "interrupted" if isinstance(error, KeyboardInterrupt) else "failed"
        step["error_type"] = type(error).__name__
        step["error"] = str(error)
        _write_json(Path(provenance["run_root"]) / "build-provenance.json", provenance)
        raise
    step["exit_code"] = result.returncode
    step["status"] = "passed" if result.returncode == 0 else "failed"
    _write_json(Path(provenance["run_root"]) / "build-provenance.json", provenance)
    if result.returncode:
        raise SystemExit(f"{name} failed with exit code {result.returncode}; log preserved at {log_path}")


def inspect_macho(path: Path) -> dict[str, object]:
    data = path.read_bytes()
    if len(data) < 32 or struct.unpack_from("<I", data, 0)[0] != MACHO_MAGIC_64:
        raise SystemExit(f"kernel is not a little-endian 64-bit Mach-O: {path}")
    cputype, cpusubtype, filetype, ncmds, sizeofcmds, flags, reserved = \
        struct.unpack_from("<iiIIIII", data, 4)
    if cputype != CPU_TYPE_ARM64 or filetype != MH_EXECUTE:
        raise SystemExit(f"kernel must be arm64 MH_EXECUTE; cputype={cputype} filetype={filetype}")
    offset = 32
    text_base = None
    segments = []
    for _ in range(ncmds):
        if offset + 8 > len(data):
            raise SystemExit("truncated Mach-O load commands")
        command, command_size = struct.unpack_from("<II", data, offset)
        if command_size < 8 or offset + command_size > len(data):
            raise SystemExit("invalid Mach-O load-command size")
        if command == LC_SEGMENT_64 and command_size >= 72:
            name = data[offset + 8:offset + 24].split(b"\0", 1)[0].decode("ascii", "replace")
            vmaddr, vmsize, fileoff, filesize = struct.unpack_from("<QQQQ", data, offset + 24)
            segments.append({"name": name, "vmaddr": hex(vmaddr), "vmsize": hex(vmsize),
                             "fileoff": hex(fileoff), "filesize": hex(filesize)})
            if name == "__TEXT":
                text_base = vmaddr
        offset += command_size
    if text_base != KERNEL_TEXT_BASE:
        raise SystemExit(f"__TEXT base {text_base!r} != expected {KERNEL_TEXT_BASE:#x}")
    return {
        "path": str(path), "bytes": len(data), "sha256": hashlib.sha256(data).hexdigest(),
        "cputype": cputype, "cpusubtype": cpusubtype, "filetype": filetype,
        "__TEXT_vmaddr": hex(text_base), "segments": segments,
    }


def build_environment(run_root: Path, *, developer_dir: Path, fakeroot: Path,
                      overlay: Path, toolchain: Path) -> dict[str, str]:
    env = {key: os.environ[key] for key in ("HOME", "USER", "LOGNAME", "LANG", "LC_ALL")
           if key in os.environ}
    env.update({
        "DEVELOPER_DIR": str(developer_dir),
        "PATH": ":".join((str(run_root / "compat/bin"), str(toolchain / "bin"),
                           str(developer_dir / "usr/bin"), "/usr/bin", "/bin", "/usr/sbin", "/sbin")),
        "UNIXNU_SDKROOT": str(overlay),
        "UNIXNU_PLATFORM_PATH": str(fakeroot / "Platforms/iPhoneOS.platform"),
        "TMPDIR": str(run_root / "tmp"),
    })
    return env


LIBPTHREAD_REVISION = "b4b8795e1d4030f45efe04947773b265240ce03c"


def libpthread_component_command(args: argparse.Namespace, *, run_root: Path, staged_source: Path,
                                 fakeroot: Path, overlay: Path, developer_dir: Path) -> list[str]:
    export_hdrs = run_root / "obj/EXPORT_HDRS"
    command = [sys.executable, str(ROOT / "scripts/build-libpthread-kernel-330.py"),
               "--source", str(run_root / "libpthread-src"),
               "--xnu-export-hdrs", str(export_hdrs), "--xnu-source", str(staged_source),
               "--out-archive", str(run_root / "libpthread/libpthread_kernel_330.a"),
               "--developer-dir", str(developer_dir), "--sdk-overlay", str(overlay),
               "--fakeroot", str(fakeroot),
               "--report", str(run_root / "libpthread/report.json")]
    for patch in args.libpthread_patch:
        command += ["--patch", str(Path(patch).resolve(strict=True))]
    return command


def build_libpthread_component(args: argparse.Namespace, *, run_root: Path, staged_source: Path,
                               fakeroot: Path, overlay: Path, developer_dir: Path,
                               env: dict[str, str], provenance: dict[str, object]) -> Path:
    """exp47: after installhdrs, compile libpthread-330 against this run's EXPORT_HDRS."""
    snapshot = run_root / "libpthread-src"
    _copy_tree(args.libpthread_source.resolve(strict=True), snapshot)
    head = _git_output(snapshot, "rev-parse", "HEAD")
    if head != LIBPTHREAD_REVISION:
        raise SystemExit(f"libpthread source {head} is not {LIBPTHREAD_REVISION}")
    (run_root / "libpthread").mkdir(exist_ok=True)
    command = libpthread_component_command(args, run_root=run_root, staged_source=staged_source,
                                           fakeroot=fakeroot, overlay=overlay,
                                           developer_dir=developer_dir)
    _run_logged("libpthread", command, cwd=run_root, env=env,
                log_path=run_root / "logs/libpthread.log", provenance=provenance)
    archive = run_root / "libpthread/libpthread_kernel_330.a"
    provenance["libpthread"] = {
        "source_commit": head,
        "patches": [{"path": str(p), "sha256": sha256_file(Path(p).resolve())}
                    for p in args.libpthread_patch],
        "producer_sha256": sha256_file(ROOT / "scripts/build-libpthread-kernel-330.py"),
        "archive": str(archive), "archive_sha256": sha256_file(archive),
    }
    return archive


def parse_args(argv: list[str] | None = None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--source", type=Path, default=DEFAULT_SOURCE)
    parser.add_argument("--source-diff", type=Path, default=DEFAULT_SOURCE_DIFF)
    parser.add_argument("--no-source-diff", dest="source_diff", action="store_const", const=None,
                        help="do not apply the historical default source diff")
    parser.add_argument("--patch", action="append", default=[], type=Path,
                        help="additional patch applied after --source-diff; repeatable")
    parser.add_argument("--source-provenance", type=Path, default=DEFAULT_SOURCE_PROVENANCE)
    parser.add_argument("--fakeroot", type=Path, default=DEFAULT_FAKEROOT)
    parser.add_argument("--sdk-overlay", type=Path, default=DEFAULT_SDK_OVERLAY)
    parser.add_argument("--xcrun-wrapper", type=Path, default=DEFAULT_XCRUN_WRAPPER)
    parser.add_argument("--developer-dir", type=Path,
                        help="explicit Xcode Developer directory; otherwise use xcode-select")
    parser.add_argument("--run-root", type=Path,
                        help="new output directory; must not already exist")
    parser.add_argument("--run-parent", type=Path, default=Path("/tmp"),
                        help="parent for the unique run directory when --run-root is omitted")
    parser.add_argument("--jobs", type=int, default=min(os.cpu_count() or 4, 8))
    parser.add_argument("--y35a-a53", action="store_true",
                        help="enable the explicit Y35A A53 configuration macro")
    parser.add_argument("--y35a-low-vector", action="store_true",
                        help="enable the Y35A low/high vector diagnostic macro")
    parser.add_argument("--phase-a-amfi", action="store_true",
                        help="enable Phase-A AMFI entry/return witness instrumentation")
    parser.add_argument("--y35a-storage-fallback", action="store_true",
                        help="enable the candidate Y35A TF-to-eMMC root fallback path")
    parser.add_argument("--native-minicrypto", action="store_true",
                        help="activate the vendored minicrypto slice (XNU_NATIVE_MINICRYPTO)")
    parser.add_argument("--native-hfs", action="store_true",
                        help="activate the vendored HFS root slice (XNU_NATIVE_HFS)")
    parser.add_argument("--native-miniamfi", action="store_true",
                        help="activate the vendored miniamfi entitlements slice (XNU_NATIVE_MINIAMFI)")
    parser.add_argument("--native-trust-cache", action="store_true",
                        help="activate the ARM64 static TrustCache slice (XNU_NATIVE_TRUST_CACHE)")
    parser.add_argument(Y35A_M7_DISPATCH_FLAG, dest="y35a_m7_dispatch_v1", action="store_true",
                        help="enable the Y35A M7 probe dispatcher at BSD startup")
    parser.add_argument(Y35A_GOAL5_RO_FLAG, dest="y35a_goal5_ro", action="store_true",
                        help="enable read-only Y35A Goal 5 device resolution")
    parser.add_argument("--earlylog-default-on", type=int, choices=(0, 1), default=0,
                        help="explicit v144 earlylog default opt-in; omitted or 0 preserves existing flags")
    parser.add_argument("--expected-sha256", help="optional exact kernel hash gate")
    parser.add_argument("--manifest", type=Path,
                        help="optional matching readback manifest for the final XNU static gate")
    parser.add_argument("--driver-archive", action="append", type=Path, default=[],
                        help="archive to force-load into the 4903 kernel; repeatable")
    parser.add_argument("--libpthread-source", type=Path,
                        help="exp47: libpthread-330.250.2 tree; built after installhdrs and force-loaded")
    parser.add_argument("--libpthread-patch", type=Path, action="append", default=[],
                        help="exp47: libpthread patch applied before the component build; repeatable")
    parser.add_argument("--driver-manifest", type=Path,
                        help="archive-builder manifest binding the force-loaded integration")
    parser.add_argument("--driver-contract", type=Path,
                        help="native-build manifest pinning the exact driver producer artifact")
    parser.add_argument("--input-driver-archive", action="append", type=Path, default=[],
                        help="touch/HID InputBundle archive, force-loaded after storage")
    parser.add_argument("--input-driver-manifest", type=Path,
                        help="InputBundle manifest binding the touch-input archive")
    parser.add_argument("--require-input-phaseb", action="store_true",
                        help="fail closed unless libQcomInput.a defines every Phase-B symbol")
    parser.add_argument("--display-driver-archive", action="append", type=Path, default=[],
                        help="QcomDisplay DisplayBundle archive (libQcomDisplay.a), force-loaded after input")
    parser.add_argument("--display-driver-manifest", type=Path,
                        help="DisplayBundle driver-bundle.json binding the display-framebuffer archive")
    parser.add_argument("--keystore-driver-archive", action="append", type=Path, default=[],
                        help="QcomKeyStore KeyStoreBundle archive (libQcomKeyStore.a), force-loaded after display")
    parser.add_argument("--keystore-driver-manifest", type=Path,
                        help="KeyStoreBundle driver-bundle.json binding the keystore-applekeystore archive")
    parser.add_argument("--audio-driver-archive", action="append", type=Path, default=[],
                        help="QcomAudio AudioBundle archive (libQcomAudio.a), force-loaded after keystore")
    parser.add_argument("--audio-driver-manifest", type=Path,
                        help="AudioBundle driver-bundle.json binding the audio-null-sink archive")
    parser.add_argument("--battery-driver-archive", action="append", type=Path, default=[],
                        help="QcomBattery BatteryBundle archive (libQcomBattery.a), force-loaded after audio")
    parser.add_argument("--battery-driver-manifest", type=Path,
                        help="BatteryBundle driver-bundle.json binding the battery-powersource archive")
    parser.add_argument("--gpu-driver-archive", action="append", type=Path, default=[],
                        help="QcomGpuA306 GpuA306Bundle archive (libQcomGpuA306.a), force-loaded after battery")
    parser.add_argument("--gpu-driver-manifest", type=Path,
                        help="GpuA306Bundle driver-bundle.json binding the gpu-a306-ro archive")
    parser.add_argument("--camera-driver-archive", action="append", type=Path, default=[],
                        help="QcomCamera CameraBundle archive (libQcomCamera.a), force-loaded after gpu")
    parser.add_argument("--camera-driver-manifest", type=Path,
                        help="CameraBundle driver-bundle.json binding the camera-ro archive")
    parser.add_argument("--wifi-driver-archive", action="append", type=Path, default=[],
                        help="QcomWcnssWifi WifiBundle archive (libQcomWcnssWifi.a), force-loaded after camera")
    parser.add_argument("--wifi-driver-manifest", type=Path,
                        help="WifiBundle driver-bundle.json binding the wcnss-wifi-ro archive")
    parser.add_argument("--aux-lib-archive", type=Path,
                        help="Y35A aux-lib v6 probe archive (libY35aAux.a), force-loaded after audio; "
                             "optional opt-in link hook, default off when omitted")
    parser.add_argument("--aux-lib-sha256",
                        help="expected SHA-256 of --aux-lib-archive; optional, default None leaves "
                             "aux_lib_archive verification unchanged (provenance-only, unpinned)")
    parser.add_argument("--static-verifier", type=Path,
                        help="candidate-specific offline kernel verifier")
    parser.add_argument("--static-verifier-sha256",
                        help="expected SHA-256 of --static-verifier")
    parser.add_argument("--plan-only", action="store_true",
                        help="validate inputs and print argv without creating output or running make")
    return parser.parse_args(argv)


def _inside(path: Path, parent: Path) -> bool:
    try:
        path.resolve(strict=False).relative_to(parent.resolve(strict=False))
        return True
    except ValueError:
        return False


def _paths_overlap(left: Path, right: Path) -> bool:
    left = Path(left).resolve(strict=False)
    right = Path(right).resolve(strict=False)
    return _inside(left, right) or _inside(right, left)


def referenced_tree_paths(paths: list[Path]) -> list[Path]:
    """Return input roots plus valid symlink targets nested in those roots."""
    roots = [Path(path).resolve(strict=True) for path in paths]
    found = set(roots)
    for root in roots:
        if not root.is_dir():
            continue
        for item in root.rglob("*"):
            if not item.is_symlink():
                continue
            try:
                found.add(item.resolve(strict=True))
            except (OSError, RuntimeError):
                continue
    return sorted(found, key=lambda path: str(path))


def allocate_isolated_run_root(
    *, explicit: Path | None, parent: Path, input_paths: list[Path]
) -> Path:
    """Allocate output only after proving it cannot contain or be inside an input."""
    resolved_inputs = [Path(path).resolve(strict=True) for path in input_paths]
    if explicit is not None:
        candidate = Path(explicit).expanduser().resolve(strict=False)
        for input_path in resolved_inputs:
            if _paths_overlap(candidate, input_path):
                raise SystemExit(
                    f"run output overlaps build input: {candidate} and {input_path}"
                )
    else:
        resolved_parent = Path(parent).expanduser().resolve(strict=True)
        for input_path in resolved_inputs:
            if _inside(resolved_parent, input_path):
                raise SystemExit(
                    f"run parent is inside build input: {resolved_parent} and {input_path}"
                )

    run_root = allocate_run_root(explicit=explicit, parent=parent)
    for input_path in resolved_inputs:
        if _paths_overlap(run_root, input_path):
            raise SystemExit(f"run output overlaps build input: {run_root} and {input_path}")
    return run_root


def run_recorded(
    provenance_path: Path, provenance: dict[str, object], operation
) -> int:
    """Keep the run-level terminal state accurate for errors and interrupts."""
    try:
        return operation()
    except BaseException as error:
        provenance["status"] = "interrupted" if isinstance(error, KeyboardInterrupt) else "failed"
        provenance["failure"] = {"type": type(error).__name__, "message": str(error)}
        _write_json(provenance_path, provenance)
        raise


def _execute_run(
    args: argparse.Namespace,
    *,
    run_root: Path,
    provenance: dict[str, object],
    provenance_path: Path,
    source: Path,
    source_provenance: Path,
    fakeroot_input: Path,
    overlay_input: Path,
    wrapper_input: Path,
    patch_paths: list[Path],
    xcode_info: dict[str, object],
    assets: dict[str, object],
    driver_archives: list[Path] | None = None,
    driver_manifest: dict | None = None,
    input_driver_archives: list[Path] | None = None,
    input_driver_manifest: dict | None = None,
    display_driver_archives: list[Path] | None = None,
    display_driver_manifest: dict | None = None,
    keystore_driver_archives: list[Path] | None = None,
    keystore_driver_manifest: dict | None = None,
    audio_driver_archives: list[Path] | None = None,
    audio_driver_manifest: dict | None = None,
    battery_driver_archives: list[Path] | None = None,
    battery_driver_manifest: dict | None = None,
    gpu_driver_archives: list[Path] | None = None,
    gpu_driver_manifest: dict | None = None,
    camera_driver_archives: list[Path] | None = None,
    camera_driver_manifest: dict | None = None,
    wifi_driver_archives: list[Path] | None = None,
    wifi_driver_manifest: dict | None = None,
    aux_lib_archive: Path | None = None,
) -> int:
    driver_archives = list(driver_archives or [])
    input_driver_archives = list(input_driver_archives or [])
    display_driver_archives = list(display_driver_archives or [])
    keystore_driver_archives = list(keystore_driver_archives or [])
    audio_driver_archives = list(audio_driver_archives or [])
    battery_driver_archives = list(battery_driver_archives or [])
    gpu_driver_archives = list(gpu_driver_archives or [])
    camera_driver_archives = list(camera_driver_archives or [])
    wifi_driver_archives = list(wifi_driver_archives or [])
    if args.phase_a_amfi and args.static_verifier is None:
        raise SystemExit("Phase-A AMFI native builds require their candidate-specific static verifier")
    (run_root / "logs").mkdir()
    (run_root / "tmp").mkdir()
    (run_root / "inputs").mkdir()
    staged_driver_archives = []
    for archive in driver_archives:
        staged = run_root / "inputs/archives" / archive.name
        staged.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(archive, staged)
        staged_driver_archives.append(staged)
    staged_input_archives = []
    for archive in input_driver_archives:
        staged = run_root / "inputs/input-archives" / archive.name
        staged.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(archive, staged)
        staged_input_archives.append(staged)
    staged_display_archives = []
    for archive in display_driver_archives:
        staged = run_root / "inputs/display-archives" / archive.name
        staged.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(archive, staged)
        staged_display_archives.append(staged)
    if display_driver_manifest is not None:
        display_manifest_path = getattr(args, "display_driver_manifest", None)
        if display_manifest_path is None:
            raise SystemExit("display driver manifest source path is missing")
        _copy_tree(Path(display_manifest_path).resolve(strict=True).parent,
                   run_root / "inputs/display-driver-bundle")
    staged_keystore_archives = []
    for archive in keystore_driver_archives:
        staged = run_root / "inputs/keystore-archives" / archive.name
        staged.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(archive, staged)
        staged_keystore_archives.append(staged)
    if keystore_driver_manifest is not None:
        keystore_manifest_path = getattr(args, "keystore_driver_manifest", None)
        if keystore_manifest_path is None:
            raise SystemExit("keystore driver manifest source path is missing")
        _copy_tree(Path(keystore_manifest_path).resolve(strict=True).parent,
                   run_root / "inputs/keystore-driver-bundle")
    staged_audio_archives = []
    for archive in audio_driver_archives:
        staged = run_root / "inputs/audio-archives" / archive.name
        staged.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(archive, staged)
        staged_audio_archives.append(staged)
    if audio_driver_manifest is not None:
        audio_manifest_path = getattr(args, "audio_driver_manifest", None)
        if audio_manifest_path is None:
            raise SystemExit("audio driver manifest source path is missing")
        _copy_tree(Path(audio_manifest_path).resolve(strict=True).parent,
                   run_root / "inputs/audio-driver-bundle")
    staged_battery_archives = []
    for archive in battery_driver_archives:
        staged = run_root / "inputs/battery-archives" / archive.name
        staged.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(archive, staged)
        staged_battery_archives.append(staged)
    if battery_driver_manifest is not None:
        battery_manifest_path = getattr(args, "battery_driver_manifest", None)
        if battery_manifest_path is None:
            raise SystemExit("battery driver manifest source path is missing")
        _copy_tree(Path(battery_manifest_path).resolve(strict=True).parent,
                   run_root / "inputs/battery-driver-bundle")
    staged_gpu_archives = []
    for archive in gpu_driver_archives:
        staged = run_root / "inputs/gpu-archives" / archive.name
        staged.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(archive, staged)
        staged_gpu_archives.append(staged)
    if gpu_driver_manifest is not None:
        gpu_manifest_path = getattr(args, "gpu_driver_manifest", None)
        if gpu_manifest_path is None:
            raise SystemExit("gpu driver manifest source path is missing")
        _copy_tree(Path(gpu_manifest_path).resolve(strict=True).parent,
                   run_root / "inputs/gpu-driver-bundle")
    staged_camera_archives = []
    for archive in camera_driver_archives:
        staged = run_root / "inputs/camera-archives" / archive.name
        staged.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(archive, staged)
        staged_camera_archives.append(staged)
    if camera_driver_manifest is not None:
        camera_manifest_path = getattr(args, "camera_driver_manifest", None)
        if camera_manifest_path is None:
            raise SystemExit("camera driver manifest source path is missing")
        _copy_tree(Path(camera_manifest_path).resolve(strict=True).parent,
                   run_root / "inputs/camera-driver-bundle")
    staged_wifi_archives = []
    for archive in wifi_driver_archives:
        staged = run_root / "inputs/wifi-archives" / archive.name
        staged.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(archive, staged)
        staged_wifi_archives.append(staged)
    if wifi_driver_manifest is not None:
        wifi_manifest_path = getattr(args, "wifi_driver_manifest", None)
        if wifi_manifest_path is None:
            raise SystemExit("wifi driver manifest source path is missing")
        _copy_tree(Path(wifi_manifest_path).resolve(strict=True).parent,
                   run_root / "inputs/wifi-driver-bundle")
    staged_aux_lib_archive = None
    if aux_lib_archive is not None:
        staged_aux_lib_archive = run_root / "inputs/aux-lib-archive" / aux_lib_archive.name
        staged_aux_lib_archive.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(aux_lib_archive, staged_aux_lib_archive)
    if driver_manifest is not None:
        if args.driver_manifest is None:
            raise SystemExit("driver manifest source path is missing")
        bundle_snapshot = run_root / "inputs/storage-driver-bundle"
        _copy_tree(args.driver_manifest.resolve(strict=True).parent, bundle_snapshot)
    staged_source = run_root / "src"
    fakeroot = run_root / "fakeroot"
    overlay = run_root / "sdk-overlay"
    _copy_tree(fakeroot_input, fakeroot)
    _copy_tree(overlay_input, overlay)
    compat_bin = run_root / "compat/bin"
    compat_bin.mkdir(parents=True)
    wrapper = compat_bin / "xcrun"
    shutil.copy2(wrapper_input, wrapper)
    input_patch_copies = []
    for index, patch_path in enumerate(patch_paths):
        snapshot = run_root / "inputs" / f"{index:02d}-{patch_path.name}"
        shutil.copy2(patch_path, snapshot)
        input_patch_copies.append(snapshot)
    shutil.copy2(source_provenance, run_root / "inputs/source-provenance.json")
    def record_staging(event: dict[str, object]) -> None:
        provenance["staging"] = event
        _write_json(provenance_path, provenance)

    source_hash_before = assets["source"]["tree_sha256"]
    source_hash_after_copy = stage_source_tree(
        source, staged_source, input_patch_copies, on_progress=record_staging,
    )
    if tree_sha256(source) != source_hash_before:
        raise SystemExit("input source changed during snapshot; preserving run root")
    provenance["staged_inputs"] = {
        "source_tree_after_patches_sha256": source_hash_after_copy,
        "fakeroot_tree_sha256": tree_sha256(fakeroot),
        "sdk_overlay_tree_sha256": tree_sha256(overlay),
        "xcrun_wrapper_sha256": sha256_file(wrapper),
    }
    compatibility = {
        "genassym": patch_genassym_for_clang(staged_source),
        "monotonic": patch_monotonic_header(staged_source),
    }
    provenance["staged_source_compatibility"] = compatibility
    _write_json(provenance_path, provenance)
    host_tool_patch = ROOT / "scripts/ci/patch_xnu_host_tools.py"
    compatibility_target = staged_source / "bsd/kern/makekdebugevents.py"
    if compatibility_target.is_file():
        host_tool_command = [sys.executable, str(host_tool_patch), "--xnu-source", str(staged_source)]
        host_tool_result = subprocess.run(host_tool_command, capture_output=True, text=True, check=False)
        compatibility["host_tools"] = {
            "status": "passed" if host_tool_result.returncode == 0 else "failed",
            "script": str(host_tool_patch),
            "script_sha256": sha256_file(host_tool_patch),
            "argv": host_tool_command,
            "exit_code": host_tool_result.returncode,
            "stdout": host_tool_result.stdout,
            "stderr": host_tool_result.stderr,
        }
        provenance["staged_source_compatibility"] = compatibility
        _write_json(provenance_path, provenance)
        if host_tool_result.returncode:
            raise SystemExit("XNU host-tool compatibility patch failed; run preserved")
    else:
        compatibility["host_tools"] = {
            "status": "not-applicable",
            "reason": "bsd/kern/makekdebugevents.py absent from staged source",
        }
        provenance["staged_source_compatibility"] = compatibility
        _write_json(provenance_path, provenance)
    compatibility_diff = run_root / "inputs/staged-source-compatibility.diff"
    diff_result = subprocess.run(
        ["git", "-C", str(staged_source), "diff", "--binary", "HEAD"],
        capture_output=True, check=False,
    )
    if diff_result.returncode:
        raise SystemExit("could not capture staged XNU compatibility diff")
    compatibility_diff.write_bytes(diff_result.stdout)
    provenance["staged_inputs"]["source_tree_after_compatibility_sha256"] = tree_sha256(staged_source)
    provenance["staged_inputs"]["source_compatibility_diff"] = {
        "path": str(compatibility_diff), "sha256": sha256_file(compatibility_diff),
        "bytes": compatibility_diff.stat().st_size,
    }
    provenance["staged_source_compatibility"]["final_tree_sha256"] = \
        provenance["staged_inputs"]["source_tree_after_compatibility_sha256"]
    _write_json(provenance_path, provenance)
    provenance["status"] = "prepared"
    _write_json(provenance_path, provenance)

    developer_dir = Path(str(xcode_info["developer_dir"]))
    toolchain = Path(str(xcode_info["toolchain"]))
    env = build_environment(run_root, developer_dir=developer_dir, fakeroot=fakeroot,
                            overlay=overlay, toolchain=toolchain)
    provenance["build_environment"] = env
    _write_json(provenance_path, provenance)
    libpthread_archive = None
    for target in ("installhdrs", "build"):
        if target == "build" and args.libpthread_source is not None:
            libpthread_archive = build_libpthread_component(
                args, run_root=run_root, staged_source=staged_source, fakeroot=fakeroot,
                overlay=overlay, developer_dir=developer_dir, env=env, provenance=provenance)
            _write_json(provenance_path, provenance)
        command = make_step_command(
            target, run_root=run_root, source=staged_source, fakeroot=fakeroot,
            overlay=overlay, make=developer_dir / "usr/bin/make",
            host_sdkroot=Path(str(xcode_info["macosx_sdk"])), toolchain=toolchain,
            memory_bytes=int(xcode_info["memory_bytes"]),
            physical_cpu_count=int(xcode_info["physical_cpu_count"]),
            logical_cpu_count=int(xcode_info["logical_cpu_count"]),
            jobs=args.jobs, host_os_version=str(xcode_info["host_os_version"]),
            y35a_a53=args.y35a_a53, y35a_low_vector=args.y35a_low_vector,
            phase_a_amfi=args.phase_a_amfi,
            y35a_storage_fallback=args.y35a_storage_fallback,
            native_minicrypto=args.native_minicrypto,
            native_hfs=args.native_hfs,
            native_miniamfi=args.native_miniamfi,
            native_trust_cache=args.native_trust_cache,
            y35a_m7_dispatch_v1=args.y35a_m7_dispatch_v1,
            y35a_goal5_ro=args.y35a_goal5_ro,
            earlylog_default_on=args.earlylog_default_on,
            driver_archives=staged_driver_archives,
            input_driver_archives=staged_input_archives,
            display_driver_archives=staged_display_archives,
            keystore_driver_archives=staged_keystore_archives,
            audio_driver_archives=staged_audio_archives,
            battery_driver_archives=staged_battery_archives,
            gpu_driver_archives=staged_gpu_archives,
            camera_driver_archives=staged_camera_archives,
            wifi_driver_archives=staged_wifi_archives,
            aux_lib_archive=staged_aux_lib_archive,
            libpthread_archive=libpthread_archive if target == "build" else None,
        )
        _run_logged(target, command, cwd=staged_source, env=env,
                    log_path=run_root / f"logs/{target}.log", provenance=provenance)

    kernel = run_root / "obj/DEVELOPMENT_ARM64_T7001/mach.development.t7001.unstripped"
    artifact = {"path": str(kernel), "bytes": kernel.stat().st_size,
                "sha256": sha256_file(kernel)}
    provenance["kernel_artifact"] = artifact
    _write_json(run_root / "kernel-artifact.json", artifact)
    _write_json(provenance_path, provenance)
    artifact.update(inspect_macho(kernel))
    _write_json(run_root / "kernel-artifact.json", artifact)
    _write_json(provenance_path, provenance)
    if driver_manifest is not None:
        provenance["driver_integration"] = audit_driver_kernel(kernel, driver_manifest)
        _write_json(provenance_path, provenance)
    if input_driver_manifest is not None:
        provenance["input_driver_integration"] = audit_input_driver_kernel(
            kernel, input_driver_manifest)
        _write_json(provenance_path, provenance)
    if display_driver_manifest is not None:
        provenance["display_driver_integration"] = audit_display_driver_kernel(
            kernel, display_driver_manifest)
        _write_json(provenance_path, provenance)
    if keystore_driver_manifest is not None:
        provenance["keystore_driver_integration"] = audit_keystore_driver_kernel(
            kernel, keystore_driver_manifest)
        _write_json(provenance_path, provenance)
    if audio_driver_manifest is not None:
        provenance["audio_driver_integration"] = audit_audio_driver_kernel(
            kernel, audio_driver_manifest)
        _write_json(provenance_path, provenance)
    if battery_driver_manifest is not None:
        provenance["battery_driver_integration"] = audit_battery_driver_kernel(
            kernel, battery_driver_manifest)
        _write_json(provenance_path, provenance)
    if gpu_driver_manifest is not None:
        provenance["gpu_driver_integration"] = audit_gpu_driver_kernel(
            kernel, gpu_driver_manifest)
        _write_json(provenance_path, provenance)
    if camera_driver_manifest is not None:
        provenance["camera_driver_integration"] = audit_camera_driver_kernel(
            kernel, camera_driver_manifest)
        _write_json(provenance_path, provenance)
    if wifi_driver_manifest is not None:
        provenance["wifi_driver_integration"] = audit_wifi_driver_kernel(
            kernel, wifi_driver_manifest)
        _write_json(provenance_path, provenance)
    if args.expected_sha256 and artifact["sha256"] != args.expected_sha256.lower():
        raise SystemExit(
            f"kernel SHA-256 {artifact['sha256']} does not match expected {args.expected_sha256}; "
            f"run preserved at {run_root}"
        )
    verifier = args.static_verifier or (ROOT / "scripts/y35a/verify_phase_instrumentation.py")
    command = [sys.executable, str(verifier), "--kernel", str(kernel)]
    if args.static_verifier is not None:
        command.extend([
            "--provenance", str(provenance_path),
            "--driver-manifest", str(run_root / "inputs/storage-driver-bundle/driver-bundle.json"),
            "--staged-source", str(staged_source),
        ])
    provenance["kernel_static_verification"] = {"status": "running"}
    provenance["manifest_verification"] = {"status": "not-requested"}
    _write_json(provenance_path, provenance)
    try:
        _run_logged("kernel-static-verification", command, cwd=ROOT, env=env,
                    log_path=run_root / "logs/kernel-static-verification.log", provenance=provenance)
    except BaseException as error:
        provenance["kernel_static_verification"]["status"] = (
            "interrupted" if isinstance(error, KeyboardInterrupt) else "failed")
        _write_json(provenance_path, provenance)
        raise
    if args.static_verifier is not None:
        verification_log = run_root / "logs/kernel-static-verification.log"
        try:
            verification_report = json.loads(verification_log.read_text())
            if not isinstance(verification_report, dict) or verification_report.get("ok") is not True:
                raise ValueError("static verifier did not emit an ok JSON report")
            if (verification_report.get("kernel_sha256") != artifact.get("sha256")
                    or verification_report.get("kernel_bytes") != artifact.get("bytes")):
                raise ValueError("static verifier report does not bind the linked kernel bytes")
            if args.phase_a_amfi and args.native_miniamfi:
                # Order-39 miniamfi swap form: the chain-final policy answers
                # every pid with the allow-all dyld mask and grants the
                # platform bit to adhoc signatures.
                expected_tc = bool(args.native_trust_cache)
                phase_a_report = verification_report.get("phase_a_amfi")
                required_phase_a_fields = {
                    "kind", "patch_sha256", "policy_name", "allowed_pid", "allowed_request",
                    "output_flags", "other_requests", "vnode_signature_bypass",
                    "trustcache_or_ppl_implementation", "runtime_qualified",
                    "adhoc_platform_binary_grant",
                }
                if (not isinstance(phase_a_report, dict)
                        or not required_phase_a_fields.issubset(phase_a_report)
                        or phase_a_report.get("kind") != "miniamfi-swap-source-bound"
                        or phase_a_report.get("policy_name") != "AMFI"
                        or phase_a_report.get("allowed_pid") != "any"
                        or phase_a_report.get("allowed_request") != [90, 96, 102]
                        or phase_a_report.get("output_flags") != 511
                        or phase_a_report.get("adhoc_platform_binary_grant") is not True
                        or phase_a_report.get("other_requests") != "ENOPOLICY"
                        or phase_a_report.get("vnode_signature_bypass") is not False
                        or phase_a_report.get("trustcache_or_ppl_implementation") is not expected_tc
                        or phase_a_report.get("runtime_qualified") is not False
                        or not isinstance(phase_a_report.get("patch_sha256"), str)
                        or len(phase_a_report["patch_sha256"]) != 64):
                    raise ValueError("Phase-A static verifier report is missing its miniamfi swap contract")
            elif args.phase_a_amfi:
                phase_a_report = verification_report.get("phase_a_amfi")
                required_phase_a_fields = {
                    "kind", "patch_sha256", "policy_name", "allowed_pid", "allowed_request",
                    "output_flags", "other_requests", "vnode_signature_bypass",
                    "trustcache_or_ppl_implementation", "runtime_qualified",
                }
                if (not isinstance(phase_a_report, dict)
                        or not required_phase_a_fields.issubset(phase_a_report)
                        or phase_a_report.get("kind") != "phase-a-hack-source-bound"
                        or phase_a_report.get("policy_name") != "AMFI"
                        or phase_a_report.get("allowed_pid") != 1
                        or phase_a_report.get("allowed_request") != 90
                        or phase_a_report.get("output_flags") != 255
                        or phase_a_report.get("other_requests") != "ENOPOLICY"
                        or phase_a_report.get("vnode_signature_bypass") is not False
                        or phase_a_report.get("trustcache_or_ppl_implementation") is not False
                        or phase_a_report.get("runtime_qualified") is not False
                        or not isinstance(phase_a_report.get("patch_sha256"), str)
                        or len(phase_a_report["patch_sha256"]) != 64):
                    raise ValueError("Phase-A static verifier report is missing its bounded contract")
            verification_report["status"] = "passed"
            provenance["kernel_static_verification"] = verification_report
        except (OSError, ValueError, json.JSONDecodeError) as error:
            provenance["kernel_static_verification"] = {
                "status": "failed",
                "error": f"static verifier report is not valid JSON: {error}",
            }
            _write_json(provenance_path, provenance)
            raise SystemExit(
                f"kernel-static-verification report validation failed: {error}; "
                f"report preserved at {verification_log}"
            ) from error
    else:
        provenance["kernel_static_verification"]["status"] = "passed"
    _write_json(provenance_path, provenance)
    if args.manifest:
        snapshot = run_root / "inputs/readback-manifest.json"
        snapshot.write_bytes(args.manifest.resolve(strict=True).read_bytes())
        binding = {"status": "running", "path": str(snapshot),
                   "manifest_sha256": sha256_file(snapshot),
                   "kernel_sha256": artifact["sha256"]}
        provenance["manifest_verification"] = binding
        _write_json(provenance_path, provenance)
        try:
            manifest_data = json.loads(snapshot.read_text())
            if manifest_data.get("kernel_sha256") != artifact["sha256"]:
                raise SystemExit(
                    "manifest kernel_sha256 does not bind the newly linked kernel; "
                    "generate a new matching probe before paired verification")
            _run_logged("manifest-verification", command + ["--manifest", str(snapshot)],
                        cwd=ROOT, env=env, log_path=run_root / "logs/manifest-verification.log",
                        provenance=provenance)
        except BaseException as error:
            binding["status"] = "interrupted" if isinstance(error, KeyboardInterrupt) else "failed"
            _write_json(provenance_path, provenance)
            raise
        binding["status"] = "passed"
    provenance["kernel_artifact"] = artifact
    provenance["status"] = "complete"
    _write_json(run_root / "kernel-artifact.json", artifact)
    _write_json(provenance_path, provenance)
    print(json.dumps({"ok": True, "run_root": str(run_root), "kernel": artifact}, indent=2))
    return 0


def main(argv: list[str] | None = None) -> int:
    args = parse_args(argv)
    if args.jobs < 1:
        raise SystemExit("--jobs must be a positive integer")
    driver_archives = [Path(path).resolve(strict=True) for path in (args.driver_archive or [])]
    if driver_archives and args.driver_contract is None:
        raise SystemExit("--driver-archive requires --driver-contract")
    if driver_archives and args.driver_manifest is None:
        raise SystemExit("--driver-archive requires --driver-manifest")
    driver_contract = json.loads(args.driver_contract.resolve(strict=True).read_text()) \
        if args.driver_contract else None
    driver_manifest = load_driver_integration(
        driver_archives, args.driver_manifest,
        expected=driver_contract.get("driver_artifact") if driver_contract else None)
    input_driver_archives = [Path(path).resolve(strict=True)
                             for path in (args.input_driver_archive or [])]
    input_driver_manifest = load_input_driver_integration(
        input_driver_archives, args.input_driver_manifest,
        require_phaseb=bool(getattr(args, "require_input_phaseb", False)))
    display_driver_archives = [Path(path).resolve(strict=True)
                               for path in (getattr(args, "display_driver_archive", None) or [])]
    display_driver_manifest = load_display_driver_integration(
        display_driver_archives, getattr(args, "display_driver_manifest", None))
    keystore_driver_archives = [Path(path).resolve(strict=True)
                               for path in (getattr(args, "keystore_driver_archive", None) or [])]
    keystore_driver_manifest = load_keystore_driver_integration(
        keystore_driver_archives, getattr(args, "keystore_driver_manifest", None))
    audio_driver_archives = [Path(path).resolve(strict=True)
                             for path in (getattr(args, "audio_driver_archive", None) or [])]
    audio_driver_manifest = load_audio_driver_integration(
        audio_driver_archives, getattr(args, "audio_driver_manifest", None))
    battery_driver_archives = [Path(path).resolve(strict=True)
                               for path in (getattr(args, "battery_driver_archive", None) or [])]
    battery_driver_manifest = load_battery_driver_integration(
        battery_driver_archives, getattr(args, "battery_driver_manifest", None))
    gpu_driver_archives = [Path(path).resolve(strict=True)
                           for path in (getattr(args, "gpu_driver_archive", None) or [])]
    gpu_driver_manifest = load_gpu_driver_integration(
        gpu_driver_archives, getattr(args, "gpu_driver_manifest", None))
    camera_driver_archives = [Path(path).resolve(strict=True)
                              for path in (getattr(args, "camera_driver_archive", None) or [])]
    camera_driver_manifest = load_camera_driver_integration(
        camera_driver_archives, getattr(args, "camera_driver_manifest", None))
    wifi_driver_archives = [Path(path).resolve(strict=True)
                            for path in (getattr(args, "wifi_driver_archive", None) or [])]
    wifi_driver_manifest = load_wifi_driver_integration(
        wifi_driver_archives, getattr(args, "wifi_driver_manifest", None))
    aux_lib_archive = (Path(args.aux_lib_archive).resolve(strict=True)
                       if getattr(args, "aux_lib_archive", None) else None)
    if aux_lib_archive is not None and getattr(args, "aux_lib_sha256", None):
        actual_aux_lib_sha = sha256_file(aux_lib_archive)
        if actual_aux_lib_sha != args.aux_lib_sha256:
            raise SystemExit("aux-lib archive SHA-256 does not match --aux-lib-sha256")
    static_verifier = args.static_verifier.resolve(strict=True) if args.static_verifier else None
    if args.phase_a_amfi and static_verifier is None:
        raise SystemExit("Phase-A AMFI native builds require their candidate-specific static verifier")
    if static_verifier is not None:
        actual_verifier_sha = sha256_file(static_verifier)
        if not args.static_verifier_sha256 or actual_verifier_sha != args.static_verifier_sha256:
            raise SystemExit("candidate static verifier SHA-256 does not match native manifest")
    elif driver_contract is not None:
        raise SystemExit("R208 native build requires its candidate-specific static verifier")
    source = args.source.resolve(strict=True)
    source_identity = validate_source_tree(source)
    source_diff = args.source_diff.resolve(strict=True) if args.source_diff else None
    source_provenance = args.source_provenance.resolve(strict=True)
    fakeroot_input = args.fakeroot.resolve(strict=True)
    overlay_input = args.sdk_overlay.resolve(strict=True)
    wrapper_input = args.xcrun_wrapper.resolve(strict=True)
    _validate_build_inputs(fakeroot_input, overlay_input, wrapper_input)
    if args.developer_dir is not None:
        developer_dir = args.developer_dir.expanduser().resolve(strict=True)
    else:
        xcode_select = Path(_capture(["/usr/bin/xcode-select", "-p"]))
        developer_dir = xcode_select.resolve(strict=True)
    xcode_info = _xcode_inputs(developer_dir)
    patch_paths = [path for path in (source_diff, *[Path(path).resolve(strict=True) for path in args.patch])
                   if path is not None]
    assets = {
        "source": {**source_identity, "path": str(source), "tree_sha256": tree_sha256(source)},
        "source_diff": [{"path": str(path), "sha256": sha256_file(path)} for path in patch_paths],
        "source_provenance": {"path": str(source_provenance), "sha256": sha256_file(source_provenance)},
        "fakeroot": {"path": str(fakeroot_input), "tree_sha256": tree_sha256(fakeroot_input)},
        "sdk_overlay": {"path": str(overlay_input), "tree_sha256": tree_sha256(overlay_input)},
        "xcrun_wrapper": {"path": str(wrapper_input), "sha256": sha256_file(wrapper_input)},
        "toolchain": xcode_info,
        "driver_archives": [{"path": str(path), "sha256": sha256_file(path)}
                            for path in driver_archives],
        "driver_manifest": ({"path": str(args.driver_manifest.resolve(strict=True)),
                             "sha256": sha256_file(args.driver_manifest.resolve(strict=True))}
                            if args.driver_manifest else None),
        "input_driver_archives": [{"path": str(path), "sha256": sha256_file(path)}
                                  for path in input_driver_archives],
        "input_driver_manifest": (
            {"path": str(args.input_driver_manifest.resolve(strict=True)),
             "sha256": sha256_file(args.input_driver_manifest.resolve(strict=True))}
            if args.input_driver_manifest else None),
        **({"display_driver_archives": [{"path": str(path), "sha256": sha256_file(path)}
                                        for path in display_driver_archives],
            "display_driver_manifest": {
                "path": str(args.display_driver_manifest.resolve(strict=True)),
                "sha256": sha256_file(args.display_driver_manifest.resolve(strict=True))}}
           if display_driver_manifest is not None else {}),
        **({"keystore_driver_archives": [{"path": str(path), "sha256": sha256_file(path)}
                                        for path in keystore_driver_archives],
            "keystore_driver_manifest": {
                "path": str(args.keystore_driver_manifest.resolve(strict=True)),
                "sha256": sha256_file(args.keystore_driver_manifest.resolve(strict=True))}}
           if keystore_driver_manifest is not None else {}),
        **({"audio_driver_archives": [{"path": str(path), "sha256": sha256_file(path)}
                                       for path in audio_driver_archives],
            "audio_driver_manifest": {
                "path": str(args.audio_driver_manifest.resolve(strict=True)),
                "sha256": sha256_file(args.audio_driver_manifest.resolve(strict=True))}}
           if audio_driver_manifest is not None else {}),
        **({"battery_driver_archives": [{"path": str(path), "sha256": sha256_file(path)}
                                         for path in battery_driver_archives],
            "battery_driver_manifest": {
                "path": str(args.battery_driver_manifest.resolve(strict=True)),
                "sha256": sha256_file(args.battery_driver_manifest.resolve(strict=True))}}
           if battery_driver_manifest is not None else {}),
        **({"gpu_driver_archives": [{"path": str(path), "sha256": sha256_file(path)}
                                     for path in gpu_driver_archives],
            "gpu_driver_manifest": {
                "path": str(args.gpu_driver_manifest.resolve(strict=True)),
                "sha256": sha256_file(args.gpu_driver_manifest.resolve(strict=True))}}
           if gpu_driver_manifest is not None else {}),
        **({"camera_driver_archives": [{"path": str(path), "sha256": sha256_file(path)}
                                        for path in camera_driver_archives],
            "camera_driver_manifest": {
                "path": str(args.camera_driver_manifest.resolve(strict=True)),
                "sha256": sha256_file(args.camera_driver_manifest.resolve(strict=True))}}
           if camera_driver_manifest is not None else {}),
        **({"wifi_driver_archives": [{"path": str(path), "sha256": sha256_file(path)}
                                     for path in wifi_driver_archives],
            "wifi_driver_manifest": {
                "path": str(args.wifi_driver_manifest.resolve(strict=True)),
                "sha256": sha256_file(args.wifi_driver_manifest.resolve(strict=True))}}
           if wifi_driver_manifest is not None else {}),
        "aux_lib_archive": ({"path": str(aux_lib_archive), "sha256": sha256_file(aux_lib_archive)}
                            if aux_lib_archive is not None else None),
        "driver_contract": ({"path": str(args.driver_contract.resolve(strict=True)),
                             "sha256": sha256_file(args.driver_contract.resolve(strict=True))}
                            if args.driver_contract else None),
        "static_verifier": ({"path": str(static_verifier),
                             "sha256": sha256_file(static_verifier)}
                            if static_verifier else None),
    }
    if args.plan_only:
        plan_root = Path("/tmp/<new-xnu4903-native-run>")
        planned = [make_step_command(
            target, run_root=plan_root, source=plan_root / "src",
            fakeroot=plan_root / "fakeroot", overlay=plan_root / "sdk-overlay",
            make=developer_dir / "usr/bin/make",
            host_sdkroot=Path(str(xcode_info["macosx_sdk"])),
            toolchain=Path(str(xcode_info["toolchain"])),
            memory_bytes=int(xcode_info["memory_bytes"]),
            physical_cpu_count=int(xcode_info["physical_cpu_count"]),
            logical_cpu_count=int(xcode_info["logical_cpu_count"]),
            jobs=args.jobs, host_os_version=str(xcode_info["host_os_version"]),
            y35a_a53=args.y35a_a53, y35a_low_vector=args.y35a_low_vector,
            phase_a_amfi=args.phase_a_amfi,
            y35a_storage_fallback=args.y35a_storage_fallback,
            native_minicrypto=args.native_minicrypto,
            native_hfs=args.native_hfs,
            native_miniamfi=args.native_miniamfi,
            native_trust_cache=args.native_trust_cache,
            y35a_m7_dispatch_v1=args.y35a_m7_dispatch_v1,
            y35a_goal5_ro=args.y35a_goal5_ro,
            earlylog_default_on=args.earlylog_default_on,
            driver_archives=[Path(path) for path in args.driver_archive],
            input_driver_archives=[Path(path) for path in args.input_driver_archive],
            display_driver_archives=list(display_driver_archives),
            keystore_driver_archives=list(keystore_driver_archives),
            audio_driver_archives=list(audio_driver_archives),
            battery_driver_archives=list(battery_driver_archives),
            gpu_driver_archives=list(gpu_driver_archives),
            camera_driver_archives=list(camera_driver_archives),
            wifi_driver_archives=list(wifi_driver_archives),
            aux_lib_archive=aux_lib_archive,
            libpthread_archive=(plan_root / "libpthread/libpthread_kernel_330.a"
                                if args.libpthread_source and target == "build" else None),
        ) for target in ("installhdrs", "build")]
        print(json.dumps({"ok": True, "plan_only": True, "inputs": assets,
                          "build_profile": {
                              "y35a_a53": args.y35a_a53,
                              "y35a_low_vector": args.y35a_low_vector,
                              "phase_a_amfi": args.phase_a_amfi,
                              "y35a_storage_fallback": args.y35a_storage_fallback,
                              "native_minicrypto": args.native_minicrypto,
                              "native_hfs": args.native_hfs,
                              "native_miniamfi": args.native_miniamfi,
                              **({"native_trust_cache": True} if args.native_trust_cache else {}),
                              "other_cflags": ["-DXNU_NATIVE_EARLY_FAULT=1", "-DOS_FIREHOSE_SPI=1"]
                              + (["-DXNU_NATIVE_SDCC=1", "-DXNU_NATIVE_SDCARD=1"]
                                 if driver_archives else [])
                              + (["-DXNU_NATIVE_TOUCH=1"] if input_driver_archives else [])
                              + (["-DXNU_NATIVE_DISPLAY=1"] if display_driver_archives else [])
                              + (["-DXNU_NATIVE_KEYSTORE=1"] if keystore_driver_archives else [])
                              + (["-DXNU_NATIVE_AUDIO=1"] if audio_driver_archives else [])
                              + (["-DXNU_NATIVE_BATTERY=1"] if battery_driver_archives else [])
                              + (["-DXNU_NATIVE_GPU_A306=1"] if gpu_driver_archives else [])
                              + (["-DXNU_NATIVE_CAMERA=1"] if camera_driver_archives else [])
                              + (["-DXNU_NATIVE_WCNSS_WIFI=1"] if wifi_driver_archives else [])
                              + (["-DXNU_NATIVE_Y35A_AUX=1"] if aux_lib_archive else [])
                              + (["-DXNU_Y35A_A53=1"] if args.y35a_a53 else [])
                              + (["-DXNU_Y35A_LOW_VECTOR=1"] if args.y35a_low_vector else [])
                              + (["-DXNU_Y35A_PHASE_A_AMFI=1"] if args.phase_a_amfi else [])
                              + (["-DXNU_Y35A_STORAGE_FALLBACK=1"] if args.y35a_storage_fallback else [])
                              + (["-DXNU_NATIVE_MINICRYPTO=1"] if args.native_minicrypto else [])
                              + (["-DXNU_NATIVE_HFS=1"] if args.native_hfs else [])
                              + (["-DXNU_NATIVE_MINIAMFI=1"] if args.native_miniamfi else [])
                              + (["-DXNU_NATIVE_TRUST_CACHE=1"] if args.native_trust_cache else [])
                              + ([Y35A_M7_DISPATCH_FLAG] if args.y35a_m7_dispatch_v1 else [])
                              + ([Y35A_GOAL5_RO_FLAG] if args.y35a_goal5_ro else [])
                              + ([Y35A_EARLYLOG_DEFAULT_ON_V144_FLAG] if args.earlylog_default_on == 1 else [])
                              + (["-DXNU_Y35A_LIBPTHREAD=1"] if args.libpthread_source else []),
                              **({"native_libpthread": True} if args.libpthread_source else {}),
                          }, "commands": planned}, indent=2))
        return 0

    xcode_paths = [
        Path(str(xcode_info[key]))
        for key in ("iphoneos_sdk", "macosx_sdk", "toolchain")
    ]
    xcode_paths.extend((
        Path(str(xcode_info["developer_dir"])) / "usr/bin/make",
        Path(str(xcode_info["developer_dir"])) / "usr/bin/xcodebuild",
    ))
    input_paths = [
        *referenced_tree_paths([overlay_input]), source, source_provenance,
        fakeroot_input, wrapper_input, *patch_paths, *xcode_paths, *driver_archives,
        *input_driver_archives, *display_driver_archives, *keystore_driver_archives,
        *audio_driver_archives, *battery_driver_archives,
        *gpu_driver_archives, *camera_driver_archives, *wifi_driver_archives,
        *([aux_lib_archive] if aux_lib_archive else []),
    ]
    if display_driver_manifest is not None:
        input_paths.append(args.display_driver_manifest.resolve(strict=True))
    if keystore_driver_manifest is not None:
        input_paths.append(args.keystore_driver_manifest.resolve(strict=True))
    if audio_driver_manifest is not None:
        input_paths.append(args.audio_driver_manifest.resolve(strict=True))
    if battery_driver_manifest is not None:
        input_paths.append(args.battery_driver_manifest.resolve(strict=True))
    if gpu_driver_manifest is not None:
        input_paths.append(args.gpu_driver_manifest.resolve(strict=True))
    if camera_driver_manifest is not None:
        input_paths.append(args.camera_driver_manifest.resolve(strict=True))
    if wifi_driver_manifest is not None:
        input_paths.append(args.wifi_driver_manifest.resolve(strict=True))
    if args.input_driver_manifest:
        input_paths.append(args.input_driver_manifest.resolve(strict=True))
    if args.libpthread_source:
        input_paths.append(args.libpthread_source.resolve(strict=True))
    if args.driver_manifest:
        input_paths.append(args.driver_manifest.resolve(strict=True))
    if args.driver_contract:
        input_paths.append(args.driver_contract.resolve(strict=True))
    if static_verifier is not None:
        input_paths.append(static_verifier)
    run_root = allocate_isolated_run_root(
        explicit=args.run_root, parent=args.run_parent, input_paths=input_paths,
    )
    provenance: dict[str, object] = {
        "schema": 1, "status": "preparing", "run_root": str(run_root),
        "source_identity": source_identity, "inputs": assets, "steps": [],
        "build_profile": {
            "y35a_a53": args.y35a_a53,
            "y35a_low_vector": args.y35a_low_vector,
            "phase_a_amfi": args.phase_a_amfi,
            "y35a_storage_fallback": args.y35a_storage_fallback,
            "native_minicrypto": args.native_minicrypto,
            "native_hfs": args.native_hfs,
            "native_miniamfi": args.native_miniamfi,
            **({"native_trust_cache": True} if args.native_trust_cache else {}),
            "other_cflags": ["-DXNU_NATIVE_EARLY_FAULT=1", "-DOS_FIREHOSE_SPI=1"]
            + (["-DXNU_NATIVE_SDCC=1", "-DXNU_NATIVE_SDCARD=1"]
               if driver_archives else [])
            + (["-DXNU_NATIVE_TOUCH=1"] if input_driver_archives else [])
                              + (["-DXNU_NATIVE_DISPLAY=1"] if display_driver_archives else [])
                              + (["-DXNU_NATIVE_KEYSTORE=1"] if keystore_driver_archives else [])
                              + (["-DXNU_NATIVE_AUDIO=1"] if audio_driver_archives else [])
                              + (["-DXNU_NATIVE_BATTERY=1"] if battery_driver_archives else [])
                              + (["-DXNU_NATIVE_GPU_A306=1"] if gpu_driver_archives else [])
                              + (["-DXNU_NATIVE_CAMERA=1"] if camera_driver_archives else [])
                              + (["-DXNU_NATIVE_WCNSS_WIFI=1"] if wifi_driver_archives else [])
                              + (["-DXNU_NATIVE_Y35A_AUX=1"] if aux_lib_archive else [])
            + (["-DXNU_Y35A_A53=1"] if args.y35a_a53 else [])
            + (["-DXNU_Y35A_LOW_VECTOR=1"] if args.y35a_low_vector else [])
            + (["-DXNU_Y35A_PHASE_A_AMFI=1"] if args.phase_a_amfi else [])
            + (["-DXNU_Y35A_STORAGE_FALLBACK=1"] if args.y35a_storage_fallback else [])
            + (["-DXNU_NATIVE_MINICRYPTO=1"] if args.native_minicrypto else [])
            + (["-DXNU_NATIVE_HFS=1"] if args.native_hfs else [])
            + (["-DXNU_NATIVE_MINIAMFI=1"] if args.native_miniamfi else [])
            + (["-DXNU_NATIVE_TRUST_CACHE=1"] if args.native_trust_cache else [])
            + ([Y35A_M7_DISPATCH_FLAG] if args.y35a_m7_dispatch_v1 else [])
            + ([Y35A_GOAL5_RO_FLAG] if args.y35a_goal5_ro else [])
            + ([Y35A_EARLYLOG_DEFAULT_ON_V144_FLAG] if args.earlylog_default_on == 1 else [])
            + (["-DXNU_Y35A_LIBPTHREAD=1"] if args.libpthread_source else []),
            **({"native_libpthread": True} if args.libpthread_source else {}),
        },
        "warning": "Diagnostic-patched XNU input; not a vanilla or production release build.",
    }
    provenance_path = run_root / "build-provenance.json"
    _write_json(provenance_path, provenance)
    return run_recorded(
        provenance_path, provenance,
        lambda: _execute_run(
            args, run_root=run_root, provenance=provenance, provenance_path=provenance_path,
            source=source, source_provenance=source_provenance,
            fakeroot_input=fakeroot_input, overlay_input=overlay_input,
            wrapper_input=wrapper_input, patch_paths=patch_paths,
            xcode_info=xcode_info, assets=assets,
            driver_archives=driver_archives, driver_manifest=driver_manifest,
            input_driver_archives=input_driver_archives,
            input_driver_manifest=input_driver_manifest,
            display_driver_archives=display_driver_archives,
            display_driver_manifest=display_driver_manifest,
            keystore_driver_archives=keystore_driver_archives,
            keystore_driver_manifest=keystore_driver_manifest,
            audio_driver_archives=audio_driver_archives,
            audio_driver_manifest=audio_driver_manifest,
            battery_driver_archives=battery_driver_archives,
            battery_driver_manifest=battery_driver_manifest,
            gpu_driver_archives=gpu_driver_archives,
            gpu_driver_manifest=gpu_driver_manifest,
            camera_driver_archives=camera_driver_archives,
            camera_driver_manifest=camera_driver_manifest,
            wifi_driver_archives=wifi_driver_archives,
            wifi_driver_manifest=wifi_driver_manifest,
            aux_lib_archive=aux_lib_archive,
        ),
    )


if __name__ == "__main__":
    raise SystemExit(main())
