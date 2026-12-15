"""Contract tests for the exp-43 LINKED-GATE (gen_linked_gate_exp43.py).

Derived section-by-section from the frozen exp42 mother contract
(tests/test_y35a_linked_gate_exp42_normalize.py). The mother gate
(evidence/gates/2026-12-14T0202Z-exp42/gen_linked_gate_exp42.py, sha256
44dc88d8d7ced69ae7069029e073753010f9aa50e7b7c6044ec8c724690be9b7)
and its contract stay byte-frozen; every exp43 semantic change is locked
HERE, red-first. Gate identity pin: filled at gate finalization (the
gate still takes census-driven re-pins; GATE_SHA256 below is the
measurement of record at commit time).

exp43 deltas over the exp42 mother (gate README difference table):

  1. comparison baseline is the exp42 CANDIDATE disasm (2af47fdf...),
     parse-pinned on BOTH sides (baseline 27655/1668188 inherited from
     the mother's candidate pin; candidate pin re-anchored from
     census-exp43.json parse_pins, the measurement of record);
     when work/exp42-baseline.disasm is absent the gate derives it
     from the mother's tracked xz with xz sha+size AND raw sha+size
     quadruple-pinned (2c507863.../9753352, 2af47fdf.../98355874),
     fail-closed; the exp31 pin survives only as the five-key
     manifest's byte-equal historical archive anchor;
  2. slot evidence: orders 42/43 add EIGHT stores, so the 28 inherited
     contract slots (16 30b + 8 order-40 + 4 order-41) stay BOTH-SIDES
     image-wide AND at every designated host both sides; the eight
     EXP43_NEW slots (0xC2,0xC9,0xD2..0xD7) are CANDIDATE-ONLY (four
     hosts exist in the exp42 baseline, slots absent there — exp41
     EXP41_NEW precedent); 0xC0 absent both sides; negative strict set
     grows to 43 (7 inherited + 36 contract); the gate's 36-slot
     universe is AST-cross-checked against the decoder's
     EXP43_INSTRUMENTATION_SLOTS;
  3. TWO-experiment-patch evidence binding: order-42
     native-y35a-pthread-shim-null-guard-v1.patch sha 5523bd57... and
     order-43 native-y35a-launchd-window-probe-v1.patch sha e4c64bfb...
     pinned; pthread_shims.c single hunk @@ -349,12 +349,36 @@ (net
     +24, set {0,24}); bsd_init.c two hunks @@ -1158,6 +1158,28 @@ and
     @@ -1286,6 +1308,26 @@ (net +42, set {0,22,42});
     combined_hunk_shift_sets UNIONS both patches per file (disjoint
     files here; orders 0..41 byte-identical in both images);
  4. cold table re-measured: census-exp43.json cold_uniform is the
     measurement of record (the bsd_init.c line inserts may reach
     cold blocks; the mother's empty-table conclusion is NOT
     inherited); the uniform same-register same-delta machinery stays
     fail-closed and fired==pinned keeps the table honest;
  5. segment relocation and every diff class re-measured fresh:
     data-shift / b4x / mov-line / b2-misdecode / ISLAND_ROWS_PINNED /
     RAW_SCATTER_ROWS_PINNED pins re-anchored from the exp43
     census/gate-run measurement of record (text growth may shift
     later segments; no zero-shift conclusion inherited);
  6. CHECKPOINT udf-padding exemption stays RETIRED (mother): streams
     equal, classifier call site absent, udf_padding_equal keeps its
     unit locks as machinery documentation;
  7. DEC hosts inherited both-sides: _setPop/_SetIdlePop carry 0x6B
     AND buckets 0x83/84/85 in BOTH images; _ClearIdlePop SAME 16-insn
     delegation stub both sides; _rtclock_intr no 0x6B either side
     (neither experiment patch touches these hosts);
  8. identity header: the mother's single idempotent sha line becomes
     TWO experiment lines (order42 + order43): 13 lines without the
     baseline macho, 14 with; gicv1/sgi/order33/order35 bindings
     retained;
  9. DIALECT17_WHITELIST: every entry re-anchored against the m43
     authoring disasm (measure-exp43.json whitelist_anchors is the
     measurement of record; order-42/43 inserts shift later rows);
     PENDING-CI-reanchor for the LLVM-17 runner rendering;
 10. main() sha-pins BOTH machos at entry (candidate db3d6604...,
     baseline 7566d8da... = the mother's exp42 candidate pin) and
     requires the baseline macho as argv[3] (fail-closed).

RED-first: before the gate is landed at
evidence/gates/2026-12-14T2341Z-exp43/gen_linked_gate_exp43.py these
locks fail on the missing gate file with the symptom sentence
"exp43 linked gate not yet landed: <path>". No ImportError may mask
the missing-file symptom.

CI portability: every path is ROOT-relative; physical-artifact
positives are skipif-guarded on object presence. This contract carries
NO git HEAD-blob lock (same as the mother); the landed-commit pairing
is locked by the binding backfill count-pair contract and the
wiring checklist, not here.
"""
import hashlib
import importlib.util
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[1]
GATE = ROOT / "evidence/gates/2026-12-14T2341Z-exp43/gen_linked_gate_exp43.py"
# full-path literals below are GATE_INPUTS declaration anchors:
#   evidence/gates/2026-12-14T2341Z-exp43/gen_linked_gate_exp43.py
#   patches/xnu/native-y35a-pthread-shim-null-guard-v1.patch
#   patches/xnu/native-y35a-launchd-window-probe-v1.patch
GATE_SHA256 = ("a78b10110a619b96de07108009a908bcf94583645fb808f712bacfb0009829bb")
# RED-first symptom: a missing gate must fail with THIS sentence in
# every test, never an ImportError from module loading.
assert GATE.is_file(), "exp43 linked gate not yet landed: %s" % GATE
assert hashlib.sha256(GATE.read_bytes()).hexdigest() == GATE_SHA256, \
    "exp43 linked gate sha drift: %s != pinned %s" % (GATE, GATE_SHA256)
_spec = importlib.util.spec_from_file_location("gen_linked_gate_exp43", GATE)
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


def test_exp40_inherited_slots_are_the_eight_order40_slots():
    # exp42: the eight order-40 slots are INHERITED (both images carry
    # order 40 already); the tuple value is the mother's measured set
    assert mod.EXP40_INHERITED_SLOTS == (0xC5, 0xC6, 0xC7, 0xC8,
                                         0xCA, 0xCB, 0xCC, 0xCD)


def test_exp43_instrumentation_slots_are_the_36_slot_union():
    assert mod.EXP43_INSTRUMENTATION_SLOTS == \
        (mod.NEW_SLOTS + mod.EXP40_INHERITED_SLOTS
         + mod.EXP42_NEW_SLOTS + mod.EXP43_NEW_SLOTS)
    assert len(mod.EXP43_INSTRUMENTATION_SLOTS) == 36
    assert len(set(mod.EXP43_INSTRUMENTATION_SLOTS)) == 36
    assert not set(mod.EXP42_NEW_SLOTS) & set(mod.NEW_SLOTS)
    assert not set(mod.EXP42_NEW_SLOTS) & set(mod.EXP40_INHERITED_SLOTS)
    assert not set(mod.EXP42_NEW_SLOTS) & set(mod.INHERITED_SLOTS)
    assert not set(mod.EXP42_NEW_SLOTS) & set(mod.ABSENT_SLOTS)
    assert not set(mod.EXP43_NEW_SLOTS) & set(
        mod.NEW_SLOTS + mod.EXP40_INHERITED_SLOTS + mod.EXP42_NEW_SLOTS)
    assert not set(mod.EXP43_NEW_SLOTS) & set(mod.INHERITED_SLOTS)
    assert not set(mod.EXP43_NEW_SLOTS) & set(mod.ABSENT_SLOTS)
    assert not set(mod.EXP40_INHERITED_SLOTS) & set(mod.NEW_SLOTS)
    assert not set(mod.EXP40_INHERITED_SLOTS) & set(mod.INHERITED_SLOTS)
    assert not set(mod.EXP40_INHERITED_SLOTS) & set(mod.ABSENT_SLOTS)


def test_exp43_new_slots_are_the_eight_orders42_43_stores():
    # order-42 TMARK pair + order-43 cursor pair + four rtclock
    # snapshots; cross-checked against the two patches' write sites
    assert mod.EXP43_NEW_SLOTS == (0xC2, 0xC9, 0xD2, 0xD3,
                                   0xD4, 0xD5, 0xD6, 0xD7)


def test_exp43_slot_hosts_match_the_two_patches_write_sites():
    assert mod.EXP43_SLOT_HOSTS == {
        0xC2: frozenset({"_pth_proc_hashinit"}),
        0xC9: frozenset({"_pth_proc_hashdelete"}),
        0xD2: frozenset({"_bsd_init"}),
        0xD3: frozenset({"_bsd_utaskbootstrap"}),
        0xD4: frozenset({"_bsd_init"}),
        0xD5: frozenset({"_bsd_init"}),
        0xD6: frozenset({"_bsd_utaskbootstrap"}),
        0xD7: frozenset({"_bsd_utaskbootstrap"}),
    }


def test_instr_funcs_gain_the_four_orders42_43_hosts():
    for sym in ("_pth_proc_hashinit", "_pth_proc_hashdelete",
                "_bsd_init", "_bsd_utaskbootstrap"):
        assert sym in mod.INSTR_FUNCS


def test_exp40_slot_hosts_match_measured_hosts():
    # host identities are the mother's measured order-40 table; exp42
    # re-verifies host presence on BOTH sides (direction lock below)
    assert mod.EXP40_SLOT_HOSTS == {
        0xC5: frozenset({"_y35a_hfs_register"}),
        0xC6: frozenset({"_vfs_mountroot"}),
        0xC7: frozenset({"_buf_biowait"}),
        0xC8: frozenset({"_buf_biowait"}),
        0xCA: frozenset({"_spec_strategy", "_mdevstrategy"}),
        0xCB: frozenset({"_hfs_mountfs"}),
        0xCC: frozenset({"_hfs_mountfs"}),
        0xCD: frozenset({"_vfs_mountroot"}),
    }


def test_instr_funcs_gain_the_three_new_hosts():
    for sym in ("_lck_mtx_sleep_deadline", "_timer_intr",
                "_timer_resync_deadlines"):
        assert sym in mod.INSTR_FUNCS


def test_instr_funcs_gain_the_six_order40_hosts():
    for sym in ("_y35a_hfs_register", "_vfs_mountroot", "_buf_biowait",
                "_spec_strategy", "_mdevstrategy", "_hfs_mountfs"):
        assert sym in mod.INSTR_FUNCS


# ---------------------------------------------------------------------------
# 3b. per-slot assertion DIRECTIONS, exp43 re-measured (census-exp43.json):
#     ALL 28 inherited contract slots and the 7 inherited slots are
#     BOTH-SIDES, image-wide AND at every designated host on both arms;
#     the EIGHT orders-42/43 slots are CANDIDATE-ONLY (hosts present in
#     the exp42 baseline, slots absent there — exp41 EXP41_NEW
#     precedent); 0xC0 absent in BOTH images. Locking only set
#     membership would let the gate implement a wrong direction and
#     still pass; these tests lock the directions themselves.
# ---------------------------------------------------------------------------

def _folded(*slots):
    return [(0x5000 + 4 * i, "str", "x10, [x9, #%d]" % (0xF000 + 8 * s))
            for i, s in enumerate(slots)]


def _evidence_funcs():
    # exp43 measured shape (census-exp43.json): the exp42 baseline
    # already carries orders 35/38/40/41, so ALL 28 inherited contract
    # slots and the 7 inherited slots are present in BOTH images at
    # their designated hosts; the eight orders-42/43 slots sit ONLY
    # in the candidate (four hosts exist both sides, streams empty of
    # the new stores at baseline).
    cand = {
        "_rtclock_intr": _folded(0x69, 0x6A, 0x4D, 0x4E, 0x4F, 0x87,
                                 0xBE, 0xBF, 0xC1, 0xC4, 0xC3, 0x25),
        "_lck_mtx_sleep_deadline": _folded(0x4D, 0xC3),
        "_setPop": _folded(0x6B, 0x83, 0x84, 0x85),
        "_SetIdlePop": _folded(0x6B, 0x83, 0x84, 0x85),
        "_ClearIdlePop": [(0x4000, "b", "0xfffffff00725ea3c <_setPop>")],
        "_timer_intr": _folded(0xBC, 0xBD),
        "_timer_resync_deadlines": _folded(0x26),
        "__ZN6ArmCpu15initDistributorEv": _folded(0x61),
        "__ZN6ArmCpu9interruptEv": _folded(0x62),
        "__ZN6ArmCpu9signalCPUEP5IOCPU": _folded(0x63),
        "__ZN6ArmCpu17enableCPUTimeBaseEb": _folded(0x64),
        # order-40 hosts: slots present in BOTH images (inherited)
        "_y35a_hfs_register": _folded(0xC5),
        "_vfs_mountroot": _folded(0xC6, 0xCD),
        "_buf_biowait": _folded(0xC7, 0xC8),
        "_spec_strategy": _folded(0xCA),
        "_mdevstrategy": _folded(0xCA),
        "_hfs_mountfs": _folded(0xCB, 0xCC),
        # order-41 hosts: candidate keeps the four slots at their
        # designated hosts (orders 0..41 byte-identical both sides)
        "_hfs_sysctl_register": _folded(0xCE, 0xCF),
        "_sysctl_register_oid": _folded(0xD0, 0xD1),
        # orders-42/43 hosts: candidate carries the eight new stores
        "_pth_proc_hashinit": _folded(0xC2),
        "_pth_proc_hashdelete": _folded(0xC9),
        "_bsd_init": _folded(0xD2, 0xD4, 0xD5),
        "_bsd_utaskbootstrap": _folded(0xD3, 0xD6, 0xD7),
    }
    base = {
        "_rtclock_intr": _folded(0x69, 0x6A, 0x4D, 0x4E, 0x4F, 0x87,
                                 0xBE, 0xBF, 0xC1, 0xC4, 0xC3, 0x25),
        "_lck_mtx_sleep_deadline": _folded(0x4D, 0xC3),
        "_setPop": _folded(0x6B, 0x83, 0x84, 0x85),
        "_SetIdlePop": _folded(0x6B, 0x83, 0x84, 0x85),
        "_ClearIdlePop": [(0x4000, "b", "0xfffffff00725ea3c <_setPop>")],
        "_timer_intr": _folded(0xBC, 0xBD),
        "_timer_resync_deadlines": _folded(0x26),
        "__ZN6ArmCpu15initDistributorEv": _folded(0x61),
        "__ZN6ArmCpu9interruptEv": _folded(0x62),
        "__ZN6ArmCpu9signalCPUEP5IOCPU": _folded(0x63),
        "__ZN6ArmCpu17enableCPUTimeBaseEb": _folded(0x64),
        "_y35a_hfs_register": _folded(0xC5),
        "_vfs_mountroot": _folded(0xC6, 0xCD),
        "_buf_biowait": _folded(0xC7, 0xC8),
        "_spec_strategy": _folded(0xCA),
        "_mdevstrategy": _folded(0xCA),
        "_hfs_mountfs": _folded(0xCB, 0xCC),
        # exp43: the exp42 baseline IS the mother's candidate, so the
        # four order-41 slots sit at their designated hosts here too
        "_hfs_sysctl_register": _folded(0xCE, 0xCF),
        "_sysctl_register_oid": _folded(0xD0, 0xD1),
        # exp42 baseline predates orders 42/43: hosts present, slots
        # absent (exp41 EXP41_NEW candidate-only precedent)
        "_pth_proc_hashinit": [],
        "_pth_proc_hashdelete": [],
        "_bsd_init": [],
        "_bsd_utaskbootstrap": [],
    }
    return cand, base


def test_slot_groups_partition_and_absent_canary():
    # exp42: the mother's candidate-only/host-scoped partition is
    # superseded by the both-sides measurement; the group VALUES are
    # inherited and the reserved canary stays 0xC0-only
    assert mod.NEW_SLOTS == (0x4D, 0x4E, 0x4F, 0x83, 0x84, 0x85,
                             0x87, 0xBC, 0xBD, 0x26, 0xBE, 0xBF,
                             0x25, 0xC1, 0xC3, 0xC4)
    assert mod.INHERITED_SLOTS == (0x61, 0x62, 0x63, 0x64,
                                   0x69, 0x6A, 0x6B)
    assert mod.ABSENT_SLOTS == (0xC0,)
    assert not set(mod.NEW_SLOTS) & set(mod.INHERITED_SLOTS)
    assert not set(mod.NEW_SLOTS) & set(mod.ABSENT_SLOTS)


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


def test_slot_evidence_exp43_slot_missing_in_candidate_fails():
    cand, base = _evidence_funcs()
    cand["_pth_proc_hashinit"] = []
    try:
        mod.slot_evidence_check(cand, base)
    except AssertionError as _e:
        assert "orders-42/43 slot 0xC2 absent in candidate" in str(_e), \
            "unexpected rejection message: %s" % _e
    else:
        raise AssertionError("candidate missing orders-42/43 slot passed")


def test_slot_evidence_exp43_slot_present_in_baseline_image_fails():
    # a new slot leaking into the baseline IMAGE (any host) means the
    # baseline is not the pre-orders-42/43 exp42 kernel
    cand, base = _evidence_funcs()
    base["_timer_intr"] = _folded(0xBC, 0xBD, 0xC2)
    try:
        mod.slot_evidence_check(cand, base)
    except AssertionError as _e:
        assert "orders-42/43 slot 0xC2 present in exp42 baseline" \
            in str(_e), "unexpected rejection message: %s" % _e
    else:
        raise AssertionError("baseline carrying orders-42/43 slot passed")


def test_slot_evidence_exp43_slot_at_baseline_designated_host_fails():
    # a new slot planted at its DESIGNATED baseline host trips the
    # image-wide absence check first (it subsumes the host check)
    cand, base = _evidence_funcs()
    base["_bsd_init"] = _folded(0xD2)
    try:
        mod.slot_evidence_check(cand, base)
    except AssertionError as _e:
        assert "orders-42/43 slot 0xD2 present in exp42 baseline" \
            in str(_e), "unexpected rejection message: %s" % _e
    else:
        raise AssertionError("baseline designated host carrying new slot "
                             "passed")


def test_slot_evidence_exp43_host_missing_fails():
    cand, base = _evidence_funcs()
    del base["_bsd_utaskbootstrap"]
    try:
        mod.slot_evidence_check(cand, base)
    except AssertionError as _e:
        assert "designated host missing: _bsd_utaskbootstrap" in str(_e), \
            "unexpected rejection message: %s" % _e
    else:
        raise AssertionError("missing baseline experiment host passed")


def test_slot_evidence_contract_slot_missing_in_baseline_fails():
    # exp42 direction flip: a 30b contract slot vanishing from the
    # baseline is a regression (both-sides presence is the evidence)
    cand, base = _evidence_funcs()
    base["_rtclock_intr"] = _folded(0x69, 0x6A, 0x4E, 0x4F, 0x87,
                                    0xBE, 0xBF, 0xC1, 0xC4, 0xC3, 0x25)
    base["_lck_mtx_sleep_deadline"] = _folded(0xC3)
    try:
        mod.slot_evidence_check(cand, base)
    except AssertionError as _e:
        assert "inherited contract slot 0x4D absent in exp42 baseline" \
            in str(_e), "unexpected rejection message: %s" % _e
    else:
        raise AssertionError("baseline missing contract slot 0x4D passed")


def test_slot_evidence_cand_only_missing_in_candidate_fails():
    cand, base = _evidence_funcs()
    cand["_rtclock_intr"] = _folded(0x69, 0x6A, 0x4D, 0x4E, 0x4F, 0x87,
                                    0xBE, 0xBF, 0xC1, 0xC3, 0x25)
    try:
        mod.slot_evidence_check(cand, base)
    except AssertionError as _e:
        assert "absent in candidate" in str(_e), \
            "unexpected rejection message: %s" % _e
        pass
    else:
        raise AssertionError("candidate missing 0xC4 passed")


def test_slot_evidence_contract_slot_missing_at_baseline_host_fails():
    # host-scoped BOTH-sides positive: the baseline designated host
    # losing its slot must fail even when the slot survives image-wide
    # (carry it at a non-designated function so the image-wide arms pass)
    cand, base = _evidence_funcs()
    base["_timer_intr"] = _folded(0xBD)
    base["_other_carrier_fn"] = _folded(0xBC)
    try:
        mod.slot_evidence_check(cand, base)
    except AssertionError as _e:
        assert "slot 0xBC absent at baseline host _timer_intr" in str(_e), \
            "unexpected rejection message: %s" % _e
    else:
        raise AssertionError("baseline host without 0xBC passed on "
                             "image-wide presence alone")


def test_slot_evidence_host_scoped_candidate_host_missing_fails():
    # exp42 both-sides host-scoped positive, candidate arm: 0xBC
    # survives image-wide via a synthetic carrier function only (the
    # exp42 measured baseline has no false-positive hosts to borrow);
    # the designated host lost it -> the host arm must fail
    cand, base = _evidence_funcs()
    cand["_other_carrier_fn"] = _folded(0xBC)
    cand["_timer_intr"] = _folded(0xBD)
    try:
        mod.slot_evidence_check(cand, base)
    except AssertionError as _e:
        assert "slot 0xBC absent at candidate host _timer_intr" \
            in str(_e), "unexpected rejection message: %s" % _e
        pass
    else:
        raise AssertionError("candidate host without 0xBC passed on "
                             "image-wide presence alone")


def test_slot_evidence_contract_slot_missing_in_baseline_image_fails():
    # exp42: the exp40 baseline carries order 38, so a low slot absent
    # from the baseline IMAGE (not just a host) is evidence drift and
    # must fail; dual anchor with the both-sides green control
    cand, base = _evidence_funcs()
    base["_timer_intr"] = _folded(0xBD)
    try:
        mod.slot_evidence_check(cand, base)
    except AssertionError as e:
        assert "inherited contract slot 0xBC absent in exp42 baseline" \
            in str(e), "unexpected rejection message: %s" % e
    else:
        raise AssertionError("baseline image without low slot 0xBC passed")


def test_slot_evidence_absent_slot_present_either_side_fails():
    cand, base = _evidence_funcs()
    cand["_rtclock_intr"] = cand["_rtclock_intr"] + _folded(0xC0)
    try:
        mod.slot_evidence_check(cand, base)
    except AssertionError as _e:
        assert "unused slot 0xC0 present in candidate" in str(_e), \
            "unexpected rejection message: %s" % _e
    else:
        raise AssertionError("0xC0 in candidate passed")
    cand, base = _evidence_funcs()
    # exp42 helper carries no fp hosts; the baseline arm plants the
    # unused slot on a fresh host instead of extending an fp host
    base["_dkioctl"] = _folded(0xC0)
    try:
        mod.slot_evidence_check(cand, base)
    except AssertionError as _e:
        assert "unused slot 0xC0 present in baseline" in str(_e), \
            "unexpected rejection message: %s" % _e
    else:
        raise AssertionError("0xC0 in baseline passed")


def test_slot_evidence_inherited_slot_missing_either_side_fails():
    cand, base = _evidence_funcs()
    base["__ZN6ArmCpu9interruptEv"] = []
    try:
        mod.slot_evidence_check(cand, base)
    except AssertionError as _e:
        assert "absent in exp42 baseline" in str(_e), \
            "unexpected rejection message: %s" % _e
        pass
    else:
        raise AssertionError("baseline missing inherited 0x62 passed")
    cand, base = _evidence_funcs()
    cand["__ZN6ArmCpu17enableCPUTimeBaseEb"] = []
    try:
        mod.slot_evidence_check(cand, base)
    except AssertionError as _e:
        assert "absent in candidate" in str(_e), \
            "unexpected rejection message: %s" % _e
        pass
    else:
        raise AssertionError("candidate missing inherited 0x64 passed")


def test_negative_slots_strict_43_image_wide_with_clean_green_control():
    # exp43: all 43 slots (7 inherited + 16 30b + 8 exp40 + 4 order-41
    # + 8 orders-42/43) are image-wide-absent in exp-29/28/27 under the
    # rich model. Green control: a clean negative image passes. Red
    # anchors: low slot at a former exemption host, low slot elsewhere,
    # inherited slot leak, exp40 slot leak, order-41 slot leak,
    # orders-42/43 slot leak — all must reject.
    clean = {"_dkioctl": [], "_dtrace_decode_arm": []}
    lines = []
    mod.negative_slots(clean, lines)
    assert any("43 slots" in ln for ln in lines)
    for host, slot in (("_dkioctl", 0xBC),          # former exempt host
                       ("_timer_intr", 0xBC),       # never exempt
                       ("_rtclock_intr", 0x69),     # inherited leak
                       ("_hfs_mountfs", 0xCB),      # exp40 slot leak
                       ("_dkioctl", 0xC5),          # exp40 at old fp host
                       ("_hfs_sysctl_register", 0xCE),   # order-41 leak
                       ("_dkioctl", 0xD1),          # order-41 at old fp host
                       ("_pth_proc_hashinit", 0xC2),     # order-42 leak
                       ("_dkioctl", 0xD7)):         # order-43 at old fp host
        neg = dict(clean)
        neg[host] = _folded(slot)
        try:
            mod.negative_slots(neg, [])
        except AssertionError as e:
            assert "already contains instrument slots" in str(e)
        else:
            raise AssertionError("negative image with slot 0x%02X at %s "
                                 "passed" % (slot, host))


def test_exp42_slot_missing_in_candidate_fails():
    cand, base = _evidence_funcs()
    cand["_hfs_sysctl_register"] = _folded(0xCE)   # 0xCF lost
    try:
        mod.slot_evidence_check(cand, base)
    except AssertionError as _e:
        assert "absent in candidate" in str(_e) and "0xCF" in str(_e), \
            "unexpected rejection message: %s" % _e
    else:
        raise AssertionError("candidate missing exp42 slot 0xCF passed")


def test_exp42_slot_missing_in_baseline_image_fails():
    # exp43 direction flip: the four order-41 slots are BOTH-SIDES;
    # losing one from the baseline IMAGE is evidence drift, not a leak
    cand, base = _evidence_funcs()
    base["_hfs_sysctl_register"] = _folded(0xCF)
    try:
        mod.slot_evidence_check(cand, base)
    except AssertionError as _e:
        assert "order-41 slot 0xCE absent in exp42 baseline image" \
            in str(_e), "unexpected rejection message: %s" % _e
    else:
        raise AssertionError("baseline image missing order-41 0xCE passed")


def test_exp40_contract_slot_missing_at_candidate_host_fails():
    # both-sides host-scoped positive, candidate arm: 0xCA survives
    # image-wide via _mdevstrategy only; the other designated host lost
    # it -> host-scoped positive must fail
    cand, base = _evidence_funcs()
    cand["_spec_strategy"] = []
    try:
        mod.slot_evidence_check(cand, base)
    except AssertionError as _e:
        assert "slot 0xCA absent at candidate host _spec_strategy" \
            in str(_e), "unexpected rejection message: %s" % _e
    else:
        raise AssertionError("exp40 host without 0xCA passed on "
                             "image-wide presence alone")


def test_exp42_slot_missing_at_baseline_host_fails():
    # exp43 host-scoped BOTH-sides positive, baseline arm: 0xCE
    # survives image-wide via a synthetic carrier only; the designated
    # baseline host lost it -> the host arm must fail (gate sentence
    # for the order-41 group is "missing at", measured from the gate)
    cand, base = _evidence_funcs()
    base["_hfs_sysctl_register"] = _folded(0xCF)
    base["_other_carrier_fn"] = _folded(0xCE)
    try:
        mod.slot_evidence_check(cand, base)
    except AssertionError as _e:
        assert "slot 0xCE missing at baseline host _hfs_sysctl_register" \
            in str(_e), "unexpected rejection message: %s" % _e
    else:
        raise AssertionError("baseline order-41 host without 0xCE passed "
                             "on image-wide presence alone")


def test_exp42_slot_missing_at_candidate_host_fails():
    # exp43 host-scoped BOTH-sides positive, candidate arm: 0xD0
    # survives image-wide via a synthetic carrier only; the designated
    # candidate host lost it -> the host arm must fail
    cand, base = _evidence_funcs()
    cand["_sysctl_register_oid"] = _folded(0xD1)
    cand["_other_carrier_fn"] = _folded(0xD0)
    try:
        mod.slot_evidence_check(cand, base)
    except AssertionError as _e:
        assert "slot 0xD0 missing at candidate host _sysctl_register_oid" \
            in str(_e), "unexpected rejection message: %s" % _e
    else:
        raise AssertionError("candidate order-41 host without 0xD0 passed "
                             "on image-wide presence alone")


def test_exp42_slot_designated_host_missing_fails():
    # exp43: keep 0xCE image-wide on the CANDIDATE through a
    # non-designated carrier and keep the BASELINE host intact (the
    # baseline image-wide arm now demands presence); deleting only the
    # candidate designated host makes the HOST-PRESENCE arm the
    # refusal point (gate sentence measured: "order-41 slot ...
    # designated host missing")
    cand, base = _evidence_funcs()
    del cand["_hfs_sysctl_register"]
    cand["_other_carrier_fn"] = _folded(0xCE)
    try:
        mod.slot_evidence_check(cand, base)
    except AssertionError as _e:
        assert "order-41 slot 0xCE designated host missing: " \
            "_hfs_sysctl_register" in str(_e), \
            "unexpected rejection message: %s" % _e
    else:
        raise AssertionError("absent designated host passed")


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
    # exp42 measured shape (order 41 touches none of these hosts; the
    # exp40 baseline already carries order 38):
    #   _setPop / _SetIdlePop: 0x6B AND buckets 0x83/0x84/0x85 in BOTH
    #   images;
    #   _ClearIdlePop: the SAME 16-insn delegation stub on BOTH sides,
    #   no 0x6B either side, one tail b <_setPop>;
    #   _rtclock_intr: no 0x6B on EITHER side.
    buckets = [0x83, 0x84, 0x85] if with_buckets else []
    stub = [(0x4000 + 4 * i, "nop", "") for i in range(15)] + \
        [(0x403C, "b", "0xfffffff00725ea3c <_setPop>")]
    cand = {
        "_setPop": _slot_stream(0x6B, *buckets),
        "_SetIdlePop": _slot_stream(0x6B, *buckets),
        "_ClearIdlePop": list(stub),
        "_rtclock_intr": _slot_stream(0x69),
    }
    base = {
        "_setPop": _slot_stream(0x6B, *buckets),
        "_SetIdlePop": _slot_stream(0x6B, *buckets),
        "_ClearIdlePop": list(stub),
        "_rtclock_intr": _slot_stream(0x69),
    }
    return cand, base


def test_dec_hosts_rebased_evidence_pass():
    cand, base = _dec_funcs()
    mod.dec_host_check(cand, base)


def test_dec_hosts_missing_bucket_in_candidate_fails():
    cand, base = _dec_funcs(with_buckets=False)
    try:
        mod.dec_host_check(cand, base)
    except AssertionError as _e:
        assert "lacks bucket" in str(_e), \
            "unexpected rejection message: %s" % _e
        pass
    else:
        raise AssertionError("candidate DEC host without buckets passed")


def test_dec_hosts_bucket_missing_in_baseline_fails():
    # exp42 direction flip: the buckets are inherited evidence; the
    # BASELINE losing one must fail (mother's leak arm is superseded)
    cand, base = _dec_funcs()
    base["_setPop"] = _slot_stream(0x6B, 0x84, 0x85)
    try:
        mod.dec_host_check(cand, base)
    except AssertionError as _e:
        assert "lacks inherited bucket 0x83 in base" in str(_e), \
            "unexpected rejection message: %s" % _e
    else:
        raise AssertionError("baseline DEC host without bucket 0x83 passed")


def test_dec_hosts_inherited_6b_missing_fails():
    cand, base = _dec_funcs()
    base["_setPop"] = _slot_stream()
    try:
        mod.dec_host_check(cand, base)
    except AssertionError as _e:
        assert "lacks inherited 0x6B in base" in str(_e), \
            "unexpected rejection message: %s" % _e
        pass
    else:
        raise AssertionError("baseline DEC host without inherited 0x6B passed")
    cand, base = _dec_funcs()
    cand["_SetIdlePop"] = _slot_stream(0x83, 0x84, 0x85)
    try:
        mod.dec_host_check(cand, base)
    except AssertionError as _e:
        assert "lacks inherited 0x6B in cand" in str(_e), \
            "unexpected rejection message: %s" % _e
        pass
    else:
        raise AssertionError("candidate DEC host without inherited 0x6B passed")


def test_dec_clearidlepop_delegation_must_target_setpop():
    # the stub's tail branch IS the delegation evidence, asserted on
    # BOTH sides in exp42; a stub without the b <_setPop> edge must fail
    cand, base = _dec_funcs()
    cand["_ClearIdlePop"] = [(0x4000 + 4 * i, "nop", "")
                             for i in range(16)]
    try:
        mod.dec_host_check(cand, base)
    except AssertionError as _e:
        assert "delegation evidence missing" in str(_e), \
            "unexpected rejection message: %s" % _e
        pass
    else:
        raise AssertionError("ClearIdlePop stub without delegation passed")


# ---------------------------------------------------------------------------
# 5. TWO-experiment-patch evidence binding (exp43: order-42 NULL guard
#    + order-43 window probe; the mother's single-idempotent binding is
#    superseded — BOTH images already carry orders 0..41
#    byte-identically, the experimental variables are the two patches)
# ---------------------------------------------------------------------------

ORDER42 = "patches/xnu/native-y35a-pthread-shim-null-guard-v1.patch"
ORDER43 = "patches/xnu/native-y35a-launchd-window-probe-v1.patch"


def test_experiment_patch_shas_pinned_to_real_patch_bytes():
    r42 = hashlib.sha256((ROOT / ORDER42).read_bytes()).hexdigest()
    r43 = hashlib.sha256((ROOT / ORDER43).read_bytes()).hexdigest()
    assert mod.ORDER42_PATCH == ORDER42
    assert mod.ORDER43_PATCH == ORDER43
    assert mod.ORDER42_SHA == r42 == (
        "5523bd57f8d5a92b1c597e8dd370f99e4e7d3ef1749d16ae4daa6d93ad7fc4ad")
    assert mod.ORDER43_SHA == r43 == (
        "e4c64bfb573327111d300af1d51f97a1dad33d2299fa0f6f0e7859de77fb5334")
    assert mod.EXPERIMENT_PATCHES == ((ORDER42, mod.ORDER42_SHA),
                                      (ORDER43, mod.ORDER43_SHA))


def test_experiment_per_file_line_deltas():
    # recomputed fresh from the two pinned patches: order-42 single
    # file bsd/pthread/pthread_shims.c single hunk @@ -349,12 +349,36 @@
    # (net +24); order-43 single file bsd/kern/bsd_init.c two hunks
    # @@ -1158,6 +1158,28 @@ and @@ -1286,6 +1308,26 @@ (net +42)
    assert mod.experiment_line_deltas() == {
        "bsd/pthread/pthread_shims.c": 24,
        "bsd/kern/bsd_init.c": 42,
    }


def test_experiment_hunk_shift_sets_recomputed_from_pinned_bytes():
    assert mod.experiment_hunk_shift_sets() == {
        "bsd/pthread/pthread_shims.c": {0, 24},
        "bsd/kern/bsd_init.c": {0, 22, 42},
    }


def test_combined_hunk_shift_sets_unions_both_patches():
    # exp43: combined_hunk_shift_sets unions BOTH patches' sets per
    # file; the two files are disjoint so each file's union equals its
    # own set; files touched by NEITHER patch carry {0} —
    # hfs_vfsutils.c included (orders 0..41 byte-identical both sides)
    si = mod.experiment_hunk_shift_sets()
    for f in si:
        assert mod.combined_hunk_shift_sets(f) == si[f], f
    assert mod.combined_hunk_shift_sets("bsd/pthread/pthread_shims.c") == \
        {0, 24}
    assert mod.combined_hunk_shift_sets("bsd/kern/bsd_init.c") == \
        {0, 22, 42}
    assert mod.combined_hunk_shift_sets("bsd/hfs/hfs_vfsutils.c") == {0}
    assert mod.combined_hunk_shift_sets("osfmk/kern/locks.c") == {0}


@pytest.mark.parametrize("which", ["order42", "order43"])
def test_experiment_patch_sha_drift_rejects(tmp_path, monkeypatch, which):
    import shutil
    # stage BOTH patches into the sandbox (the mechanism reads both on
    # every call), then corrupt exactly ONE: the drift of either patch
    # must fail closed in both mechanism functions
    for rel in (mod.ORDER42_PATCH, mod.ORDER43_PATCH):
        dst = tmp_path / rel
        dst.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy(ROOT / rel, dst)
    target = tmp_path / (mod.ORDER42_PATCH if which == "order42"
                         else mod.ORDER43_PATCH)
    data = bytearray(target.read_bytes())
    data[len(data) // 2] ^= 0x01
    target.write_bytes(bytes(data))
    monkeypatch.setattr(mod, "WORKTREE", tmp_path)
    for fn in (mod.experiment_line_deltas, mod.experiment_hunk_shift_sets):
        try:
            fn()
        except AssertionError as _e:
            assert "experiment patch sha drift" in str(_e), \
                "unexpected rejection message: %s" % _e
        else:
            raise AssertionError("drifted %s patch passed %s"
                                 % (which, fn.__name__))


# ---------------------------------------------------------------------------
# 6. cold __LINE__ shift exemptions: MEASURED EMPTY on the exp42->exp43
#    pair. The three mother cold blocks (_GetLogicalBlockSize.cold.1/.2,
#    _hfs_end_transaction.cold.1) carry __LINE__ immediates 2106/2132/
#    3548/3549, all BELOW the guard hunk's old-file start line 4391, so
#    the +13 shift never reaches them: both sides normalize equal and
#    the full-image uniform-mov scan measured ZERO hits. The exemption
#    machinery and the fired==pinned discipline stay verbatim; under an
#    empty table ANY firing is red.
# ---------------------------------------------------------------------------


def test_cold_shift_exempt_table_is_the_one_measured_row():
    # fresh exp42->exp43 measurement (census-exp43.json cold_uniform):
    # EXACTLY ONE symbol, _bsdthread_register.cold.1, delta 24 on w1
    # (formal-path red sample row 2: mov w1, #375 -> #399). The mother's
    # empty-table conclusion is NOT inherited; the mother's three-symbol
    # hfs table was itself an inheritance error. A stale or extra entry
    # would fail fired==pinned.
    tab = mod.cold_shift_exempt()   # verifies both experiment shas first
    assert tab == {"_bsdthread_register.cold.1": 24}
    assert len(tab) == 1
    assert tuple(mod.PTHREAD_SHIMS_COLD_24) == ("_bsdthread_register.cold.1",)
    assert mod.FILE_OF["_bsdthread_register.cold.1"] == \
        "bsd/pthread/pthread_shims.c"
    # mother-table symbols must NOT silently reappear
    assert "_lck_mtx_wakeup_adjust_pri" not in tab
    assert "_GetLogicalBlockSize.cold.1" not in tab


def test_cold_uniform_rule_accepts_multi_site_same_register_delta():
    # measured multi-assert cold shape (_hfs_unmount.cold.1 two sites,
    # _vnode_initialize four): EVERY differing row is a mov wN,#imm,
    # same register, same delta; the mother exactly-one-mov rule
    # cannot express these and must stay narrow
    nb = [("mov", "w1, #100"), ("bl", "<_panic>"),
          ("mov", "w1, #200"), ("ret", "")]
    nc = [("mov", "w1, #138"), ("bl", "<_panic>"),
          ("mov", "w1, #238"), ("ret", "")]
    assert mod.cold_line_shift_uniform(nb, nc, 38)
    assert not mod.cold_line_shift_only(nb, nc, 38)  # mother rule: 1 mov
    # single-mov shape still green under the uniform rule
    nb1 = [("mov", "w1, #1414"), ("bl", "<_panic>")]
    nc1 = [("mov", "w1, #1440"), ("bl", "<_panic>")]
    assert mod.cold_line_shift_uniform(nb1, nc1, 26)


def test_cold_uniform_rule_rejects_wrong_delta_register_or_shape():
    nb = [("mov", "w1, #100"), ("mov", "w1, #200"), ("ret", "")]
    # wrong delta on one row
    nc = [("mov", "w1, #138"), ("mov", "w1, #239"), ("ret", "")]
    assert not mod.cold_line_shift_uniform(nb, nc, 38)
    # different destination register
    nc2 = [("mov", "w1, #138"), ("mov", "w2, #238"), ("ret", "")]
    assert not mod.cold_line_shift_uniform(nb, nc2, 38)
    # a non-mov differing row is a real change
    nc3 = [("mov", "w1, #138"), ("mov", "w1, #238"), ("bl", "<_x>")]
    assert not mod.cold_line_shift_uniform(nb, nc3, 38)
    # identical streams are never an exemption
    assert not mod.cold_line_shift_uniform(nb, nb, 38)
    # length change is structure, not a line shift
    assert not mod.cold_line_shift_uniform(nb, nc[:2], 38)


def test_cold_deltas_bound_to_combined_sets_and_file_of():
    # every measured delta must be a member of its file's combined
    # experiment hunk set; the FILE_OF map is the fresh-traced
    # evidence anchor. The anchors below lock the machinery the
    # measured table rides on.
    tab = mod.cold_shift_exempt()
    assert mod.FILE_OF["_GetLogicalBlockSize"] == "bsd/hfs/hfs_vfsutils.c"
    assert mod.FILE_OF["_hfs_end_transaction"] == "bsd/hfs/hfs_vfsutils.c"
    for sym, delta in tab.items():
        sets, src = mod.shift_sets_for_combined(sym)
        assert sets is not None and delta in sets, (sym, delta, src)
    # exp43: neither experiment patch touches hfs_vfsutils.c or
    # kern_newsysctl.c (orders 0..41 byte-identical both sides): {0}
    assert mod.combined_hunk_shift_sets("bsd/hfs/hfs_vfsutils.c") == {0}
    assert mod.combined_hunk_shift_sets("bsd/kern/kern_newsysctl.c") == {0}
    assert mod.combined_hunk_shift_sets("bsd/kern/bsd_init.c") == {0, 22, 42}
    assert mod.combined_hunk_shift_sets("bsd/pthread/pthread_shims.c") == \
        {0, 24}
    # outlined union bound: experiment union covers 22/24/42; the
    # bound stays fail-closed regardless of fired rows
    sets, src = mod.shift_sets_for_combined("_OUTLINED_FUNCTION_1")
    assert src == "experiment-outlined-union"
    assert {22, 24, 42} <= sets


def test_cold_exempt_evidence_bound_rejects_drift(monkeypatch):
    # evidence binding red anchor: a delta outside the file's
    # experiment set must abort cold_shift_exempt (never a silent
    # whitelist). The measured table has ONE row
    # (_bsdthread_register.cold.1: 24, set {0,24}); poison FILE_OF so
    # the symbol resolves to a file with no experiment hunk (set {0}):
    # delta 24 cannot be a member and the recomputed bound must refuse.
    # This locks the fail-closed path any drifted entry would take.
    bad = dict(mod.FILE_OF)
    bad["_bsdthread_register.cold.1"] = "osfmk/kern/locks.c"  # set {0}
    bad["_bsdthread_register"] = "osfmk/kern/locks.c"
    monkeypatch.setattr(mod, "FILE_OF", bad)
    try:
        mod.cold_shift_exempt()
    except AssertionError as _e:
        assert "not in experiment hunk shift set" in str(_e), \
            "unexpected rejection message: %s" % _e
    else:
        raise AssertionError("out-of-set cold delta passed evidence bound")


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


def test_cold_deltas_are_members_of_experiment_cumulative_shift_sets():
    # evidence binding: every measured per-symbol delta must be one of
    # the cumulative line-shift values produced by an experiment hunk
    # ABOVE some source line in that file (recomputed from pinned
    # bytes of BOTH patches). The set lock stays regardless of the
    # measured table contents.
    sets = mod.experiment_hunk_shift_sets()
    assert sets == {
        "bsd/pthread/pthread_shims.c": {0, 24},
        "bsd/kern/bsd_init.c": {0, 22, 42},
    }
    tab = mod.cold_shift_exempt()
    for sym, delta in tab.items():
        fsets, src = mod.shift_sets_for_combined(sym)
        assert fsets is not None and delta in fsets, (sym, delta, src)
    # exp43: the mov-line table is EMPTY (no mixed functions exist on
    # this pair); the mother's wakeup_adjust_pri row must not reappear
    assert mod.MOV_LINE_ROWS_PINNED == set()


def _fake_macho(tmp_path, name="fake.macho", tag=0):
    # minimal mach-o header: magic + ncmds=0 at offset 16; readers and
    # segmap parse it to empty maps without touching any real artifact
    hdr = bytearray(64)
    hdr[0:4] = (0xFEEDFACF).to_bytes(4, "little")
    hdr[4:8] = (0x0100000C).to_bytes(4, "little")
    hdr[63] = tag
    p = tmp_path / name
    p.write_bytes(bytes(hdr))
    return p, hashlib.sha256(bytes(hdr)).hexdigest()


def test_main_rejects_output_path_that_would_overwrite_baseline(
        tmp_path, monkeypatch):
    # dual guard, path side: an output argument whose derived candidate
    # disasm path IS the pinned baseline file must fail BEFORE any
    # disassembly runs. exp43 main() sha-pins both machos FIRST, so the
    # fakes are sha-re-pinned to reach the guard. Layout note (inherited
    # minimal-adjustment register): exp42-baseline.disasm can never
    # collide with "<stem>-candidate.disasm"; the guard MECHANISM is
    # locked here through a monkeypatched colliding baseline name.
    import sys as _sys
    fake, fake_sha = _fake_macho(tmp_path)
    monkeypatch.setattr(mod, "BASELINE_MACHO", fake)
    monkeypatch.setattr(mod, "BASELINE_MACHO_SHA256", fake_sha)
    monkeypatch.setattr(mod, "CANDIDATE_MACHO_SHA256", fake_sha)
    monkeypatch.setattr(mod, "BASELINE_DISASM",
                        tmp_path / "linked-gate-candidate.disasm")
    calls = []
    real_dis = mod.disassemble
    mod.disassemble = lambda *a: calls.append(a)
    old_argv = _sys.argv
    _sys.argv = ["g", str(fake), str(tmp_path / "linked-gate.txt"),
                 str(fake)]
    try:
        try:
            mod.main()
        except AssertionError as _e:
            assert "output path would overwrite the pinned exp42 baseline disasm" in str(_e), \
                "unexpected rejection message: %s" % _e
            assert not calls, "disassemble ran before the path guard"
        else:
            raise AssertionError("baseline-overwriting output path passed")
    finally:
        _sys.argv = old_argv
        mod.disassemble = real_dis


def test_main_rejects_wrong_candidate_macho_sha(tmp_path, monkeypatch):
    # R3a shape at contract level: a swapped candidate kernel must fail
    # at the sha entry with the symptom sentence, before disassembly
    import sys as _sys
    base, base_sha = _fake_macho(tmp_path, "base.macho", tag=1)
    cand, _ = _fake_macho(tmp_path, "cand.macho", tag=2)
    monkeypatch.setattr(mod, "BASELINE_MACHO", base)
    monkeypatch.setattr(mod, "BASELINE_MACHO_SHA256", base_sha)
    calls = []
    real_dis = mod.disassemble
    mod.disassemble = lambda *a: calls.append(a)
    old_argv = _sys.argv
    _sys.argv = ["g", str(cand), str(tmp_path / "out.txt"),
                 str(base)]
    try:
        try:
            mod.main()
        except AssertionError as _e:
            assert "candidate macho sha" in str(_e) \
                and "!= pinned" in str(_e), \
                "unexpected rejection message: %s" % _e
            assert not calls, "disassemble ran before the sha guard"
        else:
            raise AssertionError("swapped candidate macho passed sha entry")
    finally:
        _sys.argv = old_argv
        mod.disassemble = real_dis


def test_main_rejects_wrong_baseline_macho_sha(tmp_path, monkeypatch):
    # R3b shape at contract level: a drifted baseline kernel must fail
    # at the sha entry with the symptom sentence, before disassembly
    import sys as _sys
    base, _ = _fake_macho(tmp_path, "base.macho", tag=3)
    cand, _ = _fake_macho(tmp_path, "cand.macho", tag=4)
    monkeypatch.setattr(mod, "BASELINE_MACHO", base)
    calls = []
    real_dis = mod.disassemble
    mod.disassemble = lambda *a: calls.append(a)
    old_argv = _sys.argv
    _sys.argv = ["g", str(cand), str(tmp_path / "out.txt"),
                 str(base)]
    try:
        try:
            mod.main()
        except AssertionError as _e:
            assert "baseline macho sha" in str(_e) \
                and "!= pinned" in str(_e), \
                "unexpected rejection message: %s" % _e
            assert not calls, "disassemble ran before the sha guard"
        else:
            raise AssertionError("drifted baseline macho passed sha entry")
    finally:
        _sys.argv = old_argv
        mod.disassemble = real_dis


def test_main_requires_explicit_baseline_macho_argument(tmp_path, monkeypatch):
    # ruling B (2026-12-13): the draft's hardcoded authoring-machine
    # BASELINE_MACHO default is retired; main() must fail closed with a
    # symptom sentence when the third argument is absent, never fall
    # back to a machine-specific path (30b fail-closed discipline).
    import sys as _sys
    cand, _ = _fake_macho(tmp_path, "cand.macho", tag=5)
    calls = []
    real_dis = mod.disassemble
    mod.disassemble = lambda *a: calls.append(a)
    old_argv = _sys.argv
    _sys.argv = ["g", str(cand), str(tmp_path / "out.txt")]
    try:
        with pytest.raises(SystemExit,
                           match="baseline macho argument required"):
            mod.main()
        assert not calls, "disassemble ran before the argument guard"
    finally:
        _sys.argv = old_argv
        mod.disassemble = real_dis


def test_baseline_macho_default_is_none_not_a_machine_path():
    # ruling B identity lock: no hardcoded default path may reappear
    assert mod.BASELINE_MACHO is None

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
    except AssertionError as _e:
        assert "negative disasm sha drift" in str(_e), \
            "unexpected rejection message: %s" % _e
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
        GATE.parent / "work/exp29-27132c2-kernel.disasm",
        GATE.parent / "work/exp28-ac3bd64-kernel.disasm",
        GATE.parent / "work/exp27-c77051a-kernel.disasm")),
    reason="exp42 layout keeps the negative disassemblies under "
           "the gate's work/ dir (gitignored raw form; committed form is "
           "the xz pins laid out by the workflow). Acceptance against the "
           "real files runs where they exist; the sha-pin constant test "
           "and the drift/missing rejection tests run everywhere, and "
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
    except AssertionError as _e:
        assert "unclassified referent change" in str(_e), \
            "unexpected rejection message: %s" % _e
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
    # audit-45: interior pool content compared over both machos; the
    # hole spans [start+0x180, start+0x240), identical bytes both sides
    def mkread(start):
        tab = {start + 0x180 + 4 * i: (0x11111111).to_bytes(4, "little")
               for i in range(0x30)}
        return lambda a: tab.get(a)
    ib = mod.Image({"_self_pool": _rich_from_raw(rb)})
    ic = mod.Image({"_self_pool": _rich_from_raw(rc)})
    nb, mb = _norm_meta(_rich_from_raw(rb), ib)
    nc, mc = _norm_meta(_rich_from_raw(rc), ic)
    classes = mod.raw_diff_benign("_self_pool", rb, rc, nb, nc, mb, mc,
                                  ib, ic, read_b=mkread(start_b),
                                  read_c=mkread(start_c))
    assert classes and all(c[1] == "b1" for c in classes)


def _trailing_pool_case(pool_words=1, next_gap=0x10, next_sym="_ovbcopy",
                        pool_word_b=0x11111111, pool_word_c=0x11111111,
                        readers=True, tail_word_b=0xAAAAAAAA,
                        tail_word_c=0xAAAAAAAA):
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
    # audit-45: pool CONTENT readers over both machos (synthetic word
    # tables); the pool bytes themselves are not part of either disasm
    # stream (objdump prints no pool rows)
    def mkread(start, word, tail_word):
        # full hole coverage up to the next symbol: pool_words carry the
        # pool content, the remaining padding is filler (identical on
        # both sides by default; the 3-byte-pool tail test makes the
        # OUT-OF-INTERVAL byte differ — it must never participate)
        hi = start + 4 * n_body + 4 * pool_words + next_gap
        tab = {}
        a = start + disp
        i = 0
        while a < hi:
            tab[a] = (word if i < pool_words else tail_word) \
                .to_bytes(4, "little")
            a += 4
            i += 1
        return lambda addr: tab.get(addr)
    read_b = mkread(start_b, pool_word_b, tail_word_b) if readers else None
    read_c = mkread(start_c, pool_word_c, tail_word_c) if readers else None
    return mod.raw_diff_benign("_trailing_pool", rb, rc, nb, nc, mb, mc,
                               ib, ic, {"_trailing_pool": rb},
                               {"_trailing_pool": rc},
                               read_b=read_b, read_c=read_c)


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
    except AssertionError as _e:
        assert "unclassified referent change" in str(_e), \
            "unexpected rejection message: %s" % _e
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
    except AssertionError as _e:
        assert "unclassified referent change" in str(_e), \
            "unexpected rejection message: %s" % _e
        pass
    else:
        raise AssertionError("external fixed-target shift passed raw path")


def test_raw_diff_b2_channel_accepts_only_pinned_keys(monkeypatch):
    # exp42: MISDECODE_EXEMPT is the EMPTY pin (zero b2 rows measured on
    # the exp40->exp42 pair). The b2 machinery is inherited verbatim;
    # this lock proves the channel is keyed on the pin: with the table
    # empty the mother's measured misdecode shape must FAIL, and with a
    # synthetic key registered (mechanism test only, never a real pin)
    # the SAME shape classifies b2 with target delta == shift.
    assert mod.MISDECODE_EXEMPT == set()
    start_b, start_c = 0xFFFFFFF00723D100, 0xFFFFFFF00723D1C0
    body = [("nop", "", 0xD503201F)] * 260
    body[0x404 // 4] = ("ldr",
                        "s16, 0xfffffff0072798c4 <_nfs4_readdir_rpc+0x9e0>",
                        0x1C1E1E10)
    rb = _raw_stream(start_b, body)
    body_c = list(body)
    body_c[0x404 // 4] = ("ldr",
                          "s16, 0xfffffff007279984 <_nfs4_readdir_rpc+0x9ac>",
                          0x1C1E1E10)
    rc = _raw_stream(start_c, body_c)
    try:
        _classify("_lz4_decode_asm", rb, rc)
    except AssertionError as _e:
        assert "unclassified referent change" in str(_e), \
            "unexpected rejection message: %s" % _e
    else:
        raise AssertionError("misdecode shape passed with the empty pin")
    monkeypatch.setattr(mod, "MISDECODE_EXEMPT",
                        {("_lz4_decode_asm", 0x404, "101e1e1c")})
    classes = _classify("_lz4_decode_asm", rb, rc)
    assert ("b2", ("_lz4_decode_asm", 0x404, "101e1e1c")) in \
        [(c[1], c[2]) for c in classes if c[1] == "b2"]


def test_raw_diff_rejects_pinned_key_with_wrong_target_delta(monkeypatch):
    # b2 key hits but the target delta is NOT the function shift ->
    # real difference, must fail (58622 implementation requirement).
    # exp42's real pin is empty, so the key is registered synthetically
    # to keep the MECHANISM locked; the empty-pin rejection is locked
    # by test_raw_diff_b2_channel_accepts_only_pinned_keys.
    monkeypatch.setattr(mod, "MISDECODE_EXEMPT",
                        {("_lz4_decode_asm", 0x404, "101e1e1c")})
    start_b, start_c = 0xFFFFFFF00723D100, 0xFFFFFFF00723D1C0
    body = [("nop", "", 0xD503201F)] * 260
    body[0x404 // 4] = ("ldr",
                        "s16, 0xfffffff0072798c4 <_nfs4_readdir_rpc+0x9e0>",
                        0x1C1E1E10)
    rb = _raw_stream(start_b, body)
    body_c = list(body)
    body_c[0x404 // 4] = ("ldr",
                          "s16, 0xfffffff0072799c4 <_nfs4_readdir_rpc+0xae0>",
                          0x1C1E1E10)
    rc = _raw_stream(start_c, body_c)
    try:
        _classify("_lz4_decode_asm", rb, rc)
    except AssertionError as _e:
        assert "unclassified referent change" in str(_e), \
            "unexpected rejection message: %s" % _e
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
    except AssertionError as _e:
        assert "unclassified referent change" in str(_e), \
            "unexpected rejection message: %s" % _e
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
    except AssertionError as _e:
        assert "fill word is a branch target (reachable)" in str(_e), \
            "unexpected rejection message: %s" % _e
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
    except AssertionError as _e:
        assert "printed adrp page != raw-word page" in str(_e), \
            "unexpected rejection message: %s" % _e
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
                   c_lead_shift=0, inner=None,
                   b_inner_word=None, c_inner_word=None):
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
                        _bl_word(t_b - (run_a_b + 4 * idx))
                        if b_inner_word is None else b_inner_word)
        items_c[idx] = ("bl", "0x%x" % t_c,
                        _bl_word(t_c - (run_a_c + 4 * idx))
                        if c_inner_word is None else c_inner_word)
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
    except AssertionError as _e:
        assert "unclassified referent change" in str(_e), \
            "unexpected rejection message: %s" % _e
        pass
    else:
        raise AssertionError("stationary target run passed b3")


def test_raw_diff_rejects_differently_shifted_target_run():
    try:
        _outlined_case(c_run_shift=0x200)
    except AssertionError as _e:
        assert "unclassified referent change" in str(_e), \
            "unexpected rejection message: %s" % _e
        pass
    else:
        raise AssertionError("differently-shifted target run passed b3")


def test_raw_diff_rejects_byte_changed_target_run():
    # run rides the shift but one NON-BRANCH instruction word changed:
    # the branch lands on the same relative slot of DIFFERENT code
    try:
        _outlined_case(c_run_word=0xD503201F ^ 0x20)
    except AssertionError as _e:
        assert "unclassified referent change" in str(_e), \
            "unexpected rejection message: %s" % _e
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
    except AssertionError as _e:
        assert "unclassified referent change" in str(_e), \
            "unexpected rejection message: %s" % _e
        pass
    else:
        raise AssertionError("inner branch with wrong delta passed b3")


def test_raw_diff_rejects_inner_branch_stationary_target():
    # _kernel_debug's base did NOT move but the bl's decoded target
    # did: the branch now lands elsewhere in a stationary function
    t_b = 0xFFFFFFF007518000 + 0x78
    try:
        _outlined_case(inner=(3, t_b, t_b + 0xF4, 0))
    except AssertionError as _e:
        assert "unclassified referent change" in str(_e), \
            "unexpected rejection message: %s" % _e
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
#     negatives, TWO experiment patch sha256 lines).
# ---------------------------------------------------------------------------

def test_identity_lines_cover_all_artifacts():
    keys = ("gate", "macho", "cand", "base", "exp29", "exp28", "exp27",
            "order42", "order43", "gicv1", "sgi", "order33", "order35")
    shas = {k: ("%064x" % i) for i, k in enumerate(keys)}
    lines = mod.identity_lines(shas["gate"], shas["macho"], shas["cand"],
                               shas["base"],
                               {"exp29": shas["exp29"], "exp28": shas["exp28"],
                                "exp27": shas["exp27"]},
                               {"order42": shas["order42"],
                                "order43": shas["order43"]},
                               patch_shas={"gicv1": shas["gicv1"],
                                           "sgi": shas["sgi"],
                                           "order33": shas["order33"],
                                           "order35": shas["order35"]})
    joined = "\n".join(lines)
    for v in shas.values():
        assert v in joined
    assert all(l.startswith("IDENTITY ") for l in lines)
    # exp43: the mother's single idempotent sha line becomes TWO
    # experiment lines: 4 + 3 negatives + 2 experiment + four
    # patches = 13
    assert len(lines) == 13
    # both experiment parameters plumbed through AND the gate's own
    # measured pins locked against the real patch bytes
    assert any("order42 patch sha256=" + shas["order42"] in l
               for l in lines)
    assert any("order43 patch sha256=" + shas["order43"] in l
               for l in lines)
    assert mod.ORDER42_SHA == hashlib.sha256(
        (ROOT / mod.ORDER42_PATCH).read_bytes()).hexdigest()
    assert mod.ORDER43_SHA == hashlib.sha256(
        (ROOT / mod.ORDER43_PATCH).read_bytes()).hexdigest()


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
    except AssertionError as _e:
        assert "zero-delta branch row (fail-closed)" in str(_e), \
            "unexpected rejection message: %s" % _e
        pass
    else:
        raise AssertionError("d==0 branch row passed b4")


def test_b4_rejects_branch_not_matching_run_relocation():
    # bl target delta 0x108 but the target run rides 0xc8: real
    # referent change; no island readers either -> fail-closed
    try:
        _b4_case(bl_extra=0x40)
    except AssertionError as _e:
        assert "unproven branch change" in str(_e), \
            "unexpected rejection message: %s" % _e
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
    except AssertionError as _e:
        assert "unclassified non-branch difference" in str(_e), \
            "unexpected rejection message: %s" % _e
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
    except AssertionError as _e:
        assert "unclassified referent change" in str(_e), \
            "unexpected rejection message: %s" % _e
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
    except AssertionError as _e:
        assert "unproven branch change" in str(_e), \
            "unexpected rejection message: %s" % _e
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
    except AssertionError as _e:
        assert "unproven branch change" in str(_e), \
            "unexpected rejection message: %s" % _e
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
    except AssertionError as _e:
        assert "unproven referent" in str(_e), \
            "unexpected rejection message: %s" % _e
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
    except AssertionError as _e:
        assert "unproven branch change" in str(_e), \
            "unexpected rejection message: %s" % _e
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
    except AssertionError as _e:
        assert "unproven branch change" in str(_e), \
            "unexpected rejection message: %s" % _e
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
    except AssertionError as _e:
        assert "unproven referent" in str(_e), \
            "unexpected rejection message: %s" % _e
        pass
    else:
        raise AssertionError("unproven external island referent passed")


def test_baseline_macho_sha_pinned():
    # exp43 baseline = the exp42 CANDIDATE kernel macho (native run
    # 49185493956 head 9de27909); fresh measured equal to the mother
    # gate's exp42 candidate pin (the chain's byte-identity across
    # orders 0..41)
    assert mod.BASELINE_MACHO_SHA256 == (
        "7566d8da7f2f9c0321cc9f48bc2ab801a9871d2f709b3e45c8a67b0edd427cf7")


def test_candidate_macho_sha_pinned():
    # exp43-binding kernel_sha: native run 49407581796 head d21c2ef3
    # (m43 build, manifest ci/native-build-manifest.r208-exp43-v1.json);
    # fresh measured equal to the offline-prep exp43-candidate.macho
    # blob sha256 (artifact unixnu-native-kernel-candidate-49407581796)
    assert mod.CANDIDATE_MACHO_SHA256 == (
        "db3d6604aae35aeaa7897b4b62355113a588e5b8127677f570172065faeaa5db")


def test_baseline_disasm_sha_pinned():
    # exp43 comparison baseline = the mother's frozen exp42-candidate
    # stripped disasm pin (PINS-exp42.json uncompressed sha; census
    # baseline sha cross-checked byte-equal)
    assert mod.BASELINE_DISASM_SHA256 == (
        "2af47fdff31d2b03531f902d82fb66058c2e1cb7f3c4d4dbea41aaef36720382")


def test_check_baseline_sha_rejects_drift(tmp_path):
    fake = tmp_path / "exp42-baseline.disasm"
    fake.write_bytes(b"drifted baseline bytes")
    try:
        mod.check_baseline_sha(fake)
    except AssertionError as _e:
        assert "exp42 baseline disasm sha drift" in str(_e), \
            "unexpected rejection message: %s" % _e
    else:
        raise AssertionError("drifted exp42 baseline passed sha pin")


@pytest.mark.skipif(not Path(mod.BASELINE_DISASM).is_file(),
                    reason="exp42 baseline disasm not laid out on this "
                           "checkout (gitignored raw form; the gate "
                           "derives it from the mother's tracked xz at "
                           "runtime); sha-pin and drift locks run "
                           "everywhere")
def test_check_baseline_sha_accepts_measured_file():
    mod.check_baseline_sha(mod.BASELINE_DISASM)


def test_identity_lines_include_baseline_macho_when_given():
    sha = "f" * 64
    lines = mod.identity_lines("a" * 64, "b" * 64, "c" * 64, "d" * 64,
                               {"exp29": "1" * 64, "exp28": "2" * 64,
                                "exp27": "3" * 64},
                               {"order42": "e" * 64, "order43": "4" * 64},
                               base_macho_sha=sha,
                               patch_shas={"gicv1": "9" * 64,
                                           "sgi": "8" * 64,
                                           "order33": "7" * 64,
                                           "order35": "6" * 64})
    assert any(sha in l and "exp42-baseline macho" in l for l in lines)


# ---------------------------------------------------------------------------
# 12. fifth form family (NEW-BLOCKER-branch-fields adjudication): a branch
#     word mutation that PRESERVES the decoded absolute target but changes
#     the instruction semantics (opcode b<->bl, cbz<->cbnz, tbz<->tbnz,
#     b.cond condition invert, Rt change, sf flip, tbz b40 flip) is a real
#     code change. Target legality alone is fail-open: both proof sites
#     (island_proof closure walk and _relocated_run_proof sub-stream) must
#     compare the non-immediate encoding fields through ONE shared mask
#     table, keeping opcode + Rt/Rn/cond/sf/b5/b40 and dropping only the
#     displacement immediates (imm26/imm19/imm14). Independently reproduced
#     on the real macho pair (repro series, 8/9 island forms + run b->bl).
# ---------------------------------------------------------------------------

ISLAND_FIELD_FIX = ISLAND_TB + 0x4000     # fixed target, dd==0 both sides


def _cbz_family_word(addr, target, rt=0, sf=0, op=0):
    imm19 = ((target - addr) // 4) & 0x7FFFF
    return ((sf & 1) << 31) | 0x34000000 | ((op & 1) << 24) \
        | (imm19 << 5) | (rt & 0x1F)


def _bcond_family_word(addr, target, cond=1):
    imm19 = ((target - addr) // 4) & 0x7FFFF
    return 0x54000000 | (imm19 << 5) | (cond & 0xF)


def _tbz_family_word(addr, target, rt=0, b40=0, b5=0, op=0):
    imm14 = ((target - addr) // 4) & 0x3FFF
    return ((b5 & 1) << 31) | 0x36000000 | ((op & 1) << 24) \
        | ((b40 & 0x1F) << 19) | (imm14 << 5) | (rt & 0x1F)


def _field_word(kind, addr, target):
    if kind == "b":
        return _b_word(target - addr)
    if kind == "bl":
        return _bl_word(target - addr)
    if kind == "cbz":
        return _cbz_family_word(addr, target)
    if kind == "cbnz":
        return _cbz_family_word(addr, target, op=1)
    if kind == "tbz":
        return _tbz_family_word(addr, target)
    if kind == "bcond":
        return _bcond_family_word(addr, target)
    raise AssertionError("unknown kind %s" % kind)


def _rt_plus_one(w):
    return (w & ~0x1F) | (((w & 0x1F) + 1) % 32)


# (base kind, mutation name, word -> word); every mutation keeps the
# decoded absolute target bit-identical (immediate fields untouched).
FIELD_MUTATIONS = [
    ("b", "b_to_bl", lambda w: w | 0x80000000),
    ("bl", "bl_to_b", lambda w: w & ~0x80000000),
    ("cbz", "cbz_to_cbnz", lambda w: w ^ 0x01000000),
    ("cbz", "cbz_rt_plus_one", _rt_plus_one),
    ("cbz", "cbz_sf_flip", lambda w: w ^ 0x80000000),
    ("cbnz", "cbnz_to_cbz", lambda w: w ^ 0x01000000),
    ("tbz", "tbz_to_tbnz", lambda w: w ^ 0x01000000),
    ("tbz", "tbz_b5_flip", lambda w: w ^ 0x80000000),
    ("tbz", "tbz_b40_flip", lambda w: w ^ 0x00080000),
    ("tbz", "tbz_rt_plus_one", _rt_plus_one),
    ("bcond", "bcond_cond_invert", lambda w: w ^ 0x1),
]


@pytest.mark.parametrize("kind,name,mut", FIELD_MUTATIONS,
                         ids=[m[1] for m in FIELD_MUTATIONS])
def test_island_rejects_target_preserving_field_mutation(kind, name, mut):
    wb = [_field_word(kind, ISLAND_TB, ISLAND_FIELD_FIX), 0xD65F03C0]
    wc = [mut(_field_word(kind, ISLAND_TC, ISLAND_FIELD_FIX)), 0xD65F03C0]
    # construction sanity: the mutation really preserves the target
    assert mod._branch_target_from_word(
        ISLAND_TC, wc[0].to_bytes(4, "little")) == ISLAND_FIELD_FIX
    try:
        _island_env(wb, wc)
    except AssertionError as _e:
        assert "unproven branch change" in str(_e), \
            "unexpected rejection message: %s" % _e
        return
    raise AssertionError("island accepted field mutation %s" % name)


@pytest.mark.parametrize("kind", ["b", "bl", "cbz", "cbnz", "tbz", "bcond"])
def test_island_accepts_same_class_reencoding(kind):
    # green control: same instruction class, displacement re-encoded for
    # the shifted island address, absolute target identical -> benign
    wb = [_field_word(kind, ISLAND_TB, ISLAND_FIELD_FIX), 0xD65F03C0]
    wc = [_field_word(kind, ISLAND_TC, ISLAND_FIELD_FIX), 0xD65F03C0]
    classes = _island_env(wb, wc)
    assert classes and all(c[1] == "island" for c in classes)


# --- run sub-stream field mutations (_relocated_run_proof, shared mask) ---

RUN_FIELD_ADDR_B = 0xFFFFFFF007672100 + 4 * 3
RUN_FIELD_ADDR_C = RUN_FIELD_ADDR_B + 0x100
# tbz imm14 reach is +-32KB: use an in-gap target inside the island so
# the same construction works for both proof sites (b/bl/cbz/b.cond keep
# the far fixed target; tbz gets its own nearby one)
RUN_TBZ_TARGET = 0xFFFFFFF007674000


def _run_field_target(kind):
    return RUN_TBZ_TARGET if kind == "tbz" else ISLAND_FIELD_FIX


def _run_field_case(kind, mut):
    # measured cold shape via the existing b3 harness: outlined run rides
    # +0x100, word index 3 is the inner branch to a FIXED target function
    # (dd==0, pure re-encoding path). The candidate inner word carries a
    # target-preserving field mutation -> must fail through the SAME
    # encoding comparison the island walk uses.
    t = _run_field_target(kind)
    inner = (3, t, t, 0xF4)
    classes = _outlined_case(
        inner=inner,
        b_inner_word=_field_word(kind, RUN_FIELD_ADDR_B, t),
        c_inner_word=mut(_field_word(kind, RUN_FIELD_ADDR_C, t)))
    return classes


@pytest.mark.parametrize("kind,name,mut", FIELD_MUTATIONS,
                         ids=[m[1] for m in FIELD_MUTATIONS])
def test_run_proof_rejects_target_preserving_field_mutation(kind, name, mut):
    t = _run_field_target(kind)
    wb = _field_word(kind, RUN_FIELD_ADDR_C, t)
    assert mod._branch_target_from_word(
        RUN_FIELD_ADDR_C, mut(wb).to_bytes(4, "little")) == t
    try:
        _run_field_case(kind, mut)
    except AssertionError as _e:
        assert "unclassified referent change" in str(_e), \
            "unexpected rejection message: %s" % _e
        return
    raise AssertionError("run proof accepted field mutation %s" % name)


@pytest.mark.parametrize("kind", ["b", "bl", "cbz", "cbnz", "tbz", "bcond"])
def test_run_proof_accepts_same_class_reencoding(kind):
    classes = _run_field_case(kind, lambda w: w)
    assert classes and all(c[1] == "b3" for c in classes)


def test_run_proof_rejects_branch_to_nonbranch_class_flip():
    # control the other direction: a plain mov word replaced by a b with
    # any target is a branch/non-branch mismatch, already fail-closed
    try:
        _outlined_case(c_run_word=_b_word(0x40))
    except AssertionError as _e:
        assert "unclassified referent change" in str(_e), \
            "unexpected rejection message: %s" % _e
        return
    raise AssertionError("plain word replaced by branch passed b3")


# --- WORKTREE environment override (Actions anchoring, three-way ruling) ---

def test_worktree_default_is_the_authored_constant():
    # fresh import with the env unset: the anchor must equal the authored
    # hardcoded constant (historical local reproducibility unchanged)
    import os
    env = dict(os.environ)
    env.pop("EXP42_WORKTREE", None)
    code = (
        "import importlib.util;"
        "spec=importlib.util.spec_from_file_location('g41_env',%r);"
        "m=importlib.util.module_from_spec(spec);spec.loader.exec_module(m);"
        "print(m.WORKTREE)" % str(GATE))
    import subprocess
    out = subprocess.run(["python3", "-I", "-c", code], env=env,
                         capture_output=True, text=True, check=True)
    assert out.stdout.strip() == "/Users/lingion_k/unixnu-ci-package-worktree"


def test_worktree_env_override_reanchors_inputs(tmp_path):
    import os
    import subprocess
    env = dict(os.environ)
    env["EXP43_WORKTREE"] = str(tmp_path)
    code = (
        "import importlib.util;"
        "spec=importlib.util.spec_from_file_location('g42_env',%r);"
        "m=importlib.util.module_from_spec(spec);spec.loader.exec_module(m);"
        "print(m.WORKTREE);print(m.BASELINE_DISASM)" % str(GATE))
    out = subprocess.run(["python3", "-I", "-c", code], env=env,
                         capture_output=True, text=True, check=True)
    lines = out.stdout.strip().splitlines()
    assert lines[0] == str(tmp_path)
    # exp43 layout (inherited from the exp42 draft): EVIDENCE_DIR
    # anchors at the gate file's own directory; the baseline disasm
    # lives under its work/ subdir and does NOT follow WORKTREE
    # (registered minimal-adjustment item, unchanged discipline)
    assert lines[1] == str(GATE.parent / "work/exp42-baseline.disasm")


# ---------------------------------------------------------------------------
# 14. storage-audit findings 45-48 (58622 independent confirmation,
#     audit45-48-ruling.md): four more fail-open / evidence-binding gaps,
#     fixed in the same batch as the fifth-form family.
# ---------------------------------------------------------------------------

# --- 45 (P1): b1 self-pool CONTENT must be compared over both machos ---

def test_b1_pool_content_mutation_is_red():
    # minimal ADR shape: pool word 0x11111111 vs 0x22222222; layout-slot
    # containment alone accepted it (fail-open reproduced by 58622)
    try:
        _trailing_pool_case(pool_word_b=0x11111111, pool_word_c=0x22222222)
    except AssertionError as _e:
        assert "pool content differs" in str(_e), \
            "unexpected rejection message: %s" % _e
        return
    raise AssertionError("mutated pool content passed b1")


def test_b1_pool_identical_content_shifted_is_green():
    classes = _trailing_pool_case(pool_word_b=0x11111111,
                                  pool_word_c=0x11111111)
    assert classes and all(c[1] == "b1" for c in classes)


def test_b1_pool_without_readers_fails_closed():
    try:
        _trailing_pool_case(readers=False)
    except AssertionError as _e:
        assert "b1 pool row requires both macho word readers" in str(_e), \
            "unexpected rejection message: %s" % _e
        return
    raise AssertionError("b1 pool row passed without macho readers")


# --- 46 (P2): regidx reachability / call-clobber / base rewrite ---

def test_regidx_consumer_after_unconditional_b_is_dead():
    ins = [("mov", "w10, #62392"), ("b", "0xfffffff007500000"),
           ("str", "x9, [x8, w10]")]
    assert mod.slot_offsets(ins) == set()


def test_regidx_consumer_after_ret_is_dead():
    ins = [("mov", "w10, #62392"), ("ret", ""),
           ("str", "x9, [x8, w10]")]
    assert mod.slot_offsets(ins) == set()


def test_regidx_consumer_after_bl_clobbers_caller_saved():
    # w10 is caller-saved (w0-w18): a bl invalidates the materialization
    ins = [("mov", "w10, #62392"), ("bl", "0xfffffff007500000"),
           ("str", "x9, [x8, w10]")]
    assert mod.slot_offsets(ins) == set()


def test_regidx_consumer_after_blr_clobbers_caller_saved():
    ins = [("mov", "w10, #62392"), ("blr", "x8"),
           ("str", "x9, [x8, w10]")]
    assert mod.slot_offsets(ins) == set()


def test_regidx_x_index_form_clobbers_after_bl():
    # x-form index of a caller-saved register clobbers too (same reg)
    ins = [("mov", "x10, #62392"), ("bl", "0xfffffff007500000"),
           ("str", "x9, [x8, x10]")]
    assert mod.slot_offsets(ins) == set()


def test_regidx_callee_saved_survives_bl():
    # x19-x28 are callee-saved: materialization survives a call; the
    # BASE must be callee-saved too (x8 would be clobbered by the call)
    ins = [("mov", "x19, #62392"), ("bl", "0xfffffff007500000"),
           ("str", "x9, [x20, x19]")]
    assert mod.slot_offsets(ins) == {0x77}


def test_regidx_caller_saved_base_clobbered_by_bl():
    # index callee-saved but base x8 caller-saved: the call kills the
    # base binding, no marker evidence
    ins = [("mov", "x19, #62392"), ("bl", "0xfffffff007500000"),
           ("str", "x9, [x8, x19]")]
    assert mod.slot_offsets(ins) == set()


def test_regidx_base_register_rewrite_kills_evidence():
    # the base register x8 is rewritten before the consumer: the old
    # binding must not be reused (base value itself need not be provable)
    ins = [("mov", "w10, #62392"), ("mov", "x8, #0"),
           ("str", "x9, [x8, w10]")]
    assert mod.slot_offsets(ins) == set()


def test_regidx_base_w_alias_rewrite_kills_evidence():
    # writing w8 aliases x8 (zero-extends): same invalidation
    ins = [("mov", "w10, #62392"), ("mov", "w8, #0"),
           ("str", "x9, [x8, w10]")]
    assert mod.slot_offsets(ins) == set()


def test_regidx_base_rewrite_then_live_rematerialization_fires():
    # base rewritten AFTER materialization but BEFORE a fresh index
    # materialization: the new binding is live at the consumer
    ins = [("mov", "w10, #62392"), ("mov", "x8, #0"),
           ("mov", "w10, #62392"), ("str", "x9, [x8, w10]")]
    assert mod.slot_offsets(ins) == {0x77}


def test_regidx_live_binding_after_branch_still_fires():
    # positive control: plain instructions between materialization and
    # consumer keep the binding live
    ins = [("mov", "w10, #62392"), ("nop", ""),
           ("str", "x9, [x8, w10]")]
    assert mod.slot_offsets(ins) == {0x77}


def test_regidx_renamed_boundary_still_fires_without_rewrite():
    # documented P3-e boundary (finding 40): renamed consumer with no
    # rewrite / transfer / call between stays green — must not change
    ins = [("mov", "w10, #62392"), ("str", "x9, [x8, w11]")]
    assert mod.slot_offsets(ins) == {0x77}


def test_regidx_dead_shape_rejected_at_image_level():
    # image-level negative with dual anchors: dead shapes naming real
    # CAND_ONLY / INHERITED slots must not leak into negative_slots;
    # each shape's LIVE twin must leak (raise), proving the negative
    # is not vacuous. 0xF000=61440: 0x4D->62056, 0x69->62280, 0x83->62488
    dead = {"_dead_b": [("mov", "w10, #62056"),
                        ("b", "0xfffffff007500000"),
                        ("str", "x9, [x8, w10]")],
            "_dead_bl": [("mov", "w11, #62280"),
                         ("bl", "0xfffffff007500000"),
                         ("str", "x9, [x8, w11]")],
            "_dead_base": [("mov", "w10, #62488"),
                           ("mov", "x8, #0"),
                           ("str", "x9, [x8, w10]")]}
    live = {"_live_b": [("mov", "w10, #62056"),
                        ("str", "x9, [x8, w10]")],
            "_live_bl": [("mov", "x19, #62280"),
                         ("bl", "0xfffffff007500000"),
                         ("str", "x9, [x20, x19]")],
            "_live_base": [("mov", "w10, #62488"),
                           ("str", "x9, [x8, w10]")]}
    lines = []
    mod.negative_slots(dead, lines)    # must pass: nothing detected
    assert any("REJECTED_AS_EXPECTED" in l for l in lines)
    for sym, ins in live.items():        # each live twin must leak
        try:
            mod.negative_slots({sym: ins}, [])
        except AssertionError as _e:
            assert "already contains instrument slots" in str(_e), \
                "unexpected rejection message: %s" % _e
            pass
        else:
            raise AssertionError("live twin %s did not leak: negative "
                                 "would be vacuous" % sym)


# --- 46 extension (58622 split-defect-ruling.md): the split form's
#     function-level has_base boolean has the same root cause; split
#     consumers must bind the materializing register (w/x alias) with
#     liveness, and folded accesses are reachability-constrained too ---

def test_split_materializer_must_be_the_access_base():
    # mov w9 materializes 0xF000 but the access base is x8: was a false
    # positive (58622 frozen-snapshot probe, form 1). 520 = 8*0x41
    ins = [("mov", "w9, #61440"), ("str", "x10, [x8, #520]")]
    assert mod.slot_offsets(ins) == set()


def test_split_same_base_positive_control():
    ins = [("mov", "w8, #61440"), ("str", "x10, [x8, #520]")]
    assert mod.slot_offsets(ins) == {0x41}


def test_split_w_x_alias_base_positive_control():
    ins = [("mov", "x8, #61440"), ("ldr", "x10, [x8, #520]")]
    assert mod.slot_offsets(ins) == {0x41}


def test_split_consumer_after_ret_is_dead():
    ins = [("mov", "w8, #61440"), ("ret", ""),
           ("str", "x10, [x8, #520]")]
    assert mod.slot_offsets(ins) == set()


def test_split_consumer_after_b_is_dead():
    ins = [("mov", "w8, #61440"), ("b", "0xfffffff007500000"),
           ("str", "x10, [x8, #520]")]
    assert mod.slot_offsets(ins) == set()


def test_split_base_rewrite_kills_materialization():
    # 58622 added form 4: x8 rewritten after materialization
    ins = [("mov", "w8, #61440"), ("mov", "x8, #0"),
           ("str", "x10, [x8, #520]")]
    assert mod.slot_offsets(ins) == set()


def test_split_caller_saved_base_clobbered_by_bl():
    ins = [("mov", "w8, #61440"), ("bl", "0xfffffff007500000"),
           ("str", "x10, [x8, #520]")]
    assert mod.slot_offsets(ins) == set()


def test_split_callee_saved_base_survives_bl():
    ins = [("mov", "x19, #61440"), ("bl", "0xfffffff007500000"),
           ("str", "x10, [x19, #520]")]
    assert mod.slot_offsets(ins) == {0x41}


def test_split_lsl_materialization_positive_control():
    ins = [("mov", "w8, #15, lsl #12"), ("str", "x10, [x8, #520]")]
    assert mod.slot_offsets(ins) == {0x41}


def test_split_movz_materialization_positive_control():
    ins = [("movz", "w8, #61440"), ("str", "x10, [x8, #520]")]
    assert mod.slot_offsets(ins) == {0x41}


def test_folded_full_offset_positive_control():
    # true folded immediate needs no materialization (58622 control).
    # folded slot 0x41: 0xF000 + 8*0x41 = 61960
    ins = [("str", "x10, [x8, #61960]")]
    assert mod.slot_offsets(ins) == {0x41}


def test_folded_consumer_after_ret_is_dead():
    # folded form is reachability-constrained too (ruling section 1)
    ins = [("ret", ""), ("str", "x10, [x8, #61960]")]
    assert mod.slot_offsets(ins) == set()


def test_folded_consumer_after_b_is_dead():
    ins = [("b", "0xfffffff007500000"), ("str", "x10, [x8, #61960]")]
    assert mod.slot_offsets(ins) == set()


def test_and_bitmask_is_not_base_materialization():
    # S_IFMT mask shape: and #0xf000 never builds the marker base
    ins = [("and", "w8, w8, #0xf000"), ("str", "x10, [x8, #520]")]
    assert mod.slot_offsets(ins) == set()


def test_split_dead_shape_rejected_at_image_level():
    # image-level dual anchors for the split form: dead shapes must not
    # leak into negative_slots; their live twins must leak.
    # split offset 520 = 8*0x41; use CAND_ONLY slot 0x4D -> offset 616
    dead = {"_sp_dead_b": [("mov", "w8, #61440"),
                           ("b", "0xfffffff007500000"),
                           ("str", "x10, [x8, #616]")],
            "_sp_dead_base": [("mov", "w8, #61440"),
                              ("mov", "x8, #0"),
                              ("str", "x10, [x8, #616]")],
            "_sp_wrong_base": [("mov", "w9, #61440"),
                               ("str", "x10, [x8, #616]")]}
    live = {"_sp_live": [("mov", "w8, #61440"),
                         ("str", "x10, [x8, #616]")]}
    lines = []
    mod.negative_slots(dead, lines)
    assert any("REJECTED_AS_EXPECTED" in l for l in lines)
    for sym, ins in live.items():
        try:
            mod.negative_slots({sym: ins}, [])
        except AssertionError as _e:
            assert "already contains instrument slots" in str(_e), \
                "unexpected rejection message: %s" % _e
            pass
        else:
            raise AssertionError("live split twin did not leak")


# --- 47 (P2): semicolon inputs sha-pinned + identity header 12 lines ---

def test_semicolon_patches_sha_pinned_to_real_bytes():
    import hashlib
    for path, sha in ((mod.GICV1_PATCH, mod.GICV1_PATCH_SHA),
                      (mod.SGI_PATCH, mod.SGI_PATCH_SHA)):
        data = (ROOT / path).read_bytes()
        assert hashlib.sha256(data).hexdigest() == sha


def test_semicolon_residue_rejects_patch_content_drift(tmp_path, monkeypatch):
    # copy the real patches, flip one byte of gic-v1, point WORKTREE at
    # the copy: the sha assertion must fire before any residue scan
    import shutil
    for rel in (mod.GICV1_PATCH, mod.SGI_PATCH, mod.ORDER33):
        dst = tmp_path / rel
        dst.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy(ROOT / rel, dst)
    p = tmp_path / mod.GICV1_PATCH
    data = bytearray(p.read_bytes())
    data[len(data) // 2] ^= 0x01
    p.write_bytes(bytes(data))
    monkeypatch.setattr(mod, "WORKTREE", tmp_path)
    try:
        mod.semicolon_residue([])
    except AssertionError as _e:
        assert "patch sha drift" in str(_e), \
            "unexpected rejection message: %s" % _e
        return
    raise AssertionError("drifted gic-v1 patch passed semicolon_residue")


def test_semicolon_residue_green_on_real_patches():
    lines = []
    mod.semicolon_residue(lines)
    assert len([l for l in lines if l.startswith("POSITIVE")]) == 3


def test_identity_header_has_fourteen_lines_with_baseline_macho():
    shas = {k: ("%064x" % i) for i, k in enumerate(
        ("gate", "macho", "cand", "base", "exp29", "exp28", "exp27",
         "order42", "order43", "gicv1", "sgi", "order33", "order35",
         "basemacho"))}
    lines = mod.identity_lines(shas["gate"], shas["macho"], shas["cand"],
                               shas["base"],
                               {"exp29": shas["exp29"], "exp28": shas["exp28"],
                                "exp27": shas["exp27"]},
                               {"order42": shas["order42"],
                                "order43": shas["order43"]},
                               base_macho_sha=shas["basemacho"],
                               patch_shas={"gicv1": shas["gicv1"],
                                           "sgi": shas["sgi"],
                                           "order33": shas["order33"],
                                           "order35": shas["order35"]})
    assert len(lines) == 14
    joined = "\n".join(lines)
    for v in shas.values():
        assert v in joined
    assert any("order42 patch sha256=" + shas["order42"] in l
               for l in lines)
    assert any("order43 patch sha256=" + shas["order43"] in l
               for l in lines)


# --- 48 (P1): unique temp names, concurrent writers never swap identity ---

def test_atomic_write_concurrent_writers_keep_identity(tmp_path):
    # controlled interleave: A creates its tmp and pauses; B runs to
    # completion; A resumes. With the fixed .tmp name A either crashed
    # (FileNotFoundError) or silently published B's bytes. With unique
    # tmp names each writer publishes exactly its own text.
    import threading
    out = tmp_path / "report.txt"
    a_created = threading.Event()
    let_a_go = threading.Event()
    results = {}
    main_thread = threading.current_thread()
    orig_mkstemp = mod.tempfile.mkstemp

    def mkstemp_pause(*args, **kw):
        fd, name = orig_mkstemp(*args, **kw)
        # pause ONLY writer A; B (main thread) must run to completion
        # while A holds its tmp — pausing both would deadlock
        if threading.current_thread() is not main_thread:
            a_created.set()
            assert let_a_go.wait(timeout=10)
        return fd, name

    def write_a():
        try:
            mod.atomic_write_text(out, "A content")
            results["a"] = "ok"
        except Exception as e:            # explicit failure is allowed
            results["a"] = repr(e)

    mod.tempfile.mkstemp = mkstemp_pause
    ta = threading.Thread(target=write_a)
    ta.start()
    assert a_created.wait(timeout=10)
    mod.atomic_write_text(out, "B content")
    assert out.read_text() == "B content"
    let_a_go.set()
    ta.join(timeout=10)
    mod.tempfile.mkstemp = orig_mkstemp
    assert not ta.is_alive()
    if results.get("a") == "ok":
        assert out.read_text() == "A content", "identity swap: A succeeded " \
            "but the final file is not A's content"
    else:
        assert out.read_text() == "B content"


def test_atomic_write_failure_cleans_only_own_tmp(tmp_path, monkeypatch):
    # a foreign file named like the OLD fixed tmp must survive our
    # failure cleanup untouched
    out = tmp_path / "report.txt"
    foreign = tmp_path / "report.txt.tmp"
    foreign.write_text("someone else's file")

    def boom(src, dst):
        raise OSError("rename refused")

    monkeypatch.setattr(__import__("os"), "replace", boom)
    try:
        mod.atomic_write_text(out, "text")
    except OSError:
        pass
    else:
        raise AssertionError("rename failure did not propagate")
    assert foreign.read_text() == "someone else's file"
    assert not out.exists()
    leftovers = [p.name for p in tmp_path.iterdir()
                 if p.name not in ("report.txt.tmp",)]
    assert leftovers == [], "own tmp not cleaned: %r" % leftovers


# ---------------------------------------------------------------------------
# Reachability family, plain streams (58622 corrected v3-v4 ruling): the
# materialization point itself must not sit after an unconditional b/ret
# with no way back — same prefix rule the folded branch already has.
# RED first: census showed {0x77}/{0x41} fail-open on these three.
# ---------------------------------------------------------------------------

def test_regidx_materializer_after_b_is_dead():
    ins = [("b", "0xfffffff007500000"), ("mov", "w10, #62392"),
           ("str", "x9, [x8, w10]")]
    assert mod.slot_offsets(ins) == set()


def test_split_materializer_after_b_is_dead():
    ins = [("b", "0xfffffff007500000"), ("mov", "w8, #61440"),
           ("str", "x10, [x8, #520]")]
    assert mod.slot_offsets(ins) == set()


def test_split_materializer_after_ret_is_dead():
    ins = [("ret", ""), ("mov", "w8, #61440"),
           ("str", "x10, [x8, #520]")]
    assert mod.slot_offsets(ins) == set()


# ---------------------------------------------------------------------------
# Rich streams (addresses present): real multi-block functions keep
# tail-block evidence. Measured root cause (2026-12-11 dry-run rc1):
# _rtclock_intr materializes x19 at insn 25, the 0x4D/0xC3 consumers sit
# in tail blocks AFTER the main-flow ret, entered by forward cbz edges;
# the linear scan broke at the first b.hs and killed live evidence, and
# a naive prefix b/ret rescan would kill the tail-block 0x69/0x6A
# materializations the same way. Address-aware CFG reachability plus
# path-local liveness is the fix; plain-stream contract locks above
# stay byte-identical.
# ---------------------------------------------------------------------------

def _rich_seq(start, insns):
    return [(start + 4 * i, op, args) for i, (op, args) in enumerate(insns)]


def test_rich_split_tail_block_consumer_fires():
    # cbz jumps over a main-path x19 rewrite into the tail consumer;
    # along the cbz edge x19 is still the materialized marker base
    start = TEXT_BASE
    ins = _rich_seq(start, [
        ("add", "x19, x8, #15, lsl #12"),      # 0: split materialize
        ("cbz", "x9, 0x%x" % (start + 5 * 4)),  # 1: -> tail
        ("mov", "x19, #0"),                     # 2: other-path rewrite
        ("ldr", "x10, [x19, #616]"),            # 3: dead via rewrite
        ("ret", ""),                            # 4
        ("ldr", "x10, [x19, #616]"),            # 5: tail consumer 0x4D
        ("ret", ""),                            # 6
    ])
    assert mod.slot_offsets(ins) == {0x4D}


def test_rich_split_dead_tail_stays_empty():
    # dual anchor: same tail consumer with NO incoming edge is dead
    start = TEXT_BASE
    ins = _rich_seq(start, [
        ("add", "x19, x8, #15, lsl #12"),
        ("mov", "x19, #0"),
        ("ldr", "x10, [x19, #616]"),
        ("ret", ""),
        ("ldr", "x10, [x19, #616]"),
        ("ret", ""),
    ])
    assert mod.slot_offsets(ins) == set()


def test_rich_regidx_tail_materialization_fires():
    # measured 0x69 shape: materialization itself lives in a tail block
    # after the main-flow ret, entered by a forward cbz
    start = TEXT_BASE
    ins = _rich_seq(start, [
        ("cbz", "x9, 0x%x" % (start + 3 * 4)),
        ("nop", ""),
        ("ret", ""),
        ("mov", "w11, #62280"),
        ("str", "x10, [x9, x11]"),
        ("ret", ""),
    ])
    assert mod.slot_offsets(ins) == {0x69}


def test_rich_regidx_dead_tail_materialization_empty():
    start = TEXT_BASE
    ins = _rich_seq(start, [
        ("nop", ""),
        ("ret", ""),
        ("mov", "w11, #62280"),
        ("str", "x10, [x9, x11]"),
        ("ret", ""),
    ])
    assert mod.slot_offsets(ins) == set()


def test_rich_folded_tail_block_fires():
    start = TEXT_BASE
    ins = _rich_seq(start, [
        ("cbz", "x8, 0x%x" % (start + 3 * 4)),
        ("nop", ""),
        ("ret", ""),
        ("str", "x0, [x8, #61960]"),
        ("ret", ""),
    ])
    assert mod.slot_offsets(ins) == {0x41}


def test_rich_conditional_b_is_not_a_barrier():
    # objdump prints b.cond as op "b" with args ".hs 0x...": both edges
    # exist; the fallthrough consumer stays reachable
    start = TEXT_BASE
    ins = _rich_seq(start, [
        ("mov", "w8, #61440"),
        ("b", ".hs\t0x%x" % (start + 4 * 4)),
        ("str", "x10, [x8, #520]"),
        ("ret", ""),
        ("nop", ""),
        ("ret", ""),
    ])
    assert mod.slot_offsets(ins) == {0x41}


def test_rich_unconditional_b_kills_fallthrough():
    start = TEXT_BASE
    ins = _rich_seq(start, [
        ("mov", "w8, #61440"),
        ("b", "0x%x" % (start + 4 * 4)),
        ("str", "x10, [x8, #520]"),
        ("ret", ""),
        ("nop", ""),
        ("ret", ""),
    ])
    assert mod.slot_offsets(ins) == set()


def test_rich_rewrite_on_every_path_kills():
    # dual-anchor twin of the tail test: the rewrite sits BEFORE the
    # branch, so every path to either consumer sees the dead binding
    start = TEXT_BASE
    ins = _rich_seq(start, [
        ("add", "x19, x8, #15, lsl #12"),
        ("mov", "x19, #0"),
        ("cbz", "x9, 0x%x" % (start + 4 * 4)),
        ("ldr", "x10, [x19, #616]"),
        ("ldr", "x10, [x19, #616]"),
        ("ret", ""),
    ])
    assert mod.slot_offsets(ins) == set()


# ---------------------------------------------------------------------------
# 16:15 five-defect batch (58622 v5 ruling anchor-and-hostscoped-ruling.md,
# RED first; every must-be-empty case carries a legal green twin)
# ---------------------------------------------------------------------------

def test_plain_split_x30_base_clobbered_by_bl():
    # bl writes lr (x30): a split base materialized in x30 never
    # survives the call (x19-x28 are the callee-saved range)
    ins = [("mov", "w30, #61440"), ("bl", "0x2000"),
           ("str", "x0, [x30, #520]")]
    assert mod.slot_offsets(ins) == set()


def test_rich_split_x30_base_clobbered_by_bl():
    ins = _rich_seq(TEXT_BASE, [
        ("mov", "w30, #61440"), ("bl", "0x2000"),
        ("str", "x0, [x30, #520]")])
    assert mod.slot_offsets(ins) == set()


def test_rich_split_x28_base_survives_bl():
    # green control: x28 IS callee-saved, same shape must fire
    ins = _rich_seq(TEXT_BASE, [
        ("mov", "w28, #61440"), ("bl", "0x2000"),
        ("str", "x0, [x28, #520]")])
    assert mod.slot_offsets(ins) == {0x41}


def test_rich_regidx_x30_index_clobbered_by_bl():
    ins = _rich_seq(TEXT_BASE, [
        ("mov", "w30, #62392"), ("bl", "0x2000"),
        ("str", "x9, [x20, w30]")])
    assert mod.slot_offsets(ins) == set()


def test_plain_regidx_sp_base_clobbered_by_bl():
    # sp is not callee-saved either; the old base_n=None path must
    # not crash and must not excuse the clobber
    ins = [("mov", "w19, #62392"), ("bl", "0x2000"),
           ("str", "x9, [sp, w19]")]
    assert mod.slot_offsets(ins) == set()


def test_plain_movk_preserves_nonzero_high_bits_not_marker():
    # mov #65536 then movk #61440 (no lsl) = 0x1F000, NOT 61440:
    # movk keeps the bits it does not overwrite
    ins = [("mov", "w8, #65536"), ("movk", "w8, #61440"),
           ("str", "x0, [x8, #520]")]
    assert mod.slot_offsets(ins) == set()


def test_rich_movk_preserves_nonzero_high_bits_not_marker():
    ins = _rich_seq(TEXT_BASE, [
        ("mov", "w8, #65536"), ("movk", "w8, #61440"),
        ("str", "x0, [x8, #520]")])
    assert mod.slot_offsets(ins) == set()


def test_plain_movk_lsl16_high_half_not_marker():
    # mov #1; movk #15,lsl#16 = 0xF0001, not a marker value (the
    # imm16 of a real movk is 16-bit; 61440 with lsl#16 is not
    # encodable and never appears in objdump output)
    ins = [("mov", "w8, #1"), ("movk", "w8, #15, lsl #16"),
           ("str", "x0, [x8, #520]")]
    assert mod.slot_offsets(ins) == set()


def test_plain_movk_zero_high_keep_is_legal_marker():
    # legal green twin (58622 false-red lock): mov #61440 then
    # movk #0,lsl#16 keeps the value exactly 61440
    ins = [("mov", "w8, #61440"), ("movk", "w8, #0, lsl #16"),
           ("str", "x0, [x8, #520]")]
    assert mod.slot_offsets(ins) == {0x41}


def test_rich_movk_zero_high_keep_is_legal_marker():
    ins = _rich_seq(TEXT_BASE, [
        ("mov", "w8, #61440"), ("movk", "w8, #0, lsl #16"),
        ("str", "x0, [x8, #520]")])
    assert mod.slot_offsets(ins) == {0x41}


def test_plain_movk_low_overwrite_into_marker_is_legal():
    # green anchor: mov #1; movk #61440 (no lsl) overwrites the low
    # half exactly -> value IS 61440 (58622 probe arithmetic corrected:
    # 0xF0000001 needs lsl #16, the no-lsl form is legal)
    ins = [("mov", "w8, #1"), ("movk", "w8, #61440"),
           ("str", "x0, [x8, #520]")]
    assert mod.slot_offsets(ins) == {0x41}


def test_plain_add_accumulate_without_lsl_not_materialization():
    # add x8,x8,#61440 with unknown x8 is an accumulation, not a
    # materialization (the lsl#12 boundary form below stays legal)
    ins = [("add", "x8, x8, #61440"), ("str", "x0, [x8, #520]")]
    assert mod.slot_offsets(ins) == set()


def test_rich_add_accumulate_without_lsl_not_materialization():
    ins = _rich_seq(TEXT_BASE, [
        ("add", "x8, x8, #61440"), ("str", "x0, [x8, #520]")])
    assert mod.slot_offsets(ins) == set()


def test_plain_add_lsl12_unknown_source_stays_legal():
    # registered boundary (ruling §3.2): add #15,lsl#12 allows an
    # unprovable source — consumer base identity + real-host
    # uniqueness carry the evidence (measured _rtclock_intr idx 25)
    ins = [("add", "x8, x8, #15, lsl #12"), ("str", "x0, [x8, #520]")]
    assert mod.slot_offsets(ins) == {0x41}


def test_plain_split_consumers_continue_after_first():
    # one live base, three consumers: 520/528/616 must ALL fire
    # (rich already does; plain broke after the first)
    ins = [("mov", "w8, #61440"), ("str", "x0, [x8, #520]"),
           ("str", "x0, [x8, #528]"), ("ldr", "x1, [x8, #616]")]
    assert mod.slot_offsets(ins) == {0x41, 0x42, 0x4D}


def test_plain_split_rewrite_after_first_consumer_kills_rest():
    # dual anchor: the first consumer fires, then the base rewrite
    # kills every later consumer on the same base
    ins = [("mov", "w8, #61440"), ("str", "x0, [x8, #520]"),
           ("mov", "x8, #0"), ("str", "x0, [x8, #528]")]
    assert mod.slot_offsets(ins) == {0x41}


def test_plain_strb_source_is_not_a_write():
    # strb reads its source register; it must not kill the live
    # materialization (no_write table missed the str variants)
    ins = [("mov", "w8, #61440"), ("strb", "w8, [x20]"),
           ("str", "x0, [x8, #520]")]
    assert mod.slot_offsets(ins) == {0x41}


def test_rich_strh_source_is_not_a_write():
    ins = _rich_seq(TEXT_BASE, [
        ("mov", "w8, #61440"), ("strh", "w8, [x20]"),
        ("str", "x0, [x8, #520]")])
    assert mod.slot_offsets(ins) == {0x41}


def test_rich_regidx_strb_between_mat_and_consumer_fires():
    ins = _rich_seq(TEXT_BASE, [
        ("mov", "w10, #62392"), ("strb", "w10, [x20]"),
        ("str", "x9, [x8, w10]")])
    assert mod.slot_offsets(ins) == {0x77}


def test_rich_ldrsw_variant_consumer_binds_and_fires():
    # load variants are loads: ldrsw consumes the index and binds
    # the base exactly like ldr (real hosts carry ldrb x9 sites)
    ins = _rich_seq(TEXT_BASE, [
        ("mov", "w10, #62392"), ("ldrsw", "x9, [x8, w10]")])
    assert mod.slot_offsets(ins) == {0x77}


def test_plain_ldrb_variant_load_dest_consumes_first():
    # ldrb w10,[x8,w10] consumes the OLD index before writing w10
    ins = [("mov", "w10, #62392"), ("ldrb", "w10, [x8, w10]")]
    assert mod.slot_offsets(ins) == {0x77}


def _pool_tail_case(tail_byte_b=0xAA, tail_byte_c=0xAA,
                    inside_byte_b=0x11, inside_byte_c=0x11):
    # 3-byte pool interval [target, hi): hi = next parsed run start.
    # target = start + 4*(n_body-1) + 4*pool_words = start + 32;
    # nb_start = start + 4*n_body + 4*pool_words + next_gap
    #          = start + 36 + next_gap.
    # next_gap = -1 puts nb_start at target+3, so the word read at
    # target covers 4 bytes but only bytes 0..2 lie INSIDE the
    # interval; byte 3 (the tail byte) belongs to the next object.
    word_b = (tail_byte_b << 24) | (inside_byte_b << 16) | 0x1111
    word_c = (tail_byte_c << 24) | (inside_byte_c << 16) | 0x1111
    return _trailing_pool_case(pool_words=1, next_gap=-1,
                               pool_word_b=word_b, pool_word_c=word_c,
                               tail_word_b=word_b, tail_word_c=word_c)


def test_raw_diff_trailing_pool_3byte_tail_outside_byte_ignored():
    # 58622 b1 finding: identical 3-byte pools rejected because the
    # out-of-interval 4th byte participated in the whole-word compare
    classes = _pool_tail_case(tail_byte_b=0xAA, tail_byte_c=0xBB)
    assert classes and all(c[1] == "b1" for c in classes)


def test_raw_diff_trailing_pool_3byte_tail_inside_byte_still_fails():
    # dual anchor: a byte INSIDE the 3-byte interval differs -> the
    # fail-closed content proof must still reject
    try:
        _pool_tail_case(inside_byte_b=0x11, inside_byte_c=0x22)
    except AssertionError as e:
        assert "pool content differs" in str(e)
    else:
        raise AssertionError("in-interval pool byte diff passed b1")


def test_slot_evidence_baseline_low_slot_absence_now_passes():
    # ruling case one (anchor-and-hostscoped-ruling.md §2): baseline
    # baseline identity is carried by BASELINE_DISASM_SHA256 (byte-exact
    # pin), NOT by presence; exp42 re-anchor: the measured baseline has
    # no false-positive low-slot hosts at all, and their absence keeps
    # passing (the both-sides host evidence lives at the designated
    # hosts, which the helper carries)
    cand, base = _evidence_funcs()
    base.pop("_dkioctl", None)
    base.pop("_dtrace_decode_arm", None)
    mod.slot_evidence_check(cand, base)


def test_negative_slots_low_slot_exemption_retired():
    # ruling §2 condition 2: under the CFG model exp29/28/27 fire
    # ZERO low slots (measured); the SLOT_FALSE_POSITIVE_HOSTS
    # exemption is retired explicitly — all 35 slots image-wide
    neg = {"_dkioctl": _folded(0xBC)}
    try:
        mod.negative_slots(neg, [])
    except AssertionError as e:
        assert "already contains instrument slots" in str(e)
    else:
        raise AssertionError("low slot at former exemption host passed")


def test_rich_load_dest_kills_after_consuming_old_base():
    # 17415 v5 regression 1: ldr x19,[x19,#520] consumes the OLD base
    # (fires 0x41) then writes x19 — the later consumer must be dead
    ins = _rich_seq(TEXT_BASE, [
        ("mov", "x19, #61440"), ("ldr", "x19, [x19, #520]"),
        ("str", "x0, [x19, #528]")])
    assert mod.slot_offsets(ins) == {0x41}


def test_rich_unbound_idx_across_bl_caller_base_must_not_bind():
    # 17415 v5 regression 2 (test :2233 semantics, rich side): the
    # base named AFTER the call is caller-saved x8 — the pre-call
    # binding never existed, evidence must be empty
    ins = _rich_seq(TEXT_BASE, [
        ("mov", "x19, #61960"), ("bl", "0x2000"),
        ("str", "x0, [x8, x19]")])
    assert mod.slot_offsets(ins) == set()


def test_rich_unbound_idx_across_bl_callee_base_still_fires():
    # green control (landed BL_BEFORE_BINDING lock): callee-saved
    # base x20 named after the call binds and fires
    ins = _rich_seq(TEXT_BASE, [
        ("mov", "w19, #62392"), ("bl", "0x2000"),
        ("str", "x9, [x20, w19]")])
    assert mod.slot_offsets(ins) == {0x77}


def test_rich_base_rewrite_before_first_bind_kills():
    # 17415 v5 regression 3 (PRECONSUMER_BASE_REWRITE, rich side):
    # a write to the eventual base register between materialization
    # and the binding access kills the evidence, same as plain
    ins = _rich_seq(TEXT_BASE, [
        ("mov", "x19, #61960"), ("mov", "x8, #0"),
        ("str", "x0, [x8, x19]")])
    assert mod.slot_offsets(ins) == set()


def test_rich_base_write_then_rematerialize_before_bind_fires():
    # green twin: the base is rewritten but then holds a fresh value
    # from a load before the binding access — the write-then-load
    # sequence is the measured postcall new-base legal shape
    ins = _rich_seq(TEXT_BASE, [
        ("mov", "x19, #61960"), ("mov", "x8, #0"),
        ("ldr", "x8, [x20]"), ("str", "x0, [x8, x19]")])
    assert mod.slot_offsets(ins) == {0x41}


def test_parse_functions_accepts_legacy_bare_symbol_format(tmp_path):
    # exp28/27 real format: bare `_symbol:` headers, `addr:\tbytes\t`
    # with no space after the colon; both parsers returned 0 functions
    # and every negative check passed vacuously (17415 finding)
    p = tmp_path / "legacy.disasm"
    p.write_text(
        "/path/mach.development.t7001.unstripped:\n"
        "Contents of (__TEXT_EXEC,__text) section\n"
        "_mach_gss_init_sec_context:\n"
        "fffffff0070f4000:\tff c3 01 d1\tsub\tsp, sp, #112\n"
        "fffffff0070f4004:\tfc 6f 01 a9\tstp\tx28, x27, [sp, #16]\n"
        "_next_fn:\n"
        "fffffff0070f4100:\tc0 03 5f d6\tret\n")
    plain = mod.parse_functions(p)
    rich = mod.parse_rich(p)
    assert plain.get("_mach_gss_init_sec_context") == [
        ("sub", "sp, sp, #112"), ("stp", "x28, x27, [sp, #16]")]
    assert plain.get("_next_fn") == [("ret", "")]
    assert rich["_mach_gss_init_sec_context"][0] == (
        0xfffffff0070f4000, "sub", "sp, sp, #112")
    assert rich["_next_fn"] == [(0xfffffff0070f4100, "ret", "")]


def test_parse_functions_still_accepts_new_annotated_format(tmp_path):
    # green control: the current `addr <sym>:` + `addr: bytes \t` format
    p = tmp_path / "new.disasm"
    p.write_text(
        "fffffff0070f4000 <_mach_gss_init_sec_context>:\n"
        "fffffff0070f4000: ff c3 01 d1 \tsub\tsp, sp, #112\n"
        "fffffff0070f4004: c0 03 5f d6 \tret\n")
    plain = mod.parse_functions(p)
    assert plain["_mach_gss_init_sec_context"] == [
        ("sub", "sp, sp, #112"), ("ret", "")]
    rich = mod.parse_rich(p)
    assert rich["_mach_gss_init_sec_context"][1] == (
        0xfffffff0070f4004, "ret", "")


def test_parse_functions_real_modern_dialect_double_space(tmp_path):
    # P0-A (58622 negative-mirror-and-v6v7-ruling §3): the REAL modern
    # dialect pads the byte column with TWO spaces before the tab
    # ("ff 03 01 d1  \tsub\t..."); the greedy `(?:[0-9a-f]{2} ?)+\t`
    # regex matched only the legacy dialect and parsed every modern
    # function to ZERO instructions (vacuous pass, new form)
    p = tmp_path / "modern.disasm"
    p.write_text(
        "fffffff0072403ac <_timer_intr>:\n"
        "fffffff0072403ac: ff 03 01 d1  \tsub\tsp, sp, #64\n"
        "fffffff0072403b0: f6 57 01 a9  \tstp\tx22, x21, [sp, #16]\n")
    plain = mod.parse_functions(p)
    rich = mod.parse_rich(p)
    assert plain["_timer_intr"] == [
        ("sub", "sp, sp, #64"), ("stp", "x22, x21, [sp, #16]")]
    assert rich["_timer_intr"][0] == (
        0xfffffff0072403ac, "sub", "sp, sp, #64")


def test_parse_functions_zero_instructions_fails_closed(tmp_path):
    # P0-A companion: headers present but every instruction line
    # unmatched must FAIL, not pass with empty function bodies
    p = tmp_path / "headers-only.disasm"
    p.write_text(
        "fffffff0072403ac <_timer_intr>:\n"
        "fffffff0072403ac: zz zz zz zz  \tsub\tsp, sp, #64\n")
    for parser in (mod.parse_functions, mod.parse_rich):
        try:
            parser(p)
        except AssertionError as e:
            assert "zero instructions" in str(e)
        else:
            raise AssertionError("zero-instruction parse passed: %r"
                                 % parser.__name__)


def test_rich_post_call_load_establishes_new_base_regidx():
    # P0-B minrepro A (ruling §3): bl; ldr x8,[x20]; mov w10,#62392;
    # str [x8,w10] — the post-call LOAD write is a NEW base fact and
    # must bind; regression-2 only forbids reusing a pre-call binding
    # or first-binding a caller-saved base with no post-call write
    ins = _rich_seq(TEXT_BASE, [
        ("bl", "0x2000"), ("ldr", "x8, [x20]"),
        ("mov", "w10, #62392"), ("str", "x9, [x8, w10]")])
    assert mod.slot_offsets(ins) == {0x77}


def test_rich_post_call_load_establishes_new_base_split():
    # same shape, split family: the marker materializer is callee-saved
    # x19 (survives bl), the consumer base x8 comes from a post-call
    # load — real _rtclock_intr shape, 9 slots depend on it
    ins = _rich_seq(TEXT_BASE, [
        ("mov", "x19, #61440"), ("bl", "0x2000"),
        ("ldr", "x8, [x20]"), ("add", "x19, x8, #15, lsl #12"),
        ("str", "x0, [x19, #520]")])
    assert mod.slot_offsets(ins) == {0x41}


def test_rich_post_call_no_write_caller_base_still_rejected():
    # red control (regression-2 lock, rich side): without a post-call
    # write to x8 the first bind must stay rejected
    ins = _rich_seq(TEXT_BASE, [
        ("mov", "w19, #62392"), ("bl", "0x2000"),
        ("str", "x9, [x8, w19]")])
    assert mod.slot_offsets(ins) == set()


def test_plain_regidx_zero_scale_extended_index_fires():
    # zero-scale ruling §2: sxtw/uxtw/sxtx/uxtx with no shift or #0
    # (and lsl #0) address with the index UNCHANGED — same evidence
    # as the bare register form; both models must recognize it
    for suffix in ("uxtw", "sxtw", "uxtx", "sxtx",
                   "uxtw #0", "lsl #0"):
        ins = [("mov", "w10, #62392"),
               ("str", "x9, [x8, w10, %s]" % suffix)]
        assert mod.slot_offsets(ins) == {0x77}, suffix


def test_rich_regidx_zero_scale_extended_index_fires():
    for suffix in ("uxtw", "sxtw", "uxtx", "sxtx",
                   "uxtw #0", "lsl #0"):
        ins = _rich_seq(TEXT_BASE, [
            ("mov", "w10, #62392"),
            ("str", "x9, [x8, w10, %s]" % suffix)])
        assert mod.slot_offsets(ins) == {0x77}, suffix


def test_regidx_shifted_extended_index_stays_empty_both_models():
    # red control: shift #1-#4 changes the addressed byte offset —
    # never evidence, both models
    for suffix in ("lsl #3", "sxtx #3", "uxtw #2", "lsl #1"):
        ins = [("mov", "w10, #62392"),
               ("str", "x9, [x8, w10, %s]" % suffix)]
        assert mod.slot_offsets(ins) == set(), suffix
        rich = _rich_seq(TEXT_BASE, ins)
        assert mod.slot_offsets(rich) == set(), suffix


def test_zero_scale_utf8_decodestr_real_shape_stays_empty():
    # real-corpus false-positive lock (zero-scale ruling §2): the ONLY
    # real zero-scale + marker-materialization intersection is
    # _utf8_decodestr — ldrb w8,[x19,w8,uxtw] @0x365ba0 consumes a
    # char-table index (sub w8,w9,#32), while mov w8,#61480 (0x5) sits
    # in a tail block @0x365e9c whose backedge passes mov w8,#47 and
    # sub w8,w9,#32 BEFORE the consumer — the idx fact is dead on every
    # path. Must stay empty after zero-scale support lands.
    # Faithful excerpt of the pinned candidate disasm (real addresses).
    ins = [
        (0xfffffff007365b44, "orr", "w8, w9, #0xfffff000"),
        (0xfffffff007365b48, "and", "w9, w8, #0xffff"),
        (0xfffffff007365b4c, "cmp", "w9, w22"),
        (0xfffffff007365b50, "mov", "w8, #47"),
        (0xfffffff007365b54, "csel", "w8, w8, w9, eq"),
        (0xfffffff007365b58, "and", "w0, w8, #0xffff"),
        (0xfffffff007365b5c, "add", "x1, sp, #12"),
        (0xfffffff007365b60, "add", "x2, sp, #16"),
        (0xfffffff007365b64, "bl", "0xfffffff0073662ec <_push>"),
        (0xfffffff007365b68, "mov", "x0, x28"),
        (0xfffffff007365b9c, "sub", "w8, w9, #32"),
        (0xfffffff007365ba0, "ldrb", "w8, [x19, w8, uxtw]"),
        (0xfffffff007365ba4, "orr", "w10, w8, #0xfffff000"),
        (0xfffffff007365ba8, "cmp", "w8, w9"),
        (0xfffffff007365bac, "csel", "w8, w9, w10, eq"),
        (0xfffffff007365bb0, "b",
         "0xfffffff007365b48 <_utf8_decodestr+0x7c>"),
        (0xfffffff007365e9c, "mov", "w8, #61480"),
        (0xfffffff007365ea0, "b",
         "0xfffffff007365b48 <_utf8_decodestr+0x7c>"),
    ]
    assert mod.slot_offsets(ins) == set()
    # plain twin: same stream without addresses, linear semantics —
    # the tail materializer is after an unconditional b, dead
    assert mod.slot_offsets([(op, args) for _, op, args in ins]) == set()


def test_negative_assertion_anchor_rejects_unrelated_sentinel(monkeypatch):
    # sentinel red-green (ruling §3.6): an unrelated AssertionError
    # raised inside the guarded call must PROPAGATE, never count as
    # the expected rejection
    def boom(*a, **k):
        raise AssertionError("unrelated sentinel failure")
    monkeypatch.setattr(mod, "slot_evidence_check", boom)
    try:
        test_slot_evidence_contract_slot_missing_in_baseline_fails()
    except AssertionError as e:
        assert "unrelated sentinel" in str(e)
    else:
        raise AssertionError("bare except swallowed an unrelated failure")


# ---------------------------------------------------------------------------
# 15. final-batch closure (58622 v9-ruling sections 2/5 + empty-symbols
#     adjudication 2026-12-11 17:39): plain write-then-load twins, plain
#     residual caller-base rejection (bl BEFORE materialization), the
#     three-layer parse hard gate (funcs + insns + empty-symbol set) and
#     explicit fired==pinned registration for both negative checks.
# ---------------------------------------------------------------------------

def test_plain_base_write_then_load_rebinds_regidx():
    # v9-ruling minrepro A (plain twin of the rich lock at
    # test_rich_base_write_then_rematerialize_before_bind_fires):
    # mov x8,#0 marks the base rewritten, but ldr x8,[x20] references
    # neither idx nor base in its ADDRESS — no old value is consumed,
    # the load is a visible-write rebuild under the unified contract
    # and the bind must fire (rich {0x41}, plain was [] — asymmetric)
    ins = [("mov", "x19, #61960"), ("mov", "x8, #0"),
           ("ldr", "x8, [x20]"), ("str", "x0, [x8, x19]")]
    assert mod.slot_offsets(ins) == {0x41}


def test_plain_base_load_without_prior_write_rebinds():
    # minrepro B: same shape without the constant pre-write; the
    # post-materialization load alone establishes the base
    ins = [("mov", "x19, #61960"), ("ldr", "x8, [x20]"),
           ("str", "x0, [x8, x19]")]
    assert mod.slot_offsets(ins) == {0x41}


def test_plain_base_reload_before_materialization_stays_green():
    # minrepro C (green control, already symmetric): the load precedes
    # the materializer — no pre mark exists at bind time
    ins = [("ldr", "x8, [x20]"), ("mov", "x19, #61960"),
           ("str", "x0, [x8, x19]")]
    assert mod.slot_offsets(ins) == {0x41}


def test_plain_post_call_load_new_base_regidx():
    # minrepro D (green control, plain twin of the P0-B rich lock):
    # bl; ldr x8,[x20]; mov w10,#62392; str [x8,w10] — the post-call
    # load write is a NEW base fact, bind fires
    ins = [("bl", "0xfffffff007500000"), ("ldr", "x8, [x20]"),
           ("mov", "w10, #62392"), ("str", "x9, [x8, w10]")]
    assert mod.slot_offsets(ins) == {0x77}


def test_plain_residual_caller_base_pre_materialization_bl_rejected():
    # v9-ruling section 5 item 2 (reg2 family, plain side): the call
    # sits BEFORE the materializer, x8 is caller-saved and never
    # written after the call — the base is callee-clobbered residue,
    # first bind must reject (rich [] via the :3164 lock, plain was
    # {0x77} — the consumer loop only saw calls AFTER materialization)
    ins = [("bl", "0xfffffff007500000"), ("mov", "w10, #62392"),
           ("str", "x9, [x8, w10]")]
    assert mod.slot_offsets(ins) == set()


def test_plain_residual_base_callee_twin_still_fires():
    # green twin: same pre-materialization call but callee-saved base
    # x20 survives — bind fires
    ins = [("bl", "0xfffffff007500000"), ("mov", "w10, #62392"),
           ("str", "x9, [x20, w10]")]
    assert mod.slot_offsets(ins) == {0x77}


def test_plain_residual_base_post_call_write_twin_fires():
    # green twin: pre-materialization call, then a visible write to
    # x8 (mov) AFTER the call — unified contract allows the bind
    ins = [("bl", "0xfffffff007500000"), ("mov", "x8, #0"),
           ("mov", "w10, #62392"), ("str", "x9, [x8, w10]")]
    assert mod.slot_offsets(ins) == {0x77}


def test_plain_base_write_after_materialization_kills_both_models():
    # 18778 boundary observation adjudication 2026-12-11 18:28 (plain
    # twin of test_rich_base_rewrite_before_first_bind_kills, explicit
    # both-model lock): bl; mov index; mov base; access — the base
    # write sits AFTER the last call (post_write True, the residual
    # clause never participates) but BETWEEN materialization and the
    # first bind: PRECONSUMER_BASE_REWRITE kills the evidence. The
    # order sensitivity belongs to the pre-mark rule, not to the
    # unified post-call contract; measured [] on both models.
    ins = [("bl", "0xfffffff007500000"), ("mov", "w10, #62392"),
           ("mov", "x8, #0"), ("str", "x9, [x8, w10]")]
    assert mod.slot_offsets(ins) == set()
    assert mod.slot_offsets(_rich_seq(TEXT_BASE, ins)) == set()


def test_plain_base_write_before_materialization_twin_fires():
    # green twin (same facts, base write BEFORE the materializer): no
    # pre mark exists at bind time and the write is post-call — both
    # models fire; contrast with the kill lock above pins the rule as
    # position-of-write relative to MATERIALIZATION, not a new
    # "write must precede materialization" semantic clause
    ins = [("bl", "0xfffffff007500000"), ("mov", "x8, #0"),
           ("mov", "w10, #62392"), ("str", "x9, [x8, w10]")]
    assert mod.slot_offsets(ins) == {0x77}
    assert mod.slot_offsets(_rich_seq(TEXT_BASE, ins)) == {0x77}


def test_plain_pre_mark_callee_saved_base_twin_fires():
    # control: index materialized after the call, NO write to the base
    # between materialization and bind — callee-saved x20 binds at any
    # time under the unified contract, both models fire; the kill lock
    # above is about a base WRITE in the window, not about the order
    # of call and materialization
    ins = [("bl", "0xfffffff007500000"), ("mov", "w19, #62392"),
           ("str", "x9, [x20, w19]")]
    assert mod.slot_offsets(ins) == {0x77}
    assert mod.slot_offsets(_rich_seq(TEXT_BASE, ins)) == {0x77}


# --- shifted-prefix prior feeding movk (17415 boundary observation,
#     adjudicated 2026-12-11 18:51): plain's movk prior back-scan only
#     parsed the bare-immediate form, so a shifted mov/movz prior left
#     the value unprovable and the slot silently vanished in plain
#     while rich fired. Both-model locks below. ---

def test_plain_shifted_mov_prior_plus_movk_high_zero_twin_fires():
    # mov #15,lsl#12 -> 0xF000; movk #0,lsl#16 zeroes the HIGH half and
    # keeps 0xF000: final 61440, base bind at #520 -> slot 0x41 both
    ins = [("mov", "w8, #15, lsl #12"), ("movk", "w8, #0, lsl #16"),
           ("str", "x0, [x8, #520]")]
    assert mod.slot_offsets(ins) == {0x41}
    assert mod.slot_offsets(_rich_seq(TEXT_BASE, ins)) == {0x41}


def test_plain_shifted_movz_zero_prior_plus_movk_twin_fires():
    # movz #0,lsl#16 -> prior 0; movk #61440 sets the low half:
    # final 61440 -> slot 0x41 both
    ins = [("movz", "w8, #0, lsl #16"), ("movk", "w8, #61440"),
           ("str", "x0, [x8, #520]")]
    assert mod.slot_offsets(ins) == {0x41}
    assert mod.slot_offsets(_rich_seq(TEXT_BASE, ins)) == {0x41}


def test_movk_low_write_destroys_shifted_low_half_both_models():
    # 17415 verbatim construction A: mov #15,lsl#12 then movk #0
    # WITHOUT lsl overwrites the low 16 bits — 0xF000 lives entirely
    # there, true final value 0, address 520 is NOT a marker slot.
    # Empty is the correct verdict in both models (control red).
    ins = [("mov", "w8, #15, lsl #12"), ("movk", "w8, #0"),
           ("str", "x0, [x8, #520]")]
    assert mod.slot_offsets(ins) == set()
    assert mod.slot_offsets(_rich_seq(TEXT_BASE, ins)) == set()


def test_movk_after_high_bit_prior_stays_out_of_window_both_models():
    # 17415 verbatim construction C: movz #1,lsl#16 | movk #61440 ->
    # 0x1F000 = 126976, outside the marker window; empty both models.
    ins = [("movz", "w8, #1, lsl #16"), ("movk", "w8, #61440"),
           ("str", "x0, [x8, #520]")]
    assert mod.slot_offsets(ins) == set()
    assert mod.slot_offsets(_rich_seq(TEXT_BASE, ins)) == set()


# --- pair second-destination and base writeback kills (17415
#     coverage-critic observation, adjudicated 2026-12-11 19:05):
#     ldp's SECOND destination overwrote the live base but was never
#     killed; post-index ", #imm" and pre-index "]!" writeback rewrote
#     the base on BOTH load and store forms with no kill in either
#     model. Red anchors below, legal green twins last. ---

def test_ldp_second_destination_kills_split_base_both_models():
    ins = [("mov", "x19, #61440"), ("ldp", "x20, x19, [x20]"),
           ("str", "x0, [x19, #616]")]
    assert mod.slot_offsets(ins) == set()
    assert mod.slot_offsets(_rich_seq(TEXT_BASE, ins)) == set()

def test_ldr_post_index_writeback_kills_split_base_both_models():
    ins = [("mov", "x19, #61440"), ("ldr", "x0, [x19], #16"),
           ("str", "x0, [x19, #616]")]
    assert mod.slot_offsets(ins) == set()
    assert mod.slot_offsets(_rich_seq(TEXT_BASE, ins)) == set()

def test_stp_post_index_writeback_kills_split_base_both_models():
    ins = [("mov", "x19, #61440"), ("stp", "x0, x1, [x19], #16"),
           ("str", "x0, [x19, #616]")]
    assert mod.slot_offsets(ins) == set()
    assert mod.slot_offsets(_rich_seq(TEXT_BASE, ins)) == set()

def test_ldr_pre_index_writeback_kills_split_base_both_models():
    ins = [("mov", "x19, #61440"), ("ldr", "x0, [x19, #16]!"),
           ("str", "x0, [x19, #616]")]
    assert mod.slot_offsets(ins) == set()
    assert mod.slot_offsets(_rich_seq(TEXT_BASE, ins)) == set()

def test_str_pre_index_writeback_kills_split_base_both_models():
    ins = [("mov", "x19, #61440"), ("str", "x0, [x19, #16]!"),
           ("str", "x0, [x19, #616]")]
    assert mod.slot_offsets(ins) == set()
    assert mod.slot_offsets(_rich_seq(TEXT_BASE, ins)) == set()

def test_ldr_post_index_writeback_kills_regidx_binding_both_models():
    ins = [("mov", "w11, #62056"), ("ldr", "x0, [x9], #16"),
           ("str", "x10, [x9, x11]")]
    assert mod.slot_offsets(ins) == set()
    assert mod.slot_offsets(_rich_seq(TEXT_BASE, ins)) == set()

def test_stp_post_index_writeback_kills_regidx_binding_both_models():
    ins = [("mov", "w11, #62056"), ("stp", "x0, x1, [x9], #16"),
           ("str", "x10, [x9, x11]")]
    assert mod.slot_offsets(ins) == set()
    assert mod.slot_offsets(_rich_seq(TEXT_BASE, ins)) == set()

def test_ldr_pre_index_writeback_kills_regidx_binding_both_models():
    ins = [("mov", "w11, #62056"), ("ldr", "x0, [x9, #16]!"),
           ("str", "x10, [x9, x11]")]
    assert mod.slot_offsets(ins) == set()
    assert mod.slot_offsets(_rich_seq(TEXT_BASE, ins)) == set()

def test_str_pre_index_writeback_kills_regidx_binding_both_models():
    ins = [("mov", "w11, #62056"), ("str", "x0, [x9, #16]!"),
           ("str", "x10, [x9, x11]")]
    assert mod.slot_offsets(ins) == set()
    assert mod.slot_offsets(_rich_seq(TEXT_BASE, ins)) == set()

def test_ldp_second_dest_prior_leaves_movk_unprovable_both_models():
    # loaded second destination has unknown value: movk prior must not
    # reach back past it to the stale materialization
    ins = [("mov", "w8, #61440"), ("ldp", "x20, x8, [x20]"),
           ("movk", "w8, #0, lsl #16"), ("str", "x0, [x8, #520]")]
    assert mod.slot_offsets(ins) == set()
    assert mod.slot_offsets(_rich_seq(TEXT_BASE, ins)) == set()

def test_pair_without_base_dest_keeps_split_base_both_models():
    # legal green twin: neither pair destination is the base register
    ins = [("mov", "x19, #61440"), ("ldp", "x20, x21, [x19]"),
           ("str", "x0, [x19, #616]")]
    assert mod.slot_offsets(ins) == {0x4D}
    assert mod.slot_offsets(_rich_seq(TEXT_BASE, ins)) == {0x4D}

def test_regidx_offset_form_load_keeps_binding_both_models():
    # legal green twin: plain offset-form load never writes the base
    ins = [("mov", "w11, #62056"), ("ldr", "x0, [x9, #16]"),
           ("str", "x10, [x9, x11]")]
    assert mod.slot_offsets(ins) == {0x4D}
    assert mod.slot_offsets(_rich_seq(TEXT_BASE, ins)) == {0x4D}


# --- consume-then-write ordering contract (17415 adjudication 2026-12-11:
#     the memory access READS its addressing registers while the old
#     facts are still live, THEN the pair destinations and any writeback
#     base write land atomically, THEN later consumers see the cleared
#     facts; fixing only the later access is not the contract). Streams
#     below mirror the independent sixteen-row acceptance table
#     (fix-acceptance.json sha256 13c7a34bb16a0db25f432182afa8269aecfe
#     453169f9d8995b5457c50744fbb0); rich addresses 0x1000 + 4*i as in
#     that table, so the cbz/b targets resolve identically. E5 locks the
#     documented model boundary (acceptance table schema 2, per-model
#     expectations): rich reaches the ldp on the cbz forward edge; the
#     plain linear model has no addresses and kills consumers after an
#     unconditional b, exactly as the landed b-death locks above pin. ---

_ACC_BASE = 0x1000

def test_e1_first_dest_base_consumed_before_write_fires_both_models():
    # address formed from x12 while it still holds the full offset;
    # ldp overwrites x12 only AFTER the read -> evidence stands
    ins = [("mov", "w12, #62056"), ("ldp", "x12, x9, [x12, x8]"),
           ("str", "w0, [x20]")]
    assert mod.slot_offsets(ins) == {0x4D}
    assert mod.slot_offsets(_rich_seq(_ACC_BASE, ins)) == {0x4D}

def test_e2_first_dest_base_consumed_movz_fires_both_models():
    ins = [("movz", "w12, #62056"), ("ldp", "x12, x9, [x12, x8]"),
           ("str", "w0, [x20]")]
    assert mod.slot_offsets(ins) == {0x4D}
    assert mod.slot_offsets(_rich_seq(_ACC_BASE, ins)) == {0x4D}

def test_e3_first_dest_base_consumed_movk_fires_both_models():
    ins = [("mov", "w12, #0"), ("movk", "w12, #62056"),
           ("ldp", "x12, x9, [x12, x8]"), ("str", "w0, [x20]")]
    assert mod.slot_offsets(ins) == {0x4D}
    assert mod.slot_offsets(_rich_seq(_ACC_BASE, ins)) == {0x4D}

def test_e4_first_dest_split_base_consumed_before_write_fires_both_models():
    # split base x12 (61440) folded with 616; the ldp read consumes the
    # old base, the destination write clears the fact for later access
    ins = [("add", "x12, x20, #15, lsl #12"),
           ("ldp", "x12, x9, [x12, #616]"), ("str", "w0, [x20, #8]")]
    assert mod.slot_offsets(ins) == {0x4D}
    assert mod.slot_offsets(_rich_seq(_ACC_BASE, ins)) == {0x4D}

def test_e6_consumer_unreachable_after_b_stays_empty_both_models():
    # ldp at 0x1008 has no inbound edge (b jumps to 0x100c = ret)
    ins = [("mov", "w12, #62056"), ("b", "0x100c"),
           ("ldp", "x12, x9, [x12, x8]"), ("ret", "")]
    assert mod.slot_offsets(ins) == set()
    assert mod.slot_offsets(_rich_seq(_ACC_BASE, ins)) == set()

def test_e7_call_clobbered_base_stays_empty_both_models():
    # bl clobbers caller-saved x12; never rebuilt before the access
    ins = [("mov", "w12, #62056"), ("bl", "0x1234"),
           ("ldp", "x12, x9, [x12, x8]"), ("str", "w0, [x20]")]
    assert mod.slot_offsets(ins) == set()
    assert mod.slot_offsets(_rich_seq(_ACC_BASE, ins)) == set()

def test_e8_write_then_rebuild_then_use_fires_both_models():
    # ldp clears x12, a fresh mov rebuilds the full offset before the
    # register-index access -> new fact, new evidence
    ins = [("mov", "w12, #62056"), ("ldp", "x12, x9, [x20]"),
           ("mov", "w12, #62056"), ("str", "w0, [x20, w12]")]
    assert mod.slot_offsets(ins) == {0x4D}
    assert mod.slot_offsets(_rich_seq(_ACC_BASE, ins)) == {0x4D}

def test_f1_second_dest_index_read_before_write_fires_both_models():
    # x12 read as the index while the old fact is live; the second
    # destination write lands only after the read
    ins = [("mov", "w12, #62056"), ("ldp", "x8, x12, [x20, x12]"),
           ("str", "w0, [x20]")]
    assert mod.slot_offsets(ins) == {0x4D}
    assert mod.slot_offsets(_rich_seq(_ACC_BASE, ins)) == {0x4D}

def test_f2_second_dest_written_then_indexed_stays_empty_both_models():
    ins = [("mov", "w12, #62056"), ("ldp", "x8, x12, [x20]"),
           ("str", "w0, [x20, x12]")]
    assert mod.slot_offsets(ins) == set()
    assert mod.slot_offsets(_rich_seq(_ACC_BASE, ins)) == set()

def test_f3_second_dest_write_plus_writeback_then_index_empty_both_models():
    # atomic landing: second destination AND post-index base writeback
    # both clear before the later register-index access
    ins = [("mov", "w12, #62056"), ("ldp", "x8, x12, [x20], #16"),
           ("str", "w0, [x20, x12]")]
    assert mod.slot_offsets(ins) == set()
    assert mod.slot_offsets(_rich_seq(_ACC_BASE, ins)) == set()

def test_f4_second_dest_index_read_movk_fires_both_models():
    ins = [("mov", "w12, #0"), ("movk", "w12, #62056"),
           ("ldp", "x8, x12, [x20, x12]"), ("str", "w0, [x20]")]
    assert mod.slot_offsets(ins) == {0x4D}
    assert mod.slot_offsets(_rich_seq(_ACC_BASE, ins)) == {0x4D}

def test_w1_pair_postindex_base_then_index_stays_empty_both_models():
    ins = [("mov", "w10, #62056"), ("ldp", "x8, x9, [x10], #16"),
           ("str", "w0, [x20, w10]")]
    assert mod.slot_offsets(ins) == set()
    assert mod.slot_offsets(_rich_seq(_ACC_BASE, ins)) == set()

def test_w2_store_pair_preindex_base_then_index_stays_empty_both_models():
    ins = [("mov", "w10, #62056"), ("stp", "x1, x2, [x10, #16]!"),
           ("str", "w0, [x20, w10]")]
    assert mod.slot_offsets(ins) == set()
    assert mod.slot_offsets(_rich_seq(_ACC_BASE, ins)) == set()

def test_w3_pair_no_writeback_keeps_index_both_models():
    # legal green twin of W1: no writeback anywhere on the base
    ins = [("mov", "w10, #62056"), ("ldp", "x8, x9, [x10]"),
           ("str", "w0, [x20, w10]")]
    assert mod.slot_offsets(ins) == {0x4D}
    assert mod.slot_offsets(_rich_seq(_ACC_BASE, ins)) == {0x4D}

def test_w4_pair_postindex_no_consumer_stays_empty_both_models():
    ins = [("mov", "w10, #62056"), ("ldp", "x8, x9, [x10], #16"),
           ("ret", "")]
    assert mod.slot_offsets(ins) == set()
    assert mod.slot_offsets(_rich_seq(_ACC_BASE, ins)) == set()


# --- E5 model-boundary lock (adjudicated rich-only green) and the
#     index-overwrite family (defect j + atomicity second wave, same
#     batch as the pair/writeback kills above: ldp joining the load
#     family, second-destination writes and the narrowed rebuild rule
#     must land together or either half alone flips a recorded miss
#     into a new false fire). ---

def test_e5_cbz_edge_consumer_rich_green_plain_b_death_both_pinned():
    # rich reaches the ldp on the cbz forward edge with the fact alive;
    # the plain linear model has no addresses and kills consumers after
    # an unconditional b — the documented boundary pinned by
    # test_regidx_consumer_after_unconditional_b_is_dead and
    # test_split_consumer_after_b_is_dead. Both sides asserted: a lock
    # that only asserts the rich green does not lock the boundary.
    ins = [("mov", "w12, #62056"), ("cbz", "x0, 0x100c"),
           ("b", "0x1014"), ("ldp", "x12, x9, [x12, x8]"),
           ("str", "w0, [x20]"), ("ret", "")]
    assert mod.slot_offsets(ins) == set()
    assert mod.slot_offsets(_rich_seq(_ACC_BASE, ins)) == {0x4D}

def test_e5_without_unconditional_b_fires_both_models():
    # control twin: remove the b and the plain consumer is reachable;
    # the ldp consumes x12 as its base before overwriting it
    ins = [("mov", "w12, #62056"), ("cbz", "x0, 0x100c"),
           ("ldp", "x12, x9, [x12, x8]"), ("str", "w0, [x20]")]
    assert mod.slot_offsets(ins) == {0x4D}
    assert mod.slot_offsets(_rich_seq(_ACC_BASE, ins)) == {0x4D}

def test_index_ldr_overwrite_kills_index_both_models():
    # defect j: ldr x8,[x20] overwrites the INDEX materializer with an
    # unknown loaded value; the rebuild rule belongs to bound BASES
    # only — an overwritten index is dead, never rebuilt
    ins = [("mov", "w8, #62392"), ("ldr", "x8, [x20]"),
           ("str", "x0, [x20, x8]")]
    assert mod.slot_offsets(ins) == set()
    assert mod.slot_offsets(_rich_seq(TEXT_BASE, ins)) == set()

def test_index_ldp_first_overwrite_kills_index_both_models():
    # atomicity twin of defect j: ldp FIRST destination overwrites the
    # index materializer; must stay empty with ldp in the load family
    ins = [("mov", "w8, #62392"), ("ldp", "x8, x9, [x20]"),
           ("str", "x0, [x20, x8]")]
    assert mod.slot_offsets(ins) == set()
    assert mod.slot_offsets(_rich_seq(TEXT_BASE, ins)) == set()

def test_index_ldp_second_overwrite_kills_index_both_models():
    # defect c index face: ldp SECOND destination overwrites the index
    ins = [("mov", "w9, #62392"), ("ldp", "x8, x9, [x20]"),
           ("str", "x0, [x20, x9]")]
    assert mod.slot_offsets(ins) == set()
    assert mod.slot_offsets(_rich_seq(TEXT_BASE, ins)) == set()

def test_index_mov_overwrite_control_stays_empty_both_models():
    # legal control: a non-load write of a different constant kills the
    # index fact in both models (no rebuild semantics involved)
    ins = [("mov", "w8, #62392"), ("mov", "w8, #0"),
           ("str", "x0, [x20, x8]")]
    assert mod.slot_offsets(ins) == set()
    assert mod.slot_offsets(_rich_seq(TEXT_BASE, ins)) == set()

def test_base_load_rebuild_twin_survives_both_models():
    # green twin that MUST survive the narrowed rebuild rule (regidx
    # form; the split form never rebuilds): x19 is the bound BASE of
    # the final access, ldr x8,[x20] writes the OTHER register — the
    # base binding stays live and 61960-61440=520 -> slot 0x41 fires
    ins = [("mov", "x19, #61960"), ("ldr", "x8, [x20]"),
           ("str", "x0, [x8, x19]")]
    assert mod.slot_offsets(ins) == {0x41}
    assert mod.slot_offsets(_rich_seq(TEXT_BASE, ins)) == {0x41}


# --- section-26 wave (58622 kill-lock design + 17415 movk backscan):
#     non-window-address kills the split/pair-destination rewrites missed
#     on the split face and on a bound base written by a pair SECOND
#     destination; window-address ldp forms fire legitimately under
#     consume-then-write (expectations re-derived, frozen-generation
#     double-empty was two defects cancelling). ---

def test_kill_split_first_dest_nonwindow_addr_both_empty():
    # ldp first destination overwrites the split materializer through a
    # NON-window base [x21]: the split access never consumed the old
    # value, the rewrite kills the fact — no firing
    ins = [("mov", "x19, #61440"), ("ldp", "x19, x20, [x21]"),
           ("str", "x0, [x19, #616]")]
    assert mod.slot_offsets(ins) == set()
    assert mod.slot_offsets(_rich_seq(TEXT_BASE, ins)) == set()

def test_kill_regidx_base_pair_second_dest_both_empty():
    # ldp SECOND destination overwrites the bound BASE x20 through a
    # non-window base [x21]: binding dead, index fact must not fire
    ins = [("mov", "w12, #62392"), ("ldp", "x8, x20, [x21]"),
           ("str", "x0, [x20, x12]")]
    assert mod.slot_offsets(ins) == set()
    assert mod.slot_offsets(_rich_seq(TEXT_BASE, ins)) == set()

def test_window_addr_ldp_second_dest_index_fires_both_models():
    # re-derived expectation (58622 section 26 item 2): the ldp ADDRESS
    # itself reads the window index x8 — consume-then-write, firing
    # {0x77} is the correct behavior, not a stale-index false fire
    ins = [("mov", "w8, #62392"), ("ldp", "x12, x9, [x12, x8]"),
           ("str", "w0, [x20]")]
    assert mod.slot_offsets(ins) == {0x77}
    assert mod.slot_offsets(_rich_seq(TEXT_BASE, ins)) == {0x77}

def test_window_addr_ldp_first_dest_split_base_fires_both_models():
    # re-derived expectation: ldp address is a window split access on
    # the materialized base itself — consume-then-write fires {0x4d}
    ins = [("mov", "x19, #61440"), ("ldp", "x19, x20, [x19, #616]"),
           ("str", "w0, [x20]")]
    assert mod.slot_offsets(ins) == {0x4D}
    assert mod.slot_offsets(_rich_seq(TEXT_BASE, ins)) == {0x4D}

def test_window_addr_ldp_second_dest_same_index_fires_both_models():
    # re-derived expectation: ldp address reads the window index x12
    # that its own second destination then overwrites — fires {0x77}
    ins = [("mov", "w12, #62392"), ("ldp", "x8, x12, [x20, x12]"),
           ("str", "w0, [x20]")]
    assert mod.slot_offsets(ins) == {0x77}
    assert mod.slot_offsets(_rich_seq(TEXT_BASE, ins)) == {0x77}

def test_movk_backscan_stops_at_pair_writeback_both_empty():
    # 17415: the movk history scan skipped past the ldp whose post-index
    # writeback rewrote w10 to an UNKNOWN base+imm, reaching the stale
    # mov #0 prior and synthesizing a provable 62056 — plain false fire
    # while the rich val-fact model was correctly empty
    ins = [("mov", "w10, #0"), ("ldp", "x8, x9, [x10], #16"),
           ("movk", "w10, #62056"), ("str", "w0, [x20, w10]")]
    assert mod.slot_offsets(ins) == set()
    assert mod.slot_offsets(_rich_seq(TEXT_BASE, ins)) == set()

def test_movk_backscan_stops_at_stp_preindex_both_empty():
    # pre-index twin: stp writeback rewrites w10 before its own access;
    # the movk prior is equally unprovable
    ins = [("mov", "w10, #0"), ("stp", "x0, x1, [x10, #16]!"),
           ("movk", "w10, #62056"), ("str", "w0, [x20, w10]")]
    assert mod.slot_offsets(ins) == set()
    assert mod.slot_offsets(_rich_seq(TEXT_BASE, ins)) == set()


def test_parse_pins_match_adjudicated_counts():
    # three-layer pins, adjudicated 2026-12-11 (58622 v9 + empty-symbols
    # adoption): function counts use the reconciled 26872 for exp28/27
    # (storage-audit's 26873 counted the file-path pseudo-symbol);
    # empty-symbol lists measured on the sha-pinned real disasm files
    # (empty-symbols.json sha 25d60f42..., independently recomputed)
    # candidate re-anchored from census-exp43.json parse_pins (the
    # measurement of record): orders 42/43 grow four instrumented hosts
    # net +37 instructions, 1668188 -> 1668225, funcs unchanged 27655
    assert mod.PARSE_PINS["candidate"] == (
        27655, 1668225, ("_ResetHandlerData", "_SleepToken"))
    # exp43 pins the BASELINE counts too (the mother's exp42 candidate
    # pin 27655/1668188; candidate side re-anchored from
    # census-exp43.json parse_pins, the measurement of record): main()
    # runs the three-layer gate on both sides
    assert mod.PARSE_PINS["baseline"] == (
        27655, 1668188, ("_ResetHandlerData", "_SleepToken"))
    assert mod.PARSE_PINS["exp29"] == (
        26862, 1583615, ("_ResetHandlerData", "_SleepToken"))
    legacy_empty = ("_ExceptionVectorsEnd", "_InvalidatePoU_Icache",
                    "_LowResetVectorEnd", "___bzero",
                    "_alternate_debugger_just_return_end", "_bcopy",
                    "_invalidate_icache", "_memcpy", "_memset",
                    "return_to_user")
    assert mod.PARSE_PINS["exp28"] == (26872, 1587605, legacy_empty)
    assert mod.PARSE_PINS["exp27"] == (26872, 1587541, legacy_empty)


def test_check_parse_pins_three_layer_red_green(monkeypatch):
    # mechanism lock: green control + one red per layer. Layer 3 (empty
    # symbol set) catches the "individual function silently emptied"
    # shape that keeps both totals plausible only if another function
    # gains instructions — the set equality rejects it regardless.
    pins = {"t": (3, 3, ("_alias_end",))}
    monkeypatch.setattr(mod, "PARSE_PINS", pins)
    clean = {"_f": [("nop", ""), ("ret", "")], "_g": [("ret", "")],
             "_alias_end": []}
    lines = []
    mod.check_parse_pins("t", clean, lines)
    assert any("parse-pins t" in ln for ln in lines)
    # layer 1: function count drift
    try:
        mod.check_parse_pins("t", dict(clean, _extra=[("nop", "")]), [])
    except AssertionError as e:
        assert "parse count drift" in str(e) and "funcs" in str(e)
    else:
        raise AssertionError("function-count drift passed")
    # layer 2: instruction total drift (same function count)
    try:
        mod.check_parse_pins(
            "t", {"_f": [("nop", "")], "_g": [("ret", "")],
                  "_alias_end": []}, [])
    except AssertionError as e:
        assert "parse count drift" in str(e) and "insns" in str(e)
    else:
        raise AssertionError("instruction-total drift passed")
    # layer 3: a real function silently emptied (totals kept by moving
    # its instruction into another function) — empty-set drift must fire
    try:
        mod.check_parse_pins(
            "t", {"_f": [("nop", ""), ("ret", ""), ("nop", "")],
                  "_g": [], "_alias_end": []}, [])
    except AssertionError as e:
        assert "empty symbol set drift" in str(e)
    else:
        raise AssertionError("silently-emptied function passed")


def test_negative_fired_pinned_constants_registered():
    # fired==pinned discipline made explicit (v6v7-ruling section 4.2):
    # both negative checks pin their fired sets as EMPTY, registered in
    # code rather than implied by a bare absence assertion
    assert mod.NEGATIVE_SLOTS_FIRED_PINNED == frozenset()
    assert mod.NEGATIVE_SITES_PASS_PINNED == frozenset()


def test_comment_annotated_zero_scale_access_fires():
    # comment-anchor boundary (58622 ledger section 14, adopted as
    # hardening): objdump inline comments (" ; =62392") after the
    # operand list must be truncated BEFORE the $-anchored use/off_re
    # match, or annotated accesses silently vanish. Real corpus has
    # zero annotated mem ops (the only comment line is a cmp), so this
    # is behavior-preserving hardening, dual-model.
    ins = [("mov", "w10, #62392"),
           ("str", "x9, [x8, w10, uxtw] ; =62392")]
    assert mod.slot_offsets(ins) == {0x77}
    rich = [(0x1000 + 4 * i, op, args) for i, (op, args) in enumerate(ins)]
    assert mod.slot_offsets(rich) == {0x77}


def test_comment_annotated_shifted_access_stays_empty():
    # red control: a real shift changes the address — the comment must
    # not turn lsl #1 into a zero-scale hit
    ins = [("mov", "w10, #62392"),
           ("str", "x9, [x8, w10, lsl #1] ; =62392")]
    assert mod.slot_offsets(ins) == set()
    rich = [(0x1000 + 4 * i, op, args) for i, (op, args) in enumerate(ins)]
    assert mod.slot_offsets(rich) == set()


def test_comment_annotated_folded_and_split_access_fire():
    # same truncation must apply to the folded immediate form and the
    # split offset form (off_re is $-anchored too), dual-model
    folded = [("ldr", "x10, [x8, #61960] ; marker slot 0x41")]
    split = [("mov", "x8, #61440"),
             ("str", "x10, [x8, #520] ; 8*0x41")]
    for ins in (folded, split):
        assert mod.slot_offsets(ins) == {0x41}
        rich = [(0x1000 + 4 * i, op, args)
                for i, (op, args) in enumerate(ins)]
        assert mod.slot_offsets(rich) == {0x41}


# ---------------------------------------------------------------------------
# 19. exp43 evidence-class pin tables (fresh exp42->exp43 measurement):
#     data-shift / b4x / mov-line / b2 / island are measured EMPTY;
#     raw-scatter stays five rows re-measured at +0xa0 (orders-42/43
#     text growth ahead of _sha1_compress's scattered runs, aligned).
#     Every table is fired==pinned in main(); these locks pin the
#     tables themselves; the inherited proof-mechanism tests below
#     keep exercising the fail-closed machinery on synthetic inputs.
# ---------------------------------------------------------------------------

def test_island_rows_pinned_are_the_empty_measured_set():
    # exp43 measurement of record (gate formal-path fired rows): EMPTY.
    # The mother pair's two _bsd_init island rows are NOT transferable:
    # on exp43 _bsd_init is an INSTRUMENTED host (INSTR_FUNCS exempt
    # set), so its structural delta is measured by the experiment-host
    # path, never the shared-island path. The census unclassified
    # "_bsd_init::structure" item is that exemption showing through
    # the measurement tool (which carries no INSTR_FUNCS). fired==
    # pinned keeps the empty table honest.
    assert mod.ISLAND_ROWS_PINNED == set()


def test_mov_line_rows_pinned_are_the_empty_measured_set():
    # exp42: ZERO mixed-function __LINE__ rows (no data-shift rows exist
    # so no mixed functions exist); fired==pinned keeps the empty table
    # honest — any firing row fails main()
    assert mod.MOV_LINE_ROWS_PINNED == set()


def test_b4x_rows_pinned_are_the_empty_measured_set():
    # exp42: ZERO b4x rows (target runs carry no data-shift/__LINE__
    # rows on this pair); the exp40 fallback machinery is inherited
    # verbatim as fail-closed proof code, fired==pinned empty
    assert mod.B4X_ROWS_PINNED == set()


def test_data_shift_pins_match_the_measured_zero_census():
    # exp43 (census-exp43.json segment_delta): all 15 segment vmaddrs
    # measured ZERO-shift; the ONLY segment delta is __LINKEDIT
    # filesize +8 bytes (5259376 -> 5259384, symbol/string table
    # growth), vmaddr/vmsize/fileoff unchanged — no data-shift rows.
    # The +0x4000 machinery constants are inherited verbatim, the
    # census pins are the EMPTY table (count 0, empty histograms,
    # sha256 of the empty JSON table)
    assert mod.DATA_SHIFT == 0x4000
    assert mod.PROOF_WINDOW == 16
    assert mod.SHIFTED_SEGS == ("__LAST", "__KLD", "__DATA", "__BOOTDATA")
    assert mod.DATA_ROWS_COUNT_PINNED == 0
    assert mod.DATA_ROWS_DIGEST_PINNED == (
        "4f53cda18c2baa0c0354bb5f9a3ecbe5ed12ab4d8e11ba873c2f11161202b945")
    # independent recompute: the pinned digest IS sha256 of "[]"
    import json as _json
    assert hashlib.sha256(
        _json.dumps([], separators=(",", ":")).encode()).hexdigest() == \
        mod.DATA_ROWS_DIGEST_PINNED
    assert mod.DATA_KIND_HIST_PINNED == {}
    assert mod.DATA_SEG_HIST_PINNED == {}
    assert sum(mod.DATA_KIND_HIST_PINNED.values()) == 0
    assert sum(mod.DATA_SEG_HIST_PINNED.values()) == 0


# --- data_row_proof mechanism: synthetic two-macho environment ------------

DATA_SEG_B = 0xFFFFFFF007800000     # __DATA baseline vmaddr
DATA_SEG_C = DATA_SEG_B + 0x4000    # candidate rides the +0x4000 shift


def _data_segs(extra=None):
    # (name, vmaddr, vmsize, fileoff, filesize) tuples, macho_segmap shape
    sb = [("__DATA", DATA_SEG_B, 0x10000, 0x1000, 0x8000)]
    sc = [("__DATA", DATA_SEG_C, 0x10000, 0x1000, 0x8000)]
    if extra:
        sb.append(extra[0])
        sc.append(extra[1])
    return sb, sc


def _data_env(ref_b, ref_c, words_b, words_c, segs=None):
    # one adrp+add pair whose combined referent is ref_b / ref_c; the
    # streams are NOT raw-identical when the adrp page re-encodes
    sb_addr = 0xFFFFFFF007300000
    sc_addr = sb_addr            # same caller address: only referent moves
    page_b = ref_b & ~0xFFF
    page_c = ref_c & ~0xFFF
    lo_b, lo_c = ref_b - page_b, ref_c - page_c
    rb = _raw_stream(sb_addr, [
        ("adrp", "x8, 0x%x" % page_b, _adrp_word(sb_addr, page_b)),
        ("add", "x8, x8, #%d" % lo_b,
         0x91000000 | (lo_b << 10) | (8 << 5) | 8),
        ("ret", "", 0xD65F03C0)])
    rc = _raw_stream(sc_addr, [
        ("adrp", "x8, 0x%x" % page_c, _adrp_word(sc_addr, page_c)),
        ("add", "x8, x8, #%d" % lo_c,
         0x91000000 | (lo_c << 10) | (8 << 5) | 8),
        ("ret", "", 0xD65F03C0)])
    tab_b = {"_victim": _rich_from_raw(rb)}
    tab_c = {"_victim": _rich_from_raw(rc)}
    ib, ic = mod.Image(tab_b), mod.Image(tab_c)
    mb, mc = [], []
    mod.normalize_rich(_rich_from_raw(rb), ib, mb)
    mod.normalize_rich(_rich_from_raw(rc), ic, mc)
    if segs is None:
        segs = _data_segs()
    segs_b, segs_c = segs

    def mkread(base, words):
        tab = {base + 4 * i: w.to_bytes(4, "little")
               for i, w in enumerate(words)}
        return lambda a: tab.get(a)
    read_b = mkread(ref_b, words_b)
    read_c = mkread(ref_c, words_c)
    return rb, rc, mb[0], mc[0], ib, ic, read_b, read_c, segs_b, segs_c


def test_data_row_proof_accepts_segrel_content_equal():
    ref_b = DATA_SEG_B + 0x100
    ref_c = DATA_SEG_C + 0x100
    words = [0x11223344, 0x55667788, 0x99AABBCC, 0xDDEEFF00]
    env = _data_env(ref_b, ref_c, words, words)
    ev = mod.data_row_proof(*env)
    assert ev == (hex(ref_b), hex(ref_c), "segrel", "__DATA")


def test_data_row_proof_accepts_bss_tail():
    # both referents beyond filesize in the same named segment: bss
    ref_b = DATA_SEG_B + 0x9000     # filesize 0x8000
    ref_c = DATA_SEG_C + 0x9000
    env = _data_env(ref_b, ref_c, [], [])
    ev = mod.data_row_proof(*env)
    assert ev == (hex(ref_b), hex(ref_c), "bss", "__DATA")


def test_data_row_proof_accepts_sym_self_relocation():
    # stored 8-byte LE kernel VA: low word differs by +0x4000, high
    # word equal, combined 64-bit target stays in the SAME segment
    ref_b = DATA_SEG_B + 0x100
    ref_c = DATA_SEG_C + 0x100
    va_b = DATA_SEG_B + 0x2000
    va_c = DATA_SEG_C + 0x2000
    wb = [va_b & 0xFFFFFFFF, va_b >> 32, 0, 0]
    wc = [va_c & 0xFFFFFFFF, va_c >> 32, 0, 0]
    env = _data_env(ref_b, ref_c, wb, wc)
    ev = mod.data_row_proof(*env)
    assert ev == (hex(ref_b), hex(ref_c), "sym", "__DATA")


def test_data_row_proof_rejects_wrong_delta():
    ref_b = DATA_SEG_B + 0x100
    ref_c = ref_b + 0x1000          # not the +0x4000 segment shift
    segs = ([("__DATA", DATA_SEG_B, 0x10000, 0x1000, 0x8000)],
            [("__DATA", DATA_SEG_C, 0x10000, 0x1000, 0x8000)])
    env = _data_env(ref_b, ref_c, [0] * 4, [0] * 4, segs=segs)
    assert mod.data_row_proof(*env) is None


def test_data_row_proof_rejects_unshifted_segment_base():
    # referent delta +0x4000 but the candidate segment did NOT move:
    # segment-base equality is mandatory (a same-offset drift inside
    # a stationary segment is a real content change)
    ref_b = DATA_SEG_B + 0x100
    ref_c = ref_b + 0x4000
    segs = ([("__DATA", DATA_SEG_B, 0x10000, 0x1000, 0x8000)],
            [("__DATA", DATA_SEG_B, 0x10000, 0x1000, 0x8000)])
    env = _data_env(ref_b, ref_c, [0] * 4, [0] * 4, segs=segs)
    assert mod.data_row_proof(*env) is None


def test_data_row_proof_rejects_changed_content():
    ref_b = DATA_SEG_B + 0x100
    ref_c = DATA_SEG_C + 0x100
    wb = [0x11223344, 0x55667788, 0, 0]
    wc = [0x11223345, 0x55667788, 0, 0]   # low word +1, high 0: not a VA
    env = _data_env(ref_b, ref_c, wb, wc)
    assert mod.data_row_proof(*env) is None


def test_data_row_proof_rejects_missing_reader():
    ref_b = DATA_SEG_B + 0x100
    ref_c = DATA_SEG_C + 0x100
    env = list(_data_env(ref_b, ref_c, [0] * 4, [0] * 4))
    env[6] = None                    # read_b missing: fail-closed
    assert mod.data_row_proof(*env) is None


def test_data_row_proof_rejects_code_run_referent():
    # a referent inside ANY parsed code run is never data, even when
    # the arithmetic matches the segment shift
    ref_b = 0xFFFFFFF007400000
    ref_c = ref_b + 0x4000
    env = list(_data_env(ref_b, ref_c, [0] * 4, [0] * 4))
    rb, rc, i_b, i_c, ib, ic, read_b, read_c, segs_b, segs_c = env
    run_b = [(ref_b + 4 * k, "nop", "") for k in range(8)]
    run_c = [(ref_c + 4 * k, "nop", "") for k in range(8)]
    ib = mod.Image({"_victim": _rich_from_raw(rb), "_code": run_b})
    ic = mod.Image({"_victim": _rich_from_raw(rc), "_code": run_c})
    segs_b = [("__DATA", ref_b - 0x1000, 0x10000, 0, 0x8000)]
    segs_c = [("__DATA", ref_c - 0x1000, 0x10000, 0, 0x8000)]
    assert mod.data_row_proof(rb, rc, i_b, i_c, ib, ic,
                              read_b, read_c, segs_b, segs_c) is None


def test_data_referent_ok_address_level_dual_anchor():
    # island data_ok hook: same rules at address level, True/False
    # dual anchor over the same synthetic segment maps
    segs_b, segs_c = _data_segs()
    ab = DATA_SEG_B + 0x100
    ac = DATA_SEG_C + 0x100
    words = [0x11223344] * 4

    def mkread(base):
        tab = {base + 4 * i: w.to_bytes(4, "little")
               for i, w in enumerate(words)}
        return lambda a: tab.get(a)
    ib = mod.Image({"_x": [(0xFFFFFFF007300000, "nop", "")]})
    ic = mod.Image({"_x": [(0xFFFFFFF007300000, "nop", "")]})
    assert mod.data_referent_ok(ab, ac, ib, ic,
                                mkread(ab), mkread(ac),
                                segs_b, segs_c) is True
    assert mod.data_referent_ok(ab, ab + 0x1000, ib, ic,
                                mkread(ab), mkread(ab + 0x1000),
                                segs_b, segs_c) is False


def test_mov_row_proof_dual_anchor(monkeypatch):
    # exp43 mechanism anchor: an experiment-file host bound to
    # bsd/kern/bsd_init.c (order-43 hunk set {0,22,42}, recomputed from
    # the pinned patch bytes; the FILE_OF entry itself is a census
    # deliverable). Synthetic monkeypatch: mechanism test, not a census
    # claim. green +42 (set member); red +43; also +22 (second member).
    rb_row = ("mov", "w1, #100")
    rc_row = ("mov", "w1, #142")
    monkeypatch.setitem(mod.FILE_OF, "_bsd_init", "bsd/kern/bsd_init.c")
    got = mod.mov_row_proof("_bsd_init", rb_row, rc_row)
    assert got == (42, "bsd/kern/bsd_init.c")
    assert mod.mov_row_proof("_bsd_init", rb_row,
                             ("mov", "w1, #122")) == (
        22, "bsd/kern/bsd_init.c")
    assert mod.mov_row_proof("_bsd_init",
                             rb_row, ("mov", "w1, #143")) is None
    # different register: not a __LINE__ shift
    assert mod.mov_row_proof("_bsd_init",
                             rb_row, ("mov", "w2, #142")) is None
    # non-mov opcode
    assert mod.mov_row_proof("_bsd_init",
                             ("orr", "w1, w1, #1"),
                             ("orr", "w1, w1, #2")) is None
    # unmapped symbol: no evidence bound, fail-closed
    assert mod.mov_row_proof("_no_such_symbol", rb_row, rc_row) is None
    # hfs_vfsutils.c maps in the real FILE_OF but its exp43 combined
    # set is {0}: the mother's +13 green anchor must now fail closed
    assert mod.mov_row_proof("_hfs_end_transaction",
                             rb_row, ("mov", "w1, #113")) is None


def test_b4_diff_benign_classifies_mov_line_row(monkeypatch):
    # mixed-function shape via the mother b4 harness: the differing
    # row is a mov __LINE__ immediate, not a branch; the classifier
    # must emit mov-line instead of raising. exp43 mechanism anchor:
    # _bsd_init +42 (bsd_init.c order-43 hunk set {0,22,42}); synthetic
    # FILE_OF monkeypatch, NOT a census claim (the real FILE_OF entry
    # and MOV_LINE_ROWS_PINNED are census deliverables).
    sb = 0xFFFFFFF007700000
    rb = _raw_stream(sb, [("mov", "w1, #100", 0x52800001 | (100 << 5)),
                          ("ret", "", 0xD65F03C0)])
    rc = _raw_stream(sb, [("mov", "w1, #142", 0x52800001 | (142 << 5)),
                          ("ret", "", 0xD65F03C0)])
    tab = {"_bsd_init": _rich_from_raw(rb)}
    tabc = {"_bsd_init": _rich_from_raw(rc)}
    ib, ic = mod.Image(tab), mod.Image(tabc)
    mb, mc = [], []
    nb = mod.normalize_rich(_rich_from_raw(rb), ib, mb)
    nc = mod.normalize_rich(_rich_from_raw(rc), ic, mc)
    monkeypatch.setitem(mod.FILE_OF, "_bsd_init", "bsd/kern/bsd_init.c")
    classes = mod.b4_diff_benign(
        "_bsd_init", rb, rc, nb, nc, mb, mc, ib, ic,
        {"_bsd_init": rb},
        {"_bsd_init": rc})
    assert classes == [(0, "mov-line", (42, "bsd/kern/bsd_init.c"))]


def test_b4_diff_benign_rejects_unmapped_mov_delta():
    sb = 0xFFFFFFF007700000
    rb = _raw_stream(sb, [("mov", "w1, #100", 0x52800001 | (100 << 5)),
                          ("ret", "", 0xD65F03C0)])
    rc = _raw_stream(sb, [("mov", "w1, #101", 0x52800001 | (101 << 5)),
                          ("ret", "", 0xD65F03C0)])
    ib = mod.Image({"_no_such_symbol": _rich_from_raw(rb)})
    ic = mod.Image({"_no_such_symbol": _rich_from_raw(rc)})
    mb, mc = [], []
    nb = mod.normalize_rich(_rich_from_raw(rb), ib, mb)
    nc = mod.normalize_rich(_rich_from_raw(rc), ic, mc)
    try:
        mod.b4_diff_benign(
            "_no_such_symbol", rb, rc, nb, nc, mb, mc, ib, ic,
            {"_no_such_symbol": rb}, {"_no_such_symbol": rc})
    except AssertionError as _e:
        assert "unclassified non-branch difference" in str(_e), \
            "unexpected rejection message: %s" % _e
    else:
        raise AssertionError("unmapped mov delta passed b4 classifier")


# --- b4x mechanism: extended target-run proofs (run_referent_proof) -------

def _b4x_case(mov_imm_c=1428, run_adrp=False, read_b=None, read_c=None,
              segs_b=None, segs_c=None):
    # mother _b4_case geometry (caller lea resolves equal, only the bl
    # row differs), but the relocated TARGET RUN itself carries one
    # differing row the mother proof rejects: a mov __LINE__ immediate
    # (delta bound to the outlined union) or an adrp+add data-shift pair
    sb = 0xFFFFFFF007700F40
    sc = sb + 0xC8
    page = 0xFFFFFFF007600000
    block = 0xFFFFFFF007672000
    run_a_b = block + 0x100
    run_a_c = run_a_b + 0xC8
    tb = run_a_b + 0x10
    tc = run_a_c + 0x10
    rb = _raw_stream(sb, [
        ("adrp", "x8, 0x%x" % page, _adrp_word(sb, page)),
        ("add", "x8, x8, #16", 0x91004108),
        ("bl", "0x%x" % tb, _bl_word(tb - (sb + 8))),
        ("ret", "", 0xD65F03C0)])
    rc = _raw_stream(sc, [
        ("adrp", "x8, 0x%x" % page, _adrp_word(sc, page)),
        ("add", "x8, x8, #16", 0x91004108),
        ("bl", "0x%x" % tc, _bl_word(tc - (sc + 8))),
        ("ret", "", 0xD65F03C0)])
    if run_adrp:
        ref_b = DATA_SEG_B + 0x100
        ref_c = DATA_SEG_C + 0x100
        item_b2 = ("adrp", "x8, 0x%x" % DATA_SEG_B,
                   _adrp_word(run_a_b + 8, DATA_SEG_B))
        item_c2 = ("adrp", "x8, 0x%x" % DATA_SEG_C,
                   _adrp_word(run_a_c + 8, DATA_SEG_C))
        item_b3 = ("add", "x8, x8, #256",
                   0x91000000 | (256 << 10) | (8 << 5) | 8)
        item_c3 = item_b3
    else:
        item_b2 = ("mov", "w1, #1415", 0x52800001 | (1415 << 5))
        item_c2 = ("mov", "w1, #%d" % mov_imm_c,
                   0x52800001 | (mov_imm_c << 5))
        item_b3 = item_c3 = ("nop", "", 0xD503201F)
    items_b = [("nop", "", 0xD503201F)] * 8
    items_c = [("nop", "", 0xD503201F)] * 8
    items_b[2], items_c[2] = item_b2, item_c2
    items_b[3], items_c[3] = item_b3, item_c3
    lead = _raw_stream(block, [("nop", "", 0xD503201F)] * 4)
    sib = _raw_stream(block + 0x2000, [("nop", "", 0xD503201F)] * 4)
    blk_b = lead + _raw_stream(run_a_b, items_b) + sib
    blk_c = lead + _raw_stream(run_a_c, items_c) + sib
    tab_b = {"_victim": _rich_from_raw(rb),
             "_OUTLINED_FUNCTION_1": _rich_from_raw(blk_b)}
    tab_c = {"_victim": _rich_from_raw(rc),
             "_OUTLINED_FUNCTION_1": _rich_from_raw(blk_c)}
    bytes_b = {"_victim": rb, "_OUTLINED_FUNCTION_1": blk_b}
    bytes_c = {"_victim": rc, "_OUTLINED_FUNCTION_1": blk_c}
    ib, ic = mod.Image(tab_b), mod.Image(tab_c)
    mb, mc = [], []
    nb = mod.normalize_rich(_rich_from_raw(rb), ib, mb)
    nc = mod.normalize_rich(_rich_from_raw(rc), ic, mc)
    assert nb != nc
    return mod.b4_diff_benign("_victim", rb, rc, nb, nc, mb, mc,
                              ib, ic, bytes_b, bytes_c,
                              read_b, read_c, segs_b, segs_c)


def test_b4x_accepts_bound_line_mov_in_target_run():
    # delta 24 IS a member of the experiment-outlined union
    # ({0,22,24,42} = union of the two pinned experiment patch shift
    # sets; pthread_shims.c single-hunk order-42 shift); the mother
    # _relocated_run_proof rejects the mov word, run_referent_proof
    # binds it to the target symbol's outlined union.
    # The b4x channel opens only with BOTH segment maps present
    # (main() always passes them; mov rows need no readers).
    segs_b, segs_c = _data_segs()
    classes = _b4x_case(mov_imm_c=1439, segs_b=segs_b, segs_c=segs_c)
    assert classes == [(1, "b4x", classes[0][2])]
    assert classes[0][2][0] == "_OUTLINED_FUNCTION_1"


def test_b4x_rejects_unbound_line_mov_in_target_run():
    # delta 12 is NOT in the outlined union: evidence-bound fail-closed
    # (maps present so the refusal is the union binding, not the
    # closed channel)
    segs_b, segs_c = _data_segs()
    try:
        _b4x_case(mov_imm_c=1427, segs_b=segs_b, segs_c=segs_c)
    except AssertionError as _e:
        assert "unproven branch change" in str(_e), \
            "unexpected rejection message: %s" % _e
    else:
        raise AssertionError("unbound mov delta passed b4x")


def test_b4x_channel_closed_without_segment_maps():
    # even a BOUND mov delta must not pass without the maps: the b4x
    # fallback is gated on segs presence (fail-closed channel control)
    try:
        _b4x_case(mov_imm_c=1428)
    except AssertionError as _e:
        assert "unproven branch change" in str(_e), \
            "unexpected rejection message: %s" % _e
    else:
        raise AssertionError("bound mov delta passed b4x without maps")


def _data_words_reader(base, words):
    tab = {base + 4 * i: w.to_bytes(4, "little")
           for i, w in enumerate(words)}
    return lambda a: tab.get(a)


def test_b4x_accepts_content_proven_data_shift_row_in_target_run():
    ref_b = DATA_SEG_B + 0x100
    ref_c = DATA_SEG_C + 0x100
    words = [0x11223344, 0x55667788, 0x99AABBCC, 0xDDEEFF00]
    segs_b, segs_c = _data_segs()
    classes = _b4x_case(
        run_adrp=True,
        read_b=_data_words_reader(ref_b, words),
        read_c=_data_words_reader(ref_c, words),
        segs_b=segs_b, segs_c=segs_c)
    assert classes and classes[0][1] == "b4x"


def test_b4x_rejects_data_shift_row_without_segment_maps():
    # readers present but no segment maps: the b4x channel stays shut
    # (mother fail-closed rule stands), never a silent pass
    ref_b = DATA_SEG_B + 0x100
    ref_c = DATA_SEG_C + 0x100
    words = [0x11223344] * 4
    try:
        _b4x_case(run_adrp=True,
                  read_b=_data_words_reader(ref_b, words),
                  read_c=_data_words_reader(ref_c, words))
    except AssertionError as _e:
        assert "unproven branch change" in str(_e), \
            "unexpected rejection message: %s" % _e
    else:
        raise AssertionError("data-shift run row passed without segmaps")


def test_b4x_rejects_drifted_data_content_in_target_run():
    ref_b = DATA_SEG_B + 0x100
    ref_c = DATA_SEG_C + 0x100
    wb = [0x11223344, 0x55667788, 0, 0]
    wc = [0x11223345, 0x55667788, 0, 0]   # +1 low word, high 0: not a VA
    segs_b, segs_c = _data_segs()
    try:
        _b4x_case(run_adrp=True,
                  read_b=_data_words_reader(ref_b, wb),
                  read_c=_data_words_reader(ref_c, wc),
                  segs_b=segs_b, segs_c=segs_c)
    except AssertionError as _e:
        assert "unproven branch change" in str(_e), \
            "unexpected rejection message: %s" % _e
    else:
        raise AssertionError("drifted data content passed b4x")


# --- island data_ok wiring: address-level content proof inside the gap ---

def _island_data_case(with_segs=True, drift=False):
    # island rides ISLAND_D; its adrp+add pair targets DATA whose
    # referent rides the +0x4000 segment shift (measured _bsd_init
    # 637/638 shape). Readers cover BOTH the island words and the data
    # windows; the segment maps enable the data_ok callback.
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
    ref_b = ISLAND_DATA + 0x100
    ref_c = ISLAND_DATA + 0x4000 + 0x100
    ib_words = [_adrp_word(ISLAND_TB, ISLAND_DATA),
                0x91000000 | (256 << 10) | (8 << 5) | 8, 0xD65F03C0]
    ic_words = [_adrp_word(ISLAND_TC, ISLAND_DATA + 0x4000),
                0x91000000 | (256 << 10) | (8 << 5) | 8, 0xD65F03C0]
    data_b = [0x11223344, 0x55667788, 0x99AABBCC, 0xDDEEFF00]
    data_c = list(data_b)
    if drift:
        data_c[0] += 1                  # +1 low word, high nonzero-equal
        data_c[1] = 0                   # high 0: not a VA, real drift
    tab_b = {"_victim": _rich_from_raw(rb),
             "_prev_fn": _rich_from_raw(prev_b),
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

    def merge(base_i, words_i, base_d, words_d):
        tab = {base_i + 4 * i: w.to_bytes(4, "little")
               for i, w in enumerate(words_i)}
        tab.update({base_d + 4 * i: w.to_bytes(4, "little")
                    for i, w in enumerate(words_d)})
        return lambda a: tab.get(a)
    read_b = merge(ISLAND_TB, ib_words, ref_b, data_b)
    read_c = merge(ISLAND_TC, ic_words, ref_c, data_c)
    segs_b = [("__DATA", ISLAND_DATA, 0x10000, 0x1000, 0x8000)]
    segs_c = [("__DATA", ISLAND_DATA + 0x4000, 0x10000, 0x1000, 0x8000)]
    if with_segs:
        return mod.b4_diff_benign("_victim", rb, rc, nb, nc, mb, mc,
                                  ib, ic, bytes_b, bytes_c,
                                  read_b, read_c, segs_b, segs_c)
    return mod.b4_diff_benign("_victim", rb, rc, nb, nc, mb, mc,
                              ib, ic, bytes_b, bytes_c, read_b, read_c)


def test_island_data_ok_accepts_shifted_data_referent():
    classes = _island_data_case()
    assert classes and all(c[1] == "island" for c in classes)


def test_island_data_referent_red_without_segment_maps():
    # no maps -> no data_ok callback: the mother fail-closed rule
    # raises on the unproven +0x4000 data referent
    try:
        _island_data_case(with_segs=False)
    except AssertionError as _e:
        assert "unproven referent" in str(_e), \
            "unexpected rejection message: %s" % _e
    else:
        raise AssertionError("shifted island data referent passed "
                             "without data_ok")


def test_island_data_referent_red_on_content_drift():
    try:
        _island_data_case(drift=True)
    except AssertionError as _e:
        assert "unproven referent" in str(_e), \
            "unexpected rejection message: %s" % _e
    else:
        raise AssertionError("drifted island data content passed data_ok")


# ---------------------------------------------------------------------------
# 20. DIALECT17_WHITELIST per-entry behavior contracts (hardening batch A,
#     domain 3): the audit found the 19-entry table had no per-entry lock
#     in THIS contract (entry deletion / value swap / match loosening all
#     survived). Four lock groups below: exact table pin, per-entry
#     <unknown> mapping, per-entry (word, op) double-key strictness, and
#     the fail-closed arm for unlisted addresses. The table literal is
#     transcribed from a fresh programmatic read of the pinned exp43
#     gate bytes (GATE_SHA256 above) cross-checked against
#     measure-exp43.json whitelist_anchors, never from memory. The
#     gate is only READ here; no new repository input beyond the
#     already-declared GATE anchor.
# ---------------------------------------------------------------------------

# exp43 re-anchor (measure-exp43.json whitelist_anchors, the measurement
# of record): the 14 non-smc entries stay word-matched at identical
# addresses (orders 42/43 inserts land AFTER those regions); the five
# d4000003 smc rows all ride +0xa0 (exp42 addrs 0076bc5d4/6d4/900/9b8/9d8
# now carry ldr/mov words in the candidate — word_matches false), and
# smc_d4000003_unknown_addrs closes the census at exactly the five new
# addresses below. PENDING-CI-reanchor for the LLVM-17 runner rendering
# stays (Apple LLVM 14 authoring dialect is not CI proof).
EXP43_DIALECT17_WHITELIST_PINNED = {
    'fffffff007249470': ('04030201', 'subr'),
    'fffffff0072494a8': ('04030201', 'subr'),
    'fffffff0072494fc': ('04030201', 'subr'),
    'fffffff00724952c': ('04030201', 'subr'),
    'fffffff0072495b0': ('04030201', 'subr'),
    'fffffff0072499ac': ('80808081', 'fmopa'),
    'fffffff00725d73c': ('65637865', 'fnmls'),
    'fffffff00725d754': ('65732031', 'fmls'),
    'fffffff00725d770': ('65637865', 'fnmls'),
    'fffffff00725d788': ('65732031', 'fmls'),
    'fffffff00725da10': ('65657250', 'fnmls'),
    'fffffff00726716c': ('444b2e52', 'cmla'),
    'fffffff007267174': ('65732073', 'fmls'),
    'fffffff007267750': ('d4000223', 'smc'),
    'fffffff0076bc674': ('d4000003', 'smc'),
    'fffffff0076bc774': ('d4000003', 'smc'),
    'fffffff0076bc9a0': ('d4000003', 'smc'),
    'fffffff0076bca58': ('d4000003', 'smc'),
    'fffffff0076bca78': ('d4000003', 'smc'),
}

_D17_ENTRIES = sorted(EXP43_DIALECT17_WHITELIST_PINNED.items())
_D17_IDS = [a for a, _ in _D17_ENTRIES]


def _d17_symbols_ctx():
    # same construction as normalize_disasm: parse_symtab over objdump -t
    # rows, stable sort by addr, parallel addr list. A synthetic
    # one-symbol table suffices: the <unknown> arm never consults the
    # context, and the normal-arm control below uses nop (no adrp path).
    symbols = mod.parse_symtab(
        "fffffff007000000 l     F __TEXT,__text _d17_anchor\n")
    ordered = sorted(symbols, key=lambda t: t[0])
    return (ordered, [a for a, _ in ordered])


def _d17_expect_line(addr, word_hex, op, args=""):
    # independent recomputation of the 14-style byte column (reversed
    # word bytes), mirroring the mother contract's lock-3 expectation.
    w = bytes.fromhex(word_hex)
    col = " ".join("%02x" % b for b in reversed(w))
    if args:
        return "%s: %s  \t%s\t%s\n" % (addr, col, op, args)
    return "%s: %s  \t%s\n" % (addr, col, op)


def test_d17_whitelist_table_pinned_exact():
    # whole-table pin: every key and every (word, op) value frozen, and
    # the item count locked on BOTH sides (a same-size swap still fails
    # the dict equality; a deletion fails both).
    assert len(EXP43_DIALECT17_WHITELIST_PINNED) == 19
    assert len(mod.DIALECT17_WHITELIST) == 19, \
        "DIALECT17_WHITELIST item count drifted: %d != 19" \
        % len(mod.DIALECT17_WHITELIST)
    assert mod.DIALECT17_WHITELIST == EXP43_DIALECT17_WHITELIST_PINNED, \
        "DIALECT17_WHITELIST table drifted from the measured 19 entries"


@pytest.mark.parametrize("addr,entry", _D17_ENTRIES, ids=_D17_IDS)
def test_d17_whitelist_entry_maps_to_unknown(addr, entry):
    # per-entry positive behavior: an exact (addr, word, op) hit maps to
    # a bare <unknown> line — args erased, byte column reversed. The
    # parametrization id is the addr so a RED names the failing entry.
    word, op = entry
    out = mod._normalize_line17(addr, word, op, "fake-args",
                                _d17_symbols_ctx())
    assert out == _d17_expect_line(addr, word, "<unknown>"), \
        "whitelist hit at %s did not map to bare <unknown>: %r" % (addr, out)


@pytest.mark.parametrize("addr,entry", _D17_ENTRIES, ids=_D17_IDS)
def test_d17_whitelist_entry_wrong_word_nonvocab_op_fails_closed(addr, entry):
    # per-entry double-key strictness, rejection side: same addr, WRONG
    # word (all-zero), op outside the 14 vocabulary (every whitelist op
    # is non-vocab, asserted here per entry) must fail closed with the
    # addr/word/op anchors in the symptom sentence — never <unknown>.
    _word, op = entry
    assert op not in mod.OPS14_VOCAB
    with pytest.raises(SystemExit) as ei:
        mod._normalize_line17(addr, "00000000", op, "fake-args",
                              _d17_symbols_ctx())
    msg = str(ei.value)
    assert "unwhitelisted LLVM-17 decode" in msg, \
        "wrong-word rejection at %s lost the fail-closed sentence: %s" \
        % (addr, msg)
    assert "00000000" in msg and op in msg and addr in msg, \
        "fail-closed message at %s lost the addr/word/op anchors: %s" \
        % (addr, msg)


@pytest.mark.parametrize("addr,entry", _D17_ENTRIES, ids=_D17_IDS)
def test_d17_whitelist_entry_wrong_word_vocab_op_normal_arm(addr, entry):
    # per-entry double-key strictness, normal-arm side: same addr, WRONG
    # word, op INSIDE the vocabulary must take the normal normalization
    # arm (nop passthrough here), never the whitelist <unknown> mapping.
    out = mod._normalize_line17(addr, "00000000", "nop", "",
                                _d17_symbols_ctx())
    assert "<unknown>" not in out, \
        "addr-only match at %s: wrong word still mapped to <unknown>" % addr
    assert out == _d17_expect_line(addr, "00000000", "nop"), \
        "wrong-word vocab-op row at %s diverged from normal arm: %r" \
        % (addr, out)


def test_d17_unlisted_addr_nonvocab_op_fails_closed():
    # fail-closed arm: an address OUTSIDE the table with a non-vocab op
    # must raise SystemExit naming the addr — never silently pass
    # through as a parsed instruction (mother lock-3 control shape,
    # re-anchored to the exp42 table).
    addr = "fffffff007999000"
    assert addr not in mod.DIALECT17_WHITELIST
    assert addr not in EXP43_DIALECT17_WHITELIST_PINNED
    with pytest.raises(SystemExit) as ei:
        mod._normalize_line17(addr, "d4000223", "smc", "#0x11",
                              _d17_symbols_ctx())
    msg = str(ei.value)
    assert "unwhitelisted LLVM-17 decode" in msg and addr in msg, \
        "unlisted-addr rejection lost its anchors: %s" % msg


# ---------------------------------------------------------------------------
# 21. Hardening batch A2 draft: normalize core byte-equality lock against the
#     frozen 30b mother + real-entry positive controls. Audit gap: all 59
#     dialect-17 whitelist cases above call the PRIVATE mod._normalize_line17;
#     this contract had ZERO calls to the real entry mod.normalize_disasm,
#     and the entry-level coverage in tests/test_y35a_dialect_normalizer.py
#     loads the 30b MOTHER gate, so a future drift inside exp42's copies of
#     normalize_disasm/_normalize_line17/parse_symtab would pass both suites.
#     Two lock groups close that gap. Pure append; no existing test touched.
# ---------------------------------------------------------------------------

import re as _a2_re

MOTHER30B_GATE = ROOT / "evidence/gates/2026-12-10T1455Z-exp30b/gen_linked_gate_30b.py"

# Function-body sha256 pins, freshly computed from the pinned gate bytes
# (exp42 sha d79dcca9..., extraction regex below). Re-pin ONLY with an
# explicitly registered dialect-evolution batch — never to make a red
# suite green.
_A2_CORE_FUNC_SHA256_PINNED = {
    "normalize_disasm":
        "98f4403338f00636c3bfc4108b7e9c661019d76a3f4d3535f3658d05ebabc371",
    "_normalize_line17":
        "765432f8b4b354617f9b7a70a3ee54eb224537638f0de67c47570f30b828d50b",
    "parse_symtab":
        "595eecf23d74128b870070484a5a15cc61aa51b07e34b2bdd4f54b03458b55d4",
}


def _a2_extract_func_body(src, name):
    # top-level def block up to the next top-level def (or EOF); measured
    # to extract the three core functions byte-exact on both gates.
    m = _a2_re.search(r"^def %s\(.*?(?=^def |\Z)" % name, src,
                      _a2_re.S | _a2_re.M)
    assert m is not None, "core function %s not found in gate source" % name
    return m.group(0)


def test_normalize_core_functions_byte_equal_to_mother():
    # equality lock + sha pin, double insurance: each core function body in
    # the exp42 gate must be byte-identical to the frozen 30b mother AND
    # match its pinned sha256. Entry-level behavior is locked by the mother
    # contract (test_y35a_dialect_normalizer.py); any copy drift must first
    # pass THIS lock or land an explicitly registered divergence batch.
    exp42_src = GATE.read_text(encoding="utf-8")
    mother_src = MOTHER30B_GATE.read_text(encoding="utf-8")
    for name, pinned in _A2_CORE_FUNC_SHA256_PINNED.items():
        e_body = _a2_extract_func_body(exp42_src, name).encode("utf-8")
        m_body = _a2_extract_func_body(mother_src, name).encode("utf-8")
        e_sha = hashlib.sha256(e_body).hexdigest()
        m_sha = hashlib.sha256(m_body).hexdigest()
        assert e_body == m_body, (
            "exp42 %s 函数体偏离 30b 母本:入口级行为由母本测试锁覆盖,"
            "副本漂移必须先过判等锁或显式注册差异批 "
            "(exp42 sha256=%s, mother sha256=%s)" % (name, e_sha, m_sha))
        assert e_sha == pinned, (
            "exp42 %s 函数体 sha256 偏离钉值:只随显式注册的 dialect 演进批重钉 "
            "(measured=%s, pinned=%s)" % (name, e_sha, pinned))
        assert m_sha == pinned, (
            "30b 母本 %s 函数体 sha256 偏离钉值:母本应字节冻结 "
            "(measured=%s, pinned=%s)" % (name, m_sha, pinned))


def test_normalize_disasm_real_entry_positive_controls():
    # real-entry positive controls: exercise mod.normalize_disasm itself
    # (the production entry), four legs, full output bytes asserted against
    # independently recomputed expectations (same discipline as
    # _d17_expect_line: never generate expectations via private functions).
    symtab_text = ("fffffff007000000 l     F __TEXT,__text "
                   "_d17_anchor\n")

    def _expect14(addr, word_hex, op, args=""):
        w = bytes.fromhex(word_hex)
        col = " ".join("%02x" % b for b in reversed(w))
        if args:
            return "%s: %s  \t%s\t%s\n" % (addr, col, op, args)
        return "%s: %s  \t%s\n" % (addr, col, op)

    # leg a: pure 14 text passes through byte-identical (trailing newline
    # included). Two real 14-style rows built from reversed byte columns.
    text14 = (_expect14("fffffff007100000", "1f2003d5", "nop")
              + _expect14("fffffff007100004", "c0035fd6", "ret"))
    assert mod.normalize_disasm(text14, symtab_text) == text14, \
        "real entry: pure 14 text did not pass through byte-identical"

    # leg b: single 17 whitelist hit maps to bare <unknown>. Entry taken
    # from the pinned table above; 17 row format matches the gate's _INS17
    # (colon-space, 8-hex word, FIVE spaces, tab, op, tab, rest).
    addr = "fffffff007249470"
    word, op = EXP43_DIALECT17_WHITELIST_PINNED[addr]
    line17 = "%s: %s     \t%s\tfake-args\n" % (addr, word, op)
    expect = _expect14(addr, word, "<unknown>")
    out = mod.normalize_disasm(line17, symtab_text)
    assert out == expect, \
        "real entry: whitelist hit at %s diverged: %r != %r" \
        % (addr, out, expect)

    # leg c: mixed 17+14 text fails closed with the mixed-dialect sentence.
    with pytest.raises(SystemExit, match="mixed"):
        mod.normalize_disasm(line17 + text14, symtab_text)

    # leg d: raw text with no 17 rows (file header / comment lines) passes
    # through unchanged, including a missing final newline.
    raw = ("/path/to/kernel.macho:\n"
           "\n"
           "(__TEXT,__text) section\n"
           "# comment line without any instruction rows")
    assert mod.normalize_disasm(raw, symtab_text) == raw, \
        "real entry: raw header/comment text did not pass through"


# ---------------------------------------------------------------------------
# 22. exp42 NEW semantics (red-first additions, gate README difference
#     table rows 2/4/6/7/8 and the baseline-derivation discipline). Each
#     lock below fails on the exp40 mother gate copy (missing constants /
#     retired exemptions), which is the RED-first proof of lineage.
# ---------------------------------------------------------------------------

def test_exp42_new_slots_are_the_four_order41_slots():
    assert mod.EXP42_NEW_SLOTS == (0xCE, 0xCF, 0xD0, 0xD1)


def test_exp42_slot_hosts_match_measured_hosts():
    # fresh exp40->exp42 census cross-checked against the order-41
    # patch Y35A_SR_SLOT write sites (S9/S10 semantics)
    assert mod.EXP42_SLOT_HOSTS == {
        0xCE: frozenset({"_hfs_sysctl_register"}),
        0xCF: frozenset({"_hfs_sysctl_register"}),
        0xD0: frozenset({"_sysctl_register_oid"}),
        0xD1: frozenset({"_sysctl_register_oid"}),
    }


def test_instr_funcs_gain_the_two_order41_hosts():
    for sym in ("_hfs_sysctl_register", "_sysctl_register_oid"):
        assert sym in mod.INSTR_FUNCS


def test_decoder_exp43_slots_ast_cross_check_set_equal():
    # the gate reads the decoder's EXP43_INSTRUMENTATION_SLOTS by AST
    # literal extraction (no import, no execution); the extracted set
    # must equal the gate's 36-slot universe. The decoder sha is NOT
    # pinned (independent evolution); the CONTRACT SET is the anchor.
    got = mod._decoder_exp43_slots()
    assert got == set(mod.EXP43_INSTRUMENTATION_SLOTS)
    assert len(got) == 36


def test_decoder_exp43_slots_drift_rejects(tmp_path, monkeypatch):
    # red anchor: a decoder whose contract set drifts must fail the
    # cross-check, never silently diverge from the gate universe
    dec = tmp_path / "scripts/y35a/decode_y35a_page.py"
    dec.parent.mkdir(parents=True, exist_ok=True)
    drifted = sorted(set(mod.EXP43_INSTRUMENTATION_SLOTS) - {0xD7})
    dec.write_text("EXP43_INSTRUMENTATION_SLOTS = %r\n" % (drifted,))
    monkeypatch.setattr(mod, "WORKTREE", tmp_path)
    try:
        mod.slot_evidence_check(*_evidence_funcs())
    except AssertionError as _e:
        assert "gate 36-slot contract != decoder" in str(_e), \
            "unexpected rejection message: %s" % _e
    else:
        raise AssertionError("drifted decoder contract set passed")


def test_decoder_exp43_slots_unsupported_form_fails_closed(tmp_path,
                                                          monkeypatch):
    # the extractor only resolves tuples/lists, int literals, Name
    # references and BinOp Add over top-level assignments; any other
    # expression form must fail closed, never evaluate decoder code
    dec = tmp_path / "scripts/y35a/decode_y35a_page.py"
    dec.parent.mkdir(parents=True, exist_ok=True)
    dec.write_text("EXP43_INSTRUMENTATION_SLOTS = tuple(range(36))\n")
    monkeypatch.setattr(mod, "WORKTREE", tmp_path)
    try:
        mod._decoder_exp43_slots()
    except AssertionError as _e:
        assert "unsupported" in str(_e), \
            "unexpected rejection message: %s" % _e
    else:
        raise AssertionError("non-literal decoder expression passed")


def test_raw_scatter_rows_pinned_are_the_five_measured_rows():
    # exp43 measurement of record: _sha1_compress is raw-byte-identical
    # but its runs ride two shifts ({0, 0xa0} — census unclassified
    # "_sha1_compress::raw" drift {0, 160}); all five differing rows
    # are branch rows into the function's own relocated runs,
    # adjudicated by the SAME b4 per-row proofs (no new exemption
    # class). Baseline targets equal the mother exp42 CANDIDATE
    # targets by identity (candidate side re-anchored +0xa0).
    assert mod.RAW_SCATTER_ROWS_PINNED == {
        ("_sha1_compress", 1039, "0xfffffff00766eaec", "0xfffffff00766eb8c"),
        ("_sha1_compress", 1123, "0xfffffff00766e9ec", "0xfffffff00766ea8c"),
        ("_sha1_compress", 1163, "0xfffffff00766ea38", "0xfffffff00766ead8"),
        ("_sha1_compress", 1174, "0xfffffff00766e914", "0xfffffff00766e9b4"),
        ("_sha1_compress", 1178, "0xfffffff00766eb1c", "0xfffffff00766ebbc"),
    }
    assert mod.RAW_SCATTER_FUNCS == {"_sha1_compress"}
    for sym, row, hb, hc in mod.RAW_SCATTER_ROWS_PINNED:
        assert sym == "_sha1_compress"
        assert int(hc, 16) - int(hb, 16) == 0xa0, (sym, row)


def test_raw_scatter_nonuniform_drift_rejected_by_uniform_rule():
    # mechanism lock: the scatter shape is exactly what the inherited
    # raw_diff_benign uniform-drift precondition REFUSES — two different
    # address deltas inside one raw-identical pair must raise, which is
    # why main() routes RAW_SCATTER_FUNCS through b4_diff_benign instead
    sb = 0xFFFFFFF007660000
    items = [("nop", "", 0xD503201F)] * 8
    rb = _raw_stream(sb, items)
    # candidate: first four words stationary, last four ride +0x100
    rc = [(a if i < 4 else a + 0x100, w, op, args)
          for i, (a, w, op, args) in enumerate(rb)]
    ib = mod.Image({"_scatter": _rich_from_raw(rb)})
    ic = mod.Image({"_scatter": _rich_from_raw(rc)})
    nb, mb = _norm_meta(_rich_from_raw(rb), ib)
    nc, mc = _norm_meta(_rich_from_raw(rc), ic)
    try:
        mod.raw_diff_benign("_scatter", rb, rc, nb, nc, mb, mc, ib, ic)
    except AssertionError as _e:
        assert "non-uniform address drift" in str(_e), \
            "unexpected rejection message: %s" % _e
    else:
        raise AssertionError("non-uniform scatter passed the uniform rule")


def test_checkpoint_udf_exemption_retired_from_classifier():
    # exp42: the CHECKPOINT streams are measured equal 158/158, so the
    # udf-padding exemption call site is DELETED from the gate source.
    # udf_padding_equal stays as machinery documentation (its own five
    # unit locks above keep testing the function); the classifier must
    # never consult it. Source-level lock: exactly one occurrence of
    # the name followed by '(' — the def line itself.
    src = GATE.read_text(encoding="utf-8")
    import re as _re
    calls = _re.findall(r"\budf_padding_equal\s*\(", src)
    assert len(calls) == 1, \
        "udf_padding_equal call sites reappeared: %d occurrences" \
        % len(calls)
    # behavioral twin: a CHECKPOINT-shaped divergence (one extra
    # trailing udf on the candidate) must FAIL the structure gate that
    # main() applies before any exemption could fire — the normalized
    # lengths differ, which is the fail-closed refusal point
    nb = [("mov", "w0, #1"), ("ret", "")]
    nc = [("mov", "w0, #1"), ("ret", ""), ("udf", "#0")]
    assert mod.udf_padding_equal(nb, nc)   # machinery still documents
    assert len(nb) != len(nc)              # structure assertion refuses


def test_baseline_xz_quadruple_pins_match_mother_blob():
    # the derivation source is the mother's git-tracked xz; xz sha+size
    # pins must match the physical blob, and the raw sha+size pins must
    # match the mother's frozen uncompressed pin values
    assert mod.EXP42_BASELINE_XZ == \
        GATE.parent.parent / "2026-12-14T0202Z-exp42" \
        / "exp42-candidate-stripped.disasm.xz"
    assert mod.EXP42_BASELINE_XZ_SHA256 == (
        "2c50786384c954691379972148582ba73ca7f98883dffc7dc160ab5c9eae573b")
    assert mod.EXP42_BASELINE_XZ_SIZE == 9753352
    assert mod.EXP42_BASELINE_RAW_SIZE == 98355874
    blob = mod.EXP42_BASELINE_XZ.read_bytes()
    assert len(blob) == mod.EXP42_BASELINE_XZ_SIZE
    assert hashlib.sha256(blob).hexdigest() == mod.EXP42_BASELINE_XZ_SHA256


def _xz_derivation_env(tmp_path, monkeypatch, xz_bytes):
    """Point the derivation at a sandbox: BASELINE_DISASM under
    tmp_path/work (absent), EXP42_BASELINE_XZ at a synthetic blob."""
    xzp = tmp_path / "mother.disasm.xz"
    xzp.write_bytes(xz_bytes)
    monkeypatch.setattr(mod, "EXP42_BASELINE_XZ", xzp)
    monkeypatch.setattr(mod, "BASELINE_DISASM",
                        tmp_path / "work" / "exp42-baseline.disasm")
    return xzp


def test_ensure_baseline_disasm_derives_from_pinned_xz(tmp_path,
                                                      monkeypatch):
    # green mechanism control: a synthetic blob re-pinned on all four
    # values derives the raw file byte-exact; an existing file is left
    # untouched (the sha check on load is check_baseline_sha's job)
    import lzma
    raw = b"synthetic baseline disasm bytes\n" * 64
    blob = lzma.compress(raw, format=lzma.FORMAT_XZ)
    _xz_derivation_env(tmp_path, monkeypatch, blob)
    monkeypatch.setattr(mod, "EXP42_BASELINE_XZ_SIZE", len(blob))
    monkeypatch.setattr(mod, "EXP42_BASELINE_XZ_SHA256",
                        hashlib.sha256(blob).hexdigest())
    monkeypatch.setattr(mod, "EXP42_BASELINE_RAW_SIZE", len(raw))
    monkeypatch.setattr(mod, "BASELINE_DISASM_SHA256",
                        hashlib.sha256(raw).hexdigest())
    mod.ensure_baseline_disasm()
    assert mod.BASELINE_DISASM.read_bytes() == raw
    # second call: existing file short-circuits, bytes untouched
    mod.ensure_baseline_disasm()
    assert mod.BASELINE_DISASM.read_bytes() == raw


def test_ensure_baseline_disasm_xz_sha_drift_fails_closed(tmp_path,
                                                        monkeypatch):
    import lzma
    raw = b"x" * 128
    blob = lzma.compress(raw, format=lzma.FORMAT_XZ)
    _xz_derivation_env(tmp_path, monkeypatch, blob)
    # size pin matches, sha pin does not: the sha arm must refuse
    monkeypatch.setattr(mod, "EXP42_BASELINE_XZ_SIZE", len(blob))
    try:
        mod.ensure_baseline_disasm()
    except AssertionError as _e:
        assert "mother exp42 baseline xz sha drift" in str(_e), \
            "unexpected rejection message: %s" % _e
    else:
        raise AssertionError("drifted xz sha passed derivation")
    assert not mod.BASELINE_DISASM.exists()


def test_ensure_baseline_disasm_xz_size_drift_fails_closed(tmp_path,
                                                         monkeypatch):
    import lzma
    blob = lzma.compress(b"x" * 128, format=lzma.FORMAT_XZ)
    _xz_derivation_env(tmp_path, monkeypatch, blob)
    monkeypatch.setattr(mod, "EXP42_BASELINE_XZ_SIZE", len(blob) + 1)
    try:
        mod.ensure_baseline_disasm()
    except AssertionError as _e:
        assert "mother exp42 baseline xz size drift" in str(_e), \
            "unexpected rejection message: %s" % _e
    else:
        raise AssertionError("drifted xz size passed derivation")
    assert not mod.BASELINE_DISASM.exists()


def test_ensure_baseline_disasm_raw_sha_drift_fails_closed(tmp_path,
                                                         monkeypatch):
    import lzma
    raw = b"x" * 128
    blob = lzma.compress(raw, format=lzma.FORMAT_XZ)
    _xz_derivation_env(tmp_path, monkeypatch, blob)
    monkeypatch.setattr(mod, "EXP42_BASELINE_XZ_SIZE", len(blob))
    monkeypatch.setattr(mod, "EXP42_BASELINE_XZ_SHA256",
                        hashlib.sha256(blob).hexdigest())
    monkeypatch.setattr(mod, "EXP42_BASELINE_RAW_SIZE", len(raw))
    # raw sha pin left at the REAL value: synthetic raw cannot match
    try:
        mod.ensure_baseline_disasm()
    except AssertionError as _e:
        assert "mother exp42 baseline raw sha drift" in str(_e), \
            "unexpected rejection message: %s" % _e
    else:
        raise AssertionError("drifted raw sha passed derivation")
    assert not mod.BASELINE_DISASM.exists()


def test_ensure_baseline_disasm_raw_size_drift_fails_closed(tmp_path,
                                                          monkeypatch):
    import lzma
    raw = b"x" * 128
    blob = lzma.compress(raw, format=lzma.FORMAT_XZ)
    _xz_derivation_env(tmp_path, monkeypatch, blob)
    monkeypatch.setattr(mod, "EXP42_BASELINE_XZ_SIZE", len(blob))
    monkeypatch.setattr(mod, "EXP42_BASELINE_XZ_SHA256",
                        hashlib.sha256(blob).hexdigest())
    monkeypatch.setattr(mod, "EXP42_BASELINE_RAW_SIZE", len(raw) + 1)
    try:
        mod.ensure_baseline_disasm()
    except AssertionError as _e:
        assert "mother exp42 baseline raw size drift" in str(_e), \
            "unexpected rejection message: %s" % _e
    else:
        raise AssertionError("drifted raw size passed derivation")
    assert not mod.BASELINE_DISASM.exists()


def test_exp31_archive_anchor_pins_byte_equal_inherited():
    # the exp31 pin survives ONLY as the five-key manifest's historical
    # archive anchor (selftest sha-checks it, never compares against it)
    assert mod.EXP31_ARCHIVE_SHA256 == (
        "04d2dd5c554360981dbf5f5a8ac68cf3c9cc39f3e8e40360b1ad9a5db112246e")
    assert mod.EXP31_ARCHIVE_XZ_SHA256 == (
        "7d5dca5965af477586b242a075afc9076c43738dc55d4ba1aeeb9a4cdefd46b7")
    assert mod.EXP31_ARCHIVE_DISASM == \
        GATE.parent / "work/exp31-baseline.disasm"


def test_empty_fired_pinned_tables_registered_in_main():
    # fired==pinned discipline for the four measured-empty classes:
    # main() must compare each fired set against its explicit EMPTY
    # constant (source-level lock on the assertion sentences, so a
    # silently dropped comparison cannot pass this contract)
    src = GATE.read_text(encoding="utf-8")
    for fired, pinned in (("misdecode_fired", "MISDECODE_EXEMPT"),
                          ("b4x_fired", "B4X_ROWS_PINNED"),
                          ("mov_line_fired", "MOV_LINE_ROWS_PINNED"),
                          ("scatter_fired", "RAW_SCATTER_ROWS_PINNED"),
                          ("island_fired", "ISLAND_ROWS_PINNED")):
        assert ("assert %s == %s" % (fired, pinned)) in src, \
            "fired==pinned assertion missing: %s == %s" % (fired, pinned)
    assert "assert len(data_rows) == DATA_ROWS_COUNT_PINNED" in src
    assert "assert data_digest == DATA_ROWS_DIGEST_PINNED" in src
    assert mod.MISDECODE_EXEMPT == set()
    assert mod.B4X_ROWS_PINNED == set()
    assert mod.MOV_LINE_ROWS_PINNED == set()
    assert mod.DATA_ROWS_COUNT_PINNED == 0


def test_dec_clearidlepop_stub_length_and_6b_absence_both_sides():
    # exp42 both-sides stub locks the mother could not express: the
    # stub must be EXACTLY 16 insns on BOTH sides and must NOT inline
    # 0x6B on EITHER side
    cand, base = _dec_funcs()
    short = [(0x4000 + 4 * i, "nop", "") for i in range(14)] + \
        [(0x4038, "b", "0xfffffff00725ea3c <_setPop>")]
    base["_ClearIdlePop"] = short
    try:
        mod.dec_host_check(cand, base)
    except AssertionError as _e:
        assert "stub length drift" in str(_e), \
            "unexpected rejection message: %s" % _e
    else:
        raise AssertionError("15-insn baseline stub passed")
    cand, base = _dec_funcs()
    cand["_ClearIdlePop"] = _slot_stream(0x6B) + \
        [(0x5000 + 4 * i, "nop", "") for i in range(7)] + \
        [(0x501C, "b", "0xfffffff00725ea3c <_setPop>")]
    try:
        mod.dec_host_check(cand, base)
    except AssertionError as _e:
        assert "unexpectedly inlines 0x6B" in str(_e), \
            "unexpected rejection message: %s" % _e
    else:
        raise AssertionError("candidate stub inlining 0x6B passed")


def test_dec_rtclock_intr_6b_absence_both_sides():
    # exp42: _rtclock_intr carries no 0x6B on EITHER side (the mother's
    # baseline-inlined shape is superseded by the fresh measurement)
    cand, base = _dec_funcs()
    base["_rtclock_intr"] = _slot_stream(0x69, 0x6B)
    try:
        mod.dec_host_check(cand, base)
    except AssertionError as _e:
        assert "baseline _rtclock_intr unexpectedly inlines 0x6B" \
            in str(_e), "unexpected rejection message: %s" % _e
    else:
        raise AssertionError("baseline _rtclock_intr with 0x6B passed")
    cand, base = _dec_funcs()
    cand["_rtclock_intr"] = _slot_stream(0x69, 0x6B)
    try:
        mod.dec_host_check(cand, base)
    except AssertionError as _e:
        assert "candidate _rtclock_intr unexpectedly inlines 0x6B" \
            in str(_e), "unexpected rejection message: %s" % _e
    else:
        raise AssertionError("candidate _rtclock_intr with 0x6B passed")
