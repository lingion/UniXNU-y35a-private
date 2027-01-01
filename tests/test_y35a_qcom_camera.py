"""Contract tests for the v138 QcomCamera channel (CameraBundle + 0015 personality)."""
from __future__ import annotations

import hashlib
import importlib.util
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys

import pytest
import yaml

ROOT = Path(__file__).resolve().parents[1]
DRV = ROOT / "drivers/QcomCamera"
DRV_H = DRV / "QcomCameraDriver.h"
DRV_CPP = DRV / "QcomCameraDriver.cpp"
MOCK_DIR = DRV / "mock_iokit"
PATCH_0011 = ROOT / "patches/arm-driver-4903/0011-qcom-audio-personality.patch"
PATCH_0012 = ROOT / "patches/xnu/0012-qcom-battery-personality.patch"
PATCH_0013 = ROOT / "patches/xnu/0013-qcom-gpu-a306-personality.patch"
PATCH_0015 = ROOT / "patches/xnu/0015-qcom-camera-personality.patch"
BUNDLE_SCRIPT = ROOT / "scripts/ci/compile_r208_camera_bundle.py"
WF_PATH = ROOT / ".github/workflows/r208-camera-validation.yml"
BUILDER_PATH = ROOT / "scripts/build-xnu-4903-native.py"

CAMERA_FILES = [
    "QcomCameraDriver.cpp",
    "QcomCameraDriver.h",
    "y35a_camss_cci_ro_probe_v1.h",
    "y35a_camera_cci_sensor_scan_v1.h",
    "y35a_camera_isp_config_core_v1.h",
    "y35a_camera_vfe_rdi_buf_core_v1.h",
    "y35a_cam_ro_paddr_window_v1.h",
    "y35a_cmdline_bitmap_v1.h",
    "y35a_camera_stage2_sensor_id_spec_v1.h",
]
FORBIDDEN_TOKENS = [
    "writel", "readl", "mmio_write", "i2c_write", "malloc", "calloc",
    "realloc", "mmap", "asm(", "__asm", "ml_io_map",
]
# The read-only window binder is the single source that declares and calls
# the ml_io_map read hook: one extern declaration plus the two window calls.
WINDOW_HEADER = "y35a_cam_ro_paddr_window_v1.h"
ML_IO_MAP_COUNT_IN_WINDOW = 3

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


BUNDLE = _load("compile_r208_camera_bundle", BUNDLE_SCRIPT)
BUILDER = _load("build_xnu_4903_native_cam", BUILDER_PATH)


def test_camera_source_closure_and_xnu_4903_compat():
    r = subprocess.run(
        [sys.executable, str(BUNDLE_SCRIPT), "check", "--repo-root", str(ROOT)],
        capture_output=True, text=True, check=False,
    )
    assert r.returncode == 0, r.stderr
    entries = json.loads(r.stdout)
    assert len(entries) == len(CAMERA_FILES) + 1
    assert 'const char kBootArgName[] = "y35a_cam_ro";' in DRV_CPP.read_text()
    assert "OSDynamicCast<" not in DRV_CPP.read_text()
    assert "OSString::withCStringLen" not in DRV_CPP.read_text()
    assert "class KimitkCameraRoDevice : public IOService" in DRV_H.read_text()
    assert "native_qcom_camera_stats" in DRV_CPP.read_text()


def test_camera_zero_mmio_write_and_allowlist():
    for name in CAMERA_FILES:
        code = _strip_comments((DRV / name).read_text())
        for tok in FORBIDDEN_TOKENS:
            if name == WINDOW_HEADER and tok == "ml_io_map":
                continue
            assert tok not in code, f"forbidden token {tok!r} in {name}"
        assert re.search(r"(^|[^A-Za-z_])volatile([^A-Za-z_]|$)", code) is None, name
    window_code = _strip_comments((DRV / WINDOW_HEADER).read_text())
    assert window_code.count("ml_io_map") == ML_IO_MAP_COUNT_IN_WINDOW
    assert "_ml_io_map" in BUNDLE.ALLOWED_UNDEFINED_PREFIXES
    for sym in ("___stack_chk_fail", "___stack_chk_guard", "_IOLock", "_IOLog"):
        assert sym in BUNDLE.ALLOWED_UNDEFINED_PREFIXES
    assert BUNDLE.PERSONALITY_STACK_ANCHOR == "XNU_NATIVE_GPU_A306"


def test_camera_personality_0015_chains_after_0013(tmp_path):
    patch_text = PATCH_0015.read_text()
    added = "\n".join(line for line in patch_text.splitlines() if line.startswith("+"))
    assert "#if defined(XNU_NATIVE_CAMERA) && XNU_NATIVE_CAMERA" in added
    assert "'IOClass'         = KimitkCameraRoDevice;" in added
    assert "'IOMatchCategory' = KimitkCameraRoDevice;" in added
    assert "IOPanicPlatformLegacy" not in patch_text.split("--- a/iokit/KernelConfigTables.cpp", 1)[1]

    if shutil.which("git") is None:
        pytest.skip("git not installed")
    (tmp_path / "iokit").mkdir()
    target = tmp_path / "iokit/KernelConfigTables.cpp"
    target.write_text(PRE_0011_FIXTURE)
    assert subprocess.run(["git", "apply", "--check", str(PATCH_0015)], cwd=tmp_path,
                          capture_output=True, text=True).returncode != 0
    for patch in (PATCH_0011, PATCH_0012, PATCH_0013, PATCH_0015):
        res = subprocess.run(["git", "apply", str(patch)], cwd=tmp_path,
                             capture_output=True, text=True)
        assert res.returncode == 0, f"{patch.name}: {res.stderr}"


def test_camera_bundle_verify_and_consumer_tamper_rejection(tmp_path):
    arch = tmp_path / "libQcomCamera.a"
    arch.write_bytes(b"!<arch>\nfake-cam-archive-payload")
    sources = BUNDLE.source_closure(ROOT)
    manifest = BUNDLE.build_manifest(
        arch, sources, symbols={"_native_qcom_camera_stats"},
        producer={"mode": "package"}, repo=ROOT,
    )
    mf = tmp_path / "driver-bundle.json"
    mf.write_text(json.dumps(manifest, indent=2) + "\n")
    res = BUNDLE.verify_bundle(mf, arch, repo=ROOT)
    assert res["ok"] is True

    bad = dict(manifest)
    bad["integration"] = dict(manifest["integration"], zero_mmio_write=False)
    bad_mf = tmp_path / "bad.json"
    bad_mf.write_text(json.dumps(bad) + "\n")
    with pytest.raises(SystemExit):
        BUNDLE.verify_bundle(bad_mf, arch, repo=ROOT)

    monkey = pytest.MonkeyPatch()
    monkey.setattr(BUILDER, "camera_archive_defined_symbols", lambda p: {"_native_qcom_camera_stats"})
    try:
        accepted = BUILDER.validate_camera_driver_manifest(mf, [arch])
        assert accepted["schema"] == "r208-camera-bundle-v1"
        assert accepted["archive"]["sha256"] == _sha256(arch)
        with pytest.raises(SystemExit):
            BUILDER.validate_camera_driver_manifest(bad_mf, [arch])
    finally:
        monkey.undo()


def test_camera_workflow_contract():
    doc = yaml.safe_load(WF_PATH.read_text())
    assert doc["name"] == "R208 camera validation"
    assert set(doc["jobs"]) == {"contracts", "camera-bundle"}
    assert doc["jobs"]["camera-bundle"]["needs"] == "contracts"
    raw = WF_PATH.read_text()
    assert "macos-15-intel" in raw
    assert "validate_camera_driver_manifest" in raw
    assert "_native_qcom_camera_stats" in raw


def _token_scan_step() -> str:
    doc = yaml.safe_load(WF_PATH.read_text())
    step = next(s for s in doc["jobs"]["contracts"]["steps"]
                if s.get("name") == "Camera zero-MMIO/I2C-write token scan (code only)")
    return step["run"]


def test_camera_workflow_token_scan_covers_window_header(tmp_path):
    script = _token_scan_step()
    listed = re.search(r"for f in ([^;]+); do", script).group(1).split()
    assert set(listed) == set(CAMERA_FILES), listed
    assert WINDOW_HEADER in listed
    assert f'[ "$f" = {WINDOW_HEADER} ]' in script
    assert f'[ "$n" != "{ML_IO_MAP_COUNT_IN_WINDOW}" ]' in script

    env = dict(os.environ, RUNNER_TEMP=str(tmp_path), GITHUB_WORKSPACE=str(ROOT))
    res = subprocess.run(["bash", "-c", script], cwd=ROOT, env=env,
                         capture_output=True, text=True, check=False)
    assert res.returncode == 0, res.stdout + res.stderr
    assert (tmp_path / f"{WINDOW_HEADER}.code").is_file()


def test_camera_source_closure_includes_window_header():
    entries = BUNDLE.source_closure(ROOT)
    paths = [e["path"] for e in entries]
    assert len(paths) == len(CAMERA_FILES) + 1
    for name in CAMERA_FILES:
        assert f"drivers/QcomCamera/{name}" in paths, name
    window = next(e for e in entries if e["path"].endswith(WINDOW_HEADER))
    assert window["component"] == "QcomCamera"
    assert window["sha256"] == _sha256(DRV / WINDOW_HEADER)
    assert window["size"] == (DRV / WINDOW_HEADER).stat().st_size
    assert list(BUNDLE.COMPONENTS["QcomCamera"]["files"]) == [
        f"drivers/QcomCamera/{name}" for name in CAMERA_FILES
    ]
    arm_builder = _load("build_arm_driver_4903_cam",
                        ROOT / "scripts/y35a/build_arm_driver_4903.py")
    assert tuple(arm_builder.COMPONENT_SOURCES["QcomCamera"]) == tuple(CAMERA_FILES)


@pytest.mark.parametrize("std", ["c++11", "c++14", "c++17"])
def test_camera_host_suite_asan_ubsan(std, tmp_path):
    cxx = shutil.which("clang++")
    if cxx is None:
        pytest.skip("clang++ not available")
    out = tmp_path / f"cam_host_{std}"
    build = subprocess.run(
        [cxx, f"-std={std}", "-Wall", "-Wextra", "-Werror",
         "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
         f"-I{DRV}", f"-I{MOCK_DIR}",
         str(DRV / "test_qcom_camera_driver_host.cpp"),
         str(MOCK_DIR / "mock_iokit_host.cpp"),
         str(DRV / "QcomCameraDriver.cpp"),
         "-o", str(out)],
        capture_output=True, text=True, check=False,
    )
    assert build.returncode == 0, build.stderr
    run = subprocess.run(
        [str(out), str(DRV_H), str(DRV_CPP)],
        capture_output=True, text=True, check=False, timeout=120,
    )
    assert run.returncode == 0, run.stdout + run.stderr


STAGE2_HEADER = "y35a_camera_stage2_sensor_id_spec_v1.h"


def test_camera_stage2_metadata_header_is_io_free():
    code = _strip_comments((DRV / STAGE2_HEADER).read_text())
    for tok in FORBIDDEN_TOKENS:
        assert tok not in code, f"forbidden token {tok!r} in {STAGE2_HEADER}"
    assert re.search(r"(^|[^A-Za-z_])volatile([^A-Za-z_]|$)", code) is None
    assert "(*" not in code
    for token in ("IOKit", "IOMemoryMap", "IOInterruptEventSource",
                  "registerInterrupt", "IODeviceTree", "reinterpret_cast",
                  "write32", "writel", "mmio_write", "i2c_write", "ml_io_map"):
        assert token not in code, token
    assert code.count("static inline") == 11


def test_camera_stage2_metadata_constants_are_zero():
    src = (DRV / STAGE2_HEADER).read_text()
    for name in ("Y35A_CAM2_SENSOR_VERIFIED", "Y35A_CAM2_CCI_CLK_READY",
                 "Y35A_CAM2_SENSOR_POWER_READY", "Y35A_CAM2_DT_VERIFIED"):
        assert f"#define {name} 0u" in src, name
    assert "Y35A_CAM2_GATE_REFUSED ((int)-2501)" in src
    assert "#define Y35A_CAM2_MCLK_HZ 0x16c6140u" in src
    assert '#define Y35A_CAM2_CCI_PA 0x01b0c000u' in src


def test_camera_stage2_device_properties_contract():
    cpp = _strip_comments(DRV_CPP.read_text())
    for prop in ("y35a-cam-stage2-sensor-count", "y35a-cam-stage2-vreg-count",
                 "y35a-cam-stage2-gpio-count", "y35a-cam-stage2-pwrseq-count",
                 "y35a-cam-stage2-pinctrl-count", "y35a-cam-stage2-regulator-count",
                 "y35a-cam-stage2-gdsc-count", "y35a-cam-stage2-subnode-count",
                 "y35a-cam-stage2-pinctrl-group-count",
                 "y35a-cam-stage2-cci-timing-count", "y35a-cam-stage2-verified",
                 "y35a-cam-stage2-gate-open", "y35a-cam-stage2-gate-rc",
                 "y35a-cam-stage2-provenance"):
        assert f'"{prop}"' in cpp, prop
    assert 'setProperty("y35a-cam-stage2-provenance", kProvenanceTag)' in cpp
