"""v143 v28 document projection contracts; no build or final-kernel acceptance."""
import hashlib
import importlib.util
import json
from pathlib import Path
import unittest

ROOT = Path(__file__).resolve().parents[1]
MANIFEST = 'ci/native-build-manifest.r208-ios12-bringup-v143-unified.json'
V142_MANIFEST = 'ci/native-build-manifest.r208-ios12-bringup-v142-unified.json'
ARCHIVE = 'ci/aux-libs/libY35aAux-v28.a'
DIGEST = '6015e56a34f8923c4a6cb020c5437b1f0667928eafb2a9b2dfc81f85527a4eb7'
PACKAGE_COMMIT = '3a9aa2f63fef40dc3bcfd3f7f18f19363b67fdbd'
SOURCE_REF = '494ffe1c29d37ca720c37328feb83069c9641b67'
FROZEN = {
    "ci/aux-libs/libY35aAux-v17.a": "45092d345dc4e3bbbd2886f9a9ef87f111b8007b80f5b74230c4af82334a66ea",
    "ci/aux-libs/libY35aAux-v18.a": "75d4a624cb87012b14feafd3a1de97cf81d7f2c8f39b2f1c128fad06446361ee",
    "ci/aux-libs/libY35aAux-v19.a": "768beb677b934f3730e7aa6d76929aae1cdaca52592257b3dc9a2aa6ff73f22c",
    "ci/aux-libs/libY35aAux-v20.a": "6a0e0a7af01e09464319d2949276d7b5eaca7b3da20302d6f8573c1603583cbc",
    "ci/aux-libs/libY35aAux-v21.a": "f03cd32fcbf5346c785239ca70bc2143bceba7009c86bedc5d6bbf88d0729733",
    "ci/aux-libs/libY35aAux-v23.a": "fa3b65c7727932819d033f4b08fc35da6aaf1b53821f3e8374fa7cae13dfd114",
    "ci/aux-libs/libY35aAux-v25.a": "3fff7a8b985a4b3f939ae1681c35464a1cbe73340cf271c03429787ae18cb075",
    "ci/aux-libs/libY35aAux-v26.a": "27da624c554fffd273fcff36f84ab585447d72613f713dba11d790a8dfbe1e72",
    "ci/aux-libs/libY35aAux-v27c.a": "e28b0191593acc26cc0285182ddac3c81388fb07cacb44201ce8eebb530c74e4",
    "ci/native-build-manifest.r208-ios12-bringup-v123-goal5-stage3.json": "d4fbe73c366dac7162cc6eaeddb5d0ec555c24eba8b3374260866b74e061d916",
    "ci/native-build-manifest.r208-ios12-bringup-v124-unified.json": "add4eb95d1d4008df9d46a5030baacb9c0337681bb1bab8264582f01a4587892",
    "ci/native-build-manifest.r208-ios12-bringup-v125-unified.json": "4596708e32bc307c64a6aa9cc3ef5e12f55c5c6621c5ab117a73991597761398",
    "ci/native-build-manifest.r208-ios12-bringup-v126-unified.json": "bd3e68879f6683d56630200a11f03a91da5f3676848745ef871047dada6cb4c2",
    "ci/native-build-manifest.r208-ios12-bringup-v127-unified.json": "e443acf0baac3cfa3a3bbc0b10f8001acfda3a7dbe6922a3b2e68632f0bd4b9c",
    "ci/native-build-manifest.r208-ios12-bringup-v128-unified.json": "5d9b2524ce33cd1663b4fadf9b624d0366b16d761f4b957a355a3ba646f1a284",
    "ci/native-build-manifest.r208-ios12-bringup-v129-unified.json": "a00988c90a1bebaf09fe4db26712d912092d4b2633a652b81333ea5d97edc731",
    "ci/native-build-manifest.r208-ios12-bringup-v130-unified.json": "fcb27ab9c5ff74a8eac95e2350361863ed574ea990ba466a10f3a774e9cad3d4",
    "ci/native-build-manifest.r208-ios12-bringup-v131-k7off-bisect.json": "fa796574220373edb62d9788bf8b022516dd77c9969ec96fafa7f37cebd84f29",
    "ci/native-build-manifest.r208-ios12-bringup-v132-unified.json": "ded821901fb8c88c96755cbab282a0a370cb4dbf8887788e6d1b182a60a31f35",
    "ci/native-build-manifest.r208-ios12-bringup-v133-unified.json": "e6f619a936764798e6ceb85dfd527500eabeffa4ddf79deb6c488ee60a4f4dcf",
    "ci/native-build-manifest.r208-ios12-bringup-v134-unified.json": "38fa28a720cc14bcf16ba97cf20d6a5d74b07d3b48e18fed1389e545659b8391",
    "ci/native-build-manifest.r208-ios12-bringup-v135-unified.json": "541c843d0aaf34f3525ea3314b90ce2b110f71589523d7ea2016b1ae04009243",
    "ci/native-build-manifest.r208-ios12-bringup-v136-unified.json": "151b1775efcf95fd0035af8ffdaba95050e53cb0f8c0ddf354f9bb53460bff19",
    "ci/native-build-manifest.r208-ios12-bringup-v137-unified.json": "7d72f879bf3e4c6bf13abc51ecc613e1a5053a0d3527901fce5f6b9f8ca5addd",
    "ci/native-build-manifest.r208-ios12-bringup-v138-unified.json": "60632c5464c0fd4e7187042e895c65e8f6a8e9ed375a6d08d1f639e47c32f7d3",
    "ci/native-build-manifest.r208-ios12-bringup-v139-unified.json": "322675ef45298ba53995520bfe9d6a8292922c0ab020c035a9fe6242545c8833",
    "ci/native-build-manifest.r208-ios12-bringup-v140-unified.json": "a88810736be1b6d78db667843e31c2b8ad562c4bca75e0fb81cbf104dff3f6c5",
    "ci/native-build-manifest.r208-ios12-bringup-v141-unified.json": "f416f64bcfab687305acf7c345a800ebc696f14649339f7ef7d5bdb34b33eb3e",
    "ci/native-build-manifest.r208-ios12-bringup-v142-phase1.json": "69dcf7d980ff1eeef0c30f2958fa0b9b634d3f9b377a26aaca7e8a5b04373a1e",
    "ci/native-build-manifest.r208-ios12-bringup-v142-unified.json": "18a350369899ada647c7f6ae028b121648f95de4fbb0eed777273859dc02207e",
    "ci/native-source-provenance.r208-ios12-bringup-v125-unified.json": "edeb1d0be2f673384cbc9012a5cb5e88e417248eda34d8370750a4c7bf5aa281",
    "ci/native-source-provenance.r208-ios12-bringup-v126-unified.json": "1e619f728e8729e1252bbc8a9a487e326a448754daec36fd12a26d13b4b22ba2",
    "ci/native-source-provenance.r208-ios12-bringup-v127-unified.json": "42a7442c7f15f8b258a0095e96165f235d86e08ac44842466cfad2f1fb59e5cc",
    "ci/native-source-provenance.r208-ios12-bringup-v128-unified.json": "efcf067cf0e22ceed44a35c039c00eea0009cc9b6043ff166f45c45d1f1cc4fe",
    "ci/native-source-provenance.r208-ios12-bringup-v129-unified.json": "2702f99cec48f705cd8b8d777025a68faa98061e9a29badb7094fdbabfd93ccb",
    "ci/native-source-provenance.r208-ios12-bringup-v130-unified.json": "9c8a18a0fa5b796eeaac4fe6dcd1f690fa9d334585b0b26ef703ba4290675cf6",
    "ci/native-source-provenance.r208-ios12-bringup-v131-k7off-bisect.json": "ae1f8dd59edc05f6871456314219b2f175886e5f2b545830892325b3383bcd6b",
    "ci/native-source-provenance.r208-ios12-bringup-v132-unified.json": "b2afb32fd1574c7a426262504d01902d807acabfca2ea0114a57b2d1e8752964",
    "ci/native-source-provenance.r208-ios12-bringup-v133-unified.json": "dedf2c981fb837bf3aaceeaae7fc88e6409b349415f58da464f99a2268867616",
    "ci/native-source-provenance.r208-ios12-bringup-v134-unified.json": "bdf0082220511225d9fd5169b1319b1922ebd137cf37a2ecfeda86cff4a26dcb",
    "ci/native-source-provenance.r208-ios12-bringup-v135-unified.json": "76ecbbe945ced392bc06488501e8b0f41e05ef309bc8cdec964752b815b76949",
    "ci/native-source-provenance.r208-ios12-bringup-v136-unified.json": "bcc600ce3e9497656f35449472b15987164051886e88868f45be0812dd24110b",
    "ci/native-source-provenance.r208-ios12-bringup-v137-unified.json": "8107b916dd509b9bff76bc90818c03d2646c5ceceb789212ded1353e94cbe18a",
    "ci/native-source-provenance.r208-ios12-bringup-v138-unified.json": "45938a6b1e757cb62adda574bec4b78c855f3e18b02cb32f3cbd96fdc6693f62",
    "ci/native-source-provenance.r208-ios12-bringup-v139-unified.json": "1d73a9c4477d71bbd416520464651aeb9d0de6042fd2f7501866ab3e2dde6fcd",
    "ci/native-source-provenance.r208-ios12-bringup-v140-unified.json": "03251b296e3a5aff34c493e7e26eecf372cacae9e42bf58fd1c8c978906d87ea",
    "ci/native-source-provenance.r208-ios12-bringup-v141-unified.json": "f8e45cb079b0079d2074b84018cbb3236cfa40219bf73f99b9ed39897b333666",
    "ci/native-source-provenance.r208-ios12-bringup-v142-phase1.json": "afc3dfef947dfb995da62d7309e7755469d23a0167de1056469e869a8740be9e",
    "ci/native-source-provenance.r208-ios12-bringup-v142-unified.json": "04a0993f9cdc4b7a5b717f821da158935741754c8439d708660b916af5a26ae8",
    "ci/v142-bound-artifacts.json": "0543a5b6f883594ba60717d98f7a1002bf28dc0bf180a7e97d6b6403ec561477",
    "ci/v143-bound-artifacts.json": "16838dbbf4322f30272ec30dfcedbac119442f5a8f1986ebc8495b73d5fbb402",
    "patches/xnu/native-y35a-pshold-v3-default-on.patch": "883f502b7701b5d2913a1fec20fa6410fe3bf2e8988e1c865ba9832d2ac29761",
    "tests/test_v141_native_binding_contract.py": "878baced4f289c3f1de21f2ec95fdd39bcabfab84e51a433a2a4c361f6c0920b",
    "tests/test_v142_native_binding_contract.py": "16e3b41635789f6b701869660122afa45c684e237b7eeb2a1c199297c09ef839",
    "tests/test_v143_patch_stack_contract.py": "4ce3be98f46b69525a8a0793f722c8ad894a75e82d9250211a06f6bd9ce01193"
}
EXTRA_FROZEN = {'ci/manifests/r208-tf-sd-driver.v142-frozen.json': '8215a7b97331722018ebc50783ac7c370b6fad6bb8c0746755e051dc74f54f6d',
    'ci/manifests/r208-tf-sd-driver.v144-frozen.json': 'd7c116b3d01ed4d3af49ea6dc199f169eb2df228b742dc364a8ce0396ab91c68',
    'scripts/y35a/build_arm_driver_4903.py': '76ae58c14bc7795b21ca1e5bc2086ac18b3d1bf98fcc8af92fd3f9450b8f91f8'}

def load(path):
    return json.loads((ROOT / path).read_text())

def sha(path):
    return hashlib.sha256((ROOT / path).read_bytes()).hexdigest()

class V143NativeBindingTests(unittest.TestCase):
    def setUp(self):
        self.m = load(MANIFEST)
        self.p = load(self.m['source_provenance'])

    def test_new_archive_bytes_are_pinned(self):
        self.assertEqual(sha(ARCHIVE), DIGEST)
        self.assertEqual((ROOT / ARCHIVE).stat().st_size, 201576)

    def test_all_three_aux_binding_copies_agree(self):
        expected = dict(aux_lib_archive=ARCHIVE, aux_lib_archive_sha256=DIGEST)
        self.assertEqual(self.m['goal5_stage3']['workflow_inputs'], expected)
        self.assertEqual(self.p['goal5_stage3']['workflow_inputs'], expected)
        self.assertEqual(self.p['workflow_inputs'], expected)

    def test_provenance_bytes_match_manifest_pin(self):
        self.assertEqual(sha(self.m['source_provenance']), self.m['source_provenance_sha256'])

    def test_candidate_and_m7_identity_are_consistent(self):
        self.assertEqual(self.p['candidate'], 'r208-ios12-bringup-v143-unified')
        self.assertEqual(self.p['m7_bringup'], self.m['m7_bringup'])
        self.assertEqual(self.m['m7_bringup']['name'], self.p['candidate'])
        self.assertEqual(self.p['source_provenance'], self.m['source_provenance'])

    def test_source_ref_remains_xnu_not_package_commit(self):
        self.assertEqual(self.m['source_ref'], SOURCE_REF)
        self.assertEqual(self.p['source']['commit'], SOURCE_REF)
        self.assertNotEqual(self.m['source_ref'], PACKAGE_COMMIT)

    def test_all_frozen_baseline_files_and_tf_receipt_remain_byte_exact(self):
        for path, digest in {**FROZEN, **EXTRA_FROZEN}.items():
            with self.subTest(path=path):
                self.assertEqual(sha(path), digest, path)

    def test_only_order166_changes_in_the_167_patch_stack(self):
        old = load(V142_MANIFEST)
        self.assertEqual(self.m['patches'][:166], old['patches'][:166])
        self.assertEqual(self.m['patches'][166]['sha256'], '933199b4e70210c443af96c12ba625ca41eb9f3721d0b65ae3500f659c9c4943')
        self.assertEqual(self.m['patches'], self.p['patches'])
        self.assertEqual([p['order'] for p in self.m['patches']], list(range(167)))
        for entry in self.m['patches']:
            self.assertEqual(sha(entry['path']), entry['sha256'])
        self.assertEqual(self.m['patches'][143]['path'], 'patches/xnu/native-y35a-pshold-v3-default-on.patch')

    def test_phase1_receipts_stay_bound_to_historical_producer(self):
        old = load(V142_MANIFEST)
        for document in (self.m, self.p):
            self.assertEqual(document['phase1_artifact_receipts'], old['phase1_artifact_receipts'])
        ref = self.m['phase1_artifact_receipts']
        self.assertEqual(sha(ref['path']), ref['sha256'])
        self.assertEqual(load(ref['path'])['source_commit'], '371085883601fafcf59d571bf7561dc4c443caec')

    def test_workflow_plan_execute_keep_the_same_aux_argument_forwarding(self):
        text = (ROOT / '.github/workflows/unixnu-native-build.yml').read_text()
        for name in ('Validate native manifest and print command', 'Run native build'):
            step = text.split('- name: ' + name, 1)[1].split('- name:', 1)[0]
            self.assertEqual(step.count('${AUX_LIB_ARCHIVE:+--aux-lib-archive'), 1)
            self.assertEqual(step.count('${AUX_LIB_ARCHIVE_SHA256:+--aux-lib-sha256'), 1)
        runner = (ROOT / 'scripts/ci/run_native_build.py').read_text()
        self.assertIn('command.extend(["--aux-lib-archive", str(args.aux_lib_archive.resolve())])', runner)
        self.assertIn('command.extend(["--aux-lib-sha256", args.aux_lib_sha256])', runner)

    def test_make_command_force_loads_one_aux_archive(self):
        path = ROOT / 'scripts/build-xnu-4903-native.py'
        spec = importlib.util.spec_from_file_location('v143_v28_native_builder', path)
        builder = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(builder)
        command = builder.make_step_command('build', run_root=ROOT / 'not-created-run',
            source=ROOT / 'not-created-xnu', fakeroot=ROOT / 'not-created-fakeroot',
            overlay=ROOT / 'not-created-overlay', make=Path('/usr/bin/make'),
            host_sdkroot=ROOT / 'not-created-sdk', toolchain=ROOT / 'not-created-tools',
            memory_bytes=1073741824, physical_cpu_count=1, logical_cpu_count=1, jobs=1,
            host_os_version='offline-command-only', aux_lib_archive=ROOT / ARCHIVE)
        link = next(arg for arg in command if arg.startswith('LD_KERNEL_LIBS='))
        self.assertEqual(link.count('-Wl,-force_load,' + str(ROOT / ARCHIVE)), 1)
        self.assertEqual(link.count('libY35aAux'), 1)
        self.assertNotIn('v27c', link)

    def test_original_and_supplemental_gate_sources_keep_their_hashes(self):
        self.assertEqual(sha('scripts/ci/check_goal57_obj_and_mutex.py'),
                         '393ca2b43d5f7b61ef8577e3d9769e3404bf8e22c4fd6b7e3836833815fdb777')
        self.assertEqual(sha('scripts/ci/gate_v143_pshold_object.py'),
                         '44a1e3be6eae33389390dc724bbc53b6eeec52f320af5e23d6990408cd84b56f')

if __name__ == '__main__':
    unittest.main()
