"""Exercise the actual Camera mapper, driver, and prior-power proof checks."""
from pathlib import Path
import os
import shutil
import subprocess

import pytest

ROOT = Path(__file__).resolve().parents[1]
DRV = ROOT / 'drivers/QcomCamera'
CASES = ROOT / 'tests/camera_power_clock_guard'


def build_and_run(tmp_path, source, language='c++17', driver=False, include=None, expected=0):
    compiler = shutil.which('clang' if language == 'c11' else 'clang++')
    if compiler is None:
        pytest.skip('clang is unavailable')
    out = tmp_path / 'guard-host'
    command = [compiler, '-std=' + language, '-Wall', '-Wextra', '-Werror',
               '-pedantic', '-fsanitize=address,undefined',
               '-fno-sanitize-recover=all', '-g']
    if language != 'c11' and source.suffix == '.c':
        command += ['-x', 'c++']
    if include is not None:
        command += ['-I' + str(include)]
    if source.name == 'test_camera_window_guard.cpp':
        command += ['-I' + str(CASES / 'stubs')]
    command += ['-I' + str(DRV), '-I' + str(DRV / 'mock_iokit'), str(source)]
    if driver:
        command += [str(DRV / 'QcomCameraDriver.cpp'),
                    str(DRV / 'mock_iokit/mock_iokit_host.cpp')]
    command += ['-o', str(out)]
    result = subprocess.run(command, capture_output=True, text=True, check=False)
    assert result.returncode == 0, result.stdout + result.stderr
    env = dict(os.environ, ASAN_OPTIONS='detect_leaks=0:halt_on_error=1',
               UBSAN_OPTIONS='halt_on_error=1:print_stacktrace=1')
    result = subprocess.run([str(out)], env=env, capture_output=True, text=True, check=False)
    assert result.returncode == expected, result.stdout + result.stderr
    return result.stdout


@pytest.mark.parametrize('case', ['unclocked_regression', 'window_guard', 'driver_guard'])
def test_camera_default_denial_and_proof_revocation(case, tmp_path):
    output = build_and_run(tmp_path, CASES / ('test_camera_' + case + '.cpp'),
                           driver=case == 'driver_guard')
    assert 'failures=0' in output or 'maps=0 reads=0' in output


@pytest.mark.parametrize('language', ['c11', 'c++17'])
def test_camera_proof_fields_and_lease_lifetime(language, tmp_path):
    build_and_run(tmp_path, CASES / 'test_camera_proof.c', language=language)


MUTATIONS = [
    'if (p->power_verified != 1u || p->power_on != 1u)',
    'if (p->cbcr_verified != 1u || p->clocks_on != 1u)',
    'if (p->rcg_verified != 1u || p->rcg_ready != 1u)',
    'if (p->resource_verified != 1u)',
    'if (p->read_semantics_verified != 1u)',
    'if (p->lease_held != 1u || p->epoch == 0u || p->epoch != p->current_epoch)',
]


@pytest.mark.parametrize('language', ['c11', 'c++17'])
@pytest.mark.parametrize('condition', MUTATIONS)
def test_missing_prior_proof_check_is_behaviorally_red(language, condition, tmp_path):
    header = (DRV / 'y35a_camss_cci_ro_probe_v1.h').read_text()
    assert header.count(condition) == 1
    (tmp_path / 'y35a_camss_cci_ro_probe_v1.h').write_text(header.replace(condition, 'if (0)'))
    output = build_and_run(tmp_path, CASES / 'test_camera_proof.c',
                           language=language, include=tmp_path, expected=1)
    assert 'FAIL line=' in output
