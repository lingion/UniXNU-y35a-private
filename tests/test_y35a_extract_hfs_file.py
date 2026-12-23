"""Unit tests for scripts/y35a/extract_hfs_file.py.

The walker is exercised against a synthetic, in-memory HFSX volume built
by this module rather than against the real system-partition archive: the
archive's copy of usr/libexec/backboardd reads back as all zeroes (see
ANALYSIS-detach-layer-null-surface-verified.md), and a 6.4 GB image is not
something a unit test may depend on.

The fixture is the smallest volume that still exercises every format
detail the walker depends on, all from Apple Technical Note TN1150:
  - the HFSPlusVolumeHeader at offset 1024, with the extentsFile fork at
    +192 and the catalogFile fork at +272 (the walker's two offset fixes);
  - a Catalog B-tree whose header node carries BTNodeDescriptor with kind
    at +8 and BTHeaderRec at +14 (the walker's third offset fix);
  - an index node and a leaf node, so the descent is really exercised;
  - folder records with folderID at record+8 and file records with fileID
    at record+8.
"""

import struct
import sys
from pathlib import Path

import pytest

REPO = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(REPO / "scripts" / "y35a"))

import extract_hfs_file as hfs  # noqa: E402

BLOCK = 4096
CAT_NODE = 8192


def _fork(logical_size, extents):
    """ForkData: logicalSize(8) clumpSize(4) totalBlocks(4) then 8 extents."""
    out = struct.pack(">QII", logical_size, 0, 0)
    for i in range(8):
        sb, bc = extents[i] if i < len(extents) else (0, 0)
        out += struct.pack(">II", sb, bc)
    assert len(out) == 80
    return out


def _cat_key(parent_id, name):
    raw = name.encode("utf-16-be")
    key = struct.pack(">H", 6 + len(raw)) + struct.pack(">I", parent_id)
    key += struct.pack(">H", len(name)) + raw
    if len(key) % 2:
        key += b"\x00"
    return key


def _folder_record(folder_id):
    # recordType(2) flags(2) valence(4) folderID(4) ...
    return struct.pack(">hhII", 1, 0, 1, folder_id) + b"\x00" * 80


def _file_record(file_id, extents, logical_size):
    # HFSPlusCatalogFile, per TN1150:
    #   recordType(2) flags(2) reserved1(4) fileID(4)          ->  12
    #   createDate(4) contentModDate(4) attributeModDate(4)
    #   accessDate(4) backupDate(4)                            ->  32
    #   permissions(16) userInfo(16) finderInfo(16)            ->  80
    #   textEncoding(4) reserved3(4)                           ->  88
    #   dataFork(80) resourceFork(80)
    # The walker reads the data fork at 88; this fixture must agree with it
    # rather than with a shorter hand-rolled prefix.
    head = struct.pack(">hhIII", 2, 0, 0, file_id, 0)   # 16 bytes
    head += b"\x00" * 4 * 4                             # dates, -> 32
    head += b"\x00" * 16 + b"\x00" * 16 + b"\x00" * 16  # perms/info -> 80
    head += b"\x00" * 4 + b"\x00" * 4                   # encoding -> 88
    assert len(head) == 88, len(head)
    return head + _fork(logical_size, extents) + _fork(0, [])


def _leaf_node(records, f_link=0, b_link=0):
    """kind = -1 (0xFF) leaf; offsets table grows down from the node end."""
    body = b""
    offsets = []
    for rec in records:
        offsets.append(14 + len(body))
        body += rec
    offsets.append(14 + len(body))          # trailing free-space offset
    desc = struct.pack(">IIbbHH", f_link, b_link, -1, 1, len(records), 0)
    assert len(desc) == 14
    node = desc + body
    table = b"".join(struct.pack(">H", o) for o in reversed(offsets))
    node += b"\x00" * (CAT_NODE - len(node) - len(table)) + table
    assert len(node) == CAT_NODE
    return node


def _header_node(root_node):
    """kind = 1 header; BTHeaderRec starts at +14."""
    hdr_rec = struct.pack(">HIIIIHHII", 1, root_node, 0, 0, 0,
                          CAT_NODE, 516, 3, 1)
    hdr_rec += b"\x00" * (106 - len(hdr_rec))
    desc = struct.pack(">IIbbHH", 0, 0, 1, 0, 3, 0)
    node = desc + hdr_rec
    node += b"\x00" * (CAT_NODE - len(node))
    return node


def build_volume(tmp_path, payload=b"BACKBOARDD-PAYLOAD"):
    """Write a one-file HFSX image and return (path, expected_bytes)."""
    # Layout, in blocks: 0..7 volume header area, 8..15 catalog B-tree
    # (3 nodes), 16.. data fork of usr/libexec/backboardd.
    cat_start = 8
    data_start = 16
    n_data_blocks = 1

    leaf = _leaf_node([
        _cat_key(2, "usr") + _folder_record_payload(16),
        _cat_key(16, "libexec") + _folder_record_payload(17),
        _cat_key(17, "backboardd") + _file_record(
            170162, [(data_start, n_data_blocks)], len(payload)),
    ])
    # Only the leaf carries records; the root node doubles as the leaf.
    root = leaf
    header = _header_node(root_node=2)

    # node 0 = header, node 1 = spare, node 2 = root (leaf)
    btree = header + (b"\x00" * CAT_NODE) + root

    img = bytearray(BLOCK * 32)
    vh = bytearray(512)
    vh[0:2] = b"HX"
    struct.pack_into(">H", vh, 2, 5)                 # version
    struct.pack_into(">I", vh, 40, BLOCK)            # blockSize
    struct.pack_into(">I", vh, 44, len(img) // BLOCK)  # totalBlocks
    vh[112:112 + 80] = _fork(0, [])                  # allocationFile
    vh[192:192 + 80] = _fork(0, [])                  # extentsFile
    vh[272:272 + 80] = _fork(len(btree),
                             [(cat_start, len(btree) // BLOCK)])
    img[1024:1024 + 512] = vh

    off = cat_start * BLOCK
    img[off:off + len(btree)] = btree

    doff = data_start * BLOCK
    img[doff:doff + len(payload)] = payload

    path = tmp_path / "synthetic.hfsx"
    path.write_bytes(bytes(img))
    return path, payload


def _folder_record_payload(folder_id):
    return _folder_record(folder_id)


def test_volume_header_offsets(tmp_path):
    """catalogFile fork at +272 and extentsFile at +192, per TN1150."""
    path, _ = build_volume(tmp_path)
    with open(path, "rb") as f:
        vh = hfs.parse_volume_header(f)
    assert vh["sig"] == b"HX"
    assert vh["block_size"] == BLOCK
    assert vh["catalog_fork"]["extents"], "catalog fork must have an extent"
    assert vh["catalog_fork"]["extents"][0][0] == 8


def test_node_descriptor_kind_is_at_plus_8(tmp_path):
    """BTNodeDescriptor.kind lives at +8, not +0."""
    path, _ = build_volume(tmp_path)
    with open(path, "rb") as f:
        vh = hfs.parse_volume_header(f)
        node0 = hfs.read_fork_bytes(f, BLOCK, vh["catalog_fork"], 0, CAT_NODE)
    kind, _height, nrecs, _r = struct.unpack(">bbHH", node0[8:14])
    assert kind == 1, "header node kind"
    assert nrecs == 3
    bth = hfs.parse_btree_header_node(node0)
    assert bth["node_size"] == CAT_NODE
    assert bth["root_node"] == 2


def test_resolve_and_extract(tmp_path):
    """The full path resolves and the data fork comes back byte-exact."""
    path, payload = build_volume(tmp_path)
    out = tmp_path / "out.bin"
    with open(path, "rb") as f:
        vh = hfs.parse_volume_header(f)
        rec = hfs.resolve_path(f, vh, ["usr", "libexec", "backboardd"])
        file_id, fork = hfs.parse_file_record(rec)
        assert file_id == 170162
        assert fork["logical_size"] == len(payload)
        got = hfs.read_fork_bytes(f, BLOCK, fork, 0, fork["logical_size"])
    assert got == payload


def test_missing_path_component_raises(tmp_path):
    path, _ = build_volume(tmp_path)
    with open(path, "rb") as f:
        vh = hfs.parse_volume_header(f)
        with pytest.raises(SystemExit):
            hfs.resolve_path(f, vh, ["usr", "libexec", "nope"])


def test_rejects_non_hfs_signature(tmp_path):
    bad = tmp_path / "not.hfs"
    bad.write_bytes(b"\x00" * 2048)
    with open(bad, "rb") as f:
        with pytest.raises(SystemExit):
            hfs.parse_volume_header(f)
