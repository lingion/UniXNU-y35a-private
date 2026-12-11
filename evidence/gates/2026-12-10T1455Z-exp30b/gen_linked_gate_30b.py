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
import tempfile
from pathlib import Path

# Actions anchoring (three-way ruling, NEW-BLOCKER-branch-fields batch):
# the authored constant stays the default so historical local runs are
# unchanged; the formal Actions runner sets EXP30B_WORKTREE to the
# checkout root. Both paths are locked by contract tests.
WORKTREE = Path(os.environ.get(
    "EXP30B_WORKTREE", "/Users/lingion_k/unixnu-ci-package-worktree"))
EXP30_DISASM = (WORKTREE /
                "evidence/gates/2026-12-10T0015Z-exp30/linked-gate-candidate.disasm")
EXP29_DISASM = Path("/private/tmp/exp29-27132c2-kernel.disasm")
EXP28_DISASM = Path("/private/tmp/exp28-ac3bd64-kernel.disasm")
EXP27_DISASM = Path("/private/tmp/exp27-c77051a-kernel.disasm")

# Two objdump dialects exist in the pinned evidence: the current
# `addr <sym>:` header + `addr: bytes \t` rows, and the legacy exp28/27
# format with bare `_sym:` headers + `addr:\tbytes\t` rows (no space
# after the colon). Both parsers accept both; a file that yields zero
# functions is a format failure, never a vacuous pass (17415 finding:
# exp28/27 parsed to 0 functions and every negative check passed on
# empty tables).
HDR = re.compile(r"^([0-9a-f]+) <(.+)>:$")
HDR_LEGACY = re.compile(r"^([_A-Za-z][_A-Za-z0-9.$]*):$")
# P0-A fix (negative-mirror-and-v6v7-ruling §3, fix7): two EXPLICIT
# dialect branches. Modern: "addr: bb bb bb bb  \top\targs" (byte column
# padded with spaces, tab before the mnemonic). Legacy: "addr:\tbb bb
# bb bb\top\targs" (tab right after the colon, tab/space byte
# separators). A single greedy `(?:[0-9a-f]{2} ?)+\t` eats the modern
# padding and matches ONLY legacy — every modern function parsed to
# zero instructions (vacuous pass in a new form).
INS = re.compile(
    r"^[0-9a-f]+:(?: (?:(?:[0-9a-f]{2} )+)\s*\t"
    r"|\t(?:(?:[0-9a-f]{2}[ \t])+))(\w+)\s*(.*)$")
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


# Three-layer parse hard gate (58622 v6v7-ruling §4.1 counts + v9
# empty-symbols adoption 2026-12-11 17:39). Layer 1: function count;
# layer 2: instruction total; layer 3: the exact set of symbols that
# parse to ZERO instructions (legal aliases / end markers — a function
# silently emptied by format drift changes this set even when both
# totals stay plausible). Numbers reconciled 2026-12-11: exp28/27 are
# 26872 real symbols; storage-audit's 26873 counted the file-path
# pseudo-header line. Empty lists independently recomputed from the
# sha-pinned disasm files (empty-symbols.json sha 25d60f42...).
PARSE_PINS = {
    "candidate": (26863, 1584032, ("_ResetHandlerData", "_SleepToken")),
    "exp29": (26862, 1583615, ("_ResetHandlerData", "_SleepToken")),
    "exp28": (26872, 1587605,
              ("_ExceptionVectorsEnd", "_InvalidatePoU_Icache",
               "_LowResetVectorEnd", "___bzero",
               "_alternate_debugger_just_return_end", "_bcopy",
               "_invalidate_icache", "_memcpy", "_memset",
               "return_to_user")),
    "exp27": (26872, 1587541,
              ("_ExceptionVectorsEnd", "_InvalidatePoU_Icache",
               "_LowResetVectorEnd", "___bzero",
               "_alternate_debugger_just_return_end", "_bcopy",
               "_invalidate_icache", "_memcpy", "_memset",
               "return_to_user")),
}

# fired==pinned registration (v6v7-ruling §4.2): both negative checks
# pin their fired sets as EMPTY — explicit constants, not an implied
# absence assertion. A negative image that fires anything fails; the
# empty pin is registered here so retirement/drift can never be silent.
NEGATIVE_SLOTS_FIRED_PINNED = frozenset()
NEGATIVE_SITES_PASS_PINNED = frozenset()


def check_parse_pins(name, funcs, lines):
    """Three-layer equality against PARSE_PINS; any drift aborts."""
    pf, pi, pe = PARSE_PINS[name]
    nf = len(funcs)
    ni = sum(map(len, funcs.values()))
    empty = tuple(sorted(s for s, ins in funcs.items() if not ins))
    assert nf == pf and ni == pi, \
        "%s parse count drift: funcs %d != %d or insns %d != %d" \
        % (name, nf, pf, ni, pi)
    assert empty == pe, \
        "%s empty symbol set drift: %r != %r" % (name, empty, pe)
    lines.append("SELFTEST parse-pins %s: OK (%d funcs / %d insns / "
                 "%d empty symbols, three-layer pinned)"
                 % (name, nf, ni, len(empty)))


def check_negative_sha(name, path):
    p = Path(path)
    assert p.is_file(), "negative disasm missing: %s" % path
    digest = hashlib.sha256(p.read_bytes()).hexdigest()
    expect = NEGATIVE_DISASM_SHA256[name]
    assert digest == expect, \
        "%s negative disasm sha drift: %s != %s" % (name, digest, expect)


def parse_functions(path):
    """Return {symbol: [(op, args), ...]} for one objdump -d file.
    Accepts both dialects (annotated and legacy bare-symbol headers).
    Zero functions is a format failure, never a vacuous pass."""
    funcs = {}
    cur = None
    with open(path, errors="replace") as fh:
        for line in fh:
            m = HDR.match(line)
            if m:
                cur = m.group(2)
                funcs.setdefault(cur, [])
                continue
            ml = HDR_LEGACY.match(line)
            if ml:
                cur = ml.group(1)
                funcs.setdefault(cur, [])
                continue
            if cur is None:
                continue
            mi = INS.match(line)
            if mi:
                funcs[cur].append((mi.group(1), mi.group(2).strip()))
    assert funcs, "disasm parsed to zero functions (format drift?): %s" \
        % path
    assert sum(map(len, funcs.values())) > 0, \
        "disasm parsed to zero instructions (format drift?): %s" % path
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


INS_ADDR = re.compile(
    r"^([0-9a-f]+):(?: (?:(?:[0-9a-f]{2} )+)\s*\t"
    r"|\t(?:(?:[0-9a-f]{2}[ \t])+))(\w+)\s*(.*)$")
BRANCH_OPS = {"b", "bl", "cbz", "cbnz", "tbz", "tbnz", "br", "blr"}
MEM_OPS = ("ldr", "ldrb", "ldrh", "ldrsw", "ldrsb", "ldrsh",
           "str", "strb", "strh", "ldur", "stur")
HEX_TOKEN = re.compile(r"0x[0-9a-f]+")
ANNOT = re.compile(r"<[^>]*>")


def parse_rich(path):
    """Return {symbol: [(insn_addr, op, args), ...]} keeping addresses.
    Accepts both dialects; zero functions fails closed."""
    funcs = {}
    cur = None
    with open(path, errors="replace") as fh:
        for line in fh:
            m = HDR.match(line)
            if m:
                cur = m.group(2)
                funcs.setdefault(cur, [])
                continue
            ml = HDR_LEGACY.match(line)
            if ml:
                cur = ml.group(1)
                funcs.setdefault(cur, [])
                continue
            if cur is None:
                continue
            mi = INS_ADDR.match(line)
            if mi:
                funcs[cur].append((int(mi.group(1), 16),
                                   mi.group(2), mi.group(3).strip()))
    assert funcs, "disasm parsed to zero functions (format drift?): %s" \
        % path
    assert sum(map(len, funcs.values())) > 0, \
        "disasm parsed to zero instructions (format drift?): %s" % path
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


# Fifth-form family (NEW-BLOCKER-branch-fields adjudication): ONE shared
# encoding-mask table + comparison used by BOTH island_proof and
# _relocated_run_proof. A branch word whose decoded absolute target is
# legal may still have changed instruction semantics (b<->bl, cbz<->cbnz,
# tbz<->tbnz, cond invert, Rt, sf, b5/b40). The masks keep every
# non-displacement field (opcode, Rt/Rn/Rd, cond, sf/op, b5/b40) and drop
# ONLY the immediates (imm26/imm19/imm14/imm21) that legitimately
# re-encode under relocation. Target legality is checked separately and
# stays; this comparison is an ADDITIONAL necessary condition.
ENC_MASKS = (
    (0xFC000000, 0x14000000, 0xFC000000),   # b   imm26
    (0xFC000000, 0x94000000, 0xFC000000),   # bl  imm26
    (0xFF000010, 0x54000000, 0xFF00001F),   # b.cond imm19 (keep cond)
    (0x7F000000, 0x34000000, 0xFF00001F),   # cbz  imm19 (keep sf/op/Rt)
    (0x7F000000, 0x35000000, 0xFF00001F),   # cbnz imm19 (keep sf/op/Rt)
    (0x7F000000, 0x36000000, 0xFFF8001F),   # tbz  imm14 (keep b5/op/b40/Rt)
    (0x7F000000, 0x37000000, 0xFFF8001F),   # tbnz imm14 (keep b5/op/b40/Rt)
    (0x9F000000, 0x10000000, 0x9F00001F),   # adr  imm21 (keep op/Rd)
    (0x9F000000, 0x90000000, 0x9F00001F),   # adrp imm21 (keep op/Rd)
    (0xFFC00000, 0x91000000, 0xFFC003FF),   # add imm12 pair (keep sh/Rn/Rd)
    (0x3B000000, 0x18000000, 0xFF00001F),   # ldr literal imm19 (opc/sf/Rt)
    (0xFF000000, 0x98000000, 0xFF00001F),   # ldrsw literal imm19 (keep Rt)
)


def _branch_encoding_equal(wb, wc):
    """True when two instruction words are the SAME encoding class with
    identical non-immediate fields. A word pair that matches no table
    entry falls back to full bit equality (fail-closed)."""
    wbi = int.from_bytes(wb, "little")
    wci = int.from_bytes(wc, "little")
    if wbi == wci:
        return True
    for cls_mask, cls_val, keep in ENC_MASKS:
        if wbi & cls_mask == cls_val and wci & cls_mask == cls_val:
            return wbi & keep == wci & keep
    return False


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
        # fifth-form family: target legality alone is fail-open — a
        # target-preserving opcode/Rt/cond/sf/b40 mutation is a real code
        # change; the shared encoding comparison is mandatory even when
        # the decoded targets are bit-identical
        if not _branch_encoding_equal(wb, wc):
            return None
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


def _pool_interval_hi(img, target, extent_hi):
    """Pool evidence interval upper bound: the FIRST parsed run start
    after the pool target (any symbol — the function's own tail run
    bounds an interior pool hole, the next symbol bounds a trailing
    pool). Falls back to the layout-slot end when no run follows."""
    i = bisect.bisect_right(img.addrs, target)
    return img.addrs[i] if i < len(img.addrs) else extent_hi


def raw_diff_benign(sym, rb, rc, nb, nc, mb, mc,
                    img_b=None, img_c=None, bytes_b=None, bytes_c=None,
                    read_b=None, read_c=None):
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
            if pool:
                # audit finding 45: layout-slot containment alone never
                # proves the pool CONTENT — relocation moves bytes, it
                # does not change them. Compare every word of the pool
                # interval [target, next parsed run start) across both
                # machos; a missing reader or unreadable word fails
                # closed (same discipline as the island proof).
                assert read_b is not None and read_c is not None, \
                    "raw-diff %s row %d: b1 pool row requires both " \
                    "macho word readers" % (sym, k)
                hi_b = _pool_interval_hi(img_b, target_b, pool_b[1])
                hi_c = _pool_interval_hi(img_c, target_c, pool_c[1])
                assert hi_b - target_b == hi_c - target_c, \
                    "raw-diff %s row %d: pool interval length differs" \
                    % (sym, k)
                span = hi_b - target_b
                for off in range(0, span, 4):
                    wb_pool = read_b(target_b + off)
                    wc_pool = read_c(target_c + off)
                    assert wb_pool is not None and wc_pool is not None, \
                        "raw-diff %s row %d: pool word unreadable at " \
                        "%s/%s" % (sym, k, hex(target_b + off),
                                   hex(target_c + off))
                    # readers return whole words; the interval may end
                    # mid-word (e.g. 3-byte trailing pool). Only bytes
                    # INSIDE [target, hi) participate — the tail bytes
                    # beyond hi belong to the next object and must not
                    # reject an otherwise identical pool (58622 b1).
                    # Every in-interval byte is still compared
                    # (fail-closed preserved).
                    n = min(4, span - off)
                    assert wb_pool[:n] == wc_pool[:n], \
                        "raw-diff %s row %d: pool content differs at " \
                        "%s: %s != %s" % (sym, k, hex(target_b + off),
                                          wb_pool[:n].hex(),
                                          wc_pool[:n].hex())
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
            # fifth-form family (NEW-BLOCKER): the SAME shared encoding
            # comparison as _relocated_run_proof — target legality alone
            # let opcode/Rt/cond/sf/b5/b40 mutations through
            if not _branch_encoding_equal(wb, wc):
                return None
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
                # are identical (58622 C revision, form 2). Fifth-form
                # family: the shared encoding comparison keeps op/Rd
                # and drops only imm21.
                if not _branch_encoding_equal(wb, wc):
                    return None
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
                        # fifth-form family: the add consumer's sh/Rn/Rd
                        # must match through the same shared table; only
                        # the lo12 immediate may re-encode
                        if not _branch_encoding_equal(cb, cc):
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
                    # fifth-form family: adr / ldr-literal keep op/Rt,
                    # only imm21/imm19 re-encodes
                    if not _branch_encoding_equal(wb, wc):
                        return None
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
        cs = slot_offsets(cand_rich[sym])
        bs = slot_offsets(base_rich[sym])
        assert 0x6B in cs, "DEC host %s lacks inherited 0x6B in cand" % sym
        assert 0x6B in bs, "DEC host %s lacks inherited 0x6B in base" % sym
        for bucket in (0x83, 0x84, 0x85):
            assert bucket in cs, \
                "DEC host %s lacks bucket 0x%02X in cand" % (sym, bucket)
            assert bucket not in bs, \
                "DEC host %s already has bucket 0x%02X in base" % (sym, bucket)
    sym = "_ClearIdlePop"
    assert sym in cand and sym in base, "DEC host missing: %s" % sym
    assert 0x6B in slot_offsets(base_rich[sym]), \
        "baseline _ClearIdlePop lacks inlined 0x6B"
    cs = slot_offsets(cand_rich[sym])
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
    # rich CFG model on real streams: tail-block hosts (measured
    # _rtclock_intr 0x4D/0xC3 after the main-flow ret) are reachable
    # only through branch edges; the plain linear model kills them
    cand_slots = image_slots(cand_rich)
    base_slots = image_slots(base_rich)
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
                host_cache_c[host] = slot_offsets(cand_rich[host])
                host_cache_b[host] = slot_offsets(base_rich[host])
            assert slot in host_cache_c[host], \
                "slot 0x%02X absent at candidate host %s" % (slot, host)
            assert slot not in host_cache_b[host], \
                "slot 0x%02X already at baseline host %s" % (slot, host)
    # HOST_SCOPED baseline-presence fingerprint RETIRED (ruling case 1,
    # anchor-and-hostscoped-ruling.md section 2, 2026-12-11 16:30).
    # The retired assertion demanded the four low slots appear in the
    # baseline image as an indirect artifact fingerprint.  Measured on
    # the pinned baseline disasm (EXP30_DISASM_SHA256 71c7849a...):
    # that presence was entirely produced by the old linear model's
    # split false positives -- _dkioctl materializes mov w9,#61440 at
    # insn idx 362/921/1074 while every consumption base is an x8/x9
    # LOADED pointer at struct offsets 1504/1512/296/304;
    # _dtrace_decode_arm materializes w12/w9/w10/w8 eight times, all
    # consumed through loaded pointers.  Folded census of the marker
    # interval [61440,63480] over both hosts: zero real accesses.
    # Under the rich CFG model both hosts yield no low slots, so the
    # assertion measured a known defect.  Baseline identity is carried
    # byte-exactly by the EXP30_DISASM_SHA256 load-time check (stronger
    # than the indirect measurement); keeping the old linear verdict
    # here would put two semantic models in one gate (ruling forbids).
    for slot in HOST_SCOPED_SLOTS:
        assert slot not in base_slots, \
            "host-scoped slot 0x%02X present in baseline under rich " \
            "model (retired false-positive fingerprint regressed?)" % slot
    for slot in ABSENT_SLOTS:
        assert slot not in cand_slots, \
            "unused slot 0x%02X present in candidate" % slot
        assert slot not in base_slots, \
            "unused slot 0x%02X present in baseline" % slot


def int_imm(tok):
    return int(tok, 16) if tok.startswith("0x") else int(tok)


# pair and writeback register-write semantics (17415 coverage-critic,
# adjudicated 2026-12-11 19:05): ldp/ldnp/ldpsw write BOTH destinations
# (the second one was invisible to first-token dest extraction);
# stp/stnp write none (their first two operands are READ sources);
# pre-index "]!" and post-index "], #imm" addressing rewrite the BASE
# register on loads AND stores. Shared module-level helpers keep the
# two models synchronized at one definition point. Writeback value is
# base+imm (never the materialized constant for a nonzero imm); the
# models record it as an unknown rewrite — fail-closed, including the
# zero-imm form (registered boundary: no value proof attempted).
PAIR_LOAD_OPS = ("ldp", "ldnp", "ldpsw")
PAIR_STORE_OPS = ("stp", "stnp")
_WB_POST = re.compile(r"\[(sp|[wx]\d+)[^\]]*\], #(0x[0-9a-f]+|\d+)$")
_WB_PRE = re.compile(r"\[(sp|[wx]\d+)[^\]]*\]!$")


def _mem_family(op):
    return op.startswith(("ldr", "ldur", "str", "stur")) \
        or op in PAIR_LOAD_OPS or op in PAIR_STORE_OPS


def writeback_base(op, args):
    """Base register token rewritten by pre/post-index addressing."""
    if not _mem_family(op):
        return None
    m = _WB_POST.search(args) or _WB_PRE.search(args)
    return m.group(1) if m else None


def pair_second_dest(op, args):
    """Second destination token of a load pair (store pairs: None)."""
    if op not in PAIR_LOAD_OPS:
        return None
    toks = args.split(",")
    return toks[1].strip() if len(toks) >= 2 else None


def _slot_offsets_rich(insns):
    """CFG worklist over a RICH stream [(addr, op, args), ...].

    Linear b/ret-as-death is wrong on real multi-block functions
    (measured: _rtclock_intr keeps 0x4D/0xC3 consumers in tail blocks
    after the main-flow ret, entered by forward cbz edges; the split
    base x19 is callee-saved and rewritten only on OTHER paths).
    Model: intra-function control-flow edges (b.cond/cbz/cbnz/tbz/tbnz
    keep both edges — objdump prints b.cond as op "b" with args ".hs
    0x..."; plain b/br/ret terminate the path; bl/blr fall through but
    clobber caller-saved facts). Register facts flow along edges and
    merge by union (evidence = exists a live path). Each contiguous
    run (gap > 0x40, same rule as Image) is an independent entry:
    scattered outline blocks are entered from elsewhere.
    Facts: ("split", reg) — marker base live;
           ("idx", reg, slot, base_or_None) — full offset live, base
           binding created at the first register-index access on the
           path (P3-e: consumer index identity is NOT checked, locked
           by test_regidx_renamed_boundary_still_fires_without_rewrite).
    Base-source constraint (unified contract, contract-and-zeroscale-
    ruling §1): first-access binding is a MECHANISM, not a blanket
    exemption — a caller-saved base register binds only when a visible
    write (ldr/mov/add) re-established its value AFTER the last call;
    binding a caller-saved base with no post-call write is a clobbered
    residual and never evidence. Callee-saved bases (x19-x28) bind at
    any time. A base rewritten to a constant before the first bind is
    likewise dead (pre marks).
    Order-sensitivity clarification (18778 boundary observation,
    adjudicated 2026-12-11 18:28): a non-load write to the base BETWEEN
    materialization and the first bind kills the evidence via the
    PRECONSUMER_BASE_REWRITE pre-mark rule (17415 v5 regression 3) in
    BOTH models, even when that write is after the last call — the
    post-call residual clause above never participates there. The
    kill is about a base write inside that window, not a "base write
    must precede materialization" semantic clause; explicit both-model
    red/green locks live in the contract test (pre_mark family).
    """
    def regnum(tok):
        m = re.match(r"^[wx](\d+)$", tok.strip())
        return int(m.group(1)) if m else None

    # zero-scale extended index (contract-and-zeroscale-ruling §2):
    # sxtw/uxtw/sxtx/uxtx with no shift or #0, and lsl #0, address with
    # the index UNCHANGED — same evidence as the bare register form.
    # Shift #1-#4 changes the addressed offset: never evidence.
    # writeback forms (17415 coverage-critic + 18778 D-form): the
    # closing bracket no longer ends the operand list — pre-index
    # "]!" and post-index "], #imm" must match too. A writeback is an
    # ACCUMULATING write (base+imm), never a REBUILD of a materialized
    # constant; pre-index additionally addresses with the NEW base,
    # so its own split/folded evidence is suppressed (post-index
    # addresses with the OLD base and still fires).
    use = re.compile(r"\[(sp|[wx]\d+), ([wx]\d+)"
                     r"(?:, (?:sxtw|uxtw|sxtx|uxtx|lsl)(?: #0)?)?\]"
                     r"(?:!|, #(0x[0-9a-f]+|\d+))?$")
    off_re = re.compile(r"\[(sp|[wx]\d+), #(0x[0-9a-f]+|\d+)\]"
                        r"(?:!|, #(0x[0-9a-f]+|\d+))?$")
    # load/store variant families (16:15 finding 4): strb/strh read
    # their source register, ldrb/ldrsw/... are loads with the same
    # consume-then-write semantics as ldr/ldur
    def _is_load(op):
        return op.startswith(("ldr", "ldur")) or op in PAIR_LOAD_OPS
    def _is_store(op):
        return op.startswith(("str", "stur")) or op in PAIR_STORE_OPS
    no_write = ("cmp", "cmn", "tst", "cbz", "cbnz",
                "tbz", "tbnz", "b", "bl", "blr", "ret")
    def _caller_saved(rn):
        # x0-x18 caller-saved; x30 (lr) is written by bl; sp is not
        # callee-saved either; None (sp token) clobbers like a call
        return rn is None or rn <= 18 or rn == 30
    def _fact_survives_call(f):
        if f[0] == "pre":
            # a pre-bind base-rewrite mark dies with its idx fact
            return not _caller_saved(f[1])
        if _caller_saved(f[1]):
            return False
        if f[0] == "idx" and f[3] is not None:
            return not _caller_saved(f[3])
        # unbound idx survives the call (landed BL_BEFORE_BINDING
        # lock); a caller-saved base named at the FIRST post-call
        # access is rejected at bind time instead (test :2233)
        return True
    n = len(insns)
    addrs = [a for a, _, _ in insns]
    pos = {a: i for i, a in enumerate(addrs)}
    succ = []
    for i, (a, op, args) in enumerate(insns):
        fall = [i + 1] if i + 1 < n else []
        if op == "ret" or op == "br":
            nxt = []
        elif op in ("b", "cbz", "cbnz", "tbz", "tbnz"):
            conditional = op != "b" or args.startswith(".")
            mh = HEX_TOKEN.search(args)
            tgt = pos.get(int(mh.group(0), 16)) if mh else None
            if conditional:
                nxt = fall + ([tgt] if tgt is not None else [])
            else:
                nxt = [tgt] if tgt is not None else []
        else:
            nxt = fall
        succ.append(nxt)
    seeds = {0}
    for i in range(1, n):
        if addrs[i] - addrs[i - 1] > 0x40:
            seeds.add(i)
    found = set()
    state_in = {i: frozenset() for i in seeds}
    wl = list(seeds)
    def _prior_val(st, rn):
        vals = {f[2] for f in st if f[0] == "val" and f[1] == rn}
        return vals.pop() if len(vals) == 1 else None

    while wl:
        i = wl.pop()
        st = state_in[i]
        _, op, args = insns[i]
        # destination write kills facts on that register; a LOAD
        # consumes the OLD base/index first and writes afterwards
        # (ldr xN, [xN, xIdx] still fires), other writes kill before.
        # Stores READ their source register — never a write (16:15
        # finding 4: strb/strh variants were killing live bases).
        is_load = _is_load(op)
        is_store = _is_store(op)
        dest = regnum(args.split(",")[0].strip()) \
            if args and not is_store else None
        writes = dest is not None and op not in no_write \
            and not is_store
        # pair second destination + pre/post-index base writeback
        # (17415 coverage-critic): both are writes the first-token
        # dest extraction never saw; loads apply them consume-then-
        # write below, non-load writes kill before the access
        dest2 = regnum(pair_second_dest(op, args) or "")
        wb = regnum(writeback_base(op, args) or "")
        st_in = st    # movk needs the PRIOR value before the kill
        def _kill_regs(state, rns):
            return frozenset(f for f in state
                             if f[1] not in rns
                             and not (f[0] == "idx" and f[3] in rns)
                             and not (f[0] == "pre" and f[3] in rns))
        if writes and not is_load:
            st = _kill_regs(st, {dest})
        if wb is not None and not is_load:
            st = _kill_regs(st, {wb})
        if dest2 is not None and not is_load:
            st = _kill_regs(st, {dest2})
        out = st
        if is_load or is_store:
            mo = off_re.search(args)
            if mo:
                v = int_imm(mo.group(2))
                if MARKER_BASE <= v <= MARKER_BASE + 8 * 0xFF \
                        and (v - MARKER_BASE) % 8 == 0:
                    found.add((v - MARKER_BASE) // 8)
                bn = regnum(mo.group(1))
                # pre-index addresses with the NEW base (base+imm):
                # a live split fact on the OLD value is not this
                # access's base — suppress; post-index uses the OLD
                # base and keeps the evidence (18778 D-form ruling)
                if _WB_PRE.search(args) is None:
                    for f in st:
                        if f[0] == "split" and f[1] == bn \
                                and v % 8 == 0 and v <= 8 * 0xFF:
                            found.add(v // 8)
            mu = use.search(args)
            if mu:
                bn = regnum(mu.group(1))
                new = set()
                for f in st:
                    if f[0] == "pre":
                        # a write to this base after materialization
                        # and before the binding access kills only
                        # the matching unbound idx facts
                        if f[3] == bn:
                            continue
                        new.add(f)
                        continue
                    if f[0] != "idx":
                        new.add(f)
                        continue
                    _, rn, slot, bound = f
                    if bound is None:
                        if any(p[0] == "pre" and p[1] == rn
                               and p[2] == slot and p[3] == bn
                               for p in st):
                            continue    # base rewritten before bind
                        # section-26 wave: a val fact on the FIRST-BIND
                        # base from a pair SECOND destination or a
                        # writeback means the base was rewritten to an
                        # unknown value through a NON-window address —
                        # binding dead (kill_regidx_base_second_dest).
                        # A FIRST-destination val fact is a visible
                        # REBUILD under the v9 contract and must bind
                        # (post-call base loads, j5 twin); same-index
                        # loads (E1 family) consume the old base at the
                        # binding access itself, consume-then-write
                        # fires before the rewrite
                        if any(p[0] in ("val2", "wbval") and p[1] == bn
                               for p in st) \
                                and not (is_load and dest == bn):
                            continue    # base rewritten before bind
                        if any(p[0] == "call" for p in st) \
                                and _caller_saved(bn) \
                                and not any(p[0] == "val" and p[1] == bn
                                            for p in st):
                            continue    # first-bind base caller-saved
                            # AFTER a call with NO post-call write to
                            # it: the pre-call binding never existed
                            # (test :2233 rich side). A post-call WRITE
                            # (e.g. ldr x8,[x20]) is a NEW base fact and
                            # must bind (P0-B ruling §3: real
                            # _rtclock_intr's 9 slots ride post-call
                            # loads); val facts on caller-saved regs
                            # cannot predate the call — the call filter
                            # kills them — so any val fact here IS a
                            # post-call write. Without a call the plain
                            # P3-e semantics apply unchanged.
                        found.add(slot)
                        new.add(("idx", rn, slot, bn))
                    elif bound == bn:
                        found.add(slot)
                        new.add(f)
                    # different base: binding dead, fact dropped
                out = frozenset(new)
            if is_load and writes:
                # consume-then-write: the load fired on the OLD value,
                # the destination write still kills afterwards
                out = frozenset(f for f in out
                                if f[1] != dest
                                and not (f[0] == "idx" and f[3] == dest)
                                and not (f[0] == "pre" and f[3] == dest))
                out = out | {("val", dest, None)}
            if is_load:
                # pair second destination / base writeback on loads:
                # the access consumed the OLD registers, then both are
                # rewritten to unknown values (loaded data / base+imm).
                # Distinct fact kinds: a first-dest "val" is a v9
                # REBUILD that may bind; "val2"/"wbval" are non-window
                # rewrites that kill a first bind (section-26 wave)
                if dest2 is not None:
                    out = _kill_regs(out, {dest2})
                    out = out | {("val2", dest2, None)}
                if wb is not None:
                    out = _kill_regs(out, {wb})
                    out = out | {("wbval", wb, None)}
            if is_store and wb is not None:
                # store writeback: no destination write, base rewritten
                out = _kill_regs(out, {wb}) | {("wbval", wb, None)}
            if wb is not None:
                # writeback is an ACCUMULATING rewrite (base+imm), not
                # a rebuild: mark every live unbound idx fact so a
                # later first bind on this base is rejected until a
                # real rebuild load clears the mark (18778 B/C forms)
                out = out | {("pre", f[1], f[2], wb)
                             for f in st
                             if f[0] == "idx" and f[3] is None}
        elif op in ("mov", "movz", "movk", "add", "sub"):
            rn = regnum(args.split(",")[0].strip())
            m = re.match(r"^[wx]\d+, #(0x[0-9a-f]+|\d+)$", args)
            mk = re.match(r"^[wx]\d+, #(0x[0-9a-f]+|\d+), lsl #(\d+)$",
                          args)
            lsl = re.search(r"#15, lsl #12|#0xf, lsl #12", args)
            v = None
            if op == "movk":
                # movk keeps the bits it does not overwrite; the value
                # is provable only when the prior value is known
                prior = _prior_val(st_in, rn)
                if prior is not None:
                    if mk:
                        imm, sh = int_imm(mk.group(1)), int(mk.group(2))
                        mask = 0xFFFF << sh
                        v = (prior & ~mask & 0xFFFFFFFF) \
                            | ((imm << sh) & mask)
                    elif m:
                        v = (prior & ~0xFFFF & 0xFFFFFFFF) \
                            | int_imm(m.group(1))
            elif m and op in ("mov", "movz"):
                v = int_imm(m.group(1))
            elif mk and op in ("mov", "movz"):
                v = (int_imm(mk.group(1)) << int(mk.group(2))) & 0xFFFFFFFF
            elif lsl and op == "add":
                # registered boundary (anchor-and-hostscoped ruling
                # §3.2): add #15,lsl#12 allows an unprovable source —
                # consumer base identity + real-host uniqueness carry
                # the evidence; add WITHOUT lsl is an accumulation,
                # never a materialization
                v = MARKER_BASE
            if rn is not None:
                # the materializer rewrite already killed old facts
                # on rn above; record the exact value (None = unknown)
                out = out | {("val", rn, v)}
                if v is not None:
                    if v == MARKER_BASE:
                        out = out | {("split", rn)}
                    elif MARKER_BASE < v <= MARKER_BASE + 8 * 0xFF \
                            and (v - MARKER_BASE) % 8 == 0:
                        slot = (v - MARKER_BASE) // 8
                        out = out | {("idx", rn, slot, None)}
                # any write to a register marks it as a rewritten
                # base for every live unbound idx fact (pre-binding
                # rewrite tracking; a later load of that register
                # clears the mark via the load-dest path above)
                out = out | {("pre", f[1], f[2], rn)
                             for f in st
                             if f[0] == "idx" and f[3] is None}
        elif writes:
            # non-materializing write (cset/mrs/orr/...): value unknown
            out = out | {("val", dest, None)}
            out = out | {("pre", f[1], f[2], dest)
                         for f in st
                         if f[0] == "idx" and f[3] is None}
        elif op in ("bl", "blr"):
            out = frozenset(f for f in out if _fact_survives_call(f))
            # path-level call marker: an unbound idx binding to a
            # caller-saved base AFTER a call never had a pre-call
            # binding (reg -1 never matches a real write kill)
            out = out | {("call", -1)}
        for s in succ[i]:
            merged = state_in.get(s, frozenset()) | out
            if merged != state_in.get(s):
                state_in[s] = merged
                wl.append(s)
    return found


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

    Two input modes (measured root cause, 2026-12-11 dry-run rc1):
      plain (op, args) pairs — synthetic streams without addresses; the
        linear reachability/liveness model below applies unchanged.
      rich (addr, op, args) triples — real disassembly; a linear scan
        cannot model multi-block functions: _rtclock_intr keeps its
        0x4D/0xC3 consumers in tail blocks AFTER the main-flow ret
        (entered by forward cbz edges, base register rewritten only on
        OTHER paths). Rich streams get an intra-function CFG with
        path-local register liveness instead.
    """
    # comment-anchor hardening (58622 ledger section 14): objdump may
    # append an inline comment (" ; =62392") after the operand list;
    # the $-anchored use/off_re matchers would silently drop such
    # accesses. Truncate at the first semicolon BEFORE either model
    # runs — dual-model synchronized at this single dispatch point.
    # Real corpus impact measured zero (the only comment line in all
    # four images is a cmp immediate, not a mem op); behavior-
    # preserving hardening locked by synthetic red-green twins.
    if insns and len(insns[0]) == 3:
        return _slot_offsets_rich(
            [(a, op, args.split(";", 1)[0].rstrip())
             for a, op, args in insns])
    insns = [(op, args.split(";", 1)[0].rstrip()) for op, args in insns]
    def regnum(tok):
        m = re.match(r"^[wx](\d+)$", tok.strip())
        return int(m.group(1)) if m else None

    # audit findings 40/46 + 58622 split ruling: ONE reachability and
    # register-liveness model shared by all three codegen shapes —
    #   * a consumer after an unconditional b/ret is unreachable and
    #     never counts as evidence (folded included);
    #   * bl/blr clobber caller-saved x0-x18 (index AND base alike);
    #     x19-x28 are callee-saved and survive;
    #   * a write to the materializing register (w/x alias) or to the
    #     bound base register kills the binding.
    # split: the access base must BE the materializing register and the
    # materialization must still be live at the consumer (the old
    # function-level has_base boolean bound nothing). regidx: the
    # renamed-index consumer stays a documented boundary (P3-e) — it
    # fires only while the materialization is live and no base rewrite
    # intervened; the base binds at the materialization's own consumer.
    def _is_load(op2):
        return op2.startswith(("ldr", "ldur")) or op2 in PAIR_LOAD_OPS

    def _is_store(op2):
        return op2.startswith(("str", "stur")) or op2 in PAIR_STORE_OPS

    def _caller_saved(n2):
        # x30 (lr) written by bl; sp (None) not callee-saved either
        return n2 is None or n2 <= 18 or n2 == 30

    def writes_reg(op2, args2, n2):
        if op2 in ("cmp", "cmn", "tst", "cbz", "cbnz",
                   "tbz", "tbnz", "b", "bl", "blr", "ret"):
            return False
        # pair second destination and pre/post-index base writeback are
        # writes too (17415 coverage-critic, module-level shared helpers)
        if regnum(pair_second_dest(op2, args2) or "") == n2:
            return True
        if regnum(writeback_base(op2, args2) or "") == n2:
            return True
        dest = args2.split(",")[0].strip()
        return regnum(dest) == n2 and not _is_store(op2)

    # zero-scale extended index: same contract as the rich model above
    # (contract-and-zeroscale-ruling §2, dual-model synchronized)
    use = re.compile(r"\[(sp|[wx]\d+), ([wx]\d+)"
                     r"(?:, (?:sxtw|uxtw|sxtx|uxtx|lsl)(?: #0)?)?\]"
                     r"(?:!|, #(0x[0-9a-f]+|\d+))?$")
    off_re = re.compile(r"\[(sp|[wx]\d+), #(0x[0-9a-f]+|\d+)\]"
                        r"(?:!|, #(0x[0-9a-f]+|\d+))?$")
    found = set()
    for idx, (op, args) in enumerate(insns):
        # folded: full-offset immediate in the access itself; no
        # materialization needed, but reachability still applies
        if _is_load(op) or _is_store(op):
            mo = off_re.search(args)
            if mo:
                v = int_imm(mo.group(2))
                if MARKER_BASE <= v <= MARKER_BASE + 8 * 0xFF \
                        and (v - MARKER_BASE) % 8 == 0:
                    live = True
                    for op2, _ in insns[:idx]:
                        if op2 in ("b", "ret"):
                            live = False   # unreachable: never evidence
                            break
                    if live:
                        found.add((v - MARKER_BASE) // 8)
            continue
        # materialization events: split base (#61440 / #15, lsl #12)
        # or regidx full offset (#61440 + 8*slot)
        if op not in ("mov", "movz", "movk", "add", "sub"):
            continue
        n = regnum(args.split(",")[0].strip())
        if n is None:
            continue
        m = re.match(r"^[wx]\d+, #(0x[0-9a-f]+|\d+)$", args)
        mk = re.match(r"^[wx]\d+, #(0x[0-9a-f]+|\d+), lsl #(\d+)$", args)
        lsl = re.search(r"#15, lsl #12|#0xf, lsl #12", args)
        if op == "movk":
            # movk keeps unoverwritten bits; provable only with a
            # known prior value (linear scan back to the last write)
            prior = None
            for op2, args2 in reversed(insns[:idx]):
                if op2 in ("b", "ret"):
                    break
                # defect k (three-generation inherited, fixture 268665bd):
                # AAPCS64 x0-x18 are caller-saved, so a mov BEFORE a
                # bl/blr proves nothing about the register AFTER the
                # call; the joined pair would be a fabricated base
                # write. Stop the backscan at the call for caller-saved
                # targets; callee-saved x19-x28 survive calls and keep
                # scanning (C4/C7 stay green).
                if op2 in ("bl", "blr") and n <= 18:
                    break
                d2 = args2.split(",")[0].strip() if args2 else ""
                # a pair's SECOND destination is a write too (unknown
                # loaded value): stop the scan instead of skipping past
                # it to a stale materialization (17415 coverage-critic)
                if regnum(pair_second_dest(op2, args2) or "") == n:
                    break
                # a pre/post-index WRITEBACK rewrites its base to an
                # unknown base+imm — never a provable prior; the scan
                # skipped past it to a stale mov (17415 backscan wave:
                # plain false fire, rich val-fact twin correctly empty)
                if regnum(writeback_base(op2, args2) or "") == n:
                    break
                if regnum(d2) != n or _is_store(op2):
                    continue
                m2 = re.match(r"^[wx]\d+, #(0x[0-9a-f]+|\d+)$", args2)
                mk2 = re.match(
                    r"^[wx]\d+, #(0x[0-9a-f]+|\d+), lsl #(\d+)$", args2)
                if op2 in ("mov", "movz") and m2:
                    prior = int_imm(m2.group(1))
                elif op2 in ("mov", "movz") and mk2:
                    # shifted-prefix prior (17415 boundary observation,
                    # adjudicated 2026-12-11 18:51): mov/movz with lsl
                    # materializes imm<<shift exactly like the rich
                    # model's mk branch; the bare-immediate-only scan
                    # left these priors unprovable and dropped the slot
                    prior = (int_imm(mk2.group(1))
                             << int(mk2.group(2))) & 0xFFFFFFFF
                break    # any other write: value unknown
            if prior is None:
                continue
            if mk:
                imm, sh = int_imm(mk.group(1)), int(mk.group(2))
                mask = 0xFFFF << sh
                v = (prior & ~mask & 0xFFFFFFFF) | ((imm << sh) & mask)
            elif m:
                v = (prior & ~0xFFFF & 0xFFFFFFFF) | int_imm(m.group(1))
            else:
                continue
        elif m and op in ("mov", "movz"):
            v = int_imm(m.group(1))
        elif mk and op in ("mov", "movz"):
            v = (int_imm(mk.group(1)) << int(mk.group(2))) & 0xFFFFFFFF
        elif lsl and op == "add":
            # registered boundary: add #15,lsl#12 allows an unprovable
            # source (ruling §3.2); add WITHOUT lsl is an accumulation
            v = MARKER_BASE
        else:
            continue
        is_split = (v == MARKER_BASE)
        is_regidx = (MARKER_BASE < v <= MARKER_BASE + 8 * 0xFF
                     and (v - MARKER_BASE) % 8 == 0)
        if not (is_split or is_regidx):
            continue
        # materialization reachability (58622 corrected v3-v4 ruling):
        # a materializer after an unconditional b/ret with no way back
        # is dead code — same prefix rule the folded branch applies.
        # Plain streams only; rich streams use CFG reachability above.
        if any(op2 == "ret" or (op2 == "b" and not args2.startswith("."))
               for op2, args2 in insns[:idx]):
            continue
        # regidx base binding: the base register is named by the FIRST
        # regidx access after the materialization (bound BEFORE the
        # consumer fires, so a rewrite between binding and consumer
        # kills the evidence); for split the base IS the materializer.
        base_n, base_bound = (n, True) if is_split else (None, False)
        bind_pos = idx if is_split else None
        if not is_split:
            for j in range(idx + 1, len(insns)):
                op2, args2 = insns[j]
                if op2 in ("b", "ret"):
                    break
                if op2 in ("bl", "blr"):
                    # the base named after the call is a NEW value; the
                    # pre-call binding never existed — keep scanning
                    continue
                mu0 = use.search(args2)
                if mu0 and (_is_load(op2) or _is_store(op2)):
                    base_n, base_bound = regnum(mu0.group(1)), True
                    bind_pos = j
                    # a binding-access LOAD also writes its destination:
                    # ldr x8,[x20] both names AND rebuilds x8 — that
                    # post-materialization load write clears any
                    # rewrite mark (v9 minrepro B, rich val-fact twin)
                    # writeback FIRST access (17415 coverage-critic):
                    # the binding instruction itself rewrites the base
                    # to base+imm, the binding never survives it —
                    # scan on for a later rebuild instead of binding
                    if writeback_base(op2, args2) is not None:
                        base_n, base_bound = None, False
                        bind_pos = None
                        continue
                    break
            if base_bound:
                # Unified-contract bind decision (58622 v9-ruling §5,
                # plain twin of the rich pre/call/val facts): scan the
                # FULL prefix up to the binding access.
                #  - a non-load write to the base AFTER the
                #    materialization marks it rewritten
                #    (PRECONSUMER_BASE_REWRITE); a later LOAD into the
                #    base clears the mark: its address (e.g. [x20])
                #    consumes neither idx nor old base, so the load is
                #    a visible-write REBUILD, not consume-then-write
                #    (write-then-load twin, rich lock :3058).
                #  - ANY call in the prefix (including BEFORE the
                #    materializer — the old consumer loop only saw
                #    post-materialization calls) requires a visible
                #    write to a caller-saved base AFTER the last call;
                #    without one the base is callee-clobbered residue
                #    (rich :3164 lock; real impact: zero fired sites).
                last_call = None
                for k in range(bind_pos):
                    if insns[k][0] in ("bl", "blr"):
                        last_call = k
                killed = False
                post_write = False
                for k in range(bind_pos):
                    o2, a2 = insns[k]
                    if not writes_reg(o2, a2, base_n):
                        continue
                    if writeback_base(o2, a2) is not None:
                        # writeback is an ACCUMULATING rewrite of the
                        # base (base+imm), never a REBUILD — it sets
                        # the rewrite mark, it never clears it
                        # (18778 B/C forms, rich pre-mark twin)
                        if k > idx:
                            killed = True
                    elif _is_load(o2):
                        if k > idx:
                            killed = False   # load rebuild clears mark
                    elif k > idx:
                        killed = True        # rewrite before bind
                    if last_call is not None and k > last_call:
                        post_write = True
                if killed or (last_call is not None
                              and _caller_saved(base_n)
                              and not post_write):
                    continue
        for j in range(idx + 1, len(insns)):
            op2, args2 = insns[j]
            if op2 in ("b", "ret"):
                break                      # unreachable beyond transfer
            if op2 in ("bl", "blr"):
                if _caller_saved(n):
                    break                  # caller-saved materializer dead
                if base_bound and _caller_saved(base_n) \
                        and j > bind_pos:
                    break                  # caller-saved base clobbered
                    # (pre-bind calls were judged by the bind decision)
                continue
            # a LOAD consumes the OLD base/index first and writes its
            # destination afterwards (ldrb w10,[x8,w10] still fires);
            # other writes kill before the access
            load2 = _is_load(op2)
            if not load2 and writes_reg(op2, args2, n):
                break                      # materializer rewritten: dead
            if not load2 and base_bound and writes_reg(op2, args2, base_n) \
                    and j > bind_pos:
                break                      # base rewritten: binding dead
            if is_split:
                mo = off_re.search(args2)
                if (_is_load(op2) or _is_store(op2)) and mo \
                        and regnum(mo.group(1)) == n:
                    v2 = int_imm(mo.group(2))
                    # pre-index addresses with the NEW base (base+imm),
                    # the live materialization is not this access's
                    # base — suppress; post-index uses the OLD base
                    # (18778 D-form ruling, rich twin)
                    if v2 % 8 == 0 and v2 <= 8 * 0xFF \
                            and _WB_PRE.search(args2) is None:
                        found.add(v2 // 8)
                    # consume-then-write: a load into the base itself
                    # kills the binding; otherwise keep scanning —
                    # one live base feeds EVERY consumer (16:15 #3)
                    if _is_load(op2) and writes_reg(op2, args2, n):
                        break
                # pair second destination / pre-post-index writeback
                # on an access through ANOTHER base (17415 coverage-
                # critic): the split materializer itself is rewritten
                # to an unknown value — dead AFTER this instruction
                if (load2 or _is_store(op2)) and n in (
                        regnum(writeback_base(op2, args2) or ""),
                        regnum(pair_second_dest(op2, args2) or "")):
                    break
                # section-26 wave (58622 kill-lock design): a pair FIRST
                # destination overwriting the split materializer through
                # a NON-window address is an unknown-value rewrite —
                # dead. The window-address case already fired above
                # under consume-then-write; this kill only reaches
                # accesses whose address did not read the old value
                # (rich val-fact twin was already correct-empty).
                if load2 and writes_reg(op2, args2, n):
                    break
                continue
            # regidx: P3-e renamed-index boundary fires only while the
            # materialization and the bound base are both live
            mu = use.search(args2)
            if (_is_load(op2) or _is_store(op2)) and mu:
                if base_bound and regnum(mu.group(1)) != base_n:
                    break                  # different base: binding dead
                found.add((v - MARKER_BASE) // 8)
                break
            # pair second destination / writeback through another base:
            # the access consumed OLD registers, then the materializer
            # or the bound base is rewritten to an unknown value
            if load2 or _is_store(op2):
                wb2 = regnum(writeback_base(op2, args2) or "")
                d22 = regnum(pair_second_dest(op2, args2) or "")
                # section-26 wave: the j>=bind_pos gate is dropped —
                # pair_second_dest/writeback_base never name the base
                # REGISTER of the access itself (second dest and wb
                # target are other operands), so a hit here is always
                # a rewrite through a NON-window address; gating on
                # j>=bind_pos skipped the rewrite when the binding
                # access was the NEXT instruction (kill_regidx_base_
                # second_dest: ldp x8,x20,[x21] rewrites x20 before the
                # final [x20,x12] binds — rich twin correct-empty)
                if n in (wb2, d22) \
                        or (base_bound and base_n in (wb2, d22)):
                    break
            if load2 and writes_reg(op2, args2, n):
                # defect j (adjudicated 2026-12-11, atomicity second
                # wave): a load overwriting the INDEX materializer is
                # ALWAYS dead — the loaded value is unknown, and the
                # consume-then-write case (address reads the old index)
                # is dead too. The REBUILD rule below belongs to bound
                # BASES only; applying it to the index turned ldr/ldp
                # overwrites into false fires (rich val-fact twin was
                # already correct-empty on all three overwrite forms).
                break
            if load2 and base_bound and writes_reg(op2, args2, base_n):
                # consume-then-write kills ONLY when the load's ADDRESS
                # reads the register it overwrites (ldr w10,[x8,w10],
                # ldr x8,[x8,#8]). ldr x8,[x20] consumes neither idx
                # nor base: it is a visible-write REBUILD under the
                # unified contract — binding stays live (v9 minrepro B,
                # rich val-fact twin; was an unconditional kill)
                dest2 = regnum(args2.split(",")[0].strip())
                addr2 = args2.split(",", 1)[1] if "," in args2 else ""
                if any(regnum(t) == dest2
                       for t in re.findall(r"\b[wx]\d+\b", addr2)):
                    break                  # old value consumed: dead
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
    """Write via same-directory UNIQUE tmp + os.replace (storage-audit
    finding 42: no truncated final file; audit finding 48: a fixed .tmp
    name let two concurrent writers collide — one crashed on a missing
    tmp the other had already renamed away, or silently published the
    other's bytes. mkstemp gives each writer its own name; failure
    cleanup removes only that writer's own tmp)."""
    path = Path(path)
    fd, tmp_name = tempfile.mkstemp(dir=str(path.parent),
                                    prefix=path.name + ".", suffix=".tmp")
    tmp = Path(tmp_name)
    try:
        with os.fdopen(fd, "w") as fh:
            fh.write(text)
        os.replace(tmp, path)
    finally:
        if tmp.exists():
            tmp.unlink()


def disassemble(macho, out_path):
    out_path = Path(out_path)
    # audit finding 48: unique same-directory tmp, own-file cleanup only
    fd, tmp_name = tempfile.mkstemp(dir=str(out_path.parent),
                                    prefix=out_path.name + ".",
                                    suffix=".tmp")
    tmp = Path(tmp_name)
    try:
        with os.fdopen(fd, "w") as fh:
            p = subprocess.run(["xcrun", "objdump", "-d", str(macho)],
                               stdout=fh, stderr=subprocess.PIPE, text=True)
        if p.returncode != 0:
            raise SystemExit("objdump failed: %s" % p.stderr[-500:])
        os.replace(tmp, out_path)
    finally:
        if tmp.exists():
            tmp.unlink()


# --- LLVM 17 -> 14 dialect normalizer (exp-30b plan B, six locks) ---------
# The runner (Xcode 16.4, Apple LLVM 17.0.0) re-disassembles the candidate
# in a third objdump dialect; the frozen evidence was authored with Apple
# LLVM 14.0.3. This normalizer maps the measured 17 dialect back to the
# frozen 14 bytes AFTER disassemble() and BEFORE parse. It is anchored on
# the frozen authoring identity: a fused big-endian byte word marks a 17
# line; a file mixing fused-word lines with 14-style byte-column lines is
# corruption and fails closed. The 19 LLVM-17-only decodes (6 smc + 13
# ASCII-pool SVE misdecodes) are whitelist-mapped back to <unknown> by
# addr+word double key; any mnemonic outside the measured 328-word 14
# vocabulary that is not whitelisted fails closed. adrp annotations are
# recomputed deterministically (the 14 symbolization bug: reference =
# pc + (imm21 << 2), nearest preceding no-debug symbol, same-address ties
# take the last in file order); the symbol table is a required input and
# an empty parse fails closed. Full-file byte equality against the frozen
# 14 is lock 1; passthrough of an already-14 file is lock 2.
OPS14_VOCAB = frozenset((
    '<unknown>', 'adc', 'adcs', 'add', 'add.16b', 'add.2d', 'add.2s',
    'add.4s', 'add.8b', 'addp.2d', 'adds', 'addv.4s', 'addv.8h', 'adr',
    'adrp', 'and', 'and.16b', 'and.8b', 'ands', 'asr', 'at', 'b', 'b.eq',
    'b.ge', 'b.gt', 'b.hi', 'b.hs', 'b.le', 'b.lo', 'b.ls', 'b.lt', 'b.mi',
    'b.ne', 'b.pl', 'b.vc', 'b.vs', 'bfi', 'bfxil', 'bic', 'bic.16b',
    'bic.2s', 'bic.4s', 'bic.8b', 'bics', 'bif.16b', 'bif.8b', 'bit.16b',
    'bit.8b', 'bl', 'blr', 'br', 'brk', 'bsl.16b', 'cbnz', 'cbz', 'ccmn',
    'ccmp', 'cinc', 'cinv', 'clrex', 'clz', 'cmeq.16b', 'cmeq.2d',
    'cmeq.2s', 'cmeq.4s', 'cmeq.8b', 'cmeq.8h', 'cmgt.2d', 'cmgt.2s',
    'cmhi', 'cmhi.16b', 'cmhi.2d', 'cmhi.4s', 'cmhs.2d', 'cmlt.16b',
    'cmlt.2d', 'cmlt.4s', 'cmn', 'cmp', 'cmtst.2s', 'cmtst.4s', 'cneg',
    'cnt.8b', 'csel', 'cset', 'csetm', 'csinc', 'csinv', 'csneg', 'dc',
    'dmb', 'dsb', 'dup.16b', 'dup.2d', 'dup.2s', 'dup.4s', 'dup.8h', 'eor',
    'eor.16b', 'eor.8b', 'eret', 'ext.16b', 'ext.8b', 'extr', 'fadd',
    'fccmp', 'fcmp', 'fcvt', 'fcvtzs', 'fcvtzu', 'fdiv', 'fmadd', 'fmov',
    'fmul', 'fneg.2d', 'fsub', 'hint', 'ic', 'isb', 'ld1.2s', 'ld1.4s',
    'ld1.d', 'ld1.s', 'ld1r.2d', 'ld1r.2s', 'ld2.2d', 'ld2.8h', 'ld3.2d',
    'ld4.4s', 'ld4.8h', 'ldar', 'ldarb', 'ldaxr', 'ldaxrb', 'ldaxrh',
    'ldnp', 'ldp', 'ldpsw', 'ldr', 'ldrb', 'ldrh', 'ldrsb', 'ldrsh',
    'ldrsw', 'ldur', 'ldurb', 'ldurh', 'ldursb', 'ldursh', 'ldursw',
    'ldxp', 'ldxr', 'ldxrb', 'ldxrh', 'lsl', 'lsr', 'madd', 'mla.2s',
    'mneg', 'mov', 'mov.16b', 'mov.b', 'mov.d', 'mov.h', 'mov.s', 'movi',
    'movi.16b', 'movi.2d', 'movi.2s', 'movi.4h', 'movi.4s', 'movi.8b',
    'movk', 'movz', 'mrs', 'msr', 'msub', 'mul', 'mul.2s', 'mvn',
    'mvn.16b', 'mvni.2s', 'mvni.4s', 'neg', 'neg.16b', 'neg.2d', 'negs',
    'nop', 'orn', 'orn.16b', 'orr', 'orr.16b', 'orr.2s', 'orr.4s',
    'orr.8b', 'orr.8h', 'prfm', 'rbit', 'ret', 'rev', 'rev16', 'rev16.16b',
    'rev32.16b', 'rev32.8b', 'rev64.16b', 'rev64.2s', 'rev64.4s',
    'rev64.8b', 'ror', 'sbc', 'sbfiz', 'sbfx', 'scvtf', 'sdiv', 'shl.16b',
    'shl.2d', 'shl.4s', 'smaddl', 'smax.2s', 'smax.4s', 'smulh', 'smull',
    'sqshl', 'sshll.2d', 'sshll.4s', 'sshll.8h', 'sshll2.4s', 'sshll2.8h',
    'st1.2s', 'st1.4s', 'st1.h', 'st2.2d', 'st3.2d', 'stlr', 'stlrb',
    'stlxr', 'stlxrb', 'stlxrh', 'stnp', 'stp', 'str', 'strb', 'strh',
    'stur', 'sturb', 'sturh', 'stxp', 'stxr', 'stxrb', 'stxrh', 'sub',
    'sub.2d', 'sub.2s', 'sub.4s', 'subs', 'sxtb', 'sxth', 'sxtw',
    'tbl.16b', 'tbnz', 'tbz', 'tlbi', 'trn2.4s', 'trn2.8h', 'tst',
    'uabdl2.4s', 'uadalp.2d', 'uaddl.2d', 'uaddl2.2d', 'uaddlv.4s',
    'uaddlv.8b', 'uaddw.2d', 'uaddw.4s', 'uaddw2.2d', 'uaddw2.4s', 'ubfiz',
    'ubfx', 'ucvtf', 'udf', 'udiv', 'umaddl', 'umax.2s', 'umaxv.16b',
    'umaxv.4h', 'umaxv.8b', 'umin.8h', 'uminv.16b', 'umlal2.4s',
    'umlsl2.4s', 'umov.b', 'umov.h', 'umsubl', 'umulh', 'umull',
    'uqshl.2d', 'uqsub.8h', 'uqxtn.4h', 'uqxtn2.8h', 'ushl.2d', 'ushl.2s',
    'ushl.4s', 'ushll.2d', 'ushll.4s', 'ushll.8h', 'ushll2.2d',
    'ushll2.4s', 'ushll2.8h', 'ushr.2d', 'ushr.2s', 'usra.2s', 'usubl2.4s',
    'uzp1.16b', 'uzp1.4h', 'uzp1.4s', 'uzp1.8b', 'uzp1.8h', 'uzp2.4s',
    'wfe', 'wfi', 'xtn.2s', 'xtn.4h', 'xtn.8b', 'yield', 'zip1.2s',
    'zip1.4s', 'zip1.8h', 'zip2.4s', 'zip2.8h',
))

DIALECT17_WHITELIST = {
    'fffffff00723d470': ('04030201', 'subr'),
    'fffffff00723d4a8': ('04030201', 'subr'),
    'fffffff00723d4fc': ('04030201', 'subr'),
    'fffffff00723d52c': ('04030201', 'subr'),
    'fffffff00723d5b0': ('04030201', 'subr'),
    'fffffff00723d9ac': ('80808081', 'fmopa'),
    'fffffff00725173c': ('65637865', 'fnmls'),
    'fffffff007251754': ('65732031', 'fmls'),
    'fffffff007251770': ('65637865', 'fnmls'),
    'fffffff007251788': ('65732031', 'fmls'),
    'fffffff007251a10': ('65657250', 'fnmls'),
    'fffffff00725b16c': ('444b2e52', 'cmla'),
    'fffffff00725b174': ('65732073', 'fmls'),
    'fffffff00725b750': ('d4000223', 'smc'),
    'fffffff00765f328': ('d4000003', 'smc'),
    'fffffff00765f428': ('d4000003', 'smc'),
    'fffffff00765f654': ('d4000003', 'smc'),
    'fffffff00765f70c': ('d4000003', 'smc'),
    'fffffff00765f72c': ('d4000003', 'smc'),
}

# ops whose immediate stays hex in BOTH generations (logical-imm / brk /
# movi forms); their shift amounts are decimal in both and stay untouched.
HEX_KEEP_OPS = frozenset((
    "and", "orr", "tst", "ands", "eor", "brk", "movi.2d", "movi",
))
# composite-value comment ops (1232 measured): hex -> decimal, one space
# before ';'. mov materialization comments (123573) are dropped: the frozen
# 14 mov lines carry no comment.
COMMENT_HEX_OPS = frozenset(("cmp", "add", "sub", "cmn", "adds", "subs"))
_INS17 = re.compile(r"^([0-9a-f]+): ([0-9a-f]{8})     \t(\S+)\t?(.*)$")
_INS14_COL = re.compile(r"^([0-9a-f]+): (?:(?:[0-9a-f]{2} )+) \t")
_SYMROW = re.compile(r"^([0-9a-f]{16}) (.{7}) (\S+) (.*)$")
_IMM_HEX = re.compile(r"#(-?)0x([0-9a-f]+)")
_ADR17 = re.compile(r"^([wx]\d+), (0x[0-9a-f]+)(?: <[^>]*>)?$")
_ADRP17 = re.compile(r"^([wx]\d+), (0x[0-9a-f]+)(?: <[^>]*>)?$")


def parse_symtab(text):
    """objdump -t rows -> [(addr, name)] in file order, debug (d) entries
    filtered. An empty parse fails closed: a vacuous symbol table would
    make every adrp annotation bare and silently pass lock 1."""
    out = []
    for line in text.split("\n"):
        m = _SYMROW.match(line)
        if not m:
            continue
        addr, flags, _section, name = m.groups()
        if "d" in flags:
            continue
        # LLVM 17 objdump -t prints ELF visibility as a leading name
        # token (measured dispatch 48813926632: 1926 adrp annotations
        # carried "<.hidden sym+off>" where the frozen 14 has "<sym+off>").
        # The 14 -t never prints it (committed fixture: zero occurrences),
        # so strip the leading token to recover the 14 name. Only the
        # measured ".hidden " prefix is stripped; any other prefix stays
        # and diverges downstream (fail closed at the stripped comparison).
        if name.startswith(".hidden "):
            name = name[len(".hidden "):]
        out.append((int(addr, 16), name))
    if not out:
        raise SystemExit("symbol table parse empty: adrp rule input missing")
    return out


def adrp_imm21(word):
    immlo = (word >> 29) & 3
    immhi = (word >> 5) & 0x7FFFF
    imm21 = (immhi << 2) | immlo
    if imm21 & (1 << 20):
        imm21 -= 1 << 21
    return imm21


def adrp_reference(pc, word):
    # LLVM 14 symbolizes the adrp immediate shifted by 2, not 12: the
    # annotation lookup reference is pc + (imm21 << 2). The DISPLAYED
    # address is the correct semantic page (pc & ~0xfff) + (imm21 << 12);
    # these are different quantities (18778 rebuttal conflated them).
    return pc + (adrp_imm21(word) << 2)


def _annotation_sorted(ref, sorted_syms, addrs):
    i = bisect.bisect_right(addrs, ref) - 1
    if i < 0:
        return None
    addr, name = sorted_syms[i]
    off = ref - addr
    if off == 0:
        return "<%s>" % name
    return "<%s+0x%x>" % (name, off)


def adrp_annotation(ref, symbols):
    """Nearest preceding symbol at ref; same-address ties take the LAST
    in file order. symbols is a file-order [(addr, name)] list."""
    ordered = sorted(((a, n) for a, n in symbols),
                     key=lambda t: t[0])
    # stable sort keeps file order within equal addr; the last entry at
    # the max addr <= ref is therefore the last file-order tie
    addrs = [a for a, _ in ordered]
    return _annotation_sorted(ref, ordered, addrs)


def _convert_imms(rest, op):
    if op in HEX_KEEP_OPS:
        return rest
    return _IMM_HEX.sub(lambda m: "#%s%d" % (m.group(1), int(m.group(2), 16)),
                        rest)


def _normalize_line17(addr, word_hex, op, rest, symbols_ctx):
    pc = int(addr, 16)
    word = int(word_hex, 16)
    entry = DIALECT17_WHITELIST.get(addr)
    if entry is not None and entry == (word_hex, op):
        op14, args14 = "<unknown>", ""
    elif op not in OPS14_VOCAB:
        raise SystemExit("unwhitelisted LLVM-17 decode %s %s at %s"
                         % (word_hex, op, addr))
    else:
        op14 = op
        args14 = rest
        # comment classification
        if ";" in args14:
            body, comment = args14.split(";", 1)
            comment = comment.strip()
            if op == "mov":
                args14 = body.rstrip()
            else:
                val = comment[1:].strip() if comment.startswith("=") else comment
                if val.startswith("0x") or val.startswith("-0x"):
                    neg = val.startswith("-")
                    num = int(val[3:] if neg else val[2:], 16)
                    val = str(-num if neg else num)
                args14 = body.rstrip() + " ; =" + val
        args14 = _convert_imms(args14, op)
        if op == "adr":
            m = _ADR17.match(args14)
            if not m:
                raise SystemExit("adr form drift at %s: %r" % (addr, args14))
            delta = int(m.group(2), 16) - pc
            args14 = "%s, #%d" % (m.group(1), delta)
        elif op == "adrp":
            m = _ADRP17.match(args14)
            if not m:
                raise SystemExit("adrp form drift at %s: %r" % (addr, args14))
            ref = adrp_reference(pc, word)
            ann = _annotation_sorted(ref, symbols_ctx[0], symbols_ctx[1])
            args14 = "%s, %s" % (m.group(1), m.group(2))
            if ann:
                args14 += " " + ann
    w = word.to_bytes(4, "big")
    col = " ".join("%02x" % b for b in reversed(w))
    if args14:
        return "%s: %s  \t%s\t%s\n" % (addr, col, op14, args14)
    return "%s: %s  \t%s\n" % (addr, col, op14)


def normalize_disasm(text, symtab_text):
    """Map an LLVM-17 objdump -d text to the frozen LLVM-14 dialect.
    An already-14 text passes through byte-identical. Mixed dialects fail
    closed. symtab_text is the objdump -t of the same macho (adrp input)."""
    # split("\n") yields a trailing "" element after the final newline;
    # dropping it keeps the join byte-exact (the "" reappears as the
    # final separator). A file with no final newline keeps its last line.
    lines = text.split("\n")
    if lines and lines[-1] == "":
        lines.pop()
    has17 = has14 = False
    parsed = []
    for line in lines:
        m = _INS17.match(line)
        if m:
            has17 = True
            parsed.append(("17", m.groups()))
            continue
        if _INS14_COL.match(line):
            has14 = True
            parsed.append(("14", None))
            continue
        parsed.append(("raw", line))
    if has17 and has14:
        raise SystemExit("mixed objdump dialects in one file: corruption")
    if not has17:
        return text
    symbols = parse_symtab(symtab_text)
    ordered = sorted(symbols, key=lambda t: t[0])
    ctx = (ordered, [a for a, _ in ordered])
    out = []
    for kind, payload in parsed:
        if kind == "17":
            addr, word_hex, op, rest = payload
            out.append(_normalize_line17(addr, word_hex, op, rest, ctx))
        elif kind == "raw":
            out.append(payload + "\n")
        else:
            out.append(None)  # 14 line in a 17 file: caught by mixed guard
    return "".join(out)


def candidate_symtab(macho):
    p = subprocess.run(["xcrun", "objdump", "-t", str(macho)],
                       capture_output=True, text=True)
    if p.returncode != 0:
        raise SystemExit("objdump -t failed: %s" % p.stderr[-500:])
    return p.stdout


def identity_lines(gate_sha, macho_sha, cand_sha, base_sha, negative_shas,
                   order38_sha, base_macho_sha=None, patch_shas=None):
    """Identity header for the success report (storage-audit finding
    41): every artifact the verdict depends on is named by its measured
    sha256, so a report can never be silently re-anchored to different
    bytes. base_macho_sha (58622 b4 adjudication C) names the baseline
    macho whenever island rows were proven against it. patch_shas
    (audit finding 47) binds the four remaining judgment-input patches
    (gic-v1 / sgi / order33 / order35): without them a report could be
    reproduced against drifted patch bytes. Required: 12 lines without
    base macho, 13 with."""
    assert patch_shas is not None, \
        "identity header must bind gicv1/sgi/order33/order35 patch shas"
    for name in ("gicv1", "sgi", "order33", "order35"):
        assert name in patch_shas, "identity header missing patch %s" % name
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
    for name in ("gicv1", "sgi", "order33", "order35"):
        lines.append("IDENTITY %s patch sha256=%s" % (name, patch_shas[name]))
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
    # fired==pinned, explicit (v6v7-ruling §4.2): the set of sites that
    # PASSED (fired) must equal the registered empty pin — a bare
    # count assertion would tolerate a swapped pin set silently
    passed = frozenset(s for s, _, _ in SITES if s not in rejected)
    assert passed == NEGATIVE_SITES_PASS_PINNED, \
        "NEGATIVE %s: only %d/%d sites rejected; passed: %s" % (
            name, len(rejected), len(SITES), sorted(passed))
    lines.append("NEGATIVE %s-kernel: REJECTED_AS_EXPECTED %d/%d fix-sites "
                 "absent (truncation reproduced)" % (name, len(rejected), len(SITES)))


# SLOT_FALSE_POSITIVE_HOSTS exemption RETIRED (ruling case 1 condition 2,
# anchor-and-hostscoped-ruling.md section 2, 2026-12-11 16:30).  The old
# table exempted _dkioctl/_dtrace_decode_arm for the four low slots on
# exp-29; that exemption only ever fired on the old linear model's split
# false positives.  Re-measured 2026-12-11 17:02 with the dual-dialect
# parser fixed (exp-28/27 previously parsed to ZERO functions, which made
# every absence assertion vacuously pass): exp-29 26862 functions, exp-28
# 26872, exp-27 26872, all three disasm sha matching their pins, rich
# model yields ZERO low-slot hosts in all three images.  With nothing to
# exempt, keeping the table would be silent dead weight (fired==pinned
# discipline); the four low slots join the image-wide strict set.
def negative_slots(funcs, lines):
    """exp-29/28/27 predate order 35 AND order 38: the seven inherited
    slots, the twelve candidate-only 30b slots AND the four low slots
    must all be absent IMAGE-WIDE under the rich model."""
    assert funcs, "negative image parsed to zero functions"
    leaked = []
    strict = INHERITED_SLOTS + CAND_ONLY_SLOTS + HOST_SCOPED_SLOTS
    for sym, insns in funcs.items():
        found = slot_offsets(insns)
        for slot in found:
            if slot in strict:
                leaked.append((slot, sym))
    # fired==pinned, explicit (v6v7-ruling §4.2): the leaked set IS the
    # fired set; it must equal the registered empty pin
    assert frozenset(leaked) == NEGATIVE_SLOTS_FIRED_PINNED, \
        "pre-exp30 image already contains instrument slots: %r" % leaked
    lines.append("NEGATIVE pre-exp30-slots: REJECTED_AS_EXPECTED 23 slots "
                 "image-wide absent (low-slot host exemption retired)")


# gic-v1 lines 155/194/753 keep semicolons BY DESIGN: order 33
# (native-y35a-armcpu-gicv2-phys-timer-v1.patch, sha pinned below) removes
# those exact statements in '-' hunks (verified against the patch text).
# The exemption is evidence-bound: if either patch's sha or content drifts,
# the assertions below fail instead of silently whitelisting residue.
ORDER33 = "patches/xnu/native-y35a-armcpu-gicv2-phys-timer-v1.patch"
ORDER33_SHA = "823d39cbea6735a3901b78d48566e6c0a22b058325f9681da8be8c1e91f20a43"
# audit finding 47: the two residue-scanned patches are judgment inputs
# and must be sha-pinned with the same discipline as order 33 — swapping
# either patch's content must fail the entry assertion, not silently
# re-run the scan against different bytes.
GICV1_PATCH = "patches/xnu/native-y35a-armcpu-gic-v1.patch"
GICV1_PATCH_SHA = "65be074ef72c650c0ff62755b7314249df64ea26ec8c3337f8bf7ce74db0a69b"
SGI_PATCH = "patches/arm-driver-4903/0004-armcpu-sgi-probe-constraints.patch"
SGI_PATCH_SHA = "0896df12ba768d67fc45baed73eb2c0bbe7664bdca5ca8b70dcbe011dbe64de8"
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
    for patch, pinned in ((GICV1_PATCH, GICV1_PATCH_SHA),
                          (SGI_PATCH, SGI_PATCH_SHA)):
        raw = (WORKTREE / patch).read_bytes()
        assert hashlib.sha256(raw).hexdigest() == pinned, \
            "patch sha drift: %s" % patch
        text = raw.decode()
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
        neg_rich = parse_rich(path)
        check_parse_pins(name, neg_rich, lines)
        negative_sites(funcs, name, lines)
        negative_slots(neg_rich, lines)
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
    # LLVM 17 runner dialect -> frozen 14 bytes (plan B normalizer);
    # an already-14 disassembly passes through byte-identical.
    _raw_disasm = cand_disasm.read_text(encoding="utf-8")
    _norm_disasm = normalize_disasm(_raw_disasm,
                                    candidate_symtab(cand_macho))
    if _norm_disasm != _raw_disasm:
        atomic_write_text(cand_disasm, _norm_disasm)
    # Self-comparison loophole closure: the candidate disassembly must
    # NOT be the pinned baseline artifact (same bytes = self vs self,
    # which would pass every shared check vacuously).
    cand_sha = hashlib.sha256(cand_disasm.read_bytes()).hexdigest()
    assert cand_sha != EXP30_DISASM_SHA256, \
        "candidate disasm IS the exp-30 baseline artifact (self-comparison)"
    check_baseline_sha(EXP30_DISASM)
    cand_rich = parse_rich(cand_disasm)
    base_rich = parse_rich(EXP30_DISASM)
    # three-layer parse hard gate, candidate side (the baseline disasm
    # is already byte-pinned by EXP30_DISASM_SHA256; its parse counts
    # follow from those bytes and need no second pin)
    parse_pin_lines = []
    check_parse_pins("candidate", cand_rich, parse_pin_lines)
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

    lines.extend(parse_pin_lines)

    # NEGATIVE: exp-29 / exp-28 / exp-27 reject every site and every slot
    for name, path in (("exp29", EXP29_DISASM), ("exp28", EXP28_DISASM),
                       ("exp27", EXP27_DISASM)):
        check_negative_sha(name, path)
        neg = parse_functions(path)
        neg_rich = parse_rich(path)
        check_parse_pins(name, neg_rich, lines)
        negative_sites(neg, name, lines)
        # rich CFG scan: absence claims must hold under the STRONGER
        # reachability model too (tail blocks included)
        negative_slots(neg_rich, lines)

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
    assert 0xA2 in slot_offsets(cand_rich[a2_host]), \
        "0xA2 absent in candidate %s" % a2_host
    assert 0xA2 in slot_offsets(base_rich[a2_host]), \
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
                        base_img, cand_img, base_bytes, cand_bytes,
                        read_b=read_b, read_c=read_c):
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
    header = identity_lines(
        gate_sha, macho_sha, cand_sha, base_sha,
        dict(NEGATIVE_DISASM_SHA256), order38_sha,
        base_macho_sha=base_macho_sha,
        patch_shas={
            "gicv1": hashlib.sha256(
                (WORKTREE / GICV1_PATCH).read_bytes()).hexdigest(),
            "sgi": hashlib.sha256(
                (WORKTREE / SGI_PATCH).read_bytes()).hexdigest(),
            "order33": hashlib.sha256(
                (WORKTREE / ORDER33).read_bytes()).hexdigest(),
            "order35": hashlib.sha256(
                (WORKTREE / ORDER35).read_bytes()).hexdigest()})
    report = "\n".join(header + lines) + "\n"
    atomic_write_text(out, report)
    print(report, end="")


if __name__ == "__main__":
    main()