"""Versioned Phase 2 routing must preserve the frozen historical stack."""
import hashlib
import importlib.util
import json
from pathlib import Path
import subprocess
import sys

import pytest

ROOT = Path(__file__).resolve().parents[1]
PATCH = 'patches/xnu/native-y35a-earlylog-optionb-12k40k-v143.patch'
DIGEST = '78abb7195504b8649a0ed96f577a0e490ad44d53a1fc0bab35c95213bbc19143'


def load(path):
    return json.loads((ROOT / path).read_text())


def sha(path):
    return hashlib.sha256((ROOT / path).read_bytes()).hexdigest()


@pytest.mark.parametrize('suffix', ['phase1', 'unified'])
def test_optionb_is_the_only_ordered_stack_change(suffix):
    name = 'r208-ios12-bringup-v143-' + suffix
    manifest = load('ci/native-build-manifest.' + name + '.json')
    provenance = load(manifest['source_provenance'])
    old = load('ci/native-build-manifest.r208-ios12-bringup-v142-' + suffix + '.json')
    assert manifest['patches'][:166] == old['patches'][:166]
    assert manifest['patches'] == provenance['patches']
    assert [p['order'] for p in manifest['patches']] == list(range(167))
    assert manifest['m7_bringup']['patch_count'] == len(manifest['patches']) == 167
    assert manifest['patches'][166] == dict(order=166, path=PATCH, sha256=DIGEST, target_tree='xnu-source')
    assert [p for p in manifest['m7_bringup']['adds'] if p['order'] == 166] == [manifest['patches'][166]]
    assert manifest['m7_bringup'] == provenance['m7_bringup']
    assert manifest['m7_bringup']['name'] == provenance['candidate'] == name
    assert sha(manifest['source_provenance']) == manifest['source_provenance_sha256']
    for entry in manifest['patches']:
        assert sha(entry['path']) == entry['sha256']


def test_optionb_wire_layout_and_default_gate_are_explicit():
    assert sha(PATCH) == DIGEST
    text = (ROOT / PATCH).read_text()
    for token in ('HEAD_MODE_ROUTED_FILTERED 0x02U',
                  'HEAD_CAPACITY   ((size_t)12288)',
                  'TAIL_CAPACITY   ((size_t)40960)',
                  'REGION_MIN      0x10000U', 'REGION_SIZE == 53332U',
                  'static uint32_t y35a_earlylog_export_arg;',
                  '__atomic_store_n(&y35a_earlylog_export_arg, 0U, __ATOMIC_RELEASE)'):
        assert token in text, token
    assert 'make_adt.py' not in text


def test_v143_dispatch_refuses_missing_or_changed_aux_selection():
    path = ROOT / 'scripts/ci/validate_v143_native_inputs.py'
    spec = importlib.util.spec_from_file_location('v143_inputs', path)
    gate = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(gate)
    manifest = ROOT / 'ci/native-build-manifest.r208-ios12-bringup-v143-unified.json'
    assert gate.validate(ROOT, manifest, gate.ARCHIVE, gate.DIGEST)['ok']
    for archive, digest in [('', ''), (gate.ARCHIVE, '0' * 64), ('ci/aux-libs/other.a', gate.DIGEST)]:
        with pytest.raises(ValueError, match='explicitly select'):
            gate.validate(ROOT, manifest, archive, digest)


def test_missing_native_object_evidence_blocks_publication(tmp_path):
    output = tmp_path / 'evidence'
    result = subprocess.run([sys.executable, '-B', str(ROOT / 'scripts/ci/collect_v143_native_evidence.py'),
        '--run-root', str(tmp_path / 'absent-native-build'), '--output', str(output)],
        capture_output=True, text=True)
    assert result.returncode == 3
    report = json.loads((output / 'collection.json').read_text())
    assert report['machine_routines_objects'] == 0
    assert report['publication_allowed'] is False
    assert report['device_run_allowed'] is False


def test_object_gate_precedes_kernel_contract_and_validation_step_precedes_focused_tail():
    text = (ROOT / '.github/workflows/unixnu-v143-kernel.yml').read_text()
    assert text.index('Run native build') < text.index('Preserve actual v143 machine routines')
    assert text.index('Preserve actual v143 machine routines') < text.index('Prepare kernel artifact contract')
    assert 'gh api ' not in text
    for line in text.splitlines():
        if line.lstrip().startswith('gh run view '):
            assert '--repo lingion/UniXNU-y35a-private' in line
    validation = (ROOT / '.github/workflows/unixnu-validation.yml').read_text()
    assert validation.index('V143 Phase 2 versioned binding contracts') < validation.index('Run focused verifier tests')


def test_v143_storage_binding_matches_current_sources_and_new_receipts():
    for suffix in ('phase1', 'unified'):
        m = load('ci/native-build-manifest.r208-ios12-bringup-v143-' + suffix + '.json')
        for driver in m['driver_artifact']['drivers']:
            for path, digest in driver['source_files'].items():
                assert sha(path) == digest, path
        for receipt in m['phase2_artifact_receipts']:
            assert sha(receipt['path']) == receipt['sha256']


def test_v143_gpu_rebind_receipt_pins_current_source_closure():
    receipt = load('ci/v143-phase2-gpu-source-refresh-artifacts.json')
    gpu, = [row for row in receipt['bundles'] if row['kind'] == 'gpu']
    assert gpu['source_files']
    assert gpu['producer_implementation']
    for source in gpu['source_files']:
        assert sha(source['path']) == source['sha256'], source['path']
        assert (ROOT / source['path']).stat().st_size == source['size']
    for path, digest in gpu['producer_implementation'].items():
        assert sha(path) == digest, path
    for suffix in ('phase1', 'unified'):
        m = load('ci/native-build-manifest.r208-ios12-bringup-v143-' + suffix + '.json')
        assert m['gpu_driver_artifact'] == gpu['binding']
        assert m['m7_bringup']['driver_pins']['gpu_run_id'] == gpu['binding']['run_id']
        assert m['m7_bringup']['driver_pins']['gpu_commit'] == gpu['binding']['head_sha']


def test_compiler_recording_updates_generated_input_hash_only(tmp_path):
    path = ROOT / 'scripts/ci/record_v143_native_compile.py'
    spec = importlib.util.spec_from_file_location('v143_compile_recording', path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    inputs = tmp_path / 'inputs'
    inputs.mkdir()
    xcrun = inputs / 'xcrun'
    xcrun.write_text('export XNU_TOOLCHAIN_BIN="/example/original"' + chr(10))
    original = hashlib.sha256(xcrun.read_bytes()).hexdigest()
    manifest = inputs / 'native-inputs-manifest.json'
    manifest.write_text(json.dumps(dict(paths=dict(xcrun_wrapper=str(xcrun)),
        trees=dict(xcrun_wrapper_sha256=original))))
    developer = tmp_path / 'developer'
    clang = developer / 'Toolchains/XcodeDefault.xctoolchain/usr/bin/clang'
    clang.parent.mkdir(parents=True)
    clang.write_text('unit-test installer fixture; compiler is never executed')
    report = module.install(inputs, developer, tmp_path / 'records')
    changed = json.loads(manifest.read_text())
    assert changed['trees']['xcrun_wrapper_sha256'] == hashlib.sha256(xcrun.read_bytes()).hexdigest()
    assert report['original_xcrun_sha256'] == original
    assert report['compiler_arguments_changed'] is False
    assert report['runtime_gates_changed'] is False
    assert '/example/original' in xcrun.read_text()
