"""Contract tests for the v141 QcomSdcc2Ro channel (Sdcc2Bundle, standalone)."""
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
DRV = ROOT / "drivers/QcomSdcc2Ro"
DRV_H = DRV / "QcomSdcc2RoDevice.h"
DRV_CPP = DRV / "QcomSdcc2RoDevice.cpp"
CORE_H = DRV / "QcomSdcc2RoCore.h"
SPEC_H = DRV / "y35a_sdcc2_dtb10_ro_spec_v1.h"
BUNDLE_SCRIPT = ROOT / "scripts/ci/compile_r208_sdcc2_bundle.py"
VALIDATOR_PATH = ROOT / "scripts/ci/validate_r208_sdcc2_ro.py"
WF_PATH = ROOT / ".github/workflows/r208-sdcc2-ro-validation.yml"

SDCC2_FILES = [
    "QcomSdcc2RoDevice.cpp",
    "QcomSdcc2RoDevice.h",
    "QcomSdcc2RoCore.h",
    "y35a_sdcc2_dtb10_ro_spec_v1.h",
]
# Call patterns, not bare substrings: the driver has a field named mmio_writes
# (a counter, never a write helper), so mirror the validator's regex exactly.
FORBIDDEN_CALLS = (
    r"\b(?:write32|write16|write8|writel|mmio_write|mmio_write32|i2c_write|malloc|calloc|realloc|mmap|ml_io_map)\s*\(",
    r"\b(?:asm|__asm__)\s*\(",
)
# Every string the read-only shell must never contain (code only).
FORBIDDEN_TOKENS = (
    "IOStorage", "IOBlockStorage", "IOKit/network/", "IO80211", "IOEthernet",
    "IONetwork", "mock_iokit", "withCStringLen", "OSDynamicCast<",
    "IOMemoryMap", "IOInterruptEventSource", "IOBufferMemoryDescriptor",
    "IODMACommand", "IOCommandGate", "IOSleep",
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


BUNDLE = _load("compile_r208_sdcc2_bundle", BUNDLE_SCRIPT)
VALIDATOR = _load("validate_r208_sdcc2_ro", VALIDATOR_PATH)


def test_sdcc2_source_closure_and_bundle_constants():
    r = subprocess.run(
        [sys.executable, str(BUNDLE_SCRIPT), "check", "--repo-root", str(ROOT)],
        capture_output=True, text=True, check=False,
    )
    assert r.returncode == 0, r.stderr
    entries = json.loads(r.stdout)
    assert len(entries) == len(SDCC2_FILES)
    assert {e["path"] for e in entries} == {f"drivers/QcomSdcc2Ro/{n}" for n in SDCC2_FILES}
    assert 'const char kBootArg[] = "y35a_sdcc2_ro";' in CORE_H.read_text()
    assert "class QcomSdcc2RoDevice : public IOService" in DRV_H.read_text()
    assert "native_qcom_sdcc2_ro_stats" in DRV_CPP.read_text()
    assert "_native_qcom_sdcc2_ro_stats" in BUNDLE.REQUIRED_SYMBOLS
    assert BUNDLE.ROLE == "sdcc2-ro"
    assert BUNDLE.BOOT_ARG_GATE == "y35a_sdcc2_ro=1"
    assert BUNDLE.SCHEMA == "r208-sdcc2-bundle-v1"
    assert BUNDLE.ARCHIVE_NAME == "libQcomSdcc2Ro.a"
    assert BUNDLE.BUNDLE_DIR == "Sdcc2Bundle"
    assert BUNDLE.CONSUMER_CLI == ["--sdcc2-driver-archive", "--sdcc2-driver-manifest"]
    assert "OSDynamicCast<" not in _strip_comments(DRV_CPP.read_text())
    assert "OSString::withCStringLen" not in _strip_comments(DRV_CPP.read_text())


def test_sdcc2_zero_mmio_write_and_allowlist():
    for name in SDCC2_FILES:
        code = _strip_comments((DRV / name).read_text())
        for pattern in FORBIDDEN_CALLS:
            assert re.search(pattern, code) is None, f"forbidden call in {name}: {pattern}"
        for token in FORBIDDEN_TOKENS:
            assert token not in code, f"forbidden token in {name}: {token}"
        assert re.search(r"\bvolatile\b", code) is None, name
        assert re.search(r"\b(?:outb|outw|outl|inb|inw|inl)\s*\(", code) is None, name
    for name in SDCC2_FILES[:3]:
        code = _strip_comments((DRV / name).read_text())
        assert re.search(r"\b(?:write|writel|mmio_write)\b", code) is None, name
    for sym in ("___stack_chk_fail", "___stack_chk_guard", "_IOLock",
                "_lck_mtx_lock", "_lck_mtx_unlock"):
        assert sym in BUNDLE.ALLOWED_UNDEFINED_PREFIXES
    # The gate is a literal string constant and verified is pinned to the spec.
    assert "Y35A_SDCC2_SILICON_VERIFIED 0u" in SPEC_H.read_text()
    assert "out->verified = Y35A_SDCC2_SILICON_VERIFIED" in CORE_H.read_text()
    assert '"y35a-sdcc2-verified", false' in DRV_CPP.read_text()


def test_sdcc2_bundle_verify_and_tamper_rejection(tmp_path):
    arch = tmp_path / "libQcomSdcc2Ro.a"
    arch.write_bytes(b"!<arch>\nfake-sdcc2-archive-payload")
    sources = BUNDLE.source_closure(ROOT)
    manifest = BUNDLE.build_manifest(
        arch, sources, symbols={"_native_qcom_sdcc2_ro_stats"},
        producer={"mode": "package"}, repo=ROOT,
    )
    mf = tmp_path / "driver-bundle.json"
    mf.write_text(json.dumps(manifest, indent=2) + "\n")
    res = BUNDLE.verify_bundle(mf, arch, repo=ROOT)
    assert res["ok"] is True
    assert manifest["integration"]["boot_arg_gate"] == "y35a_sdcc2_ro=1"
    assert manifest["integration"]["zero_mmio_write"] is True
    assert manifest["integration"]["zero_card_power_switch"] is True
    assert manifest["integration"]["verified"] == 0
    assert manifest["integration"]["role"] == "sdcc2-ro"
    assert manifest["integration"]["consumer"] is None
    assert manifest["integration"]["consumer_status"] == "STANDALONE_NOT_WIRED"

    bad = dict(manifest)
    bad["integration"] = dict(manifest["integration"], zero_mmio_write=False)
    bad_mf = tmp_path / "bad.json"
    bad_mf.write_text(json.dumps(bad) + "\n")
    with pytest.raises(SystemExit):
        BUNDLE.verify_bundle(bad_mf, arch, repo=ROOT)

    gate = dict(manifest)
    gate["integration"] = dict(manifest["integration"], boot_arg_gate="y35a_wifi_ro=1")
    gate_mf = tmp_path / "gate.json"
    gate_mf.write_text(json.dumps(gate) + "\n")
    with pytest.raises(SystemExit):
        BUNDLE.verify_bundle(gate_mf, arch, repo=ROOT)

    ver = dict(manifest)
    ver["integration"] = dict(manifest["integration"], verified=1)
    ver_mf = tmp_path / "verified.json"
    ver_mf.write_text(json.dumps(ver) + "\n")
    with pytest.raises(SystemExit):
        BUNDLE.verify_bundle(ver_mf, arch, repo=ROOT)

    wrong_name = tmp_path / "libQcomWcnssWifi.a"
    wrong_name.write_bytes(b"!<arch>\nfake")
    with pytest.raises(SystemExit):
        BUNDLE.build_manifest(
            wrong_name, sources, symbols={"_native_qcom_sdcc2_ro_stats"},
            producer={"mode": "package"}, repo=ROOT,
        )


def test_sdcc2_workflow_contract():
    doc = yaml.safe_load(WF_PATH.read_text())
    assert doc["name"] == "R208 SDCC2 read-only IOService validation"
    assert set(doc["jobs"]) == {"contracts", "kext-object", "sdcc2-bundle"}
    assert doc["jobs"]["kext-object"]["needs"] == "contracts"
    assert doc["jobs"]["sdcc2-bundle"]["needs"] == "contracts"
    raw = WF_PATH.read_text()
    assert "macos-15-intel" in raw
    assert "_native_qcom_sdcc2_ro_stats" in raw
    assert "compile_r208_sdcc2_bundle.py compile" in raw
    assert "compile_r208_sdcc2_bundle.py verify" in raw
    assert "r208-sdcc2-bundle-${{ github.run_id }}" in raw
    assert "validate_r208_sdcc2_ro.py host" in raw
    assert "validate_r208_sdcc2_ro.py kext" in raw
    assert "r208-sdcc2-ro-validation.yml" in raw
    assert "tests/test_y35a_qcom_sdcc2_ro.py" in raw
    assert "drivers/QcomSdcc2Ro/**" in raw
    assert "STANDALONE_NOT_WIRED" in raw


def test_sdcc2_validator_source_contract():
    records = VALIDATOR.source_contract(ROOT)
    assert len(records) == 4
    assert {r["path"] for r in records} == {f"drivers/QcomSdcc2Ro/{n}" for n in SDCC2_FILES}


@pytest.mark.parametrize("std", ["c++11", "c++14", "c++17"])
def test_sdcc2_host_suite_asan_ubsan(std, tmp_path):
    cxx = shutil.which("clang++")
    if cxx is None:
        pytest.skip("clang++ not available")
    out = tmp_path / f"sdcc2_host_{std}"
    build = subprocess.run(
        [cxx, f"-std={std}", "-Wall", "-Wextra", "-Werror", "-pedantic",
         "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
         "-fno-omit-frame-pointer",
         f"-I{DRV}",
         str(DRV / "test_qcom_sdcc2_ro_host.cpp"),
         "-o", str(out)],
        capture_output=True, text=True, check=False,
    )
    assert build.returncode == 0, build.stderr
    run = subprocess.run([str(out)], capture_output=True, text=True, check=False, timeout=120)
    assert run.returncode == 0, run.stdout + run.stderr
    assert "0 failures" in run.stdout
    assert "default reads=0" in run.stdout


def test_sdcc2_standalone_integration_hooks_untouched():
    """integration hook statement: the existing 4903 consumers stay untouched."""
    arm_driver = ROOT / "scripts/y35a/build_arm_driver_4903.py"
    builder = ROOT / "scripts/build-xnu-4903-native.py"
    run_native = ROOT / "scripts/ci/run_native_build.py"
    native_wf = ROOT / ".github/workflows/unixnu-native-build.yml"
    for path in (arm_driver, builder, run_native, native_wf):
        assert path.is_file(), path
        assert "QcomSdcc2Ro" not in path.read_text(), f"unexpected Sdcc2 wiring in {path.name}"
    assert not (ROOT / "scripts/ci/compile_r208_sdcc2_bundle.py").read_text().count("build-xnu-4903-native.py")
