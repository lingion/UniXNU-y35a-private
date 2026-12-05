#!/usr/bin/env python3
"""Linked-binary gate for Y35A-EXP-20261205-04.

Proves from the linked kernel Mach-O alone that the order-10 patch reached
the binary in the shape the device run assumes:

  1. the pre-MMU ladder still stores 0x101..0x104 at 0x859f0280
  2. nine MMU-off writes target 0x400/0x408/0x410/0x418 (marks) and
     0x420/0x428/0x430/0x438/0x440 (snapshots)
  3. every one of them clears M through x9, never through the value register
  4. the fault recorder exists with the Y35AFLT1 magic and offset stores
  5. no slot of LowExceptionVectorBase is a bare `b .`

Usage: verify_exp04_linked_witness.py <kernel-packed.macho>
Exit 0 only if every assertion holds.
"""
import struct
import sys

import capstone

BASE = 0xfffffff007004000
SYMBOLS = {}
WINDOW = 0x859f
EXPECTED_OFFSETS = {
    0x400: "mark 0x105",
    0x408: "mark 0x106",
    0x410: "mark 0x107",
    0x418: "mark 0x108",
    0x420: "snapshot SCTLR_EL1",
    0x428: "snapshot TTBR0_EL1",
    0x430: "snapshot TTBR1_EL1",
    0x438: "snapshot TCR_EL1",
    0x440: "snapshot CPACR_EL1",
}
STAGES = (0x101, 0x102, 0x103, 0x104)


def load_symbols(data):
    """Return {file_offset: name} for every defined symbol at or above BASE."""
    global SYMBOLS
    ncmds = struct.unpack("<I", data[16:20])[0]
    off, symoff, nsyms, stroff, strsize = 32, 0, 0, 0, 0
    for _ in range(ncmds):
        cmd, cmdsize = struct.unpack("<II", data[off:off + 8])
        if cmd == 0x2:
            symoff, nsyms, stroff, strsize = struct.unpack("<IIII", data[off + 8:off + 24])
        off += cmdsize
    strtab = data[stroff:stroff + strsize]
    for i in range(nsyms):
        p = symoff + i * 16
        strx, _t, _s, _d, value = struct.unpack("<IBBHQ", data[p:p + 16])
        if value < BASE:
            continue
        name = strtab[strx:strtab.find(b"\0", strx)].decode("latin-1")
        SYMBOLS[value - BASE] = name


def symbol_offset(name):
    for off, sym in SYMBOLS.items():
        if sym == name:
            return off
    return None


def disasm(data, lo, hi):
    md = capstone.Cs(capstone.CS_ARCH_ARM64, capstone.CS_MODE_ARM)
    md.detail = True
    return list(md.disasm(data[lo:hi], BASE + lo))


def imm_val(ins):
    for op in ins.operands:
        if op.type == capstone.arm64.ARM64_OP_IMM:
            return op.imm
    return None


def reg_of(ins, n=0):
    try:
        return ins.reg_name(ins.operands[n].reg)
    except Exception:
        return None


def find_window_stores(insns):
    """Every 0x859f0000-based store, in both macro shapes:

       mov/movz x17,#0x859f0000 ; add x17,x17,#off ; str xN,[x17]
       mov/movz x17,#0x859f0000 ; movk x17,#0x0500 ; str xN,[x17,#disp]

    Returns [(index, base_offset, value_reg, kind, op_str)].
    """
    out = []
    for i, ins in enumerate(insns):
        if ins.mnemonic not in ("mov", "movz"):
            continue
        if reg_of(ins, 0) != "x17":
            continue
        if imm_val(ins) != 0x859F0000:
            continue
        j = i + 1
        base_off = 0
        if j < len(insns) and insns[j].mnemonic == "movk" and reg_of(insns[j], 0) == "x17":
            base_off = imm_val(insns[j]) or 0
            j += 1
        if j < len(insns) and insns[j].mnemonic == "add" and reg_of(insns[j], 0) == "x17":
            add = imm_val(insns[j])
            if add is None:
                continue
            off = base_off + add
            j += 1
            kind = "recorder" if base_off else "pub"
        else:
            off = base_off
            kind = "recorder"
        if off == 0:
            continue
        if j >= len(insns) or insns[j].mnemonic not in ("str", "stur"):
            continue
        store = insns[j]
        value_reg = reg_of(store, 0)
        if "[x17" not in store.op_str:
            continue
        out.append((i, off, value_reg, kind, store.op_str))
    return out


def near_instruction(insns, idx, pattern, back):
    lo = max(0, idx - back)
    for ins in insns[lo:idx]:
        if pattern(ins):
            return True
    return False


def main(path):
    data = open(path, "rb").read()
    load_symbols(data)
    entry = symbol_offset("_start_first_cpu") or 0x250058
    low = symbol_offset("_LowExceptionVectorBase")
    if low is None:
        print("FAIL: _LowExceptionVectorBase symbol missing")
        return 1
    insns = disasm(data, entry - 0x80, entry + 0x600) + disasm(data, low, low + 0x1000)
    fails = []
    notes = []

    stores = find_window_stores(insns)
    pub = {off for (_i, off, _v, kind, _s) in stores if kind == "pub"}
    rec = [s for s in stores if s[3] == "recorder"]

    # 1. pre-MMU ladder
    stage_store = [s for s in stores if s[1] == 0x280 and s[3] == "pub"]
    if not stage_store:
        fails.append("no stage store at 0x859f0280")
    built = set()
    for idx, off, val, kind, _s in stage_store:
        for ins in insns[max(0, idx - 12):idx]:
            if ins.mnemonic in ("movz", "movk") and ins.op_str.split(",")[0].strip() == val:
                for tok in ins.op_str.split("#")[1:]:
                    try:
                        taken = int(tok.split(",")[0], 16)
                    except ValueError:
                        continue
                    if taken in STAGES:
                        built.add(taken)
    missing = [hex(s) for s in STAGES if s not in built]
    if missing:
        fails.append(f"stage constants not built near the 0x280 store: {missing}")
    notes.append(f"pre-MMU stages built: {sorted(hex(x) for x in built)}")

    # 2. all nine MMU-off offsets present
    missing_off = [f"0x{o:03x} ({label})" for o, label in EXPECTED_OFFSETS.items()
                   if o not in pub]
    if missing_off:
        fails.append(f"missing MMU-off offsets: {missing_off}")
    extra = sorted(hex(o) for o in pub - set(EXPECTED_OFFSETS) - {0x280})
    if extra:
        fails.append(f"unexpected MMU-off offsets in the window: {extra}")
    notes.append(f"MMU-off offsets: {sorted(hex(o) for o in pub)}")

    # 3. every MMU-off write clears M through x9 (witness macros) or x13 (the
    #    fault recorder, which keeps x9 free for ESR_EL1)
    def clears_m(scratch):
        want = f"sctlr_el1,{scratch}"
        return lambda i: (i.mnemonic == "msr"
                          and i.op_str.replace(" ", "").lower() == want)

    for idx, off, val, kind, _s in stores:
        if off == 0x280:
            continue
        scratches = ("x9", "x13") if off == 0x500 else ("x9",)
        if not any(near_instruction(insns, idx, clears_m(s), 12) for s in scratches):
            fails.append(f"0x{off:03x} store is not preceded by an M-clear msr in {scratches}")
        if val == "x16" and not near_instruction(insns, idx, lambda i: i.mnemonic in ("and", "bic")
                                                 and i.op_str.replace(" ", "").startswith("x9,x18"), 12):
            fails.append(f"0x{off:03x} stores x16 without an x9 M-clear")
    bad = [i for i in insns if i.mnemonic == "msr"
           and i.op_str.replace(" ", "").lower() == "sctlr_el1,x16"]
    if bad:
        fails.append(f"{len(bad)} residual `msr SCTLR_EL1, x16` forms remain")

    # 4. fault recorder
    if not rec:
        fails.append("no fault-recorder stores through 0x859f0500")
    magic_hits = 0
    for ins in insns:
        if ins.mnemonic in ("movz", "movk") and "0x3154" in ins.op_str.lower():
            magic_hits += 1
    if magic_hits == 0:
        fails.append("Y35AFLT1 magic tail (movk #0x3154, lsl #48) not found")
    notes.append(f"fault-recorder stores: {len(rec)}, magic movks: {magic_hits}")

    # 5. no bare `b .` left in the low vector table
    lowins = disasm(data, low, low + 0x1000)
    # The recorder's own terminal `b .` is the designed halt, not a stub slot.
    rec_addr = None
    for i in lowins:
        if i.mnemonic == "str" and i.op_str.strip() == "x9, [x17]" and rec_addr is None:
            rec_addr = None
    halt = [i for i in lowins
            if i.mnemonic == "b" and i.op_str.strip() == f"#{i.address:#x}"]
    bare = [i for i in halt if not any(
        m.mnemonic == "str" and "x17" in m.op_str for m in lowins[max(0, lowins.index(i) - 3):lowins.index(i)])]
    if bare:
        fails.append(f"{len(bare)} bare `b .` slots remain in LowExceptionVectorBase")
    notes.append(f"bare `b .` in low table: {len(bare)}")

    for n in notes:
        print(n)
    if fails:
        for f in fails:
            print("FAIL:", f)
        return 1
    print("ALL LINKED-BINARY ASSERTIONS HOLD")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1]))
