"""Contract tests for the v141 PD1502 RtcVibSensorsBundle channel (standalone)."""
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
DRV = ROOT / "drivers/Pd1502RtcVibSensorsRo"
DRV_H = DRV / "Pd1502RtcVibSensorsRoDevice.h"
DRV_CPP = DRV / "Pd1502RtcVibSensorsRoDevice.cpp"
CORE_H = DRV / "Pd1502RtcVibSensorsRoCore.h"
SPEC_H = DRV / "pd1502_rtc_vib_sensors_ro_spec.h"
BUNDLE_SCRIPT = ROOT / "scripts/ci/compile_r208_rtc_vib_sensors_bundle.py"
VALIDATOR_PATH = ROOT / "scripts/ci/validate_r208_periph_ro.py"
WF_PATH = ROOT / ".github/workflows/r208-rtc-vib-sensors-ro-validation.yml"

PD1502_FILES = [
    "Pd1502RtcVibSensorsRoDevice.cpp",
    "Pd1502RtcVibSensorsRoDevice.h",
    "Pd1502RtcVibSensorsRoCore.h",
    "pd1502_rtc_vib_sensors_ro_spec.h",
]
# Call patterns, not bare substrings: the driver has fields named rtc_writes,
# vib_writes and mmio_writes (counters, never write helpers), so mirror the
# validator's regex exactly.
FORBIDDEN_CALLS = (
    r"\b(?:write32|write16|write8|writel|readl|mmio_write|mmio_write32|mmio_read32|i2c_write|i2c_transfer|i2c_read|spmi_write|spmi_read|spmi_command|rtc_write|rtc_set_time|rtc_set_alarm|vibrator_enable|vib_enable|malloc|calloc|realloc|mmap|ml_io_map)\s*\(",
    r"\b(?:asm|__asm__)\s*\(",
    r"\b(?:outb|outw|outl|inb|inw|inl)\s*\(",
)
# Every string the read-only shell must never contain (code only).
FORBIDDEN_TOKENS = (
    "IOStorage", "IOBlockStorage", "IOKit/network/", "IO80211", "IOEthernet",
    "IONetwork", "mock_iokit", "withCStringLen", "OSDynamicCast<",
    "IOMemoryMap", "IOInterruptEventSource", "IOBufferMemoryDescriptor",
    "IODMACommand", "IOCommandGate", "IOSleep", "IOTimerEventSource",
    "IOWorkLoop", "IODeviceTree", "IOPlatformDevice", "IOPCIDevice",
)
VERIFIED_FIELDS = ["rtc", "vibrator", "sensors", "vkeys"]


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


BUNDLE = _load("compile_r208_rtc_vib_sensors_bundle", BUNDLE_SCRIPT)
VALIDATOR = _load("validate_r208_periph_ro", VALIDATOR_PATH)


def test_pd1502_source_closure_and_bundle_constants():
    r = subprocess.run(
        [sys.executable, str(BUNDLE_SCRIPT), "check", "--repo-root", str(ROOT)],
        capture_output=True, text=True, check=False,
    )
    assert r.returncode == 0, r.stderr
    entries = json.loads(r.stdout)
    assert len(entries) == len(PD1502_FILES)
    assert {e["path"] for e in entries} == {f"drivers/Pd1502RtcVibSensorsRo/{n}" for n in PD1502_FILES}
    assert 'static const char kBootArg[] = "y35a_rtc_vib_ro";' in DRV_CPP.read_text()
    assert 'const char kBootArg[] = "y35a_rtc_vib_ro"' not in CORE_H.read_text()
    assert "class Pd1502RtcVibSensorsRoDevice : public IOService" in DRV_H.read_text()
    assert "class Pd1502RtcVibSensorsRoUserClient : public IOUserClient" in DRV_H.read_text()
    assert "native_pd1502_rtc_vib_sensors_ro_stats" in DRV_CPP.read_text()
    assert "_native_pd1502_rtc_vib_sensors_ro_stats" in BUNDLE.REQUIRED_SYMBOLS
    assert BUNDLE.ROLE == "rtc-vib-sensors-ro"
    assert BUNDLE.BOOT_ARG_GATE == "y35a_rtc_vib_ro=1"
    assert BUNDLE.SCHEMA == "r208-rtc-vib-sensors-bundle-v1"
    assert BUNDLE.ARCHIVE_NAME == "libPd1502RtcVibSensorsRo.a"
    assert BUNDLE.BUNDLE_DIR == "RtcVibSensorsBundle"
    assert BUNDLE.CONSUMER_CLI == ["--rtc-vib-driver-archive", "--rtc-vib-driver-manifest"]
    assert "OSDynamicCast<" not in _strip_comments(DRV_CPP.read_text())
    assert "OSString::withCStringLen" not in _strip_comments(DRV_CPP.read_text())
    assert "IOStorage" not in _strip_comments(DRV_CPP.read_text())


def test_pd1502_zero_write_and_allowlist():
    for name in PD1502_FILES:
        code = _strip_comments((DRV / name).read_text())
        for pattern in FORBIDDEN_CALLS:
            assert re.search(pattern, code) is None, f"forbidden call in {name}: {pattern}"
        for token in FORBIDDEN_TOKENS:
            assert token not in code, f"forbidden token in {name}: {token}"
        assert re.search(r"\bvolatile\b", code) is None, name
    for name in PD1502_FILES[:3]:
        code = _strip_comments((DRV / name).read_text())
        assert re.search(r"\b(?:write|writel|mmio_write)\b", code) is None, name
    for sym in ("___stack_chk_fail", "___stack_chk_guard", "_IOLock",
                "_PE_parse_boot_argn", "_lck_mtx_lock", "_lck_mtx_unlock"):
        assert sym in BUNDLE.ALLOWED_UNDEFINED_PREFIXES
    # verified is pinned to 0 everywhere, and the write gate stays closed.
    spec = SPEC_H.read_text()
    assert "D10_HARDWARE_VERIFIED = 0" in spec
    assert "d10_rtc_write_declaration = 0u" in spec
    assert "static inline int d10_rtc_write_allowed_by_dts(void) {\n    return 0;\n}" in spec
    assert "static inline int d10_hardware_access_allowed(uint32_t operation) {\n    (void)operation;\n    return 0;\n}" in spec
    core = CORE_H.read_text()
    assert "out->counter_verified = 0u;" in core
    assert "out->verified = 0u;" in core
    assert "return kWriteForbidden;" in core
    assert '"y35a-rtc-vib-hardware-verified", false' in DRV_CPP.read_text()
    assert '"y35a-rtc-vib-rtc-writes", 0ULL, 32' in DRV_CPP.read_text()
    assert '"y35a-rtc-vib-mmio-writes", 0ULL, 32' in DRV_CPP.read_text()
    assert '"y35a-rtc-vib-sensor-reads", 0ULL, 32' in DRV_CPP.read_text()
    assert '"y35a-rtc-vib-provenance", "UNVERIFIED_ON_PD1502"' in DRV_CPP.read_text()


def test_pd1502_bundle_verify_and_tamper_rejection(tmp_path):
    arch = tmp_path / "libPd1502RtcVibSensorsRo.a"
    arch.write_bytes(b"!<arch>\nfake-pd1502-archive-payload")
    sources = BUNDLE.source_closure(ROOT)
    manifest = BUNDLE.build_manifest(
        arch, sources, symbols={"_native_pd1502_rtc_vib_sensors_ro_stats"},
        producer={"mode": "package"}, repo=ROOT,
    )
    mf = tmp_path / "driver-bundle.json"
    mf.write_text(json.dumps(manifest, indent=2) + "\n")
    res = BUNDLE.verify_bundle(mf, arch, repo=ROOT)
    assert res["ok"] is True
    integ = manifest["integration"]
    assert integ["boot_arg_gate"] == "y35a_rtc_vib_ro=1"
    assert integ["zero_mmio_write"] is True
    assert integ["zero_rtc_write"] is True
    assert integ["zero_bus_transaction"] is True
    assert integ["zero_vibrator_enable"] is True
    assert integ["verified"] == 0
    assert integ["verified_fields"] == VERIFIED_FIELDS
    assert integ["role"] == "rtc-vib-sensors-ro"
    assert integ["consumer"] is None
    assert integ["consumer_status"] == "STANDALONE_NOT_WIRED"
    assert manifest["producer"]["zero_rtc_write"] is True

    for key, value in (("zero_mmio_write", False), ("zero_rtc_write", False),
                       ("zero_bus_transaction", False), ("zero_vibrator_enable", False),
                       ("verified", 1), ("verified_fields", ["rtc", "vibrator", "sensors"]),
                       ("boot_arg_gate", "y35a_sdcc2_ro=1"), ("role", "sdcc2-ro"),
                       ("consumer", "scripts/build-xnu-4903-native.py")):
        bad = dict(manifest)
        bad["integration"] = dict(integ, **{key: value})
        bad_mf = tmp_path / f"bad-{key}.json"
        bad_mf.write_text(json.dumps(bad) + "\n")
        with pytest.raises(SystemExit):
            BUNDLE.verify_bundle(bad_mf, arch, repo=ROOT)

    wrong_name = tmp_path / "libQcomSdcc2Ro.a"
    wrong_name.write_bytes(b"!<arch>\nfake")
    with pytest.raises(SystemExit):
        BUNDLE.build_manifest(
            wrong_name, sources, symbols={"_native_pd1502_rtc_vib_sensors_ro_stats"},
            producer={"mode": "package"}, repo=ROOT,
        )
    # An archive that does not export the driver symbol is refused.
    with pytest.raises(SystemExit):
        BUNDLE.build_manifest(arch, sources, symbols=set(),
                              producer={"mode": "package"}, repo=ROOT)


def test_pd1502_workflow_contract():
    doc = yaml.safe_load(WF_PATH.read_text())
    assert doc["name"] == "R208 PD1502 RTC/vibrator/sensor read-only IOService validation"
    assert set(doc["jobs"]) == {"contracts", "kext-object", "rtc-vib-sensors-bundle"}
    assert doc["jobs"]["kext-object"]["needs"] == "contracts"
    assert doc["jobs"]["rtc-vib-sensors-bundle"]["needs"] == "contracts"
    assert doc["permissions"] == {"contents": "read"}
    raw = WF_PATH.read_text()
    assert "macos-15-intel" in raw
    assert "_native_pd1502_rtc_vib_sensors_ro_stats" in raw
    assert "compile_r208_rtc_vib_sensors_bundle.py compile" in raw
    assert "compile_r208_rtc_vib_sensors_bundle.py verify" in raw
    assert "r208-rtc-vib-sensors-bundle-${{ github.run_id }}" in raw
    assert "validate_r208_periph_ro.py host" in raw
    assert "validate_r208_periph_ro.py kext" in raw
    assert "validate_r208_periph_ro.py syntax" in raw
    assert "validate_r208_periph_ro.py negatives" in raw
    assert "r208-rtc-vib-sensors-ro-validation.yml" in raw
    assert "tests/test_y35a_pd1502_periph_ro.py" in raw
    assert "drivers/Pd1502RtcVibSensorsRo/**" in raw
    assert "STANDALONE_NOT_WIRED" in raw
    assert "y35a_rtc_vib_ro=1" in raw


def test_pd1502_validator_source_contract():
    records = VALIDATOR.source_contract(ROOT)
    assert len(records) == 4
    assert {r["path"] for r in records} == {f"drivers/Pd1502RtcVibSensorsRo/{n}" for n in PD1502_FILES}
    assert VALIDATOR.BOOT_ARG == "y35a_rtc_vib_ro"


@pytest.mark.parametrize("std", ["c++11", "c++14", "c++17"])
def test_pd1502_host_suite_asan_ubsan(std, tmp_path):
    cxx = shutil.which("clang++")
    if cxx is None:
        pytest.skip("clang++ not available")
    out = tmp_path / f"pd1502_host_{std}"
    build = subprocess.run(
        [cxx, f"-std={std}", "-Wall", "-Wextra", "-Werror", "-pedantic",
         "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
         "-fno-omit-frame-pointer",
         f"-I{DRV}",
         str(DRV / "test_pd1502_rtc_vib_sensors_ro_host.cpp"),
         "-o", str(out)],
        capture_output=True, text=True, check=False,
    )
    assert build.returncode == 0, build.stderr
    run = subprocess.run([str(out)], capture_output=True, text=True, check=False, timeout=120)
    assert run.returncode == 0, run.stdout + run.stderr
    assert "failures=0" in run.stdout
    assert "checks=" in run.stdout


def test_pd1502_compile_fail_negatives(tmp_path):
    cxx = shutil.which("clang++")
    if cxx is None:
        pytest.skip("clang++ not available")
    for name, symbol in (("negative_rtc_write_compile_fail.cpp", "rtcWrite"),
                         ("negative_vibrator_enable_compile_fail.cpp", "vibratorEnable")):
        src = DRV / name
        assert src.is_file(), name
        r = subprocess.run(
            [cxx, "-x", "c++", "-std=c++17", "-Wall", "-Wextra", "-Werror", "-pedantic",
             "-fsyntax-only", f"-I{DRV}", str(src)],
            capture_output=True, text=True, check=False,
        )
        assert r.returncode != 0, f"{name} unexpectedly compiled"
        assert symbol in r.stderr, f"{name} failed for the wrong reason: {r.stderr[-300:]}"


def test_pd1502_standalone_integration_hooks_untouched():
    """integration hook statement: the existing 4903 consumers stay untouched."""
    arm_driver = ROOT / "scripts/y35a/build_arm_driver_4903.py"
    builder = ROOT / "scripts/build-xnu-4903-native.py"
    run_native = ROOT / "scripts/ci/run_native_build.py"
    native_wf = ROOT / ".github/workflows/unixnu-native-build.yml"
    for path in (arm_driver, builder, run_native, native_wf):
        assert path.is_file(), path
        assert "Pd1502RtcVibSensorsRo" not in path.read_text(), f"unexpected wiring in {path.name}"
        assert "pd1502" not in path.read_text().lower(), f"unexpected wiring in {path.name}"
    manifests = sorted((ROOT / "ci").glob("native-build-manifest.*.json"))
    assert manifests, "no unified native build manifests found"
    for mf in manifests:
        data = json.loads(mf.read_text())
        text = json.dumps(data)
        assert "rtc_vib_driver_artifact" not in text, mf.name
        assert "Pd1502RtcVibSensorsRo" not in text, mf.name
    # The bundle script must not name the 4903 builder as a consumer.
    assert "build-xnu-4903-native.py" not in BUNDLE_SCRIPT.read_text()
    assert "STANDALONE_NOT_WIRED" in BUNDLE_SCRIPT.read_text()
