"""Contract: Y35A Phase-2 QcomDisplay (IOMobileFramebuffer shell).

Locks agreement between DisplayCore.h, boot_layout.Y35A_SPLASH, the
16G102-extracted selector ABI, the personality patch, components.toml and
the DisplayBundle script. No kernel link, no device.
"""
from __future__ import annotations

import importlib.util
from pathlib import Path
import re
import sys

import pytest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'scripts/y35a'))
import boot_layout  # noqa: E402

CORE = (ROOT / 'drivers/QcomDisplay/DisplayCore.h').read_text()
CPP = (ROOT / 'drivers/QcomDisplay/NativeDisplay.cpp').read_text()
HDR = (ROOT / 'drivers/QcomDisplay/NativeDisplay.h').read_text()
PATCH = (ROOT / 'patches/arm-driver-4903/0008-qcom-display-personality.patch').read_text()


def load(name, rel):
    spec = importlib.util.spec_from_file_location(name, ROOT / rel)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


BUNDLE = load('display_bundle', 'scripts/ci/compile_r208_display_bundle.py')


def const(name):
    return int(re.search(rf'constexpr uint\d+_t {name} = (0x[0-9A-Fa-f]+|\d+)', CORE).group(1), 0)


def test_geometry_matches_boot_layout():
    s = boot_layout.Y35A_SPLASH
    assert const('kSplashBase') == s['base']
    assert const('kWidth') == s['width'] and const('kHeight') == s['height']
    assert const('kStride') == s['stride'] and const('kDepth') == s['depth']
    assert const('kWindowEnd') == boot_layout.SPLASH_WINDOW[1]
    assert const('kFormat') == 0x2243f


# 16G102 IOMobileFramebuffer.framework kern_* selectors (drafts/docs/IOMFB-16G102-ABI.md)
SELECTORS = {'kSelGetLayerDefaultSurface': 3, 'kSelSwapBegin': 4, 'kSelSwapEnd': 5,
             'kSelSwapWait': 6, 'kSelGetID': 7, 'kSelGetDisplaySize': 8,
             'kSelIsMainDisplay': 18, 'kSelSwapSignal': 20, 'kSelSwapCancel': 52,
             'kSelSetCanvasSize': 53, 'kSelNotifications': 72}

@pytest.mark.parametrize('name,value', sorted(SELECTORS.items()))
def test_selector_abi(name, value):
    assert re.search(rf'\b{name} = {value},', CORE)


def test_swapend_struct_size():
    assert const('kSwapEndStructBytes') == 0x278


def test_matching_class_chain():
    assert 'class IOMobileFramebuffer : public IOService' in HDR
    assert 'class NativeDisplay : public IOMobileFramebuffer' in HDR
    assert 'class IOMobileFramebufferUserClient : public IOUserClient' in HDR
    for key in ('built-in', 'external', 'DisplayPipePlaneBase', 'CanvasWidth', 'CanvasHeight'):
        assert f'"{key}"' in CPP


def test_personality():
    assert "'IOClass'         = NativeDisplay;" in PATCH
    assert '#if defined(XNU_NATIVE_DISPLAY) && XNU_NATIVE_DISPLAY' in PATCH
    assert 'OSDefineMetaClassAndStructors(NativeDisplay, IOMobileFramebuffer)' in CPP


def test_no_mdp_register_access_and_tmark_slots():
    assert 'native_display_tmark_e5' in CPP and 'native_display_tmark_e6' in CPP
    assert not re.search(r'0x1a9|ml_io_map|MDP_', CPP)


def test_bundle_closure_and_symbol():
    recs = BUNDLE.source_closure(ROOT)
    assert {r['path'] for r in recs} >= set(BUNDLE.COMPONENTS['QcomDisplay']['files'])
    assert 'volatile uint32_t native_display_started' in CPP
    assert BUNDLE.REQUIRED_SYMBOLS == ['_native_display_started']


def test_bundle_rejects_missing_symbol(tmp_path):
    a = tmp_path / 'libQcomDisplay.a'
    a.write_bytes(b'!<arch>\n')
    with pytest.raises(SystemExit):
        BUNDLE.build_manifest(a, [], symbols=set())
    m = BUNDLE.build_manifest(a, [], symbols={'_native_display_started'})
    assert m['integration']['role'] == 'display-framebuffer'


def test_components_toml_entry_and_other_channels_untouched():
    text = (ROOT / 'components.toml').read_text()
    block = [b for b in text.split('[[component]]') if 'id = "QcomDisplay"' in b]
    assert len(block) == 1
    assert 'integration_role = "display-framebuffer"' in block[0]
    assert 'compile_r208_display_bundle.py' in block[0]
    inp = load('input_bundle', 'scripts/ci/compile_r208_input_bundle.py')
    assert 'QcomDisplay' not in inp.COMPONENTS
