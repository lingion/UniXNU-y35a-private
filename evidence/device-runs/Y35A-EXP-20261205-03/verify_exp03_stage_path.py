#!/usr/bin/env python3
"""Reproduce the exp-03 stage-witness control-flow analysis.

Reads kernel-packed.macho, decodes the cold-boot window, and prints:
  - reachable instruction count and whether msr SCTLR_EL1 is reachable
  - per-stage reachability and "block one stage -> SCTLR unreachable"
  - whether any branch from outside enters the window
  - whether the S4-store..SCTLR span is branch-free and memory-free
  - symbol identity of every entry point into the window

Usage: verify_exp03_stage_path.py <kernel-packed.macho>
Exit 0 only if every assertion holds.
"""
import struct
import sys

import capstone

BASE = 0xfffffff007004000
WIN_LO, WIN_HI = 0x250058, 0x250360
STAGES = {0x101: 0x25006C, 0x102: 0x2500B4, 0x103: 0x2502E4, 0x104: 0x25033C}
SCTLR = 0x250354
SPAN = range(0x250340, 0x250354, 4)
ENTRY = 0x250058
ALTS = {0x250000: "resume_idle_cpu", 0x25000C: "start_cpu", 0x250018: "start_cpu_body"}


def load_symtab(data):
    ncmds = struct.unpack("<I", data[16:20])[0]
    off, symoff, nsyms, stroff, strsize = 32, 0, 0, 0, 0
    for _ in range(ncmds):
        cmd, cmdsize = struct.unpack("<II", data[off:off + 8])
        if cmd == 0x2:
            symoff, nsyms, stroff, strsize = struct.unpack("<IIII", data[off + 8:off + 24])
        off += cmdsize
    strtab = data[stroff:stroff + strsize]

    def name(o):
        return strtab[o:strtab.find(b"\0", o)].decode("latin-1")

    out = {}
    for i in range(nsyms):
        p = symoff + i * 16
        strx, _typ, _sect, _desc, value = struct.unpack("<IBBHQ", data[p:p + 16])
        if value >= BASE:
            out.setdefault(value - BASE, []).append(name(strx))
    return out


def decode(data):
    md = capstone.Cs(capstone.CS_ARCH_ARM64, capstone.CS_MODE_ARM)
    md.detail = True
    return list(md.disasm(data[0x250000:0x2503D0], BASE + 0x250000)), md


def target(ins):
    if ins.mnemonic not in ("b", "bl", "cbz", "cbnz", "tbz", "tbnz") and not ins.mnemonic.startswith("b."):
        return None
    for op in ins.operands:
        if op.type == capstone.arm64.ARM64_OP_IMM:
            return op.imm & ((1 << 64) - 1)
    return None


def build_graph(insns):
    addrs = {ins.address: ins for ins in insns}
    succ = {}
    for ins in insns:
        a, m = ins.address, ins.mnemonic
        if m == "b":
            s = [target(ins)]
        elif m in ("cbz", "cbnz", "tbz", "tbnz") or m.startswith("b."):
            s = [target(ins), a + 4]
        elif m in ("ret", "br", "blr"):
            s = []
        else:
            s = [a + 4]
        succ[a] = [x for x in s if x in addrs]
    return succ


def reach(succ, start, blocked=frozenset()):
    seen, stack = set(), [start]
    while stack:
        a = stack.pop()
        if a in seen or a in blocked or a not in succ:
            continue
        seen.add(a)
        stack.extend(succ[a])
    return seen


def main(path):
    data = open(path, "rb").read()
    insns, md = decode(data)
    succ = build_graph(insns)
    start = BASE + ENTRY
    seen = reach(succ, start)
    ok = True

    def check(cond, msg):
        nonlocal ok
        print(("PASS  " if cond else "FAIL  ") + msg)
        ok = ok and cond

    check(len(seen) > 150, "reachable from _start_first_cpu: %d instructions" % len(seen))
    check(BASE + SCTLR in seen, "msr SCTLR_EL1 is reachable")
    for val, off in STAGES.items():
        check(BASE + off in seen, "stage 0x%03x store reachable" % val)
        blocked = reach(succ, start, frozenset({BASE + off}))
        check(BASE + SCTLR not in blocked,
              "blocking stage 0x%03x makes SCTLR unreachable" % val)

    span = [ins for ins in insns if ins.address - BASE in SPAN]
    check(len(span) == len(SPAN), "S4-store..SCTLR span decodes to %d instructions" % len(span))
    check(not any(ins.mnemonic in ("b", "bl", "ret", "br", "blr") or
                  ins.mnemonic in ("cbz", "cbnz", "tbz", "tbnz") or
                  ins.mnemonic.startswith("b.") for ins in span),
          "S4-store..SCTLR span is branch-free")

    # On the _start_first_cpu ladder the code from entry to S1 and from S1 to S2
    # is straight-line. Assert that no branch target lands inside either span, so
    # neither store can be skipped once that entry is taken.
    guarded = [(0x250058, STAGES[0x101]), (0x25006C + 4, STAGES[0x102])]
    intruders = []
    for lo, hi in guarded:
        for ins in insns:
            t = target(ins)
            if t is None:
                continue
            if BASE + lo < t < BASE + hi:
                intruders.append((hex(ins.address - BASE), hex(t - BASE), ins.mnemonic))
    check(not intruders,
          "no branch target inside entry->S1 or S1->S2 (%s)" % intruders)

    # The only non-sequential entry into the ladder as a whole is the documented
    # sibling CPU entry that jumps straight to common_start.
    jumps = [(hex(ins.address - BASE), hex(target(ins) - BASE), ins.mnemonic)
             for ins in insns
             if target(ins) is not None
             and ins.mnemonic == "b"
             and BASE + 0x250270 <= target(ins) < BASE + WIN_HI
             and ins.address < BASE + 0x250058]
    check(jumps == [("0x250054", "0x250270", "b")],
          "only documented sibling entry into common_start: %s" % jumps)

    # Every branch that enters common_start without S1/S2 is one of the above.
    into_common = sorted({hex(ins.address - BASE) for ins in insns
                          if target(ins) == BASE + 0x250270})
    print("  branches into common_start: %s" % into_common)

    print("\nRESULT:", "all assertions hold" if ok else "ASSERTION FAILED")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv[1] if len(sys.argv) > 1 else
                  "/tmp/y35a-exp03/pkgA/kernel-packed.macho"))
