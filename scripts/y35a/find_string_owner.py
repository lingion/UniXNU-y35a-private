#!/usr/bin/env python3
"""Find literal ASCII string occurrences in the raw image, then for each
hit locate the nearest preceding Mach-O 64 header (within a backward
search window) and report it as the probable owning binary. This avoids
relying on an exact cataloged file size, which may not match this
particular image snapshot.

Usage:
  find_string_owner.py <raw_image> --needle backboardd \
      [--max-hits 20] [--back-window 8388608]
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
    try:
        magic, cputype, cpusubtype, filetype, ncmds, sizeofcmds, flags, reserved = (
            struct.unpack_from("<IiiIIIII", buf, off))
    except struct.error:
        return None
    if magic != MH_MAGIC_64:
        return None
    cursor = off + 32
    max_end = 0
    segs = []
    for _ in range(ncmds):
        if cursor + 8 > len(buf):
            return None
        cmd, cmdsize = struct.unpack_from("<II", buf, cursor)
        if cmdsize == 0 or cmdsize > 100000 or cursor + cmdsize > len(buf):
            return None
        if cmd == LC_SEGMENT_64:
            if cursor + 8 + 64 > len(buf):
                return None
            (segname, vmaddr, vmsize, fileoff, filesize, maxprot, initprot,
             nsects, sflags) = struct.unpack_from("<16sQQQQiiII", buf, cursor + 8)
            segname = segname.rstrip(b"\x00").decode("ascii", "replace")
            segs.append((segname, fileoff, filesize))
            max_end = max(max_end, fileoff + filesize)
        cursor += cmdsize
    return {
        "filetype": filetype,
        "ncmds": ncmds,
        "segs": segs,
        "computed_size": max_end,
    }


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("image")
    ap.add_argument("--needle", required=True)
    ap.add_argument("--max-hits", type=int, default=20)
    ap.add_argument("--back-window", type=int, default=8 * 1024 * 1024)
    args = ap.parse_args()

    needle = args.needle.encode("ascii")
    magic_bytes = struct.pack("<I", MH_MAGIC_64)

    with open(args.image, "rb") as f:
        mm = mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ)
        total = len(mm)
        print(f"image size = {total}", file=sys.stderr)
        pos = 0
        hits = 0
        seen_owners = set()
        while hits < args.max_hits:
            idx = mm.find(needle, pos)
            if idx == -1:
                break
            pos = idx + 1
            # search backward for nearest preceding Mach-O header
            win_start = max(0, idx - args.back_window)
            search_region = mm[win_start:idx]
            owner_off = None
            scan_from = len(search_region)
            while True:
                j = search_region.rfind(magic_bytes, 0, scan_from)
                if j == -1:
                    break
                abs_off = win_start + j
                info = parse_macho_at(mm, abs_off)
                if info is not None and abs_off + info["computed_size"] >= idx:
                    owner_off = abs_off
                    break
                scan_from = j
            string_off = idx
            print(f"string_offset={string_off:#x} ({string_off}) "
                  f"owner_macho_offset={owner_off if owner_off is None else hex(owner_off)} "
                  f"{'(' + str(owner_off) + ')' if owner_off is not None else ''}")
            if owner_off is not None:
                if owner_off not in seen_owners:
                    seen_owners.add(owner_off)
                    info = parse_macho_at(mm, owner_off)
                    print(f"  -> owner info: computed_size={info['computed_size']} "
                          f"filetype={info['filetype']} segs={info['segs']}")
            hits += 1
        mm.close()
        print(f"done, {hits} string hits, {len(seen_owners)} distinct owners",
              file=sys.stderr)


if __name__ == "__main__":
    main()
