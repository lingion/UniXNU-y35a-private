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
    "y35a_wcnss_dtb10_ro_spec_v1.h",
    "y35a_wcnss_wifi_stage3_sm_v1.h",
    "y35a_wcnss_mdt_parse_v1.h",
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
    assert len(records) == 11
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


DTB10_HEADER = DRV / "y35a_wcnss_dtb10_ro_spec_v1.h"

# Independent literals transcribed from the XINGCHI-O DTB10 report, so the
# contract never reads its expectations back out of the header under test.
_DTB10_WINDOWS = (
    ("qup_phys_addr", 0x078b8000, 0x1000, 6923),
    ("bam_phys_addr", 0x07884000, 0x23f00, 6923),
    ("wcnss_mmio", 0x0a000000, 0x280000, 6702),
    ("wcnss_fiq", 0x0b011008, 0x4, 6702),
    ("pronto_phy_base", 0x0a21b000, 0x3000, 6702),
    ("riva_phy_base", 0x03204000, 0x100, 6702),
    ("riva_ccu_base", 0x03200800, 0x200, 6702),
    ("pronto_a2xb_base", 0x0a100400, 0x200, 6702),
    ("pronto_ccpu_base", 0x0a205050, 0x200, 6702),
    ("pronto_saw2_base", 0x0a219000, 0x20, 6702),
    ("wlan_tx_phy_aborts", 0x0a080488, 0x8, 6702),
    ("wlan_brdg_err_source", 0x0a080fb0, 0x8, 6702),
    ("wlan_tx_status", 0x0a08040c, 0x8, 6702),
    ("alarms_txctl", 0x0a0120a8, 0x8, 6702),
    ("alarms_tactl", 0x0a012448, 0x8, 6702),
    ("pronto_mcu_base", 0x0a080c00, 0x1, 6702),
    ("qcom,pronto@a21b000", 0x0a21b000, 0x3000, 8007),
    ("smem", 0x86300000, 0x100000, 5593),
    ("irq-reg-base", 0x0b011008, 0x4, 5593),
    ("aux-mem1", 0x00060000, 0x8000, 5593),
    ("smem_targ_info_reg", 0x0193d000, 0x8, 5593),
    ("qcom,smp2p-wcnss", 0x0b011008, 0x4, 589),
    ("pheripheral_region@0", 0x8bd00000, 0x600000, 8583),
)
_DTB10_IRQS = (
    ("smb358", 0x48, 0, 62, 8, 0, 6944),
    ("qup_irq", 1, 0, 98, 0, 130, 6925),
    ("bam_irq", 1, 0, 238, 0, 270, 6925),
    ("wcnss_wlantx_irq", 1, 0, 145, 0, 177, 6704),
    ("wcnss_wlanrx_irq", 1, 0, 146, 0, 178, 6704),
    ("pil_pronto", 1, 0, 149, 1, 181, 8008),
    ("smd_wcnss", 1, 0, 142, 1, 174, 5619),
    ("smsm_wcnss", 1, 0, 144, 1, 176, 5628),
    ("smp2p_wcnss", 1, 0, 143, 1, 175, 592),
)
_DTB10_CLOCKS = (
    ("i2c4", "iface_clk", 0x42, 0x8caa5b4f, 6929),
    ("i2c4", "core_clk", 0x42, 0xd7f40f6f, 6929),
    ("wlan", "xo", 0x0a, 0x0116b76f, 6718),
    ("wlan", "rf_clk", 0x0a, 0x24a30992, 6718),
    ("wlan", "measure", 0xd6, 0x8121ac15, 6718),
    ("wlan", "wcnss_debug", 0x42, 0x709f430b, 6718),
    ("pil", "xo", 0x0a, 0x89dae6d0, 8012),
    ("pil", "scm_core_clk", 0x42, 0x00d390d2, 8012),
    ("pil", "scm_iface_clk", 0x42, 0x94de4919, 8012),
    ("pil", "scm_bus_clk", 0x42, 0xd4415c9b, 8012),
    ("pil", "scm_core_clk_src", 0x42, 0x37a21414, 8012),
)
_DTB10_SUPPLIES = (
    ("smb358", "vcc_i2c-supply", "8916_l5", 0xc1, 1800000, 1800000, 0, 6961),
    ("wlan", "qcom,pronto-vddmx-supply", "8916_l3", 0xd0, 500000, 1287500, 0, 6706),
    ("wlan", "qcom,pronto-vddcx-supply", "8916_s1_corner", 0x5a, 1, 7, 1, 6707),
    ("wlan", "qcom,pronto-vddpx-supply", "8916_l7", 0xbc, 1800000, 1800000, 0, 6708),
    ("wlan", "qcom,iris-vddxo-supply", "8916_l7", 0xbc, 1800000, 1800000, 0, 6709),
    ("wlan", "qcom,iris-vddrfa-supply", "8916_s3", 0xd1, 1200000, 1300000, 0, 6710),
    ("wlan", "qcom,iris-vddpa-supply", "8916_l9", 0xd2, 3300000, 3300000, 0, 6711),
    ("wlan", "qcom,iris-vdddig-supply", "8916_l5", 0xc1, 1800000, 1800000, 0, 6712),
    ("pil", "vdd_pronto_pll-supply", "8916_l7", 0xbc, 1800000, 1800000, 0, 8009),
)
_DTB10_PINS = (
    ("i2c4", "i2c_active", 0xe8, 14, 2, 2, 2, 0, 2412),
    ("i2c4", "i2c_sleep", 0xe9, 14, 2, 2, 2, 0, 2419),
    ("smb358", "default", 0xea, 62, 1, 0, 2, 1, 2433),
    ("wlan", "wcnss_default", 0xd3, 40, 5, 1, 6, 1, 1553),
    ("wlan", "wcnss_sleep", 0xd4, 40, 5, 1, 2, 2, 1560),
    ("wlan", "wcnss_gpio_default", 0xd5, 40, 5, 0, 6, 1, 1574),
)


def test_wifi_dtb10_metadata_header_is_io_free():
    code = _strip_comments(DTB10_HEADER.read_text())
    for pattern in FORBIDDEN_CALLS:
        assert re.search(pattern, code) is None, f"forbidden call: {pattern}"
    assert re.search(r"\bvolatile\b", code) is None
    for token in ("IOKit", "IOMemoryMap", "mapDeviceMemoryWithIndex", "getAddress",
                  "getPhysicalAddress", "IOInterruptEventSource", "registerInterrupt",
                  "IODeviceTree", "memcpy", "memset", "reinterpret_cast",
                  "write32", "writel", "mmio_write", "i2c_write", "ml_io_map"):
        assert token not in code, f"unexpected token in DTB10 header: {token}"
    assert "(*" not in code
    assert code.count("static inline") == 5, "DTB10 header grows no I/O helper"
    assert "Y35A_WCNSS_DT_CONFIRMED 1u" in code
    assert "Y35A_WCNSS_DTB10_VERIFIED 0u" in code


def test_wifi_dtb10_metadata_tables_match_report():
    src = DTB10_HEADER.read_text()
    # Every window row, in order: name, base, size, dt_line, dt_confirmed=1, verified=0.
    rows = re.findall(
        r'\{"([^"]+)",\s+UINT64_C\(0x([0-9a-f]+)\),\s+UINT64_C\(0x([0-9a-f]+)\),\s+(\d+),\s+1,\s+0\}',
        src)
    assert len(rows) == 23
    for got, want in zip(rows, _DTB10_WINDOWS):
        assert got[0] == want[0]
        assert (int(got[1], 16), int(got[2], 16), int(got[3])) == want[1:]
    irqs = re.findall(
        r'\{"([^"]+)",\s+(0x[0-9a-f]+|\d+),\s+(\d+),\s+(\d+),\s+(\d+),\s+(\d+),\s+(\d+),\s+1,\s+0\}',
        src)
    assert len(irqs) == 9
    for got, want in zip(irqs, _DTB10_IRQS):
        assert got[0] == want[0]
        assert tuple(int(x, 0) for x in got[1:]) == want[1:]
    clocks = re.findall(
        r'\{"([^"]+)",\s+"([^"]+)",\s+(0x[0-9a-f]+),\s+(0x[0-9a-f]+),\s+(\d+),\s+1,\s+0\}',
        src)
    assert len(clocks) == 11
    for got, want in zip(clocks, _DTB10_CLOCKS):
        assert (got[0], got[1]) == want[:2]
        assert (int(got[2], 16), int(got[3], 16), int(got[4])) == want[2:]
    supplies = re.findall(
        r'\{"([^"]+)",\s+"([^"]+)",\s+"([^"]+)",\s+(0x[0-9a-f]+),\s+(\d+),\s+(\d+),\s+(\d+),\s+(\d+),\s+1,\s+0\}',
        src)
    assert len(supplies) == 9
    for got, want in zip(supplies, _DTB10_SUPPLIES):
        assert got[:3] == want[:3]
        assert (int(got[3], 16),) + tuple(int(x) for x in got[4:]) == want[3:]
    pins = re.findall(
        r'\{"([^"]+)",\s+"([^"]+)",\s+(0x[0-9a-f]+),\s+0x3f,\s+(\d+),\s+(\d+),\s+(\d+),\s+(\d+),\s+(\d+),\s+(\d+),\s+1,\s+0\}',
        src)
    assert len(pins) == 6
    for got, want in zip(pins, _DTB10_PINS):
        assert (got[0], got[1]) == want[:2]
        assert (int(got[2], 16),) + tuple(int(x) for x in got[3:]) == want[2:]


def test_wifi_dtb10_constants_and_disposition():
    src = DTB10_HEADER.read_text()
    assert '#define Y35A_WCNSS_SMD_EDGE 6u' in src
    assert '#define Y35A_WCNSS_SMSM_EDGE 6u' in src
    assert '#define Y35A_WCNSS_SMP2P_REMOTE_PID 4u' in src
    assert '#define Y35A_WCNSS_SMD_IRQ_BITMASK 0x20000u' in src
    assert '#define Y35A_WCNSS_SMSM_IRQ_BITMASK 0x80000u' in src
    assert '#define Y35A_WCNSS_SMP2P_IRQ_BITMASK 0x40000u' in src
    assert '#define Y35A_WCNSS_PIL_PAS_ID 6u' in src
    assert '#define Y35A_WCNSS_PIL_SMEM_ID 0x1a6u' in src
    assert '#define Y35A_WCNSS_PIL_SYSMON_ID 6u' in src
    assert '#define Y35A_WCNSS_PIL_SSCTL_INSTANCE_ID 0x13u' in src
    assert '#define Y35A_WCNSS_PIL_PROXY_TIMEOUT_MS 10000u' in src
    assert '#define Y35A_WCNSS_PIL_SCM_CORE_CLK_SRC_HZ 80000000u' in src
    assert '#define Y35A_WCNSS_SMB358_BUS_ALIAS 4u' in src
    assert '#define Y35A_WCNSS_SMB358_ADDR7 0x57u' in src
    assert '#define Y35A_WCNSS_SMB358_IRQ_GPIO 62u' in src
    # Disposition names its three outcomes; nothing can return success.
    assert "Y35A_WCNSS_GATE_CLOSED = -1" in src
    assert "Y35A_WCNSS_BAD_REQUEST = -2" in src
    assert "Y35A_WCNSS_HARDWARE_HOLD = -3" in src
    assert "return Y35A_WCNSS_HARDWARE_HOLD;" in src
    assert "kSuccess" not in DTB10_HEADER.read_text()


def test_wifi_dtb10_device_properties_and_non_side_effects(tmp_path):
    cpp = _strip_comments(DRV_CPP.read_text())
    for prop in ("y35a-wifi-dtb10-window-count", "y35a-wifi-dtb10-irq-count",
                 "y35a-wifi-dtb10-clock-count", "y35a-wifi-dtb10-supply-count",
                 "y35a-wifi-dtb10-pinctrl-count", "y35a-wifi-dtb10-verified"):
        assert f'"{prop}"' in cpp, prop
    assert 'setProperty("y35a-wifi-hardware-ready", false)' in cpp
    assert 'setProperty("y35a-wifi-provenance", "UNVERIFIED_ON_PD1502")' in cpp
    assert "setProperty(\"y35a-wifi-dtb10-verified\", false)" in cpp
    # No new selector and no structure-input path may appear for DTB10.
    core = _strip_comments((DRV / "QcomWcnssRoCore.h").read_text())
    assert "kSelectorStatus = 0, kSelectorTransport = 1, kSelectorFrame = 2" in core
    assert "kStatusScalars = 14" in core
    assert core.count("inline int dtb10Disposition") == 1
    assert "kDtb10GateClosed = Y35A_WCNSS_GATE_CLOSED" in core
    # compile-time proof the metadata header adds no I/O symbol: a translation
    # unit including only the header + core still builds with -Werror.
    cxx = shutil.which("clang++")
    if cxx is None:
        pytest.skip("clang++ not available")
    probe = tmp_path / "probe.cpp"
    probe.write_text('#include "QcomWcnssRoCore.h"\nint main(){return 0;}\n')
    for std in ("c++11", "c++14", "c++17"):
        r = subprocess.run([cxx, f"-std={std}", "-Wall", "-Wextra", "-Werror",
                            "-pedantic", "-fsyntax-only", f"-I{DRV}", str(probe)],
                           capture_output=True, text=True)
        assert r.returncode == 0, r.stderr


def test_wifi_dtb10_evidence_flags_are_zero():
    code = DTB10_HEADER.read_text()
    tail = code.split("y35a_wcnss_dtb10_evidence_status", 1)[1].split("return s;", 1)[0]
    init = tail.split("y35a_wcnss_dtb10_evidence_t s = {", 1)[1].split("};", 1)[0]
    assert "runtime_board_verified" in code
    assert "register_layout_verified" in code
    assert "read_side_effects_verified" in code
    assert "power_clocks_verified" in code
    assert "i2c_transport_verified" in code
    assert "firmware_running_verified" in code
    # Only dt_confirmed is non-zero in the initializer literal.
    values = [v.strip() for v in init.split(",")]
    assert values[0] == "Y35A_WCNSS_DT_CONFIRMED"
    assert values[1] == "Y35A_WCNSS_DTB10_VERIFIED"
    assert values[2:] == ["0"] * 6


def test_dxe_ctrl_bits_match_the_register_header(tmp_path):
    """The SMD/DXE core spells its CTRL layout out; the register header is the reference."""
    cxx = shutil.which("clang++")
    if cxx is None:
        pytest.skip("clang++ not available")
    fields = ("XTYPE", "BTHLD_SEL", "PRIO", "SEL", "BDT_IDX")
    bits = ("INE_ERR", "INE_DONE", "EDEN", "EDVEN", "ENDIANNESS", "ABORT", "DFMT", "SWAP", "INE_ED", "STOP")
    lines = [
        '#include "QcomWcnssWifi/y35a_wcnss_smd_dxe_core_v1.h"',
        '#include "wcnss/y35a_wcnss_dxe_pil_regs_v2_v144.h"',
    ]
    for name in fields:
        for part in ("SHIFT", "MASK"):
            lines.append(f'static_assert(Y35A_WCNSS_SD_DXE_CTRL_{name}_{part} == Y35A_WCNSS_CH_CTRL_{name}_{part}, "{name}");')
    for name in bits:
        lines.append(f'static_assert((1u << Y35A_WCNSS_SD_DXE_CTRL_{name}_SHIFT) == Y35A_WCNSS_CH_CTRL_{name}, "{name}");')
    unit = tmp_path / "dxe_ctrl_bits.cpp"
    unit.write_text("\n".join(lines) + "\n")
    result = subprocess.run(
        [cxx, "-std=c++17", "-Wall", "-Wextra", "-Werror", "-fsyntax-only", "-I", str(ROOT / "drivers"), str(unit)],
        capture_output=True, text=True, check=False,
    )
    assert result.returncode == 0, result.stderr
