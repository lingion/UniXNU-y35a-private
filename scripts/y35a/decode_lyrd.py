#!/usr/bin/env python3
"""Read the y35a_lyrd probe out of a decode.txt.

Two probe formats exist and the script detects which one the capture uses.

v53 (patches/xnu/native-y35a-cur-bt-v10.patch):
  y35a_lyrd: ci=<ctx> d=<depth> ptr=0x<layer> nd=<0|1> nl=<0|1>
      ext=0x<ptr> e=<8 u32> w38=.. w40=.. w48=..

  WARNING: the nd/nl fields of this format are NOT needsDisplay/needsLayout.
  v53 assumed they were bits 27 and 28 of the bitfield word at +0x24, but
  -[CALayer setNeedsDisplayInRect:] (0x1853ffc0c) passes 0x100 and 0x200 to
  CA::Layer::mark (0x1854063ac), which stores them via
  CA::Layer::thread_flags_() into Layer+256+idx*4 (0x185406180). The +0x24
  word holds static attributes and is identical across layers of one size.
  This script therefore refuses to give a verdict on a v53 capture.

v54 (patches/xnu/native-y35a-cur-bt-v11.patch):
  y35a_lyrd: ci=<ctx> d=<depth> ptr=0x<layer>
      tf=<8 u32> l252=<u32> l8=0x<u64>

  tf is the eight-word window at Layer+256; a slot holding 0x100 means that
  layer asked for needsDisplay, 0x200 means needsLayout. l252 and l8 are the
  two fields CA::Layer::mark itself consults.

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

LYRD_V53 = re.compile(r"^y35a_lyrd: ci=(\d+) d=(\d+) ptr=(0x[0-9a-f]+) nd=(\d+) nl=(\d+) "
                      r"ext=(0x[0-9a-f]+) e=([0-9a-f,]+) "
                      r"w38=(0x[0-9a-f]+) w40=(0x[0-9a-f]+) w48=(0x[0-9a-f]+)")

LYRD_V54 = re.compile(r"^y35a_lyrd: ci=(\d+) d=(\d+) ptr=(0x[0-9a-f]+) "
                      r"tf=([0-9a-f,]+) l252=([0-9a-f]+) l8=(0x[0-9a-f]+)")

# CA::Layer::mark stores these two through thread_flags_().
FLAG_NEEDS_DISPLAY = 0x100
FLAG_NEEDS_LAYOUT = 0x200


def parse_lyr_lines(lines):
    out = {}
    for line in lines:
        m = LYR.match(line)
        if m:
            ci, d, ptr, fl, lb, cnt, cvt, cid, c10, sub = m.groups()
            out[(int(ci), int(d), ptr)] = dict(
                fl=int(fl, 16), lb=int(lb, 16), cnt=int(cnt, 16),
                cid=int(cid, 16), c10=int(c10, 16), sub=int(sub))
    return out


def main():
    if len(sys.argv) != 2:
        raise SystemExit(__doc__)
    path = Path(sys.argv[1])
    lines = path.read_text(errors="replace").splitlines()

    v54 = [(i, m) for i, m in ((i, LYRD_V54.match(l)) for i, l in enumerate(lines)) if m]
    v53 = [(i, m) for i, m in ((i, LYRD_V53.match(l)) for i, l in enumerate(lines)) if m]

    if v54:
        report_v54(lines, v54)
    elif v53:
        report_v53_rejected(len(v53))
    else:
        print("no y35a_lyrd lines: this capture has neither the v53 nor the v54 probe")


def report_v53_rejected(count):
    print(f"{count} v53-format y35a_lyrd line(s) found.\n")
    print("REFUSING TO GIVE A VERDICT.")
    print()
    print("The nd/nl fields of this format read bits 27 and 28 of the CALayer")
    print("bitfield word at +0x24, which are not the dirty flags. The dirty")
    print("flags are stored by CA::Layer::mark through CA::Layer::thread_flags_()")
    print("into Layer+256+idx*4:")
    print()
    print("  -[CALayer setNeedsDisplayInRect:] 0x1853ffc0c")
    print("     orr w2, wzr, #0x100        ; needsDisplay")
    print("     orr w3, wzr, #0x200        ; needsLayout")
    print("     bl  CA::Layer::mark")
    print("  CA::Layer::mark 0x1854063ac")
    print("     bl  CA::Layer::thread_flags_")
    print("     str w8, [x0]               ; <-- the store")
    print("  CA::Layer::thread_flags_ 0x185406124")
    print("     add x21, x8, #256          ; <-- Layer+256+idx*4")
    print()
    print("The v53 capture's +0x24 word is static (six distinct values across")
    print("the whole run, identical for every 360x640 layer with fl=0x4), which")
    print("a per-frame dirty state cannot be. Re-capture with the v54 probe.")


def report_v54(lines, matches):
    lyr = parse_lyr_lines(lines)
    print(f"{len(matches)} v54 y35a_lyrd line(s)\n")
    roots = []
    for _i, m in matches:
        ci, d, ptr, tf, l252, l8 = m.groups()
        ci, d = int(ci), int(d)
        words = [int(x, 16) for x in tf.split(",")]
        flags = []
        if any(w & FLAG_NEEDS_DISPLAY for w in words):
            flags.append("needsDisplay")
        if any(w & FLAG_NEEDS_LAYOUT for w in words):
            flags.append("needsLayout")
        b = lyr.get((ci, d, ptr), {})
        print(f"ctx={ci} d={d} ptr={ptr}")
        print("  tf = " + " ".join(f"{w:08x}" for w in words))
        print(f"  l252=0x{int(l252, 16):x}  l8={l8}")
        print(f"  flags: {', '.join(flags) if flags else 'none set'}")
        if b:
            print(f"  contents cnt=0x{b['cnt']:x} cid={b['cid']:x}/{b['c10']:x} "
                  f"sub={b['sub']} lb=0x{b['lb']:x} fl=0x{b['fl']:x}")
        if d == 0:
            roots.append((ci, words, b))
        print()

    print("=" * 62)
    print("root layers (d=0): the verdict")
    for ci, words, b in roots:
        cnt = b.get("cnt", 0)
        nd = any(w & FLAG_NEEDS_DISPLAY for w in words)
        nl = any(w & FLAG_NEEDS_LAYOUT for w in words)
        print(f"ctx={ci}: needsDisplay={int(nd)} needsLayout={int(nl)} "
              f"contents=0x{cnt:x}")
        if cnt == 0 and nd:
            print("  -> the layer asked to be redrawn but no backing store was "
                  "ever attached: the decision point is downstream, in "
                  "CABackingStorePrepareUpdates_.")
        elif cnt == 0 and not nd:
            print("  -> nothing ever asked this layer to redraw: the decision "
                  "point is upstream, in SpringBoard's scene lifecycle.")
        elif cnt != 0:
            print("  -> a backing store exists; re-read the SwapEnd evidence to "
                  "see why it is not reaching the framebuffer.")


if __name__ == "__main__":
    main()
