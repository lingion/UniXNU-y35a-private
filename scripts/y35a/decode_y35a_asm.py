#!/usr/bin/env python3
"""Decode the v59 y35a_asm / y35a_page probe lines into the gate branches.

v59 (patches/xnu/native-y35a-cur-bt-v59.patch) prints the raw fields
IOMFBDisplay::use_assembly_surface() and IOMFBDisplay::current_page_surface()
read, and nothing else. This script does the branch arithmetic, because the
branch is what the fields mean:

  use_assembly_surface 0x185493178
    185493188 ldrb w8, [x0, #449]
    18549318c tbz  w8, #7, 0x1854931a0
    185493190 ldrh w8, [x19, #1544]
    185493194 ldr  w9, [x19, #1540]
    185493198 bfi  x9, x8, #32, #16      ; 48-bit pair, +1544 is the high half
    18549319c tbz  w9, #20, -> TRUE
    1854931a0 ldrb w8, [x19, #992]
    1854931a4 cmp  w8, #2
    1854931a8 b.eq -> TRUE
    1854931ac ldr  x8, [x19] ; ldr x8, [x8, #760] ; blr  ; needs_passthrough
    1854931bc tbz  w0, #0, 0x1854931d0
    1854931c0 orr  w0, wzr, #0x1                        ; TRUE
    1854931d0 b    0x1853470d0                          ; has_hdr_clone

  needs_passthrough 0x1852ca934
    1852ca934 ldr  x8, [x0, #432]        ; Display::Mode, 8 bytes inline
    1852ca938 add  x9, x8, #1 ; cmp x9, #2 ; b.lo -> 0  ; -1 = unset
    1852ca944 ubfx x8, x8, #57, #4 ; sub w8, w8, #6 ; cmp w8, #7 ; b.hi -> 0
    1852ca954 ldrh w8, [x0, #1544] ; ldr w9, [x0, #1540]
    1852ca95c bfi  x9, x8, #32, #16
    1852ca960 tst  x9, #0x2000000000     ; bit 37 of the pair = +1544 bit 5
    1852ca964 cset w0, eq                ; TRUE when the bit is clear

  current_page_surface 0x1854931e0 uses that boolean to keep or drop the
  page surface slot (0x185493228-0x185493240), and fills a slot only when
  its second argument is non-zero (0x1854933fc-0x18549343c).

The same +1540 word carries a fourth gate, in finish_update 0x185488b40:
    185488b40 tbz w9,#21, -> SwapCancel 0x185488c28
and the copy near it is only bit 6:
    185488180 ldr w9,[x20,#416]
    185488184 lsl w9,w9,#3            ; +416 bit3 -> +1540 bit6
    185488188 and w9,w9,#0x40 ; 185488190 orr w9,w10,w9 ; 18548819c str w9,[x22]
so +416 bit3 is NOT the source of bit 21, and a clear bit 3 does not by
itself say finish_update cancels. The script prints bit 21 of the captured
+1540 and nothing more about it.

Field names, as v59 prints them:
  y35a_asm:  d449 b7 d992 b1 d994 b1 d1540 d1544 g1540 b20 dmode m57 d416 b3 d448 b15
  y35a_page: idx pidx page ok s40 s32
  y35a_swpx: ... dmode= d1c0= d254= d450= d604= d1a0= d608= d2fc= d25c= d992= d994= d449= d1540= d1544=
  y35a_gate: ... host= (v59 renamed the old lh=, which reads Context+296,
             the LayerHost, and is not a layer handle)

A capture taken before v59 carries disp1b0= instead of dmode= on y35a_swpx
and lh= instead of host= on y35a_gate; both are read by their old names so
an older capture still decodes, and the script says which naming it saw.

Usage:
  decode_y35a_asm.py <decode.txt>
"""

import re
import sys
from pathlib import Path

ASM = re.compile(
    r"^y35a_asm: swap=(\d+) why=(\d+) "
    r"d449=(0x[0-9a-f]+) b7=(\d+) d992=(\d+) b1=(\d+) d994=(\d+) b1=(\d+) "
    r"d1540=(0x[0-9a-f]+) d1544=(0x[0-9a-f]+) g1540=(0x[0-9a-f]+) b20=(\d+) "
    r"dmode=(0x[0-9a-f]+) m57=([0-9a-f]+) "
    r"d416=(0x[0-9a-f]+) b3=(\d+) d448=(0x[0-9a-f]+) b15=(\d+)")

PAGE = re.compile(
    r"^y35a_page: swap=(\d+) why=(\d+) idx=(\d+) pidx=(\d+) "
    r"page=(0x[0-9a-f]+) ok=(\d+) s40=(0x[0-9a-f]+) s32=(0x[0-9a-f]+)")

SWPX = re.compile(
    r"^y35a_swpx: swap=(\d+) why=(\d+) .*?"
    r"(disp1b0|dmode)=(0x[0-9a-f]+) .*?"
    r"d604=(0x[0-9a-f]+) d1a0=(0x[0-9a-f]+) d608=(0x[0-9a-f]+).*?"
    r"(?:d992=(\d+) d994=(\d+) d449=(0x[0-9a-f]+) "
    r"d1540=(0x[0-9a-f]+) d1544=(0x[0-9a-f]+))?")

GATE = re.compile(r"^y35a_gate: ci=(\d+) .*?(?:host|lh)=(0x[0-9a-f]+)")

GATE6 = re.compile(
    r"^y35a_gate6: ci=(\d+) ptr=(0x[0-9a-f]+) base=(\d+) disp=(\d+) "
    r"dx20=(0x[0-9a-f]+) G0=(-?\d+) G2a=(-?\d+) "
    r"G2b=(-?\d+) G3=(-?\d+) G4=(-?\d+) G5=(-?\d+) "
    r"s0=(0x[0-9a-f]+) s1=(0x[0-9a-f]+) u536=(0x[0-9a-f]+) "
    r"u538=(0x[0-9a-f]+) u232=(0x[0-9a-f]+) u244=(0x[0-9a-f]+) "
    r"lh=(0x[0-9a-f]+) lh8=(0x[0-9a-f]+) c220=(0x[0-9a-f]+) "
    r"root=(0x[0-9a-f]+) rootc=(0x[0-9a-f]+) rlyr=(0x[0-9a-f]+) "
    r"ok24=(\d+) verdict=(\w+)")

PAIR_BIT37 = 1 << 37


def needs_passthrough(mode, pair):
    """0x1852ca934 as written, in the order the instructions test it."""
    if ((mode + 1) & 0xFFFFFFFFFFFFFFFF) < 2:      # mode == -1
        return None, "mode unset (-1): needs_passthrough returns 0"
    kind = (mode >> 57) & 0xF
    # 0x1852ca948 sub w8, w8, #6 is a 32-bit subtract, so kinds 0..5 wrap
    # to 0xfffffffa..0xffffffff and b.hi takes them: only 6..13 continue.
    if ((kind - 6) & 0xFFFFFFFF) > 7:
        return None, f"mode kind {kind} outside 6..13: needs_passthrough returns 0"
    return (pair & PAIR_BIT37) == 0, \
        f"mode kind {kind} in 6..13, bit37={int(bool(pair & PAIR_BIT37))}"


def verdict(r):
    """Return (branch, detail) for one y35a_asm line.

    TRUE-G1/G2/G3 are the three short-circuits of use_assembly_surface.
    When all three fall through the answer is has_hdr_clone's, and its
    first test is the one word this line carries: 0x1853470d4
    ldr w8, [x0, #416] ; tbz w8, #3 -> return 0.  So a clear bit 3 settles
    the whole question (FALSE); a set bit 3 only says the answer lives in
    the clone chain at Display+32, which no captured field covers.
    """
    pair = int(r["g1540"], 16)
    gate1 = bool(r["b7"]) and bool(r["b20"])
    gate2 = r["d992"] == 2
    passthrough, why = needs_passthrough(int(r["dmode"], 16), pair)
    if gate1:
        return "TRUE-G1", "+449 bit7 and 48-bit bit20 both set"
    if gate2:
        return "TRUE-G2", "Display+992 == 2"
    if passthrough is not None and passthrough:
        return "TRUE-G3", why
    if not r["b3"]:
        return "FALSE", (f"{why}; -449bit7/-992/-passthrough all false and "
                         "+416 bit3 is clear, so has_hdr_clone returns 0")
    return "UNKNOWN-HDR", (f"{why}; -449bit7/-992/-passthrough all false but "
                           "+416 bit3 is set, so has_hdr_clone reads the "
                           "clone chain at Display+32 and this line cannot "
                           "settle it")


def parse(lines):
    asm, page, swpx, gate, gate6 = [], {}, {}, {}, {}
    for line in lines:
        m = ASM.match(line)
        if m:
            g = m.groups()
            asm.append(dict(swap=int(g[0]), why=int(g[1]), d449=g[2],
                            b7=int(g[3]), d992=int(g[4]), d994=int(g[6]),
                            d1540=g[8], d1544=g[9], g1540=g[10],
                            b20=int(g[11]), dmode=g[12], m57=g[13],
                            d416=g[14], b3=int(g[15]), d448=g[16],
                            b15=int(g[17])))
            continue
        m = PAGE.match(line)
        if m:
            g = m.groups()
            page[int(g[0])] = dict(why=int(g[1]), idx=int(g[2]), pidx=int(g[3]),
                                   page=g[4], ok=int(g[5]), s40=g[6], s32=g[7])
            continue
        m = SWPX.match(line)
        if m:
            g = m.groups()
            swpx[int(g[0])] = dict(why=int(g[1]), name=g[2], mode=g[3],
                                   d604=g[4], d416=g[5], d608=g[6],
                                   d992=g[7], d994=g[8], d449=g[9],
                                   d1540=g[10], d1544=g[11])
            continue
        m = GATE6.match(line)
        if m:
            g = m.groups()
            gate6[int(g[0])] = dict(ptr=g[1], base=int(g[2]),
                                    disp=int(g[3]), dx20=g[4], g0=int(g[5]),
                                    g2a=int(g[6]), g2b=int(g[7]),
                                    g3=int(g[8]), g4=int(g[9]), g5=int(g[10]),
                                    s0=g[11], s1=g[12], u536=g[13], u538=g[14],
                                    u232=g[15], u244=g[16], lh=g[17],
                                    lh8=g[18], c220=g[19], root=g[20],
                                    rootc=g[21], rlyr=g[22], ok24=int(g[23]),
                                    verdict=g[24])
            continue
        m = GATE.match(line)
        if m:
            gate[int(m.group(1))] = m.group(2)
    return asm, page, swpx, gate, gate6


def report(lines):
    asm, page, swpx, gate, gate6 = parse(lines)

    if not asm:
        print("no y35a_asm line in this capture.")
        print()
        print("Either the kernel predates v59 or no swap ran inside")
        print("Server::render_for_time. Without these lines the gate cannot be")
        print("read at all: the v58 y35a_swpx fields alone do not carry +449,")
        print("+992, +994 or +416.")
        return 1

    names = {r["name"] for r in swpx.values()}
    print(f"{len(asm)} y35a_asm line(s), {len(page)} y35a_page line(s), "
          f"{len(swpx)} y35a_swpx line(s), {len(gate)} y35a_gate line(s)")
    print("naming: " + (", ".join(sorted(names)) if names else "(no swpx line)"))
    print()
    print("swap why  d449  b7 d992 d1540        g1540              b20  "
          "dmode              m57  verdict")
    branches = {}
    for r in sorted(asm, key=lambda x: x["swap"]):
        branch = verdict(r)[0]
        branches[branch] = branches.get(branch, 0) + 1
        print(f"{r['swap']:4d} {r['why']:3d} {r['d449']:>5s} {r['b7']:2d} "
              f"{r['d992']:4d} {r['d1540']:>10s} {r['g1540']:>18s} {r['b20']:2d} "
              f"{r['dmode']:>18s} {r['m57']:>4s}  {branch}")
    print()
    for branch in sorted(branches):
        sample = next(r for r in asm if verdict(r)[0] == branch)
        print(f"{branch}: {branches[branch]} line(s). {verdict(sample)[1]}")
    print()
    print("cross-checks")
    for r in sorted(asm, key=lambda x: x["swap"]):
        notes, info = [], []
        if r["b15"] != r["b7"]:
            notes.append(f"+449 bit7={r['b7']} but +448 bit15={r['b15']}")
        if r["d994"] != r["d992"]:
            notes.append(f"+994={r['d994']} differs from +992={r['d992']}")
        if r["b3"] and not (int(r["d416"], 16) >> 3) & 1:
            notes.append(f"+416 bit3={r['b3']} but the word {r['d416']} has bit3 clear")
        # finish_update 0x185488b40 tests +1540 bit21 before calling
        # SwapSetLayer (else SwapCancel 0x185488c28). +416 bit3 is copied
        # into +1540 bit6, not bit21 (0x185488184 lsl w9,w9,#3 ; 0x185488188
        # and w9,w9,#0x40), so the two are independent and bit 21 is
        # reported from the captured word alone.
        # AppleDisplayC2 0x1852cc5f0-0x1852cc628 builds +1540 as
        #   ldrh w8,[x19,#1544] ; ldr w9,[x19,#1540]   ; malloc leftovers
        #   mov x8,#27882 ; movk #3,lsl#16 ; movk #36738,lsl#32
        #   and x8,x9,x8                               ; keep, does NOT set
        #   lsl/bfi w9,w26 ; orr w9,w9,w8
        #   mov w10,#36868 ; orr w9,w9,w10             ; the only setter
        #   str w9,[x19,#1540]
        # The and only filters the leftovers through the mask
        # 0x8F8200036CEA, so every bit outside 0x9004 keeps whatever the
        # allocator left there. 0x9004 is the one part that is unconditionally
        # set, so it is the only usable invariant; the mask bits are not.
        # +1544 can only carry bits of the ctor mask 0x8F82: the ctor writes
        # it with 0x1852cc608 and x8,x9,x8 ; 0x1852cc620 lsr x8,x8,#32 ;
        # 0x1852cc624 strh w8,[x19,#1544], so it is (old & 0x8F82), not a
        # constant. A set bit outside that mask is evidence the word was not
        # produced by this ctor. This is a range check, not an equality check,
        # for the same reason 0x3FCEE is not usable: and does not set.
        #
        # Neither check says which write made a value wrong. finish_update
        # 0x185489808-0x185489cf0 is a plain check-then-set RMW on bit 19
        # (ldr ; tbz bit19 -> 0x185489cdc ; orr w9,w8,#0x80000 ; str), so a
        # capture showing bit 19 set simply means that store has run; it is
        # idempotent, not evidence of an inconsistency.
        if int(r["d1544"], 16) & 0xFFFF & ~0x8F82:
            notes.append(f"+1544 {r['d1544']} has bits outside the ctor mask "
                         "0x8F82 (0x1852cc608 and, 0x1852cc624 strh): "
                         "not ctor-initialised memory")
        v = int(r["d1540"], 16)
        # Bit 0 is the hardest single bit in this word. The ctor builds it as
        # (old & 0x8F8200036CEA) | 0x9004, and then rewrites it thirteen more
        # times through x25 = x19+1540 (0x1852cc6c4):
        #   0x1852cc738 and x9,#0x7fffffff          | orr #0x80000000
        #   0x1852cc830 orr #0xc00 / #0x6000
        #   0x1852cc884 and x9,#0xffffefffffffffff
        #   0x1852cc8f4 and x8,#0xfffffffffffffff7
        #   0x1852cd1b4 orr #0xd00000
        #   0x1852cd25c and x11,#0xfffffffffdffffff
        #   0x1852cd29c and x9,#0xfffffffffbffffff
        #   0x1852cd2d8 and x11,#0xfffffffff7ffffff
        #   0x1852cd320 and x9,#0xffffffffffefffff  (then bfi #46/#24)
        #   0x1852cd41c and x9,#0xffffffefffffffff
        #   0x1852cd450 and x10,#0xffffffdfffffffff
        #   0x1852cd4f0 orr #0x10000000
        # Every one of those masks keeps bit 0 (all have bit 0 set) and every
        # orr immediate leaves it clear, so bit 0 stays 0 for the whole
        # constructor. The ten stores outside it are read-modify-write too,
        # with masks 0xFFFFFFFFFFFFEFFF (0x1852ca83c), 0xFFFFFFFFFFFFFFFD
        # (0x185491408) and ors of 0x20000000/0x200000/0x80/0x8000, plus one
        # store that loads and writes back unchanged (0x185451e60).
        # That is 13 + 9 = 22 writers, all of which leave bit 0 clear, so a
        # word with bit 0 set never came out of this Display.
        if v & 1:
            notes.append(f"+1540 {r['d1540']} has bit 0 set; all 22 writers "
                         "of this word leave bit 0 clear (13 in the ctor, 9 "
                         "outside), so this word is not a Display flag word")
        trusted = (v & 0x9004) == 0x9004
        if not trusted:
            # The ctor's own and (0x1852cc608, mask ...036CEA) does clear bit
            # 2 and bit 15 -- but it also clears bit 0, and the following
            # 0x1852cc61c orr #0x9004 sets bits 2, 12 and 15 back and never
            # touches bit 0. So a ctor word has bit 0 clear and bits 2/15 set.
            # No later writer restores the cleared combination either: the
            # masks outside the ctor clear bit 12 (0x1852ca83c), bit 1
            # (0x185491408) and bit 35 of +1544 (0x185451e68), and none of
            # them clears bit 2 or bit 15 while leaving bit 0 set. A word with
            # bit 0 set and bit 2 or 15 clear therefore cannot be a ctor
            # result, however the bit 19 RMW above ran.
            flipped = []
            if v & 1:
                flipped.append("bit0 set (ctor leaves it clear)")
            for bit in (2, 15):
                if not (v >> bit) & 1:
                    flipped.append(f"bit{bit} clear (ctor sets it)")
            notes.append(f"+1540 {r['d1540']} misses 0x"
                         f"{0x9004 & ~v:x} of 0x9004, the only bits 0x1852cc61c "
                         "orr sets unconditionally: " + "; ".join(flipped) +
                         "; the ctor and ...036CEA clears bit 2/15 but also "
                         "bit 0, and its orr #0x9004 sets 2/15 back without "
                         "touching bit 0, so no writer produces that "
                         "combination: d1540 does not match a constructed "
                         "Display and the bit6 and bit21 notes are skipped")
        if r["b3"] == 0:
            info.append("+416 bit3 clear: has_hdr_clone returns 0 early")
        if trusted and not (int(r["d1540"], 16) >> 21) & 1:
            notes.append("+1540 bit21 clear: finish_update 0x185488b40 takes "
                         "SwapCancel without SwapSetLayer")
        # 0x185488184 lsl w9,w9,#3 ; 0x185488188 and w9,w9,#0x40 rewrites
        # +1540 bit6 from +416 bit3 on every finish_update, so a capture
        # where they differ means one of the two reads is wrong.
        if trusted and ((int(r["d1540"], 16) >> 6) & 1) != r["b3"]:
            notes.append(f"+1540 bit6={(int(r['d1540'], 16) >> 6) & 1} but "
                         f"+416 bit3={r['b3']} (0x185488184 mirrors it)")
        if r["m57"] and int(r["m57"], 16) != (int(r["dmode"], 16) >> 57) & 0xF:
            notes.append(f"m57={r['m57']} but the mode word says "
                         f"{(int(r['dmode'], 16) >> 57) & 0xF}")
        text = "; ".join(notes) if notes else "consistent"
        if info:
            text += " (" + "; ".join(info) + ")"
        print(f"  swap={r['swap']}: {text}")
    if page:
        print()
        print("page slots (current_page_surface)")
        for swap in sorted(page):
            p = page[swap]
            print(f"  swap={swap} why={p['why']} idx={p['idx']} pidx={p['pidx']} "
                  f"page={p['page']} ok={p['ok']} s40={p['s40']} s32={p['s32']}")
        empty = [s for s in sorted(page)
                 if page[s]["page"] != "0x0" and page[s]["s40"] == "0x0"
                 and page[s]["s32"] == "0x0"]
        if empty:
            print(f"  both slots empty on swap(s) {empty}: the page object "
                  "exists but neither surface slot holds anything")
    if gate6:
        print()
        print("add_context gates (v60 y35a_gate6)")
        for ci in sorted(gate6):
            g = gate6[ci]
            def mark(v):
                return {1: "pass", 0: "reject"}.get(v, "unknown")

            print(f"  ci={ci} ptr={g['ptr']} base={g['base']} "
                  f"disp={g['disp']} dx20={g['dx20']} G0={g['g0']} "
                  f"G2a={g['g2a']} G2b={g['g2b']} G3={g['g3']} G4={g['g4']} "
                  f"G5={g['g5']} -> {g['verdict']}")
            if not g["base"]:
                print("    BASE CHECK FAILED: Update+536 bit 11, Update+528 == "
                      "+inf and Update+232/+244 == 0 do not all hold, so the "
                      "Update pointer is wrong and every "
                      "update field on this line is void")
            if not g["disp"]:
                print(f"    DISPLAY CHECK FAILED: Server+0x58 and the x20 slot "
                      f"disagree (dx20={g['dx20']}), so the display-derived "
                      "fields on this line read something else")
            print(f"    G3: Update+536 bit4 = "
                  f"{(int(g['u536'], 16) >> 4) & 1} Context+220 = {g['c220']} "
                  f"-> {mark(g['g3'])}"
                  "   (bit4 clear returns 1; bit4 set returns 1 when "
                  "Context+220 is non-zero and takes a 0 exit otherwise)")
            print(f"    G4: Update+232={g['u232']} Update+244={g['u244']} "
                  f"-> {mark(g['g4'])}")
            if g['g4'] == -1:
                print("      +232 is non-zero, so 0x18535cd98 blr decides and "
                      "only the callee knows: not decidable here")
            elif g['g4'] == -2:
                print("      +244 is non-zero, so the answer is "
                      "Update+244 == Context::process_id(): compare by hand")
            print(f"    G5: Context+208 s0={g['s0']}  Update+528 s1={g['s1']}"
                  f" -> {mark(g['g5'])}  (0x185364c18 b.gt rejects, s0 > s1)")
            print(f"    G2b: Update+536={g['u536']} (0x101 both set = skip) "
                  f"LayerHost={g['lh']} +8={g['lh8']}")
            print(f"    G0: {mark(g['g0'])}  Context+192={g['root']} "
                  f"+200={g['rootc']} Handle+24={g['rlyr']} ok24={g['ok24']}")
            if g["g0"] == -1:
                print("      +200 is clear (needs ResourceTable::lookup) or "
                      "the Handle+24 read failed: not decidable here")
            print(f"    G3 extra: Update+538={g['u538']}")
        rej = [ci for ci in sorted(gate6) if gate6[ci]["verdict"] == "reject"]
        unk = [ci for ci in sorted(gate6) if gate6[ci]["verdict"] == "unknown"]
        if rej:
            print(f"  rejected context(s): {rej}")
        if unk:
            print(f"  undecided context(s): {unk}")
    print()
    branches_true = ("TRUE-G1", "TRUE-G2", "TRUE-G3")
    if any(branches.get(b) for b in branches_true):
        print("VERDICT: use_assembly_surface is TRUE on at least one swap, so the")
        print("page surface slot is kept. A frame that still submits layers=0 then")
        print("lost its surface above this call, not here.")
    elif branches.get("FALSE"):
        print("VERDICT: use_assembly_surface is FALSE on every captured swap, so")
        print("current_page_surface unrefs and clears the slot at 0x185493234-")
        print("0x185493240 and the frame submits no surface. That matches")
        print("layers=0 valid=00000000 why=2.")
    else:
        print("VERDICT: use_assembly_surface is not settled by these swaps: all")
        print("three short-circuits fall through and +416 bit3 is set, so the answer")
        print("is has_hdr_clone's clone chain at Display+32, which v59 does not read.")
    return 0


def main():
    if len(sys.argv) != 2:
        raise SystemExit(__doc__)
    lines = Path(sys.argv[1]).read_text(errors="replace").splitlines()
    return report(lines)


if __name__ == "__main__":
    sys.exit(main())
