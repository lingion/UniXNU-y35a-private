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


def _goal5_ext4_contract():
    import json
    text = (ROOT / 'docs/sop/UNIXNU-EXECUTION-SOP.md').read_text(encoding='utf-8')
    start = '<!-- goal5-ext4-contract-v1 -->'
    end = '<!-- /goal5-ext4-contract-v1 -->'
    assert text.count(start) == text.count(end) == 1, 'missing or duplicated ext4 recovery contract'
    section = text.split(start, 1)[1].split(end, 1)[0]
    return json.loads(section.split('```json\n', 1)[1].split('```', 1)[0])


def test_goal5_ext4_contract_geometry_keeps_the_full_tail():
    c = _goal5_ext4_contract()
    fs, image = c['filesystem'], c['image']
    assert (fs['type'], fs['magic'], fs['magic_image_offset']) == ('ext4', '0xEF53', '0x438')
    assert (fs['superblock_offset'], fs['blocks_count'], fs['block_bytes']) == (1024, 38396, 4096)
    assert fs['filesystem_bytes'] == fs['blocks_count'] * fs['block_bytes'] == 157270016
    assert (image['first_lba_inclusive'], image['last_lba_inclusive']) == (6946816, 7254015)
    assert image['sectors'] == image['last_lba_inclusive'] - image['first_lba_inclusive'] + 1 == 307200
    assert image['sector_bytes'] == 512
    assert image['bytes'] == image['sectors'] * image['sector_bytes'] == 157286400
    assert image['bytes'] - fs['filesystem_bytes'] == fs['trailing_bytes'] == 16384
    assert fs['filesystem_bytes'] < image['bytes']
    assert fs['trailing_bytes_purpose'] == 'UNVERIFIED'
    assert image['hash_includes_trailing_bytes'] is True
    assert image['sha256'] == '250c9efdd9f323d27c25150782dffc199c939bc6e8b2869cb9b634e77a52e8ef'
    assert image['first_page_bytes'] == 4096
    assert image['first_page_sha256'] == '738aa245bbcf6a4e04eb86a9d76ab8ea5bfd321bbabe5d8748f403499f0346b0'


@pytest.mark.parametrize('profile,size', [('verify', 143), ('restore', 164)])
def test_goal5_ext4_contract_exact_cmdline_and_budget(profile, size):
    cmd = _goal5_ext4_contract()['cmdline']
    base = ('serial=3 cpus=4 rd=disk0s33 y35a_m7=0xff0f '
            'y35a_wdt_pet=1 enable-hactivation-ma=1 sdccw=1 '
            'y35a_cache_trial=1 y35a_cache_mode=verify-and-restore')
    assert cmd[profile] == base + (' y35a_cache_restore=1' if profile == 'restore' else '')
    encoded = cmd[profile].encode('ascii')
    assert len(encoded) == cmd[profile + '_bytes'] == size
    assert len(encoded) + 1 == size + 1
    assert len(encoded) <= cmd['readiness_limit_bytes_excluding_nul'] == 180
    assert cmd['readiness_limit_bytes_excluding_nul'] < cmd['limit_bytes_excluding_nul'] == 200
    assert all(0x20 <= b <= 0x7e for b in encoded)
    assert 'y35a_cache_rw' not in cmd[profile].lower()


def test_goal5_ext4_contract_trial_mount_families_match_kernel():
    mutex = _goal5_ext4_contract()['mutex']
    expected = ['sdccw', 'y35a_cache_trial', 'y35a_cache_mode', 'y35a_cache_restore']
    assert mutex['trial_words'] == expected
    assert mutex['mount_word'] == 'y35a_cache_rw'
    assert mutex['casefolded_substrings'] is True
    jail = (DRV / 'y35a_sdcc_cache_rw_jail_v1.h').read_text()
    trial = jail.split('static inline int y35a_sdcc_cache_trial_line(', 1)[1]
    trial = trial.split('/* Check the entire physical request', 1)[0]
    for word in expected:
        assert chr(34) + word + chr(34) in trial
    assert trial.count('y35a_sdcc_cache_ci_find(') == len(expected)


def test_goal5_ext4_contract_recovery_order_is_fixed():
    assert _goal5_ext4_contract()['offline_order'] == [
        'verify-complete-golden-ext4-and-sha256',
        'overlay-sentinel-in-memory',
        'restore-golden-first-page-in-memory',
        'verify-complete-restored-region-sha256',
        'compare-restored-ext4-fields',
    ]


def test_goal5_ext4_contract_cannot_grant_live_writes():
    c = _goal5_ext4_contract()
    assert c['status'] == 'HOLD'
    for key in ['device_run_allowed', 'device_write_authorized', 'cache_grant_approved']:
        assert c[key] is False


def test_goal5_ext4_contract_document_changes_trigger_both_ci_events():
    workflow = (ROOT / '.github/workflows/y35a-driver-host-suites.yml').read_text()
    for event, following in [('pull_request', '  push:'), ('push', '\npermissions:')]:
        section = workflow.split('  ' + event + ':', 1)[1].split(following, 1)[0]
        assert "      - 'docs/sop/UNIXNU-EXECUTION-SOP.md'" in section
    assert 'tests/test_y35a_goal5_kernel_mutex.py' in workflow.split('V141 producer integration contracts', 1)[1]
