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
