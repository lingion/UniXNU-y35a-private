"""Versioned Phase 2 routing must preserve the frozen historical stack."""
import hashlib
import json
from pathlib import Path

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
