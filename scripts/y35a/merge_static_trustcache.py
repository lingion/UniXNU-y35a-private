#!/usr/bin/env python3
"""Merge iOS 12 v1 TrustCaches (raw or IM4P 'trst') into one sorted, deduplicated static cache.

Outputs:
  --out-module      raw trust_cache_module1 (r158_trustcache_harness.parse_v1 compatible)
  --out-serialized  serialized_trust_caches{num_caches=1, offsets[1]} + module
                    (osfmk/arm64/y35a_trustcache.c trust_cache_init compatible)
Inputs are only read. Conflicting metadata for one cdhash is a hard error.
"""
from __future__ import annotations

import argparse, hashlib, json, struct, sys, uuid
from pathlib import Path

HEADER = 24
ENTRY = 22
CDHASH = 20


def _der_len(b: bytes, i: int) -> tuple[int, int]:
    first = b[i]; i += 1
    if first < 0x80:
        return first, i
    n = first & 0x7F
    if n == 0 or n > 4:
        raise ValueError("unsupported DER length")
    return int.from_bytes(b[i:i + n], "big"), i + n


def _der_item(b: bytes, i: int) -> tuple[int, bytes, int]:
    tag = b[i]
    ln, j = _der_len(b, i + 1)
    if j + ln > len(b):
        raise ValueError("DER item overruns buffer")
    return tag, b[j:j + ln], j + ln


def unwrap(data: bytes) -> tuple[bytes, str]:
    """Return (v1 payload, container) where container is 'raw' or 'im4p'."""
    if data[:4] == b"\x01\x00\x00\x00":
        return data, "raw"
    if data[:1] != b"\x30":
        raise ValueError("neither raw v1 TrustCache nor DER IM4P")
    tag, seq, _ = _der_item(data, 0)
    i = 0
    fields = []
    while i < len(seq) and len(fields) < 4:
        t, v, i = _der_item(seq, i)
        fields.append((t, v))
    if len(fields) < 4 or fields[0] != (0x16, b"IM4P"):
        raise ValueError("not an IM4P")
    if fields[1][1] != b"trst":
        raise ValueError(f"IM4P type {fields[1][1]!r} is not trst")
    if fields[3][0] != 0x04:
        raise ValueError("IM4P payload is not an OCTET STRING")
    return fields[3][1], "im4p"


def parse_v1(data: bytes, label: str) -> tuple[bytes, list[tuple[bytes, int, int]], dict]:
    if len(data) < HEADER:
        raise ValueError(f"{label}: shorter than v1 header")
    ver, u, n = struct.unpack_from("<I16sI", data)
    if ver != 1:
        raise ValueError(f"{label}: unsupported version {ver}")
    if len(data) != HEADER + n * ENTRY:
        raise ValueError(f"{label}: size {len(data)} != {HEADER + n * ENTRY}")
    ents = [struct.unpack_from("<20sBB", data, HEADER + k * ENTRY) for k in range(n)]
    strictly = all(ents[k - 1][0] < ents[k][0] for k in range(1, n))
    sorted_ = all(ents[k - 1][0] <= ents[k][0] for k in range(1, n))
    return u, ents, {"entries": n, "sorted": sorted_, "strictly_increasing": strictly,
                     "unique": len({e[0] for e in ents})}


def merge(blobs: list[tuple[str, bytes]]) -> tuple[bytes, dict]:
    table: dict[bytes, tuple[int, int]] = {}
    inputs = []
    uuids = set()
    total = 0
    for label, raw in blobs:
        payload, container = unwrap(raw)
        u, ents, st = parse_v1(payload, label)
        uuids.add(u)
        total += len(ents)
        for cd, ht, fl in ents:
            if cd in table and table[cd] != (ht, fl):
                raise ValueError(f"{label}: conflicting metadata for cdhash {cd.hex()}")
            table[cd] = (ht, fl)
        inputs.append({"label": label, "container": container, "uuid": u.hex(),
                       "sha256": hashlib.sha256(raw).hexdigest(),
                       "payload_sha256": hashlib.sha256(payload).hexdigest(), **st})
    seed = ":".join(i["payload_sha256"] for i in inputs)
    mu = uuid.uuid5(uuid.NAMESPACE_OID, f"y35a-ios12-static-v1:{seed}").bytes
    if mu in uuids:
        raise ValueError("derived UUID collides with an input")
    out = bytearray(struct.pack("<I16sI", 1, mu, len(table)))
    for cd in sorted(table):
        out += struct.pack("<20sBB", cd, *table[cd])
    out = bytes(out)
    _, _, st = parse_v1(out, "merged")
    assert st["strictly_increasing"]
    return out, {"inputs": inputs, "merged_entries": len(table), "input_entries": total,
                 "duplicates_removed": total - len(table), "uuid": mu.hex(),
                 "module_sha256": hashlib.sha256(out).hexdigest(), "module_bytes": len(out)}


def serialize(modules: list[bytes]) -> bytes:
    """serialized_trust_caches: u32 num_caches, u32 offsets[n], modules."""
    off = 4 + 4 * len(modules)
    offs, body = [], bytearray()
    for m in modules:
        offs.append(off + len(body)); body += m
    return struct.pack(f"<I{len(modules)}I", len(modules), *offs) + bytes(body)


def validate_serialized(blob: bytes) -> int:
    """Mirror of y35a_trustcache.c trust_cache_init; returns reject reason (0 = accepted)."""
    if len(blob) < 4:
        return 1
    n = struct.unpack_from("<I", blob)[0]
    if n > 16 or n * 4 > len(blob) - 4:
        return 2
    for i in range(n):
        off = struct.unpack_from("<I", blob, 4 + 4 * i)[0]
        if off > len(blob) or len(blob) - off < HEADER:
            return 0x100 + i
        ver, _, cnt = struct.unpack_from("<I16sI", blob, off)
        if ver != 1 or cnt * ENTRY > len(blob) - off - HEADER:
            return 0x100 + i
        prev = None
        for k in range(cnt):
            cd = blob[off + HEADER + k * ENTRY: off + HEADER + k * ENTRY + CDHASH]
            if prev is not None and prev >= cd:
                return 0x100 + i
            prev = cd
    return 0


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("inputs", nargs="+", type=Path)
    ap.add_argument("--out-module", type=Path)
    ap.add_argument("--out-serialized", type=Path)
    ap.add_argument("--report", type=Path)
    a = ap.parse_args(argv)
    for p in (a.out_module, a.out_serialized, a.report):
        if p and p.exists():
            raise SystemExit(f"refuse: output exists: {p}")
    module, rep = merge([(p.name, p.read_bytes()) for p in a.inputs])
    ser = serialize([module])
    rep["serialized_bytes"] = len(ser)
    rep["serialized_sha256"] = hashlib.sha256(ser).hexdigest()
    rep["serialized_reject_reason"] = validate_serialized(ser)
    if rep["serialized_reject_reason"]:
        raise SystemExit(f"serialized blob rejected: {rep['serialized_reject_reason']:#x}")
    if a.out_module:
        a.out_module.write_bytes(module)
    if a.out_serialized:
        a.out_serialized.write_bytes(ser)
    text = json.dumps(rep, indent=1, sort_keys=True)
    if a.report:
        a.report.write_text(text + "\n")
    print(text)
    return 0


if __name__ == "__main__":
    sys.exit(main())
