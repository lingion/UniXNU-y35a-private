"""Exercise the registered offline delta without loading image/device dependencies."""
import ast
import hashlib
import importlib.util
import json
from pathlib import Path
import re
import subprocess
import types

import pytest

ROOT = Path(__file__).resolve().parents[1]
FIXTURE = ROOT / 'tests/fixtures/v144-live51'
BASE = (FIXTURE / 'core-cmdline.txt').read_text().strip()
CORE = BASE + ' y35a_live51_ro=1'
LONG = CORE + ' y35a_phys_buttons=1 y35a_periphs_stage2_ro=1'
EARLY = ' y35a_con_ring=1 y35a_con_ring_v2=1 y35a_earlylog_export=1'
KERNEL = 'ab' * 32


def module(path, name):
    spec = importlib.util.spec_from_file_location(name, path)
    loaded = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(loaded)
    return loaded


def rules(source):
    """Compile the exact pure gate nodes; image/CI/device code is never imported."""
    names = {'MAX_CMDLINE', 'V142_KERNEL_SHA', 'EARLYLOG_KEYS', 'SAFE_KEYS',
             'LIVE51_KEYS', 'EARLYLOG_RECEIPT_FLAG'}
    functions = {'PackSafetyError', 'require', 'validate_cmdline', 'validate_variant',
                 'load_earlylog_receipt', 'sha', 'variants'}
    nodes = []
    for node in ast.parse(source).body:
        if isinstance(node, (ast.FunctionDef, ast.ClassDef)) and node.name in functions:
            nodes.append(node)
        elif isinstance(node, ast.Assign) and any(isinstance(t, ast.Name) and t.id in names
                                                 for t in node.targets):
            nodes.append(node)
    guard = module(FIXTURE / 'check_packed_cmdline_v2_local.py', 'v143_cmdguard')
    namespace = dict(re=re, json=json, hashlib=hashlib, cmdguard=guard)
    exec(compile(ast.Module(body=nodes, type_ignores=[]), '<actual-packer-gates>', 'exec'), namespace)
    return types.SimpleNamespace(**namespace)


@pytest.fixture
def packers(tmp_path):
    preparer = module(ROOT / 'scripts/y35a/prepare_live51_packer.py', 'live51_preparer')
    report = preparer.prepare(FIXTURE / 'pack_v143_v4.py', tmp_path / 'prepared')
    original = (FIXTURE / 'pack_v143_v4.py').read_bytes()
    prepared = Path(report['path'])
    before = rules(original.decode())
    after = rules(prepared.read_text())
    yield before, after
    registration = json.loads((ROOT / 'ci/v144-live51-packer-patch.json').read_text())
    subprocess.run(['git', 'apply', '-R', '--check', str(ROOT / registration['patch'])],
                   cwd=prepared.parent, check=True, capture_output=True)
    subprocess.run(['git', 'apply', '-R', str(ROOT / registration['patch'])],
                   cwd=prepared.parent, check=True, capture_output=True)
    assert prepared.read_bytes() == original


def variant(cmdline, earlylog=False):
    return dict(id='T3early' if earlylog else 'L51', name='v143-live51-test',
                cmdline=cmdline, earlylog=earlylog)


def test_packer_copy_is_bound_and_existing_outputs_are_refused(tmp_path):
    preparer = module(ROOT / 'scripts/y35a/prepare_live51_packer.py', 'live51_prepare_guards')
    output = tmp_path / 'fresh'
    report = preparer.prepare(FIXTURE / 'pack_v143_v4.py', output)
    assert report['status'] == 'PASS' and report['packer_executed'] is False
    before = Path(report['path']).read_bytes()
    with pytest.raises(FileExistsError):
        preparer.prepare(FIXTURE / 'pack_v143_v4.py', output)
    assert Path(report['path']).read_bytes() == before
    changed = tmp_path / 'changed.py'
    changed.write_bytes(b'not the audited v143 input')
    with pytest.raises(ValueError, match='base SHA-256'):
        preparer.prepare(changed, tmp_path / 'refused')
    assert not (tmp_path / 'refused').exists()


def test_206_and_251_byte_lines_require_opt_in_and_keep_255_limit(packers):
    before, after = packers
    assert (len(BASE.encode('ascii')), len(CORE.encode('ascii')), len(LONG.encode('ascii')), len(EARLY)) == (189, 206, 251, 58)
    assert before.variants() == after.variants()
    for line in (CORE, LONG):
        with pytest.raises(before.PackSafetyError, match='unknown/write/power'):
            before.validate_variant(variant(line))
        with pytest.raises(after.PackSafetyError, match='unknown/write/power'):
            after.validate_variant(variant(line))
        assert after.validate_variant(variant(line), earlylog_default_on=True)['y35a_live51_ro'] == '1'
    with pytest.raises(after.PackSafetyError, match='exceeds 255 B'):
        after.validate_variant(variant(LONG + ' y35a_sdcc2_ro=1'), earlylog_default_on=True)


@pytest.mark.parametrize('earlylog,line', [(False, BASE), (True, BASE + EARLY),
    (True, BASE), (False, BASE + ' y35a_con_ring=1'), (False, CORE)])
def test_no_receipt_matches_original_v143_gate_exactly(packers, earlylog, line):
    outcomes = []
    for packer in packers:
        try:
            outcomes.append(('accepted', packer.validate_variant(variant(line, earlylog))))
        except packer.PackSafetyError as error:
            outcomes.append(('rejected', str(error)))
    assert outcomes[0] == outcomes[1]


@pytest.mark.parametrize('change,match', [
    (lambda s: s.replace(' y35a_g=177', ''), 'RO gate masks'),
    (lambda s: s.replace(' y35a_ctl_inject=1', ''), 'y35a_ctl_inject=1'),
    (lambda s: s + ' y35a_con_ring=1', 'EARLYLOG'),
    (lambda s: s.replace(' y35a_live51_ro=1', '') +
     ' y35a_con_ring=0 y35a_con_ring_v2=0 y35a_earlylog_export=0', 'EARLYLOG'),
    (lambda s: s + ' y35a_cache_rw=1', 'unknown/write/power'),
])
def test_receipt_keeps_baseline_and_rejects_partial_or_zero_gates(packers, change, match):
    packer = packers[1]
    with pytest.raises(packer.PackSafetyError, match=match):
        packer.validate_variant(variant(change(CORE)), earlylog_default_on=True)


def test_receipt_allows_all_omitted_or_all_one_gates(packers):
    packer = packers[1]
    packer.validate_variant(variant(BASE, True), earlylog_default_on=True)
    packer.validate_variant(variant(BASE + EARLY, True), earlylog_default_on=True)


@pytest.mark.parametrize('fields,kernel,valid', [
    ({'kernel_sha256': KERNEL, 'Y35A_EARLYLOG_DEFAULT_ON_V144': 1}, KERNEL, True),
    ({'kernel_sha256': KERNEL, 'Y35A_EARLYLOG_DEFAULT_ON_V144': 1}, 'cd' * 32, False),
    ({'kernel_sha256': KERNEL, 'Y35A_EARLYLOG_DEFAULT_ON_V144': 0}, KERNEL, False),
    ({'kernel_sha256': KERNEL, 'Y35A_EARLYLOG_DEFAULT_ON_V144': True}, KERNEL, False),
    ({'kernel_sha256': KERNEL}, KERNEL, False),
    ([], KERNEL, False),
])
def test_receipt_binds_exact_kernel_and_integer_one(packers, fields, kernel, valid):
    packer = packers[1]
    if valid:
        assert packer.load_earlylog_receipt(json.dumps(fields).encode(), kernel) == fields
    else:
        with pytest.raises(packer.PackSafetyError):
            packer.load_earlylog_receipt(json.dumps(fields).encode(), kernel)


def test_receipt_rejects_historical_v142_kernel(packers):
    packer = packers[1]
    raw = json.dumps(dict(kernel_sha256=packer.V142_KERNEL_SHA, Y35A_EARLYLOG_DEFAULT_ON_V144=1)).encode()
    with pytest.raises(packer.PackSafetyError, match='v142'):
        packer.load_earlylog_receipt(raw, packer.V142_KERNEL_SHA)
