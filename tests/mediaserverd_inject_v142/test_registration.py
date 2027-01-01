"""Keep the v142 source extension ordered and the frozen v141 chain intact."""
import hashlib
import json
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]


def test_v142_extends_all_164_v141_patches_without_reordering():
    base_path = ROOT / 'ci/native-build-manifest.r208-ios12-bringup-v141-unified.json'
    base = json.loads(base_path.read_text())
    manifest = json.loads((ROOT / 'ci/native-build-manifest.r208-ios12-bringup-v142-phase1.json').read_text())
    assert len(base['patches']) == 164
    assert manifest['patches'][:-1] == base['patches']
    assert [entry['order'] for entry in manifest['patches']] == list(range(165))
    entry = manifest['patches'][-1]
    assert entry['order'] == 164
    assert entry['path'] == 'patches/xnu/native-y35a-mediaserverd-inject-v142.patch'
    assert hashlib.sha256((ROOT / entry['path']).read_bytes()).hexdigest() == entry['sha256']
    provenance_path = ROOT / manifest['source_provenance']
    assert hashlib.sha256(provenance_path.read_bytes()).hexdigest() == manifest['source_provenance_sha256']
    provenance = json.loads(provenance_path.read_text())
    assert provenance['patches'] == manifest['patches']
    state = manifest['_v142_preparation']
    assert state['status'] == 'PHASE1_SOURCE_ONLY_BUNDLE_REBIND_PENDING'
    assert state['device_run_allowed'] is False and state['native_kernel_built'] is False
    assert hashlib.sha256(base_path.read_bytes()).hexdigest() == state['base_manifest_sha256']
