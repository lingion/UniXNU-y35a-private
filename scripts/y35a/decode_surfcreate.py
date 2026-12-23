#!/usr/bin/env python3
"""Read the SurfCreate line: did SpringBoard ever create an IOSurface?

The IOLog ring is a fixed 53232-byte window, so the create lines from
SpringBoard's bring-up are gone by capture time. The driver therefore keeps
three cumulative counters and the display driver prints them on the sparse
SwapEnd gate:

  Y35A-DISP: SurfCreate swap=<n> total=<t> sb=<s> bb=<b> other=<o>

sb is SpringBoard (pid 35), bb is backboardd (pid 36).

This is a count of system calls that actually happened, not an
interpretation of a bit, so it holds regardless of which field layouts are
right:

  sb == 0  -> SpringBoard never created a surface. The root layer having no
              contents is then a consequence, and the cause is upstream: the
              scene never reached the point of asking for a backing store.
  sb  > 0  -> SpringBoard did create surfaces, so the problem is after that:
              either nothing wrote pixels into them or nothing submitted them.

Usage:
  decode_surfcreate.py <decode.txt>
"""

import re
import sys
from pathlib import Path

LINE = re.compile(r"^Y35A-DISP: SurfCreate swap=(\d+) total=(\d+) sb=(\d+) "
                  r"bb=(\d+) other=(\d+)")


def main():
    if len(sys.argv) != 2:
        raise SystemExit(__doc__)
    lines = Path(sys.argv[1]).read_text(errors="replace").splitlines()

    samples = []
    for line in lines:
        m = LINE.match(line)
        if m:
            swap, total, sb, bb, other = (int(x) for x in m.groups())
            samples.append(dict(swap=swap, total=total, sb=sb, bb=bb, other=other))

    if not samples:
        print("no SurfCreate line in this capture.")
        print()
        print("Either the kernel predates the counters, or no SwapEnd reached the")
        print("sparse gate (swap 0..4, 9, 14, 19, every 30th). A capture with no")
        print("SwapEnd at all means backboardd never submitted a frame.")
        return

    print(f"{len(samples)} SurfCreate sample(s)\n")
    print("swap  total    sb    bb other")
    for s in samples:
        print(f"{s['swap']:5d} {s['total']:6d} {s['sb']:5d} {s['bb']:5d} "
              f"{s['other']:5d}")

    last = samples[-1]
    print()
    print("=" * 58)
    print(f"final: total={last['total']} sb={last['sb']} bb={last['bb']} "
          f"other={last['other']}")
    print()
    if last["sb"] == 0:
        print("VERDICT: SpringBoard created NO IOSurface at all.")
        print()
        print("The root layer's missing contents is a consequence, not the cause.")
        print("The cause is upstream of QuartzCore: SpringBoard's scene never")
        print("reached the point of asking for a backing store. Look at scene")
        print("startup (makeKeyAndVisible, the first CATransaction commit, whether")
        print("the device is stuck on the lock screen) rather than at QuartzCore")
        print("internals.")
    else:
        print(f"VERDICT: SpringBoard created {last['sb']} IOSurface(s).")
        print()
        print("So the surfaces exist and the question moves to what happens after")
        print("creation: are their geometries screen-sized, does anything write")
        print("pixels into them, and are they the ones SwapEnd submits. Re-read")
        print("PxProbe and the layer tree with this in mind.")


if __name__ == "__main__":
    main()
