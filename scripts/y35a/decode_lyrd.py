#!/usr/bin/env python3
"""Read the y35a_lyrd probe out of a decode.txt.

Three probe formats exist; the script detects which one the capture uses.

v53 (native-y35a-cur-bt-v10.patch):
  y35a_lyrd: ci= d= ptr= nd= nl= ext= e= w38= w40= w48=
  REFUSED: nd/nl read bits 27/28 of the CALayer word at +0x24, which are not
  the dirty flags. See ANALYSIS-v54-result.md.

v54 (native-y35a-cur-bt-v11.patch):
  y35a_lyrd: ci= d= ptr= tf=<8 u32> l252= l8=

v55 (native-y35a-cur-bt-v12.patch) adds:
  y35a_lyrd2: ci= d= ptr= co= p= f4= g60000=

THE FLAG WINDOW IS NOT ALWAYS A FLAG WORD
-----------------------------------------
CA::Layer::thread_flags_ (0x185406124) has two branches and mark
(0x1854063ac) mirrors them:

  idx = *(Transaction + 8)                      ; 0x1854063cc
  if (idx < 0)                     -> hash table lookup, returns a NODE POINTER
  else if (*(Layer+256+idx*4) == 0) -> hash table lookup, returns a NODE POINTER
  else                              -> returns &Layer[256+idx*4], an inline word

When the returned value is a node pointer, the flag word is *(node), not the
tf[] element itself. So a tf[] element whose value looks like a heap pointer
(> 0x10000, and in practice a small malloc address) is NOT a flag word and
must not be tested for 0x100/0x200.

The capture gives no idx, so the script classifies each element: a value above
HEAP_MIN is treated as a pointer and reported as unresolved rather than
silently ANDed. Only elements that look like a flag word are judged.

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

LYRD2 = re.compile(r"^y35a_lyrd2: ci=(\d+) d=(\d+) ptr=(0x[0-9a-f]+) co=(-?\d+) "
                   r"p=(0x[0-9a-f]+) f4=(0x[0-9a-f]+) g60000=(\d+)")

# y35a_ctx_walk binds a context index to its root handle, and y35a_ctx binds
# that same root handle to a pid. Joining them is the only reliable way to say
# which process a ci belongs to: ci is an array index, not a pid, and reading
# it as a pid silently swaps SpringBoard and backboardd.
CTX_WALK = re.compile(r"^y35a_ctx_walk: swap=\d+ ci=(\d+) pid=(\d+) rooth=(0x[0-9a-f]+)")
CTX = re.compile(r"^y35a_ctx: swap=\d+ i=(\d+)/\d+ ptr=0x[0-9a-f]+ pid=(\d+)/"
                 r"\d+ .*? rooth=(0x[0-9a-f]+)")

PID_NAMES = {35: "SpringBoard", 36: "backboardd"}

FLAG_NEEDS_DISPLAY = 0x100
FLAG_NEEDS_LAYOUT = 0x200
DISPLAY_GUARD = 0x60000

# The tf[] window mixes two kinds of value. In the v54 capture the real flag
# words were 0x2000003e and 0x2000001f, and the hash node pointers were
# 0x12aa0b0, 0x121f400, 0x1260df0 and 0x2c0444. Bit 29 (0x20000000) separates
# them cleanly: every flag word seen carries it, no node pointer does. A size
# threshold does NOT work, because 0x2000003e is numerically larger than
# 0x12aa0b0 while being a flag word.
FLAG_TAG = 0x20000000


def is_flag_word(v):
    return bool(v & FLAG_TAG)


def is_node_pointer(v):
    """A hash node address: a real pointer, so it is above the flag-word range
    and carries none of the flag tag. 0x8000 is neither (it is a small
    bit-field that sits beside a flag word) and is treated as inert."""
    return v > 0xFFFFF and not (v & FLAG_TAG)


HEAP_MIN = 0x10000


def parse_lyr(lines):
    out = {}
    for line in lines:
        m = LYR.match(line)
        if m:
            ci, d, ptr, fl, lb, cnt, cvt, cid, c10, sub = m.groups()
            out[(int(ci), int(d), ptr)] = dict(
                fl=int(fl, 16), lb=int(lb, 16), cnt=int(cnt, 16),
                cid=int(cid, 16), c10=int(c10, 16), sub=int(sub))
    return out


def parse_ctx_pids(lines):
    """Map context index -> pid by joining y35a_ctx_walk (ci -> rooth) with
    y35a_ctx (rooth -> pid). Without this the ci is meaningless."""
    root_to_pid = {}
    for line in lines:
        m = CTX.match(line)
        if m:
            _i, pid, rooth = m.groups()
            root_to_pid[rooth.lower()] = int(pid)
    ci_to_pid = {}
    for line in lines:
        m = CTX_WALK.match(line)
        if m:
            ci, pid, rooth = m.groups()
            # y35a_ctx_walk already carries the pid; prefer the direct join
            # and fall back to the rooth lookup when the field is absent.
            ci_to_pid[int(ci)] = int(pid) if pid else root_to_pid.get(rooth.lower())
    return ci_to_pid


def label(ci_to_pid, ci):
    pid = ci_to_pid.get(ci)
    if pid is None:
        return f"ctx={ci}"
    name = PID_NAMES.get(pid)
    return f"ctx={ci}({name or 'pid' + str(pid)})"


def main():
    if len(sys.argv) != 2:
        raise SystemExit(__doc__)
    lines = Path(sys.argv[1]).read_text(errors="replace").splitlines()

    v54 = [(i, m) for i, m in ((i, LYRD_V54.match(l)) for i, l in enumerate(lines)) if m]
    v53 = [(i, m) for i, m in ((i, LYRD_V53.match(l)) for i, l in enumerate(lines)) if m]
    g2 = [(i, m) for i, m in ((i, LYRD2.match(l)) for i, l in enumerate(lines)) if m]

    if v54:
        report_v54(lines, v54, g2, parse_ctx_pids(lines))
    elif v53:
        report_v53_rejected(len(v53))
    else:
        print("no y35a_lyrd lines: this capture has neither the v53 nor the v54 probe")


def report_v53_rejected(count):
    print(f"{count} v53-format y35a_lyrd line(s) found.\n")
    print("REFUSING TO GIVE A VERDICT.")
    print()
    print("nd/nl read bits 27/28 of the CALayer word at +0x24, which are not the")
    print("dirty flags. The flags are stored by CA::Layer::mark through")
    print("CA::Layer::thread_flags_(); see ANALYSIS-v54-result.md section 2 for")
    print("the full two-branch model. Re-capture with the v54 or v55 probe.")


def report_v54(lines, matches, guard, ci_to_pid):
    lyr = parse_lyr(lines)
    guard_by_key = {}
    for _i, m in guard:
        ci, d, ptr, co, p, f4, g = m.groups()
        guard_by_key[(int(ci), int(d), ptr)] = dict(
            co=int(co), p=int(p, 16), f4=int(f4, 16), g=int(g))

    print(f"{len(matches)} y35a_lyrd line(s), {len(guard)} y35a_lyrd2 line(s)\n")
    roots = []
    for _i, m in matches:
        ci, d, ptr, tf, l252, l8 = m.groups()
        ci, d = int(ci), int(d)
        words = [int(x, 16) for x in tf.split(",")]
        pointers = [w for w in words if is_node_pointer(w)]
        flagwords = [w for w in words if is_flag_word(w)]

        nd = any(w & FLAG_NEEDS_DISPLAY for w in flagwords)
        nl = any(w & FLAG_NEEDS_LAYOUT for w in flagwords)
        b = lyr.get((ci, d, ptr), {})
        g = guard_by_key.get((ci, d, ptr))

        print(f"{label(ci_to_pid, ci)} d={d} ptr={ptr}")
        print("  tf = " + " ".join(f"{w:08x}" for w in words))
        if pointers:
            print("  pointer-like slots: "
                  + ", ".join(f"0x{w:x}" for w in pointers)
                  + "  (branch B: flag word is *(node), not the slot)")
        if flagwords:
            print("  inline flag candidates: "
                  + ", ".join(f"0x{w:x}" for w in flagwords))
        print(f"  needsDisplay={int(nd)} needsLayout={int(nl)}"
              + ("" if not pointers else "  (partial: pointer slots unread)"))
        print(f"  l252=0x{int(l252, 16):x}  l8={l8}")
        if g:
            print(f"  display guard: co={g['co']} p=0x{g['p']:x} "
                  f"f4=0x{g['f4']:x} g60000={g['g']}")
        if b:
            print(f"  contents cnt=0x{b['cnt']:x} cid={b['cid']:x}/{b['c10']:x} "
                  f"sub={b['sub']} lb=0x{b['lb']:x} fl=0x{b['fl']:x}")
        if d == 0:
            roots.append((ci, nd, nl, b, pointers, g))
        print()

    print("=" * 62)
    print("root layers (d=0): the verdict")
    for ci, nd, nl, b, pointers, g in roots:
        cnt = b.get("cnt", 0)
        print(f"{label(ci_to_pid, ci)}: needsDisplay={int(nd)} needsLayout={int(nl)} "
              f"contents=0x{cnt:x}")
        if pointers and not nd:
            print("  -> some slots are hash nodes; the flag word lives inside")
            print("     them and this capture cannot read it. Do not conclude.")
        elif cnt == 0 and nd:
            print("  -> the layer asked to be redrawn but no backing store was "
                  "ever attached: the decision point is downstream, in "
                  "CABackingStorePrepareUpdates_.")
        elif cnt == 0 and not nd:
            print("  -> nothing ever asked this layer to redraw: the decision "
                  "point is upstream, in SpringBoard's scene lifecycle.")
        elif cnt != 0:
            print("  -> a backing store exists; re-read the SwapEnd evidence.")
        if g:
            if g["g"]:
                print("     and the -[CALayer display] guard is SET, so display")
                print("     would return before _display even if marked.")
            else:
                print("     and the display guard is clear, so display would run.")


if __name__ == "__main__":
    main()
