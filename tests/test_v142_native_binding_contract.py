"""Keep v142 patch order, real producer identities and memory policy bound."""
import hashlib
import json
from pathlib import Path
import unittest

ROOT = Path(__file__).resolve().parents[1]
MANIFEST = ROOT / 'ci/native-build-manifest.r208-ios12-bringup-v142-unified.json'
SOURCE = '371085883601fafcf59d571bf7561dc4c443caec'
CONSUMED = ('audio', 'battery', 'gpu', 'camera', 'input', 'wifi', 'display', 'keystore', 'storage')
V144_TF = 'ci/manifests/r208-tf-sd-driver.v144-frozen.json'
V144_TF_SHA = 'd7c116b3d01ed4d3af49ea6dc199f169eb2df228b742dc364a8ce0396ab91c68'
SUPERSEDED_BY_V144 = {'scripts/y35a/build_arm_driver_4903.py': '76ae58c14bc7795b21ca1e5bc2086ac18b3d1bf98fcc8af92fd3f9450b8f91f8'}

def load(path):
    return json.loads(path.read_text())

def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()

class V142NativeBindingTests(unittest.TestCase):
    def test_phase1_patch_order_is_preserved_and_mediaserverd_is_last(self):
        m = load(MANIFEST)
        phase1 = load(ROOT / 'ci/native-build-manifest.r208-ios12-bringup-v142-phase1.json')
        v141 = load(ROOT / 'ci/native-build-manifest.r208-ios12-bringup-v141-unified.json')
        self.assertEqual(m['patches'], phase1['patches'])
        self.assertEqual(m['patches'][:164], v141['patches'])
        self.assertEqual([p['order'] for p in m['patches']], list(range(167)))
        self.assertEqual(m['patches'][164]['path'], 'patches/xnu/native-y35a-mediaserverd-inject-v142.patch')
        self.assertEqual(m['patches'][165]['path'], 'patches/xnu/native-y35a-sb-bt-preferences-v11.patch')
        self.assertEqual(m['patches'][165]['sha256'], '6f826fb0e14555f6610566d0c52703a7d329b9a698c15fe069ef6a5caf26d243')
        self.assertEqual(m['patches'][166], {
            'order': 166,
            'path': 'patches/xnu/native-y35a-earlylog-dual-export-v143.patch',
            'sha256': '31fb156949997d0e8fc891340b3f9da406704e322c72b6aa1d0de02a8cdf32e8',
            'target_tree': 'xnu-source',
        })
        self.assertEqual(len({p['path'] for p in m['patches']}), 167)
        self.assertEqual(m['m7_bringup']['adds'], m['patches'][164:])
        self.assertEqual(m['m7_bringup']['patch_count'], 167)
        for entry in m['patches']:
            self.assertEqual(entry['target_tree'], 'xnu-source')
            self.assertEqual(sha(ROOT / entry['path']), entry['sha256'])

    def test_all_nine_native_consumers_and_both_provenance_pin_copies_agree(self):
        m = load(MANIFEST)
        p = load(ROOT / m['source_provenance'])
        self.assertEqual(sha(ROOT / m['source_provenance']), m['source_provenance_sha256'])
        self.assertEqual(m['patches'], p['patches'])
        self.assertEqual(m['m7_bringup'], p['m7_bringup'])
        self.assertEqual(m['m7_bringup']['driver_pins']['commit'], SOURCE)
        receipts = load(ROOT / m['phase1_artifact_receipts']['path'])
        for kind in CONSUMED:
            key = 'driver_artifact' if kind == 'storage' else kind + '_driver_artifact'
            with self.subTest(kind=kind):
                block = m[key]
                self.assertEqual(block, p[key])
                self.assertEqual(block, receipts['bundles'][kind]['binding'])
                self.assertEqual(block['head_sha'], SOURCE)
                self.assertEqual(block['run_id'], m['m7_bringup']['driver_pins'][kind + '_run_id'])
                self.assertEqual(m['m7_bringup']['driver_pins'][kind + '_commit'], SOURCE)
        self.assertEqual(m['_v142_preparation']['expected_package_source_commit'], SOURCE)
        self.assertEqual(m['_v142_preparation']['status'], 'READY_FOR_CI')
        self.assertIs(m['_v142_preparation']['device_run_allowed'], False)

    def test_all_eighteen_artifact_receipts_and_twelve_successful_runs_are_bound(self):
        m = load(MANIFEST)
        ref = m['phase1_artifact_receipts']
        self.assertEqual(sha(ROOT / ref['path']), ref['sha256'])
        r = load(ROOT / ref['path'])
        self.assertEqual(r['source_commit'], SOURCE)
        self.assertEqual(len(r['artifacts']), 18)
        self.assertEqual(len({a['artifact_id'] for a in r['artifacts']}), 18)
        self.assertEqual(len(r['workflow_results']), 12)
        self.assertEqual(set(r['bundles']), set(CONSUMED) | {'sdcc2', 'rtc_vib_sensors'})
        self.assertEqual(set(r['additional_bundles']), {'sdcc2', 'rtc_vib_sensors'})
        for run in r['workflow_results']:
            self.assertEqual((run['status'], run['conclusion'], run['head_sha']), ('completed', 'success', SOURCE))
        for a in r['artifacts']:
            self.assertEqual(a['head_sha'], SOURCE)
            self.assertEqual(a['api_digest'], 'sha256:' + a['zip_sha256'])
            self.assertGreater(a['size_bytes'], 0)
        for rec in r['additional_bundles'].values():
            self.assertEqual(rec['head_sha'], SOURCE)
            self.assertIn('not linked', rec['native_consumer_status'])

    def test_tf_metadata_preserves_source_closure_and_both_storage_roles(self):
        m = load(MANIFEST)
        # Historical receipts retain the exact pre-Phase-1b TF manifest.
        tf_path = ROOT / 'ci/manifests/r208-tf-sd-driver.v142-frozen.json'
        tf = load(tf_path)
        storage = m['driver_artifact']
        self.assertEqual(tf['latest_ci']['run_id'], storage['run_id'])
        self.assertEqual(tf['latest_ci']['commit'], SOURCE)
        self.assertEqual(tf['latest_ci']['status'], 'success')
        self.assertEqual(tf['expected']['driver_archive_sha256'], storage['archive']['sha256'])
        self.assertEqual(tf['latest_ci']['bundle_manifest_sha256'], storage['bundle_manifest_sha256'])
        self.assertEqual([d['role'] for d in storage['drivers']], ['tf-storage', 'userdata-window'])
        self.assertEqual(m['goal5_stage3']['source_hash_audit']['expected_target_sha256'], sha(tf_path))
        producer_sources = {path: digest for driver in storage['drivers']
                            for path, digest in driver['source_files'].items()}
        superseded = load(ROOT / V144_TF)['source_files']
        for mapping in [tf['source_files'], tf['driver']['source_sha256']]:
            for path, digest in producer_sources.items():
                self.assertEqual(mapping[path], digest, path)
            for path, digest in mapping.items():
                if path in producer_sources:
                    continue
                if path in SUPERSEDED_BY_V144:
                    self.assertEqual(sha(ROOT / path), superseded[path], path)
                    self.assertEqual(superseded[path], SUPERSEDED_BY_V144[path], path)
                else:
                    self.assertEqual(sha(ROOT / path), digest, path)
        self.assertIs(tf['device_run_allowed'], False)
        self.assertIs(m['goal5_stage3']['cache_grant']['fields']['approved'], False)

    def test_v144_refreeze_changes_only_the_superseded_build_script_pin(self):
        v142 = load(ROOT / 'ci/manifests/r208-tf-sd-driver.v142-frozen.json')
        v144 = load(ROOT / V144_TF)
        self.assertEqual(v144['source_files'].keys(), v142['source_files'].keys())
        changed = {path for path in v142['source_files'] if v142['source_files'][path] != v144['source_files'][path]}
        self.assertEqual(changed, set(SUPERSEDED_BY_V144))
        self.assertEqual(sha(ROOT / V144_TF), V144_TF_SHA)
        for key in ('driver', 'latest_ci', 'expected', 'storage_driver_bundle', 'device_run_allowed'):
            self.assertEqual(v144[key], v142[key], key)
        for path in SUPERSEDED_BY_V144:
            self.assertEqual(sha(ROOT / path), v144['source_files'][path], path)

    def test_expanded_layout_and_aux_library_are_pinned_in_both_documents(self):
        m = load(MANIFEST)
        p = load(ROOT / m['source_provenance'])
        self.assertEqual(m['package_layout'], p['package_layout'])
        layout = m['package_layout']
        self.assertEqual(layout['boot_args_floor'], '0xa1400000')
        self.assertEqual(layout['minimum_kernel_headroom_bytes'], 1048576)
        self.assertEqual(layout['planner_target_headroom_bytes'], 2097152)
        for path, digest in layout['implementation'].items():
            self.assertEqual(sha(ROOT / path), digest)
        aux = m['goal5_stage3']['workflow_inputs']
        self.assertEqual(aux, p['workflow_inputs'])
        self.assertEqual(sha(ROOT / aux['aux_lib_archive']), aux['aux_lib_archive_sha256'])

if __name__ == '__main__':
    unittest.main()
