#!/usr/bin/env python3
"""Minimal read-only HFS+/HFSX catalog walker.

Given a raw (non-sparse) HFS+/HFSX volume image, resolves a POSIX-style
path (e.g. usr/libexec/backboardd) to its CNID via the Catalog B-tree,
then reads its data fork via the Extents B-tree (overflow extents only
consulted if the file has more than 8 extents, which is not expected
for files this size), and writes the extracted bytes to --out.

Format reference: Apple Technical Note TN1150 (HFS Plus Volume Format).
This is a format reader only (no encryption/DRM involved); comparable
in scope to the open-source hfsutils/hfsprogs catalog walkers.

Usage:
  extract_hfs_file.py --image <raw.img> --path usr/libexec/backboardd --out <out>
  extract_hfs_file.py --image <raw.img> --path usr/libexec/backboardd --locate-only
"""
import argparse
import struct
import sys


def read_at(f, off, n):
    f.seek(off)
    data = f.read(n)
    if len(data) < n:
        raise SystemExit(f"short read at {off:#x}: got {len(data)} want {n}")
    return data


def parse_fork_data(buf):
    logical_size, clump_size, total_blocks = struct.unpack(">QII", buf[0:16])
    extents = []
    off = 16
    for i in range(8):
        sb, bc = struct.unpack(">II", buf[off:off + 8])
        if bc:
            extents.append((sb, bc))
        off += 8
    return {"logical_size": logical_size, "total_blocks": total_blocks, "extents": extents}


def parse_volume_header(f):
    hdr = read_at(f, 1024, 512)
    sig = hdr[0:2]
    if sig not in (b"H+", b"HX"):
        raise SystemExit(f"not HFS+/HFSX (sig={sig!r})")
    version, = struct.unpack(">H", hdr[2:4])
    block_size, = struct.unpack(">I", hdr[40:44])
    total_blocks, = struct.unpack(">I", hdr[44:48])
    # HFSPlusVolumeHeader (TN1150): allocationFile fork @112,
    # extentsFile fork @192, catalogFile fork @272 (each ForkData 80 bytes).
    extents_fork = parse_fork_data(hdr[192:192 + 80])
    catalog_fork = parse_fork_data(hdr[272:272 + 80])
    return {
        "sig": sig, "version": version, "block_size": block_size,
        "total_blocks": total_blocks,
        "catalog_fork": catalog_fork, "extents_fork": extents_fork,
    }


def read_fork_bytes(f, block_size, fork, start, length):
    out = b""
    remaining_skip = start
    remaining_len = length
    for sb, bc in fork["extents"]:
        ext_bytes = bc * block_size
        if remaining_skip >= ext_bytes:
            remaining_skip -= ext_bytes
            continue
        take_off = sb * block_size + remaining_skip
        take_len = min(ext_bytes - remaining_skip, remaining_len)
        out += read_at(f, take_off, take_len)
        remaining_len -= take_len
        remaining_skip = 0
        if remaining_len <= 0:
            break
    if remaining_len > 0:
        raise SystemExit(f"fork exhausted with {remaining_len} bytes still requested "
                          f"(file has >8 extents; overflow B-tree not implemented)")
    return out


def read_node(f, block_size, fork, node_num, node_size):
    return read_fork_bytes(f, block_size, fork, node_num * node_size, node_size)


def parse_btree_header_node(node0):
    # BTNodeDescriptor is 14 bytes: fLink(4) bLink(4) kind(1) height(1)
    # numRecords(2) reserved(2). BTHeaderRec (106 bytes) follows at +14.
    hdr = node0[14:14 + 106]
    (tree_depth, root_node, leaf_recs, first_leaf, last_leaf, node_size,
     max_key_len, total_nodes, free_nodes) = struct.unpack(">HIIIIHHII", hdr[0:30])
    return {"node_size": node_size, "root_node": root_node, "tree_depth": tree_depth}


def get_records(node_data, node_size):
    # BTNodeDescriptor: fLink(4) bLink(4) kind(1,@8) height(1,@9) numRecords(2,@10) reserved(2,@12)
    kind, height, nrecs, _resv = struct.unpack(">bbHH", node_data[8:14])
    offsets = []
    for i in range(nrecs + 1):
        pos = node_size - 2 * (i + 1)
        off, = struct.unpack(">H", node_data[pos:pos + 2])
        offsets.append(off)
    recs = []
    for i in range(nrecs):
        recs.append(node_data[offsets[i]:offsets[i + 1]])
    return kind, recs


def cat_key(rec):
    key_len, = struct.unpack(">H", rec[0:2])
    parent_id, = struct.unpack(">I", rec[2:6])
    name_len, = struct.unpack(">H", rec[6:8])
    name_bytes = rec[8:8 + name_len * 2]
    name = name_bytes.decode("utf-16-be", errors="replace")
    total = 2 + key_len
    return parent_id, name, total


def find_in_catalog(f, block_size, catalog_fork, node_size, root_node, parent_id, name):
    node_num = root_node
    while True:
        node_data = read_node(f, block_size, catalog_fork, node_num, node_size)
        kind, recs = get_records(node_data, node_size)
        if kind == 0:  # index node
            chosen = None
            for rec in recs:
                pid, nm, klen = cat_key(rec)
                if (pid, nm) <= (parent_id, name):
                    chosen = rec
                else:
                    break
            if chosen is None:
                chosen = recs[0]
            pid, nm, klen = cat_key(chosen)
            child_node, = struct.unpack(">I", chosen[klen:klen + 4])
            node_num = child_node
            continue
        else:  # leaf node (kind == -1)
            for rec in recs:
                pid, nm, klen = cat_key(rec)
                if pid == parent_id and nm == name:
                    return rec[klen:]
            return None


def resolve_path(f, vh, path_parts):
    block_size = vh["block_size"]
    catalog_fork = vh["catalog_fork"]
    node0 = read_fork_bytes(f, block_size, catalog_fork, 0, 4096)
    bth = parse_btree_header_node(node0)
    node_size = bth["node_size"]
    root_node = bth["root_node"]
    parent_id = 2  # kHFSRootFolderID
    rec = None
    for i, part in enumerate(path_parts):
        rec = find_in_catalog(f, block_size, catalog_fork, node_size, root_node, parent_id, part)
        if rec is None:
            raise SystemExit(f"path component not found: {part!r} under parent {parent_id} "
                              f"(resolved so far: {'/'.join(path_parts[:i])})")
        rec_type, = struct.unpack(">h", rec[0:2])
        if rec_type == 1:  # folder record
            # HFSPlusCatalogFolder: recordType(2) flags(2) valence(4) folderID(4,@8)
            folder_id, = struct.unpack(">I", rec[8:12])
            parent_id = folder_id
        elif rec_type == 2:  # file record
            if i != len(path_parts) - 1:
                raise SystemExit(f"{part!r} is a file but path continues")
            return rec
        else:
            raise SystemExit(f"unexpected catalog record type {rec_type} for {part!r}")
    raise SystemExit("path resolved to a folder, not a file")


def parse_file_record(rec):
    file_id, = struct.unpack(">I", rec[8:12])
    data_fork_off = 2 + 2 + 4 + 4 + 4 * 4 + 4 + 16 + 16 + 16 + 4 + 4
    data_fork = parse_fork_data(rec[data_fork_off:data_fork_off + 80])
    return file_id, data_fork


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--image", required=True)
    ap.add_argument("--path", required=True)
    ap.add_argument("--out")
    ap.add_argument("--locate-only", action="store_true")
    args = ap.parse_args()

    with open(args.image, "rb") as f:
        vh = parse_volume_header(f)
        print(f"volume sig={vh['sig']!r} block_size={vh['block_size']} "
              f"total_blocks={vh['total_blocks']}", file=sys.stderr)
        parts = [p for p in args.path.split("/") if p]
        rec = resolve_path(f, vh, parts)
        file_id, data_fork = parse_file_record(rec)
        print(f"found CNID={file_id} logical_size={data_fork['logical_size']} "
              f"extents={data_fork['extents']}", file=sys.stderr)
        if data_fork["extents"]:
            first_sb, first_bc = data_fork["extents"][0]
            abs_off = first_sb * vh["block_size"]
            print(f"first_extent_abs_offset={abs_off:#x} ({abs_off})", file=sys.stderr)
        if args.locate_only:
            return
        data = read_fork_bytes(f, vh["block_size"], data_fork, 0, data_fork["logical_size"])
        out_path = args.out or (parts[-1])
        with open(out_path, "wb") as o:
            o.write(data)
        print(f"wrote {len(data)} bytes to {out_path}", file=sys.stderr)


if __name__ == "__main__":
    main()
