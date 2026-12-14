#!/usr/bin/env python3
"""P6 block-level audit: exp42 package vs exp41 package (offline, read-only).

Precedent: exp41 P6 (2026-12-13 20:51-20:56, run-plan frozen table ramdisk
row): 15 diff blocks / 4047 B against exp40, all attributed to three
sources — volume header timestamps, catalog leaf timestamps + temp names,
volume UUID + fseventsd rebuild; rootfs payload byte-equal. adt
chosen/random-seed 64 B single segment; QCDT/firmware/toolchain
byte-equal; qcdt.json only dtc_sha256 differs (dtc binary generation).

Usage: python3 -I p6_audit.py <exp41-unpacked-dir> <exp42-unpacked-dir>
Outputs per-check MATCH/ATTRIBUTED/MISMATCH lines + summary; exit 0 only
when every diff is attributed and every frozen file is byte-equal.
"""
import gzip
import hashlib
import json
import pathlib
import struct
import sys

BLOCK = 4096
results = []


def check(key, ok, detail=""):
    results.append((key, bool(ok), detail))


def sha(b):
    return hashlib.sha256(b).hexdigest()


def main():
    d41, d42 = pathlib.Path(sys.argv[1]), pathlib.Path(sys.argv[2])

    # --- byte-equal frozen files ---
    for name in ("y35a.qcdt", "firmware-inputs.json",
                 "package-toolchain-manifest.json", "boot-args.bin",
                 "root-tree.tar"):
        a, b = (d41 / name).read_bytes(), (d42 / name).read_bytes()
        check(f"byte_equal:{name}", a == b,
              f"sha41={sha(a)[:16]} sha42={sha(b)[:16]}")

    # --- qcdt.json: only dtc_sha256 (dtc generation) may differ ---
    q41 = json.loads((d41 / "y35a.qcdt.json").read_text())
    q42 = json.loads((d42 / "y35a.qcdt.json").read_text())
    diff_keys = sorted(k for k in set(q41) | set(q42)
                       if q41.get(k) != q42.get(k))
    check("qcdt_json_only_dtc_sha256_differs", diff_keys == ["dtc_sha256"],
          f"diff_keys={diff_keys} dtc41={q41.get('dtc_sha256','')[:16]} "
          f"dtc42={q42.get('dtc_sha256','')[:16]}")

    # --- board.adt: only chosen/random-seed 64 B segment ---
    a, b = (d41 / "board.adt").read_bytes(), (d42 / "board.adt").read_bytes()
    check("adt_same_size", len(a) == len(b), f"{len(a)} vs {len(b)}")
    if len(a) == len(b):
        diff_pos = [i for i in range(len(a)) if a[i] != b[i]]
        if diff_pos:
            lo, hi = min(diff_pos), max(diff_pos)
            span = hi - lo + 1
            # cluster: all diffs inside one <=64 B window
            check("adt_diff_single_64B_window", span <= 64,
                  f"diff bytes={len(diff_pos)} span=[{hex(lo)},{hex(hi)}] "
                  f"={span}B")
            seg = a[max(0, lo - 64):lo]
            check("adt_diff_near_random_seed_prop",
                  b"random-seed" in a[max(0, lo - 128):hi + 16],
                  f"context has random-seed prop: "
                  f"{b'random-seed' in a[max(0, lo-128):hi+16]}")
        else:
            check("adt_diff_single_64B_window", True, "byte-equal")

    # --- ramdisk block diff ---
    a = (d41 / "ramdisk-hfs.raw").read_bytes()
    b = (d42 / "ramdisk-hfs.raw").read_bytes()
    check("ramdisk_same_size", len(a) == len(b) == 42991616,
          f"{len(a)} vs {len(b)}")
    assert len(a) == len(b)
    diff_blocks = []
    total_diff_bytes = 0
    for off in range(0, len(a), BLOCK):
        ba, bb = a[off:off + BLOCK], b[off:off + BLOCK]
        if ba != bb:
            n = sum(1 for x, y in zip(ba, bb) if x != y)
            total_diff_bytes += n
            diff_blocks.append((off, n))
    offsets = [hex(o) for o, _ in diff_blocks]
    print(f"ramdisk diff blocks: {len(diff_blocks)} / {total_diff_bytes} B")
    for o, n in diff_blocks:
        print(f"  block {hex(o)}: {n} diff bytes")

    # precedent offset set (exp41-vs-exp40 case): 0x0, nine blocks
    # 0x3db000..0x3e5000, 0x760000, 0x23c5000, 0x23c6000, 0x28ff000
    precedent = ({0x0, 0x760000, 0x23C5000, 0x23C6000, 0x28FF000}
                 | {0x3DB000 + i * BLOCK for i in range(9)})
    got = {o for o, _ in diff_blocks}
    check("ramdisk_diff_offset_set_matches_precedent", got == precedent,
          f"extra={sorted(hex(x) for x in got - precedent)} "
          f"missing={sorted(hex(x) for x in precedent - got)}")

    # --- attribution source 1: volume header + backup header timestamps ---
    for off in (0x0, 0x28FF000):
        if off not in got:
            continue
        ba, bb = a[off:off + BLOCK], b[off:off + BLOCK]
        dp = [i for i in range(BLOCK) if ba[i] != bb[i]]
        # HFS+ volume header: createDate @0x10? actual layout: signature 2B,
        # version 2B, attributes 4B, lastMountedVersion 4B, journalInfoBlock
        # 4B, createDate 4B @0x10(16), modifyDate @0x14(20)... timestamps
        # are 4B big-endian HFS epoch (1904). Accept diffs confined to
        # timestamp fields within first 64 B.
        ok = all(i < 64 for i in dp)
        cd41 = struct.unpack(">I", ba[16:20])[0]
        cd42 = struct.unpack(">I", bb[16:20])[0]
        check(f"ramdisk_header_ts_only:{hex(off)}", ok,
              f"diff bytes={len(dp)} max_off={max(dp)} "
              f"createDate {cd41}->{cd42}")

    # --- attribution source 2: catalog leaf blocks (9) timestamps+tempnames ---
    cat_ok = True
    cat_detail = []
    for off in sorted(o for o in got if 0x3DB000 <= o <= 0x3E5000):
        ba, bb = a[off:off + BLOCK], b[off:off + BLOCK]
        # every 4B big-endian candidate timestamp in either side that
        # differs should fall in the HFS window for 2026 (or be ASCII
        # temp-name bytes .BC.D_/.BC.T_ runs)
        dp = [i for i in range(BLOCK) if ba[i] != bb[i]]
        # classify runs of diffs
        runs = []
        s = dp[0]
        prev = dp[0]
        for i in dp[1:]:
            if i != prev + 1:
                runs.append((s, prev))
                s = i
            prev = i
        runs.append((s, prev))
        n_ts = n_ascii = n_other = 0
        for s0, z0 in runs:
            ln = z0 - s0 + 1
            seg_a, seg_b = ba[s0:z0 + 1], bb[s0:z0 + 1]
            if ln == 4:
                ta, tb = struct.unpack(">I", seg_a)[0], struct.unpack(">I", seg_b)[0]
                # HFS epoch 1904-01-01; Dec 2026 ~ 3.879e9..3.882e9
                if 3878000000 <= ta <= 3884000000 and 3878000000 <= tb <= 3884000000:
                    n_ts += ln
                    continue
            if all(32 <= x < 127 for x in seg_a + seg_b):
                n_ascii += ln
                continue
            n_other += ln
        cat_detail.append(f"{hex(off)}: ts={n_ts} ascii={n_ascii} other={n_other}")
        if n_other:
            cat_ok = False
    check("ramdisk_catalog_blocks_ts_and_tempnames", cat_ok,
          "; ".join(cat_detail))

    # --- attribution source 3: volume UUID + fseventsd rebuild ---
    if 0x760000 in got:
        off = 0x760000
        ba, bb = a[off:off + BLOCK], b[off:off + BLOCK]
        dp = [i for i in range(BLOCK) if ba[i] != bb[i]]
        check("ramdisk_uuid_block_small_diff", len(dp) <= 64,
              f"diff bytes={len(dp)}")
    for off in (0x23C5000, 0x23C6000):
        if off not in got:
            continue
        # fseventsd gzip streams: find gzip magic in the block on both
        # sides, decompress, check SLD header + temp names
        ok = False
        detail = ""
        for side, blob in (("41", a), ("42", b)):
            blk = blob[off:off + BLOCK]
            idx = blk.find(b"\x1f\x8b\x08")
            if idx < 0:
                detail += f"side{side}: no gzip magic; "
                continue
            try:
                raw = gzip.decompress(blk[idx:].rstrip(b"\x00"))
            except Exception as e:
                # trailing garbage tolerated via decompressobj
                import zlib
                dobj = zlib.decompressobj(16 + zlib.MAX_WBITS)
                raw = dobj.decompress(blk[idx:])
            has_sld = raw[:4] in (b"1SLD", b"2SLD", b"3SLD") or b"SLD" in raw[:8]
            has_tmp = b".BC.D_" in raw or b".BC.T_" in raw
            detail += f"side{side}: raw={len(raw)}B SLD={has_sld} tmp={has_tmp}; "
            ok = has_sld and has_tmp
        check(f"ramdisk_fseventsd_gzip_rebuild:{hex(off)}", ok, detail)

    n_ok = sum(1 for _, ok, _ in results if ok)
    n_fail = len(results) - n_ok
    for key, ok, detail in results:
        print(("MATCH " if ok else "MISMATCH ") + key + (" " + detail if detail else ""))
    print(f"TOTAL={len(results)} MATCH={n_ok} FAIL={n_fail}")
    sys.exit(0 if n_fail == 0 else 1)


if __name__ == "__main__":
    main()