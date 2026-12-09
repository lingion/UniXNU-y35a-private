#!/usr/bin/env python3
"""Generate exp-30 PROBE-GATE evidence by running the unified decoder as a
subprocess on real exp-29 pages and synthetic fixtures.

Fixture prefix is the adjudicated exp-29 kernel prefix (b255bce64ed01fef);
this gate verifies decoder acceptance/rejection behavior only. The real
exp-30 candidate prefix comes from the CI build closure and is bound in
exp30-binding.json, not here.
"""
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

WORKTREE = Path("/Users/lingion_k/unixnu-ci-package-worktree")
DECODER = WORKTREE / "scripts/y35a/decode_y35a_page.py"
EXP29 = WORKTREE / "evidence/device-runs/Y35A-EXP-20261208-29/captures"
OUT = Path(sys.argv[1])
PREFIX_HEX = "b255bce64ed01fef"
PREFIX = bytes.fromhex(PREFIX_HEX)
ASM_SLOTS = (0x61, 0x62, 0x63, 0x64, 0x69, 0x6A, 0x6B)
PAGE_SIZE = 69632
MARKER_BASE = 0xF000
TICKS = 19_200_000


def make_page(prefix=PREFIX, slots=None):
    page = bytearray(PAGE_SIZE)
    page[0x0100:0x0108] = b"Y35ACIN2"
    page[0xF000:0xF008] = b"Y35ATL06"
    page[0x10000:0x10008] = b"Y35AXNU2"
    page[0x10008:0x10010] = prefix
    for slot, value in (slots or {}).items():
        struct.pack_into("<Q", page, MARKER_BASE + 8 * slot, value)
    return bytes(page)


def run(tmp, name, baseline, candidate, extra=()):
    cmd = [sys.executable, "-I", str(DECODER), str(baseline), str(candidate),
           "--expect-kernel-prefix", PREFIX_HEX, *extra]
    p = subprocess.run(cmd, capture_output=True, text=True)
    return p.returncode, (p.stdout + p.stderr).strip()


def main():
    lines = []
    with tempfile.TemporaryDirectory(prefix="exp30-probe-gate-") as td:
        tmp = Path(td)
        base = tmp / "base.bin"
        base.write_bytes(make_page(slots={0x86: 10}))
        full = {s: 1 for s in ASM_SLOTS}

        def w(name, data):
            p = tmp / name
            p.write_bytes(data)
            return p

        # POSITIVE: synthetic candidate with all seven exp-30 slots nonzero
        cand = w("cand_full.bin", make_page(slots=full))
        rc, out = run(tmp, "full", base, cand)
        assert rc == 0, out
        lines.append("POSITIVE synthetic-exp30-slots-complete: OK rc=0")

        # POSITIVE (classification): real exp-29 pages must decode as
        # INCONCLUSIVE-for-exp30 (rc=3) while reproducing adjudicated facts
        rc, out = run(tmp, "real29", EXP29 / "baseline-page.bin",
                      EXP29 / "candidate-page.bin")
        assert rc == 3 and "INCONCLUSIVE" in out, out
        assert "irq_storm=True" in out and "rtclock_intr=50014" in out, out
        lines.append("POSITIVE real-exp29-pages-classified: OK rc=3 "
                     "INCONCLUSIVE irq_storm=True rtclock_intr=50014 "
                     "(exp-29 pages predate exp-30 slots; expected)")

        # NEGATIVE: wrong candidate prefix
        cand = w("cand_wrongprefix.bin", make_page(prefix=b"\xaa" * 8, slots=full))
        rc, out = run(tmp, "wrongprefix", base, cand)
        assert rc != 0 and "prefix" in out, out
        lines.append(f"NEGATIVE wrong-prefix: REJECTED rc={rc} ({out.splitlines()[-1]})")

        # NEGATIVE: bad size
        cand = w("cand_badsize.bin", make_page(slots=full)[:4096])
        rc, out = run(tmp, "badsize", base, cand)
        assert rc != 0 and "size" in out, out
        lines.append(f"NEGATIVE bad-size: REJECTED rc={rc} ({out.splitlines()[-1]})")

        # NEGATIVE: corrupted 0x10000 magic
        data = bytearray(make_page(slots=full))
        data[0x10000:0x10008] = b"\x00" * 8
        cand = w("cand_badxnu.bin", bytes(data))
        rc, out = run(tmp, "badxnu", base, cand)
        assert rc != 0 and "magic" in out, out
        lines.append(f"NEGATIVE corrupted-0x10000: REJECTED rc={rc} ({out.splitlines()[-1]})")

        # NEGATIVE: reserved slot pollution -> exit 2
        cand = w("cand_reserved.bin", make_page(slots={**full, 0x83: 0xDEAD}))
        rc, out = run(tmp, "reserved", base, cand)
        assert rc == 2 and "RESERVED_SLOT_VIOLATION" in out, out
        lines.append("NEGATIVE reserved-slot-0x83-nonzero: REJECTED rc=2 "
                     "RESERVED_SLOT_VIOLATION")

        # NEGATIVE: exp-30 slots absent -> exit 3
        cand = w("cand_noslots.bin", make_page(slots={0x86: 10}))
        rc, out = run(tmp, "noslots", base, cand)
        assert rc == 3 and "INCONCLUSIVE" in out, out
        lines.append("NEGATIVE exp30-slots-absent: REJECTED rc=3 INCONCLUSIVE")

        # NEGATIVE: exp-30 slots present but all zero -> exit 3
        cand = w("cand_zeroslots.bin", make_page(slots={s: 0 for s in ASM_SLOTS}))
        rc, out = run(tmp, "zeroslots", base, cand)
        assert rc == 3 and "INCONCLUSIVE" in out, out
        lines.append("NEGATIVE exp30-slots-all-zero: REJECTED rc=3 INCONCLUSIVE")

        # storm boundary: 5000 Hz not a storm, 5001 Hz storm
        for count, expect in ((5000, "irq_storm=False"), (5001, "irq_storm=True")):
            cand = w(f"cand_rate{count}.bin", make_page(slots={
                **full, 0x86: count, 0x88: TICKS, 0x8E: 2 * TICKS}))
            rc, out = run(tmp, f"rate{count}", base, cand)
            assert rc == 0 and expect in out, out
            lines.append(f"BOUNDARY rate-{count}: OK rc=0 {expect}")

    OUT.parent.mkdir(parents=True, exist_ok=True)
    OUT.write_text("\n".join(lines) + "\n")
    print("\n".join(lines))


if __name__ == "__main__":
    main()