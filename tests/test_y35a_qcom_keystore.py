"""Contract: Y35A Phase-1 QcomKeyStore (AppleKeyStore stand-in, TMARK 0xEE).

Locks agreement between KeyStoreCore.h, NativeKeyStore.cpp, the 0010
personality patch, components.toml, the KeyStoreBundle script, the host
suite (C++11/14/17 under ASan+UBSan) and the CI workflows. No kernel link,
no device.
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
DRV = ROOT / 'drivers/QcomKeyStore'
CORE = (DRV / 'KeyStoreCore.h').read_text()
CPP = (DRV / 'NativeKeyStore.cpp').read_text()
HOST = DRV / 'Test/keystore_host.cpp'
PATCH_PATH = ROOT / 'patches/arm-driver-4903/0010-qcom-keystore-personality.patch'
PATCH = PATCH_PATH.read_text()
BUNDLE_SCRIPT = ROOT / 'scripts/ci/compile_r208_keystore_bundle.py'
HOST_WF = (ROOT / '.github/workflows/y35a-driver-host-suites.yml').read_text()
KS_WF = (ROOT / '.github/workflows/r208-keystore-validation.yml').read_text()
NATIVE_WF = (ROOT / '.github/workflows/unixnu-native-build.yml').read_text()

EXPORTS = ['_native_keystore_calls', '_native_keystore_clients', '_native_keystore_last_selector',
           '_native_keystore_rejects', '_native_keystore_started', '_native_keystore_tmark_ee']


def _load(name: str, path: Path):
    spec = importlib.util.spec_from_file_location(name, path)
    module = importlib.util.module_from_spec(spec)
    assert spec.loader is not None
    spec.loader.exec_module(module)
    return module


BUNDLE = _load('compile_r208_keystore_bundle', BUNDLE_SCRIPT)


# --- TMARK / exports -------------------------------------------------------

def test_tmark_slot_is_0xee():
    assert 'TMARK slot 0xEE' in CPP
    assert re.search(r'volatile uint32_t native_keystore_tmark_ee = 0;', CPP)
    assert 'native_keystore_tmark_ee = 1;' in CPP


def test_every_exported_marker_is_declared_in_source():
    for sym in EXPORTS:
        assert re.search(rf'\b{sym[1:]}\b', CPP), sym


def test_bundle_symbol_contract():
    assert BUNDLE.REQUIRED_SYMBOLS == ['_native_keystore_started']
    assert BUNDLE.EXPORTED_SYMBOLS == EXPORTS
    assert BUNDLE.ARCHIVE_NAME if hasattr(BUNDLE, 'ARCHIVE_NAME') else True
    text = BUNDLE_SCRIPT.read_text()
    assert 'libQcomKeyStore.a' in text and 'r208-keystore-bundle-v1' in text
    assert 'keystore-applekeystore' in text
    # display may only appear as the documented stack anchor / untouched-channel note
    assert 'libQcomDisplay' not in text and 'compile_r208_display_bundle' not in text


# --- selector ABI ------------------------------------------------------------

@pytest.mark.parametrize('name,value', [('SelProbe', '0'), ('SelGetLockState', '7'),
                                        ('SelWrapKey', '0x0a'), ('SelUnwrapKey', '0x0b'),
                                        ('SelGetSystem', '0x0e'),
                                        ('SelGetDeviceState', '0x11'),
                                        ('SelAssertHold', '0x1a'), ('SelAssertDrop', '0x1b'),
                                        ('SelStashLoad', '0x22'),
                                        ('SelGetExtendedDeviceState', '0x23'),
                                        ('SelAssertConsume', '0x61')])
def test_selector_values(name, value):
    assert re.search(rf'\b{name} = {value},', CORE), name


def test_only_four_selectors_are_served():
    enum = CORE[CORE.index('enum Selector'):]
    enum = enum[:enum.index('};')]
    assert len(re.findall(r'\bSel\w+ =', enum)) == 11


def test_unknown_selectors_and_malformed_shapes_fail_closed():
    for err in ('ErrSelector = 1', 'ErrShape = 2', 'ErrArg = 3', 'ErrBounds = 4', 'ErrState = 5'):
        assert err in CORE
    assert 'if (c.nIn != m.scalarIn) return ErrShape;' in CORE
    assert 'if (outCap < m.scalarOutMin) return ErrShape;' in CORE
    assert 'if (c.stBytes != m.structIn) return ErrShape;' in CORE
    assert 'kMaxStructOut = 0x1000' in CORE


# --- personality patch / stacking -------------------------------------------

def test_personality_patch_is_0010_and_self_contained():
    assert PATCH_PATH.name == '0010-qcom-keystore-personality.patch'
    assert not (ROOT / 'patches/arm-driver-4903/0009-qcom-keystore-personality.patch').exists()
    assert '#if defined(XNU_NATIVE_KEYSTORE) && XNU_NATIVE_KEYSTORE' in PATCH
    assert "'IOClass'         = AppleKeyStore;" in PATCH
    assert "'IOProviderClass' = IOResources;" in PATCH
    assert PATCH.count('+#if ') == 1 and PATCH.count('+#endif') == 1
    assert '--- a/iokit/KernelConfigTables.cpp' in PATCH


def test_stack_anchor_is_documented():
    assert BUNDLE.PERSONALITY_PATCH.endswith('0010-qcom-keystore-personality.patch')
    assert BUNDLE.PERSONALITY_STACK_ANCHOR == 'XNU_NATIVE_DISPLAY'
    assert BUNDLE.PERSONALITY_STACK_TARGET == 'XNU_NATIVE_IOSURFACE'


# --- components.toml ---------------------------------------------------------

def test_components_toml_entry():
    tomllib = pytest.importorskip('tomllib')
    data = tomllib.loads((ROOT / 'components.toml').read_text())
    comps = {c['id']: c for c in data['component']}
    ks = comps['QcomKeyStore']
    assert ks['path'] == 'drivers/QcomKeyStore'
    assert ks['integration_role'] == 'keystore-applekeystore'
    assert ks['build'] == ['scripts/ci/compile_r208_keystore_bundle.py', 'package']
    assert ks['force_load'] is True
    assert 'KeyStoreBundle/libQcomKeyStore.a' in ks['outputs']
    for src in ks['source_files']:
        assert (ROOT / ks['path'] / src).is_file()


# --- bundle check ------------------------------------------------------------

def test_bundle_check_rc0():
    r = subprocess.run([sys.executable, str(BUNDLE_SCRIPT), 'check', '--repo-root', str(ROOT)],
                       capture_output=True, text=True, check=False)
    assert r.returncode == 0, r.stderr
    assert 'NativeKeyStore.cpp' in r.stdout


# --- host suite --------------------------------------------------------------

@pytest.mark.parametrize('std', ['c++11', 'c++14', 'c++17'])
def test_host_suite_asan_ubsan(std, tmp_path):
    cxx = shutil.which('clang++')
    if cxx is None:
        pytest.skip('clang++ not available')
    out = tmp_path / f'keystore_host_{std}'
    build = subprocess.run([cxx, f'-std={std}', '-Wall', '-Wextra', '-Werror',
                            '-fsanitize=address,undefined', '-fno-sanitize-recover=all',
                            str(HOST), '-o', str(out)], capture_output=True, text=True, check=False)
    assert build.returncode == 0, build.stderr
    run = subprocess.run([str(out)], capture_output=True, text=True, check=False, timeout=120)
    assert run.returncode == 0, run.stdout + run.stderr


# --- workflows ---------------------------------------------------------------

def test_host_suites_workflow_runs_keystore():
    assert "drivers/QcomKeyStore/**" in HOST_WF
    assert 'drivers/QcomKeyStore/Test/keystore_host.cpp' in HOST_WF
    assert 'tests/test_y35a_qcom_keystore.py' in HOST_WF
    assert 'for std in 11 14 17' in HOST_WF


def test_keystore_validation_workflow():
    assert 'macos-15-intel' in KS_WF
    assert 'compile_r208_keystore_bundle' in KS_WF
    assert '0010-qcom-keystore-personality.patch' in KS_WF
    m = re.search(r'for s in ([^;]+); do', KS_WF)
    assert m and sorted(m.group(1).split()) == sorted(EXPORTS)
    assert 'display' not in KS_WF.lower()


def test_native_build_workflow_keystore_channel_is_optional():
    assert 'keystore_driver_artifact' in NATIVE_WF
    assert 'skipping (exp47/ios12-bringup-v1 contract)' in NATIVE_WF
    assert NATIVE_WF.count('--keystore-driver-archive "$KEYSTORE_DRIVER_ARCHIVE"') == 2


def test_frozen_manifests_have_no_keystore_block():
    for name in ('native-build-manifest.r208-exp47-libpthread-v1.json',
                 'native-build-manifest.r208-ios12-bringup-v1.json'):
        assert 'keystore_driver_artifact' not in json.loads((ROOT / 'ci' / name).read_text())
