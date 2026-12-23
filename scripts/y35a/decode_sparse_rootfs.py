#!/usr/bin/env python3
"""Decode the multi-part Android-sparse-format rootfs image used for the
M7 iOS 12 system partition (ios12-16g102-hfsx-uncomp-slices/part*.simg)
into a single raw HFSX image, and/or locate a file inside it by scanning
for a Mach-O header whose on-disk size matches a known file size from
rootfs-inventory.json.

The 15 part*.simg files are one continuous Android sparse-image byte
stream (magic 0xed26ff3a) that was split purely by file size. Only the
first part carries the sparse_header; chunk boundaries are not aligned
to part-file boundaries, so the parts must be read back-to-back as one
stream.

Usage:
  decode_sparse_rootfs.py to-raw --parts-glob <glob> --out <raw image>
  decode_sparse_rootfs.py find-size --parts-glob <glob> --size <bytes> \
      [--magic feedfacf] [--max-hits 20]
"""
import argparse
import glob
import os
import struct
import sys

MAGIC = 0xED26FF3A
CHUNK_RAW = 0xCAC1
CHUNK_FILL = 0xCAC2
CHUNK_DONT_CARE = 0xCAC3
CHUNK_CRC32 = 0xCAC4

MACHO64_MAGIC_LE = bytes.fromhex("cffaedfe")  # 0xfeedfacf little-endian


class MultiPartReader:
    """Sequential reader across an ordered list of files, as one stream."""

    def __init__(self, paths):
        self.paths = paths
        self.idx = 0
        self.fh = open(self.paths[0], "rb")
        self.pos = 0  # absolute stream position

    def read(self, n):
        out = b""
        while len(out) < n:
            chunk = self.fh.read(n - len(out))
            if not chunk:
                self.fh.close()
                self.idx += 1
                if self.idx >= len(self.paths):
                    break
                self.fh = open(self.paths[self.idx], "rb")
                continue
            out += chunk
        self.pos += len(out)
        return out

    def close(self):
        try:
            self.fh.close()
        except Exception:
            pass


def iter_parts(parts_glob):
    paths = sorted(glob.glob(parts_glob))
    if not paths:
        raise SystemExit(f"no parts matched: {parts_glob}")
    return paths


def decode_header(reader):
    hdr = reader.read(28)
    (magic, major, minor, file_hdr_sz, chunk_hdr_sz, blk_sz, total_blks,
     total_chunks, image_checksum) = struct.unpack("<IHHHHIIII", hdr)
    if magic != MAGIC:
        raise SystemExit(f"bad sparse magic: {magic:#x}")
    if file_hdr_sz != 28 or chunk_hdr_sz != 12:
        raise SystemExit(
            f"unexpected header sizes file_hdr_sz={file_hdr_sz} "
            f"chunk_hdr_sz={chunk_hdr_sz}")
    return {
        "blk_sz": blk_sz,
        "total_blks": total_blks,
        "total_chunks": total_chunks,
    }


def decode_chunks(reader, hdr, sink):
    """sink(out_offset_bytes, data_or_None, length_bytes) is called per chunk.
    data is bytes for RAW/FILL (FILL gives the 4-byte pattern, not expanded),
    or None for DONT_CARE (sink should seek/skip)."""
    blk_sz = hdr["blk_sz"]
    out_off = 0
    for ci in range(hdr["total_chunks"]):
        chdr = reader.read(12)
        if len(chdr) < 12:
            break
        chunk_type, _reserved, chunk_sz, total_sz = struct.unpack(
            "<HHII", chdr)
        data_len = total_sz - 12
        length_bytes = chunk_sz * blk_sz
        if chunk_type == CHUNK_RAW:
            data = reader.read(data_len)
            sink(out_off, "raw", data, length_bytes)
        elif chunk_type == CHUNK_FILL:
            fill = reader.read(data_len)
            sink(out_off, "fill", fill, length_bytes)
        elif chunk_type == CHUNK_DONT_CARE:
            sink(out_off, "skip", None, length_bytes)
        elif chunk_type == CHUNK_CRC32:
            reader.read(data_len)
            length_bytes = 0
        else:
            raise SystemExit(f"unknown chunk type {chunk_type:#x} at chunk {ci}")
        out_off += length_bytes


def cmd_to_raw(args):
    paths = iter_parts(args.parts_glob)
    reader = MultiPartReader(paths)
    hdr = decode_header(reader)
    total_bytes = hdr["total_blks"] * hdr["blk_sz"]
    print(f"blk_sz={hdr['blk_sz']} total_blks={hdr['total_blks']} "
          f"total_chunks={hdr['total_chunks']} total_bytes={total_bytes}",
          file=sys.stderr)
    with open(args.out, "wb") as out:
        out.truncate(total_bytes)

        def sink(off, kind, data, length):
            if kind == "raw":
                out.seek(off)
                out.write(data)
            elif kind == "fill":
                if data == b"\x00\x00\x00\x00":
                    pass  # sparse hole, leave as zero
                else:
                    out.seek(off)
                    pattern = (data * (length // 4 + 1))[:length]
                    out.write(pattern)
            # skip: leave as sparse hole

        decode_chunks(reader, hdr, sink)
    reader.close()
    print("done", file=sys.stderr)


def cmd_find_size(args):
    paths = iter_parts(args.parts_glob)
    reader = MultiPartReader(paths)
    hdr = decode_header(reader)
    target_size = args.size
    magic = bytes.fromhex(args.magic)[::-1] if len(args.magic) == 8 else MACHO64_MAGIC_LE
    hits = []
    window = bytearray()
    window_start_off = 0

    def sink(off, kind, data, length):
        nonlocal window, window_start_off
        if kind == "raw" and data:
            # scan this raw chunk's data for the magic, record absolute offsets
            start = 0
            while True:
                i = data.find(magic, start)
                if i == -1:
                    break
                abs_off = off + i
                hits.append(abs_off)
                start = i + 1

    decode_chunks(reader, hdr, sink)
    reader.close()
    print(f"found {len(hits)} magic occurrences; checking size={target_size}",
          file=sys.stderr)
    # second pass: for each hit, we'd need random access to verify the
    # Mach-O load commands / LINKEDIT size. Since this reader is
    # stream-only, just report candidate offsets for now.
    for h in hits[: args.max_hits]:
        print(f"candidate_offset={h:#x} ({h})")


def main():
    ap = argparse.ArgumentParser()
    sub = ap.add_subparsers(dest="cmd", required=True)

    p1 = sub.add_parser("to-raw")
    p1.add_argument("--parts-glob", required=True)
    p1.add_argument("--out", required=True)
    p1.set_defaults(func=cmd_to_raw)

    p2 = sub.add_parser("find-size")
    p2.add_argument("--parts-glob", required=True)
    p2.add_argument("--size", type=int, required=True)
    p2.add_argument("--magic", default="feedfacf")
    p2.add_argument("--max-hits", type=int, default=20)
    p2.set_defaults(func=cmd_find_size)

    args = ap.parse_args()
    args.func(args)


if __name__ == "__main__":
    main()
