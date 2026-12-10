"""Contract tests for the exp-30b LINKED-GATE (gen_linked_gate_30b.py).

The 30b gate is a copy-and-reanchor of the sha-pinned exp-30 mother gate
(evidence/gates/2026-12-10T0015Z-exp30/gen_linked_gate.py, pinned 3419cde0
by the exp-30 BOUND run plan). The mother file and its own contract test
(test_y35a_linked_gate_normalize.py) are historical evidence and stay
byte-frozen; every 30b semantic change is locked HERE, red-first:

  1. plain hex immediates survive normalization (mother defect: the
     catch-all HEX_TOKEN.sub("ADDR") made mov #0x1 and #0x2 compare
     equal; only proven address operands may be target-resolved);
  2. bidirectional symbol closure (mother defect: a whole-function
     deletion passed rc0 because missing symbols were `continue`d and
     only checked>0 was asserted);
  3. slot evidence split into measured direction groups (independent
     dual-source recomputation, 2026-12-10 round-2): seven inherited
     exp-30 slots present in BOTH images; twelve 30b slots
     candidate-only with baseline IMAGE-WIDE absence; four low slots
     (0x25/0x26/0xBC/0xBD) present in BOTH images but candidate-only
     AT THEIR DESIGNATED HOSTS (baseline presence is measured
     false-positive folded struct-offset code in _dkioctl /
     _dtrace_decode_arm, so the baseline negative is host-scoped);
     0xC0 absent in BOTH images;
  4. DEC-host evidence rebased: 0x6B present in BOTH images (inherited
     instrument), the three bucket slots 0x83/0x84/0x85 candidate-only
     (mother asserted 0x6B candidate-only, false against the exp-30
     baseline);
  5. order-38 evidence binding: patch sha pinned, per-file net line
     deltas recomputed from the pinned bytes.

Cold per-symbol shift exemptions and host-reachability checks are locked
in this same file once their measured values are frozen (design §4.4:
measure first, never gamble on codegen shape).
"""
import hashlib
import importlib.util
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[1]
GATE = ROOT / "evidence/gates/2026-12-10T1455Z-exp30b/gen_linked_gate_30b.py"
_spec = importlib.util.spec_from_file_location("gen_linked_gate_30b", GATE)
mod = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(mod)
# Environment rebind only (same discipline as the mother contract test):
# helpers that read repo files must resolve against this checkout, never
# the authoring machine's hardcoded path. No assertion semantics change.
mod.WORKTREE = ROOT

TEXT_BASE = 0xFFFFFFF007100000
TEXT_CAND = 0xFFFFFFF007100410


def _table(start, size=0x2000):
    return {"_target_fn": [(start + 4 * k, "nop", "")
                           for k in range(size // 4)]}


def _img(start=TEXT_BASE, size=0x2000):
    return mod.Image(_table(start, size))


def _norm(insns, start=TEXT_BASE, size=0x2000):
    return mod.normalize_rich(insns, _img(start, size))


# ---------------------------------------------------------------------------
# 1. plain hex immediates must survive normalization (RED on mother copy:
#    the catch-all ADDR substitution erases every hex token)
# ---------------------------------------------------------------------------

def test_mov_hex_imm_change_differs():
    b = [(0x1000, "mov", "w0, #0x1")]
    c = [(0x1410, "mov", "w0, #0x2")]
    assert _norm(b) != _norm(c, start=TEXT_CAND)


def test_and_bitmask_hex_change_differs():
    b = [(0x1000, "and", "w8, w8, #0xf000")]
    c = [(0x1410, "and", "w8, w8, #0xf001")]
    assert _norm(b) != _norm(c, start=TEXT_CAND)


def test_orr_hex_imm_change_differs():
    b = [(0x1000, "orr", "w8, w8, #0x2")]
    c = [(0x1410, "orr", "w8, w8, #0x4")]
    assert _norm(b) != _norm(c, start=TEXT_CAND)


def test_shifted_hex_imm_change_differs():
    # movk #imm, lsl #16 materializes constants AND addresses; without
    # proof of address semantics the immediate must compare verbatim.
    b = [(0x1000, "movk", "w8, #0x1, lsl #16")]
    c = [(0x1410, "movk", "w8, #0x2, lsl #16")]
    assert _norm(b) != _norm(c, start=TEXT_CAND)


def test_hex_imm_verbatim_tokens_preserved():
    ins = [(0x2000, "mov", "w11, #0xf348"),
           (0x2004, "str", "x10, [x9, x11]")]
    out = _norm(ins)
    assert ("mov", "w11, #0xf348") in out
    assert ("str", "x10, [x9, x11]") in out


# address-producing idioms keep their target-resolving equality (ported
# regression locks: the hex fix must not loosen or break these)

def test_adrp_add_vs_adr_nop_still_equal():
    b = [(TEXT_BASE + 0x100, "adrp", "x8, 0xfffffff007100000 <_target_fn>"),
         (TEXT_BASE + 0x104, "add", "x8, x8, #2048")]
    c = [(TEXT_CAND + 0x100, "adr", "x8, #1792"),
         (TEXT_CAND + 0x104, "nop", "")]
    assert _norm(b) == _norm(c, start=TEXT_CAND)


def test_guard_literal_swap_still_equal():
    b = [(0x2000, "adrp", "x9, 0xfffffff0077b0000 <_some_fn+0x5c>"),
         (0x2004, "nop", ""),
         (0x2008, "ldr", "x9, [x9, #2656]")]
    c = [(0x2410, "nop", ""),
         (0x2414, "nop", ""),
         (0x2418, "ldr", "x9, 0xfffffff0077b0a60 <___stack_chk_guard>")]
    assert _norm(b) == _norm(c)


def test_call_symbol_change_still_differs():
    b = [(0x4000, "bl", "0xfffffff007123456 <_foo>")]
    c = [(0x4410, "bl", "0xfffffff007123456 <_bar>")]
    assert _norm(b) != _norm(c, start=TEXT_CAND)


# ---------------------------------------------------------------------------
# 2. bidirectional symbol closure (RED on mother copy: no such helper;
#    main() silently skipped missing symbols)
# ---------------------------------------------------------------------------

def _rich(sym_insns):
    return {s: [(0x1000 + 4 * i, op, args)
                for i, (op, args) in enumerate(ins)]
            for s, ins in sym_insns.items()}


def test_symbol_closure_identical_sets_pass():
    tab = _rich({"_a": [("ret", "")], "_b": [("ret", "")]})
    mod.symbol_closure(tab, dict(tab), exempt=set())


def test_symbol_closure_whole_function_deletion_fails():
    base = _rich({"_a": [("ret", "")], "_victim": [("mov", "w0, #1"),
                                                  ("ret", "")]})
    cand = _rich({"_a": [("ret", "")]})
    try:
        mod.symbol_closure(base, cand, exempt=set())
    except AssertionError as e:
        assert "_victim" in str(e)
    else:
        raise AssertionError("whole-function deletion passed closure")


def test_symbol_closure_whole_function_addition_fails():
    base = _rich({"_a": [("ret", "")]})
    cand = _rich({"_a": [("ret", "")], "_intruder": [("ret", "")]})
    try:
        mod.symbol_closure(base, cand, exempt=set())
    except AssertionError as e:
        assert "_intruder" in str(e)
    else:
        raise AssertionError("whole-function addition passed closure")


def test_symbol_closure_empty_stream_one_side_fails():
    base = _rich({"_a": [("ret", "")]})
    cand = dict(base)
    cand["_a"] = []
    try:
        mod.symbol_closure(base, cand, exempt=set())
    except AssertionError as e:
        assert "_a" in str(e)
    else:
        raise AssertionError("one-sided empty stream passed closure")


def test_symbol_closure_exempt_symbols_excluded_both_directions():
    base = _rich({"_a": [("ret", "")], "_host": [("ret", "")]})
    cand = _rich({"_a": [("ret", "")], "_new_host_cold": [("ret", "")]})
    # deletion of an exempt symbol and addition under an exempt host's
    # cold-split namespace are both by-design instrumentation effects
    mod.symbol_closure(base, cand, exempt={"_host", "_new_host_cold"})


# ---------------------------------------------------------------------------
# 3. NEW_SLOTS two evidence groups (RED on mother copy: single 7-tuple)
# ---------------------------------------------------------------------------

def test_inherited_slots_are_the_seven_exp30_slots():
    assert mod.INHERITED_SLOTS == (0x61, 0x62, 0x63, 0x64, 0x69, 0x6A, 0x6B)


def test_new_slots_are_the_sixteen_30b_slots():
    assert mod.NEW_SLOTS == (0x4D, 0x4E, 0x4F, 0x83, 0x84, 0x85, 0x87,
                             0xBC, 0xBD, 0x26, 0xBE, 0xBF, 0x25, 0xC1,
                             0xC3, 0xC4)


def test_slot_groups_disjoint():
    assert not set(mod.NEW_SLOTS) & set(mod.INHERITED_SLOTS)


def test_instr_funcs_gain_the_three_new_hosts():
    for sym in ("_lck_mtx_sleep_deadline", "_timer_intr",
                "_timer_resync_deadlines"):
        assert sym in mod.INSTR_FUNCS


# ---------------------------------------------------------------------------
# 3b. per-slot assertion DIRECTIONS, measured dual-source (58622 independent
#     recomputation == 18778 corrected table == main-thread round-1 scan):
#       twelve slots candidate-only, baseline IMAGE-WIDE absence;
#       four low slots present in BOTH images (baseline hosts are measured
#       false positives _dkioctl / _dtrace_decode_arm), so their baseline
#       negative is HOST-SCOPED, and the candidate positive must also be
#       host-scoped (image-wide presence alone proves nothing for them);
#       0xC0 absent in BOTH images.
#     Locking only set membership would let the gate implement a wrong
#     direction and still pass; these tests lock the directions themselves.
# ---------------------------------------------------------------------------

def _folded(*slots):
    return [(0x5000 + 4 * i, "str", "x10, [x9, #%d]" % (0xF000 + 8 * s))
            for i, s in enumerate(slots)]


def _evidence_funcs():
    cand = {
        "_rtclock_intr": _folded(0x69, 0x6A, 0x4D, 0x4E, 0x4F, 0x87,
                                 0xBE, 0xBF, 0xC1, 0xC4, 0xC3, 0x25),
        "_lck_mtx_sleep_deadline": _folded(0x4D, 0xC3),
        "_setPop": _folded(0x6B, 0x83, 0x84, 0x85),
        "_SetIdlePop": _folded(0x6B, 0x83, 0x84, 0x85),
        "_ClearIdlePop": [(0x4000, "b", "0xfffffff00725ea3c <_setPop>")],
        "_timer_intr": _folded(0xBC, 0xBD),
        "_timer_resync_deadlines": _folded(0x26),
        "_dkioctl": _folded(0xBC, 0xBD, 0x26, 0x25),
        "_dtrace_decode_arm": _folded(0x26),
        "__ZN6ArmCpu15initDistributorEv": _folded(0x61),
        "__ZN6ArmCpu9interruptEv": _folded(0x62),
        "__ZN6ArmCpu9signalCPUEP5IOCPU": _folded(0x63),
        "__ZN6ArmCpu17enableCPUTimeBaseEb": _folded(0x64),
    }
    base = {
        "_rtclock_intr": _folded(0x69, 0x6A, 0x6B),
        "_lck_mtx_sleep_deadline": [],
        "_setPop": _folded(0x6B),
        "_SetIdlePop": _folded(0x6B),
        "_ClearIdlePop": _folded(0x6B),
        "_timer_intr": [],
        "_timer_resync_deadlines": [],
        "_dkioctl": _folded(0xBC, 0xBD, 0x26, 0x25),
        "_dtrace_decode_arm": _folded(0x26),
        "__ZN6ArmCpu15initDistributorEv": _folded(0x61),
        "__ZN6ArmCpu9interruptEv": _folded(0x62),
        "__ZN6ArmCpu9signalCPUEP5IOCPU": _folded(0x63),
        "__ZN6ArmCpu17enableCPUTimeBaseEb": _folded(0x64),
    }
    return cand, base


def test_cand_only_and_host_scoped_partition_new_slots():
    assert mod.CAND_ONLY_SLOTS == (0x4D, 0x4E, 0x4F, 0x83, 0x84, 0x85,
                                   0x87, 0xBE, 0xBF, 0xC1, 0xC3, 0xC4)
    assert mod.HOST_SCOPED_SLOTS == (0xBC, 0xBD, 0x26, 0x25)
    assert not set(mod.CAND_ONLY_SLOTS) & set(mod.HOST_SCOPED_SLOTS)
    assert set(mod.CAND_ONLY_SLOTS) | set(mod.HOST_SCOPED_SLOTS) \
        == set(mod.NEW_SLOTS)
    assert mod.ABSENT_SLOTS == (0xC0,)


def test_new_slot_hosts_match_measured_hosts():
    assert mod.NEW_SLOT_HOSTS == {
        0x4D: frozenset({"_lck_mtx_sleep_deadline", "_rtclock_intr"}),
        0x4E: frozenset({"_rtclock_intr"}),
        0x4F: frozenset({"_rtclock_intr"}),
        0x83: frozenset({"_setPop", "_SetIdlePop"}),
        0x84: frozenset({"_setPop", "_SetIdlePop"}),
        0x85: frozenset({"_setPop", "_SetIdlePop"}),
        0x87: frozenset({"_rtclock_intr"}),
        0xBC: frozenset({"_timer_intr"}),
        0xBD: frozenset({"_timer_intr"}),
        0x26: frozenset({"_timer_resync_deadlines"}),
        0xBE: frozenset({"_rtclock_intr"}),
        0xBF: frozenset({"_rtclock_intr"}),
        0x25: frozenset({"_rtclock_intr"}),
        0xC1: frozenset({"_rtclock_intr"}),
        0xC3: frozenset({"_lck_mtx_sleep_deadline", "_rtclock_intr"}),
        0xC4: frozenset({"_rtclock_intr"}),
    }


def test_slot_evidence_directions_pass_on_measured_shape():
    cand, base = _evidence_funcs()
    mod.slot_evidence_check(cand, base)


def test_slot_evidence_cand_only_leaked_into_baseline_fails():
    cand, base = _evidence_funcs()
    base["_some_other_fn"] = _folded(0x4D)
    try:
        mod.slot_evidence_check(cand, base)
    except AssertionError:
        pass
    else:
        raise AssertionError("candidate-only slot present in baseline passed")


def test_slot_evidence_cand_only_missing_in_candidate_fails():
    cand, base = _evidence_funcs()
    cand["_rtclock_intr"] = _folded(0x69, 0x6A, 0x4D, 0x4E, 0x4F, 0x87,
                                    0xBE, 0xBF, 0xC1, 0xC3, 0x25)
    try:
        mod.slot_evidence_check(cand, base)
    except AssertionError:
        pass
    else:
        raise AssertionError("candidate missing 0xC4 passed")


def test_slot_evidence_host_scoped_baseline_host_presence_fails():
    cand, base = _evidence_funcs()
    base["_timer_intr"] = _folded(0xBC)
    try:
        mod.slot_evidence_check(cand, base)
    except AssertionError:
        pass
    else:
        raise AssertionError("baseline designated host carrying 0xBC passed")


def test_slot_evidence_host_scoped_candidate_host_missing_fails():
    # candidate keeps 0xBC image-wide via the false-positive host only;
    # the designated host lost it -> must fail (host-scoped positive)
    cand, base = _evidence_funcs()
    cand["_timer_intr"] = _folded(0xBD)
    try:
        mod.slot_evidence_check(cand, base)
    except AssertionError:
        pass
    else:
        raise AssertionError("candidate host without 0xBC passed on "
                             "image-wide presence alone")


def test_slot_evidence_host_scoped_baseline_image_presence_required():
    # measured fact: the four low slots ARE in the baseline image via
    # folded struct-offset false positives; a baseline without them is
    # not the pinned exp-30 artifact and must fail the evidence check
    cand, base = _evidence_funcs()
    base["_dkioctl"] = _folded(0x25)
    base["_dtrace_decode_arm"] = []
    try:
        mod.slot_evidence_check(cand, base)
    except AssertionError:
        pass
    else:
        raise AssertionError("baseline without measured 0xBC/0xBD/0x26 "
                             "false-positive presence passed")


def test_slot_evidence_absent_slot_present_either_side_fails():
    cand, base = _evidence_funcs()
    cand["_rtclock_intr"] = cand["_rtclock_intr"] + _folded(0xC0)
    try:
        mod.slot_evidence_check(cand, base)
    except AssertionError:
        pass
    else:
        raise AssertionError("0xC0 in candidate passed")
    cand, base = _evidence_funcs()
    base["_dkioctl"] = base["_dkioctl"] + _folded(0xC0)
    try:
        mod.slot_evidence_check(cand, base)
    except AssertionError:
        pass
    else:
        raise AssertionError("0xC0 in baseline passed")


def test_slot_evidence_inherited_slot_missing_either_side_fails():
    cand, base = _evidence_funcs()
    base["__ZN6ArmCpu9interruptEv"] = []
    try:
        mod.slot_evidence_check(cand, base)
    except AssertionError:
        pass
    else:
        raise AssertionError("baseline missing inherited 0x62 passed")
    cand, base = _evidence_funcs()
    cand["__ZN6ArmCpu17enableCPUTimeBaseEb"] = []
    try:
        mod.slot_evidence_check(cand, base)
    except AssertionError:
        pass
    else:
        raise AssertionError("candidate missing inherited 0x64 passed")


def test_negative_slots_allows_measured_false_positive_hosts_only():
    # measured: exp-29 carries the SAME folded struct-offset false
    # positives (0xBC/0xBD/0x25 in _dkioctl, 0x26 also in
    # _dtrace_decode_arm); exp-28/27 carry none. The negative check
    # must allow exactly those hosts for the four low slots and
    # reject them anywhere else, while the other 19 slots stay
    # image-wide-absent.
    # negative_slots takes PLAIN streams (parse_functions contract)
    as_plain = lambda tab: {s: [(op, args) for _, op, args in ins]
                            for s, ins in tab.items()}
    neg = {"_dkioctl": _folded(0xBC, 0xBD, 0x26, 0x25),
           "_dtrace_decode_arm": _folded(0x26)}
    lines = []
    mod.negative_slots(as_plain(neg), lines)   # measured shape passes
    neg2 = dict(neg)
    neg2["_timer_intr"] = _folded(0xBC)   # real instrument leak
    try:
        mod.negative_slots(as_plain(neg2), lines)
    except AssertionError:
        pass
    else:
        raise AssertionError("negative image with 0xBC outside "
                             "false-positive hosts passed")
    neg3 = dict(neg)
    neg3["_rtclock_intr"] = _folded(0x69)   # inherited slot leak
    try:
        mod.negative_slots(as_plain(neg3), lines)
    except AssertionError:
        pass
    else:
        raise AssertionError("negative image with inherited 0x69 passed")


# ---------------------------------------------------------------------------
# 4. DEC-host evidence rebased (RED on mother copy: no such helper, and
#    main() asserted 0x6B candidate-only which is false vs exp-30 baseline)
# ---------------------------------------------------------------------------

def _slot_stream(*slots):
    # regidx form as measured in vivo: mov full offset, str [base, idx]
    out = []
    for i, s in enumerate(slots):
        out.append((0x3000 + 8 * i, "mov", "w10, #%d" % (0xF000 + 8 * s)))
        out.append((0x3004 + 8 * i, "str", "x10, [x9, x10]"))
    return out


def _dec_funcs(with_buckets=True):
    # measured candidate shape (round-2 disasm evidence):
    #   _setPop / _SetIdlePop inline the DEC macro: 0x6B in BOTH images,
    #   buckets 0x83/0x84/0x85 candidate-only;
    #   _ClearIdlePop in the candidate is a 16-insn stub tail-branching
    #   to _setPop (b <_setPop>), its baseline inlined copy carried 0x6B;
    #   _rtclock_intr baseline-inlined 0x6B, candidate no longer does.
    buckets = [0x83, 0x84, 0x85] if with_buckets else []
    cand = {
        "_setPop": _slot_stream(0x6B, *buckets),
        "_SetIdlePop": _slot_stream(0x6B, *buckets),
        "_ClearIdlePop": [(0x4000, "b", "0xfffffff00725ea3c <_setPop>")],
        "_rtclock_intr": _slot_stream(0x69),
    }
    base = {
        "_setPop": _slot_stream(0x6B),
        "_SetIdlePop": _slot_stream(0x6B),
        "_ClearIdlePop": _slot_stream(0x6B),
        "_rtclock_intr": _slot_stream(0x69, 0x6B),
    }
    return cand, base


def test_dec_hosts_rebased_evidence_pass():
    cand, base = _dec_funcs()
    mod.dec_host_check(cand, base)


def test_dec_hosts_missing_bucket_in_candidate_fails():
    cand, base = _dec_funcs(with_buckets=False)
    try:
        mod.dec_host_check(cand, base)
    except AssertionError:
        pass
    else:
        raise AssertionError("candidate DEC host without buckets passed")


def test_dec_hosts_bucket_leaked_into_baseline_fails():
    cand, base = _dec_funcs()
    base["_setPop"] = _slot_stream(0x6B, 0x83)
    try:
        mod.dec_host_check(cand, base)
    except AssertionError:
        pass
    else:
        raise AssertionError("baseline DEC host with 0x83 passed")


def test_dec_hosts_inherited_6b_missing_fails():
    cand, base = _dec_funcs()
    base["_setPop"] = _slot_stream()
    try:
        mod.dec_host_check(cand, base)
    except AssertionError:
        pass
    else:
        raise AssertionError("baseline DEC host without inherited 0x6B passed")
    cand, base = _dec_funcs()
    cand["_SetIdlePop"] = _slot_stream(0x83, 0x84, 0x85)
    try:
        mod.dec_host_check(cand, base)
    except AssertionError:
        pass
    else:
        raise AssertionError("candidate DEC host without inherited 0x6B passed")


def test_dec_clearidlepop_delegation_must_target_setpop():
    # the candidate stub's tail branch IS the delegation evidence; a
    # stub without 0x6B and without the b <_setPop> edge must fail
    cand, base = _dec_funcs()
    cand["_ClearIdlePop"] = [(0x4000, "ret", "")]
    try:
        mod.dec_host_check(cand, base)
    except AssertionError:
        pass
    else:
        raise AssertionError("ClearIdlePop stub without delegation passed")


# ---------------------------------------------------------------------------
# 5. order-38 evidence binding (RED on mother copy: constants absent)
# ---------------------------------------------------------------------------

ORDER38 = "patches/xnu/native-y35a-exp30b-instrumentation-v1.patch"


def test_order38_sha_pinned_to_real_patch_bytes():
    real = hashlib.sha256((ROOT / ORDER38).read_bytes()).hexdigest()
    assert mod.ORDER38 == ORDER38
    assert mod.ORDER38_SHA == real == (
        "6f2757a7e8810e00ed31fa253629cb1565d08334cca0f70cc6b25124b3ee1d4b")


def test_order38_per_file_line_deltas():
    # measured from the pinned patch bytes: locks.c +26 (27 add / 1 rem),
    # rtclock.c +54 (55/1), arm_timer.c +43 (43/0)
    assert mod.order38_line_deltas() == {
        "osfmk/kern/locks.c": 26,
        "osfmk/arm/rtclock.c": 54,
        "osfmk/arm/arm_timer.c": 43,
    }


# ---------------------------------------------------------------------------
# 6. cold __LINE__ shift exemptions: per-symbol MEASURED deltas, bound to
#    the order-38 sha (RED on mother copy: only a blanket rtclock +37 rule)
#    Measured against the real exp-30 baseline / 30b candidate disasm pair
#    (/tmp/exp30b-gate-work/cold-deltas.txt, round-1 measurement):
#      - 25 locks.c cold blocks each shift exactly +26 (single mov w1);
#      - _quantum_timer_set_deadline.cold.1 shifts +39 (assert sits after
#        the :109 hunk, before the :191 hunk — NOT the file-level +43);
#      - _rtclock_intr.cold.2 shifts +24 (assert after the :114 hunk,
#        before the :393 hunk — NOT +37+54);
#      - _lck_mtx_wakeup_adjust_pri BODY (not a cold split) carries one
#        __LINE__ mov #1415 -> #1441, also +26, same single-mov shape.
# ---------------------------------------------------------------------------

LOCKS_COLD_25 = [
    "_lck_rw_clear_promotion.cold.1",
    "_lck_mtx_lock_wait.cold.1", "_lck_mtx_lock_wait.cold.2",
    "_lck_mtx_lock_wait.cold.3", "_lck_mtx_lock_wait.cold.4",
    "_lck_mtx_lock_wait.cold.5", "_lck_mtx_lock_wait.cold.6",
    "_lck_mtx_lock_acquire.cold.1", "_lck_mtx_lock_acquire.cold.2",
    "_lck_mtx_lock_acquire.cold.3", "_lck_mtx_lock_acquire.cold.4",
    "_lck_mtx_unlock_wakeup.cold.1", "_lck_mtx_unlock_wakeup.cold.2",
    "_lck_mtx_unlock_wakeup.cold.3", "_lck_mtx_unlock_wakeup.cold.4",
    "_lck_mtx_wakeup_adjust_pri.cold.1", "_lck_mtx_wakeup_adjust_pri.cold.2",
    "_mutex_pause.cold.1", "_mutex_pause.cold.2",
    "_lck_mtx_yield.cold.1", "_lck_mtx_yield.cold.2",
    "_lck_rw_sleep.cold.1", "_lck_rw_sleep_deadline.cold.1",
    "_lck_rw_set_promotion_locked.cold.1", "_host_lockgroup_info.cold.1",
]


def test_cold_shift_exempt_table_is_the_measured_28_symbols():
    tab = mod.cold_shift_exempt()   # verifies ORDER38 sha before returning
    expected = {s: 26 for s in LOCKS_COLD_25}
    expected["_quantum_timer_set_deadline.cold.1"] = 39
    expected["_rtclock_intr.cold.2"] = 24
    expected["_lck_mtx_wakeup_adjust_pri"] = 26
    assert tab == expected
    assert len(tab) == 28


def test_cold_shift_only_accepts_measured_delta_rejects_others():
    nb = [("mov", "w1, #1414"), ("bl", "<_panic>")]
    nc = [("mov", "w1, #1440"), ("bl", "<_panic>")]
    assert mod.cold_line_shift_only(nb, nc, 26)
    assert not mod.cold_line_shift_only(nb, nc, 27)
    # two differing insns is never a line shift
    nc2 = [("mov", "w1, #1440"), ("bl", "<_other>")]
    assert not mod.cold_line_shift_only(nb, nc2, 26)


# ---------------------------------------------------------------------------
# 7. CHECKPOINT layout-padding exemption (RED on mother copy: no rule;
#    measured 157 vs 158 insns, the ONLY difference is one extra `udf #0`
#    linker alignment trap at the tail of the candidate's second block)
# ---------------------------------------------------------------------------

def test_udf_padding_equal_accepts_extra_trap_word():
    # measured shape: the extra trap word is the LAST insn (linker
    # alignment padding at block end), never mid-body
    nb = [("mov", "w0, #1"), ("ret", "")]
    nc = [("mov", "w0, #1"), ("ret", ""), ("udf", "#0")]
    assert mod.udf_padding_equal(nb, nc)
    assert mod.udf_padding_equal(nc, nb)   # direction-symmetric


def test_udf_padding_equal_rejects_real_insn_change():
    nb = [("mov", "w0, #1"), ("ret", "")]
    nc = [("mov", "w0, #2"), ("ret", ""), ("udf", "#0")]
    assert not mod.udf_padding_equal(nb, nc)


def test_udf_padding_equal_rejects_non_udf_insertion():
    nb = [("mov", "w0, #1"), ("ret", "")]
    nc = [("mov", "w0, #1"), ("nop", ""), ("ret", "")]
    assert not mod.udf_padding_equal(nb, nc)


def test_udf_padding_equal_rejects_empty_streams():
    assert not mod.udf_padding_equal([], [("udf", "#0")])
    assert not mod.udf_padding_equal([], [])


def test_udf_padding_equal_strips_trailing_run_only():
    # alignment padding lives at the END of a block; a udf difference
    # in the BODY is a real codegen change and must fail even when a
    # trailing udf could "cancel" it under whole-stream stripping
    nb = [("mov", "w0, #1"), ("udf", "#0"), ("ret", "")]
    nc = [("mov", "w0, #1"), ("ret", ""), ("udf", "#0")]
    assert not mod.udf_padding_equal(nb, nc)
    # measured CHECKPOINT shape: both sides carry a body udf at the
    # same position; only the candidate gains a trailing trap word
    nb2 = [("mov", "w0, #1"), ("udf", "#0"), ("ret", "")]
    nc2 = [("mov", "w0, #1"), ("udf", "#0"), ("ret", ""), ("udf", "#0")]
    assert mod.udf_padding_equal(nb2, nc2)


def test_cold_deltas_are_members_of_hunk_cumulative_shift_sets():
    # evidence binding: every measured per-symbol delta must be one of
    # the cumulative line-shift values produced by the order-38 hunks
    # ABOVE some source line in that file (recomputed from pinned bytes)
    sets = mod.order38_hunk_shift_sets()
    assert sets == {
        "osfmk/kern/locks.c": {0, 26},
        "osfmk/arm/rtclock.c": {0, 1, 24, 54},
        "osfmk/arm/arm_timer.c": {0, 22, 31, 35, 39, 43},
    }
    tab = mod.cold_shift_exempt()
    assert tab["_quantum_timer_set_deadline.cold.1"] in \
        sets["osfmk/arm/arm_timer.c"]
    assert tab["_rtclock_intr.cold.2"] in sets["osfmk/arm/rtclock.c"]
    assert tab["_lck_mtx_wakeup_adjust_pri"] in sets["osfmk/kern/locks.c"]


def test_main_rejects_output_path_that_would_overwrite_baseline():
    # dual guard, path side: an output argument whose derived candidate
    # disasm path IS the pinned baseline file must fail BEFORE any
    # disassembly runs (otherwise the baseline evidence gets overwritten)
    import sys as _sys
    calls = []
    real_dis = mod.disassemble
    mod.disassemble = lambda *a: calls.append(a)
    old_argv = _sys.argv
    base_dir = mod.EXP30_DISASM.parent
    _sys.argv = ["g", "/nonexistent-macho", str(base_dir / "linked-gate.txt")]
    try:
        try:
            mod.main()
        except AssertionError:
            assert not calls, "disassemble ran before the path guard"
        else:
            raise AssertionError("baseline-overwriting output path passed")
    finally:
        _sys.argv = old_argv
        mod.disassemble = real_dis

def test_negative_disasm_sha_constants_match_measured_files():
    # the three negative disassemblies ARE the falsification evidence
    # for slot-uniqueness; a swapped or drifted file must fail loudly
    # instead of silently passing every negative assertion
    assert mod.NEGATIVE_DISASM_SHA256 == {
        "exp29": "cd313a41dcc7ae46fa8ddf340b16b3493eaa583701357adc6c8567bce2680797",
        "exp28": "6b2c1d0f9679a629c86d559eba0d3fa3026438a238fb673588ef45e1ec9d8693",
        "exp27": "899aef6fb0ccecaa13b6876e364a5d1f98fc3ac4b863b4d646b269022aa89e61",
    }


def test_check_negative_sha_rejects_drift_and_missing(tmp_path):
    fake = tmp_path / "exp29-27132c2-kernel.disasm"
    fake.write_bytes(b"drifted bytes")
    try:
        mod.check_negative_sha("exp29", fake)
    except AssertionError:
        pass
    else:
        raise AssertionError("drifted negative disasm passed sha pin")
    try:
        mod.check_negative_sha("exp29", tmp_path / "absent.disasm")
    except (AssertionError, FileNotFoundError):
        pass
    else:
        raise AssertionError("missing negative disasm passed sha pin")


@pytest.mark.skipif(
    not all(Path(p).is_file() for p in (
        "/private/tmp/exp29-27132c2-kernel.disasm",
        "/private/tmp/exp28-ac3bd64-kernel.disasm",
        "/private/tmp/exp27-c77051a-kernel.disasm")),
    reason="negative disasm artifacts live outside the repo; acceptance "
           "against the real files runs where they exist (same discipline "
           "as test_y35a_page_decoder.py skipUnless). The sha-pin constant "
           "test and the drift/missing rejection tests run everywhere, and "
           "the gate itself aborts fail-closed on missing files.")
def test_check_negative_sha_accepts_measured_files():
    for name, path in (("exp29", mod.EXP29_DISASM),
                       ("exp28", mod.EXP28_DISASM),
                       ("exp27", mod.EXP27_DISASM)):
        mod.check_negative_sha(name, path)
