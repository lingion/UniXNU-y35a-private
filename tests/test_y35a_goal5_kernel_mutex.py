"""Trial boot lines must never reach the writable cache mount path."""
from pathlib import Path
import os
import shutil
import subprocess

import pytest

ROOT = Path(__file__).resolve().parents[1]
DRV = ROOT / 'drivers/QcomSdcc'


@pytest.mark.parametrize('case', ['probe', 'jail', 'subdevice'])
def test_trial_mount_mutual_exclusion_and_existing_refusals(case, tmp_path):
    compiler = shutil.which('clang++')
    if compiler is None:
        pytest.skip('clang++ unavailable')
    source = {
        'probe': ROOT / 'tests/goal5_kernel_mutex_host.cpp',
        'jail': DRV / 'y35a_sdcc_cache_rw_jail_v1.h',
        'subdevice': DRV / 'y35a_sdcc_cache_subdev_v1.h',
    }[case]
    define = {
        'probe': [],
        'jail': ['-DY35A_SDCC_CACHE_JAIL_SELFTEST'],
        'subdevice': ['-DY35A_SDCC_CACHE_SUBDEV_SELFTEST'],
    }[case]
    out = tmp_path / case
    build = subprocess.run([compiler, '-std=c++17', '-Wall', '-Wextra', '-Werror',
                            '-fsanitize=address,undefined', '-fno-sanitize-recover=all',
                            '-I' + str(DRV), *define, '-x', 'c++', str(source),
                            '-o', str(out)], capture_output=True, text=True, check=False)
    assert build.returncode == 0, build.stdout + build.stderr
    env = dict(os.environ, ASAN_OPTIONS='detect_leaks=0:halt_on_error=1')
    result = subprocess.run([str(out), *(['patched'] if case == 'probe' else [])],
                            env=env, capture_output=True, text=True, check=False)
    assert result.returncode == 0, result.stdout + result.stderr


def test_kernel_trial_detection_feeds_the_real_mount_path():
    code = (DRV / 'NativeSdcc.cpp').read_text()
    trial = code.split('bool NativeSdcc::trialActive()', 1)[1].split('bool NativeSdcc::cacheReady()', 1)[0]
    assert 'PE_state.bootArgs' in trial
    assert 'return !args || y35a_sdcc_cache_trial_line(args->CommandLine, sizeof(args->CommandLine));' in trial
    assert 'trialActive(),' in code
