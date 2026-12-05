#!/usr/bin/env python3
"""Linked-binary gate for Y35A-EXP-20261205-05 (order-11 arm_init ladder).

Proves from the linked kernel Mach-O alone that the identity-window mark
channel in arm_init has the exact shape the device run assumes, and that the
post-arm_vm_init gPanicBase marker exists where the patch puts it:

  1. one store chain through a single base register whose value is exactly
     0x859F0600 (mov w22,#0x600 ; movk w22,#0x859F,lsl#16), with
     displacements 0x000,0x008,0x010,0x018,0x020,0x028,0x030,0x038,0x040,
     0x048,0x050,0x058,0x060,0x070 in program order and nothing else; the
     stored values are 0x314e494334353359 at #0, mark immediates
     0x608..0x670 at #8..#112, and memory loads at #0x30/#0x38/#0x40,
  2. the first store writes 0x314e494334353359 ("Y35ACIN1"), built from
     movz/movk immediates,
  3. no store at displacement 0x068 through that base, anywhere in _arm_init,
  4. after the _PE_create_console call, a cbz-guarded marker sequence writes
     0x324e494334353359 ("Y35ACIN2") at [gPanicBase+0x100], gPanicBase at
     +0x108 and the x21 entry-saved lr at +0x110, in that order,
  5. no other identity-window store between the 0x070 store and the
     _arm_vm_init call, and none after that call,
  6. negative control.

Base-register framing: the base register is built as `mov w22, #1536` (0x600)
then `movk w22, #34207, lsl #16` (0x859F), so its value is 0x859F0600 and the
identity-window block starts at page 0x859F0000. Displacements are relative to
the register value, so absolute addresses are 0x859F0600..0x859F0670. The
script requires the base to be exactly 0x859F0600 and reports it.

Negative control (assertion 6): no exp-04 kernel is present locally (checked
evidence/device-runs/Y35A-EXP-20261205-04/ and /Volumes/Mobile/unixnu-research,
neither carries a kernel image), so the control is a self-test that mutates the
parsed store set in memory: drop 0x070, add 0x068, and set the base back to
0x859F0000, and require the checker to reject each mutation.

Usage: verify_exp05_linked_ladder.py <kernel-packed.macho>
Exit 0 only if every assertion holds; prints one PASS/FAIL line per assertion.
"""
import struct
import sys

import capstone

MASK64 = 0xFFFFFFFFFFFFFFFF
WINDOW_PAGE = 0x859F0000
WINDOW_LIMIT = 0x85A00000
CHAIN_BASE = 0x859F0600
EXPECTED_OFFSETS = [0x000, 0x008, 0x010, 0x018, 0x020, 0x028, 0x030,
                    0x038, 0x040, 0x048, 0x050, 0x058, 0x060, 0x070]
MAGIC1 = 0x314E494334353359  # "Y35ACIN1"
MAGIC2 = 0x324E494334353359  # "Y35ACIN2"
# Stored value each displacement must carry after the "Y35ACIN1" store.
# 0x30/0x38/0x40 are loaded from memory (master_cpu, physBase,
# topOfKernelData), so they are checked as loads, not immediates.
MARK_IMMEDIATES = {
    0x008: 0x608,
    0x010: 0x610,
    0x018: 0x618,
    0x020: 0x620,
    0x028: 0x628,
    0x048: 0x648,
    0x050: 0x650,
    0x058: 0x658,
    0x060: 0x660,
    0x070: 0x670,
}
MEMORY_LOADS = (0x030, 0x038, 0x040)
STORE_MNEMONICS = ("str", "stur", "strb", "strh", "sturb", "sturh", "stp", "stnp")

RESULTS = []


def report(ok, num, text):
    RESULTS.append(ok)
    print(f"{'PASS' if ok else 'FAIL'} {num} {text}")


def parse_macho(data):
    base = None
    ncmds = struct.unpack("<I", data[16:20])[0]
    off = 32
    symoff = nsyms = stroff = strsize = 0
    sections = []
    segments = []
    for _ in range(ncmds):
        cmd, cmdsize = struct.unpack("<II", data[off:off + 8])
        if cmd == 0x2:
            symoff, nsyms, stroff, strsize = struct.unpack("<IIII", data[off + 8:off + 24])
        if cmd == 0x19:
            segname = data[off + 8:off + 24].rstrip(b"\0")
            vmaddr, vmsize = struct.unpack("<QQ", data[off + 24:off + 40])
            fileoff, filesize = struct.unpack("<QQ", data[off + 40:off + 56])
            segments.append((vmaddr, vmsize, fileoff, filesize))
            if segname == b"__TEXT" and base is None:
                base = vmaddr - fileoff
        if cmd in (0x19, 0x1):
            nsects = struct.unpack("<I", data[off + 64:off + 68])[0]
            s = off + 72
            for _k in range(nsects):
                sect = data[s:s + 16].rstrip(b"\0").decode("latin-1")
                addr, size = struct.unpack("<QQ", data[s + 32:s + 48])
                sections.append((sect, addr, size))
                s += 80
        off += cmdsize
    if base is None:
        raise SystemExit("no __TEXT segment")
    sections = [(n, a, z) for (n, a, z) in sections if z]
    code = [(a, z) for (n, a, z) in sections if n in ("__text", "initcode")]
    symbols = {}
    strtab = data[stroff:stroff + strsize]
    text_addrs = []
    for i in range(nsyms):
        p = symoff + i * 16
        strx, n_type, n_sect, _desc, value = struct.unpack("<IBBHQ", data[p:p + 16])
        name = strtab[strx:strtab.find(b"\0", strx)].decode("latin-1")
        if value == 0 or (n_type & 0x0E) != 0x0E or n_sect == 0:
            continue
        symbols.setdefault(name, value)
        if any(a <= value < a + z for (a, z) in code):
            text_addrs.append(value)
    if not text_addrs:
        raise SystemExit("no text symbols")
    return base, symbols, text_addrs, sections, segments


def canon(ins, reg_id):
    name = ins.reg_name(reg_id) or ""
    if name.startswith("w"):
        return "x" + name[1:]
    return name


def const_passes(insns):
    """Yield (insn, snapshot) where snapshot maps registers to known constants."""
    regs = {}
    snapshots = []
    for ins in insns:
        snapshots.append(dict(regs))
        ops = ins.operands
        consumed = False
        if ins.mnemonic in ("mov", "movz") and len(ops) == 2 \
                and ops[0].type == capstone.arm64.ARM64_OP_REG \
                and ops[1].type == capstone.arm64.ARM64_OP_IMM:
            regs[canon(ins, ops[0].reg)] = ops[1].imm & MASK64
            consumed = True
        elif ins.mnemonic == "movk" and len(ops) == 2 \
                and ops[0].type == capstone.arm64.ARM64_OP_REG \
                and ops[1].type == capstone.arm64.ARM64_OP_IMM:
            dst = canon(ins, ops[0].reg)
            shift = 0
            if "lsl #" in ins.op_str:
                shift = int(ins.op_str.split("lsl #")[1])
            old = regs.get(dst, 0)
            v = (old & ~(0xFFFF << shift)) | ((ops[1].imm & 0xFFFF) << shift)
            if ins.reg_name(ops[0].reg).startswith("w"):
                v &= 0xFFFFFFFF
            regs[dst] = v & MASK64
            consumed = True
        elif ins.mnemonic == "adrp" and len(ops) == 2 \
                and ops[0].type == capstone.arm64.ARM64_OP_REG:
            regs[canon(ins, ops[0].reg)] = ops[1].imm & MASK64
            consumed = True
        elif ins.mnemonic == "add" and len(ops) == 3 \
                and ops[0].type == capstone.arm64.ARM64_OP_REG \
                and ops[1].type == capstone.arm64.ARM64_OP_REG \
                and ops[2].type == capstone.arm64.ARM64_OP_IMM:
            src = canon(ins, ops[1].reg)
            if src in regs:
                regs[canon(ins, ops[0].reg)] = (regs[src] + ops[2].imm) & MASK64
                consumed = True
        if not consumed:
            try:
                _read, written = ins.regs_access()
            except Exception:
                written = []
            for r in written:
                regs.pop(canon(ins, r), None)
    return snapshots


def mem_ops(ins):
    return [op for op in ins.operands if op.type == capstone.arm64.ARM64_OP_MEM]


def build_immediate(insns, idx, reg):
    """Reconstruct a movz/movk immediate build of `reg` ending at insns[idx]."""
    chunks = {}
    seen = 0
    for back in range(1, 17):
        j = idx - back
        if j < 0:
            break
        ins = insns[j]
        ops = ins.operands
        if len(ops) < 2 or ops[0].type != capstone.arm64.ARM64_OP_REG:
            break
        if canon(ins, ops[0].reg) != reg:
            # A different destination does not interrupt the build.
            continue
        if ins.mnemonic in ("mov", "movz", "movk") and ops[1].type == capstone.arm64.ARM64_OP_IMM:
            shift = 0
            if "lsl #" in ins.op_str:
                shift = int(ins.op_str.split("lsl #")[1])
            if shift in chunks:
                break
            chunks[shift] = ops[1].imm & 0xFFFF
            seen |= 1 << (shift // 16)
            if ins.mnemonic == "mov":
                break  # plain `mov` (movz alias) seeds the register
        else:
            break
    value = 0
    for shift, chunk in chunks.items():
        value |= chunk << shift
    return value & MASK64, seen


def check_offsets(offsets, base=CHAIN_BASE):
    """Pure checker for assertion 1/6: returns a list of problems."""
    problems = []
    if base != CHAIN_BASE:
        problems.append(f"base 0x{base:x} != 0x{CHAIN_BASE:x}")
    if offsets != EXPECTED_OFFSETS:
        if len(offsets) != len(EXPECTED_OFFSETS):
            problems.append(f"store count {len(offsets)} != {len(EXPECTED_OFFSETS)}")
        missing = [hex(o) for o in EXPECTED_OFFSETS if o not in offsets]
        extra = [hex(o) for o in offsets if o not in EXPECTED_OFFSETS]
        if missing:
            problems.append(f"missing {missing}")
        if extra:
            problems.append(f"unexpected {extra}")
        ordered = [o for o in offsets if o in EXPECTED_OFFSETS]
        if ordered != [o for o in EXPECTED_OFFSETS if o in offsets]:
            problems.append(f"out of program order: {[hex(o) for o in offsets]}")
    return problems


def check_values(insns, chain):
    """Assertion 1 value map: stored register contents per displacement."""
    problems = []
    by_disp = {disp: (i, ins) for (i, ins, disp) in chain}
    for disp, want in MARK_IMMEDIATES.items():
        if disp not in by_disp:
            problems.append(f"#{hex(disp)} missing")
            continue
        i, ins = by_disp[disp]
        reg = canon(ins, ins.operands[0].reg)
        built, seen = build_immediate(insns, i, reg)
        if built != want:
            problems.append(f"#{hex(disp)} builds {hex(built)} != {hex(want)}")
    for disp in MEMORY_LOADS:
        if disp not in by_disp:
            problems.append(f"#{hex(disp)} missing")
            continue
        i, ins = by_disp[disp]
        reg = canon(ins, ins.operands[0].reg)
        loads = [j for j in range(max(0, i - 6), i)
                 if insns[j].mnemonic.startswith("ld")
                 and canon(insns[j], insns[j].operands[0].reg) == reg]
        if not loads:
            problems.append(f"#{hex(disp)} stores {reg} without a preceding ldr")
    return problems


def main(path):
    data = open(path, "rb").read()
    base, symbols, text_addrs, sections, segments = parse_macho(data)
    sym = lambda n: symbols.get(n)
    arm_init = sym("_arm_init")
    if arm_init is None:
        raise SystemExit("_arm_init symbol missing")
    containing = [(a, z) for (n, a, z) in sections if a <= arm_init < a + z]
    if not containing:
        raise SystemExit("_arm_init is outside every section")
    sect_addr, sect_size = max(containing, key=lambda t: t[1])
    sect_end = sect_addr + sect_size
    following = [a for a in text_addrs if arm_init < a <= sect_end]
    next_addr = min(following) if following else sect_end
    def file_offset(addr):
        for (vmaddr, vmsize, fileoff, filesize) in segments:
            if vmaddr <= addr < vmaddr + min(vmsize, filesize):
                return fileoff + (addr - vmaddr)
        raise SystemExit(f"0x{addr:x} is not backed by file bytes")

    lo, hi = file_offset(arm_init), file_offset(next_addr)
    md = capstone.Cs(capstone.CS_ARCH_ARM64, capstone.CS_MODE_ARM)
    md.detail = True
    insns = list(md.disasm(data[lo:hi], arm_init))
    snaps = const_passes(insns)
    off = lambda a: a - base
    print(f"# _arm_init 0x{off(arm_init):x}..0x{off(next_addr):x} "
          f"({len(insns)} instructions), image base 0x{base:x}")

    # ---- locate the identity-window store chain -----------------------------
    chains = {}
    stores = []
    for i, ins in enumerate(insns):
        if not ins.mnemonic.startswith("st"):
            continue
        for mem in mem_ops(ins):
            bname = canon(ins, mem.mem.base)
            w = snaps[i].get(bname)
            stores.append((i, ins, bname, w, mem.mem.disp))
            if w is not None and WINDOW_PAGE <= w < WINDOW_LIMIT:
                chains.setdefault(w, []).append((i, ins, mem.mem.disp))
    if not chains:
        report(False, 1, "no store chain through a 0x859f0000-window base register")
        report(False, 2, "no first store to decode")
        report(False, 3, "no window chain to scan for 0x068")
        report(False, 4, "not evaluated")
        report(False, 5, "not evaluated")
        report(False, 6, "not evaluated")
        return 1
    chain_base = max(chains, key=lambda w: len(chains[w]))
    chain = chains[chain_base]
    chain_offsets = [disp for (_i, _ins, disp) in chain]
    absolute = [chain_base + d for d in chain_offsets]
    print(f"# chain base W=0x{chain_base:x} in 0x{WINDOW_PAGE:x} block; "
          f"absolute {[hex(a) for a in absolute]}")

    # 1. single base 0x859F0600, exact offset set in program order, value map
    all_window = sorted(((i, w, d) for w in chains for (i, _ins, d) in chains[w]))
    problems = check_offsets(chain_offsets, chain_base)
    if len(chains) > 1:
        problems.append(f"window stores through {len(chains)} bases: "
                        f"{[hex(w) for w in chains]}")
    if [hex(w) for (_i, w, _d) in all_window] != [hex(chain_base)] * len(all_window):
        problems.append("mixed base registers across the window chain")
    problems.extend(check_values(insns, chain))
    if problems:
        report(False, 1, "store chain mismatch: " + "; ".join(problems)
               + f"; observed {[hex(o) for o in chain_offsets]}")
    else:
        report(True, 1, f"14-store chain through 0x{chain_base:x}: "
               "displacements #0,#8,...,#96,#112 in program order "
               f"({hex(absolute[0])}..{hex(absolute[-1])}), #104 absent, "
               "marks 0x608..0x670 and ldr values at #0x30/#0x38/#0x40")

    # 2. first store value is "Y35ACIN1"
    first_i, first_ins, _first_disp = chain[0]
    val_reg = canon(first_ins, first_ins.operands[0].reg)
    built, seen = build_immediate(insns, first_i, val_reg)
    ok2 = built == MAGIC1 and seen == 0b1111
    report(ok2, 2, f"{hex(off(first_ins.address))}: {first_ins.mnemonic} "
           f"{first_ins.op_str} value {hex(built)}"
           + ("" if ok2 else f" != expected {hex(MAGIC1)} (chunks seen {bin(seen)})"))

    # 3. no store at #104 (0x68) through the chain base in _arm_init
    bad68 = []
    for (i, ins, bname, w, disp) in stores:
        if disp == 0x68 or (w is not None and w + disp == chain_base + 0x68):
            bad68.append((f"0x{off(ins.address):x}", ins.mnemonic, ins.op_str,
                          bname, hex(w) if w is not None else None, hex(disp)))
    report(not bad68, 3, f"no store at #104 (0x68) through 0x{chain_base:x} in _arm_init"
           if not bad68 else f"0x068 store present at {bad68}")

    # 4. post-_PE_create_console gPanicBase marker
    pcc = sym("_PE_create_console")
    calls = [i for i, ins in enumerate(insns) if ins.mnemonic == "bl" and ins.operands
             and ins.operands[0].type == capstone.arm64.ARM64_OP_IMM
             and ins.operands[0].imm & MASK64 == pcc]
    ok4 = False
    detail4 = "no bl to _PE_create_console"
    if len(calls) == 1:
        start = calls[0]
        aux = []
        for i in range(start + 1, len(insns)):
            ins = insns[i]
            if ins.mnemonic.startswith("st"):
                for mem in mem_ops(ins):
                    aux.append((i, ins, canon(ins, mem.mem.base), mem.mem.disp,
                                canon(ins, ins.operands[0].reg)))
        seq = [a for a in aux if a[3] in (0x100, 0x108, 0x110)]
        checks = []
        if [a[3] for a in seq[:3]] != [0x100, 0x108, 0x110]:
            checks.append(f"displacement order {[hex(a[3]) for a in seq]}")
        if seq:
            mreg = seq[0][4]
            magic, mseen = build_immediate(insns, seq[0][0], mreg)
            if magic != MAGIC2:
                checks.append(f"[+0x100] value {hex(magic)} != {hex(MAGIC2)}")
            if len(seq) >= 3 and seq[0][2] != seq[2][2]:
                checks.append(f"bases differ {seq[0][2]} vs {seq[2][2]}")
        if len(seq) >= 2:
            v108 = seq[1][4]
            loaded = [j for j in range(0, seq[1][0]) if insns[j].mnemonic == "ldr"
                      and canon(insns[j], insns[j].operands[0].reg) == v108
                      and any(snaps[j].get(canon(insns[j], m.mem.base)) == sym("_gPanicBase")
                              for m in mem_ops(insns[j]))]
            if not loaded:
                checks.append(f"[+0x108] {v108} is not a reload of _gPanicBase")
        if len(seq) >= 3 and seq[2][4] != "x21":
            checks.append(f"[+0x110] stores {seq[2][4]}, expected x21")
        prologue_x21 = [ins for ins in insns[:calls[0]]
                        if ins.mnemonic == "mov" and ins.op_str.replace(" ", "") == "x21,x30"]
        if not prologue_x21:
            checks.append("no `mov x21, x30` in the prologue")
        # The guard must test the register loaded from _gPanicBase itself.
        guard_reg = None
        if seq:
            guard_reg = seq[0][2]
            base_load = [j for j in range(start + 1, seq[0][0])
                         if insns[j].mnemonic == "ldr"
                         and canon(insns[j], insns[j].operands[0].reg) == guard_reg
                         and any(snaps[j].get(canon(insns[j], m.mem.base)) == sym("_gPanicBase")
                                 for m in mem_ops(insns[j]))]
            if not base_load:
                checks.append(f"{guard_reg} is not loaded from _gPanicBase")
            guards = [ins for ins in insns[start + 1: seq[0][0]]
                      if ins.mnemonic == "cbz" and ins.operands
                      and canon(ins, ins.operands[0].reg) == guard_reg]
            if not guards:
                checks.append(f"no cbz on {guard_reg} (gPanicBase) before the markers")
        else:
            checks.append("marker sequence not found")
        ok4 = not checks
        detail4 = (f"after bl at 0x{off(insns[start].address):x}: "
                   f"{[hex(a[3]) for a in seq]}, magic {hex(MAGIC2)}, "
                   f"lr x21, cbz on {guard_reg}"
                   + ("" if ok4 else "; " + "; ".join(checks)))
    report(ok4, 4, detail4)

    # 5. identity-window channel ends at 0x070, before _arm_vm_init
    avi = sym("_arm_vm_init")
    avi_calls = [i for i, ins in enumerate(insns) if ins.mnemonic == "bl" and ins.operands
                 and ins.operands[0].type == capstone.arm64.ARM64_OP_IMM
                 and ins.operands[0].imm & MASK64 == avi]
    last_i = chain[-1][0]
    window_store_idx = {i for (i, _ins, _d) in chain}
    checks5 = []
    if not avi_calls:
        checks5.append("no bl to _arm_vm_init")
    elif avi_calls[0] < last_i:
        checks5.append("bl _arm_vm_init precedes the 0x070 store")
    else:
        between = [j for j in range(last_i + 1, avi_calls[0]) if j in window_store_idx]
        if between:
            checks5.append(f"window stores between 0x070 and arm_vm_init: "
                           f"{[hex(off(insns[j].address)) for j in between]}")
        after = [j for j in range(avi_calls[0] + 1, len(insns)) if j in window_store_idx]
        if after:
            checks5.append(f"window stores after arm_vm_init: "
                           f"{[hex(off(insns[j].address)) for j in after]}")
    report(not checks5, 5,
           f"0x070 store at 0x{off(insns[last_i].address):x} -> "
           f"bl _arm_vm_init at 0x{off(insns[avi_calls[0]].address):x}, "
           "no other window store on that path or after"
           if not checks5 else "; ".join(checks5))

    # 6. negative control: mutate the parsed set in memory
    drop = [o for o in chain_offsets if o != 0x070]
    add = sorted(chain_offsets + [0x068])
    rej_drop = bool(check_offsets(drop))
    rej_add = bool(check_offsets(add))
    rej_base = bool(check_offsets(EXPECTED_OFFSETS, WINDOW_PAGE))
    report(rej_drop and rej_add and rej_base, 6,
           "self-test: checker rejects dropped 0x070 "
           f"({check_offsets(drop)}), inserted 0x068 ({check_offsets(add)}), "
           f"and base 0x859f0000 ({check_offsets(EXPECTED_OFFSETS, WINDOW_PAGE)})")

    ok = all(RESULTS)
    print("ALL LINKED-BINARY ASSERTIONS HOLD" if ok
           else f"{RESULTS.count(False)} ASSERTION(S) FAILED")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv[1]))
