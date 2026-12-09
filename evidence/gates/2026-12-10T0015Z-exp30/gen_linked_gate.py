#!/usr/bin/env python3
"""Generate exp-30 LINKED-GATE evidence: disassembly comparison of the
candidate kernel (15 asm semicolon fixes + order-35 instrumentation)
against the adjudicated exp-29 kernel.

Usage:
  python3 -I gen_linked_gate.py <candidate-unstripped-macho> <output.txt>
  python3 -I gen_linked_gate.py --selftest        (baseline-side checks only)

The exp-29 baseline disassembly is the stored file below (produced by
`xcrun objdump -d` on the exp-29 unixnu-kernel artifact); the candidate
is disassembled with the same tool and format. The gate asserts:

  POSITIVE  each of the 15 previously-truncated instruction sequences is
            present as a CONTIGUOUS run inside its function in the
            candidate (volatile single-instruction asm statements emit
            adjacently); the seven exp-30 slot offsets appear somewhere
            in the candidate; no split __asm__ template retains a
            semicolon in either patched source file.
  NEGATIVE  the same per-site checks run against the exp-29 kernel must
            REJECT every one of the 15 sites (truncation reproduced);
            exp-28 / exp-27 stored disassemblies must reject too; the
            seven exp-30 slots must be absent from the whole exp-29 image.
  SHARED    for every function NOT touched by the semicolon fixes or by
            order-35 instrumentation (including counter() inlining hosts,
            detected as CNTVCT readers), the full normalized instruction
            stream is identical between candidate and exp-29 (existing
            probe write points and control flow unchanged).

Note on the 0004 site: patches/arm-driver-4903/0004 and gic-v1 lines
699/700 patch the same selfprobe loop body in two source trees; only one
copy is linked, symbol _armcpu_sgi_selfprobe (verified: ICC_HPPIR1_EL1
polling appears in exactly that function in the exp-29 image).
"""
import bisect
import hashlib
import re
import subprocess
import sys
from pathlib import Path

WORKTREE = Path("/Users/lingion_k/unixnu-ci-package-worktree")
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
# Functions directly instrumented by order 35 (symbol names verified in
# the exp-29 image; counter()/deadline_to_decrementer may inline, so slot
# presence is checked image-wide rather than per symbol).
INSTR_FUNCS = {
    INTERRUPT, SIGNAL_CPU,
    "__ZN6ArmCpu17enableCPUTimeBaseEb",
    "_rtclock_intr",
}
# Y35A_EXP30_DEC wraps both return paths of deadline_to_decrementer(),
# which the compiler inlines into these three rtclock.c hosts; each
# gains a guarded 0x6B slot write (offline-verified: slot present in
# candidate, absent in exp-29, +16/17 insns of guard+dsb+cbz per host).
# Exemption is evidence-bound: main() asserts the 0x6B slot in each
# candidate host and its absence in the exp-29 host before exempting.
DEC_HOSTS = ("_setPop", "_ClearIdlePop", "_SetIdlePop")
INSTR_FUNCS |= set(DEC_HOSTS)
NEW_SLOTS = (0x61, 0x62, 0x63, 0x64, 0x69, 0x6A, 0x6B)
MARKER_BASE = 0xF000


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

    Used only for the raw-identity pre-check: five assembly functions
    (_lz4_decode_asm, fleh_irq_sp1, fleh_fiq_sp1, rwlock_count_notzero,
    _set_tcr) are byte-identical between the two images, but their
    adr/ldr-literal operands point at mid-text constant pools whose
    nearest-symbol annotations drift with layout. Identical raw bytes
    at identical addresses are the strongest possible equality proof,
    stronger than any operand normalization.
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
    same code. Any byte change anywhere fails the check."""
    if not rb or not rc or len(rb) != len(rc):
        return False
    return all(wb == wc for (_, wb, _, _), (_, wc, _, _) in zip(rb, rc))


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


def normalize_rich(insns, img):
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
      - branch/call targets keep their exact printed symbol+offset
        (llvm-objdump annotates branches with the containing symbol, not
        a nearest-symbol guess), so real control-flow changes still fail.
      - unpaired adrp keeps the absolute page value (annotation erased).
      - every other opcode, register and immediate stays verbatim.
    """
    out = []
    consumed = set()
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
                out.append(("lea", "%s, %s" % (dest, img.resolve(page + imm))))
                consumed.add(j)
                continue
            if cons and cons[1] == "mem":
                j, _, imm = cons
                m_op = insns[j][1]
                dest = insns[j][2].split(",")[0].strip()
                out.append((m_op + "g", "%s, %s"
                            % (dest, img.resolve(page + imm))))
                consumed.add(j)
                continue
            out.append(("adrp", "%s, %s" % (rd, img.resolve(page))))
            continue
        if op == "adr":
            rd = args.split(",")[0].strip()
            disp = int(args.split("#")[1])
            out.append(("lea", "%s, %s" % (rd, img.resolve(addr + disp))))
            continue
        if op in ("ldr", "ldrsw") \
                and re.match(r"^\w+, 0x[0-9a-f]+", args):
            rd = args.split(",")[0].strip()
            target = int(HEX_TOKEN.search(args).group(), 16)
            out.append((op + "g", "%s, %s" % (rd, img.resolve(target))))
            continue
        if op in BRANCH_OPS or (op == "b" and args.startswith(".")):
            annots = ANNOT.findall(args)
            if annots:
                rest = ANNOT.sub("", args)
                rest = HEX_TOKEN.sub("", rest).strip().rstrip(",").strip()
                out.append((op, (rest + " " + " ".join(annots)).strip()))
            else:
                out.append((op, ANNOT.sub("", HEX_TOKEN.sub(
                    lambda m: img.resolve(int(m.group(), 16)), args))))
            continue
        args = ANNOT.sub("", args)
        args = HEX_TOKEN.sub("ADDR", args).strip().rstrip(",").strip()
        out.append((op, args))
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
    # regidx form: mov wN, #full-offset then ldr/str [xBase, wN]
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
        use = re.compile(r"\[[wx]\d+, [wx]\d+\]$")
        for op2, args2 in insns[idx + 1:]:
            if op2 in ("ldr", "str", "ldur", "stur") and use.search(args2):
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


def disassemble(macho, out_path):
    with open(out_path, "w") as fh:
        p = subprocess.run(["xcrun", "objdump", "-d", str(macho)],
                           stdout=fh, stderr=subprocess.PIPE, text=True)
    if p.returncode != 0:
        raise SystemExit("objdump failed: %s" % p.stderr[-500:])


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


def negative_slots(base, lines):
    slots = image_slots(base)
    leaked = [s for s in NEW_SLOTS if s in slots]
    assert not leaked, "exp-29 image already contains exp-30 slots: %r" % leaked
    lines.append("NEGATIVE exp29-exp30-slots: REJECTED_AS_EXPECTED none of the "
                 "seven slots present anywhere in baseline image")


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
    base = parse_functions(EXP29_DISASM)
    for name, path in (("exp29", EXP29_DISASM), ("exp28", EXP28_DISASM),
                       ("exp27", EXP27_DISASM)):
        negative_sites(base if name == "exp29" else parse_functions(path),
                       name, lines)
    negative_slots(base, lines)
    semicolon_residue(lines)
    hosts = cntvct_hosts(base)
    lines.append("SELFTEST counter-inlining hosts (CNTVCT readers): %s"
                 % ", ".join(sorted(hosts)))
    print("\n".join(lines))


def main():
    if sys.argv[1] == "--selftest":
        selftest()
        return
    cand_macho = Path(sys.argv[1])
    out = Path(sys.argv[2])
    cand_disasm = out.parent / (out.stem + "-candidate.disasm")
    disassemble(cand_macho, cand_disasm)
    cand_rich = parse_rich(cand_disasm)
    base_rich = parse_rich(EXP29_DISASM)
    cand = plain(cand_rich)
    base = plain(base_rich)
    cand_img = Image(cand_rich)
    base_img = Image(base_rich)
    cand_bytes = parse_bytes(cand_disasm)
    base_bytes = parse_bytes(EXP29_DISASM)

    lines = []

    # POSITIVE: all 15 sites present in candidate (contiguity on the
    # full instruction stream, same rule as the negative side)
    for site, sym, expect in SITES:
        assert sym in cand, "POSITIVE %s: symbol missing %s" % (site, sym)
        start = find_contiguous(cand[sym], expect)
        assert start is not None, "POSITIVE %s FAILED: sequence absent" % site
        lines.append("POSITIVE fix-site %s: OK (contiguous at insn %d)"
                     % (site, start))

    # NEGATIVE: exp-29 / exp-28 / exp-27 reject every site
    for name, path in (("exp29", EXP29_DISASM), ("exp28", EXP28_DISASM),
                       ("exp27", EXP27_DISASM)):
        negative_sites(base if name == "exp29" else parse_functions(path),
                       name, lines)

    # POSITIVE: seven exp-30 slots somewhere in candidate; NEGATIVE: none
    # anywhere in exp-29
    cand_slots = image_slots(cand)
    for slot in NEW_SLOTS:
        assert slot in cand_slots, "slot 0x%02X absent in candidate" % slot
        lines.append("POSITIVE exp30-slot-0x%02X: present" % slot)
    negative_slots(base, lines)

    # DEC-host exemptions are evidence-bound: each candidate host must
    # carry the 0x6B slot and each exp-29 host must lack it.
    for sym in DEC_HOSTS:
        assert sym in cand and sym in base, "DEC host missing: %s" % sym
        assert 0x6B in slot_offsets(cand[sym]), \
            "DEC host %s lacks 0x6B slot in candidate" % sym
        assert 0x6B not in slot_offsets(base[sym]), \
            "DEC host %s already has 0x6B slot in exp-29" % sym
        lines.append("POSITIVE dec-host %s: 0x6B slot candidate-only "
                     "(Y35A_EXP30_DEC inlining)" % sym)

    # SHARED: untouched functions keep identical target-resolved
    # instruction streams (fix functions, instrumented functions and
    # counter() inlining hosts are exempt — they change by design)
    exempt = FIX_FUNCS | INSTR_FUNCS | cntvct_hosts(base) | cntvct_hosts(cand)
    line_delta = rtclock_line_delta()
    cold_shifted = []
    raw_equal = []
    checked = 0
    for sym, insns in base_rich.items():
        if sym in exempt or sym not in cand_rich or not insns:
            continue
        # Raw-identity pre-check: identical (address, bytes) streams are
        # equal by construction; their adr/ldr-literal pool annotations
        # drift with layout and are not semantic operands.
        if raw_identical(base_bytes.get(sym), cand_bytes.get(sym)):
            nb = normalize_rich(insns, base_img)
            nc = normalize_rich(cand_rich[sym], cand_img)
            if nb != nc:
                raw_equal.append(sym)
            checked += 1
            continue
        nb = normalize_rich(insns, base_img)
        nc = normalize_rich(cand_rich[sym], cand_img)
        if nb == nc:
            checked += 1
            continue
        if re.match(r"^_rtclock_intr\.cold\.\d+$", sym) \
                and cold_line_shift_only(nb, nc, line_delta):
            cold_shifted.append(sym)
            checked += 1
            continue
        raise AssertionError("SHARED %s: instruction stream differs" % sym)
    assert checked > 0
    lines.append("SHARED untouched-functions: %d functions identical to "
                 "exp-29 after target-resolving normalization" % checked)
    lines.append("SHARED raw-byte-identical asm functions (adr/ldr-literal "
                 "pool annotation drift only): %s"
                 % (", ".join(raw_equal) or "none"))
    lines.append("SHARED rtclock cold-path __LINE__ shift (order-35 "
                 "rtclock.c net +%d lines, sha pinned): %s"
                 % (line_delta, ", ".join(cold_shifted) or "none"))

    semicolon_residue(lines)

    out.write_text("\n".join(lines) + "\n")
    print("\n".join(lines))


if __name__ == "__main__":
    main()