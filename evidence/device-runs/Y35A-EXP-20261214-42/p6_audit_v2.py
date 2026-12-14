#!/usr/bin/env python3
"""P6 block-level audit v2: exp42 package vs exp41 package (offline, read-only).

v1 (p6_audit.py) first run produced 6 MISMATCH; every one was root-caused
by fresh byte-level reads (p6-triage-output trail in this directory):
  1. root-tree.tar is NOT frozen byte-equal across generations: diffs are
     (a) tar mtime on all 114 members, (b) CLOSURE.json origin paths embed
     the runner temp dir name, (c) rootfs.cpio.gz member devminor field
     (110 single-byte diffs, host device numbering). Member payloads and
     all other newc fields byte-equal.
  2. Volume header lives at block offset 0x400 (HX), not 0x0; v1 read
     createDate at block start and got 0->0.
  3. Catalog diff runs of 3 bytes are 4-byte timestamps whose equal byte
     splits the run; v1 only accepted exact-4B runs. Timestamps come in
     two clocks: HFS 1904 epoch and unix 1970 epoch. UTF-16 hex record
     names differ per generation (fseventsd ids), plus one B-tree node
     counter u32.
  4. Offset set is NOT invariant across generations (record sizes shift
     leaf occupancy): exp41-vs-exp40 had 0x3dd000; exp42-vs-exp41 has
     0x3e4000/0x3e5000 instead. Check the family, not the exact set.
  5. fseventsd sl-compat chunk (0x23c6000) is a 58B 1SLD stream naming
     .fseventsd/sl-compat with no .BC.D_/.BC.T_ temp names; v1 required
     temp names in every chunk.

Usage: python3 -I p6_audit_v2.py <exp41-unpacked-dir> <exp42-unpacked-dir>
Exit 0 only when every diff byte is attributed to a registered source.
"""
import gzip
import hashlib
import json
import pathlib
import re
import struct
import sys
import tarfile
import zlib

BLOCK = 4096
results = []


def check(key, ok, detail=""):
    results.append((key, bool(ok), detail))


def sha(b):
    return hashlib.sha256(b).hexdigest()


def runs(dp):
    out = []
    s = prev = dp[0]
    for i in dp[1:]:
        if i != prev + 1:
            out.append((s, prev))
            s = i
        prev = i
    out.append((s, prev))
    return out


def is_hfs_ts(t):
    return 3878000000 <= t <= 3884000000


def is_unix_ts(t):
    return 1796000000 <= t <= 1798500000


def classify_ts(ba, bb, s0, ln):
    """Return 'hfs'/'unix' if the diff run is part of a 4B timestamp."""
    if ln == 4:
        starts = [s0]
    elif ln == 3:
        starts = [s0 - 1, s0]
    else:
        return None
    for st in starts:
        if st < 0 or st + 4 > len(ba):
            continue
        ta = struct.unpack(">I", ba[st:st + 4])[0]
        tb = struct.unpack(">I", bb[st:st + 4])[0]
        if is_hfs_ts(ta) and is_hfs_ts(tb):
            return "hfs"
        if is_unix_ts(ta) and is_unix_ts(tb):
            return "unix"
    return None


def parse_newc(buf):
    out = []
    i = 0
    while True:
        assert buf[i:i + 6] == b"070701", f"bad newc magic at {i}"
        f = [int(buf[i + 6 + k * 8:i + 6 + (k + 1) * 8], 16) for k in range(13)]
        ns = f[11]
        name = buf[i + 110:i + 110 + ns - 1].decode()
        ds = (i + 110 + ns + 3) & ~3
        data = buf[ds:ds + f[6]]
        out.append((name, f, data, i))
        if name == "TRAILER!!!":
            break
        i = (ds + f[6] + 3) & ~3
    return out


def main():
    d41, d42 = pathlib.Path(sys.argv[1]), pathlib.Path(sys.argv[2])

    # --- truly frozen files (byte-equal across generations) ---
    for name in ("y35a.qcdt", "firmware-inputs.json",
                 "package-toolchain-manifest.json", "boot-args.bin"):
        a, b = (d41 / name).read_bytes(), (d42 / name).read_bytes()
        check(f"byte_equal:{name}", a == b,
              f"sha41={sha(a)[:16]} sha42={sha(b)[:16]}")

    # --- qcdt.json: only dtc_sha256 (dtc generation) may differ ---
    q41 = json.loads((d41 / "y35a.qcdt.json").read_text())
    q42 = json.loads((d42 / "y35a.qcdt.json").read_text())
    diff_keys = sorted(k for k in set(q41) | set(q42)
                       if q41.get(k) != q42.get(k))
    check("qcdt_json_only_dtc_sha256_differs", diff_keys == ["dtc_sha256"],
          f"diff_keys={diff_keys}")

    # --- board.adt: only chosen/random-seed 64 B segment ---
    a, b = (d41 / "board.adt").read_bytes(), (d42 / "board.adt").read_bytes()
    check("adt_same_size", len(a) == len(b), f"{len(a)} vs {len(b)}")
    dp = [i for i in range(len(a)) if a[i] != b[i]]
    if dp:
        lo, hi = dp[0], dp[-1]
        check("adt_diff_single_64B_window", hi - lo + 1 <= 64,
              f"diff bytes={len(dp)} span=[{hex(lo)},{hex(hi)}]")
        check("adt_diff_near_random_seed_prop",
              b"random-seed" in a[max(0, lo - 128):hi + 16])

    # --- root-tree.tar: payload closure, metadata-only diffs ---
    t41 = tarfile.open(d41 / "root-tree.tar")
    t42 = tarfile.open(d42 / "root-tree.tar")
    m41 = {m.name: m for m in t41.getmembers()}
    m42 = {m.name: m for m in t42.getmembers()}
    check("tar_member_set_equal", set(m41) == set(m42),
          f"{len(m41)} vs {len(m42)} members")
    content_diff = []
    for n in sorted(set(m41) & set(m42)):
        x, y = m41[n], m42[n]
        if x.isfile():
            ha = sha(t41.extractfile(x).read())
            hb = sha(t42.extractfile(y).read())
            if ha != hb:
                content_diff.append(n)
    check("tar_content_diff_only_closure_and_cpio",
          sorted(content_diff) == ["ios12-root/CLOSURE.json",
                                   "ios12-root/rootfs.cpio.gz"],
          f"content_diff={sorted(content_diff)}")
    meta_bad = [n for n in set(m41) & set(m42)
                if (m41[n].mode, m41[n].uid, m41[n].gid, m41[n].uname,
                    m41[n].gname, m41[n].type)
                != (m42[n].mode, m42[n].uid, m42[n].gid, m42[n].uname,
                    m42[n].gname, m42[n].type)]
    check("tar_meta_diff_mtime_only", meta_bad == [], f"meta_bad={meta_bad}")
    # CLOSURE.json: equal after runner-tempdir normalization
    ca = t41.extractfile("ios12-root/CLOSURE.json").read().decode()
    cb = t42.extractfile("ios12-root/CLOSURE.json").read().decode()
    na = re.sub(r"y35a-package-[a-z0-9]{8}", "y35a-package-T", ca)
    nb = re.sub(r"y35a-package-[a-z0-9]{8}", "y35a-package-T", cb)
    check("closure_json_equal_modulo_runner_tempdir", na == nb)
    # rootfs.cpio: every member payload + all fields except devminor equal;
    # every raw diff byte inside a devminor field
    ra = gzip.decompress(t41.extractfile("ios12-root/rootfs.cpio.gz").read())
    rb = gzip.decompress(t42.extractfile("ios12-root/rootfs.cpio.gz").read())
    fa, fb = parse_newc(ra), parse_newc(rb)
    check("cpio_member_set_equal",
          [x[0] for x in fa] == [y[0] for y in fb],
          f"{len(fa)} vs {len(fb)} members")
    field_bad = []
    payload_bad = []
    for x, y in zip(fa, fb):
        for k in range(13):
            if k != 8 and x[1][k] != y[1][k]:
                field_bad.append((x[0], k))
        if sha(x[2]) != sha(y[2]):
            payload_bad.append(x[0])
    check("cpio_fields_equal_except_devminor", field_bad == [],
          f"field_bad={field_bad}")
    check("cpio_payloads_all_byte_equal", payload_bad == [],
          f"payload_bad={payload_bad}")
    devminor_ranges = [(h + 6 + 8 * 8, h + 6 + 9 * 8) for _, _, _, h in fa]
    cdp = [i for i in range(min(len(ra), len(rb))) if ra[i] != rb[i]]
    outside = [i for i in cdp
               if not any(lo <= i < hi for lo, hi in devminor_ranges)]
    check("cpio_raw_diffs_all_in_devminor",
          len(ra) == len(rb) and outside == [],
          f"diffs={len(cdp)} outside={len(outside)}")

    # --- ramdisk block diff ---
    a = (d41 / "ramdisk-hfs.raw").read_bytes()
    b = (d42 / "ramdisk-hfs.raw").read_bytes()
    check("ramdisk_same_size", len(a) == len(b) == 42991616,
          f"{len(a)} vs {len(b)}")
    diff_blocks = []
    total = 0
    for off in range(0, len(a), BLOCK):
        ba, bb = a[off:off + BLOCK], b[off:off + BLOCK]
        if ba != bb:
            n = sum(1 for x, y in zip(ba, bb) if x != y)
            total += n
            diff_blocks.append(off)
    got = set(diff_blocks)
    print(f"ramdisk diff blocks: {len(diff_blocks)} / {total} B")
    for o in diff_blocks:
        print(f"  block {hex(o)}")
    # family check: VH pair + catalog leaf range + UUID + fseventsd pair;
    # exact catalog offsets are NOT invariant (record sizes shift leaves)
    cat = {o for o in got if 0x3DB000 <= o <= 0x3E5000}
    expected_family = {0x0, 0x760000, 0x23C5000, 0x23C6000, 0x28FF000} | cat
    check("ramdisk_diff_family", got == expected_family and len(cat) >= 9,
          f"unexpected={sorted(hex(x) for x in got - expected_family)} "
          f"catalog_blocks={len(cat)}")

    # --- source 1: volume headers (HX), timestamps+finderInfo ---
    # primary VH at block 0x0 + 0x400; backup VH at 0x28ffc00 (measured:
    # last-1024B placement, block 0x28ff000 + 0xc00)
    for blk, vh_off in ((0x0, 0x400), (0x28FF000, 0xC00)):
        base = blk + vh_off
        ha, hb = a[base:base + 512], b[base:base + 512]
        check(f"vh_signature:{hex(blk)}", ha[:2] == hb[:2] == b"HX")
        dp = [i for i in range(512) if ha[i] != hb[i]]
        ts_fields = set(range(16, 32))          # create/modify/backup/checked
        finder_uuid = set(range(0x68, 0x70))    # finderInfo[1] 8B volume id
        ok = all(i in ts_fields | finder_uuid for i in dp)
        cd = (struct.unpack(">I", ha[16:20])[0],
              struct.unpack(">I", hb[16:20])[0])
        check(f"vh_ts_and_volumeid_only:{hex(blk)}", ok,
              f"diff={len(dp)} createDate {cd[0]}->{cd[1]} "
              f"finderInfo1 {ha[0x68:0x70].hex()}->{hb[0x68:0x70].hex()}")
        check(f"vh_createdate_hfs_window:{hex(blk)}",
              is_hfs_ts(cd[0]) and is_hfs_ts(cd[1]) and cd[1] > cd[0])

    # --- source 2: catalog leaf blocks, every diff byte attributed ---
    cat_ok = True
    for off in sorted(cat):
        ba, bb = a[off:off + BLOCK], b[off:off + BLOCK]
        dp = [i for i in range(BLOCK) if ba[i] != bb[i]]
        n_ts = n_ascii = n_ctr = n_other = 0
        for s0, z0 in runs(dp):
            ln = z0 - s0 + 1
            seg_a, seg_b = ba[s0:z0 + 1], bb[s0:z0 + 1]
            kind = classify_ts(ba, bb, s0, ln)
            if kind:
                n_ts += ln
                continue
            if ln == 1:
                # single-byte diff inside an aligned small u32 counter
                hit = False
                for st in range(s0 - 3, s0 + 1):
                    if st < 0 or st % 2 or st + 4 > BLOCK:
                        continue
                    ta = struct.unpack(">I", ba[st:st + 4])[0]
                    tb = struct.unpack(">I", bb[st:st + 4])[0]
                    if 0 < ta < 10000000 and 0 < tb < 10000000 and ta != tb:
                        hit = True
                        break
                if hit:
                    n_ctr += ln
                    continue
            # UTF-16 name runs: ascii bytes interleaved with NUL; accept
            # if every nonzero byte is printable ascii (hex record names)
            nz = [c for c in seg_a + seg_b if c != 0]
            if nz and all(32 <= c < 127 for c in nz) and \
                    (b"\x00" in seg_a or b"\x00" in seg_b):
                n_ascii += ln
                continue
            if all(32 <= c < 127 for c in seg_a + seg_b):
                n_ascii += ln
                continue
            n_other += ln
        print(f"catalog {hex(off)}: ts={n_ts} name={n_ascii} "
              f"counter={n_ctr} other={n_other}")
        if n_other:
            cat_ok = False
    check("ramdisk_catalog_fully_attributed", cat_ok)

    # --- source 3a: volume UUID journal-info block ---
    off = 0x760000
    ba, bb = a[off:off + BLOCK], b[off:off + BLOCK]
    ua = re.match(rb"[0-9A-F-]{36}", ba)
    ub = re.match(rb"[0-9A-F-]{36}", bb)
    dp = [i for i in range(BLOCK) if ba[i] != bb[i]]
    check("ramdisk_uuid_block_uuid_text_diff",
          ua is not None and ub is not None and ua[0] != ub[0]
          and all(i <= 64 for i in dp),
          f"{ua[0].decode() if ua else None} -> "
          f"{ub[0].decode() if ub else None}, diff={len(dp)}")

    # --- source 3b: fseventsd gzip chunks ---
    for off, want_tmp in ((0x23C5000, True), (0x23C6000, False)):
        ok = True
        detail = ""
        for side, blob in (("41", a), ("42", b)):
            blk = blob[off:off + BLOCK]
            idx = blk.find(b"\x1f\x8b\x08")
            if idx < 0:
                ok = False
                detail += f"side{side}: no gzip magic; "
                continue
            dobj = zlib.decompressobj(16 + zlib.MAX_WBITS)
            raw = dobj.decompress(blk[idx:])
            has_sld = b"SLD" in raw[:8]
            has_tmp = b".BC.D_" in raw or b".BC.T_" in raw
            has_compat = b".fseventsd/sl-compat" in raw
            good = has_sld and (has_tmp if want_tmp else has_compat)
            ok = ok and good
            detail += (f"side{side}: raw={len(raw)}B SLD={has_sld} "
                       f"tmp={has_tmp} compat={has_compat}; ")
        check(f"ramdisk_fseventsd_chunk:{hex(off)}", ok, detail)

    n_ok = sum(1 for _, ok, _ in results if ok)
    n_fail = len(results) - n_ok
    for key, ok, detail in results:
        print(("MATCH " if ok else "MISMATCH ") + key
              + (" " + detail if detail else ""))
    print(f"TOTAL={len(results)} MATCH={n_ok} FAIL={n_fail}")
    sys.exit(0 if n_fail == 0 else 1)


if __name__ == "__main__":
    main()