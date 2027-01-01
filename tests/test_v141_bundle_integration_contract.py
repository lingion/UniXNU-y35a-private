"""Keep the v141 producer regressions executable and original assertions intact."""
from pathlib import Path
import hashlib
import json
import yaml

ROOT = Path(__file__).resolve().parents[1]

def workflow(name):
    return yaml.safe_load((ROOT / '.github/workflows' / name).read_text())

def commands(job):
    return chr(10).join(step.get('run', '') for step in job['steps'])

def test_retained_sdcc_assertions_are_identical_to_eb64c5c():
    expected = {
        'sdcc_host.cpp': 'f95fd023c679e5d77bc70a1f9a6d9b35bdf46dd32fde79048690298cc500ede9',
        'sdcc_store.cpp': 'cb72dff27e55124fa31c243b433cc0902654b47e379a92b8808b742e0cee2171',
    }
    for name, digest in expected.items():
        assert hashlib.sha256((ROOT / 'drivers/QcomSdcc/Test' / name).read_bytes()).hexdigest() == digest

def test_formal_host_ci_keeps_original_and_new_regressions_executable():
    job = workflow('y35a-driver-host-suites.yml')['jobs']['host-suites']
    text = commands(job)
    loop = text.split('for suite in', 1)[1].split('do', 1)[0]
    required = [
        'drivers/HidShim4903/Test/hid_edgemask_host.cpp',
        'drivers/QcomSdcc/Test/sdcc_host.cpp',
        'drivers/QcomSdcc/Test/sdcc_store.cpp',
        'drivers/QcomSdcc/Test/sdcc_rootfs_pio.cpp',
        'drivers/QcomSdcc/Test/sdcc_failure_snapshot.cpp',
    ]
    positions = [loop.index(path) for path in required]
    assert positions == sorted(positions)
    assert 'run_sdcc_wrapper_regression.py' in text
    assert 'tests/armcpu/test_armcpu_quad_race_host.cpp' in text
    assert '-DRED_NO_WAIT' in text and 'if "$RUNNER_TEMP/armcpu_quad_red"' in text
    assert '-fsanitize=address,undefined' in text and '-pthread' in text

def test_audio_wire_contract_runs_with_the_real_driver_in_all_standards():
    job = workflow('r208-audio-validation.yml')['jobs']['contracts']
    steps = [step['run'] for step in job['steps'] if 'run' in step and 'test_audio_abi_contract.cpp' in step['run']]
    assert len(steps) == 1
    text = steps[0]
    for fragment in ['for std in 11 14 17', 'QcomAudioNullSinkDriver.cpp', 'QcomAudioNullSinkV3.cpp', 'mock_iokit_host.cpp', '-fsanitize=address,undefined', 'audio_abi_host_cxx$std']:
        assert fragment in text
    assert text.count('audio_abi_host_cxx$std') == 2

def test_armcpu_payload_uses_the_manifest_v2_name_and_exact_bytes():
    patch = ROOT / 'patches/xnu/0016-y35a-armcpu-quad-race-fix.patch'
    assert hashlib.sha256(patch.read_bytes()).hexdigest() == '195a35b169384022f7b42fa08deab32d41e1c8a3b65078d2494a2c33b2e60fd2'

def test_tf_source_maps_bind_the_current_producer_inputs():
    manifest = json.loads((ROOT / 'ci/manifests/r208-tf-sd-driver.json').read_text())
    for mapping in [manifest['source_files'], manifest['driver']['source_sha256']]:
        for path, digest in mapping.items():
            assert hashlib.sha256((ROOT / path).read_bytes()).hexdigest() == digest, path
    assert manifest['device_run_allowed'] is False
    if manifest['latest_ci']['status'] == 'pending':
        assert manifest['expected']['driver_archive_sha256'] is None
