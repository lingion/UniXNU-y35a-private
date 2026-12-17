#!/usr/bin/env python3
"""Decode the Y35ACON1 console ring from a pram dump (candidate.bin).

Layout (see osfmk/arm/y35a_con_ring.h in native-y35a-console-ring-v1.patch):
  +0x1000  u64 magic "Y35ACON1" (0x314E4F4341353359, little-endian)
  +0x1008  u32 write_pos    next payload index, mod 53232
  +0x100C  u32 total_bytes  bytes ever mirrored
  +0x1010  payload, 53232 bytes

The ring is located at offset 0x1000 of the 64 KiB pram region. When the dump
is larger than the region (or the region does not start at offset 0), the
magic is searched for at every 0x1000-aligned offset; --offset pins it.

Exit codes: 0 valid ring decoded, 2 ring absent (no magic), 3 header
inconsistent, 1 usage/IO error.
"""
import argparse
import json
import struct
import sys

MAGIC = 0x314E4F4341353359
MAGIC_BYTES = struct.pack('<Q', MAGIC)
HDR_SIZE = 0x10
PAYLOAD_SIZE = 0xE000 - 0x1010  # 53232
RING_OFFSET_IN_REGION = 0x1000

EXIT_OK, EXIT_IO, EXIT_ABSENT, EXIT_BAD = 0, 1, 2, 3


class RingError(Exception):
    def __init__(self, code, message):
        super().__init__(message)
        self.code = code


def find_ring(data, offset=None):
    if offset is not None:
        if data[offset:offset + 8] != MAGIC_BYTES:
            raise RingError(EXIT_ABSENT, f'Y35ACON1 magic not found at offset {offset:#x}')
        return offset
    if data[RING_OFFSET_IN_REGION:RING_OFFSET_IN_REGION + 8] == MAGIC_BYTES:
        return RING_OFFSET_IN_REGION
    for off in range(0, max(len(data) - HDR_SIZE, 0) + 1, 0x1000):
        if data[off:off + 8] == MAGIC_BYTES:
            return off
    raise RingError(EXIT_ABSENT, 'Y35ACON1 ring absent (no magic; boot without y35a_con_ring=1?)')


def decode(data, offset=None):
    """Return a dict with magic, write_pos, total_bytes, wrapped, text bytes."""
    off = find_ring(data, offset)
    if len(data) < off + HDR_SIZE + PAYLOAD_SIZE:
        raise RingError(EXIT_BAD, f'dump truncated: need {off + HDR_SIZE + PAYLOAD_SIZE:#x} bytes, have {len(data):#x}')
    magic, write_pos, total = struct.unpack_from('<QII', data, off)
    if write_pos >= PAYLOAD_SIZE:
        raise RingError(EXIT_BAD, f'write_pos {write_pos} out of range (payload {PAYLOAD_SIZE})')
    if write_pos != total % PAYLOAD_SIZE:
        raise RingError(EXIT_BAD, f'write_pos {write_pos} != total_bytes % {PAYLOAD_SIZE} ({total % PAYLOAD_SIZE})')
    payload = data[off + HDR_SIZE: off + HDR_SIZE + PAYLOAD_SIZE]
    wrapped = total > PAYLOAD_SIZE
    if wrapped:
        text = payload[write_pos:] + payload[:write_pos]
    else:
        text = payload[:total]
    return {
        'offset': off,
        'magic': magic,
        'write_pos': write_pos,
        'total_bytes': total,
        'wrapped': wrapped,
        'lost_bytes': max(total - PAYLOAD_SIZE, 0),
        'text': text,
    }


def main(argv=None):
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('candidate', help='pram dump (candidate.bin)')
    p.add_argument('--offset', type=lambda x: int(x, 0), default=None, help='ring header offset in the dump')
    p.add_argument('--json', action='store_true', help='print header as JSON, text as a string field')
    p.add_argument('--output', help='write reconstructed text bytes to this file')
    a = p.parse_args(argv)
    try:
        data = open(a.candidate, 'rb').read()
    except OSError as e:
        print(f'error: {e}', file=sys.stderr)
        return EXIT_IO
    try:
        r = decode(data, a.offset)
    except RingError as e:
        status = 'absent' if e.code == EXIT_ABSENT else 'invalid'
        if a.json:
            print(json.dumps({'status': status, 'message': str(e)}))
        else:
            print(f'status: {status}: {e}')
        return e.code
    if a.output:
        open(a.output, 'wb').write(r['text'])
    if a.json:
        out = {k: v for k, v in r.items() if k != 'text'}
        out['status'] = 'valid'
        out['magic'] = f"{r['magic']:#018x}"
        out['text'] = r['text'].decode('utf-8', 'replace')
        print(json.dumps(out, indent=2))
    else:
        print('status: valid')
        print(f"magic: {r['magic']:#018x} ({MAGIC_BYTES.decode()})")
        print(f"offset: {r['offset']:#x}")
        print(f"total_bytes: {r['total_bytes']}")
        print(f"write_pos: {r['write_pos']}")
        print(f"wrapped: {r['wrapped']} (lost_bytes={r['lost_bytes']})")
        print('----- text -----')
        sys.stdout.write(r['text'].decode('utf-8', 'replace'))
        if r['text'] and not r['text'].endswith(b'\n'):
            sys.stdout.write('\n')
    return EXIT_OK


if __name__ == '__main__':
    sys.exit(main())
