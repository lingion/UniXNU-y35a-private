"""Freeze the ordered v141 core and the real Phase 1 artifact bindings."""
import hashlib
import json
from pathlib import Path
import unittest

ROOT = Path(__file__).resolve().parents[1]
MANIFEST = ROOT / 'ci/native-build-manifest.r208-ios12-bringup-v141-unified.json'
SOURCE = '32026779040fe9d621fb2ff99ad18cd5471fda06'

def load(path):
    return json.loads(path.read_text())

def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()

class V141NativeBindingTests(unittest.TestCase):
    def test_camera_precedes_wifi_and_armcpu_is_last_without_changing_v140(self):
        m = load(MANIFEST)
        old = load(ROOT / 'ci/native-build-manifest.r208-ios12-bringup-v140-unified.json')
        patches = m['patches']
        self.assertEqual(len(patches), 164)
        self.assertEqual(patches[:162], old['patches'])
        self.assertEqual([x['order'] for x in patches], list(range(164)))
        self.assertEqual(len({x['path'] for x in patches}), 164)
        self.assertEqual([x['path'] for x in patches[161:]], [
            'patches/xnu/0015-qcom-camera-personality.patch',
            'patches/xnu/0014-qcom-wcnss-wifi-personality.patch',
            'patches/xnu/0016-y35a-armcpu-quad-race-fix.patch',
        ])
        for entry in patches:
            self.assertEqual(entry['target_tree'], 'xnu-source')
            self.assertEqual(sha(ROOT / entry['path']), entry['sha256'])

    def test_provenance_and_all_consumed_driver_pins_match(self):
        m = load(MANIFEST)
        p = load(ROOT / m['source_provenance'])
        self.assertEqual(sha(ROOT / m['source_provenance']), m['source_provenance_sha256'])
        self.assertEqual(m['patches'], p['patches'])
        self.assertEqual(m['m7_bringup'], p['m7_bringup'])
        self.assertEqual(m['m7_bringup']['adds'], m['patches'][162:])
        self.assertEqual(m['m7_bringup']['patch_count'], 164)
        self.assertEqual(m['source_ref'], '494ffe1c29d37ca720c37328feb83069c9641b67')
        self.assertEqual(m['_v141_preparation']['expected_package_source_commit'], SOURCE)
        self.assertEqual(m['_v141_preparation']['status'], 'READY_FOR_CI')
        for kind in ['audio', 'battery', 'gpu', 'camera', 'input', 'wifi', 'display', 'storage']:
            key = 'driver_artifact' if kind == 'storage' else kind + '_driver_artifact'
            self.assertEqual(m[key], p[key])
            self.assertEqual(m[key]['head_sha'], SOURCE)
            self.assertEqual(m[key]['run_id'], m['m7_bringup']['driver_pins'][kind + '_run_id'])
            self.assertEqual(m['m7_bringup']['driver_pins'][kind + '_commit'], SOURCE)
        self.assertEqual(m['m7_bringup']['driver_pins']['commit'], SOURCE)

    def test_receipts_preserve_all_seventeen_artifacts_and_successful_producers(self):
        m = load(MANIFEST)
        reference = m['phase1_artifact_receipts']
        path = ROOT / reference['path']
        self.assertEqual(sha(path), reference['sha256'])
        receipts = load(path)
        self.assertEqual(receipts['source_commit'], SOURCE)
        self.assertEqual(len(receipts['artifacts']), 17)
        self.assertEqual(len({a['artifact_id'] for a in receipts['artifacts']}), 17)
        self.assertEqual(len(receipts['workflow_results']), 11)
        for run in receipts['workflow_results']:
            self.assertEqual((run['status'], run['conclusion'], run['head_sha']), ('completed', 'success', SOURCE))
        for artifact in receipts['artifacts']:
            self.assertTrue(artifact['api_digest'].startswith('sha256:'))
            self.assertEqual(len(artifact['api_digest']), 71)
            self.assertGreater(artifact['size'], 0)
        self.assertEqual(set(receipts['additional_bundles']), {'sdcc2', 'periph'})
        for rec in receipts['additional_bundles'].values():
            self.assertIn('not part of the 164-patch core', rec['native_consumer_status'])

    def test_tf_receipts_bind_both_roles_and_final_manifest_bytes(self):
        m = load(MANIFEST)
        # The v141 receipt binds historical bytes. v142 updates the active
        # source closure without rewriting that successful producer record.
        path = ROOT / 'ci/manifests/r208-tf-sd-driver.v141-frozen.json'
        tf = load(path)
        current_tf = load(ROOT / 'ci/manifests/r208-tf-sd-driver.json')
        storage = m['driver_artifact']
        self.assertEqual(tf['latest_ci']['status'], 'success')
        self.assertEqual(tf['latest_ci']['run_id'], storage['run_id'])
        self.assertEqual(tf['latest_ci']['commit'], SOURCE)
        self.assertEqual(tf['expected']['driver_archive_sha256'], storage['archive']['sha256'])
        self.assertEqual(tf['latest_ci']['bundle_manifest_sha256'], storage['bundle_manifest_sha256'])
        self.assertEqual(tf['latest_ci']['driver_manifest_sha256'], storage['drivers'][0]['driver_manifest_sha256'])
        self.assertEqual([d['role'] for d in tf['latest_ci']['drivers']], ['tf-storage', 'userdata-window'])
        self.assertEqual(m['goal5_stage3']['source_hash_audit']['expected_target_sha256'], sha(path))
        for mapping in [current_tf['source_files'], current_tf['driver']['source_sha256']]:
            for relative, expected in mapping.items():
                self.assertEqual(sha(ROOT / relative), expected, relative)
        self.assertIs(tf['device_run_allowed'], False)
        self.assertIs(m['goal5_stage3']['device_run_allowed'], False)
        self.assertIs(m['goal5_stage3']['cache_grant']['fields']['approved'], False)
        self.assertIs(current_tf['device_run_allowed'], False)
        self.assertIn(tf['latest_ci'], current_tf['historical_ci'])
        if current_tf['latest_ci']['status'] == 'pending':
            self.assertIsNone(current_tf['expected']['driver_archive_sha256'])

    def test_aux_v27c_binding_is_identical_in_both_workflow_inputs(self):
        m = load(MANIFEST)
        p = load(ROOT / m['source_provenance'])
        inputs = m['goal5_stage3']['workflow_inputs']
        self.assertEqual(inputs, p['workflow_inputs'])
        self.assertEqual(inputs['aux_lib_archive'], 'ci/aux-libs/libY35aAux-v27c.a')
        self.assertEqual(sha(ROOT / inputs['aux_lib_archive']), inputs['aux_lib_archive_sha256'])

if __name__ == '__main__':
    unittest.main()
