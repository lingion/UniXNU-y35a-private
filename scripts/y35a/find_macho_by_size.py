#!/usr/bin/env python3
"""Scan a raw HFSX system-partition image for a Mach-O (thin arm64 or
fat) executable whose true on-disk size matches a known value, and
report candidate file offsets plus a basic load-command summary.

True on-disk size for a thin Mach-O is derived from the highest
(fileoff + filesize) across all LC_SEGMENT_64 commands (the __LINKEDIT
segment is normally last and its end equals the signed file length for
codesigned iOS binaries).

Usage:
  find_macho_by_size.py <raw_image> --size 856192 [--max-report 10]
"""
import argparse
import mmap
import struct
import sys

MH_MAGIC_64 = 0xFEEDFACF
LC_SEGMENT_64 = 0x19


def parse_macho_at(buf, off):
    if off + 32 > len(buf):
        return None
    magic, cputype, cpusubtype, filetype, ncmds, sizeofcmds, flags, reserved = (
        struct.unpack_from("<IiiIIIII", buf, off))
    if magic != MH_MAGIC_64:
        return None
    cursor = off + 32
    max_end = 0
    segs = []
    for _ in range(ncmds):
        if cursor + 8 > len(buf):
            return None
        cmd, cmdsize = struct.unpack_from("<II", buf, cursor)
        if cmdsize == 0 or cursor + cmdsize > len(buf):
            return None
        if cmd == LC_SEGMENT_64:
            (segname, vmaddr, vmsize, fileoff, filesize, maxprot, initprot,
             nsects, sflags) = struct.unpack_from("<16sQQQQiiII", buf, cursor + 8)
            segname = segname.rstrip(b"\x00").decode("ascii", "replace")
            segs.append((segname, fileoff, filesize))
            max_end = max(max_end, fileoff + filesize)
        cursor += cmdsize
    return {
        "filetype": filetype,
        "ncmds": ncmds,
        "sizeofcmds": sizeofcmds,
        "segs": segs,
        "computed_size": max_end,
    }


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("image")
    ap.add_argument("--size", type=int, required=True)
    ap.add_argument("--max-report", type=int, default=10)
    ap.add_argument("--tolerance", type=int, default=0,
                     help="allow computed_size to differ from --size by this many bytes")
    args = ap.parse_args()

    magic_bytes = struct.pack("<I", MH_MAGIC_64)
    reported = 0
    with open(args.image, "rb") as f:
        mm = mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ)
        pos = 0
        total = len(mm)
        print(f"image size = {total}", file=sys.stderr)
        while True:
            idx = mm.find(magic_bytes, pos)
            if idx == -1:
                break
            info = parse_macho_at(mm, idx)
            pos = idx + 4
            if info is None:
                continue
            diff = abs(info["computed_size"] - args.size)
            if diff <= args.tolerance:
                print(f"offset={idx:#x} ({idx}) computed_size={info['computed_size']} "
                      f"filetype={info['filetype']} ncmds={info['ncmds']} "
                      f"segs={info['segs']}")
                reported += 1
                if reported >= args.max_report:
                    break
        mm.close()
    print(f"done, {reported} matching candidates reported", file=sys.stderr)


if __name__ == "__main__":
    main()
