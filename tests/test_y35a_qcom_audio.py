"""Contract: Y35A QcomAudio null-sink v3 + IOKit shell (AudioBundle, TMARK 0xE0).

Locks agreement between QcomAudioNullSinkV3.{h,cpp}, QcomAudioNullSinkDriver.{h,cpp},
the 0011 personality patch, components.toml, build_arm_driver_4903.py,
compile_r208_audio_bundle.py, both host suites (C++11/14/17 under ASan+UBSan),
and CI workflows. No kernel link, no device.
"""
from __future__ import annotations

import importlib.util
import json
from pathlib import Path
import re
import shutil
import subprocess
import sys

import pytest

ROOT = Path(__file__).resolve().parents[1]
DRV = ROOT / 'drivers/QcomAudio'
DRV_CPP = (DRV / 'QcomAudioNullSinkDriver.cpp').read_text()
DRV_H = (DRV / 'QcomAudioNullSinkDriver.h').read_text()
V3_HOST = DRV / 'Test/test_qcom_audio_nullsink_v3_host.cpp'
DRV_HOST = DRV / 'Test/test_qcom_audio_nullsink_driver_host.cpp'
MOCK_DIR = DRV / 'Test/mock_iokit'
PATCH_PATH = ROOT / 'patches/arm-driver-4903/0011-qcom-audio-personality.patch'
PATCH = PATCH_PATH.read_text()
BUNDLE_SCRIPT = ROOT / 'scripts/ci/compile_r208_audio_bundle.py'
AUDIO_WF = (ROOT / '.github/workflows/r208-audio-validation.yml').read_text()
NATIVE_WF = (ROOT / '.github/workflows/unixnu-native-build.yml').read_text()

EXPORTS = ['_native_qcom_audio_stats']


def _load(name: str, path: Path):
    spec = importlib.util.spec_from_file_location(name, path)
    module = importlib.util.module_from_spec(spec)
    assert spec.loader is not None
    spec.loader.exec_module(module)
    return module


BUNDLE = _load('compile_r208_audio_bundle', BUNDLE_SCRIPT)
BUILDER = _load('build_arm_driver_4903', ROOT / 'scripts/y35a/build_arm_driver_4903.py')


def test_exported_symbol_and_xnu_compat():
    assert 'native_qcom_audio_stats' in DRV_H
    assert 'native_qcom_audio_stats = {};' in DRV_CPP
    # XNU 4903 OSString has no withCStringLen.
    assert 'OSString::withCStringLen' not in DRV_CPP
    assert 'withCStringLen' not in (MOCK_DIR / 'libkern/c++/OSString.h').read_text()
    assert 'y35a_audio_nullsink' in DRV_CPP


def test_bundle_symbol_contract():
    assert BUNDLE.REQUIRED_SYMBOLS == EXPORTS
    assert BUNDLE.EXPORTED_SYMBOLS == EXPORTS
    assert BUNDLE.ARCHIVE_NAME == 'libQcomAudio.a'
    assert BUNDLE.SCHEMA == 'r208-audio-bundle-v1'
    assert BUNDLE.ROLE == 'audio-null-sink'
    assert list(BUNDLE.COMPILE_SOURCES) == [
        'drivers/QcomAudio/QcomAudioNullSinkDriver.cpp',
        'drivers/QcomAudio/QcomAudioNullSinkV3.cpp',
    ]


def test_build_arm_driver_4903_qcom_audio_branches():
    assert 'QcomAudio' in BUILDER.COMPONENT_SOURCES
    assert BUILDER.component_entry_source('QcomAudio') == 'QcomAudioNullSinkDriver.cpp'
    assert BUILDER.component_support_sources('QcomAudio') == []
    assert BUILDER.component_patches('QcomAudio') == []
    assert BUILDER.component_personality_patch('QcomAudio') == PATCH_PATH
    assert BUILDER.component_defines('QcomAudio') == ['-DXNU_NATIVE_AUDIO=1']
    assert BUILDER.component_integration('QcomAudio')['role'] == 'audio-null-sink'
    assert BUILDER.component_integration('QcomAudio')['force_load'] is True


def test_personality_patch_is_0011_and_matches_driver_class():
    assert PATCH_PATH.name == '0011-qcom-audio-personality.patch'
    assert '#if defined(XNU_NATIVE_AUDIO) && XNU_NATIVE_AUDIO' in PATCH
    assert "'IOClass'         = KimitkAudioNullSinkDevice;" in PATCH
    assert "'IOProviderClass' = IOResources;" in PATCH
    assert "'IOMatchCategory' = IOAudio2Device;" in PATCH
    assert PATCH.count('+#if ') == 1 and PATCH.count('+#endif') == 1
    assert '--- a/iokit/KernelConfigTables.cpp' in PATCH
    assert BUNDLE.PERSONALITY_PATCH.endswith('0011-qcom-audio-personality.patch')
    assert BUNDLE.PERSONALITY_STACK_ANCHOR == 'XNU_NATIVE_KEYSTORE'


def test_components_toml_entry():
    tomllib = pytest.importorskip('tomllib')
    data = tomllib.loads((ROOT / 'components.toml').read_text())
    comps = {c['id']: c for c in data['component']}
    au = comps['QcomAudio']
    assert au['path'] == 'drivers/QcomAudio'
    assert au['integration_role'] == 'audio-null-sink'
    assert au['build'] == ['scripts/ci/compile_r208_audio_bundle.py', 'package']
    assert au['force_load'] is True
    assert 'AudioBundle/libQcomAudio.a' in au['outputs']
    for src in au['source_files']:
        assert (ROOT / au['path'] / src).is_file()


def test_bundle_check_rc0():
    r = subprocess.run([sys.executable, str(BUNDLE_SCRIPT), 'check', '--repo-root', str(ROOT)],
                       capture_output=True, text=True, check=False)
    assert r.returncode == 0, r.stderr
    assert 'QcomAudioNullSinkDriver.cpp' in r.stdout
    assert 'QcomAudioNullSinkV3.cpp' in r.stdout


@pytest.mark.parametrize('std', ['c++11', 'c++14', 'c++17'])
def test_v3_host_suite_asan_ubsan(std, tmp_path):
    cxx = shutil.which('clang++')
    if cxx is None:
        pytest.skip('clang++ not available')
    out = tmp_path / f'audio_v3_host_{std}'
    build = subprocess.run(
        [cxx, f'-std={std}', '-Wall', '-Wextra', '-Werror',
         '-fsanitize=address,undefined', '-fno-sanitize-recover=all',
         f'-I{DRV}', str(V3_HOST), str(DRV / 'QcomAudioNullSinkV3.cpp'),
         '-o', str(out)],
        capture_output=True, text=True, check=False,
    )
    assert build.returncode == 0, build.stderr
    run = subprocess.run([str(out)], cwd=str(DRV), capture_output=True, text=True,
                         check=False, timeout=120)
    assert run.returncode == 0, run.stdout + run.stderr


@pytest.mark.parametrize('std', ['c++11', 'c++14', 'c++17'])
def test_driver_shell_host_suite_asan_ubsan(std, tmp_path):
    cxx = shutil.which('clang++')
    if cxx is None:
        pytest.skip('clang++ not available')
    out = tmp_path / f'audio_driver_host_{std}'
    build = subprocess.run(
        [cxx, f'-std={std}', '-Wall', '-Wextra', '-Werror',
         '-fsanitize=address,undefined', '-fno-sanitize-recover=all',
         f'-I{DRV}', f'-I{MOCK_DIR}',
         str(DRV_HOST), str(MOCK_DIR / 'mock_iokit_host.cpp'),
         str(DRV / 'QcomAudioNullSinkDriver.cpp'),
         str(DRV / 'QcomAudioNullSinkV3.cpp'),
         '-o', str(out)],
        capture_output=True, text=True, check=False,
    )
    assert build.returncode == 0, build.stderr
    run = subprocess.run([str(out)], capture_output=True, text=True,
                         check=False, timeout=120)
    assert run.returncode == 0, run.stdout + run.stderr


def test_audio_validation_workflow():
    assert 'macos-15-intel' in AUDIO_WF
    assert 'compile_r208_audio_bundle.py' in AUDIO_WF
    assert '0011-qcom-audio-personality.patch' in AUDIO_WF
    m = re.search(r'for s in ([^;]+); do', AUDIO_WF)
    assert m and sorted(m.group(1).split()) == sorted(EXPORTS)


def test_native_build_workflow_audio_channel_is_optional():
    assert 'audio_driver_artifact' in NATIVE_WF
    assert NATIVE_WF.count('--audio-driver-archive "$AUDIO_DRIVER_ARCHIVE"') == 2


def test_frozen_manifests_have_no_audio_block():
    for name in ('native-build-manifest.r208-ios12-bringup-v134-unified.json',
                 'native-build-manifest.r208-ios12-bringup-v135-unified.json'):
        assert 'audio_driver_artifact' not in json.loads((ROOT / 'ci' / name).read_text())
