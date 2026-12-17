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


# W8-2 recovered SwapEnd 0x278 layout (W8-2-DSC-GRAPHICS-KEYSTORE-AUDIT §2)
SWAPEND_OFFSETS = {'kOffSwapId': 0x40, 'kOffSurfaceIds': 0x44, 'kOffDstRects': 0x50,
                   'kOffValid': 0x80, 'kOffSrcRects': 0x98, 'kOffEnableMask': 0xc8,
                   'kOffTransform': 0xd8}


@pytest.mark.parametrize('name,value', sorted(SWAPEND_OFFSETS.items()))
def test_swapend_offsets(name, value):
    assert const(name) == value


def test_swapend_limits_and_dispatch():
    assert const('kMaxLayers') == 3 and const('kLayerMaskAll') == 0x7
    assert const('kTransformMax') == 7
    assert 'return s.swapEndFrame(c.st, c.stBytes, fb);' in CORE
    assert 'if (mask & ~kLayerMaskAll) return ErrArg;' in CORE
    assert 'if (!f.swapId) return ErrState;' in CORE


def test_surface_resolver_hook_is_header_decoupled():
    assert 'typedef bool (*SurfaceResolverFn)(void *ctx, uint32_t surfaceId, Src *out);' in CORE
    assert 'if (!r.fn || !id) return false;' in CORE
    assert 'native_display_set_surface_resolver' in HDR and 'native_display_set_surface_resolver' in CPP
    for text in (CORE, HDR, CPP):
        assert not re.search(r'#include\s*[<"][^>"]*(IOSurface|QcomIOSurface)', text)
    assert not any('IOSurface' in f for f in BUNDLE.COMPONENTS['QcomDisplay']['files'])


def test_phase2_symbols_retained():
    for sym in ('native_display_started', 'native_display_tmark_e5', 'native_display_tmark_e6',
                'native_display_swaps', 'native_display_rejects', 'native_display_last_selector'):
        assert f'volatile uint32_t {sym} = 0;' in CPP
    for api in ('uint32_t swapEnd(uint32_t structBytes, Fb *fb)', 'uint32_t setLayer(',
                'inline uint32_t blitBGRA(', 'inline uint32_t readBGRA('):
        assert api in CORE


@pytest.mark.parametrize('std', ['c++11', 'c++14', 'c++17'])
def test_display_host_runs(std, tmp_path):
    import shutil, subprocess
    cxx = shutil.which('clang++')
    if not cxx:
        pytest.skip('clang++ unavailable')
    exe = tmp_path / 'display_host'
    subprocess.run([cxx, f'-std={std}', '-Wall', '-Wextra', '-Werror',
                    str(ROOT / 'drivers/QcomDisplay/Test/display_host.cpp'), '-o', str(exe)],
                   check=True)
    r = subprocess.run([str(exe)], capture_output=True, text=True)
    assert r.returncode == 0 and 'display_host: all passed' in r.stdout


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


def test_w35b2_blitstat_contract():
    # struct + sampling entry point, C++11-safe inline
    assert 'struct BlitStat {' in CORE
    assert ('struct BlitStat {\n  uint32_t nz;' in CORE and
            'uint32_t px0;   // pixel at (0, 0), 0xRRGGBB' in CORE)
    assert 'inline BlitStat sampleBlitStat(const Src &s)' in CORE
    assert 'if (!srcSane(s)) return zero;' in CORE
    # fixed 32x32 grid, BGRA memory order read as (b, g, r) -> 0xRRGGBB
    assert 'for (uint32_t gy = 0; gy < 32; ++gy)' in CORE
    assert 'const uint32_t y = (gy * s.h) / 32;' in CORE
    assert 'const uint32_t x = (gx * s.w) / 32;' in CORE
    assert '(uint32_t(p[2]) << 16) | (uint32_t(p[1]) << 8) | uint32_t(p[0])' in CORE
    # Session state + sparse gate in swapEndFrame (swaps read before complete)
    for decl in ('BlitStat lastBlitStat = {0, 0, 0, 0, 0};',
                 'uint32_t lastBlitSid = 0;', 'bool lastBlitValid = false;'):
        assert decl in CORE
    assert 'lastBlitValid = false;\n    SwapFrame fr;' in CORE
    assert ('if (swaps < 8 || swaps == 9 || swaps == 14 || swaps == 19 ||\n'
            '        ((swaps + 1) % 30) == 0) {' in CORE)
    assert 'lastBlitStat = sampleBlitStat(srcs[i]);' in CORE
    assert 'lastBlitSid = fr.layer[i].surface;' in CORE
    # kernel shell: extended SwapEnd gate + BlitStat log line
    assert ('if (isSwapEnd && (swapN < 5 || swapN == 9 || swapN == 14 || '
            'swapN == 19 ||\n                    swapN % 30 == 0))' in CPP)
    assert ('Y35A-DISP: BlitStat swap=%u sid=%u nz=%u/1024 sum=%08x px0=%06x "\n'
            '          "pxQ1=%06x pxMid=%06x\\n' in CPP)
    assert 'const bool blitValid = session.lastBlitValid;' in CPP
    # no MDP/MMIO: sampling reads only the resolver-provided source kva
    assert not re.search(r'0x1a9|ml_io_map|MDP_', CORE)


def test_no_mdp_register_access_and_tmark_slots():
    assert 'native_display_tmark_e5' in CPP and 'native_display_tmark_e6' in CPP
    assert not re.search(r'0x1a9|ml_io_map|MDP_', CPP)


def test_bundle_closure_and_symbol():
    recs = BUNDLE.source_closure(ROOT)
    assert {r['path'] for r in recs} >= set(BUNDLE.COMPONENTS['QcomDisplay']['files'])
    assert 'volatile uint32_t native_display_started' in CPP
    # W10-3: QcomIOSurface rides in the graphics bundle alongside QcomDisplay.
    assert BUNDLE.REQUIRED_SYMBOLS == ['_native_display_started', '_native_iosurface_started']


def test_bundle_rejects_missing_symbol(tmp_path):
    a = tmp_path / 'libQcomDisplay.a'
    a.write_bytes(b'!<arch>\n')
    with pytest.raises(SystemExit):
        BUNDLE.build_manifest(a, [], symbols=set())
    with pytest.raises(SystemExit):
        BUNDLE.build_manifest(a, [], symbols={'_native_display_started'})
    m = BUNDLE.build_manifest(a, [], symbols={'_native_display_started', '_native_iosurface_started'})
    assert m['integration']['role'] == 'display-framebuffer'


def test_components_toml_entry_and_other_channels_untouched():
    text = (ROOT / 'components.toml').read_text()
    block = [b for b in text.split('[[component]]') if 'id = "QcomDisplay"' in b]
    assert len(block) == 1
    assert 'integration_role = "display-framebuffer"' in block[0]
    assert 'compile_r208_display_bundle.py' in block[0]
    inp = load('input_bundle', 'scripts/ci/compile_r208_input_bundle.py')
    assert 'QcomDisplay' not in inp.COMPONENTS
