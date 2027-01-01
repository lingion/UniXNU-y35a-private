"""The v143 stack must stage and hash every directly included local header."""
import importlib.util
from pathlib import Path
import re
import pytest

ROOT = Path(__file__).resolve().parents[1]

def load(relative):
    spec = importlib.util.spec_from_file_location(Path(relative).stem + '_v143', ROOT / relative)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module

CHANNELS = [
    ('input', 'QcomQupI2c'), ('audio', 'QcomAudio'),
    ('battery', 'QcomBattery'), ('wifi', 'QcomWcnssWifi'),
]

def assert_local_include_closure(paths):
    staged = {p.resolve() for p in paths}
    for path in paths:
        for name in re.findall('^#include [" ]([^"]+)["]', path.read_text(), re.MULTILINE):
            dependency = (path.parent / name).resolve()
            assert dependency in staged, str(path.relative_to(ROOT)) + ' omits ' + name

@pytest.mark.parametrize('channel,component', CHANNELS + [('display', 'QcomDisplay')])
def test_bundle_receipt_covers_local_includes(channel, component):
    producer = load('scripts/ci/compile_r208_' + channel + '_bundle.py')
    files = [ROOT / p for p in producer.COMPONENTS[component]['files']]
    assert_local_include_closure(files)

@pytest.mark.parametrize('channel,component', CHANNELS)
def test_isolated_builder_stages_local_includes(channel, component):
    builder = load('scripts/y35a/build_arm_driver_4903.py')
    assert_local_include_closure(builder.component_source_files(component) +
                               builder.component_dependency_headers(component))


@pytest.mark.parametrize('suffix', ['phase1', 'unified'])
def test_bound_storage_sources_match_current_producer(suffix):
    import hashlib
    import json
    m = json.loads((ROOT / ('ci/native-build-manifest.r208-ios12-bringup-v142-' + suffix + '.json')).read_text())
    # New producer inputs must match disk; v142 artifact maps stay historical.
    active = json.loads((ROOT / 'ci/manifests/r208-tf-sd-driver.json').read_text())
    for mapping in [active['source_files'], active['driver']['source_sha256']]:
        for path, digest in mapping.items():
            assert hashlib.sha256((ROOT / path).read_bytes()).hexdigest() == digest, path
    frozen = ROOT / 'ci/manifests/r208-tf-sd-driver.v142-frozen.json'
    assert hashlib.sha256(frozen.read_bytes()).hexdigest() == m['goal5_stage3']['source_hash_audit']['expected_target_sha256']
    tf = json.loads(frozen.read_text())
    artifact_sources = {path: digest for driver in m['driver_artifact']['drivers']
                        for path, digest in driver['source_files'].items()}
    for mapping in [tf['source_files'], tf['driver']['source_sha256']]:
        for path, digest in artifact_sources.items():
            assert mapping[path] == digest, path
    historical = ROOT / 'ci/v142-bound-artifacts.json'
    assert hashlib.sha256(historical.read_bytes()).hexdigest() == '0543a5b6f883594ba60717d98f7a1002bf28dc0bf180a7e97d6b6403ec561477'
