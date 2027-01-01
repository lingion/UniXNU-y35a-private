"""Contract tests for the v141 QcomWcnssWifi channel (WifiBundle + 0014 personality)."""
from __future__ import annotations

import hashlib
import importlib.util
import json
from pathlib import Path
import re
import shutil
import subprocess
import sys

import pytest
import yaml

ROOT = Path(__file__).resolve().parents[1]
DRV = ROOT / "drivers/QcomWcnssWifi"
DRV_H = DRV / "QcomWcnssRoDevice.h"
DRV_CPP = DRV / "QcomWcnssRoDevice.cpp"
PATCH_0011 = ROOT / "patches/arm-driver-4903/0011-qcom-audio-personality.patch"
PATCH_0012 = ROOT / "patches/xnu/0012-qcom-battery-personality.patch"
PATCH_0013 = ROOT / "patches/xnu/0013-qcom-gpu-a306-personality.patch"
PATCH_0015 = ROOT / "patches/xnu/0015-qcom-camera-personality.patch"
PATCH_0014 = ROOT / "patches/xnu/0014-qcom-wcnss-wifi-personality.patch"
BUNDLE_SCRIPT = ROOT / "scripts/ci/compile_r208_wifi_bundle.py"
WF_PATH = ROOT / ".github/workflows/r208-wifi-ro-validation.yml"
BUILDER_PATH = ROOT / "scripts/build-xnu-4903-native.py"
RUN_NATIVE_PATH = ROOT / "scripts/ci/run_native_build.py"
ARM_DRIVER_PATH = ROOT / "scripts/y35a/build_arm_driver_4903.py"
VALIDATOR_PATH = ROOT / "scripts/ci/validate_r208_wifi_ro.py"
NATIVE_WF_PATH = ROOT / ".github/workflows/unixnu-native-build.yml"

WIFI_FILES = [
    "QcomWcnssRoDevice.cpp",
    "QcomWcnssRoDevice.h",
    "QcomWcnssRoCore.h",
    "y35a_wcnss_fw_manifest_ro_v1.h",
    "y35a_wcnss_nv_parser_ro_v1.h",
    "y35a_wcnss_smd_dxe_core_v1.h",
    "y35a_wcnss_ieee80211_sta_core_v1.h",
    "y35a_cmdline_bitmap_v1.h",
]
# Call patterns, not bare substrings: the driver has a field named mmio_writes
# (a counter, never a write helper), so mirror the validator's regex exactly.
FORBIDDEN_CALLS = (
    r"\b(?:write32|writel|mmio_write|i2c_write|malloc|calloc|realloc|mmap|ml_io_map)\s*\(",
    r"\b(?:asm|__asm__)\s*\(",
)


def _load(name: str, path: Path):
    spec = importlib.util.spec_from_file_location(name, path)
    module = importlib.util.module_from_spec(spec)
    assert spec.loader is not None
    spec.loader.exec_module(module)
    return module


def _sha256(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def _strip_comments(text: str) -> str:
    text = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
    return re.sub(r"//[^\n]*", "", text)


BUNDLE = _load("compile_r208_wifi_bundle", BUNDLE_SCRIPT)
BUILDER = _load("build_xnu_4903_native_wifi", BUILDER_PATH)
RUN_NATIVE = _load("run_native_build_wifi", RUN_NATIVE_PATH)
ARM_DRIVER = _load("build_arm_driver_4903_wifi", ARM_DRIVER_PATH)


def test_wifi_source_closure_and_xnu_4903_compat():
    r = subprocess.run(
        [sys.executable, str(BUNDLE_SCRIPT), "check", "--repo-root", str(ROOT)],
        capture_output=True, text=True, check=False,
    )
    assert r.returncode == 0, r.stderr
    entries = json.loads(r.stdout)
    assert len(entries) == len(WIFI_FILES) + 1
    cpp = DRV_CPP.read_text()
    assert 'const char kBootArg[] = "y35a_wifi_ro";' in (DRV / "QcomWcnssRoCore.h").read_text()
    assert "OSDynamicCast<" not in cpp
    assert "OSString::withCStringLen" not in cpp
    assert "class QcomWcnssRoDevice : public IOService" in DRV_H.read_text()
    assert "native_qcom_wcnss_ro_stats" in DRV_CPP.read_text()
    assert "_native_qcom_wcnss_ro_stats" in BUNDLE.REQUIRED_SYMBOLS
    assert BUNDLE.ROLE == "wcnss-wifi-ro"
    assert BUNDLE.BOOT_ARG_GATE == "y35a_wifi_ro=1"
    assert BUNDLE.SCHEMA == "r208-wifi-bundle-v1"
    assert BUNDLE.ARCHIVE_NAME == "libQcomWcnssWifi.a"
    assert BUNDLE.BUNDLE_DIR == "WifiBundle"


def test_wifi_zero_mmio_write_and_allowlist():
    for name in WIFI_FILES:
        code = _strip_comments((DRV / name).read_text())
        for pattern in FORBIDDEN_CALLS:
            assert re.search(pattern, code) is None, f"forbidden call in {name}: {pattern}"
        assert re.search(r"\bvolatile\b", code) is None, name
    for sym in ("___stack_chk_fail", "___stack_chk_guard", "_IOLock",
                "_lck_mtx_lock", "_lck_mtx_unlock", "_PE_parse_boot_argn"):
        assert sym in BUNDLE.ALLOWED_UNDEFINED_PREFIXES


def test_wifi_personality_0014_chains_after_0015(tmp_path):
    patch_text = PATCH_0014.read_text()
    added = "\n".join(line for line in patch_text.splitlines() if line.startswith("+"))
    assert "#if defined(XNU_NATIVE_WCNSS_WIFI) && XNU_NATIVE_WCNSS_WIFI" in added
    assert "'IOClass'         = QcomWcnssRoDevice;" in added
    assert "'IOMatchCategory' = QcomWcnssRoDevice;" in added
    assert "IOPanicPlatformLegacy" not in patch_text.split("--- a/iokit/KernelConfigTables.cpp", 1)[1]

    if shutil.which("git") is None:
        pytest.skip("git not installed")
    (tmp_path / "iokit").mkdir()
    target = tmp_path / "iokit/KernelConfigTables.cpp"
    fixture = (
        "".join(f"// pad line {i}\n" for i in range(1, 121))
        + '    "   {"\n'
        + '    "     \'IOClass\'         = IOPlatformExpertDevice;"\n'
        + '    "     \'IOProviderClass\' = IOResources;"\n'
        + '    "     \'IOMatchCategory\' = IOPlatformExpertDevice;"\n'
        + '    "     \'IOProbeScore\'    = 1000:32;"\n'
        + '    "   },"\n'
        + "#endif\n"
        + '    "   {"\n'
        + '    "     \'IOClass\'         = IOPanicPlatform;"\n'
        + '    "     \'IOProviderClass\' = IOPlatformExpertDevice;"\n'
        + "".join(f"// tail line {i}\n" for i in range(1, 6))
    )
    target.write_text(fixture)
    for patch in (PATCH_0011, PATCH_0012, PATCH_0013):
        res = subprocess.run(["git", "apply", str(patch)], cwd=tmp_path,
                             capture_output=True, text=True)
        assert res.returncode == 0, f"{patch.name}: {res.stderr}"
    # Negative control: 0014 cannot apply before 0015 (it is anchored on the camera block).
    early = subprocess.run(["git", "apply", "--check", str(PATCH_0014)], cwd=tmp_path,
                           capture_output=True, text=True)
    assert early.returncode != 0
    assert subprocess.run(["git", "apply", str(PATCH_0015)], cwd=tmp_path,
                          capture_output=True, text=True).returncode == 0
    assert subprocess.run(["git", "apply", str(PATCH_0014)], cwd=tmp_path,
                          capture_output=True, text=True).returncode == 0
    text = target.read_text()
    assert text.index("KimitkCameraRoDevice") < text.index("QcomWcnssRoDevice") < text.index("IOPanicPlatform")


def test_wifi_bundle_verify_and_consumer_tamper_rejection(tmp_path):
    arch = tmp_path / "libQcomWcnssWifi.a"
    arch.write_bytes(b"!<arch>\nfake-wifi-archive-payload")
    sources = BUNDLE.source_closure(ROOT)
    manifest = BUNDLE.build_manifest(
        arch, sources, symbols={"_native_qcom_wcnss_ro_stats"},
        producer={"mode": "package"}, repo=ROOT,
    )
    mf = tmp_path / "driver-bundle.json"
    mf.write_text(json.dumps(manifest, indent=2) + "\n")
    res = BUNDLE.verify_bundle(mf, arch, repo=ROOT)
    assert res["ok"] is True
    assert manifest["integration"]["boot_arg_gate"] == "y35a_wifi_ro=1"
    assert manifest["integration"]["zero_mmio_write"] is True
    assert manifest["integration"]["role"] == "wcnss-wifi-ro"

    bad = dict(manifest)
    bad["integration"] = dict(manifest["integration"], zero_mmio_write=False)
    bad_mf = tmp_path / "bad.json"
    bad_mf.write_text(json.dumps(bad) + "\n")
    with pytest.raises(SystemExit):
        BUNDLE.verify_bundle(bad_mf, arch, repo=ROOT)

    gate = dict(manifest)
    gate["integration"] = dict(manifest["integration"], boot_arg_gate="y35a_cam_ro=1")
    gate_mf = tmp_path / "gate.json"
    gate_mf.write_text(json.dumps(gate) + "\n")
    with pytest.raises(SystemExit):
        BUNDLE.verify_bundle(gate_mf, arch, repo=ROOT)

    monkey = pytest.MonkeyPatch()
    monkey.setattr(BUILDER, "wifi_archive_defined_symbols", lambda p: {"_native_qcom_wcnss_ro_stats"})
    try:
        accepted = BUILDER.validate_wifi_driver_manifest(mf, [arch])
        assert accepted["schema"] == "r208-wifi-bundle-v1"
        assert accepted["archive"]["sha256"] == _sha256(arch)
        assert accepted["effective_required_symbols"] == ["_native_qcom_wcnss_ro_stats"]
        with pytest.raises(SystemExit):
            BUILDER.validate_wifi_driver_manifest(bad_mf, [arch])
        with pytest.raises(SystemExit):
            BUILDER.validate_wifi_driver_manifest(gate_mf, [arch])
    finally:
        monkey.undo()


def test_wifi_workflow_contract():
    doc = yaml.safe_load(WF_PATH.read_text())
    assert doc["name"] == "R208 WiFi read-only IOService validation"
    assert set(doc["jobs"]) == {"contracts", "kext-object", "wifi-bundle"}
    assert doc["jobs"]["kext-object"]["needs"] == "contracts"
    assert doc["jobs"]["wifi-bundle"]["needs"] == "contracts"
    raw = WF_PATH.read_text()
    assert "macos-15-intel" in raw
    assert "validate_wifi_driver_manifest" in raw
    assert "_native_qcom_wcnss_ro_stats" in raw
    assert "compile_r208_wifi_bundle.py compile" in raw
    assert "compile_r208_wifi_bundle.py verify" in raw
    assert "r208-wifi-bundle-${{ github.run_id }}" in raw


def test_wifi_native_build_wiring():
    wf = yaml.safe_load(NATIVE_WF_PATH.read_text())
    steps = wf["jobs"]["native-build"]["steps"]
    names = [s.get("name") for s in steps]
    i_gpu = names.index("Download hash-bound GpuA306Bundle when manifest declares it")
    i_cam = names.index("Download hash-bound CameraBundle when manifest declares it")
    i_wifi = names.index("Download hash-bound WifiBundle when manifest declares it")
    assert i_gpu < i_cam < i_wifi
    assert ARM_DRIVER.component_personality_patch("QcomWcnssWifi") == PATCH_0014
    assert ARM_DRIVER.component_defines("QcomWcnssWifi") == ["-DXNU_NATIVE_WCNSS_WIFI=1"]
    assert ARM_DRIVER.component_entry_source("QcomWcnssWifi") == "QcomWcnssRoDevice.cpp"
    assert ARM_DRIVER.component_integration("QcomWcnssWifi")["role"] == "wcnss-wifi-ro"
    assert ARM_DRIVER.component_support_sources("QcomWcnssWifi") == []
    assert ARM_DRIVER.component_patches("QcomWcnssWifi") == []


def test_wifi_make_step_command_force_load_order(tmp_path):
    run_root = tmp_path / "run"
    run_root.mkdir()
    archives = {}
    for name in ("libQcomSdcard.a", "libQcomInput.a", "libQcomDisplay.a", "libQcomKeystore.a",
                 "libQcomAudio.a", "libQcomBattery.a", "libQcomGpuA306.a", "libQcomCamera.a",
                 "libQcomWcnssWifi.a"):
        p = tmp_path / name
        p.write_bytes(b"!<arch>\n")
        archives[name] = p
    command = BUILDER.make_step_command(
        "build", run_root=run_root, source=tmp_path / "src", fakeroot=tmp_path / "fakeroot",
        overlay=tmp_path / "overlay", make=Path("/usr/bin/make"),
        host_sdkroot=tmp_path / "sdk", toolchain=tmp_path / "toolchain",
        memory_bytes=1024, physical_cpu_count=1, logical_cpu_count=1, jobs=1,
        host_os_version="fixture",
        driver_archives=[archives["libQcomSdcard.a"]],
        input_driver_archives=[archives["libQcomInput.a"]],
        display_driver_archives=[archives["libQcomDisplay.a"]],
        keystore_driver_archives=[archives["libQcomKeystore.a"]],
        audio_driver_archives=[archives["libQcomAudio.a"]],
        battery_driver_archives=[archives["libQcomBattery.a"]],
        gpu_driver_archives=[archives["libQcomGpuA306.a"]],
        camera_driver_archives=[archives["libQcomCamera.a"]],
        wifi_driver_archives=[archives["libQcomWcnssWifi.a"]],
    )
    libs = next(v for v in command if v.startswith("LD_KERNEL_LIBS="))
    order = [name for name in ("libQcomSdcard.a", "libQcomInput.a", "libQcomDisplay.a",
                               "libQcomKeystore.a", "libQcomAudio.a", "libQcomBattery.a",
                               "libQcomGpuA306.a", "libQcomCamera.a", "libQcomWcnssWifi.a")
             if name in libs]
    assert order == ["libQcomSdcard.a", "libQcomInput.a", "libQcomDisplay.a", "libQcomKeystore.a",
                     "libQcomAudio.a", "libQcomBattery.a", "libQcomGpuA306.a", "libQcomCamera.a",
                     "libQcomWcnssWifi.a"]
    assert libs.index("libQcomCamera.a") < libs.index("libQcomWcnssWifi.a")
    flags = next(v for v in command if v.startswith("OTHER_CFLAGS="))
    assert "-DXNU_NATIVE_WCNSS_WIFI=1" in flags


def test_wifi_validator_source_contract():
    validator = _load("validate_r208_wifi_ro", VALIDATOR_PATH)
    records = validator.source_contract(ROOT)
    assert len(records) == 8
    assert {r["path"] for r in records} == {f"drivers/QcomWcnssWifi/{n}" for n in WIFI_FILES}


@pytest.mark.parametrize("std", ["c++11", "c++14", "c++17"])
def test_wifi_host_suite_asan_ubsan(std, tmp_path):
    cxx = shutil.which("clang++")
    if cxx is None:
        pytest.skip("clang++ not available")
    out = tmp_path / f"wifi_host_{std}"
    build = subprocess.run(
        [cxx, f"-std={std}", "-Wall", "-Wextra", "-Werror",
         "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
         f"-I{DRV}",
         str(DRV / "test_qcom_wcnss_ro_host.cpp"),
         "-o", str(out)],
        capture_output=True, text=True, check=False,
    )
    assert build.returncode == 0, build.stderr
    run = subprocess.run([str(out)], capture_output=True, text=True, check=False, timeout=120)
    assert run.returncode == 0, run.stdout + run.stderr
    assert "0 failures" in run.stdout
