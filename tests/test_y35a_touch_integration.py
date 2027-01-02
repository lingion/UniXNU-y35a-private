"""Contract: Y35A touch T4.3 build and CI integration (QcomQupI2c + QcomTouch).

Locks the facts that have to agree across files: the two personality patches,
the ADT nodes and the driver probes, the staged source closure of the 4903
builder, what components.toml declares, the baseline link order and the CI
path filters. Nothing here links a kernel or touches a device.
"""

from __future__ import annotations

import importlib.util
from pathlib import Path
import re
import struct
import sys
import unittest


ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'scripts/y35a'))

from make_adt import make_tree  # noqa: E402
from test_board_adt import decode  # noqa: E402


def load(name: str, rel: str):
    spec = importlib.util.spec_from_file_location(name, ROOT / rel)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


BUILDER = load('touch_contract_builder', 'scripts/y35a/build_arm_driver_4903.py')
COVERAGE = load('touch_contract_coverage', 'tests/test_y35a_workflow_path_coverage.py')

TOUCH = ('QcomQupI2c', 'QcomTouch')
BUS_CPP = 'drivers/QcomQupI2c/NativeQupI2c.cpp'
HID_CPP = 'drivers/QcomTouch/NativeHidDigitizer.cpp'
WORKFLOW = '.github/workflows/y35a-driver-host-suites.yml'
SUITES = (
    'drivers/QcomQupI2c/Test/i2c_host.cpp',
    'drivers/QcomSdcc/Test/sdcc_host.cpp',
    'drivers/QcomSdcc/Test/sdcc_store.cpp',
    'drivers/QcomSdcc/Test/sdcc_rootfs_pio.cpp',
    'drivers/QcomSdcc/Test/sdcc_failure_snapshot.cpp',
    'drivers/QcomTouch/Test/touch_host.cpp',
    'drivers/QcomTouch/Test/leftkey_host.cpp',
    'drivers/QcomTouch/Test/capkeys_251_host.cpp',
    'drivers/QcomTouch/Test/scanpdt_bounds_host.cpp',
    'drivers/HidShim4903/Test/hid_phaseb_host.cpp',
    'drivers/HidShim4903/Test/hid_wire12_host.cpp',
    'drivers/HidShim4903/Test/hid_buttons_host.cpp',
    'drivers/HidShim4903/Test/hid_swipe_test_host.cpp',
    'drivers/HidShim4903/Test/hid_edgemask_host.cpp',
    'drivers/HidShim4903/Test/hid_edge_latch_host.cpp',
    'drivers/HidShim4903/Test/hid_ring_trunc_host.cpp',
    'drivers/HidShim4903/Test/hid_queue_bounds_host.cpp',
)
WATCHED = SUITES + (
    BUS_CPP,
    HID_CPP,
    'components.toml',
    'patches/arm-driver-4903/0007-qcom-touch-personality.patch',
    'patches/xnu/native-touch-personality.patch',
    'scripts/y35a/build_arm_driver_4903.py',
    'scripts/y35a/make_adt.py',
    'scripts/build-xnu-4k-baseline.sh',
    'tests/test_y35a_touch_integration.py',
)


def read(rel: str) -> str:
    return (ROOT / rel).read_text(encoding='utf-8')


def personalities(rel: str) -> list[dict[str, str]]:
    lines = [line[1:] for line in read(rel).splitlines() if line[:1] in (' ', '+')]
    start = lines.index('#if defined(XNU_NATIVE_TOUCH) && XNU_NATIVE_TOUCH')
    block = lines[start:lines.index('#endif', start)]
    text = ''.join(re.findall(r'"(.*)"', '\n'.join(block)))
    return [
        {key: value.strip().strip("'") for key, value in
         re.findall(r"'(\w+)'\s*=\s*([^;]+);", body)}
        for body in re.findall(r'\{(.*?)\}', text)
    ]


def bus_node():
    root, _ = decode(make_tree(random_seed=bytes(64)))
    return root[1]['arm-io'][1]['qup_i2c5']


def component_block(name: str) -> str:
    for block in read('components.toml').split('[[component]]'):
        if re.search(rf'^id = "{name}"$', block, re.MULTILINE):
            return block
    raise AssertionError(f'components.toml has no component {name}')


def field(block: str, key: str):
    match = re.search(rf'^{key} = (.+)$', block, re.MULTILINE)
    return match.group(1) if match else None


class PersonalityContract(unittest.TestCase):
    def test_4903_and_baseline_patches_publish_identical_entries(self):
        new = personalities('patches/arm-driver-4903/0007-qcom-touch-personality.patch')
        self.assertEqual(new, personalities('patches/xnu/native-touch-personality.patch'))
        self.assertEqual([entry['IOClass'] for entry in new],
                         ['NativeQupI2c', 'NativeHidDigitizer'])
        self.assertEqual(new[1]['IOProviderClass'], new[0]['IOClass'])

    def test_bus_personality_name_matches_adt_nub_and_probe(self):
        name = personalities(
            'patches/arm-driver-4903/0007-qcom-touch-personality.patch')[0]['IONameMatch']
        compatible = bus_node()[0]['compatible']
        self.assertEqual(compatible, name.encode() + b'\0')
        self.assertIn(f'compatible->getLength() != {len(compatible)}', read(BUS_CPP))
        self.assertIn(f'"{name}", {len(compatible)}', read(BUS_CPP))

    def test_adt_child_agrees_with_the_core_defaults(self):
        child = bus_node()[1]['rmi4'][0]
        rmi = read('drivers/QcomTouch/RmiCore.h')
        for symbol, key in (('TS_DIM', 'ts-dimension'), ('LCD_DIM', 'lcd-dimension')):
            pair = re.search(rf'constexpr Dim {symbol} = \{{(\d+), (\d+)\}};', rmi)
            self.assertEqual(struct.unpack('<2I', child[key]),
                             tuple(map(int, pair.groups())))
        boot = read('drivers/QcomTouch/DigitizerBoot.h')
        address = re.search(r'slave_addr = (0x[0-9a-f]+);', boot).group(1)
        self.assertEqual(struct.unpack('<I', child['reg'])[0], int(address, 16))

    def test_every_dt_property_the_bus_reads_exists_in_the_adt(self):
        keys = re.findall(r'rmi->getProperty\("([^"]+)"\)', read(BUS_CPP))
        self.assertGreaterEqual(len(keys), 7)
        child = bus_node()[1]['rmi4'][0]
        for key in keys:
            self.assertIn(key, child)


class BuilderContract(unittest.TestCase):
    def test_staged_sources_close_over_every_local_include(self):
        for component in TOUCH:
            files = (BUILDER.component_source_files(component)
                     + BUILDER.component_dependency_headers(component))
            staged = {path.resolve() for path in files}
            for path in files:
                for name in re.findall(r'^#include "([^"]+)"',
                                       path.read_text(encoding='utf-8'), re.MULTILINE):
                    self.assertIn((path.parent / name).resolve(), staged,
                                  f'{path.name} includes unstaged {name}')

    def test_dispatchers_accept_both_components(self):
        for component in TOUCH:
            with self.subTest(component=component):
                self.assertEqual(BUILDER.component_patches(component), [])
                self.assertEqual(BUILDER.component_support_sources(component), [])
                self.assertEqual(BUILDER.component_defines(component),
                                 ['-DXNU_NATIVE_TOUCH=1'])
                self.assertTrue(BUILDER.component_personality_patch(component).is_file())
                self.assertIn(ROOT / 'drivers' / component
                              / BUILDER.component_entry_source(component),
                              BUILDER.component_source_files(component))

    def test_components_toml_agrees_with_the_builder(self):
        for component in TOUCH:
            with self.subTest(component=component):
                declared = BUILDER.component_integration(component)
                block = component_block(component)
                self.assertEqual(field(block, 'integration_role'), f'"{declared["role"]}"')
                self.assertEqual(field(block, 'force_load'),
                                 str(declared['force_load']).lower())
                # No kernel link channel exists yet, so neither side may name one.
                self.assertIsNone(declared['consumer'])
                self.assertIsNone(field(block, 'consumer_4903'))
                self.assertIsNotNone(field(block, 'link_blocker_4903'))

    def test_every_declared_4903_builder_path_exists(self):
        scripts = re.findall(r'^build_4903 = \["([^"]+)"', read('components.toml'),
                             re.MULTILINE)
        self.assertGreaterEqual(len(scripts), 4)
        for script in scripts:
            self.assertTrue((ROOT / script).is_file(), script)


class LinkAndCiContract(unittest.TestCase):
    def test_baseline_links_bus_first_and_tracks_both_archives(self):
        script = read('scripts/build-xnu-4k-baseline.sh')
        self.assertIn('-Wl,-force_load,$QUP_I2C_ARCHIVE -Wl,-force_load,$TOUCH_ARCHIVE', script)
        stamp = script[script.index('python3 - "${XNU_NATIVE_AES:-0}"'):]
        stamp = stamp[:stamp.index("<<'PY'")]
        for archive in ('qcom-qup-i2c/libQcomQupI2c.a', 'qcom-touch/libQcomTouch.a'):
            self.assertIn(f'"$NATIVE_TOUCH" "$ROOT/build/{archive}"', stamp)

    def test_workflow_watches_touch_inputs_on_both_events(self):
        text = read(WORKFLOW)
        for event in ('push', 'pull_request'):
            paths = COVERAGE.workflow_paths(text, event)
            for item in WATCHED:
                with self.subTest(event=event, item=item):
                    self.assertTrue(COVERAGE.covered(paths, item))

    def test_workflow_runs_every_host_suite(self):
        present = sorted(
            str(path.relative_to(ROOT))
            for component in ('QcomQupI2c', 'QcomSdcc', 'QcomTouch', 'HidShim4903')
            for path in (ROOT / 'drivers' / component / 'Test').glob('*.cpp'))
        self.assertEqual(present, sorted(SUITES))
        jobs = read(WORKFLOW).split('\njobs:', 1)[1]
        for suite in SUITES:
            self.assertIn(suite, jobs)


if __name__ == '__main__':
    unittest.main()
