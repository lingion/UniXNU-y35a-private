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
    # semantic correction (fix batch, finding 38): a real control-flow
    # change is a DIFFERENT absolute target; the old construction (same
    # hex, different annotation) is the same referent under the new
    # resolve-based branch rule and is locked equal by
    # test_branch_same_target_different_annotation_equal below.
    b = [(0x4000, "bl", "0xfffffff007101000 <_foo>")]
    c = [(0x4410, "bl", "0xfffffff007101400 <_bar>")]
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


# ---------------------------------------------------------------------------
# 8. fix batch (storage-audit findings 38-42), red-first.
#    38: annotated branch path erased ALL hex tokens, so same-annotation
#        different-absolute-target branches compared equal, and hex bit
#        indices were erased too. New rule: resolve the printed absolute
#        target (annotations are pure functions of target+symtab and are
#        discarded), every other token verbatim.
# ---------------------------------------------------------------------------

def test_branch_same_target_different_annotation_equal():
    # same absolute referent inside one unchanged symbol extent, drifted
    # nearest-symbol annotation: equal (annotations are pure functions
    # of target+symtab; a symbol whose own extent moved is a different
    # referent and correctly stays unequal)
    b = [(0x4000, "b", "0xfffffff007101000 <_foo+0x10>")]
    c = [(0x4410, "b", "0xfffffff007101000 <_target_fn+0x1000>")]
    assert _norm(b) == _norm(c)


def test_branch_annotated_different_absolute_target_differs():
    # finding 38 core (CE2 shape): same annotation, different absolute
    # target must differ (old annotated path erased the hex and compared
    # equal). Construction premise: both sides' bytes and addresses can
    # be identical while the printed targets differ — a correct pipeline
    # emits the same target for the same bytes, so this shape is only
    # manufacturable from input whose TEXT disagrees with its own bytes.
    # Its value is proving the gate trusts disassembly text, not bytes;
    # it does not occur naturally in a real corpus.
    b = [(0x4000, "b", "0xfffffff007101000 <_foo+0x10>")]
    c = [(0x4410, "b", "0xfffffff007101400 <_foo+0x10>")]
    assert _norm(b) != _norm(c, start=TEXT_CAND)


def test_tbz_hex_bit_index_verbatim():
    # finding 38 second face: hex bit index is a plain constant, not an
    # address; erasing it made #0x1 and #0x2 compare equal
    b = [(0x4000, "tbz", "w0, #0x1, 0xfffffff007101000 <_foo>")]
    c = [(0x4410, "tbz", "w0, #0x2, 0xfffffff007101000 <_foo>")]
    assert _norm(b) != _norm(c, start=TEXT_CAND)


def test_tbz_decimal_bit_index_verbatim():
    # regression lock: decimal bit indices already survived (objdump
    # prints them decimal); the fix must keep that
    b = [(0x4000, "tbz", "w0, #1, 0xfffffff007101000 <_foo>")]
    c = [(0x4410, "tbz", "w0, #2, 0xfffffff007101000 <_foo>")]
    assert _norm(b) != _norm(c, start=TEXT_CAND)


# ---------------------------------------------------------------------------
# 9. finding 39: raw-identity fast path must classify every differing
#    normalized row instead of passing vacuously. Classes (adjudicated
#    three-way over the measured 7-function / 11-pair evidence):
#      (a)  delta=0, absolute targets bit-identical, only the resolved
#           symbol name drifted (name never participates in equality);
#      (b1) uniform shift, target delta == shift, BOTH targets inside
#           the function's own extent (self literal pool included);
#      (b2) pinned misdecode table (symbol, offset-from-start, raw word
#           hex), target delta == shift still required mechanically;
#      (c)  dead 0x90909090 fill after unconditional b/ret (walking back
#           over consecutive fill words), adrp page target recomputed
#           from the raw word, page delta == page-aligned address delta,
#           and no branch in the function targets the word's address.
#    Anything else is a real referent change and must fail.
# ---------------------------------------------------------------------------

def _raw_stream(start, items):
    # items: (op, args, word_int) -> parse_bytes-shaped 4-tuples
    return [(start + 4 * i, w.to_bytes(4, "little"), op, args)
            for i, (op, args, w) in enumerate(items)]


def _rich_from_raw(rb):
    return [(a, op, args) for a, _, op, args in rb]


def _norm_meta(insns, img):
    meta = []
    out = mod.normalize_rich(insns, img, meta)
    return out, meta


def _classify(sym, rb, rc, img_b=None, img_c=None):
    # realistic resolver: the function's own extent PLUS a distant
    # symbol region, so external referents resolve to symbol strings
    # (name drift) exactly as in the real image pair
    def _mkimg(stream, extra_sym="_ext_sym"):
        tab = {sym: _rich_from_raw(stream),
               extra_sym: [(0xFFFFFFF007200000 + 4 * k, "nop", "")
                           for k in range(0x4000)]}
        return mod.Image(tab)
    ib = img_b if img_b is not None else _mkimg(rb)
    ic = img_c if img_c is not None else _mkimg(rc)
    nb, mb = _norm_meta(_rich_from_raw(rb), ib)
    nc, mc = _norm_meta(_rich_from_raw(rc), ic)
    return mod.raw_diff_benign(sym, rb, rc, nb, nc, mb, mc)


def _adr_word(disp):
    # adr x8, #disp encoding (immlo:immhi split), op bit 31 = 0
    imm = disp & 0x1FFFFF
    return ((imm & 3) << 29) | ((imm >> 2) << 5) | (8 << 0) | 0x10000000


def test_raw_diff_rejects_shifted_external_adr():
    # finding 39 counterexample (restored P1): identical words, whole
    # function shifted +0x190, adr resolves to DIFFERENT external
    # referents; target delta equals the shift but the targets are
    # outside the function's own extent and not pinned -> must fail
    start_b, start_c = 0xFFFFFFF007300000, 0xFFFFFFF007300190
    word = _adr_word(0x800)
    rb = _raw_stream(start_b, [("adr", "x8, #2048", word), ("ret", "", 0xD65F03C0)])
    rc = _raw_stream(start_c, [("adr", "x8, #2048", word), ("ret", "", 0xD65F03C0)])
    try:
        _classify("_victim", rb, rc)
    except AssertionError:
        pass
    else:
        raise AssertionError("shifted external adr referent passed raw path")


def test_raw_diff_accepts_zero_delta_symbol_name_drift():
    # class (a): same address, same absolute target, resolved name drift
    # (the _set_tcr shape: the adr target is unaligned mid-string text
    # swallowed by different nearest-symbol intervals on the two sides)
    addr = 0xFFFFFFF007310000
    word = _adr_word(0x400)
    rb = _raw_stream(addr, [("adr", "x5, #1024", word), ("ret", "", 0xD65F03C0)])
    rc = _raw_stream(addr, [("adr", "x5, #1024", word), ("ret", "", 0xD65F03C0)])
    tgt = addr + 0x400
    img_b = mod.Image({
        "_zero_delta": _rich_from_raw(rb),
        "_name_b": [(tgt - 0x43 + 4 * k, "nop", "") for k in range(0x40)]})
    img_c = mod.Image({
        "_zero_delta": _rich_from_raw(rc),
        "_name_c": [(tgt - 0xCF + 4 * k, "nop", "") for k in range(0x60)]})
    classes = _classify("_zero_delta", rb, rc, img_b, img_c)
    assert classes and all(c[1] == "a" for c in classes)


def test_raw_diff_accepts_self_pool_adr_shift():
    # class (b1): adr into the function's own extent, target rides the
    # uniform shift (lz4 self-pool shape)
    start_b, start_c = 0xFFFFFFF007320000, 0xFFFFFFF0073200C0
    word = _adr_word(0x200)
    body = [("adr", "x12, #512", word)] + [("nop", "", 0xD503201F)] * 130
    rb = _raw_stream(start_b, body)
    rc = _raw_stream(start_c, body)
    # measured lz4 shape: the literal pool sits in an address hole that
    # objdump skips (gap > 0x40 on BOTH sides of the pool address), so
    # the pool target resolves to absolute hex, not to a function run.
    # Front run ends at +0x180, tail resumes at +0x240, pool at +0x200
    # sits inside the 0xc0 hole and carries no instruction row.
    def _with_pool_hole(stream, start):
        front = [t for t in stream if t[0] < start + 0x180]
        tail = [(start + 0x240 + 4 * k, w, op, args)
                for k, (_, w, op, args) in enumerate(stream[len(front):])]
        return front + tail
    rb = _with_pool_hole(rb, start_b)
    rc = _with_pool_hole(rc, start_c)
    classes = _classify("_self_pool", rb, rc)
    assert classes and all(c[1] == "b1" for c in classes)


def _trailing_pool_case(pool_words=1, next_gap=0x10, next_sym="_ovbcopy"):
    # measured _lz4_encode_2gb shape: the self literal pool sits AFTER
    # the function's last decoded instruction (objdump prints no pool
    # rows), target == last insn + 4 * pool_words. The next symbol's
    # first instruction bounds the function's layout slot. adr disp is
    # identical on both sides (raw-identical), whole function +0xc0.
    start_b, start_c = 0xFFFFFFF007340000, 0xFFFFFFF0073400C0
    n_body = 8
    disp = 4 * (n_body - 1) + 4 * pool_words  # insn0 adr -> pool start
    word = _adr_word(disp)
    body = [("adr", "x7, #%d" % disp, word)] + \
           [("nop", "", 0xD503201F)] * (n_body - 1)
    rb = _raw_stream(start_b, body)
    rc = _raw_stream(start_c, body)
    tgt_b = start_b + disp
    tgt_c = start_c + disp
    nb_start = start_b + 4 * n_body + 4 * pool_words + next_gap
    nc_start = start_c + 4 * n_body + 4 * pool_words + next_gap
    tab_b = {"_trailing_pool": _rich_from_raw(rb),
             next_sym: [(nb_start + 4 * k, "nop", "") for k in range(8)]}
    tab_c = {"_trailing_pool": _rich_from_raw(rc),
             next_sym: [(nc_start + 4 * k, "nop", "") for k in range(8)]}
    ib, ic = mod.Image(tab_b), mod.Image(tab_c)
    nb, mb = _norm_meta(_rich_from_raw(rb), ib)
    nc, mc = _norm_meta(_rich_from_raw(rc), ic)
    assert nb != nc, "construction must produce a normalized difference"
    return mod.raw_diff_benign("_trailing_pool", rb, rc, nb, nc, mb, mc,
                               ib, ic, {"_trailing_pool": rb},
                               {"_trailing_pool": rc})


def test_raw_diff_accepts_trailing_self_pool():
    # b1 design intent (58622 MAJOR-1 adjudication): "BOTH targets
    # inside the function's own extent (self literal pool included)".
    # The pool after the last decoded word is part of the extent; the
    # old [first, last+4) interval rejected it (_lz4_encode_2gb row 7).
    classes = _trailing_pool_case()
    assert classes and all(c[1] == "b1" for c in classes)


def test_raw_diff_accepts_trailing_self_pool_multiword():
    # a 4-word pool: target == last insn + 16, still inside the layout
    # slot bounded by the next symbol
    classes = _trailing_pool_case(pool_words=4)
    assert classes and all(c[1] == "b1" for c in classes)


def test_raw_diff_rejects_target_in_next_symbol_slot():
    # the adr referent lands INSIDE the next symbol's instruction run:
    # not a self pool, a real external referent change -> must fail
    # even though target delta == shift. The next symbol's base stays
    # PUT while the caller rides +0x100, so the symbol-relative offset
    # drifts and a normalized diff row exists to classify (measured
    # multi-run shape: stationary neighbour, relocated caller).
    start_b, start_c = 0xFFFFFFF007350000, 0xFFFFFFF007350100
    n_body = 4
    nb_start = start_b + 4 * n_body  # next symbol base, same both sides
    disp = (nb_start + 8) - start_b  # adr aims 8 bytes into _next
    word = _adr_word(disp)
    body = [("adr", "x8, #%d" % disp, word)] + \
           [("nop", "", 0xD503201F)] * (n_body - 1)
    rb = _raw_stream(start_b, body)
    rc = _raw_stream(start_c, body)
    tab_b = {"_victim": _rich_from_raw(rb),
             "_next": [(nb_start + 4 * k, "nop", "") for k in range(16)]}
    tab_c = {"_victim": _rich_from_raw(rc),
             "_next": [(nb_start + 4 * k, "nop", "") for k in range(16)]}
    ib, ic = mod.Image(tab_b), mod.Image(tab_c)
    nb, mb = _norm_meta(_rich_from_raw(rb), ib)
    nc, mc = _norm_meta(_rich_from_raw(rc), ic)
    assert nb != nc
    try:
        mod.raw_diff_benign("_victim", rb, rc, nb, nc, mb, mc,
                            ib, ic, {"_victim": rb}, {"_victim": rc})
    except AssertionError:
        pass
    else:
        raise AssertionError("target inside next symbol slot passed b1")


def test_raw_diff_rejects_external_fixed_target_shift():
    # MAJOR-1 negative: same bytes, shift 0x100, target delta == 0x100
    # but the adr referent is an EXTERNAL fixed symbol -> real referent
    # change, must fail even though the delta arithmetic matches
    start_b, start_c = 0xFFFFFFF007330000, 0xFFFFFFF007330100
    word = _adr_word(0x2000)
    rb = _raw_stream(start_b, [("adr", "x8, #8192", word), ("ret", "", 0xD65F03C0)])
    rc = _raw_stream(start_c, [("adr", "x8, #8192", word), ("ret", "", 0xD65F03C0)])
    try:
        _classify("_external", rb, rc)
    except AssertionError:
        pass
    else:
        raise AssertionError("external fixed-target shift passed raw path")


def test_raw_diff_accepts_pinned_misdecode_pair():
    # class (b2): the measured lz4_decode pool-data misdecode, pinned by
    # (symbol, offset, raw word); target delta == shift
    start_b, start_c = 0xFFFFFFF00723D100, 0xFFFFFFF00723D1C0
    body = [("nop", "", 0xD503201F)] * 260
    body[0x404 // 4] = ("ldr", "s16, 0xfffffff0072798c4 <_nfs4_readdir_rpc+0x9e0>",
                        0x1C1E1E10)
    rb = _raw_stream(start_b, body)
    body_c = list(body)
    body_c[0x404 // 4] = ("ldr", "s16, 0xfffffff007279984 <_nfs4_readdir_rpc+0x9ac>",
                          0x1C1E1E10)
    rc = _raw_stream(start_c, body_c)
    classes = _classify("_lz4_decode_asm", rb, rc)
    assert ("b2", ("_lz4_decode_asm", 0x404, "101e1e1c")) in \
        [(c[1], c[2]) for c in classes if c[1] == "b2"]


def test_raw_diff_rejects_pinned_key_with_wrong_target_delta():
    # b2 key hits but the target delta is NOT the function shift ->
    # real difference, must fail (58622 implementation requirement)
    start_b, start_c = 0xFFFFFFF00723D100, 0xFFFFFFF00723D1C0
    body = [("nop", "", 0xD503201F)] * 260
    body[0x404 // 4] = ("ldr", "s16, 0xfffffff0072798c4 <_nfs4_readdir_rpc+0x9e0>",
                        0x1C1E1E10)
    rb = _raw_stream(start_b, body)
    body_c = list(body)
    body_c[0x404 // 4] = ("ldr", "s16, 0xfffffff0072799c4 <_nfs4_readdir_rpc+0xae0>",
                          0x1C1E1E10)
    rc = _raw_stream(start_c, body_c)
    try:
        _classify("_lz4_decode_asm", rb, rc)
    except AssertionError:
        pass
    else:
        raise AssertionError("pinned key with wrong target delta passed")


def test_raw_diff_rejects_unpinned_external_misdecode():
    # same misdecode shape at an offset NOT in the pinned table -> fail
    start_b, start_c = 0xFFFFFFF00723D100, 0xFFFFFFF00723D1C0
    body = [("nop", "", 0xD503201F)] * 264
    body[0x410 // 4] = ("ldr", "s16, 0xfffffff0072798c4 <_nfs4_readdir_rpc+0x9e0>",
                        0x1C1E1E10)
    rb = _raw_stream(start_b, body)
    body_c = list(body)
    body_c[0x410 // 4] = ("ldr", "s16, 0xfffffff007279984 <_nfs4_readdir_rpc+0x9ac>",
                          0x1C1E1E10)
    rc = _raw_stream(start_c, body_c)
    try:
        _classify("_lz4_decode_asm", rb, rc)
    except AssertionError:
        pass
    else:
        raise AssertionError("unpinned misdecode offset passed raw path")


def _adrp_word(imm_pages):
    imm = imm_pages & 0x1FFFFF
    return ((imm & 3) << 29) | ((imm >> 2) << 5) | 16 | 0x90000000


def _true_adrp_page(a, w):
    # independent adrp decode (dual-source discipline: the test recomputes
    # the page from the raw word, never trusts the gate's helper)
    wi = int.from_bytes(w, "little")
    imm = ((wi >> 5) & 0x7FFFF) << 2 | ((wi >> 29) & 3)
    if imm & 0x100000:
        imm -= 0x200000
    return (a & ~0xFFF) + imm * 4096


def _dead_fill_body(fill_offsets, branch_at=None):
    # unconditional b at index 0 targeting forward past the fill words;
    # fill words 0x90909090 printed as adrp x16 by linear disassembly
    body = [("b", "0xTARGET", 0x14000040)] + [("nop", "", 0xD503201F)] * 200
    for off in fill_offsets:
        body[off // 4] = ("adrp", "x16, 0xPAGE", 0x90909090)
    return body


def test_raw_diff_accepts_dead_fill_page_cross():
    # class (c): WKdm shape, shift 0xd0 crosses a 4KB boundary, two
    # CONSECUTIVE fill words (the second one's predecessor is also fill,
    # backward walk must reach the unconditional b), page delta 0x1000
    start_b = 0xFFFFFFF00723CF60   # page ...23c000
    start_c = start_b + 0xD0       # page ...23d000
    # place fills at +8/+12 relative to a b at +4: b at index1
    body = [("nop", "", 0xD503201F)] * 200
    body[1] = ("b", "0xJUMP", 0x14000040)   # unconditional b, +0x100
    body[9] = ("b", "0xJUMP", 0x14000040)   # second b precedes fill 10
    for i in (2, 3, 10):
        body[i] = ("adrp", "x16, 0xPAGE", 0x90909090)
    rb = _raw_stream(start_b, body)
    rc = _raw_stream(start_c, body)
    # fix printed operands to the mechanically true pages/targets: the
    # 0x90909090 word decodes to a LARGE NEGATIVE page offset, the print
    # must carry that true page (objdump prints what the word encodes)
    def _fix(stream, start):
        out = []
        for a, w, op, args in stream:
            if op == "adrp":
                args = "x16, 0x%x" % _true_adrp_page(a, w)
            elif op == "b":
                args = "0x%x" % (a + 0x100)
            out.append((a, w, op, args))
        return out
    rb, rc = _fix(rb, start_b), _fix(rc, start_c)
    classes = _classify("_WKdm_compress_4k", rb, rc)
    assert classes and all(c[1] == "c" for c in classes)
    assert len(classes) == 3


def test_raw_diff_rejects_reachable_dead_word():
    # MAJOR-2 negative: the 0x90909090 word IS a branch target inside
    # the function (reachable) -> not dead fill, must fail
    start_b = 0xFFFFFFF00723CF60
    start_c = start_b + 0xD0
    # every OTHER precondition of class (c) holds: unconditional b at
    # index 1 precedes the fill at index 2, page print is the true word
    # page; ONLY reachability differs — the cbz at index 0 targets +8
    # (imm19 = 2: target = addr + imm19*4), exactly the fill word's address
    body = [("cbz", "w0, 0xTGT", 0x34000000 | (2 << 5)),
            ("b", "0xJUMP", 0x14000040),
            ("adrp", "x16, 0xPAGE", 0x90909090)] \
        + [("nop", "", 0xD503201F)] * 197
    def _fix(stream):
        out = []
        for a, w, op, args in stream:
            if op == "adrp":
                args = "x16, 0x%x" % _true_adrp_page(a, w)
            elif op == "b":
                args = "0x%x" % (a + 0x100)
            elif op == "cbz":
                args = "w0, 0x%x" % (a + 8)
            out.append((a, w, op, args))
        return out
    rb = _fix(_raw_stream(start_b, body))
    rc = _fix(_raw_stream(start_c, body))
    try:
        _classify("_reachable_fill", rb, rc)
    except AssertionError:
        pass
    else:
        raise AssertionError("reachable 0x90909090 word passed as dead fill")


def test_raw_diff_rejects_arbitrary_page_delta():
    # (c) requires page delta == page-aligned ADDRESS delta; a printed
    # adrp page that does not match the raw-word recomputation must fail
    start_b = 0xFFFFFFF00723CF60
    start_c = start_b + 0xD0
    body = [("nop", "", 0xD503201F)] * 200
    body[1] = ("b", "0xJUMP", 0x14000040)
    body[2] = ("adrp", "x16, 0xPAGE", 0x90909090)
    rb = _raw_stream(start_b, body)
    rc = _raw_stream(start_c, body)
    def _fix(stream, lie):
        out = []
        for a, w, op, args in stream:
            if op == "adrp":
                args = "x16, 0x%x" % (_true_adrp_page(a, w) + lie)
            elif op == "b":
                args = "0x%x" % (a + 0x100)
            out.append((a, w, op, args))
        return out
    rb = _fix(rb, 0)
    rc = _fix(rc, 0x2000)   # printed page drifts from the raw-word page
    try:
        _classify("_page_lie", rb, rc)
    except AssertionError:
        pass
    else:
        raise AssertionError("adrp page delta not matching raw word passed")


# ---------------------------------------------------------------------------
# 9b. class b3 (fix-batch extension, census of the fixed normalizer over
#     the real pair: 62 cold functions beyond the original 7): a
#     PC-relative branch whose target rides the uniform shift OUTSIDE
#     the caller's own extent. Benign ONLY when the containing run of
#     the target is itself proven relocated: same symbol, raw-identical
#     sub-stream, uniform run drift == shift, equal intra-run offset.
#     A stationary / differently-shifted / byte-changed target run is a
#     real referent change and must fail (MAJOR-1 substance preserved).
# ---------------------------------------------------------------------------

def _b_word(disp):
    return 0x14000000 | ((disp // 4) & 0x03FFFFFF)


def _bl_word(disp):
    return 0x94000000 | ((disp // 4) & 0x03FFFFFF)


def _outlined_case(c_run_shift=0x100, c_run_word=0xD503201F,
                   c_lead_shift=0, inner=None):
    # measured cold shape: caller shifts +0x100, its b targets a run of
    # a scattered _OUTLINED_FUNCTION_* block whose BASE stays put (a
    # leading run anchors the block start on both sides), so the
    # symbol-relative offset drifts by the run shift and the normalized
    # rows differ. The target run rides the same +0x100 while a sibling
    # run stays put (block scatter). The branch lands mid-run (+0x10):
    # measured cold offsets are deep inside the block, never its first
    # instruction.
    sb, sc = 0xFFFFFFF007700000, 0xFFFFFFF007700100
    block = 0xFFFFFFF007672000
    run_a_b = block + 0x100
    run_a_c = run_a_b + c_run_shift
    tb, tc = run_a_b + 0x10, run_a_c + 0x10
    rb = _raw_stream(sb, [("mov", "w0, #1", 0x52800020),
                          ("b", "0x%x" % tb, _b_word(tb - (sb + 4))),
                          ("ret", "", 0xD65F03C0)])
    rc = _raw_stream(sc, [("mov", "w0, #1", 0x52800020),
                          ("b", "0x%x" % tc, _b_word(tc - (sc + 4))),
                          ("ret", "", 0xD65F03C0)])
    lead_b = _raw_stream(block, [("nop", "", 0xD503201F)] * 4)
    lead_c = _raw_stream(block + c_lead_shift,
                         [("nop", "", 0xD503201F)] * 4)
    items_b = [("nop", "", 0xD503201F)] * 8
    items_c = [("nop", "", c_run_word)] * 8
    tab_b = {"_victim": _rich_from_raw(rb)}
    tab_c = {"_victim": _rich_from_raw(rc)}
    bytes_b = {"_victim": rb}
    bytes_c = {"_victim": rc}
    if inner is not None:
        # run-internal bl at word index idx, decoded absolute targets
        # t_b/t_c, target function _kernel_debug whose own base rides
        # kb_shift (measured shape: run +0x100, _kernel_debug +0xf4)
        idx, t_b, t_c, kb_shift = inner
        items_b[idx] = ("bl", "0x%x" % t_b,
                        _bl_word(t_b - (run_a_b + 4 * idx)))
        items_c[idx] = ("bl", "0x%x" % t_c,
                        _bl_word(t_c - (run_a_c + 4 * idx)))
        kb_b = 0xFFFFFFF007518000
        kb_c = kb_b + kb_shift
        kd_b = _raw_stream(kb_b, [("nop", "", 0xD503201F)] * 128)
        kd_c = _raw_stream(kb_c, [("nop", "", 0xD503201F)] * 128)
        tab_b["_kernel_debug"] = _rich_from_raw(kd_b)
        tab_c["_kernel_debug"] = _rich_from_raw(kd_c)
        bytes_b["_kernel_debug"] = kd_b
        bytes_c["_kernel_debug"] = kd_c
    run_b = _raw_stream(run_a_b, items_b)
    run_c = _raw_stream(run_a_c, items_c)
    sib_b = _raw_stream(block + 0x2000, [("nop", "", 0xD503201F)] * 4)
    sib_c = _raw_stream(block + 0x2000, [("nop", "", 0xD503201F)] * 4)
    blk_b = lead_b + run_b + sib_b
    blk_c = sorted(lead_c + run_c + sib_c, key=lambda t: t[0])
    tab_b["_OUTLINED_FUNCTION_1"] = _rich_from_raw(blk_b)
    tab_c["_OUTLINED_FUNCTION_1"] = _rich_from_raw(blk_c)
    bytes_b["_OUTLINED_FUNCTION_1"] = blk_b
    bytes_c["_OUTLINED_FUNCTION_1"] = blk_c
    ib, ic = mod.Image(tab_b), mod.Image(tab_c)
    mb, mc = [], []
    nb = mod.normalize_rich(_rich_from_raw(rb), ib, mb)
    nc = mod.normalize_rich(_rich_from_raw(rc), ic, mc)
    assert nb != nc, "construction must produce a normalized difference"
    return mod.raw_diff_benign("_victim", rb, rc, nb, nc, mb, mc,
                               ib, ic, bytes_b, bytes_c)


def test_raw_diff_accepts_relocated_outlined_branch():
    classes = _outlined_case()
    assert classes and all(c[1] == "b3" for c in classes)


def test_raw_diff_rejects_stationary_target_run():
    # the caller rides +0x100 but the target run did NOT move: the
    # branch now lands on different code — real referent change. The
    # candidate block's leading run shifts +0x40 so the symbol offsets
    # still differ and a normalized diff row exists to classify.
    try:
        _outlined_case(c_run_shift=0, c_lead_shift=0x40)
    except AssertionError:
        pass
    else:
        raise AssertionError("stationary target run passed b3")


def test_raw_diff_rejects_differently_shifted_target_run():
    try:
        _outlined_case(c_run_shift=0x200)
    except AssertionError:
        pass
    else:
        raise AssertionError("differently-shifted target run passed b3")


def test_raw_diff_rejects_byte_changed_target_run():
    # run rides the shift but one NON-BRANCH instruction word changed:
    # the branch lands on the same relative slot of DIFFERENT code
    try:
        _outlined_case(c_run_word=0xD503201F ^ 0x20)
    except AssertionError:
        pass
    else:
        raise AssertionError("byte-changed target run passed b3")


def test_raw_diff_accepts_reencoded_branch_absolute_same():
    # measured shape (9 of 15 target runs): the run rides +0x100, its
    # internal bl targets a FIXED function; imm26 re-encodes but the
    # decoded absolute targets are bit-identical -> benign re-encoding
    fixed = 0xFFFFFFF007518000 + 0x40
    classes = _outlined_case(inner=(3, fixed, fixed, 0xF4))
    assert classes and all(c[1] == "b3" for c in classes)


def test_raw_diff_accepts_inner_branch_riding_target_own_shift():
    # measured shape (4 of 15): bl _kernel_debug rides +0xf4 (the
    # function's own instrumentation-induced relocation) while the
    # outlined run rides +0x100; target delta == TARGET FUNCTION's own
    # first-address shift -> benign (content legality is the main
    # SHARED loop's job, non-recursive adjudicated form)
    t_b = 0xFFFFFFF007518000 + 0x78
    classes = _outlined_case(inner=(3, t_b, t_b + 0xF4, 0xF4))
    assert classes and all(c[1] == "b3" for c in classes)


def test_raw_diff_rejects_inner_branch_wrong_delta():
    # inner bl absolute targets differ by 0x100 but _kernel_debug's own
    # shift is 0xf4: neither absolute-same nor own-shift -> real change
    t_b = 0xFFFFFFF007518000 + 0x78
    try:
        _outlined_case(inner=(3, t_b, t_b + 0x100, 0xF4))
    except AssertionError:
        pass
    else:
        raise AssertionError("inner branch with wrong delta passed b3")


def test_raw_diff_rejects_inner_branch_stationary_target():
    # _kernel_debug's base did NOT move but the bl's decoded target
    # did: the branch now lands elsewhere in a stationary function
    t_b = 0xFFFFFFF007518000 + 0x78
    try:
        _outlined_case(inner=(3, t_b, t_b + 0xF4, 0))
    except AssertionError:
        pass
    else:
        raise AssertionError("inner branch to stationary target passed b3")


# ---------------------------------------------------------------------------
# 10. finding 40: regidx detector must model same-register rewrites.
#     P3-c (stale mov kept, later #0, same-name consumer) and P3-b
#     (rename consumer) are false positives driven by the stale mov;
#     rewrite modeling kills both. P3-a replacement form stays empty
#     (positive lock), P3-d live binding stays detected (positive lock).
#     P3-e rename-without-rewrite is a known boundary, NOT locked here.
# ---------------------------------------------------------------------------

def test_regidx_rewrite_same_reg_kills_stale_slot():
    ins = [("mov", "w10, #62392"), ("mov", "w10, #0"),
           ("str", "x9, [x8, w10]")]
    assert mod.slot_offsets(ins) == set()


def test_regidx_rewrite_rename_consumer_stale():
    ins = [("mov", "w10, #62392"), ("mov", "w10, #0"),
           ("str", "x9, [x8, x11]")]
    assert mod.slot_offsets(ins) == set()


def test_regidx_replace_form_empty():
    ins = [("mov", "w10, #0"), ("str", "x9, [x8, x11]")]
    assert mod.slot_offsets(ins) == set()


def test_regidx_live_binding_control():
    ins = [("mov", "w10, #62392"), ("str", "x9, [x8, w10]")]
    assert mod.slot_offsets(ins) == {0x77}


def test_regidx_clobber_by_other_write():
    ins = [("mov", "w10, #62392"), ("add", "w10, w10, #8"),
           ("str", "x9, [x8, w10]")]
    assert mod.slot_offsets(ins) == set()


def test_regidx_x_w_alias_binding():
    # w10 and x10 are one architectural register: mov w10 materializes,
    # str [x8, x10] consumes (measured vivo shape uses the alias)
    ins = [("mov", "w11, #62280"), ("str", "x10, [x9, x11]")]
    assert mod.slot_offsets(ins) == {0x69}


# ---------------------------------------------------------------------------
# 11. finding 41: success report must carry an identity header (gate,
#     candidate macho, candidate disasm, baseline disasm, three
#     negatives, order-38 patch sha256).
# ---------------------------------------------------------------------------

def test_identity_lines_cover_all_artifacts():
    shas = {k: ("%064x" % i) for i, k in enumerate(
        ("gate", "macho", "cand", "base", "exp29", "exp28", "exp27", "order38"))}
    lines = mod.identity_lines(shas["gate"], shas["macho"], shas["cand"],
                               shas["base"],
                               {"exp29": shas["exp29"], "exp28": shas["exp28"],
                                "exp27": shas["exp27"]},
                               shas["order38"])
    joined = "\n".join(lines)
    for v in shas.values():
        assert v in joined
    assert all(l.startswith("IDENTITY ") for l in lines)


# ---------------------------------------------------------------------------
# 12. finding 42: atomic outputs. A failed objdump must leave NO file at
#     the final disasm path (old code left a truncated file); the report
#     write must go through tmp+rename (old code wrote in place).
# ---------------------------------------------------------------------------

def test_disassemble_failure_leaves_no_output(tmp_path, monkeypatch):
    out = tmp_path / "cand.disasm"

    class _P:
        returncode = 1
        stderr = "boom"

    def fake_run(cmd, stdout=None, stderr=None, text=None):
        stdout.write("truncated partial output")
        return _P()

    monkeypatch.setattr(mod.subprocess, "run", fake_run)
    try:
        mod.disassemble(tmp_path / "macho", out)
    except SystemExit:
        pass
    else:
        raise AssertionError("failed objdump did not raise")
    assert not out.exists(), "truncated disasm left at final path"


def test_report_write_is_atomic(tmp_path, monkeypatch):
    import os as _os
    out = tmp_path / "report.txt"

    def boom(src, dst):
        raise OSError("rename refused")

    monkeypatch.setattr(_os, "replace", boom)
    try:
        mod.atomic_write_text(out, "full report text")
    except OSError:
        pass
    else:
        raise AssertionError("rename failure did not propagate")
    assert not out.exists(), "report written in place before rename"


# ---------------------------------------------------------------------------
# 13. b4 adjudication (58622, /tmp/exp30b-linkedgate-verify/findings-probes/
#     b4-adjudication.md): fix-1 exposed 2222 non-raw-identical SHARED
#     functions whose re-encoded branch rows now differ (2761 rows, all
#     branch-class). A: b4 shares the SAME _relocated_run_proof with b3
#     (no second copy); d==0 branch rows never ride b4 (fail-closed); no
#     uniform-caller-delta requirement. B: _target_func_shift anchors on
#     the CONTAINING RUN's start delta, not the symbol block's first
#     address (multi-run scatter blocks have stationary bases while
#     later runs relocate). C: gap-island rows are proven by walking
#     BOTH machos; the baseline macho sha is pinned; island rows without
#     a verified baseline macho raise (fail-closed).
# ---------------------------------------------------------------------------

def _adrp_word(addr, page, rd=8):
    imm = (page - (addr & ~0xFFF)) >> 12
    return (0x90000000 | ((imm & 3) << 29)
            | (((imm >> 2) & 0x7FFFF) << 5) | rd)


def _stream_at(addrs, items):
    return [(a, w.to_bytes(4, "little"), op, args)
            for a, (op, args, w) in zip(addrs, items)]


def _b4_case(run_shift=0xC8, caller_shift=0xC8, bl_extra=0,
             add_imm_c=16, lead_shift=0, caller_gap=0,
             read_b=None, read_c=None):
    # non-raw-identical caller: the caller straddles a page boundary so
    # its adrp imm re-encodes (measured _IOTrackingAdd.cold.3 shape);
    # the adrp+add lea row resolves EQUAL both sides (same page, same
    # lo12), the only differing row is the bl riding the target run's
    # relocation while the scattered block's base stays put.
    sb = 0xFFFFFFF007700F40
    sc = sb + caller_shift
    page = 0xFFFFFFF007600000
    block = 0xFFFFFFF007672000
    run_a_b = block + 0x100
    run_a_c = run_a_b + run_shift
    tb = run_a_b + 0x10
    tc = run_a_c + 0x10 + bl_extra
    addrs_b = [sb, sb + 4, sb + 8, sb + 12]
    addrs_c = [sc, sc + 4, sc + 8 + caller_gap, sc + 12 + caller_gap]
    rb = _stream_at(addrs_b, [
        ("adrp", "x8, 0x%x" % page, _adrp_word(sb, page)),
        ("add", "x8, x8, #16", 0x91004108),
        ("bl", "0x%x" % tb, _bl_word(tb - (sb + 8))),
        ("ret", "", 0xD65F03C0)])
    rc = _stream_at(addrs_c, [
        ("adrp", "x8, 0x%x" % page, _adrp_word(sc, page)),
        ("add", "x8, x8, #%d" % add_imm_c,
         0x91000000 | (add_imm_c << 10) | (8 << 5) | 8),
        ("bl", "0x%x" % tc, _bl_word(tc - addrs_c[2])),
        ("ret", "", 0xD65F03C0)])
    lead_b = _raw_stream(block, [("nop", "", 0xD503201F)] * 4)
    lead_c = _raw_stream(block + lead_shift, [("nop", "", 0xD503201F)] * 4)
    run_b = _raw_stream(run_a_b, [("nop", "", 0xD503201F)] * 8)
    run_c = _raw_stream(run_a_c, [("nop", "", 0xD503201F)] * 8)
    sib = _raw_stream(block + 0x2000, [("nop", "", 0xD503201F)] * 4)
    blk_b = lead_b + run_b + sib
    blk_c = sorted(lead_c + run_c + sib, key=lambda t: t[0])
    tab_b = {"_victim": _rich_from_raw(rb),
             "_OUTLINED_FUNCTION_1": _rich_from_raw(blk_b)}
    tab_c = {"_victim": _rich_from_raw(rc),
             "_OUTLINED_FUNCTION_1": _rich_from_raw(blk_c)}
    bytes_b = {"_victim": rb, "_OUTLINED_FUNCTION_1": blk_b}
    bytes_c = {"_victim": rc, "_OUTLINED_FUNCTION_1": blk_c}
    ib, ic = mod.Image(tab_b), mod.Image(tab_c)
    assert not mod.raw_identical(rb, rc), \
        "b4 construction must be non-raw-identical"
    mb, mc = [], []
    nb = mod.normalize_rich(_rich_from_raw(rb), ib, mb)
    nc = mod.normalize_rich(_rich_from_raw(rc), ic, mc)
    assert nb != nc, "b4 construction must produce a normalized difference"
    return mod.b4_diff_benign("_victim", rb, rc, nb, nc, mb, mc,
                              ib, ic, bytes_b, bytes_c, read_b, read_c)


def test_b4_accepts_reencoded_caller_branch_riding_run_shift():
    classes = _b4_case()
    assert classes and all(c[1] == "b4" for c in classes)
    assert [c[0] for c in classes] == [1]  # only the bl row differs


def test_b4_rejects_zero_delta_branch_row():
    # same absolute target both sides, but the block base moved so the
    # symbol-relative annotation drifted: d==0 branch rows never ride
    # b4 (adjudication A, fail-closed)
    try:
        _b4_case(run_shift=0, lead_shift=0x40)
    except AssertionError:
        pass
    else:
        raise AssertionError("d==0 branch row passed b4")


def test_b4_rejects_branch_not_matching_run_relocation():
    # bl target delta 0x108 but the target run rides 0xc8: real
    # referent change; no island readers either -> fail-closed
    try:
        _b4_case(bl_extra=0x40)
    except AssertionError:
        pass
    else:
        raise AssertionError("wrong-delta branch passed b4")


def test_b4_accepts_nonuniform_caller_addresses():
    # adjudication A: the proof is the TARGET run's relocation; the
    # caller's own address drift need not be uniform
    classes = _b4_case(caller_gap=0x40)
    assert classes and all(c[1] == "b4" for c in classes)


def test_b4_rejects_nonbranch_differing_row():
    # the add lo12 changed: the lea row resolves to different data
    # addresses; b4 covers branch rows only
    try:
        _b4_case(add_imm_c=20)
    except AssertionError:
        pass
    else:
        raise AssertionError("non-branch differing row passed b4")


# --- B: _target_func_shift anchors on the containing RUN, not the block ---

def _multirun_env(inner_delta=0xF4, run_shift=0xF4, lead_shift=0):
    # raw-identical caller b -> second run of a scattered symbol whose
    # block base is anchored by a stationary leading run; the second
    # run rides run_shift. The caller is raw-identical (same words) and
    # shifted +0x100; its b row differs only in the resolved annotation.
    sb, sc = 0xFFFFFFF007700000, 0xFFFFFFF007700100
    block = 0xFFFFFFF007672000
    r2_b = block + 0x1000
    r2_c = r2_b + run_shift
    tb, tc = r2_b + 0x10, r2_c + 0x10
    word = _b_word(tb - (sb + 4))
    rb = _raw_stream(sb, [("mov", "w0, #1", 0x52800020),
                          ("b", "0x%x" % tb, word),
                          ("ret", "", 0xD65F03C0)])
    rc = _raw_stream(sc, [("mov", "w0, #1", 0x52800020),
                          ("b", "0x%x" % tc, word),
                          ("ret", "", 0xD65F03C0)])
    lead_b = _raw_stream(block, [("nop", "", 0xD503201F)] * 4)
    lead_c = _raw_stream(block + lead_shift, [("nop", "", 0xD503201F)] * 4)
    run_b = _raw_stream(r2_b, [("nop", "", 0xD503201F)] * 8)
    run_c = _raw_stream(r2_c, [("nop", "", 0xD503201F)] * 8)
    blk_b = lead_b + run_b
    blk_c = sorted(lead_c + run_c, key=lambda t: t[0])
    tab_b = {"_victim": _rich_from_raw(rb), "_mr": _rich_from_raw(blk_b)}
    tab_c = {"_victim": _rich_from_raw(rc), "_mr": _rich_from_raw(blk_c)}
    bytes_b = {"_victim": rb, "_mr": blk_b}
    bytes_c = {"_victim": rc, "_mr": blk_c}
    return (mod.Image(tab_b), mod.Image(tab_c), bytes_b, bytes_c,
            rb, rc, tb, tc)


def test_target_func_shift_returns_run_delta_not_block_delta():
    ib, ic, bb, bc, rb, rc, tb, tc = _multirun_env()
    # block bases are equal (stationary lead run); the containing run
    # rides +0xf4 — the anchor must be the run start delta
    assert mod._target_func_shift(ib, ic, bb, bc, tb, tc) == 0xF4


def _multirun_inner_case(run_shift=0xF4, inner_delta=0xF4):
    # integration through _relocated_run_proof: raw-identical caller b
    # targets the scattered symbol's second run (+0x10 into it); that
    # run rides run_shift while the block base stays put. Inside the
    # run, a bl targets a fixed single-run _kd function; the decoded
    # target delta is inner_delta. Benign iff inner_delta == the _kd
    # CONTAINING-RUN start delta (== its block delta here); the old
    # block anchor misjudged the case where those differ (unit lock
    # above), and a stationary _kd with a moved decoded target must
    # still fail.
    # caller shift == target run shift (b3 requires d == caller delta);
    # the run anchor is what lets the INNER bl ride _kd's own shift
    sb, sc = 0xFFFFFFF007700000, 0xFFFFFFF007700000 + run_shift
    block = 0xFFFFFFF007672000
    r2_b = block + 0x1000
    r2_c = r2_b + run_shift
    tb, tc = r2_b + 0x10, r2_c + 0x10
    kd = 0xFFFFFFF007518000
    t_b = kd + 0x40
    t_c = t_b + inner_delta
    word = _b_word(tb - (sb + 4))
    rb = _raw_stream(sb, [("mov", "w0, #1", 0x52800020),
                          ("b", "0x%x" % tb, word),
                          ("ret", "", 0xD65F03C0)])
    rc = _raw_stream(sc, [("mov", "w0, #1", 0x52800020),
                          ("b", "0x%x" % tc, word),
                          ("ret", "", 0xD65F03C0)])
    lead_b = _raw_stream(block, [("nop", "", 0xD503201F)] * 4)
    items_b = [("nop", "", 0xD503201F)] * 8
    items_c = [("nop", "", 0xD503201F)] * 8
    items_b[3] = ("bl", "0x%x" % t_b, _bl_word(t_b - (r2_b + 12)))
    items_c[3] = ("bl", "0x%x" % t_c, _bl_word(t_c - (r2_c + 12)))
    run_b = _raw_stream(r2_b, items_b)
    run_c = _raw_stream(r2_c, items_c)
    kd_b = _raw_stream(kd, [("nop", "", 0xD503201F)] * 128)
    kd_c = _raw_stream(kd + inner_delta, [("nop", "", 0xD503201F)] * 128)
    blk_b = lead_b + run_b
    blk_c = lead_b + run_c  # lead stationary both sides: block base put
    tab_b = {"_victim": _rich_from_raw(rb), "_mr": _rich_from_raw(blk_b),
             "_kd": _rich_from_raw(kd_b)}
    tab_c = {"_victim": _rich_from_raw(rc), "_mr": _rich_from_raw(blk_c),
             "_kd": _rich_from_raw(kd_c)}
    bytes_b = {"_victim": rb, "_mr": blk_b, "_kd": kd_b}
    bytes_c = {"_victim": rc, "_mr": blk_c, "_kd": kd_c}
    ib, ic = mod.Image(tab_b), mod.Image(tab_c)
    mb, mc = [], []
    nb = mod.normalize_rich(_rich_from_raw(rb), ib, mb)
    nc = mod.normalize_rich(_rich_from_raw(rc), ic, mc)
    assert nb != nc
    return mod.raw_diff_benign("_victim", rb, rc, nb, nc, mb, mc,
                               ib, ic, bytes_b, bytes_c)


def test_b3_inner_branch_rides_multirun_target_run_shift():
    classes = _multirun_inner_case()
    assert classes and all(c[1] == "b3" for c in classes)


def test_b3_rejects_inner_branch_to_stationary_kd():
    # the outlined run rides +0xf4, but the inner bl's decoded target
    # moved +0xf4 while _kd stayed put: neither absolute-same nor
    # own-run-shift -> real referent change
    sb, sc = 0xFFFFFFF007700000, 0xFFFFFFF007700100
    block = 0xFFFFFFF007672000
    r2_b, r2_c = block + 0x1000, block + 0x1000 + 0xF4
    tb, tc = r2_b + 0x10, r2_c + 0x10
    kd = 0xFFFFFFF007518000
    t_b, t_c = kd + 0x40, kd + 0x40 + 0xF4
    word = _b_word(tb - (sb + 4))
    rb = _raw_stream(sb, [("mov", "w0, #1", 0x52800020),
                          ("b", "0x%x" % tb, word),
                          ("ret", "", 0xD65F03C0)])
    rc = _raw_stream(sc, [("mov", "w0, #1", 0x52800020),
                          ("b", "0x%x" % tc, word),
                          ("ret", "", 0xD65F03C0)])
    lead = _raw_stream(block, [("nop", "", 0xD503201F)] * 4)
    items_b = [("nop", "", 0xD503201F)] * 8
    items_c = [("nop", "", 0xD503201F)] * 8
    items_b[3] = ("bl", "0x%x" % t_b, _bl_word(t_b - (r2_b + 12)))
    items_c[3] = ("bl", "0x%x" % t_c, _bl_word(t_c - (r2_c + 12)))
    blk_b = lead + _raw_stream(r2_b, items_b)
    blk_c = lead + _raw_stream(r2_c, items_c)
    kd_s = _raw_stream(kd, [("nop", "", 0xD503201F)] * 128)
    tab_b = {"_victim": _rich_from_raw(rb), "_mr": _rich_from_raw(blk_b),
             "_kd": _rich_from_raw(kd_s)}
    tab_c = {"_victim": _rich_from_raw(rc), "_mr": _rich_from_raw(blk_c),
             "_kd": _rich_from_raw(kd_s)}
    bytes_b = {"_victim": rb, "_mr": blk_b, "_kd": kd_s}
    bytes_c = {"_victim": rc, "_mr": blk_c, "_kd": kd_s}
    ib, ic = mod.Image(tab_b), mod.Image(tab_c)
    mb, mc = [], []
    nb = mod.normalize_rich(_rich_from_raw(rb), ib, mb)
    nc = mod.normalize_rich(_rich_from_raw(rc), ic, mc)
    assert nb != nc
    try:
        mod.raw_diff_benign("_victim", rb, rc, nb, nc, mb, mc,
                            ib, ic, bytes_b, bytes_c)
    except AssertionError:
        pass
    else:
        raise AssertionError("inner branch to stationary _kd passed b3")


# --- C: island proof, revised closure rules (58622 C-section update) ---

ISLAND_D = 0x100
ISLAND_PREV = 0xFFFFFFF007700000
ISLAND_TB = ISLAND_PREV + 0x20          # prev run: 8 nops
ISLAND_TC = ISLAND_TB + ISLAND_D
ISLAND_NEXT = 0xFFFFFFF007701000        # next parsed run, both sides
ISLAND_DATA = 0xFFFFFFF007800000        # fixed data page referent


def _island_env(words_b, words_c, with_readers=True):
    # caller bl lands in the inter-run gap right at the previous run's
    # end; the island rides the previous run's relocation (+0x100).
    sb, sc = 0xFFFFFFF007702000, 0xFFFFFFF007702100
    rb = _raw_stream(sb, [("bl", "0x%x" % ISLAND_TB,
                           _bl_word(ISLAND_TB - sb)),
                          ("ret", "", 0xD65F03C0)])
    rc = _raw_stream(sc, [("bl", "0x%x" % ISLAND_TC,
                           _bl_word(ISLAND_TC - sc)),
                          ("ret", "", 0xD65F03C0)])
    prev_b = _raw_stream(ISLAND_PREV, [("nop", "", 0xD503201F)] * 8)
    prev_c = _raw_stream(ISLAND_PREV + ISLAND_D,
                         [("nop", "", 0xD503201F)] * 8)
    next_b = _raw_stream(ISLAND_NEXT, [("nop", "", 0xD503201F)] * 4)
    tab_b = {"_victim": _rich_from_raw(rb), "_prev_fn": _rich_from_raw(prev_b),
             "_next_fn": _rich_from_raw(next_b)}
    tab_c = {"_victim": _rich_from_raw(rc),
             "_prev_fn": _rich_from_raw(prev_c),
             "_next_fn": _rich_from_raw(next_b)}
    bytes_b = {"_victim": rb, "_prev_fn": prev_b, "_next_fn": next_b}
    bytes_c = {"_victim": rc, "_prev_fn": prev_c, "_next_fn": next_b}
    ib, ic = mod.Image(tab_b), mod.Image(tab_c)
    mb, mc = [], []
    nb = mod.normalize_rich(_rich_from_raw(rb), ib, mb)
    nc = mod.normalize_rich(_rich_from_raw(rc), ic, mc)
    assert nb != nc

    def mkread(base, words):
        tab = {base + 4 * i: w.to_bytes(4, "little")
               for i, w in enumerate(words)}
        return lambda a: tab.get(a)
    read_b = mkread(ISLAND_TB, words_b) if with_readers else None
    read_c = mkread(ISLAND_TC, words_c) if with_readers else None
    return mod.b4_diff_benign("_victim", rb, rc, nb, nc, mb, mc,
                              ib, ic, bytes_b, bytes_c, read_b, read_c)


def _island_adrp_pair(addr, page, imm=16):
    return [_adrp_word(addr, page), 0x91000000 | (imm << 10) | (8 << 5) | 8]


def test_island_accepts_reencoded_adrp_absolute_same():
    # island rides +0x100; its adrp+add points at a FIXED data page:
    # the adrp word re-encodes, the absolute referent is bit-identical
    wb = _island_adrp_pair(ISLAND_TB, ISLAND_DATA) + [0xD65F03C0]
    wc = _island_adrp_pair(ISLAND_TC, ISLAND_DATA) + [0xD65F03C0]
    classes = _island_env(wb, wc)
    assert classes and all(c[1] == "island" for c in classes)


def test_island_fail_closed_without_baseline_reader():
    wb = _island_adrp_pair(ISLAND_TB, ISLAND_DATA) + [0xD65F03C0]
    wc = _island_adrp_pair(ISLAND_TC, ISLAND_DATA) + [0xD65F03C0]
    try:
        _island_env(wb, wc, with_readers=False)
    except AssertionError:
        pass
    else:
        raise AssertionError("island row passed without macho readers")


def test_island_closure_catches_word_past_first_transfer():
    # 58622 revision 1 red case: b at island+0 jumps over the trap to
    # island+0x10; the word there mutated on the candidate side. A
    # first-termination walk stops at the b and misses it; the closure
    # must enqueue the b's in-gap target and catch the mutation.
    wb = [_b_word(0x10), 0xE7FFDEFE, 0, 0, 0xD503201F, 0xD65F03C0]
    wc = [_b_word(0x10), 0xE7FFDEFE, 0, 0, 0xD503201F ^ 0x20, 0xD65F03C0]
    try:
        _island_env(wb, wc)
    except AssertionError:
        pass
    else:
        raise AssertionError("mutated reachable word past first transfer "
                             "passed island walk")


def test_island_rejects_identical_adrp_with_changed_referent(monkeypatch):
    # 58622 revision 2 red case: the adrp WORD is identical on both
    # sides, but the island relocation crosses a 4KB page boundary, so
    # the same imm21 decodes to a page 0x1000 higher on the candidate
    # side. The referent is fixed DATA (no run, outside the gap):
    # delta 0x1000 is neither 0 nor d nor any run shift — bit-identity
    # alone must not pass it. (Within one page an identical adrp word
    # legitimately decodes to the same page; the crossing is what
    # exposes the drift, exactly the measured freeze_init shape.)
    import sys as _sys
    m = _sys.modules[__name__]
    monkeypatch.setattr(m, "ISLAND_PREV", 0xFFFFFFF007700FC0)
    monkeypatch.setattr(m, "ISLAND_TB", 0xFFFFFFF007700FE0)
    monkeypatch.setattr(m, "ISLAND_TC", 0xFFFFFFF0077010E0)
    monkeypatch.setattr(m, "ISLAND_NEXT", 0xFFFFFFF007701800)
    w = _adrp_word(m.ISLAND_TB, ISLAND_DATA)
    wb = [w, 0x91004108, 0xD65F03C0]
    wc = [w, 0x91004108, 0xD65F03C0]
    try:
        _island_env(wb, wc)
    except AssertionError:
        pass
    else:
        raise AssertionError("identical adrp with drifted referent "
                             "passed island walk")


def test_island_accepts_in_island_referent_riding_d():
    # adrp+add targets code INSIDE the island (self-reference): both
    # absolute referents ride d and land in the gap — joined into the
    # closure, whose words are then proven
    off = 0x10
    tb_ref = (ISLAND_TB + off) & ~0xFFF
    # island starts page-aligned for a clean adrp construction
    # (use ldr-literal instead: pc-relative, no page constraint)
    # ldr x8, #imm19*4 -> target island+0x10
    def ldr_lit(disp):
        return 0x58000000 | (((disp // 4) & 0x7FFFF) << 5) | 8
    wb = [ldr_lit(off), 0xD65F03C0, 0, 0, 0xD503201F, 0xD65F03C0]
    wc = [ldr_lit(off), 0xD65F03C0, 0, 0, 0xD503201F, 0xD65F03C0]
    classes = _island_env(wb, wc)
    assert classes and all(c[1] == "island" for c in classes)


def test_island_bl_does_not_terminate_walk():
    # 58622 revision form 3 red case: bl is a CALL — control returns to
    # the fallthrough side. An island whose bl is followed by a mutated
    # word must be caught; treating bl as a terminator truncates the
    # closure and passes vacuously (18778's first-version false green).
    fixed = ISLAND_DATA
    wb = [_bl_word(fixed - ISLAND_TB), 0xD503201F, 0xD65F03C0]
    wc = [_bl_word(fixed - ISLAND_TC), 0xD503201F ^ 0x20, 0xD65F03C0]
    try:
        _island_env(wb, wc)
    except AssertionError:
        pass
    else:
        raise AssertionError("mutated word after island bl passed "
                             "(bl treated as terminator)")


def test_island_plain_entry_word_flip_is_red():
    # 58622 revision form 4 red case: a PLAIN (non-PC-relative) entry
    # word — sub sp, sp, #0x20 — flipped on the candidate side. Every
    # visited word must enter the comparison, not only PC-relative ones
    # (18778's second-version false green).
    sub_sp = 0xD10083FF
    wb = [sub_sp, 0xD65F03C0]
    wc = [sub_sp ^ 0x20, 0xD65F03C0]
    try:
        _island_env(wb, wc)
    except AssertionError:
        pass
    else:
        raise AssertionError("flipped plain island entry word passed")


def test_island_rejects_unproven_external_referent():
    # ldr-literal points OUTSIDE the island at a fixed data address on
    # the baseline but a drifted one on the candidate (word re-encoded
    # to a different absolute target that rides no run): fail
    def ldr_lit(disp):
        return 0x58000000 | (((disp // 4) & 0x7FFFF) << 5) | 8
    disp_b = ISLAND_DATA - ISLAND_TB
    disp_c = ISLAND_DATA + 0x40 - ISLAND_TC
    wb = [ldr_lit(disp_b), 0xD65F03C0]
    wc = [ldr_lit(disp_c), 0xD65F03C0]
    try:
        _island_env(wb, wc)
    except AssertionError:
        pass
    else:
        raise AssertionError("unproven external island referent passed")


def test_baseline_macho_sha_pinned():
    assert mod.BASELINE_MACHO_SHA256 == (
        "eb1c6a3fe29ec73c94ba63a676636f34d875dc36da6c7a2a278c714a8dabd08c")


def test_identity_lines_include_baseline_macho_when_given():
    sha = "f" * 64
    lines = mod.identity_lines("a" * 64, "b" * 64, "c" * 64, "d" * 64,
                               {"exp29": "1" * 64, "exp28": "2" * 64,
                                "exp27": "3" * 64}, "e" * 64,
                               base_macho_sha=sha)
    assert any(sha in l and "baseline macho" in l for l in lines)
