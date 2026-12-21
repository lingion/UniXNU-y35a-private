"""W8-3: DisplayBundle producer, CI workflow and native-builder consumer contract."""
import importlib.util
import json
import re
import subprocess
import sys
from pathlib import Path
from unittest import mock

import pytest

ROOT = Path(__file__).resolve().parents[1]


def load(name, rel):
    spec = importlib.util.spec_from_file_location(name, ROOT / rel)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


BUNDLE = load('display_bundle_w83', 'scripts/ci/compile_r208_display_bundle.py')
BUILD = load('build_native_w83', 'scripts/build-xnu-4903-native.py')
WF = (ROOT / '.github/workflows/r208-display-validation.yml').read_text()
NATIVE_WF = (ROOT / '.github/workflows/unixnu-native-build.yml').read_text()
RNB = (ROOT / 'scripts/ci/run_native_build.py').read_text()
CPP = (ROOT / 'drivers/QcomDisplay/NativeDisplay.cpp').read_text()
SURF_CPP = (ROOT / 'drivers/QcomIOSurface/NativeIOSurfaceRoot.cpp').read_text()


def test_exported_symbols_match_native_display_cpp():
    block = re.search(r'extern "C" \{(.*?)\}', CPP, re.S).group(1)
    names = ['_' + n for n in re.findall(r'volatile uint32_t (native_display_\w+)', block)]
    sblock = re.search(r'extern "C" \{(.*?)\}', SURF_CPP, re.S).group(1)
    names = sorted(names + ['_' + n for n in re.findall(r'volatile uint32_t (native_iosurface_\w+)', sblock)])
    assert names == BUNDLE.EXPORTED_SYMBOLS
    assert set(names) == BUILD.DISPLAY_DRIVER_KNOWN_SYMBOLS
    assert BUILD.DISPLAY_DRIVER_BASELINE_SYMBOLS == set(BUNDLE.REQUIRED_SYMBOLS)


def test_compile_subcommand_registered():
    r = subprocess.run([sys.executable, str(ROOT / 'scripts/ci/compile_r208_display_bundle.py'),
                        'compile', '--help'], capture_output=True, text=True)
    assert r.returncode == 0 and '--generated-headers' in r.stdout


def test_workflow_mirrors_input_validation():
    assert 'runs-on: macos-15-intel' in WF
    for needle in ('compile_r208_display_bundle.py compile', 'patch_xnu_host_tools.py',
                   'local-availability.patch', 'AvailabilityVersions-33.200.7',
                   'CTFCONVERT=/usr/bin/true CTFMERGE=/usr/bin/true CTFINSERT=/usr/bin/true',
                   'installhdrs', 'xcrun nm -g -U -j', 'r208-display-bundle-${{ github.run_id }}',
                   'display-out/DisplayBundle', 'validate_display_driver_manifest'):
        assert needle in WF, needle
    for s in BUNDLE.EXPORTED_SYMBOLS:
        assert s in WF


def _bundle(tmp_path, **over):
    a = tmp_path / 'libQcomDisplay.a'
    a.write_bytes(b'!<arch>\nfake')
    m = BUNDLE.build_manifest(a, [], symbols=set(BUNDLE.EXPORTED_SYMBOLS))
    m.update(over)
    p = tmp_path / 'driver-bundle.json'
    p.write_text(json.dumps(m))
    return a, p


def test_consumer_accepts_producer_manifest(tmp_path):
    a, p = _bundle(tmp_path)
    with mock.patch.object(BUILD, 'display_archive_defined_symbols',
                           return_value=set(BUNDLE.EXPORTED_SYMBOLS)):
        data = BUILD.load_display_driver_integration([a], p)
    assert data['effective_required_symbols'] == ['_native_display_started', '_native_iosurface_started']
    assert data['integration']['cli'] == ['--display-driver-archive', '--display-driver-manifest']


def test_consumer_enforces_nm_symbols(tmp_path):
    a, p = _bundle(tmp_path)
    with mock.patch.object(BUILD, 'display_archive_defined_symbols', return_value=set()):
        with pytest.raises(SystemExit, match='does not define'):
            BUILD.validate_display_driver_manifest(p, [a])


@pytest.mark.parametrize('over', [{'integration': {'role': 'touch-input', 'force_load': True}},
                                  {'components': ['QcomTouch']}, {'xnu_commit': 'x'},
                                  {'schema': 'r208-input-bundle-v1'},
                                  {'required_symbols': ['_bogus', '_native_display_started']}])
def test_consumer_rejects_bad_manifest(tmp_path, over):
    a, p = _bundle(tmp_path, **over)
    with mock.patch.object(BUILD, 'display_archive_defined_symbols',
                           return_value=set(BUNDLE.EXPORTED_SYMBOLS)):
        with pytest.raises(SystemExit):
            BUILD.validate_display_driver_manifest(p, [a])


def test_consumer_rejects_tampered_archive(tmp_path):
    a, p = _bundle(tmp_path)
    a.write_bytes(b'!<arch>\nfakX')
    with pytest.raises(SystemExit, match='bytes do not match'):
        BUILD.validate_display_driver_manifest(p, [a])


def test_flag_pairing():
    with pytest.raises(SystemExit):
        BUILD.load_display_driver_integration([Path('/tmp/libQcomDisplay.a')], None)
    with pytest.raises(SystemExit):
        BUILD.load_display_driver_integration([], Path('/tmp/driver-bundle.json'))
    assert BUILD.load_display_driver_integration([], None) is None


def test_audit_kernel():
    m = {'archive': {'sha256': 'x'}, 'effective_required_symbols': ['_native_display_started'],
         'required_symbols': ['_native_display_started']}
    ok = subprocess.CompletedProcess([], 0, '_native_display_started\n', '')
    with mock.patch.object(BUILD.subprocess, 'run', return_value=ok):
        assert BUILD.audit_display_driver_kernel(Path('/k'), m)['status'] == 'passed'
    bad = subprocess.CompletedProcess([], 0, '', '')
    with mock.patch.object(BUILD.subprocess, 'run', return_value=bad):
        with pytest.raises(SystemExit):
            BUILD.audit_display_driver_kernel(Path('/k'), m)


def test_run_native_build_display_wiring():
    assert '"--display-driver-archive", type=Path, action="append"' in RNB
    assert '--display-driver-* given but manifest has no display_driver_artifact block' in RNB
    assert 'command.extend(["--display-driver-archive"' in RNB
    assert 'command.extend(["--display-driver-manifest"' in RNB


def test_native_workflow_display_is_optional():
    assert "m.get('display_driver_artifact') is not None" in NATIVE_WF
    assert '$DS_SHA' in NATIVE_WF and '$DS_DIGEST' in NATIVE_WF and '.expired == false' in NATIVE_WF
    assert NATIVE_WF.count('${DISPLAY_DRIVER_ARCHIVE:+--display-driver-archive "$DISPLAY_DRIVER_ARCHIVE"}') == 2
    assert NATIVE_WF.count('${DISPLAY_DRIVER_MANIFEST:+--display-driver-manifest "$DISPLAY_DRIVER_MANIFEST"}') == 2


def test_frozen_manifests_have_no_display_driver():
    # r208-ios12-bringup-v2 (W10-2) is the first manifest that binds a display bundle;
    # v3 (Commit E-2) inherits v2's display pin; v4 pins the E-2 Display+IOSurface bundle;
    # v5 (W14-1), v6 (W15-1b), v7 (W18-2), v8 (W19-1), v9 (W21-1), and v10 (Commit E-9) inherit v4's pin unchanged;
    # v11 (W27-4) pins the d61bfdae Display+IOSurface bundle (run 50009528699).
    pinned = {'native-build-manifest.r208-ios12-bringup-v2.json',
              'native-build-manifest.r208-ios12-bringup-v3.json',
              'native-build-manifest.r208-ios12-bringup-v4.json',
              'native-build-manifest.r208-ios12-bringup-v5.json',
              'native-build-manifest.r208-ios12-bringup-v6.json',
              'native-build-manifest.r208-ios12-bringup-v7.json',
              'native-build-manifest.r208-ios12-bringup-v8.json',
              'native-build-manifest.r208-ios12-bringup-v9.json',
              'native-build-manifest.r208-ios12-bringup-v10.json',
              'native-build-manifest.r208-ios12-bringup-v11.json',
              'native-build-manifest.r208-ios12-bringup-v12.json',
              'native-build-manifest.r208-ios12-bringup-v13.json',
              'native-build-manifest.r208-ios12-bringup-v14.json',
              'native-build-manifest.r208-ios12-bringup-v15.json',
              'native-build-manifest.r208-ios12-bringup-v16.json',
              'native-build-manifest.r208-ios12-bringup-v17.json',
              'native-build-manifest.r208-ios12-bringup-v18.json',
              'native-build-manifest.r208-ios12-bringup-v19.json',
              'native-build-manifest.r208-ios12-bringup-v20.json',
              'native-build-manifest.r208-ios12-bringup-v21.json',
              'native-build-manifest.r208-ios12-bringup-v22.json',
              'native-build-manifest.r208-ios12-bringup-v23.json',
              'native-build-manifest.r208-ios12-bringup-v24.json',
              'native-build-manifest.r208-ios12-bringup-v25.json',
              'native-build-manifest.r208-ios12-bringup-v26.json',
              'native-build-manifest.r208-ios12-bringup-v27.json',
              'native-build-manifest.r208-ios12-bringup-v28.json',
              'native-build-manifest.r208-ios12-bringup-v29.json',
              'native-build-manifest.r208-ios12-bringup-v30.json',
              'native-build-manifest.r208-ios12-bringup-v31.json',
              'native-build-manifest.r208-ios12-bringup-v32.json',
              'native-build-manifest.r208-ios12-bringup-v33.json',
              'native-build-manifest.r208-ios12-bringup-v34.json',
              'native-build-manifest.r208-ios12-bringup-v35.json',
              'native-build-manifest.r208-ios12-bringup-v36.json',
              'native-build-manifest.r208-ios12-bringup-v37.json',
              'native-build-manifest.r208-ios12-bringup-v38.json',
              'native-build-manifest.r208-ios12-bringup-v39.json',
              'native-build-manifest.r208-ios12-bringup-v40.json',
              'native-build-manifest.r208-ios12-bringup-v41.json',
              'native-build-manifest.r208-ios12-bringup-v42.json',
              'native-build-manifest.r208-ios12-bringup-v43.json',
              'native-build-manifest.r208-ios12-bringup-v44.json',
              'native-build-manifest.r208-ios12-bringup-v45.json',
              'native-build-manifest.r208-ios12-bringup-v46.json',
              'native-build-manifest.r208-ios12-bringup-v47.json',
              'native-build-manifest.r208-ios12-bringup-v48.json',
              'native-build-manifest.r208-ios12-bringup-v49.json'}
    for f in (ROOT / 'ci').glob('native-build-manifest.r208*.json'):
        if f.name in pinned:
            continue
        assert 'display_driver_artifact' not in json.loads(f.read_text()), f.name
