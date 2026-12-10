"""Contract tests for the exp-30 LINKED-GATE target-resolving normalizer.

Root cause being locked (offline adjudicated over all 643 SHARED diffs):
llvm-objdump prints adrp page annotations as "nearest preceding symbol",
which drifts with text layout; adr displacements and adrp+add lo12
immediates are layout quantities; the linker swaps equivalent idioms
(adrp+add vs adr+nop, adrp+nop+ldr-imm vs nop+nop+ldr-literal). The
normalizer must resolve every address-producing idiom to its semantic
target (symbol+offset for text, absolute address for data) WITHOUT
loosening any other comparison: call targets, data targets, opcodes,
immediates and instruction presence stay locked.
"""
import importlib.util
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
GATE = ROOT / "evidence/gates/2026-12-10T0015Z-exp30/gen_linked_gate.py"
_spec = importlib.util.spec_from_file_location("gen_linked_gate", GATE)
mod = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(mod)
# The gate script is a sha-pinned historical artifact (exp-30 BOUND run
# plan pins 3419cde0...) and hardcodes the authoring machine's worktree
# path. Tests must stay portable: rebind WORKTREE to this checkout before
# any helper that reads repo files (rtclock_line_delta reads ORDER35).
# This changes the environment only, never the pinned script bytes or
# any assertion semantics.
mod.WORKTREE = ROOT

TEXT_BASE = 0xFFFFFFF007100000
TEXT_CAND = 0xFFFFFFF007100410  # candidate text shifted by instrumentation


def _table(start, size=0x2000):
    # Dense contiguous function: objdump blocks are split into
    # contiguous runs, so a two-insn fixture would leave its middle
    # unresolvable. Real functions are dense (one insn per 4 bytes).
    return {"_target_fn": [(start + 4 * k, "nop", "")
                           for k in range(size // 4)]}


def _img(start=TEXT_BASE, size=0x2000):
    return mod.Image(_table(start, size))


def _norm(insns, start=TEXT_BASE, size=0x2000):
    return mod.normalize_rich(insns, _img(start, size))


def test_annotation_drift_equal():
    # Same page, same lo12, only the nearest-symbol annotation drifts.
    b = [(0x1000, "adrp", "x9, 0xfffffff0076e7000 <_sha1_compress+0x94c>"),
         (0x1004, "add", "x9, x9, #2720")]
    c = [(0x1410, "adrp", "x9, 0xfffffff0076e7000 <_sha1_compress+0x940>"),
         (0x1414, "add", "x9, x9, #2720")]
    assert _norm(b) == _norm(c)


def test_lo12_page_shift_equal():
    # Text target _target_fn+0xff0: baseline page 0x...100000 + 4080,
    # candidate page 0x...101000 + 1024 (function moved +0x410).
    b = [(TEXT_BASE + 0x200, "adrp", "x8, 0xfffffff007100000 <_target_fn>"),
         (TEXT_BASE + 0x204, "add", "x8, x8, #4080")]
    c = [(TEXT_CAND + 0x200, "adrp", "x8, 0xfffffff007101000 <_target_fn+0xbf0>"),
         (TEXT_CAND + 0x204, "add", "x8, x8, #1024")]
    assert _norm(b) == _norm(c, start=TEXT_CAND)


def test_adr_displacement_equal():
    # adr prints a decimal PC-relative displacement; same absolute target.
    tgt_off = 0x800
    b = [(TEXT_BASE + 0x100, "adr", "x25, #%d" % (tgt_off - 0x100))]
    c = [(TEXT_CAND + 0x100, "adr", "x25, #%d" % (tgt_off - 0x100))]
    assert _norm(b) == _norm(c, start=TEXT_CAND)


def test_adrp_add_vs_adr_nop_equal():
    # handleStart idiom swap: adrp+add and adr+nop materialize the same
    # address; nops are semantically neutral padding.
    b = [(TEXT_BASE + 0x100, "adrp", "x8, 0xfffffff007100000 <_target_fn>"),
         (TEXT_BASE + 0x104, "add", "x8, x8, #2048")]
    c = [(TEXT_CAND + 0x100, "adr", "x8, #1792"),
         (TEXT_CAND + 0x104, "nop", "")]
    assert _norm(b) == _norm(c, start=TEXT_CAND)


def test_guard_literal_swap_equal():
    # acceptNewMedia idiom swap: adrp+nop+ldr [x9,#2656] and
    # nop+nop+ldr-literal both load data address 0xfffffff0077b0a60.
    b = [(0x2000, "adrp", "x9, 0xfffffff0077b0000 <_some_fn+0x5c>"),
         (0x2004, "nop", ""),
         (0x2008, "ldr", "x9, [x9, #2656]")]
    c = [(0x2410, "nop", ""),
         (0x2414, "nop", ""),
         (0x2418, "ldr", "x9, 0xfffffff0077b0a60 <___stack_chk_guard>")]
    assert _norm(b) == _norm(c)


def test_unpaired_adrp_annotation_drift_equal():
    # Page base kept in a callee-saved register, consumed beyond the
    # window: annotation drifts, page value identical.
    b = [(0x3000, "adrp", "x28, 0xfffffff0077b3000 <_kdp_send_crashdump_pkt+0x294>"),
         (0x3004, "cbnz", "w0, 0x30fc <_f+0x120>")]
    c = [(0x3410, "adrp", "x28, 0xfffffff0077b3000 <_kcdata_record_thread_iostats+0x184>"),
         (0x3414, "cbnz", "w0, 0x350c <_f+0x120>")]
    assert _norm(b) == _norm(c)


def test_call_symbol_change_differs():
    b = [(0x4000, "bl", "0xfffffff007123456 <_foo>")]
    c = [(0x4410, "bl", "0xfffffff007123456 <_bar>")]
    assert _norm(b) != _norm(c, start=TEXT_CAND)


def test_data_target_change_differs():
    b = [(0x5000, "adrp", "x9, 0xfffffff0076e7000 <_s+0x1>"),
         (0x5004, "add", "x9, x9, #2720")]
    c = [(0x5410, "adrp", "x9, 0xfffffff0076e7000 <_s+0x1>"),
         (0x5414, "add", "x9, x9, #2728")]
    assert _norm(b) != _norm(c)


def test_opcode_change_differs():
    b = [(0x6000, "add", "x8, x8, #64")]
    c = [(0x6410, "sub", "x8, x8, #64")]
    assert _norm(b) != _norm(c)


def test_mov_imm_change_differs():
    b = [(0x7000, "mov", "w1, #322")]
    c = [(0x7410, "mov", "w1, #359")]
    assert _norm(b) != _norm(c)


def test_removed_insn_differs():
    b = [(0x8000, "mov", "w0, #1"), (0x8004, "ret", "")]
    c = [(0x8410, "ret", "")]
    assert _norm(b) != _norm(c)


def test_unpaired_page_change_differs():
    b = [(0x9000, "adrp", "x28, 0xfffffff0077b3000 <_a>"),
         (0x9004, "ret", "")]
    c = [(0x9410, "adrp", "x28, 0xfffffff0077b4000 <_a>"),
         (0x9414, "ret", "")]
    assert _norm(b) != _norm(c)


def test_regidx_slot_tokens_preserved():
    # regidx slot writes (mov full offset + str [base, idx]) must survive
    # normalization verbatim; they are the instrumentation evidence.
    ins = [(0xA000, "mov", "w11, #62280"),
           (0xA004, "str", "x10, [x9, x11]")]
    out = _norm(ins)
    assert ("mov", "w11, #62280") in out
    assert ("str", "x10, [x9, x11]") in out


def test_raw_identical_bytes_equal():
    # Five asm functions (lz4_decode_asm / fleh_* / rwlock_count_notzero /
    # _set_tcr) are raw-byte identical between images, yet their adr /
    # ldr-literal targets land in text pools whose nearest-symbol
    # annotations drift with layout. Raw-identity is the strongest
    # possible evidence and must compare equal.
    b = [(0xB000, "adr", "x5, #680974")]
    c = [(0xB000, "adr", "x5, #680974")]
    rb = [(0xB000, bytes.fromhex("65205350"), "adr", "x5, #680974")]
    rc = [(0xB000, bytes.fromhex("65205350"), "adr", "x5, #680974")]
    assert mod.raw_identical(rb, rc)


def test_branch_offset_drift_equal():
    # _arm_vm_init: 22 bl sites target the same symbol at a shifted
    # address (text layout moved by instrumentation elsewhere). The
    # annotation offset is identical; only the hex address drifts.
    b = [(0xC000, "bl", "0xfffffff007606e58 <_getsegdatafromheader>")]
    c = [(0xC000, "bl", "0xfffffff007606fd8 <_getsegdatafromheader>")]
    assert _norm(b) == _norm(c)


def test_branch_cold_offset_drift_equal():
    b = [(0xC100, "bl", "0xfffffff0076ea0e8 <_arm_vm_init.cold.1>")]
    c = [(0xC100, "bl", "0xfffffff0076ea4f8 <_arm_vm_init.cold.1>")]
    assert _norm(b) == _norm(c)


def _dense(a, b):
    return [(a + 4 * k, "nop", "") for k in range((b - a) // 4)]


def test_boundary_target_containing_function_equal():
    # _pty_init: the lea target sits exactly on the right-open boundary
    # of the latest-starting run (_pty_get_ioctl) while an earlier run
    # of the same symbol block (_pty_get_name's second run, after its
    # cold-path gap) truly contains it. Both images must resolve to the
    # same block symbol+offset (0x1018 in vivo; 0x1064 in this fixture),
    # not to drifting absolute addresses.
    b_tab = {"_outer": _dense(0x1000, 0x1064) + _dense(0x2034, 0x2100),
             "_inner": _dense(0x2000, 0x2064)}
    c_tab = {"_outer": _dense(0x1190, 0x11F4) + _dense(0x21C4, 0x2290),
             "_inner": _dense(0x2190, 0x21F4)}
    b = [(0x3000, "adr", "x8, #%d" % (0x2064 - 0x3000))]
    c = [(0x3190, "adr", "x8, #%d" % (0x21F4 - 0x3190))]
    nb = mod.normalize_rich(b, mod.Image(b_tab))
    nc = mod.normalize_rich(c, mod.Image(c_tab))
    assert nb == nc
    assert nb == [("lea", "x8, <_outer+0x1064>")]


def test_gap_target_stays_absolute():
    # A target in a true inter-function gap belongs to no run and must
    # keep its absolute address (data layout is identical between the
    # two images; a real data-target change still compares unequal).
    tab = {"_f": _dense(0x1000, 0x1040), "_g": _dense(0x2000, 0x2040)}
    img = mod.Image(tab)
    assert img.resolve(0x1800) == "0x1800"


def test_scattered_symbol_runs_not_intervals():
    # _OUTLINED_FUNCTION_* and __GLOBAL__D_a are scattered objdump
    # blocks: hundreds of short runs interleaved with other functions,
    # spanning megabytes. Only the contiguous runs are intervals; the
    # giant span between first and last insn must NOT swallow foreign
    # territory (real functions and data targets inside it).
    tab = {"_OUTLINED_FUNCTION_0": _dense(0x1000, 0x1010)
           + _dense(0x8000, 0x8010),
           "_real": _dense(0x4000, 0x4100)}
    img = mod.Image(tab)
    assert img.resolve(0x4080) == "<_real+0x80>"
    # inside a genuine outlined run: resolves against the block start
    assert img.resolve(0x8008) == "<_OUTLINED_FUNCTION_0+0x7008>"
    # in the gap between runs: absolute, never the giant span
    assert img.resolve(0x5000) == "0x5000"
    assert img.resolve(0x22433C) == "0x22433c"


def test_intra_function_literal_pool_bridged():
    # _os_cpu_in_cksum_mbuf: a self-adrp targets the function's own
    # inline literal pool. objdump skips pool words (gaps of 8..0x20
    # bytes, max 0x40 across both images); such small gaps are part of
    # the function extent and must NOT split the run, or the pool
    # target drops to a drifting absolute address.
    b_tab = {"_cksum": _dense(0x1000, 0x1040) + _dense(0x1048, 0x1060)}
    c_tab = {"_cksum": _dense(0x1180, 0x11C0) + _dense(0x11C8, 0x11E0)}
    b = [(0x2000, "adr", "x0, #%d" % (0x1040 - 0x2000))]
    c = [(0x2180, "adr", "x0, #%d" % (0x11C0 - 0x2180))]
    nb = mod.normalize_rich(b, mod.Image(b_tab))
    nc = mod.normalize_rich(c, mod.Image(c_tab))
    assert nb == nc
    assert nb == [("lea", "x0, <_cksum+0x40>")]


def test_boundary_containing_symbol_change_differs():
    # Semantic lock at the boundary case: if the containing function's
    # symbol differs between images, the streams must compare unequal.
    b_tab = {"_outer": _dense(0x1000, 0x1064) + _dense(0x2034, 0x2100),
             "_inner": _dense(0x2000, 0x2064)}
    c_tab = {"_other": _dense(0x1190, 0x11F4) + _dense(0x21C4, 0x2290),
             "_inner": _dense(0x2190, 0x21F4)}
    b = [(0x3000, "adr", "x8, #%d" % (0x2064 - 0x3000))]
    c = [(0x3190, "adr", "x8, #%d" % (0x21F4 - 0x3190))]
    assert mod.normalize_rich(b, mod.Image(b_tab)) != \
        mod.normalize_rich(c, mod.Image(c_tab))


def test_order35_rtclock_line_delta():
    # cold.2 __LINE__ exemption must be bound to the sha-pinned order-35
    # patch: rtclock.c net line delta is +37 (322 -> 359).
    assert mod.ORDER35_SHA == (
        "2ca1e726d9fd42abed79ec21ae7a396d79f3ab4dbc5dba5bc330549d734cad41")
    assert mod.rtclock_line_delta() == 37