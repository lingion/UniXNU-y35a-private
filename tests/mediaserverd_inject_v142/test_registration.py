"""Keep the v143 tail ordered and the v142 and frozen v141 chains intact."""
import hashlib
import json
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]


def test_v142_extends_all_164_v141_patches_without_reordering():
    base_path = ROOT / 'ci/native-build-manifest.r208-ios12-bringup-v141-unified.json'
    base = json.loads(base_path.read_text())
    manifest = json.loads((ROOT / 'ci/native-build-manifest.r208-ios12-bringup-v142-phase1.json').read_text())
    assert len(base['patches']) == 164
    assert manifest['patches'][:164] == base['patches']
    assert [entry['order'] for entry in manifest['patches']] == list(range(167))
    assert manifest['m7_bringup']['patch_count'] == len(manifest['patches']) == 167
    entry = manifest['patches'][164]
    assert entry['order'] == 164
    assert entry['path'] == 'patches/xnu/native-y35a-mediaserverd-inject-v142.patch'
    assert hashlib.sha256((ROOT / entry['path']).read_bytes()).hexdigest() == entry['sha256']
    tail = manifest['patches'][165]
    assert tail['order'] == 165
    assert tail['path'] == 'patches/xnu/native-y35a-sb-bt-preferences-v11.patch'
    assert tail['target_tree'] == 'xnu-source'
    assert hashlib.sha256((ROOT / tail['path']).read_bytes()).hexdigest() == tail['sha256']
    assert tail in manifest['m7_bringup']['adds']
    earlylog = manifest['patches'][166]
    assert earlylog == {
        'order': 166,
        'path': 'patches/xnu/native-y35a-earlylog-dual-export-v143.patch',
        'sha256': '31fb156949997d0e8fc891340b3f9da406704e322c72b6aa1d0de02a8cdf32e8',
        'target_tree': 'xnu-source',
    }
    assert earlylog in manifest['m7_bringup']['adds']
    provenance_path = ROOT / manifest['source_provenance']
    assert hashlib.sha256(provenance_path.read_bytes()).hexdigest() == manifest['source_provenance_sha256']
    provenance = json.loads(provenance_path.read_text())
    assert provenance['patches'] == manifest['patches']
    assert provenance['m7_bringup']['patch_count'] == len(provenance['patches']) == 167
    assert provenance['m7_bringup'] == manifest['m7_bringup']
    state = manifest['_v142_preparation']
    assert state['status'] == 'READY_FOR_CI'
    assert manifest['_v143_preparation']['status'] == 'READY_FOR_CI'
    assert manifest['phase1_artifact_receipts']['path'] == 'ci/v143-bound-artifacts.json'
    assert state['device_run_allowed'] is False and state['native_kernel_built'] is False
    assert hashlib.sha256(base_path.read_bytes()).hexdigest() == state['base_manifest_sha256']
