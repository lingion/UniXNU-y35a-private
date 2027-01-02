"""Exercise the actual patched producer; keep historical v143 contracts intact."""
import hashlib
import importlib
import json
import os
from pathlib import Path
import shutil
import subprocess

import pytest

ROOT = Path(__file__).resolve().parents[1]
CRC_PATCH = ROOT / 'patches/xnu/native-y35a-earlylog-crc-crossing-v144.patch'


def gate(monkeypatch):
    monkeypatch.syspath_prepend(str(ROOT / 'scripts/ci'))
    return importlib.import_module('verify_v144_live51_bindings')


def extract_headers(directory):
    patch = (ROOT / 'patches/xnu/native-y35a-earlylog-optionb-12k40k-v143.patch').read_text()
    for section in patch.split('diff --git ')[1:]:
        lines = section.splitlines(keepends=True)
        relative = lines[0].strip().split(' b/')[1]
        if 'new file mode 100644' not in section or not relative.endswith('.h'):
            continue
        target = directory / relative
        target.parent.mkdir(parents=True, exist_ok=True)
        body = section.split('@@', 2)[2].split(chr(10), 1)[1]
        target.write_text(''.join(line[1:] for line in body.splitlines(keepends=True)
                                  if line.startswith('+')))


def apply(directory, patch, *extra):
    command = ['git', 'apply', *extra, str(patch)]
    result = subprocess.run(command, cwd=directory, capture_output=True, text=True)
    assert result.returncode == 0, result.stdout + result.stderr


def test_versioned_live51_bindings_and_frozen_v143_recorders(monkeypatch):
    module = gate(monkeypatch)
    result = module.verify(ROOT)
    assert result['status'] == result['v143_status'] == 'PASS', result['errors']
    assert len(result['files']) == 6
    assert all(row['patch_count'] == row['patches_length'] == module.COUNT
               for row in result['files'])
    assert sum(row['patch_file_hashes_checked'] for row in result['files']) == module.COUNT * 6
    frozen = json.loads((ROOT / 'tests/fixtures/v144-live51/frozen-v143-sha256.json').read_text())
    for relative, digest in frozen.items():
        assert hashlib.sha256((ROOT / relative).read_bytes()).hexdigest() == digest, relative


@pytest.fixture
def bound_copy(tmp_path, monkeypatch):
    module = gate(monkeypatch)
    paths = set(module.legacy.FILES)
    for variant in module.VARIANTS:
        paths.update(module.relative(kind, 'v144', variant) for kind in module.KINDS)
    for relative in list(paths):
        paths.update(entry['path'] for entry in json.loads((ROOT / relative).read_text())['patches'])
    for relative in paths:
        target = tmp_path / relative
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_bytes((ROOT / relative).read_bytes())
    return module, tmp_path


@pytest.mark.parametrize('mutation', ['count', 'extension-order', 'adds', 'provenance', 'dry-run-writer'])
def test_live51_rejects_incomplete_binding_and_dry_run_regression(bound_copy, mutation):
    module, root = bound_copy
    path = root / module.relative('native-build-manifest', 'v144', 'dry-run')
    doc = json.loads(path.read_text())
    if mutation == 'count':
        doc['m7_bringup']['patch_count'] -= 1
    elif mutation == 'extension-order':
        doc['patches'][-1]['order'] -= 1
    elif mutation == 'adds':
        doc['m7_bringup']['adds'][-1]['sha256'] = '0' * 64
    elif mutation == 'provenance':
        doc['source_provenance_sha256'] = '0' * 64
    else:
        unified = json.loads((root / module.relative('native-build-manifest', 'v144', 'unified')).read_text())
        doc['patches'][143] = unified['patches'][143]
    path.write_text(json.dumps(doc))
    result = module.verify(root)
    assert result['status'] == 'FAIL' and result['errors']


def test_live51_native_dispatch_keeps_aux_binding_and_dry_run_profile(monkeypatch):
    gate(monkeypatch)
    validator = importlib.import_module('validate_v143_native_inputs')
    for variant in ('phase1', 'unified', 'dry-run'):
        manifest = ROOT / ('ci/native-build-manifest.r208-ios12-bringup-v144-' + variant + '.json')
        result = validator.validate(ROOT, manifest, validator.ARCHIVE, validator.DIGEST)
        assert result['ok'] and result['applicable']
        assert result['device_run_allowed'] is False
        if variant == 'dry-run':
            assert result['profile'] == 'closed-v28-pshold-dry-run'
        with pytest.raises(ValueError, match='explicitly select'):
            validator.validate(ROOT, manifest, '', '')


PRODUCER = r'''
#include <stdio.h>
#include <string.h>
#include "y35a_earlylog_route_line_v1.h"
#define CHECK(x, message) do { if (!(x)) { puts(message); return 1; } } while (0)
static uint64_t words[(Y35A_EARLYLOG_REGION_SIZE + 7U) / 8U];
static uint64_t saved[(Y35A_EARLYLOG_REGION_SIZE + 7U) / 8U];
static y35a_export_seq_t seq;
static y35a_earlylog_line_mutex_t adapter;
static y35a_export_snap_t snap;
static void lock_noop(void *context) { (void)context; }
static int sealed(uint8_t *region) {
    memcpy(saved, region, Y35A_EARLYLOG_REGION_SIZE);
    y35a_earlylog_region_finalize((uint8_t *)(void *)saved);
    return memcmp(saved, region, Y35A_EARLYLOG_REGION_SIZE) == 0;
}
static void reset(void) {
    uint8_t *region = (uint8_t *)(void *)words;
    memset(&seq, 0, sizeof seq);
    memset(&adapter, 0, sizeof adapter);
    (void)y35a_earlylog_region_init_mode(region, true, Y35A_EARLYLOG_HEAD_MODE_ROUTED_FILTERED);
    (void)y35a_earlylog_line_init(&adapter, region, Y35A_EARLYLOG_REGION_SIZE,
                               &seq, NULL, lock_noop, lock_noop);
}
int main(void) {
    uint8_t line[1024];
    uint8_t *region = (uint8_t *)(void *)words;
    y35a_earlylog_hdr_t *h = y35a_earlylog_hdr(region);
    unsigned i, mode, crossed;
    for (mode = 0; mode < 2; ++mode) {
        reset(); crossed = 0;
        memset(line, 'x', sizeof line); line[1002] = '\n';
        for (i = 0; i < 12; ++i) {
            uint64_t before = h->watermark_total_bytes;
            int rc = mode ? y35a_route_line_tail_only_locked(&adapter, line, 1003, NULL)
                          : y35a_route_line_write(&adapter, line, 1003, Y35A_ROUTE_LINE_MIRROR, NULL);
            CHECK(rc == Y35A_EXPORT_OK, "WRITE_FAILED");
            if (before / 4096U != h->watermark_total_bytes / 4096U) {
                ++crossed;
                CHECK(sealed(region), "CRC_STALE_AT_CROSSING");
            }
        }
        CHECK(crossed == 2, "CROSSING_COUNT");
    }
    reset();
    CHECK(y35a_route_line_tail_only_locked(&adapter, (const uint8_t *)"tail noise\n", 11, NULL) == 0, "TAIL_SETUP");
    memset(line, 'h', sizeof line);
    memcpy(line, "Y35A-L51-AUDIO: ", 15); line[1023] = '\n';
    for (i = 0; i < 12; ++i)
        CHECK(y35a_route_line_write(&adapter, line, sizeof line, Y35A_ROUTE_LINE_MIRROR, NULL) == 0, "HEAD_SETUP");
    CHECK(h->head_full == 1U && h->watermark_total_bytes % 4096U == 11U, "HEAD_LOCK_SETUP");
    CHECK(sealed(region), "CRC_STALE_AT_HEAD_LOCK");
    CHECK(y35a_route_line_tail_only_locked(&adapter, (const uint8_t *)"later\n", 6, NULL) == 0, "EXPORT_SETUP");
    {
        y35a_export_gate_t export_gate;
        memset(&export_gate, 0, sizeof export_gate); export_gate.enabled = 1U;
        memcpy(saved, region, Y35A_EARLYLOG_REGION_SIZE);
        CHECK(y35a_export_take(region, Y35A_EARLYLOG_REGION_SIZE, &export_gate, &seq, &snap, NULL, NULL) == 0, "EXPORT_FAILED");
        CHECK(memcmp(saved, region, Y35A_EARLYLOG_REGION_SIZE) == 0, "EXPORT_MUTATED_LIVE");
        CHECK(sealed(snap.bytes), "EXPORTED_CRC_STALE");
    }
    y35a_earlylog_region_init(region, true);
    for (i = 0; i < 4096; ++i) y35a_earlylog_region_putc(region, 'p');
    CHECK(sealed(region), "LEGACY_BYTE_CRC");
    puts("PASS actual producer crossing, locked head and export CRCs");
    return 0;
}
'''


@pytest.mark.parametrize('language', ['c', 'c++'])
def test_real_producer_crc_red_before_green_after(tmp_path, language):
    compiler = shutil.which('clang++' if language == 'c++' else 'clang')
    assert compiler, 'Clang is required for the host producer contract'
    for patched in (False, True):
        directory = tmp_path / ('after' if patched else 'before')
        extract_headers(directory)
        baseline = {str(p.relative_to(directory)): p.read_bytes() for p in directory.rglob('*.h')}
        if patched:
            apply(directory, CRC_PATCH, '--check')
            apply(directory, CRC_PATCH)
        source = directory / ('producer.cpp' if language == 'c++' else 'producer.c')
        source.write_text(PRODUCER)
        binary = directory / 'producer'
        command = [compiler, '-std=c++17' if language == 'c++' else '-std=c11',
                   '-Wall', '-Wextra', '-Werror', '-Wno-unused-function',
                   '-fsanitize=address,undefined', '-fno-sanitize-recover=all',
                   '-DXNU_Y35A_A53=1', '-I', str(directory / 'osfmk/arm'),
                   str(source), '-o', str(binary)]
        result = subprocess.run(command, capture_output=True, text=True)
        assert result.returncode == 0, result.stdout + result.stderr
        result = subprocess.run([str(binary)], capture_output=True, text=True)
        if patched:
            assert result.returncode == 0, result.stdout + result.stderr
            assert 'PASS actual producer' in result.stdout
            apply(directory, CRC_PATCH, '-R', '--check')
            apply(directory, CRC_PATCH, '-R')
            assert {str(p.relative_to(directory)): p.read_bytes() for p in directory.rglob('*.h')} == baseline
        else:
            assert result.returncode == 1 and 'CRC_STALE_AT_CROSSING' in result.stdout, result.stdout + result.stderr


@pytest.mark.parametrize('language', ['c', 'c++'])
@pytest.mark.parametrize('default', [None, 0, 1, 2])
def test_actual_default_header_keeps_zero_and_accepts_only_binary_overrides(tmp_path, language, default):
    patch = ROOT / 'patches/xnu/native-y35a-earlylog-default-v144.patch'
    apply(tmp_path, patch, '--include=osfmk/arm/y35a_earlylog_default_v144.h')
    compiler = shutil.which('clang++' if language == 'c++' else 'clang')
    assert compiler
    source = tmp_path / ('default.cpp' if language == 'c++' else 'default.c')
    source.write_text('#include <assert.h>' + chr(10) +
                      '#include "y35a_earlylog_default_v144.h"' + chr(10) +
                      'int main(void) { assert(Y35A_EARLYLOG_GATE_DEFAULT_V144 == ' +
                      str(1 if default == 1 else 0) + 'U); return 0; }' + chr(10))
    binary = tmp_path / 'default'
    command = [compiler, '-std=c++17' if language == 'c++' else '-std=c11',
               '-Wall', '-Wextra', '-Werror', '-fsanitize=address,undefined',
               '-I', str(tmp_path / 'osfmk/arm'), str(source), '-o', str(binary)]
    if default is not None:
        command.insert(1, '-DY35A_EARLYLOG_DEFAULT_ON_V144=' + str(default))
    result = subprocess.run(command, capture_output=True, text=True)
    if default == 2:
        assert result.returncode != 0 and 'must be 0 or 1' in result.stderr
    else:
        assert result.returncode == 0, result.stdout + result.stderr
        result = subprocess.run([str(binary)], capture_output=True, text=True)
        assert result.returncode == 0, result.stdout + result.stderr


def test_default_patch_applies_with_normal_context_to_actual_v143_debug_if_available(tmp_path):
    source = os.environ.get('UNIXNU_V143_DEBUG_AFTER')
    xnu = os.environ.get('XNU_PINNED_SOURCE')
    if not source and not xnu:
        pytest.skip('Requires the pinned XNU checkout or an explicit v143 debug.c after-image')
    target = tmp_path / 'osfmk/kern/debug.c'
    target.parent.mkdir(parents=True)
    if source:
        target.write_bytes(Path(source).read_bytes())
    else:
        target.write_bytes((Path(xnu) / 'osfmk/kern/debug.c').read_bytes())
        manifest = json.loads((ROOT / 'ci/native-build-manifest.r208-ios12-bringup-v143-unified.json').read_text())
        for entry in manifest['patches']:
            patch = ROOT / entry['path']
            if entry['target_tree'] == 'xnu-source' and b'+++ b/osfmk/kern/debug.c' in patch.read_bytes():
                apply(tmp_path, patch, '--include=osfmk/kern/debug.c')
    before = target.read_bytes()
    patch = ROOT / 'patches/xnu/native-y35a-earlylog-default-v144.patch'
    apply(tmp_path, patch, '--check')
    apply(tmp_path, patch)
    after = target.read_text()
    assert '#include <arm/y35a_earlylog_default_v144.h>' in after
    assert after.count('Y35A_EARLYLOG_GATE_DEFAULT_V144') == 5
    apply(tmp_path, patch, '-R', '--check')
    apply(tmp_path, patch, '-R')
    assert target.read_bytes() == before


@pytest.mark.parametrize('language', ['c', 'c++'])
@pytest.mark.parametrize('prefix', ['Y35A-L51-SMB39:', 'Y35A-L51-VADC:'])
def test_fp171_head_prefix_survives_tail_wrap_with_current_crcs(tmp_path, language, prefix):
    extract_headers(tmp_path)
    for name in (
        'native-y35a-earlylog-crc-crossing-v144.patch',
        'native-y35a-earlylog-default-v144.patch',
        'native-y35a-earlylog-smp-line-and-panic-finalize-v144.patch',
        'native-y35a-earlylog-per-line-crc-and-smp-v144.patch',
    ):
        apply(tmp_path, ROOT / 'patches/xnu' / name, '--include=osfmk/arm/*.h')
    compiler = shutil.which('clang++' if language == 'c++' else 'clang')
    assert compiler, 'Clang is required for the FP171 HEAD retention contract'
    source = tmp_path / ('head_prefix.cpp' if language == 'c++' else 'head_prefix.c')
    program = PRODUCER.split('int main(void) {', 1)[0] + r'''
int main(void) {
    const char line[] = "PREFIX raw=1\n";
    const char near[] = "NEAR raw=1\n";
    const size_t length = sizeof line - 1U;
    uint8_t noise[1024];
    uint8_t *region = (uint8_t *)(void *)words;
    y35a_earlylog_hdr_t *h = y35a_earlylog_hdr(region);
    unsigned i;
    (void)snap;
    CHECK(y35a_route_classify(line, length, Y35A_EARLYLOG_HEAD_CAPACITY,
          Y35A_EARLYLOG_TAIL_CAPACITY) == Y35A_ROUTE_HEAD, "FP171_HEAD_PREFIX_MISSING");
    CHECK(y35a_route_classify(near, sizeof near - 1U, Y35A_EARLYLOG_HEAD_CAPACITY,
          Y35A_EARLYLOG_TAIL_CAPACITY) == Y35A_ROUTE_TAIL, "NEAR_PREFIX_PROMOTED");
    reset();
    CHECK(y35a_route_line_write(&adapter, (const uint8_t *)line, length,
          Y35A_ROUTE_LINE_MIRROR, NULL) == 0, "PREFIX_WRITE_FAILED");
    CHECK(h->head_write_pos == length && h->tail_total_bytes == length, "PREFIX_NOT_MIRRORED");
    CHECK(memcmp(y35a_earlylog_head(region), line, length) == 0, "PREFIX_HEAD_BYTES");
    CHECK(sealed(region), "PREFIX_CRC_STALE");
    memset(noise, 't', sizeof noise);
    noise[sizeof noise - 1U] = '\n';
    for (i = 0U; i <= Y35A_EARLYLOG_TAIL_CAPACITY / sizeof noise; ++i)
        CHECK(y35a_route_line_write(&adapter, noise, sizeof noise,
              Y35A_ROUTE_LINE_MIRROR, NULL) == 0, "NOISE_WRITE_FAILED");
    CHECK(h->tail_total_bytes > Y35A_EARLYLOG_TAIL_CAPACITY, "TAIL_NOT_WRAPPED");
    CHECK(h->head_write_pos == length, "NOISE_PROMOTED_TO_HEAD");
    CHECK(memcmp(y35a_earlylog_head(region), line, length) == 0, "PREFIX_LOST_AFTER_WRAP");
    CHECK(sealed(region), "WRAPPED_CRC_STALE");
    puts("PASS FP171 HEAD prefix, tail wrap and per-line CRCs");
    return 0;
}
'''
    source.write_text(program.replace('PREFIX raw=', prefix + ' raw=')
                      .replace('NEAR raw=', prefix[:-1] + 'X: raw='))
    binary = tmp_path / 'head_prefix'
    command = [compiler, '-std=c++17' if language == 'c++' else '-std=c11',
               '-Wall', '-Wextra', '-Werror', '-Wno-unused-function',
               '-fsanitize=address,undefined', '-fno-sanitize-recover=all',
               '-DXNU_Y35A_A53=1', '-I', str(tmp_path / 'osfmk/arm'),
               str(source), '-o', str(binary)]
    result = subprocess.run(command, capture_output=True, text=True)
    assert result.returncode == 0, result.stdout + result.stderr
    result = subprocess.run([str(binary)], capture_output=True, text=True)
    assert result.returncode == 0, result.stdout + result.stderr
    assert 'PASS FP171 HEAD prefix, tail wrap and per-line CRCs' in result.stdout
