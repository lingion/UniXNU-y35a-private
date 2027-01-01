"""Contract tests for the v138 QcomGpuA306 channel (GpuA306Bundle + 0013 personality)."""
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
DRV = ROOT / "drivers/QcomGpuA306"
DRV_H = DRV / "QcomGpuA306Driver.h"
DRV_CPP = DRV / "QcomGpuA306Driver.cpp"
MOCK_DIR = DRV / "mock_iokit"
PATCH_0011 = ROOT / "patches/arm-driver-4903/0011-qcom-audio-personality.patch"
PATCH_0012 = ROOT / "patches/xnu/0012-qcom-battery-personality.patch"
PATCH_0013 = ROOT / "patches/xnu/0013-qcom-gpu-a306-personality.patch"
PATCH_0015 = ROOT / "patches/xnu/0015-qcom-camera-personality.patch"
BUNDLE_SCRIPT = ROOT / "scripts/ci/compile_r208_gpu_bundle.py"
WF_PATH = ROOT / ".github/workflows/r208-gpu-validation.yml"
BUILDER_PATH = ROOT / "scripts/build-xnu-4903-native.py"

GPU_FILES = [
    "QcomGpuA306Driver.cpp",
    "QcomGpuA306Driver.h",
    "y35a_a306_gpu_gcc_ro_v1.h",
    "y35a_a306_cb_ro_verify_v1.h",
    "y35a_a306_ring_fence_core_v1.h",
    "y35a_a306_pm4_v1.h",
    "y35a_a306_userclient_core_v1.c",
    "y35a_a306_userclient_core_v1.h",
    "y35a_a306_userclient_contract_v1.h",
    "y35a_a306_uc_adapter_v1.inc",
    "y35a_cmdline_bitmap_v1.h",
]
USERCLIENT_FILES = [
    "y35a_a306_userclient_core_v1.c",
    "y35a_a306_userclient_core_v1.h",
    "y35a_a306_userclient_contract_v1.h",
    "y35a_a306_uc_adapter_v1.inc",
]
USERCLIENT_CORE = "y35a_a306_userclient_core_v1.c"
FORBIDDEN_TOKENS = [
    "write32", "writel", "mmio_write", "outl(", "malloc", "calloc",
    "realloc", "mmap", "asm(", "__asm", "kalloc",
    "public IOAccelerator", "class IOAccelerator",
]
EXPOSURE_TOKENS = ["IOAcceleratorES", "IOGLESBundleName"]
RO_GATE = "y35a_gpu_a306_ro"
UC_DRYRUN_GATE = "y35a_gpu_a306_uc_dryrun"
HOST_SUITE_STEP = "GPU A306 IOKit shell host suite (C++11/14/17, ASan+UBSan)"
TOKEN_SCAN_STEP = "GPU A306 zero-MMIO-write and no-IOAcceleratorES token scan (code only)"

# Real XNU 4903 (494ffe1c) KernelConfigTables.cpp anchor context (lines 121..135).
PRE_0011_FIXTURE = (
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


BUNDLE = _load("compile_r208_gpu_bundle", BUNDLE_SCRIPT)
BUILDER = _load("build_xnu_4903_native_gpu", BUILDER_PATH)


def test_gpu_source_closure_and_xnu_4903_compat():
    r = subprocess.run(
        [sys.executable, str(BUNDLE_SCRIPT), "check", "--repo-root", str(ROOT)],
        capture_output=True, text=True, check=False,
    )
    assert r.returncode == 0, r.stderr
    entries = json.loads(r.stdout)
    assert len(entries) == len(GPU_FILES) + 1
    assert 'static const char kBootArgGateKey[] = "y35a_gpu_a306_ro";' in DRV_H.read_text()
    cpp = DRV_CPP.read_text()
    assert "OSDynamicCast<" not in cpp
    assert "OSDynamicCast(QcomGpuA306Device, provider)" in cpp
    assert "OSString::withCStringLen" not in cpp
    assert "class QcomGpuA306Device : public IOService" in DRV_H.read_text()
    assert "IOAccelerator" not in _strip_comments(DRV_H.read_text())
    assert "native_qcom_gpu_a306_stats" in cpp


def test_gpu_zero_mmio_write_and_allowlist():
    for name in GPU_FILES:
        code = _strip_comments((DRV / name).read_text())
        for tok in FORBIDDEN_TOKENS:
            assert tok not in code, f"forbidden token {tok!r} in {name}"
        assert re.search(r"(^|[^A-Za-z_])volatile([^A-Za-z_]|$)", code) is None, name
    for sym in ("___stack_chk_fail", "___stack_chk_guard", "_page_size", "_IOLock", "_IOLog"):
        assert sym in BUNDLE.ALLOWED_UNDEFINED_PREFIXES


def test_gpu_uc_wiring_contract_and_no_exposure():
    header = DRV_H.read_text()
    cpp = DRV_CPP.read_text()
    assert f'static const char kBootArgGateKey[] = "{RO_GATE}";' in header
    assert f'static const char kBootArgUcDryRunKey[] = "{UC_DRYRUN_GATE}";' in header
    assert "int ucDryRunOpenFromBootArg(const BootArgOps *ops)" in header
    assert "ucDryRunOpenFromBootArg(const BootArgOps *ops) {" in cpp
    assert "#include \"y35a_a306_uc_adapter_v1.inc\"" in cpp
    for selector in ("kSelUcQueryChip", "kSelUcQueryInfo", "kSelUcGetRingStatus",
                     "kSelUcGetFenceStatus", "kSelUcSubmitDryRun"):
        assert selector in header
    assert cpp.count("(present != 0 && value == 1u) ? 1 : 0") >= 2
    assert "class QcomGpuA306Device : public IOService" in header
    for name in GPU_FILES:
        code = _strip_comments((DRV / name).read_text())
        for tok in EXPOSURE_TOKENS:
            assert tok not in code, f"exposure token {tok!r} in {name}"
    for name in USERCLIENT_FILES:
        assert (DRV / name).is_file(), name
    closure = {record["path"] for record in BUNDLE.source_closure(ROOT)}
    for name in USERCLIENT_FILES:
        assert f"drivers/QcomGpuA306/{name}" in closure
    assert f"drivers/QcomGpuA306/{USERCLIENT_CORE}" in BUNDLE.COMPILE_SOURCES
    assert BUNDLE.COMPILE_LANGUAGE[f"drivers/QcomGpuA306/{USERCLIENT_CORE}"] == "c++"
    assert BUNDLE.BOOT_ARG_GATE == "y35a_gpu_a306_ro=1"


def test_gpu_workflow_compiles_uc_core_and_scans_all_sources():
    doc = yaml.safe_load(WF_PATH.read_text())
    steps = {step.get("name"): step for step in doc["jobs"]["contracts"]["steps"]}
    host_run = steps[HOST_SUITE_STEP]["run"]
    assert f"-x c++ drivers/QcomGpuA306/{USERCLIENT_CORE}" in host_run
    assert "drivers/QcomGpuA306/QcomGpuA306Driver.cpp" in host_run
    assert "drivers/QcomGpuA306/mock_iokit/mock_iokit_host.cpp" in host_run
    assert "drivers/QcomGpuA306/test_qcom_gpu_a306_driver_host.cpp" in host_run
    scan_run = steps[TOKEN_SCAN_STEP]["run"]
    for name in GPU_FILES:
        assert name in scan_run, name
    assert "y35a_gpu_a306_uc_dryrun=1" not in WF_PATH.read_text()
    assert "y35a_gpu_a306_uc_dryrun" not in host_run


def test_gpu_personality_0013_guards_and_chain(tmp_path):
    patch_text = PATCH_0013.read_text()
    added = "\n".join(line for line in patch_text.splitlines() if line.startswith("+"))
    assert "#if defined(XNU_NATIVE_GPU_A306) && XNU_NATIVE_GPU_A306" in added
    assert "'IOClass'         = QcomGpuA306Device;" in added
    assert "'IOMatchCategory' = QcomGpuA306Device;" in added
    assert "IOAcceleratorES" not in added.split("/*")[0]
    assert "IOGLESBundleName" not in added.split("/*")[0]
    assert "IOPanicPlatformLegacy" not in patch_text.split("--- a/iokit/KernelConfigTables.cpp", 1)[1]

    if shutil.which("git") is None:
        pytest.skip("git not installed")
    (tmp_path / "iokit").mkdir()
    target = tmp_path / "iokit/KernelConfigTables.cpp"
    target.write_text(PRE_0011_FIXTURE)
    # Must fail before 0012
    assert subprocess.run(["git", "apply", "--check", str(PATCH_0013)], cwd=tmp_path,
                          capture_output=True, text=True).returncode != 0
    for patch in (PATCH_0011, PATCH_0012, PATCH_0013, PATCH_0015):
        res = subprocess.run(["git", "apply", str(patch)], cwd=tmp_path,
                             capture_output=True, text=True)
        assert res.returncode == 0, f"{patch.name}: {res.stderr}"
    merged = target.read_text()
    assert merged.index("KimitkAudioNullSinkDevice") < merged.index("KimitkBatteryPowerSource")
    assert merged.index("KimitkBatteryPowerSource") < merged.index("QcomGpuA306Device")
    assert merged.index("QcomGpuA306Device") < merged.index("KimitkCameraRoDevice")
    assert merged.index("KimitkCameraRoDevice") < merged.index("IOPanicPlatform")


def test_gpu_bundle_verify_and_consumer_tamper_rejection(tmp_path):
    arch = tmp_path / "libQcomGpuA306.a"
    arch.write_bytes(b"!<arch>\nfake-gpu-archive-payload")
    sources = BUNDLE.source_closure(ROOT)
    manifest = BUNDLE.build_manifest(
        arch, sources, symbols={"_native_qcom_gpu_a306_stats"},
        producer={"mode": "package"}, repo=ROOT,
    )
    mf = tmp_path / "driver-bundle.json"
    mf.write_text(json.dumps(manifest, indent=2) + "\n")
    res = BUNDLE.verify_bundle(mf, arch, repo=ROOT)
    assert res["ok"] is True

    bad = dict(manifest)
    bad["integration"] = dict(manifest["integration"], io_accelerator_es_enabled=True)
    bad_mf = tmp_path / "bad.json"
    bad_mf.write_text(json.dumps(bad) + "\n")
    with pytest.raises(SystemExit):
        BUNDLE.verify_bundle(bad_mf, arch, repo=ROOT)

    monkey = pytest.MonkeyPatch()
    monkey.setattr(BUILDER, "gpu_archive_defined_symbols", lambda p: {"_native_qcom_gpu_a306_stats"})
    try:
        accepted = BUILDER.validate_gpu_driver_manifest(mf, [arch])
        assert accepted["schema"] == "r208-gpu-a306-bundle-v1"
        assert accepted["archive"]["sha256"] == _sha256(arch)
        with pytest.raises(SystemExit):
            BUILDER.validate_gpu_driver_manifest(bad_mf, [arch])
    finally:
        monkey.undo()


def test_gpu_workflow_contract():
    doc = yaml.safe_load(WF_PATH.read_text())
    assert doc["name"] == "R208 GPU A306 validation"
    assert set(doc["jobs"]) == {"contracts", "gpu-bundle"}
    assert doc["jobs"]["gpu-bundle"]["needs"] == "contracts"
    raw = WF_PATH.read_text()
    assert "macos-15-intel" in raw
    assert "validate_gpu_driver_manifest" in raw
    assert "_native_qcom_gpu_a306_stats" in raw


@pytest.mark.parametrize("std", ["c++11", "c++14", "c++17"])
def test_gpu_host_suite_asan_ubsan(std, tmp_path):
    cxx = shutil.which("clang++")
    if cxx is None:
        pytest.skip("clang++ not available")
    out = tmp_path / f"gpu_host_{std}"
    build = subprocess.run(
        [cxx, f"-std={std}", "-Wall", "-Wextra", "-Werror",
         "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
         f"-I{DRV}", f"-I{MOCK_DIR}",
         str(DRV / "test_qcom_gpu_a306_driver_host.cpp"),
         str(MOCK_DIR / "mock_iokit_host.cpp"),
         str(DRV / "QcomGpuA306Driver.cpp"),
         "-x", "c++", str(DRV / USERCLIENT_CORE),
         "-o", str(out)],
        capture_output=True, text=True, check=False,
    )
    assert build.returncode == 0, build.stderr
    run = subprocess.run([str(out)], cwd=str(DRV), capture_output=True, text=True,
                         check=False, timeout=120)
    assert run.returncode == 0, run.stdout + run.stderr
