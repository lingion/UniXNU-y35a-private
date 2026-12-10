#!/usr/bin/env python3
"""Watch USB enumeration during a Y35A boot. Logs every (vid,pid) change."""
import subprocess
import sys
import time

import usb.core

OUT = sys.argv[1] if len(sys.argv) > 1 else "/tmp/y35a-usb-watch.log"
DURATION = float(sys.argv[2]) if len(sys.argv) > 2 else 120.0


def snapshot():
    seen = set()
    for d in usb.core.find(find_all=True):
        seen.add((d.idVendor, d.idProduct))
    return seen


def ioreg_snapshot():
    try:
        out = subprocess.run(
            ["ioreg", "-p", "IOUSB", "-l", "-w0"],
            capture_output=True, text=True, timeout=5,
        ).stdout
    except Exception:
        return ""
    keep = []
    for line in out.splitlines():
        if "USB Product Name" in line or "USB Vendor Name" in line or '"idProduct"' in line or '"idVendor"' in line or '"USB Serial Number"' in line:
            keep.append(line.strip())
    return "\n".join(keep)


def main():
    t0 = time.time()
    last = None
    with open(OUT, "w") as f:
        while time.time() - t0 < DURATION:
            cur = snapshot()
            if cur != last:
                f.write("%.1fs %s\n" % (time.time() - t0, sorted(cur)))
                if last is not None:
                    added = cur - last
                    removed = last - cur
                    if added or removed:
                        f.write("%.1fs added=%s removed=%s\n" % (
                            time.time() - t0,
                            [(hex(v), hex(p)) for v, p in added],
                            [(hex(v), hex(p)) for v, p in removed],
                        ))
                        if any(v == 0x05AC for v, _ in added):
                            f.write("%.1fs APPLE_DEVICE_APPEARED\n" % (time.time() - t0))
                            f.write(ioreg_snapshot() + "\n")
                f.flush()
                last = cur
            time.sleep(0.25)


if __name__ == "__main__":
    main()
