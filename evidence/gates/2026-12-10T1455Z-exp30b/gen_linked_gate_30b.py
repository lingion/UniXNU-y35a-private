#!/usr/bin/env python3
"""Generate exp-30b LINKED-GATE evidence: disassembly comparison of the
30b candidate kernel (order-38 observation patch, the ONLY variable)
against the exp-30 candidate kernel as the new baseline.

Copy-and-reanchor of the sha-pinned exp-30 mother gate
(evidence/gates/2026-12-10T0015Z-exp30/gen_linked_gate.py, pinned
3419cde0... by the exp-30 BOUND run plan; the mother bytes stay frozen).
Line numbers cited as "gen_linked_gate.py:NNN" anywhere in this file or
in the design refer to THAT mother file; line numbers of this 30b file
are 30b-specific and are never cross-referenced as mother anchors.

Usage:
  python3 -I gen_linked_gate_30b.py <candidate-unstripped-macho> <output.txt>
  python3 -I gen_linked_gate_30b.py --selftest     (baseline-side checks only)

Baseline: the stored exp-30 candidate disassembly (produced by
`xcrun objdump -d` on the exp-30 native artifact, kernel eb1c6a3f...);
the 30b candidate is disassembled with the same tool and format.

  POSITIVE  the 15 asm semicolon-fix sequences are contiguous in BOTH
            images (double green: 30b candidate + exp-30 baseline); the
            seven inherited exp-30 slots are present in BOTH images;
            the sixteen 30b slots (rev6.4 set incl 0xC3/0xC4) are
            present in the candidate at their evidence-bound hosts.
  NEGATIVE  exp-29 / exp-28 / exp-27 stored disassemblies must still
            REJECT all 15 sites (truncation reproduced) and contain
            none of the seven inherited slots; the exp-30 baseline
            must contain none of the sixteen 30b slots at their
            designated hosts (whole-image slot scanning has measured
            false positives on low slots 0x25/0x26/0xBC/0xBD from
            folded struct-offset code in _dkioctl/_dtrace_decode_arm,
            so host-scoped absence is the evidence, not image-wide).
  SHARED    bidirectional symbol closure plus per-function normalized
            instruction-stream equality outside the exempt set; cold
            __LINE__ shifts are exempt per-symbol with measured deltas
            bound to the order-38 patch sha; layout padding (udf trap
            words) may differ only under a pinned, evidenced rule.

Two mother defects are fixed here (design rev6.3, red-green locked in
tests/test_y35a_linked_gate_30b_normalize.py):
  1. the catch-all HEX_TOKEN.sub("ADDR") erased plain hex immediates
     (mov #0x1 == #0x2); only proven address operands are resolved;
  2. missing symbols were silently skipped (whole-function deletion
     passed rc0); symbol sets now close in both directions.
"""
import bisect
import hashlib
import os
import re
import struct
import subprocess
import sys
from pathlib import Path

WORKTREE = Path("/Users/lingion_k/unixnu-ci-package-worktree")
EXP30_DISASM = (WORKTREE /
                "evidence/gates/2026-12-10T0015Z-exp30/linked-gate-candidate.disasm")
EXP29_DISASM = Path("/private/tmp/exp29-27132c2-kernel.disasm")
EXP28_DISASM = Path("/private/tmp/exp28-ac3bd64-kernel.disasm")
EXP27_DISASM = Path("/private/tmp/exp27-c77051a-kernel.disasm")

HDR = re.compile(r"^([0-9a-f]+) <(.+)>:$")
INS = re.compile(r"^[0-9a-f]+: (?:[0-9a-f]{2} )+\s*\t(\w+)\s*(.*)$")
ADDR_HEX = re.compile(r"0x[0-9a-f]+")
SYM_REF = re.compile(r"<([^>+]*)(?:\+0x[0-9a-f]+)?>")
IMM = re.compile(r"#(0x[0-9a-f]+|\d+)")
SYSOPS = ("msr", "mrs", "isb", "dsb")

B = ("isb", None)
DISHST = ("dsb", "ishst")
DSBSY = ("dsb", "sy")
MRS_CNTVCT = ("mrs", r"^x\d+, CNTVCT_EL0$")
MSR_SGI1R = ("msr", r"^ICC_SGI1R_EL1, x\d+$")

ENABLE_GIC = "__ZN6ArmCpu9enableGicEv"
INTERRUPT = "__ZN6ArmCpu9interruptEv"
SIGNAL_CPU = "__ZN6ArmCpu9signalCPUEP5IOCPU"
SELFPROBE = "_armcpu_sgi_selfprobe"
IPI_SELFTEST = "_armcpu_ipi_selftest"
QUIESCE = "__ZN6ArmCpu10quiesceCPUEv"

# The 15 semicolon-fix sites (patch line numbers from commit a83aca7).
# Each expectation is a contiguous run of (op, args-pattern); None args
# means any operand. Patterns match llvm-objdump printing observed in the
# exp-29 disassembly (sysreg names uppercase, immediates decimal).
SITES = [
    ("gic-v1:426", ENABLE_GIC, [("msr", r"^ICC_SRE_EL1, x\d+$"), B]),
    ("gic-v1:443", ENABLE_GIC, [("msr", r"^ICC_IGRPEN1_EL1, x\d+$"), DSBSY, B]),
    ("gic-v1:611", INTERRUPT, [("msr", r"^ICC_EOIR1_EL1, x\d+$"), B]),
    ("gic-v1:635", SIGNAL_CPU, [DISHST, MSR_SGI1R, B]),
    ("gic-v1:686", SELFPROBE, [("mrs", r"^x\d+, DAIF$"), ("msr", r"^DAIFSet, #2$"), B]),
    ("gic-v1:699", SELFPROBE, [DISHST, B, MRS_CNTVCT, B]),
    ("gic-v1:700", SELFPROBE, [MSR_SGI1R, B, MRS_CNTVCT]),
    ("gic-v1:710", SELFPROBE, [("msr", r"^ICC_EOIR1_EL1, x\d+$"), B]),
    ("gic-v1:713", SELFPROBE, [DISHST, ("msr", r"^ICC_SGI0R_EL1, x\d+$"), B]),
    ("gic-v1:722", SELFPROBE, [("msr", r"^ICC_EOIR0_EL1, x\d+$"), B]),
    ("gic-v1:728", SELFPROBE, [B, MRS_CNTVCT, B,
                               ("mrs", r"^x\d+, ICC_PMR_EL1$"), B, MRS_CNTVCT]),
    ("gic-v1:731", SELFPROBE, [("msr", r"^DAIF, x\d+$"), B]),
    ("gic-v1:747", IPI_SELFTEST, [DISHST, MSR_SGI1R, B]),
    ("gic-v1:764", QUIESCE, [("msr", r"^ICC_IGRPEN1_EL1, x\d+$"), DSBSY, B]),
    ("0004:9", SELFPROBE, [MSR_SGI1R, B, MRS_CNTVCT]),
]

FIX_FUNCS = {sym for _, sym, _ in SITES}
# Functions directly instrumented by order 35 / order 38 (symbol names
# verified in the stored disassemblies; counter()/deadline_to_decrementer
# may inline, so inherited-slot presence is checked image-wide).
INSTR_FUNCS = {
    INTERRUPT, SIGNAL_CPU,
    "__ZN6ArmCpu17enableCPUTimeBaseEb",
    "_rtclock_intr",
    # order-38 newly instrumented hosts (measured slot hosts, round 1):
    "_lck_mtx_sleep_deadline", "_timer_intr", "_timer_resync_deadlines",
}
# Y35A_EXP30_DEC wraps both return paths of deadline_to_decrementer().
# MEASURED against the exp-30 baseline (round-2 disasm evidence, dual-
# source recomputed): in the 30b candidate only _setPop and _SetIdlePop
# still inline the DEC macro (0x6B in BOTH images, buckets 0x83/84/85
# candidate-only); _ClearIdlePop compiles to a stub of 16 instructions:
# a 15-insn body (including the operand-less early-exit `ret` on the cbz
# paths) plus one tail branch `b <_setPop>` (its baseline inlined copy
# carried 0x6B), and the
# candidate _rtclock_intr no longer inlines 0x6B (baseline did). The
# design's original "0x6B in all three hosts in both images" wording is
# superseded by this measurement; dec_host_check() locks the measured
# shape and the exemption stays evidence-bound.
DEC_HOSTS = ("_setPop", "_ClearIdlePop", "_SetIdlePop")
INSTR_FUNCS |= set(DEC_HOSTS)

# Slot evidence groups, MEASURED directions (round-1 scan == 18778
# corrected table == 58622 independent recomputation):
#   INHERITED: the seven exp-30 slots, present in BOTH images.
#   CAND_ONLY: twelve 30b slots, candidate present image-wide, baseline
#              absent IMAGE-WIDE.
#   HOST_SCOPED: four low slots whose baseline image DOES contain them
#              via measured false positives (folded struct-offset code
#              in _dkioctl / _dtrace_decode_arm); their evidence is
#              host-scoped: present at every designated candidate host,
#              absent at those hosts in the baseline, and the measured
#              baseline image-wide presence itself is asserted (a
#              baseline lacking it is not the pinned exp-30 artifact).
#   ABSENT: 0xC0 was considered and NOT used; absent in BOTH images.
INHERITED_SLOTS = (0x61, 0x62, 0x63, 0x64, 0x69, 0x6A, 0x6B)
CAND_ONLY_SLOTS = (0x4D, 0x4E, 0x4F, 0x83, 0x84, 0x85,
                   0x87, 0xBE, 0xBF, 0xC1, 0xC3, 0xC4)
HOST_SCOPED_SLOTS = (0xBC, 0xBD, 0x26, 0x25)
NEW_SLOTS = (0x4D, 0x4E, 0x4F, 0x83, 0x84, 0x85, 0x87,
             0xBC, 0xBD, 0x26, 0xBE, 0xBF, 0x25, 0xC1,
             0xC3, 0xC4)
ABSENT_SLOTS = (0xC0,)
# Designated evidence hosts per 30b slot (measured candidate hosts,
# false-positive hosts excluded). Every listed host must carry the slot
# in the candidate; none may carry it in the baseline.
NEW_SLOT_HOSTS = {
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
MARKER_BASE = 0xF000

# The exp-30 baseline disassembly is sha-pinned evidence; verify on every
# load so a drifted or swapped file fails instead of silently rebasing
# the comparison. Comparing the candidate against itself must also fail
# (same-sha check in main), closing the self-comparison loophole.
EXP30_DISASM_SHA256 = \
    "71c7849af13f860aebc6a64324d18d2796f9faed08d67916b181aeb3c699e7f2"


def check_baseline_sha(path):
    digest = hashlib.sha256(Path(path).read_bytes()).hexdigest()
    assert digest == EXP30_DISASM_SHA256, \
        "exp-30 baseline disasm sha drift: %s != %s" % (
            digest, EXP30_DISASM_SHA256)


# The three negative disassemblies are the entire falsification evidence
# for slot-uniqueness ("not a codegen false positive"). They are sha-
# pinned the same way as the baseline: a swapped or drifted file aborts
# the gate, never silently rebases the negatives.
NEGATIVE_DISASM_SHA256 = {
    "exp29":
        "cd313a41dcc7ae46fa8ddf340b16b3493eaa583701357adc6c8567bce2680797",
    "exp28":
        "6b2c1d0f9679a629c86d559eba0d3fa3026438a238fb673588ef45e1ec9d8693",
    "exp27":
        "899aef6fb0ccecaa13b6876e364a5d1f98fc3ac4b863b4d646b269022aa89e61",
}


def check_negative_sha(name, path):
    p = Path(path)
    assert p.is_file(), "negative disasm missing: %s" % path
    digest = hashlib.sha256(p.read_bytes()).hexdigest()
    expect = NEGATIVE_DISASM_SHA256[name]
    assert digest == expect, \
        "%s negative disasm sha drift: %s != %s" % (name, digest, expect)


def parse_functions(path):
    """Return {symbol: [(op, args), ...]} for one objdump -d file."""
    funcs = {}
    cur = None
    with open(path, errors="replace") as fh:
        for line in fh:
            m = HDR.match(line)
            if m:
                cur = m.group(2)
                funcs.setdefault(cur, [])
                continue
            if cur is None:
                continue
            mi = INS.match(line)
            if mi:
                funcs[cur].append((mi.group(1), mi.group(2).strip()))
    return funcs


def sys_sequence(insns):
    return [(op, args) for op, args in insns if op in SYSOPS]


def find_contiguous(seq, expect):
    """Contiguous window match; return start index or None."""
    n, k = len(seq), len(expect)
    for start in range(n - k + 1):
        ok = True
        for j, (op, pat) in enumerate(expect):
            s_op, s_args = seq[start + j]
            if s_op != op or (pat is not None and not re.match(pat, s_args)):
                ok = False
                break
        if ok:
            return start
    return None


INS_ADDR = re.compile(r"^([0-9a-f]+): (?:[0-9a-f]{2} )+\s*\t(\w+)\s*(.*)$")
BRANCH_OPS = {"b", "bl", "cbz", "cbnz", "tbz", "tbnz", "br", "blr"}
MEM_OPS = ("ldr", "ldrb", "ldrh", "ldrsw", "ldrsb", "ldrsh",
           "str", "strb", "strh", "ldur", "stur")
HEX_TOKEN = re.compile(r"0x[0-9a-f]+")
ANNOT = re.compile(r"<[^>]*>")


def parse_rich(path):
    """Return {symbol: [(insn_addr, op, args), ...]} keeping addresses."""
    funcs = {}
    cur = None
    with open(path, errors="replace") as fh:
        for line in fh:
            m = HDR.match(line)
            if m:
                cur = m.group(2)
                funcs.setdefault(cur, [])
                continue
            if cur is None:
                continue
            mi = INS_ADDR.match(line)
            if mi:
                funcs[cur].append((int(mi.group(1), 16),
                                   mi.group(2), mi.group(3).strip()))
    return funcs


def plain(rich):
    return {sym: [(op, args) for _, op, args in ins]
            for sym, ins in rich.items()}


INS_BYTES = re.compile(
    r"^([0-9a-f]+): ((?:[0-9a-f]{2} )+)\s*\t(\w+)\s*(.*)$")


def parse_bytes(path):
    """Return {symbol: [(insn_addr, raw_bytes, op, args), ...]}.

    Used for the raw-identity pre-check: seven functions
    (_lz4_decode_asm, _lz4_encode_2gb, _WKdm_compress_4k, fleh_irq_sp1,
    fleh_fiq_sp1, rwlock_count_notzero, _set_tcr) are byte-identical
    between the two images, but their adr/ldr-literal operands point at
    mid-text constant pools (or dead fill / misdecoded data words) whose
    nearest-symbol annotations drift with layout. Identical raw bytes
    are strong evidence, NOT a free pass: any normalized difference must
    be classified benign by raw_diff_benign (finding 39).
    """
    funcs = {}
    cur = None
    with open(path, errors="replace") as fh:
        for line in fh:
            m = HDR.match(line)
            if m:
                cur = m.group(2)
                funcs.setdefault(cur, [])
                continue
            if cur is None:
                continue
            mi = INS_BYTES.match(line)
            if mi:
                funcs[cur].append((
                    int(mi.group(1), 16),
                    bytes(int(x, 16) for x in mi.group(2).split()),
                    mi.group(3), mi.group(4).strip()))
    return funcs


def raw_identical(rb, rc):
    """True iff both streams are nonempty and every instruction word is
    byte-identical. Instruction addresses may drift (whole-function
    relocation, e.g. _pty_init moved +0x190 by upstream instrumentation):
    PC-relative operands encode the same displacement in identical
    bytes, so identical words at uniformly shifted addresses are the
    same code. Any byte change anywhere fails the check.

    Raw identity alone does NOT pass a function whose normalized streams
    differ: identical words at shifted addresses can resolve to genuinely
    different referents (storage-audit finding 39). Every differing
    normalized row must be classified benign by raw_diff_benign()."""
    if not rb or not rc or len(rb) != len(rc):
        return False
    return all(wb == wc for (_, wb, _, _), (_, wc, _, _) in zip(rb, rc))


# Evidence-bound misdecode exemption (storage-audit finding 39, class b2).
# Measured on the pinned exp-30 baseline / 30b candidate pair: two data
# words inside _lz4_decode_asm's own literal pool are linearly
# misdisassembled as instructions whose resolved targets ride the
# function's +0xc0 relocation. Keyed by (symbol, offset from function
# start, raw word hex) — offsets are relocation-stable, words are
# byte-identity-checked by raw_identical. The target delta must STILL
# equal the measured function shift mechanically; a key hit with a
# different delta is a real difference and fails. main() asserts every
# pinned entry actually fired (stale entry = evidence drift, not a pass),
# same discipline as cold_shift_exempt().
MISDECODE_EXEMPT = {
    ("_lz4_decode_asm", 0x404, "101e1e1c"),
    ("_lz4_decode_asm", 0x408, "101b1e16"),
}

DEAD_FILL_WORD = 0x90909090

# 58622 b4 adjudication C: gap-island rows are proven against BOTH real
# machos; the baseline macho identity is pinned here and named in the
# report header. Missing file or drifted sha with island rows present
# is fail-closed (raise), never a silent downgrade to disasm-only.
BASELINE_MACHO_SHA256 = (
    "eb1c6a3fe29ec73c94ba63a676636f34d875dc36da6c7a2a278c714a8dabd08c")

# Measured island rows (three-way census, b4-summary.txt): keyed by
# (caller symbol, normalized row index, baseline target hex, candidate
# target hex). main() asserts fired == pinned, same discipline as
# cold_shift_exempt().
ISLAND_ROWS_PINNED = {
    ("_bsd_init", 637, "0xfffffff007701e4c", "0xfffffff007701f4c"),
    ("_bsd_init", 638, "0xfffffff0077016b0", "0xfffffff0077017b0"),
    ("_kdp_ml_enter_debugger_wrapper", 0,
     "0xfffffff007261d30", "0xfffffff007261e24"),
}


def _branch_target_from_word(addr, word):
    """Decode a branch target from the raw instruction word (never from
    the printed annotation): b/bl imm26, b.cond/cbz/cbnz imm19,
    tbz/tbnz imm14. Returns None for non-immediate branches."""
    w = int.from_bytes(word, "little")
    if w & 0x7C000000 == 0x14000000:            # b / bl imm26
        imm = w & 0x03FFFFFF
        if imm & 0x02000000:
            imm -= 0x04000000
        return addr + imm * 4
    if (w & 0xFF000010 == 0x54000000            # b.cond imm19
            or w & 0x7E000000 == 0x34000000):   # cbz / cbnz imm19
        imm = (w >> 5) & 0x7FFFF
        if imm & 0x40000:
            imm -= 0x80000
        return addr + imm * 4
    if w & 0x7E000000 == 0x36000000:            # tbz / tbnz imm14
        imm = (w >> 5) & 0x3FFF
        if imm & 0x2000:
            imm -= 0x4000
        return addr + imm * 4
    return None


def _adrp_page_from_word(addr, word):
    w = int.from_bytes(word, "little")
    imm = ((w >> 5) & 0x7FFFF) << 2 | ((w >> 29) & 3)
    if imm & 0x100000:
        imm -= 0x200000
    return (addr & ~0xFFF) + imm * 4096


def _unconditional_transfer(word):
    w = int.from_bytes(word, "little")
    return (w & 0xFC000000 == 0x14000000        # b imm26
            or w == 0xD65F03C0)                 # ret


def _resolved_abs(stream, i):
    """Recompute the absolute referent of a source instruction from its
    PRINTED operands (raw 4-tuple stream). adr: addr + decimal disp;
    adrp: printed page (+ lo12 when paired with add/mem); ldr-literal
    and branches: the printed target hex (never a '#' immediate).
    Returns None when the instruction carries no address operand."""
    addr, _word, op, args = stream[i]
    if op == "adr":
        m = re.search(r"#(-?\d+)", args)
        return addr + int(m.group(1)) if m else None
    if op == "adrp":
        page = int(HEX_TOKEN.search(args).group(), 16)
        ins3 = [(a, o, g) for a, _, o, g in stream]
        cons = _adrp_consumer(ins3, i, args.split(",")[0].strip())
        if cons and cons[1] in ("add", "mem"):
            return page + cons[2]
        return page
    if op in BRANCH_OPS:
        m = re.search(r"(?<!#)0x[0-9a-f]+", args)
        return int(m.group(), 16) if m else None
    m = HEX_TOKEN.search(args)
    return int(m.group(), 16) if m else None


def _run_slice(stream, a, b):
    """Raw 4-tuples of one stream whose addresses lie in [a, b)."""
    return [t for t in stream if a <= t[0] < b]


def _target_func_shift(img_b, img_c, bytes_b, bytes_c, tb, tc):
    """Own relocation of the run a run-internal branch targets: both
    decoded targets must fall in runs of the SAME symbol, and the shift
    is the CONTAINING RUN's start difference (58622 b4 adjudication B:
    multi-run scatter blocks — _re_queue_tail, _lck_grp_spin_update_spin,
    _priority_queue_remove — have stationary block bases while later
    runs relocate; the block-base anchor misjudged 2722+506 rows in the
    v3 census, the run anchor resolves all of them). The target
    function's CONTENT legality is not re-verified here — the main
    SHARED loop covers every shared function (non-recursive adjudicated
    form). None when either target has no containing run or the symbols
    differ."""
    rb_run = img_b.containing_run(tb)
    rc_run = img_c.containing_run(tc)
    if rb_run is None or rc_run is None:
        return None
    if rb_run[3] != rc_run[3]:
        return None
    return rc_run[1] - rb_run[1]


def _relocated_run_proof(img_b, img_c, bytes_b, bytes_c, tb, tc, delta):
    """b3 proof (58622-adjudicated revised criterion, measured over the
    15 distinct target runs of the 62 cold functions): both branch
    targets fall in runs of the SAME symbol, equal run span, run start
    drift == delta, equal intra-run offset, uniform sub-stream address
    drift == delta, and per-word equality where a differing word must
    be a PC-relative branch whose decoded absolute targets are either
    bit-identical (pure re-encoding) or differ by exactly the TARGET
    FUNCTION's own first-address shift (measured: bl _kernel_debug
    rides +0xf4 while the outlined run rides +0x100). Non-branch word
    differences are real code changes and fail. Returns
    (symbol, run_a, run_c_a) or None."""
    rb_run = img_b.containing_run(tb)
    rc_run = img_c.containing_run(tc)
    if rb_run is None or rc_run is None:
        return None
    span_b, a_b, base_b, sym_b = rb_run
    span_c, a_c, base_c, sym_c = rc_run
    if sym_b != sym_c or span_b != span_c:
        return None
    if tb - a_b != tc - a_c:
        return None
    if a_c - a_b != delta:
        return None
    sub_b = _run_slice(bytes_b[sym_b], a_b, a_b + span_b)
    sub_c = _run_slice(bytes_c[sym_c], a_c, a_c + span_c)
    if len(sub_b) != len(sub_c):
        return None
    if {ac - ab for (ab, _, _, _), (ac, _, _, _) in zip(sub_b, sub_c)} \
            != {delta}:
        return None
    for (ab, wb, op_b, _), (ac, wc, op_c, _) in zip(sub_b, sub_c):
        t_b = _branch_target_from_word(ab, wb)
        t_c = _branch_target_from_word(ac, wc)
        if t_b is None or t_c is None:
            # non-branch (or register branch): bytes must be identical
            if wb != wc or op_b != op_c:
                return None
            continue
        # branch words are checked even when the WORDS are identical:
        # an identical imm26 inside a shifted run rides the run shift,
        # which is benign only when it equals the target function's own
        # relocation (a stationary or differently-shifted target is a
        # real referent change invisible at the word level)
        if t_b == t_c:
            continue
        own = _target_func_shift(img_b, img_c, bytes_b, bytes_c, t_b, t_c)
        if own is None or t_c - t_b != own:
            return None
    return (sym_b, a_b, a_c)


def _func_extent(stream, img, sym=None):
    """The function's own layout slot: [first insn, next parsed run's
    first insn). The trailing literal pool after the last decoded word
    (objdump prints no pool rows) is part of the slot — measured
    _lz4_encode_2gb: adr target == last insn + 4, next symbol _ovbcopy
    bounds it. Same rule both images. Runs of the function's OWN block
    (multi-run scatter) are skipped by symbol identity so the slot is
    not truncated at the function's own next run. Without an Image the
    extent falls back to [first, last + 4) (no pool evidence). Used for
    adr/ldr-literal pool rows ONLY; branch rows keep the strict
    [first, last + 4) interval (58622 b4 adjudication item 6)."""
    lo = stream[0][0]
    hi = stream[-1][0] + 4
    if img is None:
        return (lo, hi)
    i = bisect.bisect_right(img.addrs, stream[-1][0])
    while i < len(img.starts):
        a, b, base, s = img.starts[i]
        if a >= hi and s != sym:
            return (lo, a)
        i += 1
    return (lo, hi)


def raw_diff_benign(sym, rb, rc, nb, nc, mb, mc,
                    img_b=None, img_c=None, bytes_b=None, bytes_c=None):
    """Classify every differing normalized row of a raw-identical
    function pair. Returns [(row_index, class, evidence)] or raises
    AssertionError on the first non-benign row.

    Precondition: raw_identical(rb, rc) is True, so the word streams and
    the normalize merge structure are positionally identical and the
    meta (source instruction indices) align row-for-row. Classes
    (three-way adjudicated over the measured 7-function / 11-pair set):
      a  — zero shift, absolute targets bit-identical, only the resolved
           symbol name drifted;
      b1 — uniform shift, target delta == shift, BOTH targets inside the
           function's own extent (self literal pool included); external
           referents riding the shift are real changes and fail;
      b2 — pinned MISDECODE_EXEMPT key hit AND target delta == shift;
      c  — dead 0x90909090 fill (backward walk over consecutive fill
           words reaches an unconditional b/ret, no branch in the
           function targets the word's address), adrp page recomputed
           from the raw word equals the printed page, page delta equals
           the page-aligned address delta."""
    assert len(nb) == len(nc) and len(mb) == len(mc), \
        "raw-identical pair %s: normalized structure diverged" % sym
    deltas = {ac - ab for (ab, _, _, _), (ac, _, _, _) in zip(rb, rc)}
    assert len(deltas) == 1, \
        "raw-identical pair %s: non-uniform address drift %r" % (sym, deltas)
    delta = deltas.pop()
    # strict interval for branch rows; layout slot (trailing literal
    # pool included) for adr/ldr-literal pool rows only — a target that
    # falls inside ANY parsed run is never excused via the pool gap
    ext_b = (rb[0][0], rb[-1][0] + 4)
    ext_c = (rc[0][0], rc[-1][0] + 4)
    pool_b = _func_extent(rb, img_b, sym)
    pool_c = _func_extent(rc, img_c, sym)
    branch_targets_b = {t for a, w, _, _ in rb
                        if (t := _branch_target_from_word(a, w)) is not None}
    branch_targets_c = {t for a, w, _, _ in rc
                        if (t := _branch_target_from_word(a, w)) is not None}
    classes = []
    for k, (row_b, row_c) in enumerate(zip(nb, nc)):
        if row_b == row_c:
            continue
        op_b, args_b = row_b
        op_c, args_c = row_c
        assert op_b == op_c, \
            "raw-diff %s row %d: opcode differs %s/%s" % (sym, k, op_b, op_c)
        i_b, i_c = mb[k], mc[k]
        ab, wb, src_op_b, _ = rb[i_b]
        ac, wc, _, _ = rc[i_c]
        # absolute referents recomputed from the SOURCE instruction on
        # each side (the normalized text may carry a drifted symbol
        # name; the name never participates in equality)
        target_b = _resolved_abs(rb, i_b)
        target_c = _resolved_abs(rc, i_c)
        assert isinstance(target_b, int) and isinstance(target_c, int), \
            "raw-diff %s row %d: non-address difference %r/%r" % (
                sym, k, row_b, row_c)
        # everything except the target token must be verbatim-equal;
        # '#' immediates (bit indices) are NOT address tokens
        skel_b = re.sub(r"(?<!#)0x[0-9a-f]+", "",
                        ANNOT.sub("", args_b)).strip()
        skel_c = re.sub(r"(?<!#)0x[0-9a-f]+", "",
                        ANNOT.sub("", args_c)).strip()
        assert skel_b == skel_c, \
            "raw-diff %s row %d: non-target operand differs" % (sym, k)
        d = target_c - target_b
        if delta == 0 and d == 0:
            classes.append((k, "a", (hex(target_b),)))
            continue
        key = (sym, ab - rb[0][0], wb.hex())
        if delta != 0 and d == delta and key in MISDECODE_EXEMPT:
            classes.append((k, "b2", key))
            continue
        if delta != 0 and d == delta:
            strict = (ext_b[0] <= target_b < ext_b[1]
                      and ext_c[0] <= target_c < ext_c[1])
            pool = False
            if (not strict and src_op_b in ("adr", "adrp") + MEM_OPS
                    and img_b is not None and img_c is not None):
                # trailing/interior self literal pool: target beyond the
                # last decoded word but inside the function's layout
                # slot, and NOT inside any parsed run on either side
                pool = (pool_b[0] <= target_b < pool_b[1]
                        and pool_c[0] <= target_c < pool_c[1]
                        and img_b.containing_run(target_b) is None
                        and img_c.containing_run(target_c) is None)
            if strict or pool:
                classes.append((k, "b1", (hex(target_b), hex(target_c))))
                continue
        if (delta != 0 and d == delta
                and _branch_target_from_word(ab, wb) == target_b
                and _branch_target_from_word(ac, wc) == target_c
                and img_b is not None and img_c is not None
                and bytes_b is not None and bytes_c is not None):
            proof = _relocated_run_proof(img_b, img_c, bytes_b, bytes_c,
                                         target_b, target_c, delta)
            if proof is not None:
                classes.append((k, "b3", proof))
                continue
        if (op_b == "adrp" and wb == DEAD_FILL_WORD.to_bytes(4, "little")
                and wc == wb):
            page_b = _adrp_page_from_word(ab, wb)
            page_c = _adrp_page_from_word(ac, wc)
            # the raw-word page is the authority; the SOURCE print must
            # agree with it (the normalized row may carry a symbol
            # string when the page falls in a run interval)
            pb_print = HEX_TOKEN.search(rb[i_b][3])
            pc_print = HEX_TOKEN.search(rc[i_c][3])
            assert pb_print and pc_print \
                and int(pb_print.group(), 16) == page_b \
                and int(pc_print.group(), 16) == page_c, \
                "raw-diff %s row %d: printed adrp page != raw-word page" % (sym, k)
            assert page_c - page_b == (ac & ~0xFFF) - (ab & ~0xFFF), \
                "raw-diff %s row %d: page delta != aligned address delta" % (sym, k)
            assert ab not in branch_targets_b and ac not in branch_targets_c, \
                "raw-diff %s row %d: fill word is a branch target (reachable)" % (sym, k)
            j = i_b - 1
            while j >= 0 and rb[j][1] == DEAD_FILL_WORD.to_bytes(4, "little"):
                assert rb[j][0] not in branch_targets_b, \
                    "raw-diff %s: reachable fill in backward walk" % sym
                j -= 1
            assert j >= 0 and _unconditional_transfer(rb[j][1]), \
                "raw-diff %s row %d: fill not preceded by unconditional b/ret" % (sym, k)
            classes.append((k, "c", (hex(page_b), hex(page_c))))
            continue
        raise AssertionError(
            "raw-diff %s row %d: unclassified referent change %r -> %r"
            % (sym, k, row_b, row_c))
    assert classes, "raw_diff_benign called on identical streams"
    return classes


def _macho_word_reader(path):
    """Word reader over a macho's LC_SEGMENT_64 mappings (the census
    recipe): returns raw 4-byte little-endian words by vmaddr, or None
    outside any mapped file-backed segment. __TEXT_EXEC covers islands
    objdump never prints (initcode after the last __text symbol)."""
    data = Path(path).read_bytes()
    ncmds, = struct.unpack_from("<I", data, 16)
    off = 32
    segs = []
    for _ in range(ncmds):
        cmd, size = struct.unpack_from("<II", data, off)
        if cmd == 0x19:
            vmaddr, vmsize, fileoff, filesize = struct.unpack_from(
                "<QQQQ", data, off + 24)
            segs.append((vmaddr, fileoff, filesize))
        off += size

    def word(addr):
        for v, f, fs in segs:
            if v <= addr < v + fs - 3:
                fo = f + (addr - v)
                return data[fo:fo + 4]
        return None
    return word


def _adr_displacement_from_word(addr, word):
    """adr: op bit 31 == 0, bit 24 == 0; returns the absolute target."""
    w = int.from_bytes(word, "little")
    if w & 0x9F000000 == 0x10000000:
        imm = ((w >> 5) & 0x7FFFF) << 2 | ((w >> 29) & 3)
        if imm & 0x100000:
            imm -= 0x200000
        return addr + imm
    return None


def _ldrlit_target_from_word(addr, word):
    """ldr/ldrsw literal (imm19): opc 01/10/11 with V=0, or PRFM/V=1
    variants are excluded to the two integer load forms."""
    w = int.from_bytes(word, "little")
    if w & 0x3B000000 == 0x18000000:            # ldr literal (32/64)
        imm = (w >> 5) & 0x7FFFF
        if imm & 0x40000:
            imm -= 0x80000
        return addr + imm * 4
    if w & 0xFF000000 == 0x98000000:            # ldrsw literal
        imm = (w >> 5) & 0x7FFFF
        if imm & 0x40000:
            imm -= 0x80000
        return addr + imm * 4
    return None


def _add_imm_from_word(word):
    """add xd, xn, #imm12 (64-bit, no shift): returns (rd, rn, imm) or
    None. Used only to pair an adrp with its lo12 consumer."""
    w = int.from_bytes(word, "little")
    if w & 0xFFC00000 == 0x91000000:
        return (w & 0x1F, (w >> 5) & 0x1F, (w >> 10) & 0xFFF)
    return None


def island_proof(img_b, img_c, bytes_b, bytes_c, tb, tc, d,
                 read_b, read_c):
    """Prove a branch target landing in an inter-run gap is a relocated
    branch island (58622 b4 adjudication C, REVISED closure rules):

      - anchor: the gap follows the SAME previous-run symbol on both
        sides, that run's start delta == d, and the island start equals
        the previous run's end on both sides (island rides the previous
        run's relocation).
      - reachability is a transitive-closure worklist seeded at the
        branch target, NOT a first-termination walk: every decoded
        branch target inside the gap is enqueued (including the
        terminating b's own target); bound 8192 words.
      - EVERY PC-relative word (adrp with its add/mem consumer, adr,
        ldr-literal), identical bytes or not, has its absolute referent
        recomputed on both sides and must satisfy one of: delta == 0;
        delta == d with both referents inside the gap (joined into the
        closure); delta == the referent's own containing-run start
        shift (same symbol both sides).
      - all other words must be bit-identical.
      - readers over BOTH real machos are mandatory; a missing reader
        or unreadable word is fail-closed.

    Returns (prev_symbol, n_words, hex(tb), hex(tc)) or None."""
    if read_b is None or read_c is None or d == 0:
        return None
    rb_run = img_b.containing_run(tb)
    rc_run = img_c.containing_run(tc)
    if rb_run is not None or rc_run is not None:
        return None                             # not a gap target
    ib = bisect.bisect_right(img_b.addrs, tb)
    ic = bisect.bisect_right(img_c.addrs, tc)
    if ib == 0 or ic == 0:
        return None
    prev_b = img_b.starts[ib - 1]
    prev_c = img_c.starts[ic - 1]
    if prev_b[3] != prev_c[3]:
        return None
    if prev_c[1] - prev_b[1] != d:
        return None
    # island start == previous run END on both sides (starts tuple
    # stores the right-open boundary), same intra-gap offset. Measured
    # _bsd_init row 637 targets the SECOND island in the gap (after
    # _memorystatus_init's code), not the first byte — the anchor is
    # the previous run's relocation plus an equal offset into the gap.
    if tb < prev_b[1] or tc < prev_c[1]:
        return None
    if tb - prev_b[1] != tc - prev_c[1]:
        return None
    lim_b = img_b.starts[ib][0] if ib < len(img_b.starts) else tb + 0x4000
    lim_c = img_c.starts[ic][0] if ic < len(img_c.starts) else tc + 0x4000

    def in_gap_b(a):
        return prev_b[1] <= a < lim_b

    def in_gap_c(a):
        return prev_c[1] <= a < lim_c

    def prove_referent(ab, ac, ref_b, ref_c):
        dd = ref_c - ref_b
        if dd == 0:
            return None                         # nothing to enqueue
        if dd == d and in_gap_b(ref_b) and in_gap_c(ref_c):
            return (ref_b, ref_c)               # in-island: join closure
        rb_r = img_b.containing_run(ref_b)
        rc_r = img_c.containing_run(ref_c)
        if rb_r is not None and rc_r is not None \
                and rb_r[3] == rc_r[3] \
                and ref_b - rb_r[1] == ref_c - rc_r[1] \
                and rc_r[1] - rb_r[1] == dd:
            return None
        raise AssertionError(
            "island %s: unproven referent %s -> %s (delta %s)"
            % (prev_b[3], hex(ref_b), hex(ref_c), hex(dd)))

    def is_terminator(w):
        v = int.from_bytes(w, "little")
        return (v == 0xD65F03C0                 # ret
                or v == 0xE7FFDEFE              # xnu udf trap
                or v & 0xFFE0001F == 0xD4200000  # brk
                or v == 0xD4400000)             # hlt

    work = [(tb, tc)]
    seen = set()
    covered = set()
    while work:
        ab, ac = work.pop()
        if (ab, ac) in seen:
            continue
        seen.add((ab, ac))
        if len(seen) > 8192:
            return None
        if not (in_gap_b(ab) and in_gap_c(ac)):
            raise AssertionError(
                "island %s: closure escaped gap at %s/%s"
                % (prev_b[3], hex(ab), hex(ac)))
        if ac - ab != d:
            return None
        wb, wc = read_b(ab), read_c(ac)
        if wb is None or wc is None:
            return None                         # unreadable: fail-closed
        if (ab, ac) in covered:
            # add consumer of an already-proven adrp pair: its lo12
            # may re-encode with the page split; the combined referent
            # was proven at the adrp. Control flow still continues.
            work.append((ab + 4, ac + 4))
            continue
        fallthrough = True
        t_b = _branch_target_from_word(ab, wb)
        t_c = _branch_target_from_word(ac, wc)
        if t_b is not None and t_c is not None:
            wbi = int.from_bytes(wb, "little")
            # only unconditional b terminates linear flow; bl RETURNS
            # (fallthrough stays reachable — 58622 C revision, form 3)
            if wbi & 0xFC000000 == 0x14000000:
                fallthrough = False
            dd = t_c - t_b
            if dd != 0:
                if dd == d and in_gap_b(t_b) and in_gap_c(t_c):
                    work.append((t_b, t_c))     # includes terminator b
                else:
                    rb_r = img_b.containing_run(t_b)
                    rc_r = img_c.containing_run(t_c)
                    if not (rb_r is not None and rc_r is not None
                            and rb_r[3] == rc_r[3]
                            and t_b - rb_r[1] == t_c - rc_r[1]
                            and rc_r[1] - rb_r[1] == dd):
                        return None
        elif t_b is not None or t_c is not None:
            return None                         # branch/non-branch mismatch
        else:
            wbi = int.from_bytes(wb, "little")
            wci = int.from_bytes(wc, "little")
            if is_terminator(wb):
                if wb != wc:
                    return None
                fallthrough = False
            elif wbi & 0x9F000000 == 0x90000000 \
                    and wci & 0x9F000000 == 0x90000000:
                # adrp: pair with its add consumer within 6 words and
                # prove the combined absolute referent even when bytes
                # are identical (58622 C revision, form 2)
                rd_b, rd_c = wbi & 0x1F, wci & 0x1F
                if rd_b != rd_c:
                    return None
                page_b = _adrp_page_from_word(ab, wb)
                page_c = _adrp_page_from_word(ac, wc)
                ref_b, ref_c = page_b, page_c
                for j in range(1, 7):
                    cb, cc = read_b(ab + 4 * j), read_c(ac + 4 * j)
                    if cb is None or cc is None:
                        break
                    add_b = _add_imm_from_word(cb)
                    add_c = _add_imm_from_word(cc)
                    if add_b and add_c and add_b[1] == rd_b \
                            and add_c[1] == rd_c:
                        # linker-interchangeable lo12 split: the add
                        # word may re-encode when the page crosses a
                        # 4KB boundary (measured freeze_init pair
                        # 0x503d91 -> 0x012001... imm 0xF44 -> 0x48 with
                        # page +0x1000); the COMBINED absolute referent
                        # is the authority, the add word's own bytes
                        # are covered by the closure walk anyway
                        if add_b[0] != add_c[0]:
                            return None
                        ref_b = page_b + add_b[2]
                        ref_c = page_c + add_c[2]
                        covered.add((ab + 4 * j, ac + 4 * j))
                        break
                join = prove_referent(ab, ac, ref_b, ref_c)
                if join:
                    work.append(join)
            else:
                ref_b = _adr_displacement_from_word(ab, wb)
                ref_c = _adr_displacement_from_word(ac, wc)
                if ref_b is None:
                    ref_b = _ldrlit_target_from_word(ab, wb)
                    ref_c = _ldrlit_target_from_word(ac, wc)
                if ref_b is not None and ref_c is not None:
                    join = prove_referent(ab, ac, ref_b, ref_c)
                    if join:
                        work.append(join)
                elif ref_b is not None or ref_c is not None:
                    return None
                elif wb != wc:
                    # EVERY visited non-PC-relative word is compared
                    # (58622 C revision, form 4)
                    return None
        if fallthrough:
            work.append((ab + 4, ac + 4))
    return (prev_b[3], len(seen), hex(tb), hex(tc))


def b4_diff_benign(sym, rb, rc, nb, nc, mb, mc,
                   img_b, img_c, bytes_b, bytes_c,
                   read_b=None, read_c=None):
    """Classify every differing normalized row of a NON-raw-identical
    function pair (58622 b4 adjudication A: the fix-1 exposure, 2222
    functions / 2761 rows, all branch-class). Reuses the SAME
    _relocated_run_proof as b3 — no second copy. Per row:

      - opcode equal, non-target skeleton verbatim-equal;
      - the source word decodes as a branch on BOTH sides and the
        decoded target equals the printed/resolved absolute target;
      - d = target delta != 0 (d==0 branch rows never ride b4);
      - _relocated_run_proof accepts with delta = d (the TARGET run's
        relocation; the caller's own address drift need not be
        uniform); or, for gap targets, island_proof over both machos.

    Any other differing row raises. Returns
    [(row_index, "b4"|"island", evidence)]."""
    assert len(nb) == len(nc) and len(mb) == len(mc), \
        "b4 %s: normalized structure diverged" % sym
    classes = []
    for k, (row_b, row_c) in enumerate(zip(nb, nc)):
        if row_b == row_c:
            continue
        op_b, args_b = row_b
        op_c, args_c = row_c
        assert op_b == op_c, \
            "b4 %s row %d: opcode differs %s/%s" % (sym, k, op_b, op_c)
        i_b, i_c = mb[k], mc[k]
        ab, wb, _, _ = rb[i_b]
        ac, wc, _, _ = rc[i_c]
        skel_b = re.sub(r"(?<!#)0x[0-9a-f]+", "",
                        ANNOT.sub("", args_b)).strip()
        skel_c = re.sub(r"(?<!#)0x[0-9a-f]+", "",
                        ANNOT.sub("", args_c)).strip()
        assert skel_b == skel_c, \
            "b4 %s row %d: non-target operand differs" % (sym, k)
        target_b = _resolved_abs(rb, i_b)
        target_c = _resolved_abs(rc, i_c)
        assert isinstance(target_b, int) and isinstance(target_c, int), \
            "b4 %s row %d: non-address difference %r/%r" % (
                sym, k, row_b, row_c)
        assert _branch_target_from_word(ab, wb) == target_b \
            and _branch_target_from_word(ac, wc) == target_c, \
            "b4 %s row %d: not a decoded branch row" % (sym, k)
        d = target_c - target_b
        assert d != 0, \
            "b4 %s row %d: zero-delta branch row (fail-closed)" % (sym, k)
        proof = _relocated_run_proof(img_b, img_c, bytes_b, bytes_c,
                                     target_b, target_c, d)
        if proof is not None:
            classes.append((k, "b4", proof))
            continue
        island = island_proof(img_b, img_c, bytes_b, bytes_c,
                              target_b, target_c, d, read_b, read_c)
        if island is not None:
            classes.append((k, "island", island))
            continue
        raise AssertionError(
            "b4 %s row %d: unproven branch change %s -> %s (d=%s)"
            % (sym, k, hex(target_b), hex(target_c), hex(d)))
    assert classes, "b4_diff_benign called on identical streams"
    return classes


class Image:
    """Symbol resolver over one disassembled image's function intervals."""

    def __init__(self, rich):
        self.funcs = rich
        # An objdump symbol block is not necessarily one function
        # extent: _OUTLINED_FUNCTION_* and __GLOBAL__D_a are scattered
        # blocks of hundreds of short runs interleaved with other
        # functions, spanning megabytes; _pty_get_name's block has one
        # cold-path gap. Taking first..last as the interval swallows
        # foreign territory and data (offline: __GLOBAL__D_a span
        # 0x129b34 covering the 0xfffffff0077d3000 data page). Split
        # every block into runs and index only the runs; offsets stay
        # relative to the block start, identical rule for both images.
        # Gap threshold 0x40, evidence-bound: across both images all
        # intra-function gaps (inline literal pools skipped by objdump,
        # e.g. _os_cpu_in_cksum_mbuf self-adrp into its own pool) are
        # <= 0x40 and are bridged; the only 0x44..0x100 gap (0xf0) and
        # all 585 larger gaps are block-scatter jumps and split.
        starts = []
        for sym, ins in rich.items():
            if not ins:
                continue
            base = ins[0][0]
            run_a = ins[0][0]
            prev = ins[0][0]
            for addr, _, _ in ins[1:]:
                if addr - prev > 0x40:
                    starts.append((run_a, prev + 4, base, sym))
                    run_a = addr
                prev = addr
            starts.append((run_a, prev + 4, base, sym))
        starts.sort()
        self.addrs = [a for a, _, _, _ in starts]
        self.starts = starts
        # Page-bucketed run index: every 4KB page maps to the runs
        # overlapping it — O(bucket size) per query instead of O(n).
        self.buckets = {}
        for a, b, base, sym in starts:
            for p in range(a >> 12, ((b - 1) >> 12) + 1):
                self.buckets.setdefault(p, []).append((b - a, a, base, sym))

    def containing_run(self, target):
        """The run containing target under the same smallest-span rule
        as resolve(), returned as (span, run_start, block_start, symbol)
        or None. Used by the b3 relocated-run proof."""
        best = None
        for span, a, base, sym in self.buckets.get(target >> 12, ()):
            if a <= target < a + span:
                key = (span, a, base, sym)
                if best is None or key < best:
                    best = key
        return best

    def resolve(self, target):
        """Targets inside a function's instruction interval become
        symbol+offset (layout-stable); everything else keeps its
        absolute address (data/GOT layout is identical between the two
        images, verified offline). Interval containment — not a global
        text_hi watermark — is required: stray high-address symbols
        (e.g. __info at 0xfffffff0077fc000) would otherwise swallow the
        data region around 0xfffffff0077d3000 and misresolve constant
        loads in _arm_vm_init as drifting text symbols.

        A target can sit exactly on the right-open boundary of the
        latest-starting run while an earlier run of another symbol
        truly contains it (_pty_init lea into _pty_get_name's second
        run past the end of _pty_get_ioctl). Rule, identical for both
        images: among ALL containing runs pick the smallest span, ties
        broken by (run start, block start, symbol); the offset is
        relative to the symbol block's first instruction."""
        best = None
        for span, a, base, sym in self.buckets.get(target >> 12, ()):
            if a <= target < a + span:
                key = (span, a, base, sym)
                if best is None or key < best:
                    best = key
        if best is not None:
            _, _, base, sym = best
            return "<%s+0x%x>" % (sym, target - base)
        return "0x%x" % target


def _adrp_consumer(ins, i, rd):
    """Find the instruction consuming adrp dest rd within 6 insns.
    Returns (index, kind, imm) or None. kinds: add / mem / clobbered."""
    for j in range(i + 1, min(i + 7, len(ins))):
        _, o2, g2 = ins[j]
        toks = [t.strip() for t in g2.split(",")]
        if o2 == "add" and len(toks) >= 3 and toks[1] == rd \
                and re.match(r"^#\d+$", toks[2]):
            return (j, "add", int(toks[2][1:]))
        if o2 in MEM_OPS:
            m = re.match(r"^(\w+), \[%s, #(\d+)\]$" % re.escape(rd), g2)
            if m:
                return (j, "mem", int(m.group(2)))
            if re.search(r"\[%s(\]|,| )" % re.escape(rd), g2):
                return (j, "mem-other", None)
        if toks and toks[0] == rd and o2 not in (
                "cmp", "cmn", "tst", "str", "stur", "cbz", "cbnz",
                "tbz", "tbnz", "b", "bl", "ret"):
            return (j, "clobbered", None)
    return None


def normalize_rich(insns, img, meta=None):
    """Target-resolving normalization (offline-adjudicated over all 643
    SHARED diffs between exp-29 and the exp-30 candidate):

      - adrp page annotations are nearest-preceding-symbol comments that
        drift with text layout; they are discarded, never compared.
      - adrp+add lo12 and adr resolve to their absolute target, then to
        symbol+offset (text) or absolute address (data) — the two idioms
        are linker-interchangeable and compare equal.
      - adrp+ldr/str [page,#off] and ldr-literal resolve to the same
        memory target and compare equal (guard-load idiom swap).
      - nops are semantically neutral padding and are dropped.
      - branch/call targets resolve their printed absolute hex through
        img.resolve (storage-audit finding 38: the old annotated path
        erased ALL hex tokens, so same-annotation different-absolute
        branches compared equal and hex bit indices vanished). The
        annotation is a pure function of target+symtab and is discarded;
        registers and bit indices stay verbatim, so real control-flow
        changes still fail.
      - unpaired adrp keeps the absolute page value (annotation erased).
      - every other opcode, register and immediate stays verbatim.

    meta: optional list; when given, receives one source-instruction
    index per output row (the adrp index for merged adrp+add/mem rows),
    letting the raw-diff classifier recover raw words and absolute
    targets without positional guessing.
    """
    out = []
    consumed = set()

    def emit(row, src):
        out.append(row)
        if meta is not None:
            meta.append(src)

    for i, (addr, op, args) in enumerate(insns):
        if i in consumed:
            continue
        if op == "nop":
            continue
        if op == "adrp":
            rd = args.split(",")[0].strip()
            page = int(HEX_TOKEN.search(args).group(), 16)
            cons = _adrp_consumer(insns, i, rd)
            if cons and cons[1] == "add":
                j, _, imm = cons
                dest = insns[j][2].split(",")[0].strip()
                emit(("lea", "%s, %s" % (dest, img.resolve(page + imm))), i)
                consumed.add(j)
                continue
            if cons and cons[1] == "mem":
                j, _, imm = cons
                m_op = insns[j][1]
                dest = insns[j][2].split(",")[0].strip()
                emit((m_op + "g", "%s, %s"
                      % (dest, img.resolve(page + imm))), i)
                consumed.add(j)
                continue
            emit(("adrp", "%s, %s" % (rd, img.resolve(page))), i)
            continue
        if op == "adr":
            rd = args.split(",")[0].strip()
            disp = int(args.split("#")[1])
            emit(("lea", "%s, %s" % (rd, img.resolve(addr + disp))), i)
            continue
        if op in ("ldr", "ldrsw") \
                and re.match(r"^\w+, 0x[0-9a-f]+", args):
            rd = args.split(",")[0].strip()
            target = int(HEX_TOKEN.search(args).group(), 16)
            emit((op + "g", "%s, %s" % (rd, img.resolve(target))), i)
            continue
        if op in BRANCH_OPS or (op == "b" and args.startswith(".")):
            # finding 38 fix: one rule for annotated and unannotated
            # branches — discard the original annotations FIRST, then
            # resolve the printed absolute target hex (never a '#'
            # immediate: bit indices are plain constants), and keep the
            # resolved symbol+offset verbatim.
            clean = ANNOT.sub("", args)
            clean = re.sub(r"(?<!#)0x[0-9a-f]+",
                           lambda m: img.resolve(int(m.group(), 16)), clean)
            emit((op, clean.strip().rstrip(",").strip()), i)
            continue
        # FIX 1 (mother gen_linked_gate.py:388-390 defect): the mother
        # catch-all replaced EVERY hex token with "ADDR", so mov #0x1
        # and mov #0x2 compared equal. Only the address-producing idioms
        # above (adrp/adr/ldr-literal/branch targets) have proven address
        # semantics; every other hex immediate is a plain constant and
        # stays verbatim. Annotations (nearest-symbol comments) still
        # drift with layout and are discarded.
        args = ANNOT.sub("", args).strip().rstrip(",").strip()
        emit((op, args), i)
    return out


# order 35 (exp-30 instrumentation) is sha-pinned; rtclock.c gains a net
# +37 lines, which shifts Assert __LINE__ immediates in rtclock cold
# paths (_rtclock_intr.cold.2: mov w1, #322 -> #359). The exemption below
# is evidence-bound to this patch and to the exact line delta.
ORDER35 = "patches/xnu/native-y35a-exp30-instrumentation-v1.patch"
ORDER35_SHA = "2ca1e726d9fd42abed79ec21ae7a396d79f3ab4dbc5dba5bc330549d734cad41"


def rtclock_line_delta():
    b = (WORKTREE / ORDER35).read_bytes()
    assert hashlib.sha256(b).hexdigest() == ORDER35_SHA, \
        "order-35 patch sha drift: %s" % ORDER35
    cur = None
    add = rem = 0
    for line in b.decode().splitlines():
        if line.startswith("diff --git"):
            cur = line.split(" b/")[-1]
        elif cur == "osfmk/arm/rtclock.c":
            if line.startswith("+") and not line.startswith("+++"):
                add += 1
            elif line.startswith("-") and not line.startswith("---"):
                rem += 1
    return add - rem


def cold_line_shift_only(nb, nc, delta):
    """True iff the two normalized cold-path streams differ in exactly
    one mov immediate and the candidate value equals baseline + delta
    (Assert __LINE__ shift). Anything else is a real difference."""
    if len(nb) != len(nc):
        return False
    diffs = [(a, b) for a, b in zip(nb, nc) if a != b]
    if len(diffs) != 1:
        return False
    (o1, g1), (o2, g2) = diffs[0]
    m1 = re.match(r"^(w\d+), #(\d+)$", g1)
    m2 = re.match(r"^(w\d+), #(\d+)$", g2)
    return (o1 == o2 == "mov" and m1 and m2
            and m1.group(1) == m2.group(1)
            and int(m2.group(2)) - int(m1.group(2)) == delta)


# order 38 (exp-30b observation patch) is sha-pinned; per-file net line
# deltas are recomputed from the pinned bytes on every run. The cold
# __LINE__ shift exemptions below use MEASURED per-symbol deltas (design
# §4 rule: measure first, never gamble on codegen shape) — a cold block's
# assert line shifts only by the hunks ABOVE its assert site, not by the
# whole-file delta:
#   locks.c hunks: one @@ -1008,7 +1008,33 (+26) -> every locks cold
#     block after :1008 shifts +26 (25 measured blocks; the two cold
#     blocks before the insertion point stay identical);
#   rtclock.c hunks: @@ -75 (+?) / -114 / -393 -> _rtclock_intr.cold.2's
#     assert sits after the :114 hunk and before :393, measured +24
#     (NOT the file-level +54, and NOT order-35's +37 on top);
#   arm_timer.c hunks: -56/-73/-100/-109/-191 -> the quantum cold assert
#     sits after :109 and before :191, measured +39 (NOT +43);
#   _lck_mtx_wakeup_adjust_pri BODY (not a cold split) carries one
#     __LINE__ mov #1415 -> #1441 (+26), same single-mov shape.
ORDER38 = "patches/xnu/native-y35a-exp30b-instrumentation-v1.patch"
ORDER38_SHA = "6f2757a7e8810e00ed31fa253629cb1565d08334cca0f70cc6b25124b3ee1d4b"


def order38_line_deltas():
    b = (WORKTREE / ORDER38).read_bytes()
    assert hashlib.sha256(b).hexdigest() == ORDER38_SHA, \
        "order-38 patch sha drift: %s" % ORDER38
    cur = None
    counts = {}
    for line in b.decode().splitlines():
        if line.startswith("diff --git"):
            cur = line.split(" b/")[-1]
            counts.setdefault(cur, [0, 0])
        elif cur is not None:
            if line.startswith("+") and not line.startswith("+++"):
                counts[cur][0] += 1
            elif line.startswith("-") and not line.startswith("---"):
                counts[cur][1] += 1
    return {f: a - r for f, (a, r) in counts.items() if a or r}


def order38_hunk_shift_sets():
    """Cumulative line-shift values per file, recomputed from the pinned
    order-38 bytes: after each hunk the running (added - removed) total
    is a legal __LINE__ shift for asserts below that hunk; 0 covers
    asserts above the first hunk. A cold block's measured delta must be
    a member of its file's set (the per-symbol table below picks WHICH
    member from the actual disasm; this set is the evidence bound that
    rejects deltas no hunk configuration can produce)."""
    b = (WORKTREE / ORDER38).read_bytes()
    assert hashlib.sha256(b).hexdigest() == ORDER38_SHA, \
        "order-38 patch sha drift: %s" % ORDER38
    cur = None
    sets = {}
    running = {}
    for line in b.decode().splitlines():
        if line.startswith("diff --git"):
            cur = line.split(" b/")[-1]
            sets.setdefault(cur, {0})
            running.setdefault(cur, 0)
        elif cur is not None and line.startswith("@@"):
            m = re.match(r"^@@ -\d+(?:,(\d+))? \+\d+(?:,(\d+))? @@", line)
            assert m, "unparsed hunk header: %s" % line
            old_n = int(m.group(1) or 1)
            new_n = int(m.group(2) or 1)
            running[cur] += new_n - old_n
            sets[cur].add(running[cur])
    return sets


# Measured per-symbol cold __LINE__ shift exemptions (round-1 measurement
# over the real exp-30 baseline / 30b candidate disasm pair). Each entry
# is exempt only via cold_line_shift_only(): exactly one differing mov
# immediate equal to baseline + delta. Anything else is a real change.
LOCKS_COLD_26 = (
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
)


def cold_shift_exempt():
    """Measured {symbol: __LINE__ delta} exemption table, evidence-bound
    to the order-38 sha (recomputed each call; drift fails closed)."""
    deltas = order38_line_deltas()
    assert deltas["osfmk/kern/locks.c"] == 26, \
        "order-38 locks.c delta drift: %r" % deltas
    tab = {s: 26 for s in LOCKS_COLD_26}
    tab["_quantum_timer_set_deadline.cold.1"] = 39
    tab["_rtclock_intr.cold.2"] = 24
    tab["_lck_mtx_wakeup_adjust_pri"] = 26
    # evidence bound: every measured delta must be producible by the
    # pinned hunks (member of the file's cumulative shift set)
    sets = order38_hunk_shift_sets()
    file_of = {}
    for s in LOCKS_COLD_26:
        file_of[s] = "osfmk/kern/locks.c"
    file_of["_lck_mtx_wakeup_adjust_pri"] = "osfmk/kern/locks.c"
    file_of["_quantum_timer_set_deadline.cold.1"] = "osfmk/arm/arm_timer.c"
    file_of["_rtclock_intr.cold.2"] = "osfmk/arm/rtclock.c"
    for sym, delta in tab.items():
        assert delta in sets[file_of[sym]], \
            "cold delta %d for %s not in hunk shift set %r" % (
                delta, sym, sets[file_of[sym]])
    return tab


def udf_padding_equal(nb, nc):
    """True iff the two normalized streams become equal after removing
    ONLY a TRAILING run of `udf #0` linker alignment trap words from
    either side (measured CHECKPOINT case: 157 vs 158 insns, the sole
    difference is one extra udf at the very end; both sides also carry
    an identical BODY udf at index 78, which stays compared). A udf
    difference in the body is a real codegen change and fails even if
    whole-stream stripping would cancel it. Any non-udf difference,
    any empty stream, or identical streams fail."""
    if not nb or not nc or nb == nc:
        return False

    def strip_tail(s):
        end = len(s)
        while end > 0 and s[end - 1] == ("udf", "#0"):
            end -= 1
        return s[:end]

    sb, sc = strip_tail(nb), strip_tail(nc)
    return bool(sb) and sb == sc


def symbol_closure(base, cand, exempt):
    """FIX 2 (mother gen_linked_gate.py:659-661/:683 defect): the mother
    skipped symbols missing from the candidate (`continue`) and only
    asserted checked>0, so a whole-function deletion passed rc0. Here
    the symbol sets must close in BOTH directions outside the exempt
    set, and a symbol whose stream is empty on exactly one side fails.
    Symbols empty on BOTH sides are data/alias markers (measured:
    _ResetHandlerData, _SleepToken) and pass."""
    bset, cset = set(base), set(cand)
    missing = sorted((bset - cset) - exempt)
    added = sorted((cset - bset) - exempt)
    assert not missing, "symbol closure: deleted symbols %r" % missing
    assert not added, "symbol closure: added symbols %r" % added
    one_sided = sorted(s for s in (bset & cset) - exempt
                       if bool(base[s]) != bool(cand[s]))
    assert not one_sided, \
        "symbol closure: one-sided empty streams %r" % one_sided


def dec_host_check(cand_rich, base_rich):
    """Measured DEC-host evidence (round-2 disasm, dual-source verified).
    Inputs are RICH streams {symbol: [(addr, op, args), ...]}.
      _setPop / _SetIdlePop: 0x6B in BOTH images (inherited instrument),
        buckets 0x83/0x84/0x85 in the candidate ONLY;
      _ClearIdlePop: baseline inlined 0x6B; candidate is a stub whose
        tail branch targets _setPop (delegation edge IS the evidence);
      _rtclock_intr: baseline inlined 0x6B, candidate no longer does.
    """
    cand, base = plain(cand_rich), plain(base_rich)
    for sym in ("_setPop", "_SetIdlePop"):
        assert sym in cand and sym in base, "DEC host missing: %s" % sym
        cs, bs = slot_offsets(cand[sym]), slot_offsets(base[sym])
        assert 0x6B in cs, "DEC host %s lacks inherited 0x6B in cand" % sym
        assert 0x6B in bs, "DEC host %s lacks inherited 0x6B in base" % sym
        for bucket in (0x83, 0x84, 0x85):
            assert bucket in cs, \
                "DEC host %s lacks bucket 0x%02X in cand" % (sym, bucket)
            assert bucket not in bs, \
                "DEC host %s already has bucket 0x%02X in base" % (sym, bucket)
    sym = "_ClearIdlePop"
    assert sym in cand and sym in base, "DEC host missing: %s" % sym
    assert 0x6B in slot_offsets(base[sym]), \
        "baseline _ClearIdlePop lacks inlined 0x6B"
    cs = slot_offsets(cand[sym])
    if 0x6B not in cs:
        delegated = any(
            op in ("b", "br") and
            any(m == "_setPop" for m in SYM_REF.findall(args))
            for op, args in cand[sym])
        assert delegated, \
            "candidate _ClearIdlePop neither carries 0x6B nor tail-branches " \
            "to _setPop (delegation evidence missing)"


def slot_evidence_check(cand_rich, base_rich):
    """Per-slot direction evidence (measured groups; see constants).
    Inputs are RICH streams {symbol: [(addr, op, args), ...]}."""
    cand, base = plain(cand_rich), plain(base_rich)
    cand_slots = image_slots(cand)
    base_slots = image_slots(base)
    for slot in INHERITED_SLOTS:
        assert slot in cand_slots, \
            "inherited slot 0x%02X absent in candidate" % slot
        assert slot in base_slots, \
            "inherited slot 0x%02X absent in exp-30 baseline" % slot
    for slot in CAND_ONLY_SLOTS:
        assert slot in cand_slots, \
            "candidate-only slot 0x%02X absent in candidate" % slot
        assert slot not in base_slots, \
            "candidate-only slot 0x%02X leaked into baseline image" % slot
    host_cache_c, host_cache_b = {}, {}
    for slot in NEW_SLOTS:
        for host in sorted(NEW_SLOT_HOSTS[slot]):
            assert host in cand and host in base, \
                "slot 0x%02X designated host missing: %s" % (slot, host)
            if host not in host_cache_c:
                host_cache_c[host] = slot_offsets(cand[host])
                host_cache_b[host] = slot_offsets(base[host])
            assert slot in host_cache_c[host], \
                "slot 0x%02X absent at candidate host %s" % (slot, host)
            assert slot not in host_cache_b[host], \
                "slot 0x%02X already at baseline host %s" % (slot, host)
    for slot in HOST_SCOPED_SLOTS:
        # measured baseline false-positive presence is itself evidence
        # that the baseline is the pinned exp-30 artifact
        assert slot in base_slots, \
            "host-scoped slot 0x%02X: measured baseline false-positive " \
            "presence missing (wrong baseline artifact?)" % slot
    for slot in ABSENT_SLOTS:
        assert slot not in cand_slots, \
            "unused slot 0x%02X present in candidate" % slot
        assert slot not in base_slots, \
            "unused slot 0x%02X present in baseline" % slot


def int_imm(tok):
    return int(tok, 16) if tok.startswith("0x") else int(tok)


def slot_offsets(insns):
    """Detect marker-slot accesses in one function's instruction stream.

    Slot address = gPanicBase + 0xF000 + 8*slot. Three codegen shapes:
      folded:  immediate 0xF000 + 8*slot appears directly in ldr/str;
      split:   function materializes 0xF000 (imm 61440 or `#15, lsl #12`)
               and a ldr/str uses offset 8*slot (<= 0x7F8);
      regidx:  mov materializes the FULL offset (e.g. `mov w11, #62280`)
               and a ldr/str uses it as register index (`str x10, [x9, x11]`).
               Observed in the exp-30 candidate (_rtclock_intr 0x69/0x6A).
    objdump prints immediates in decimal, branch targets in hex.
    False positives are backstopped by the negative controls: exp-29/28/27
    whole-image scans must find none of the seven new slots.
    """
    imms = []
    has_base = False
    for op, args in insns:
        for tok in IMM.findall(args):
            v = int_imm(tok)
            imms.append((op, v))
            # 0xF000 as a bitmask (`and w8, w8, #0xf000`, the S_IFMT
            # mask in mknod/workq/dk code) is NOT address materialization;
            # only mov/add-style immediates build the marker base.
            if v == MARKER_BASE and op in ("mov", "movz", "movk", "add", "sub"):
                has_base = True
        if op in ("mov", "movz", "movk", "add") \
                and re.search(r"#15, lsl #12|#0xf, lsl #12", args):
            has_base = True
    found = set()
    for op, v in imms:
        if op in ("ldr", "str", "ldur", "stur") \
                and MARKER_BASE <= v <= MARKER_BASE + 8 * 0xFF \
                and (v - MARKER_BASE) % 8 == 0:
            found.add((v - MARKER_BASE) // 8)
        elif has_base and op in ("ldr", "str", "ldur", "stur") \
                and v % 8 == 0 and v <= 8 * 0xFF:
            found.add(v // 8)
    # regidx form: mov wN, #full-offset then ldr/str [xBase, wN].
    # Rewrite modeling (storage-audit finding 40): a later write to the
    # SAME architectural register (wN/xN alias) invalidates the earlier
    # materialization, so a stale slot mov followed by `mov w10, #0`
    # never fires (P3-b/P3-c false positives). The consumer must name
    # the materializing register itself; a renamed index register is a
    # measured detector boundary (P3-e) kept out of this batch — the
    # old any-index match is preserved for consumers of OTHER registers
    # only when no rewrite intervened, matching the pre-fix positive
    # behavior on live bindings.
    def regnum(tok):
        m = re.match(r"^[wx](\d+)$", tok.strip())
        return int(m.group(1)) if m else None

    for idx, (op, args) in enumerate(insns):
        if op not in ("mov", "movz"):
            continue
        m = re.match(r"^(w\d+), #(0x[0-9a-f]+|\d+)$", args)
        if not m:
            continue
        v = int_imm(m.group(2))
        if not (MARKER_BASE <= v <= MARKER_BASE + 8 * 0xFF
                and (v - MARKER_BASE) % 8 == 0):
            continue
        n = regnum(m.group(1))
        use = re.compile(r"\[([wx]\d+), ([wx]\d+)\]$")
        for op2, args2 in insns[idx + 1:]:
            dest = args2.split(",")[0].strip()
            if regnum(dest) == n and op2 not in (
                    "cmp", "cmn", "tst", "str", "stur", "cbz", "cbnz",
                    "tbz", "tbnz", "b", "bl", "ret"):
                break                      # same-register rewrite: dead
            if op2 in ("ldr", "str", "ldur", "stur"):
                mu = use.search(args2)
                if mu and regnum(mu.group(2)) == n:
                    found.add((v - MARKER_BASE) // 8)
                    break
                if mu and regnum(mu.group(2)) != n:
                    # renamed consumer: known boundary, keep pre-fix
                    # behavior (fires) ONLY while this materialization
                    # is still live — the rewrite check above already
                    # broke out if it was overwritten
                    found.add((v - MARKER_BASE) // 8)
                    break
    return found


def image_slots(funcs):
    slots = set()
    for insns in funcs.values():
        slots |= slot_offsets(insns)
    return slots


def cntvct_hosts(funcs):
    """counter() inlining hosts: functions reading CNTVCT_EL0."""
    return {sym for sym, insns in funcs.items()
            if any(op == "mrs" and "CNTVCT_EL0" in args for op, args in insns)}


def atomic_write_text(path, text):
    """Write via same-directory tmp + os.replace (storage-audit finding
    42): a failed or interrupted write never leaves a truncated file at
    the final path."""
    path = Path(path)
    tmp = path.with_name(path.name + ".tmp")
    try:
        tmp.write_text(text)
        os.replace(tmp, path)
    finally:
        if tmp.exists():
            tmp.unlink()


def disassemble(macho, out_path):
    out_path = Path(out_path)
    tmp = out_path.with_name(out_path.name + ".tmp")
    try:
        with open(tmp, "w") as fh:
            p = subprocess.run(["xcrun", "objdump", "-d", str(macho)],
                               stdout=fh, stderr=subprocess.PIPE, text=True)
        if p.returncode != 0:
            raise SystemExit("objdump failed: %s" % p.stderr[-500:])
        os.replace(tmp, out_path)
    finally:
        if tmp.exists():
            tmp.unlink()


def identity_lines(gate_sha, macho_sha, cand_sha, base_sha, negative_shas,
                   order38_sha, base_macho_sha=None):
    """Identity header for the success report (storage-audit finding
    41): every artifact the verdict depends on is named by its measured
    sha256, so a report can never be silently re-anchored to different
    bytes. base_macho_sha (58622 b4 adjudication C) names the baseline
    macho whenever island rows were proven against it."""
    lines = [
        "IDENTITY gate gen_linked_gate_30b.py sha256=%s" % gate_sha,
        "IDENTITY candidate macho sha256=%s" % macho_sha,
        "IDENTITY candidate disasm sha256=%s" % cand_sha,
        "IDENTITY exp30-baseline disasm sha256=%s" % base_sha,
    ]
    if base_macho_sha is not None:
        lines.append("IDENTITY exp30-baseline macho sha256=%s"
                     % base_macho_sha)
    for name in ("exp29", "exp28", "exp27"):
        lines.append("IDENTITY %s negative disasm sha256=%s"
                     % (name, negative_shas[name]))
    lines.append("IDENTITY order38 patch sha256=%s" % order38_sha)
    return lines


def negative_sites(funcs, name, lines):
    rejected = []
    for site, sym, expect in SITES:
        # Contiguity is judged on the FULL instruction stream: filtering
        # to sysreg ops would bridge loop-back branches and let a distant
        # isb falsely complete a truncated sequence (exp-29 EOIR0 at
        # 0xfffffff00765a14c is followed by `b` to the poll loop head).
        if find_contiguous(funcs.get(sym, []), expect) is None:
            rejected.append(site)
    assert len(rejected) == len(SITES), \
        "NEGATIVE %s: only %d/%d sites rejected; passed: %s" % (
            name, len(rejected), len(SITES),
            [s for s, _, _ in SITES if s not in rejected])
    lines.append("NEGATIVE %s-kernel: REJECTED_AS_EXPECTED %d/%d fix-sites "
                 "absent (truncation reproduced)" % (name, len(rejected), len(SITES)))


# Measured false-positive hosts for the four low slots (identical in
# exp-29 and the exp-30 baseline; exp-28/27 carry none): folded
# struct-offset code whose immediates collide with marker offsets.
SLOT_FALSE_POSITIVE_HOSTS = {
    0xBC: frozenset({"_dkioctl"}),
    0xBD: frozenset({"_dkioctl"}),
    0x26: frozenset({"_dkioctl", "_dtrace_decode_arm"}),
    0x25: frozenset({"_dkioctl"}),
}


def negative_slots(funcs, lines):
    """exp-29/28/27 predate order 35 AND order 38: the seven inherited
    slots and the twelve candidate-only 30b slots must be absent
    IMAGE-WIDE; the four low slots may appear ONLY at the measured
    false-positive hosts (host-scoped absence elsewhere)."""
    leaked = []
    strict = INHERITED_SLOTS + CAND_ONLY_SLOTS
    for sym, insns in funcs.items():
        found = slot_offsets(insns)
        for slot in found:
            if slot in strict:
                leaked.append((slot, sym))
            elif slot in HOST_SCOPED_SLOTS \
                    and sym not in SLOT_FALSE_POSITIVE_HOSTS[slot]:
                leaked.append((slot, sym))
    assert not leaked, \
        "pre-exp30 image already contains instrument slots: %r" % leaked
    lines.append("NEGATIVE pre-exp30-slots: REJECTED_AS_EXPECTED 19 slots "
                 "image-wide absent; 4 low slots absent outside measured "
                 "false-positive hosts")


# gic-v1 lines 155/194/753 keep semicolons BY DESIGN: order 33
# (native-y35a-armcpu-gicv2-phys-timer-v1.patch, sha pinned below) removes
# those exact statements in '-' hunks (verified against the patch text).
# The exemption is evidence-bound: if either patch's sha or content drifts,
# the assertions below fail instead of silently whitelisting residue.
ORDER33 = "patches/xnu/native-y35a-armcpu-gicv2-phys-timer-v1.patch"
ORDER33_SHA = "823d39cbea6735a3901b78d48566e6c0a22b058325f9681da8be8c1e91f20a43"
GICV1_DELEGATED = {
    (155, "isb; mrs %0, cntvct_el0"),
    (194, "dsb sy; isb"),
    (753, "msr cntp_ctl_el0, %0; isb"),
}


def semicolon_residue(lines):
    order33_bytes = (WORKTREE / ORDER33).read_bytes()
    assert hashlib.sha256(order33_bytes).hexdigest() == ORDER33_SHA, \
        "order-33 patch sha drift: %s" % ORDER33
    order33_text = order33_bytes.decode()
    for _, tmpl in GICV1_DELEGATED:
        assert re.search(r'^-.*"' + re.escape(tmpl) + r'"',
                         order33_text, re.M), \
            "order-33 no longer removes delegated statement: %r" % tmpl
    lines.append("POSITIVE order33-delegation %s: OK (sha pinned, three "
                 "delegated statements removed in '-' hunks)" % ORDER33)
    for patch in ("patches/xnu/native-y35a-armcpu-gic-v1.patch",
                  "patches/arm-driver-4903/0004-armcpu-sgi-probe-constraints.patch"):
        text = (WORKTREE / patch).read_text()
        bad = []
        for i, line in enumerate(text.splitlines(), 1):
            if not line.startswith("+"):
                continue
            for tmpl in re.findall(r'__asm__[^"]*"([^"]*)"', line):
                if ";" in tmpl and (i, tmpl) not in GICV1_DELEGATED:
                    bad.append((i, tmpl))
        assert not bad, "semicolon residue in %s: %r" % (patch, bad)
        lines.append("POSITIVE no-semicolon-residue %s: OK (three "
                     "order-33-delegated lines exempt, evidence-bound)"
                     % patch)


def selftest():
    lines = []
    for name, path in (("exp29", EXP29_DISASM), ("exp28", EXP28_DISASM),
                       ("exp27", EXP27_DISASM)):
        check_negative_sha(name, path)
        funcs = parse_functions(path)
        negative_sites(funcs, name, lines)
        negative_slots(funcs, lines)
    semicolon_residue(lines)
    check_baseline_sha(EXP30_DISASM)
    lines.append("SELFTEST exp30-baseline-sha: OK (%s pinned)"
                 % EXP30_DISASM_SHA256[:12])
    deltas = order38_line_deltas()
    lines.append("SELFTEST order38-line-deltas (sha pinned): %r" % deltas)
    tab = cold_shift_exempt()
    lines.append("SELFTEST cold-shift-exempt: %d measured symbols" % len(tab))
    hosts = cntvct_hosts(parse_functions(EXP29_DISASM))
    lines.append("SELFTEST counter-inlining hosts (CNTVCT readers): %s"
                 % ", ".join(sorted(hosts)))
    print("\n".join(lines))


def main():
    if sys.argv[1] == "--selftest":
        selftest()
        return
    cand_macho = Path(sys.argv[1])
    out = Path(sys.argv[2])
    # optional third argument: the exp-30 baseline macho, required
    # whenever island rows exist (58622 b4 adjudication C, fail-closed)
    base_macho = Path(sys.argv[3]) if len(sys.argv) > 3 else None
    base_macho_sha = None
    read_b = read_c = None
    if base_macho is not None:
        base_macho_sha = hashlib.sha256(base_macho.read_bytes()).hexdigest()
        assert base_macho_sha == BASELINE_MACHO_SHA256, \
            "baseline macho sha %s != pinned %s" % (
                base_macho_sha, BASELINE_MACHO_SHA256)
        read_b = _macho_word_reader(base_macho)
        read_c = _macho_word_reader(cand_macho)
    cand_disasm = out.parent / (out.stem + "-candidate.disasm")
    # Dual guard, path side: refuse BEFORE disassembling if the derived
    # candidate path would overwrite the pinned baseline artifact.
    assert cand_disasm.resolve() != EXP30_DISASM.resolve(), \
        "output path would overwrite the pinned exp-30 baseline disasm"
    disassemble(cand_macho, cand_disasm)
    # Self-comparison loophole closure: the candidate disassembly must
    # NOT be the pinned baseline artifact (same bytes = self vs self,
    # which would pass every shared check vacuously).
    cand_sha = hashlib.sha256(cand_disasm.read_bytes()).hexdigest()
    assert cand_sha != EXP30_DISASM_SHA256, \
        "candidate disasm IS the exp-30 baseline artifact (self-comparison)"
    check_baseline_sha(EXP30_DISASM)
    cand_rich = parse_rich(cand_disasm)
    base_rich = parse_rich(EXP30_DISASM)
    cand = plain(cand_rich)
    base = plain(base_rich)
    cand_img = Image(cand_rich)
    base_img = Image(base_rich)
    cand_bytes = parse_bytes(cand_disasm)
    base_bytes = parse_bytes(EXP30_DISASM)

    lines = []

    # POSITIVE double green: all 15 sites contiguous in BOTH the 30b
    # candidate and the exp-30 baseline (full-stream contiguity rule)
    for site, sym, expect in SITES:
        for label, tab in (("candidate", cand), ("exp30-baseline", base)):
            assert sym in tab, \
                "POSITIVE %s: symbol missing %s in %s" % (site, sym, label)
            start = find_contiguous(tab[sym], expect)
            assert start is not None, \
                "POSITIVE %s FAILED in %s: sequence absent" % (site, label)
            lines.append("POSITIVE fix-site %s (%s): OK (contiguous at "
                         "insn %d)" % (site, label, start))

    # NEGATIVE: exp-29 / exp-28 / exp-27 reject every site and every slot
    for name, path in (("exp29", EXP29_DISASM), ("exp28", EXP28_DISASM),
                       ("exp27", EXP27_DISASM)):
        check_negative_sha(name, path)
        neg = parse_functions(path)
        negative_sites(neg, name, lines)
        negative_slots(neg, lines)

    # Slot evidence: measured per-slot directions (seven inherited both
    # sides; twelve candidate-only image-wide; four host-scoped with
    # measured baseline false-positive presence; 0xC0 absent both sides)
    slot_evidence_check(cand_rich, base_rich)
    lines.append("POSITIVE slot-evidence: 7 inherited both-sides, "
                 "12 candidate-only image-wide, 4 host-scoped "
                 "(baseline false positives measured), 0xC0 absent "
                 "both sides")

    # DEC-host evidence, measured shape (two full hosts + delegation)
    dec_host_check(cand_rich, base_rich)
    lines.append("POSITIVE dec-hosts: _setPop/_SetIdlePop 0x6B both-sides "
                 "+ buckets 0x83/84/85 candidate-only; _ClearIdlePop "
                 "candidate delegates to _setPop; baseline "
                 "_rtclock_intr/_ClearIdlePop inlined 0x6B accounted")

    # Host-reachability precondition: the 0x61/0x63 exempt hosts change
    # by design only while 0xA2 (enableGic gate) is present both sides
    a2_host = ENABLE_GIC
    assert a2_host in cand and a2_host in base, \
        "0xA2 host missing: %s" % a2_host
    assert 0xA2 in slot_offsets(cand[a2_host]), \
        "0xA2 absent in candidate %s" % a2_host
    assert 0xA2 in slot_offsets(base[a2_host]), \
        "0xA2 absent in baseline %s" % a2_host
    lines.append("POSITIVE host-reachability 0xA2: present both sides "
                 "in %s (0x61/0x63 exemption precondition)" % a2_host)

    # SHARED: bidirectional symbol closure first (mother defect fix),
    # then per-function normalized equality outside the exempt set.
    exempt = FIX_FUNCS | INSTR_FUNCS | cntvct_hosts(base) | cntvct_hosts(cand)
    # cold-split namespaces of exempt hosts change by design; the
    # closure exemption covers them, but any such symbol PRESENT on
    # both sides still goes through the stream checks below.
    closure_exempt = set(exempt)
    for sym in set(base) | set(cand):
        root = sym.split(".cold.")[0]
        if root in exempt:
            closure_exempt.add(sym)
    symbol_closure(base_rich, cand_rich, closure_exempt)
    lines.append("SHARED symbol-closure: both directions closed "
                 "(%d base / %d candidate symbols, %d exempt)"
                 % (len(base_rich), len(cand_rich), len(closure_exempt)))

    shift_tab = cold_shift_exempt()
    cold_shifted = []
    udf_padded = []
    raw_equal = []
    misdecode_fired = set()
    b4_equal = []
    b4_rows = 0
    b4_delta_hist = {}
    island_fired = set()
    island_detail = []
    checked = 0
    for sym in sorted(set(base_rich) | set(cand_rich)):
        if sym in exempt:
            continue
        insns_b = base_rich.get(sym, [])
        insns_c = cand_rich.get(sym, [])
        if not insns_b and not insns_c:
            # empty on both sides: data/alias markers (measured:
            # _ResetHandlerData, _SleepToken); closure already passed
            continue
        # Raw-identity pre-check: identical instruction words with equal
        # normalized streams are equal by construction; when the
        # normalized streams differ, every differing row must be
        # mechanically classified benign (finding 39) — raw identity
        # alone never passes a referent change.
        if raw_identical(base_bytes.get(sym), cand_bytes.get(sym)):
            mb, mc = [], []
            nb = normalize_rich(insns_b, base_img, mb)
            nc = normalize_rich(insns_c, cand_img, mc)
            if nb != nc:
                for k, cls, ev in raw_diff_benign(
                        sym, base_bytes[sym], cand_bytes[sym],
                        nb, nc, mb, mc,
                        base_img, cand_img, base_bytes, cand_bytes):
                    if cls == "b2":
                        misdecode_fired.add(ev)
                raw_equal.append(sym)
            checked += 1
            continue
        nb = normalize_rich(insns_b, base_img)
        nc = normalize_rich(insns_c, cand_img)
        if nb == nc:
            checked += 1
            continue
        if sym in shift_tab and cold_line_shift_only(nb, nc, shift_tab[sym]):
            cold_shifted.append(sym)
            checked += 1
            continue
        if sym == "CHECKPOINT" and udf_padding_equal(nb, nc):
            udf_padded.append(sym)
            checked += 1
            continue
        # b4 (58622 adjudication A): non-raw-identical pair whose only
        # differing rows are branch rows riding their TARGET run's
        # relocation; shares _relocated_run_proof with b3. Island rows
        # additionally require both macho readers (fail-closed above).
        mb4, mc4 = [], []
        nb4 = normalize_rich(insns_b, base_img, mb4)
        nc4 = normalize_rich(insns_c, cand_img, mc4)
        if len(nb4) != len(nc4) or len(mb4) != len(mc4) \
                or len(base_bytes.get(sym, [])) != len(cand_bytes.get(sym, [])):
            raise AssertionError(
                "SHARED %s: instruction stream differs (structure)" % sym)
        for k, cls, ev in b4_diff_benign(
                sym, base_bytes[sym], cand_bytes[sym],
                nb4, nc4, mb4, mc4, base_img, cand_img,
                base_bytes, cand_bytes, read_b, read_c):
            tb_, tc_ = (_resolved_abs(base_bytes[sym], mb4[k]),
                        _resolved_abs(cand_bytes[sym], mc4[k]))
            if cls == "b4":
                b4_rows += 1
                dh = hex(tc_ - tb_)
                b4_delta_hist[dh] = b4_delta_hist.get(dh, 0) + 1
            else:
                key = (sym, k, hex(tb_), hex(tc_))
                island_fired.add(key)
                island_detail.append(
                    "SHARED island row %s row %d: %s -> %s "
                    "(prev-run %s, closure %d words)"
                    % (sym, k, key[2], key[3], ev[0], ev[1]))
        b4_equal.append(sym)
        checked += 1
        continue
    assert checked > 0
    # every measured cold exemption must actually fire (a stale table
    # entry that no longer matches is evidence drift, not a free pass)
    assert sorted(cold_shifted) == sorted(shift_tab), \
        "cold-shift exemptions fired %r != measured table %r" % (
            sorted(cold_shifted), sorted(shift_tab))
    assert udf_padded == ["CHECKPOINT"], \
        "CHECKPOINT udf-padding exemption did not fire: %r" % udf_padded
    assert misdecode_fired == MISDECODE_EXEMPT, \
        "misdecode exemptions fired %r != pinned table %r" % (
            sorted(misdecode_fired), sorted(MISDECODE_EXEMPT))
    assert island_fired == ISLAND_ROWS_PINNED, \
        "island rows fired %r != pinned table %r" % (
            sorted(island_fired), sorted(ISLAND_ROWS_PINNED))
    lines.append("SHARED untouched-functions: %d functions identical to "
                 "exp-30 after target-resolving normalization" % checked)
    lines.append("SHARED raw-byte-identical asm functions (adr/ldr-literal "
                 "pool annotation drift only): %s"
                 % (", ".join(raw_equal) or "none"))
    lines.append("SHARED cold __LINE__ shifts (order-38 sha pinned, "
                 "measured per-symbol deltas, all %d fired): %s"
                 % (len(cold_shifted), ", ".join(cold_shifted)))
    lines.append("SHARED CHECKPOINT udf alignment padding (pinned rule, "
                 "sole measured difference one udf #0 trap word)")
    lines.append("SHARED b4 relocated-run branch functions: %d functions, "
                 "%d branch rows (target-delta histogram %s)"
                 % (len(b4_equal), b4_rows,
                    ", ".join("%s:%d" % (k, b4_delta_hist[k])
                              for k in sorted(b4_delta_hist))))
    lines.extend(sorted(island_detail))

    semicolon_residue(lines)

    gate_sha = hashlib.sha256(Path(__file__).read_bytes()).hexdigest()
    macho_sha = hashlib.sha256(cand_macho.read_bytes()).hexdigest()
    base_sha = hashlib.sha256(EXP30_DISASM.read_bytes()).hexdigest()
    order38_sha = hashlib.sha256(
        (WORKTREE / ORDER38).read_bytes()).hexdigest()
    header = identity_lines(gate_sha, macho_sha, cand_sha, base_sha,
                            dict(NEGATIVE_DISASM_SHA256), order38_sha,
                            base_macho_sha=base_macho_sha)
    report = "\n".join(header + lines) + "\n"
    atomic_write_text(out, report)
    print(report, end="")


if __name__ == "__main__":
    main()