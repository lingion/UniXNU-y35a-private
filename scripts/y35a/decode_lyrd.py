#!/usr/bin/env python3
"""Read the v53 y35a_lyrd probe out of a decode.txt.

The v53 probe (patches/xnu/native-y35a-cur-bt-v10.patch) prints one extra
line per layer at depth 0 and 1:

  y35a_lyrd: ci=<ctx> d=<depth> ptr=0x<layer> nd=<0|1> nl=<0|1>
      ext=0x<ptr> e=<8 u32> w38=0x<64> w40=0x<64> w48=0x<64>

nd is bit 28 (needsDisplay) and nl is bit 27 (needsLayout) of the CALayer
bitfield word at +0x24; e[0..7] are the first eight u32 of the ext block
at +0x78, where contentsScale and the contents format live.

This script pairs each y35a_lyrd line with the y35a_lyr line that follows
it (same ptr), so the root layers can be read together with their contents
pointer and bounds, and answers the two questions the v53 run exists for:

  * does the root layer ask to be redrawn (nd/nl), and
  * is contentsScale non-zero in the ext block.

Usage:
  decode_lyrd.py <decode.txt>
"""

import re
import sys
from pathlib import Path

LYR = re.compile(r"^y35a_lyr: ci=(\d+) d=(\d+) p=\d+ j=\d+ ptr=(0x[0-9a-f]+) "
                 r"fl=(0x[0-9a-f]+) lb=(0x[0-9a-f]+) op=\d+ bg=[0-9a-f,]+ "
                 r"cnt=(0x[0-9a-f]+) cvt=(0x[0-9a-f]+) "
                 r"cid=(0x[0-9a-f]+)/(?:0x)?([0-9a-f]+) sub=(\d+)")
LYRD = re.compile(r"^y35a_lyrd: ci=(\d+) d=(\d+) ptr=(0x[0-9a-f]+) nd=(\d+) nl=(\d+) "
                  r"ext=(0x[0-9a-f]+) e=([0-9a-f,]+) "
                  r"w38=(0x[0-9a-f]+) w40=(0x[0-9a-f]+) w48=(0x[0-9a-f]+)")


def f64(bits):
    """The layer bounds are printed as raw 64-bit payloads of an IEEE754 double."""
    import struct
    return struct.unpack("<d", struct.pack("<Q", bits))[0]


def main():
    if len(sys.argv) != 2:
        raise SystemExit(__doc__)
    path = Path(sys.argv[1])
    lyrd = {}
    order = []
    for line in path.read_text(errors="replace").splitlines():
        m = LYRD.match(line)
        if not m:
            continue
        ci, d, ptr, nd, nl, ext, e, w38, w40, w48 = m.groups()
        e_words = [int(x, 16) for x in e.split(",")]
        key = (int(ci), int(d), ptr)
        lyrd[key] = dict(nd=int(nd), nl=int(nl), ext=int(ext, 16),
                         e=e_words, w38=int(w38, 16), w40=int(w40, 16),
                         w48=int(w48, 16))
        order.append(key)

    if not order:
        print("no y35a_lyrd lines: this decode is not from a v53+ kernel")
        return

    # Attach the y35a_lyr line that names the same layer pointer.
    lyr = {}
    for line in path.read_text(errors="replace").splitlines():
        m = LYR.match(line)
        if m:
            ci, d, ptr, fl, lb, cnt, cvt, cid, c10, sub = m.groups()
            lyr[(int(ci), int(d), ptr)] = dict(
                fl=int(fl, 16), lb=int(lb, 16), cnt=int(cnt, 16),
                cid=int(cid, 16), c10=int(c10, 16), sub=int(sub))

    print(f"{len(order)} y35a_lyrd line(s)\n")
    roots = []
    for key in order:
        ci, d, ptr = key
        a = lyrd[key]
        b = lyr.get(key, {})
        print(f"ctx={ci} d={d} ptr={ptr}")
        print(f"  nd(needsDisplay)={a['nd']}  nl(needsLayout)={a['nl']}  "
              f"ext=0x{a['ext']:x}")
        print(f"  e[0..7] = " + " ".join(f"{w:08x}" for w in a["e"]))
        print(f"  w38=0x{a['w38']:016x} w40=0x{a['w40']:016x} "
              f"w48=0x{a['w48']:016x}")
        if b:
            print(f"  contents cnt=0x{b['cnt']:x} cid={b['cid']:x}/{b['c10']:x} "
                  f"sub={b['sub']} lb=0x{b['lb']:x} fl=0x{b['fl']:x}")
        else:
            print("  (no matching y35a_lyr line)")
        if d == 0:
            roots.append((ci, a, b))
        print()

    print("=" * 62)
    print("root layers (d=0): the verdict")
    for ci, a, b in roots:
        nd, nl = a["nd"], a["nl"]
        scale = a["e"][0]
        cnt = b.get("cnt", 0)
        print(f"ctx={ci}: needsDisplay={nd} needsLayout={nl} "
              f"contents=0x{cnt:x} e[0]=0x{scale:08x}")
        if cnt == 0 and nd == 1:
            print("  -> marked for redisplay but no backing store was ever "
                  "attached: the decision point is downstream, in "
                  "CABackingStorePrepareUpdates_.")
        elif cnt == 0 and nd == 0:
            print("  -> nothing ever asked this layer to redraw: the decision "
                  "point is upstream, in SpringBoard's scene lifecycle.")
        elif cnt != 0:
            print("  -> a backing store exists; re-read the SwapEnd evidence "
                  "to see why it is not reaching the framebuffer.")


if __name__ == "__main__":
    main()
