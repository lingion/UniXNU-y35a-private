#!/usr/bin/env python3
"""Widen the XNU-owned RAM window inside a built entry.bin, kernel untouched.

The Y35A shim hands XNU one contiguous physical span. Its size appears in two
places inside entry.bin and nowhere else that XNU reads:

  boot_args.memorySize     struct+0x18   (arm_vm_init consumes this)
  boot_args.memSizeActual  struct+0x178  (ml_get_booter_memory_size prefers it)
  ADT /chosen/dram-size                adt+0x288
  ADT /chosen/darwinboot-memory-size   adt+0x2b4

The measured usable bank is 0xa0000000..0xfffff000 (evidence/y35a-20261102
/proc/iomem summary), so any window that ends past that is refused. The 1 GiB
window these runs shipped with left about 102 MiB available, memorystatus
killed mediaserverd for vm-pageshortage, and SpringBoard's main thread then
blocked forever in +[AVSystemController sharedAVSystemController] waiting on
it. 0x5fe00000 (1.5 GiB minus 32 KiB) is the largest 2 MiB-aligned span that
keeps the whole window inside the measured bank.

Every field is read and compared before it is written, so a layout drift turns
into a hard failure instead of a silently inconsistent image.
"""
import argparse
import struct
import sys

DEFAULT_WINDOW = 0x5fe00000
EXPECTED_WINDOW = 0x40000000
WINDOW_BASE = 0xa0004000
BANK_END = 0xfffff000
CMD_LINE_OFFSET = 0x6c
BOOT_ARGS_FIELDS = ((0x18, 'memorySize'), (0x178, 'memSizeActual'))
ADT_FIELDS = ((0x288, 'dram-size'), (0x2b4, 'darwinboot-memory-size'))
ADT_HEAD = b'\x06\x00\x00\x00\x09\x00\x00\x00name\x00'


def locate(blob):
    """Return (boot_args base, ADT base) inside entry.bin, or raise."""
    cmd = blob.find(b'-v serial=3')
    if cmd < CMD_LINE_OFFSET:
        raise ValueError('boot-args command line not found')
    adt = blob.find(ADT_HEAD)
    if adt < 0:
        raise ValueError('device tree not found')
    if adt < cmd - CMD_LINE_OFFSET:
        raise ValueError('device tree overlaps the boot-args struct')
    return cmd - CMD_LINE_OFFSET, adt


def read_window(blob):
    base, adt = locate(blob)
    return [struct.unpack_from('<Q', blob, base + off)[0] for off, _ in BOOT_ARGS_FIELDS], \
        [struct.unpack_from('<Q', blob, adt + off)[0] for off, _ in ADT_FIELDS]


def widen(blob, window=DEFAULT_WINDOW, expected=EXPECTED_WINDOW):
    """Return a copy of blob whose owned window is `window` bytes."""
    if window < 0x10000000:
        raise ValueError('window below the shim minimum')
    if window % 0x200000:
        raise ValueError('window size must be 2 MiB aligned')
    if WINDOW_BASE + window > BANK_END:
        raise ValueError('window end %#x exceeds the measured bank end %#x'
                         % (WINDOW_BASE + window, BANK_END))

    out = bytearray(blob)
    base, adt = locate(out)
    for off, name in BOOT_ARGS_FIELDS:
        got = struct.unpack_from('<Q', out, base + off)[0]
        if got != expected:
            raise ValueError('boot_args.%s is %#x, expected %#x' % (name, got, expected))
        struct.pack_into('<Q', out, base + off, window)
    for off, name in ADT_FIELDS:
        got = struct.unpack_from('<Q', out, adt + off)[0]
        if got != expected:
            raise ValueError('ADT %s is %#x, expected %#x' % (name, got, expected))
        struct.pack_into('<Q', out, adt + off, window)
    return bytes(out)


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('entry', help='entry.bin to read')
    ap.add_argument('out', help='patched entry.bin to write')
    ap.add_argument('--window', type=lambda s: int(s, 0), default=DEFAULT_WINDOW,
                    help='new owned window size in bytes (default 0x5fe00000)')
    ap.add_argument('--expected', type=lambda s: int(s, 0), default=EXPECTED_WINDOW,
                    help='window size the input must currently carry')
    args = ap.parse_args()

    blob = open(args.entry, 'rb').read()
    try:
        boot, adt = read_window(blob)
        out = widen(blob, args.window, args.expected)
    except ValueError as exc:
        raise SystemExit('refused: %s' % exc)

    boot2, adt2 = read_window(out)
    if set(boot2 + adt2) != {args.window}:
        raise SystemExit('self-check failed: %r / %r' % (boot2, adt2))
    if len(out) != len(blob):
        raise SystemExit('self-check failed: length changed')
    open(args.out, 'wb').write(out)
    print('boot_args memorySize/memSizeActual %r -> %r' % (boot, boot2))
    print('ADT       dram-size/darwinboot-memory-size %r -> %r' % (adt, adt2))
    print('window %#x..%#x (%d MiB)'
          % (WINDOW_BASE, WINDOW_BASE + args.window, args.window >> 20))


if __name__ == '__main__':
    sys.exit(main())
