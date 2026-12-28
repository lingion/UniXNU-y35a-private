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
    assert 'call.caller = this;' in CPP
    assert 's.swapBegin(id, c.caller);' in CORE
    assert 'return s.swapEndFrame(c.st, c.stBytes, fb, c.caller);' in CORE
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
    # Session state + sparse gate in swapEndFrame (swaps read before complete).
    # A layer-carrying frame is sampled even when quiet mode suppresses logs.
    for decl in ('BlitStat lastBlitStat = {0, 0, 0, 0, 0};',
                 'uint32_t lastBlitSid = 0;', 'bool lastBlitValid = false;'):
        assert decl in CORE
    assert 'lastBlitValid = false;\n    SwapFrame fr;' in CORE
    assert ('if (swaps < 8 || swaps == 9 || swaps == 14 || swaps == 19 ||\n'
            '        ((swaps + 1) % 30) == 0 || lastSwapLayers > 0) {' in CORE)
    assert 'lastBlitStat = sampleBlitStat(srcs[i]);' in CORE
    assert 'lastBlitSid = fr.layer[i].surface;' in CORE
    # The default logs every valid blit. Quiet mode retains early frames.
    assert 'const bool logBlit = isSwapEnd && blitValid && (!gDispQuiet || earlySwap);' in CPP
    assert 'if (logBlit)\n    IOLog("Y35A-DISP: BlitStat' in CPP
    assert ('Y35A-DISP: BlitStat swap=%u sid=%u nz=%u/1024 sum=%08x px0=%06x "\n'
            '          "pxQ1=%06x pxMid=%06x\\n' in CPP)
    assert 'const bool blitValid = session.lastBlitValid;' in CPP
    # no MDP/MMIO: sampling reads only the resolver-provided source kva
    assert not re.search(r'0x1a9|ml_io_map|MDP_', CORE)


def test_no_mdp_register_access_and_tmark_slots():
    assert 'native_display_tmark_e5' in CPP and 'native_display_tmark_e6' in CPP
    assert not re.search(r'0x1a9|ml_io_map|MDP_', CPP)


def test_v84_vsync_six_slots_in_receiver_order():
    tick = CPP.split('void NativeDisplay::vsyncTick() {', 1)[1].split('\n}', 1)[0]
    body = re.sub(r'\s+', '', re.sub(r'//[^\n]*', '', tick))
    slots = re.search(r'io_user_reference_targs\[6\]=\{([^{}]+)\};', body)
    assert slots
    assert slots.group(1).rstrip(',').split(',') == [
        'uint32_t(cnt)', 'uint32_t(cnt>>32)',
        'uint32_t(ts)', 'uint32_t(ts>>32)',
        'uint32_t(periodTicks)', 'uint32_t(periodTicks>>32)',
    ]
    hz = body.index('constuint32_thz=vsyncHz?vsyncHz:displaycore::kVsyncHzDefault;')
    assert body.index('IOLockLock(gate);') < hz < body.index('IOLockUnlock(gate);')
    timestamp = body.index('ts=mach_absolute_time();')
    period = body.index('periodNs=(1000000000ULL+hz/2u)/hz;')
    convert = body.index('nanoseconds_to_absolutetime(periodNs,&periodTicks);')
    guard = body.index('if(periodTicks==0)periodTicks=1;')
    loop = body.index('for(uint32_ti=0;i<n;i++)')
    send = body.index('sendVsyncAsync(snap[i].ref,args,6)')
    assert timestamp < period < convert < guard < slots.start() < loop < send


def test_w75_1_vsync_heartbeat_and_swapsend_always_log():
    """W75-1: delivery proof past the first three ticks, and no silent drops.

    Red if the sparse heartbeat is removed, if it moves ahead of the send loop
    (rc would then no longer be a delivery result), or if a late layer-carrying
    SwapEnd can fall out of the default log again.
    """
    tick = CPP.index('void NativeDisplay::vsyncTick()')
    tick_end = CPP.index('IOReturn NativeDisplay::dispatchCall', tick)
    body = CPP[tick:tick_end]
    # sparse heartbeat: one line per 2048 delivered ticks (about 34 s at 60 Hz)
    assert 'if ((cnt & 2047u) == 0)' in body
    assert ('IOLog("Y35A-DISP: vsync tick cnt=%llu n=%u rc=0x%x\\n",\n'
            '            static_cast<unsigned long long>(cnt), n, lastRc);' in body)
    # rc must come from the send loop, so the heartbeat sits after it
    send = body.index('sendVsyncAsync(snap[i].ref, args, 6)')
    assert body.index('if ((cnt & 2047u) == 0)') > send
    assert 'lastRc = uint32_t(rc);' in body
    # the original first-3 bring-up lines stay
    assert 'if (logN < 3) IOLog("Y35A-DISP: vsync sent n=%u rc=0x%x\\n"' in body
    # Late layered swaps always log by default. Quiet mode requires explicit opt-in.
    code = ' '.join(CPP.split())
    assert 'bool gDispQuiet = false;' in CPP
    assert ('gDispQuiet = PE_parse_boot_argn("y35a_disp_quiet", &quietArg, sizeof(quietArg)) '
            '&& quietArg == 1;' in code)
    assert ('const bool sampleSwap = swapN < 5 || swapN == 9 || swapN == 14 || '
            'swapN == 19 || swapN % 30 == 0;' in code)
    assert ('const bool logSwap = gDispQuiet ? (earlySwap || swapError || (emptyMask && sampleSwap)) '
            ': (layers > 0 || sampleSwap);' in code)
    assert 'if (isSwapEnd && logSwap) IOLog("Y35A-DISP: SwapEnd swaps=' in code
    # and the matching sample condition, so BlitStat/BlitFull follow the line
    assert '|| lastSwapLayers > 0) {' in CORE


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


def test_m7_v39_backboardd_selector_trace_is_bounded_and_bounds_checked():
    # M7 v39: the first 4 calls by pid 36 (backboardd) of selectors 3, 8 and
    # 53 print their scalar words: 12 lines at most, and nothing else changes.
    assert "constexpr int kBBPid = 36;" in CPP
    assert "constexpr uint32_t kBBDispatchLogBudget = 4;" in CPP
    assert "constexpr int kBBDispatchSlots = 3;" in CPP
    assert "uint32_t gBBDispatchLog[kBBDispatchSlots] = {0, 0, 0};" in CPP
    slot = CPP.split('int bbDispatchSlot(uint32_t sel) {', 1)[1].split('IOReturn NativeDisplay::dispatchCall', 1)[0]
    assert slot.index('sel == displaycore::kSelGetLayerDefaultSurface) return 0;') < slot.index('sel == displaycore::kSelGetDisplaySize) return 1;') < slot.index('sel == displaycore::kSelSetCanvasSize) return 2;')
    assert "return -1;" in slot
    for name, value in (('kSelGetLayerDefaultSurface', 3), ('kSelGetDisplaySize', 8), ('kSelSetCanvasSize', 53)):
        assert re.search(rf'{name} = {value},', CORE)
    # The budget is taken only for pid 36 and a traced selector; one counter per selector.
    assert ("bbSlot >= 0 && proc_selfpid() == kBBPid &&\n"
            "      __atomic_fetch_add(&gBBDispatchLog[bbSlot], 1, __ATOMIC_RELAXED) < kBBDispatchLogBudget") in CPP
    call = CPP.split('IOReturn NativeDisplay::dispatchCall', 1)[1].split('bool IOMobileFramebufferUserClient::start', 1)[0]
    # The capacity is read before dispatch; the words are copied under the
    # gate, each guarded by the caller's count, the produced count and the
    # IOKit array size; the line is printed after the unlock.
    cap_at = call.index("const uint32_t bbOutCap = call.nOut ? *call.nOut : 0;")
    assert cap_at < call.index("displaycore::dispatch(session, &fb, call)")
    copy_at = call.index("if (bbWanted) {")
    unlock_at = call.index("IOLockUnlock(gate);")
    assert copy_at < unlock_at < call.index('IOLog("Y35A-DISP: bb sel=%u in=%llu,%llu out=%llu,%llu rc=0x%x pid=%d\\n"')
    assert "if (call.in && i < bbInCap && i < kBBScalarWordsMax) bbIn[i] = call.in[i];" in call
    assert ("if (call.out && i < bbOutCap && i < produced && i < kBBScalarWordsMax)\n"
            "        bbOut[i] = call.out[i];") in call
    assert "constexpr uint32_t kBBScalarWordsMax = 16;" in CPP
    assert CPP.count("Y35A-DISP: bb sel=") == 1


def test_m7_v40_swapend_word_dump_and_bounded_bbok_lines():
    # M7 v40: a bounded dump of the non-zero words of an empty SwapEnd input,
    # and a bounded list of accepted non-swap calls by pid 36. No display
    # decision changes. v56 made the dump a 3-sample window instead of a
    # one-shot, because the v55 run's first empty SwapEnd arrived with a null
    # input buffer and swallowed the observation entirely.
    assert "uint32_t gSwapEndNzDumped = 0;" in CPP
    assert "constexpr uint32_t kSwapEndNzDumps = 3;" in CPP
    assert "constexpr uint32_t kBBNonSwapSelBudget = 16;" in CPP
    assert "constexpr uint32_t kSwapEndNzWords = 0x278 / 4;" in CPP
    assert "constexpr uint32_t kSwapEndNzPairs = 32;" in CPP
    assert "constexpr uint32_t kSwapEndNzPerLine = 8;" in CPP
    assert const('kSwapEndStructBytes') == 0x278
    # bbok: every selector but SwapBegin and SwapEnd, pid 36 only, own budget.
    assert ("call.sel != displaycore::kSelSwapBegin && call.sel != displaycore::kSelSwapEnd &&\n"
            "      proc_selfpid() == kBBPid &&\n"
            "      __atomic_fetch_add(&gBBNonSwapSel, 1, __ATOMIC_RELAXED) < kBBNonSwapSelBudget") in CPP
    # selectors are enum Selector members in DisplayCore.h, not constexprs.
    assert re.search(r'kSelSwapBegin = 4,', CORE) and re.search(r'kSelSwapEnd = 5,', CORE)
    call = CPP.split('IOReturn NativeDisplay::dispatchCall', 1)[1].split('bool IOMobileFramebufferUserClient::start', 1)[0]
    # the copy runs under the gate, after dispatch and before the unlock, with
    # every word guarded by its byte offset and the declared input size.
    nz_at = call.index("if (isSwapEnd && gSwapEndNzDumped < kSwapEndNzDumps && why == 2 &&\n"
                       "      layers == 0 && call.st) {")
    assert call.index("displaycore::dispatch(session, &fb, call)") < nz_at < call.index("IOLockUnlock(gate);")
    nz = call.split("if (isSwapEnd && gSwapEndNzDumped < kSwapEndNzDumps", 1)[1].split("// M7 v40: the first two scalar inputs", 1)[0]
    assert "++gSwapEndNzDumped;" in nz
    assert "off < kSwapEndNzWords * 4 && off + 4 <= call.stBytes" in nz
    assert "if (v == 0 || swapNzCount == kSwapEndNzPairs) continue;" in nz
    bkok_at = call.index("if (bbNonSwapWanted) {")
    assert nz_at < bkok_at < call.index("IOLockUnlock(gate);")
    bkok = call.split("if (bbNonSwapWanted) {", 1)[1].split("IOLockUnlock(gate);", 1)[0]
    # in= carries the two scalar inputs only, each guarded by the input count;
    # no output word is read (the line has no out= field).
    assert "if (call.in && i < bbInCap && i < kBBScalarWordsMax) bkokIn[i] = call.in[i];" in bkok
    assert "bkokOut" not in CPP
    # both lines are printed after the unlock; bbok only for an accepted call.
    after = call.split("IOLockUnlock(gate);", 1)[1]
    assert 'IOLog("Y35A-DISP: bbok sel=%u in=%llu,%llu rc=0x%x pid=%d\\n"' in after
    assert "if (bbNonSwapWanted && rc == displaycore::Ok)" in after
    assert 'IOLog("Y35A-DISP: SwapEndNZ id=%u n=%u shown=%u\\n"' in after
    assert 'IOLog("Y35A-DISP: SwapEndNZ id=%u %s\\n"' in after
    assert "b += kSwapEndNzPerLine" in after
    # at most 4 pair lines plus one count line per dump: the ring overhead.
    assert 32 // 8 == 4 and "char line[kSwapEndNzPerLine * 20 + 1];" in CPP
    assert CPP.count("Y35A-DISP: SwapEndNZ") == 2
    assert CPP.count("Y35A-DISP: bbok") == 1

    # Behaviour of the dump as the driver computes it, on a crafted 0x278-byte
    # SwapEnd: the words the v39 ring showed (swap id and two mask words) are
    # the ones listed, in offset order, 8 pairs per line.
    words = [0] * (0x278 // 4)
    words[const('kOffSwapId') // 4] = 4
    words[const('kOffEnableMask') // 4] = 1
    words[0xcc // 4] = 1
    buf = b''.join(w.to_bytes(4, 'little') for w in words)

    def dump(data, pairs=32, per_line=8):
        count, out = 0, []
        for off in range(0, 0x278, 4):
            if off + 4 > len(data):
                break
            v = int.from_bytes(data[off:off + 4], 'little')
            if v == 0 or count == pairs:
                continue
            out.append((off, v))
            count += 1
        lines = []
        for b in range(0, count, per_line):
            lines.append(''.join(('' if k == b else ' ') + f'{o:x}={v:08x}'
                                 for k, (o, v) in enumerate(out[b:b + per_line], b)))
        return int.from_bytes(data[0x40:0x44], 'little'), count, lines

    sid, n, lines = dump(buf)
    assert (sid, n) == (4, 3)
    assert lines == ['40=00000004 c8=00000001 cc=00000001']
    # 100 whole words plus 1 trailing byte: the byte is never read (offset +
    # 4 > size), and the 32-pair cap still holds.
    assert dump(b'\x01\x00' * 200 + b'\x02\x00')[1] == 32
    # without the cap the same buffer yields 100 pairs, so the cap is what cuts.
    assert dump(b'\x01\x00' * 200 + b'\x02\x00', pairs=100)[1] == 100
    # more than 32 non-zero words: exactly 32 are kept, 4 lines of 8.
    _, n, lines = dump(b'\x01\x00\x00\x00' * (0x278 // 4))
    assert n == 32 and len(lines) == 4 and all(len(l.split(' ')) == 8 for l in lines)


def test_m7_v41_swapend_backtraces_are_bounded_and_logged_after_unlock():
    # M7 v41: the user backtrace entry point is a checked weak reference (the
    # archive is force-loaded into XNU), taken on the first two swap 0 and the
    # first three swap 2 SwapEnds, after the unlock and with no change to any
    # display decision or to the SwapEndRaw mask logging.
    assert ('extern "C" void y35a_log_cur_bt(const char *tag, uint32_t a, uint32_t b)\n'
            '    __attribute__((weak_import));') in CPP
    assert 'constexpr uint32_t kSwp0BtBudget = 2;' in CPP
    assert 'constexpr uint32_t kSwp2BtBudget = 3;' in CPP
    assert 'uint32_t gSwp0Bt = 0;' in CPP
    assert 'uint32_t gSwp2Bt = 0;' in CPP
    call = CPP.split('IOReturn NativeDisplay::dispatchCall', 1)[1].split('bool IOMobileFramebufferUserClient::start', 1)[0]
    after = call.split('IOLockUnlock(gate);', 1)[1]
    bt0 = ('if (isSwapEnd && why == 0 && __atomic_fetch_add(&gSwp0Bt, 1, __ATOMIC_RELAXED) '
           '< kSwp0BtBudget) {')
    bt2 = ('if (isSwapEnd && why == 2 && __atomic_fetch_add(&gSwp2Bt, 1, __ATOMIC_RELAXED) '
           '< kSwp2BtBudget) {')
    assert bt0 in after and bt2 in after
    assert after.index(bt0) < after.index(bt2)
    assert 'if (&y35a_log_cur_bt != nullptr) y35a_log_cur_bt("swp0", swaps, why);' in after
    assert 'if (&y35a_log_cur_bt != nullptr) y35a_log_cur_bt("swp2", swaps, why);' in after
    assert 'IOLockUnlock(gate);' not in after
    # the walk is the only thing the budget lets through: it writes nothing back.
    block = after[after.index(bt0):].split('return toIOReturn(rc);', 1)[0]
    assert 'return' not in block and 'rc =' not in block and 'fb->' not in block
    # SwapEndRaw mask logging is untouched by v41: its two lines still stand.
    assert CPP.count('IOLog("Y35A-DISP: SwapEndRaw ') == 2
    assert 'SwapEndRaw rc=%u why=%u maskExtra=%08x skip=%u id=%08x mask=%08x,%08x ' in CPP
