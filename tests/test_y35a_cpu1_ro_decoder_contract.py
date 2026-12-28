"""Closed-set decoder contract for v97+ kernels with native-y35a-cpu1-ro-probe-v1.patch.

Keeps M7_INSTRUMENTATION_SLOTS (193 slots) and all earlier M7 prefixes strictly
unchanged while allowing the 11 read-only CPU1 probe slots (0xDB..0xDD, 0xF8..0xFF)
under their own prefix contract (all zero when off, magic-validated when on).
"""
import pathlib
import struct
import subprocess
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[1]
DECODER = ROOT / "scripts" / "y35a" / "decode_y35a_page.py"
sys.path.insert(0, str(ROOT / "scripts" / "y35a"))
import decode_y35a_page as dec  # noqa: E402

V97_PREFIX = "89529d03df513ed5"
V114_PREFIX = "0ac4012afa62b8a5"
OLD_M7_PREFIX = "60fb86e35bf0f1de"


def make_page(slots: dict, prefix: str = V97_PREFIX) -> bytes:
    buf = bytearray(dec.PAGE_SIZE)
    buf[0x100:0x108] = b"Y35ACIN2"
    buf[0xF000:0xF008] = b"Y35ATL06"
    buf[0x10000:0x10008] = b"Y35AXNU2"
    buf[0x10008:0x10010] = bytes.fromhex(prefix)
    for s, v in slots.items():
        struct.pack_into("<Q", buf, dec.MARKER_BASE + 8 * s, int(v))
    return bytes(buf)


def base_slots() -> dict[int, int]:
    return {s: 0x10 + s for s in dec.M7_INSTRUMENTATION_SLOTS}


def run_cli(raw: bytes, prefix: str = V97_PREFIX) -> tuple[int, str]:
    with tempfile.NamedTemporaryFile(suffix=".bin", delete=False) as fh:
        fh.write(raw)
        tmp = pathlib.Path(fh.name)
    try:
        proc = subprocess.run(
            [sys.executable, "-I", str(DECODER), str(tmp), str(tmp),
             "--expect-kernel-prefix", prefix],
            capture_output=True, text=True)
        return proc.returncode, proc.stdout + proc.stderr
    finally:
        tmp.unlink()


def test_exports_and_disjointness():
    assert V97_PREFIX in dec.M7_CPU1_RO_PROBE_PREFIXES
    assert V97_PREFIX not in dec.M7_KERNEL_PREFIXES
    assert len(dec.CPU1_RO_PROBE_NEW_SLOTS) == 11
    assert set(dec.CPU1_RO_PROBE_NEW_SLOTS).isdisjoint(dec.M7_INSTRUMENTATION_SLOTS)
    assert len(dec.M7_CPU1_RO_PROBE_SLOTS) == 204
    assert dec.PAGE_CONTRACTS[V97_PREFIX] == (dec.M7_CPU1_RO_PROBE_SLOTS, (0xC0,))


def test_probe_off_passes_and_rejects_stray_slot():
    rc, log = run_cli(make_page(base_slots()))
    assert rc == 0, log
    assert "CPU1RO: probe=off" in log
    assert "status: M7-REACHED-USERSPACE" in log

    stray = base_slots()
    stray[0xDC] = 0x80000000
    rc, log = run_cli(make_page(stray))
    assert rc == 3, log
    assert "CPU1RO-off:" in log


def test_sgi_send_count_is_optional_only_on_smp_pages():
    # m7-v114-2c-1209-touch: two ArmCpu starts and CPU1's own beacon.
    smp = {**base_slots(), 0x96: 2, 0xE5: 0x435095000000C104, 0x63: 404603}
    for slots in (smp, {**smp, 0x63: 0}):
        rc, log = run_cli(make_page(slots, V114_PREFIX), V114_PREFIX)
        assert rc == 0, log
        assert "status: M7-REACHED-USERSPACE" in log

    for slot, value, unexpected in (
        (0x96, 1, "0x63"),
        (0xE5, 0, "0x63"),
        (0xE5, 0x435095000000C100, "0x63"),
        (0x61, 1, "0x61"),
    ):
        rc, log = run_cli(make_page({**smp, slot: value}, V114_PREFIX), V114_PREFIX)
        assert rc == 3, log
        assert f"outside the declared set: {unexpected}\n" in log

    for prefix in (V97_PREFIX, OLD_M7_PREFIX):
        rc, log = run_cli(make_page({**base_slots(), 0x63: 1}, prefix), prefix)
        assert rc == 3, log
        assert "outside the declared set: 0x63" in log


def test_probe_on_valid_and_invalid_cases():
    slots = base_slots()
    slots[0xDB] = 0x435095000000800F
    slots[0xDC] = 0x80000000
    slots[0xDD] = 0x410FD030
    slots[0xF8] = 0xA0B00000
    slots[0xFC] = 0x11223344
    rc, log = run_cli(make_page(slots))
    assert rc == 0, log
    assert "CPU1RO: stage=0x435095000000800f" in log
    assert "acc0=0x11223344" in log
    assert "status: M7-REACHED-USERSPACE" in log

    bad_magic = dict(slots)
    bad_magic[0xDB] = 0x1234
    rc, log = run_cli(make_page(bad_magic))
    assert rc == 3, log
    assert "CPU1RO-magic:" in log

    missing = dict(slots)
    missing[0xF8] = 0
    rc, log = run_cli(make_page(missing))
    assert rc == 3, log
    assert "CPU1RO-missing:" in log

    extra = dict(slots)
    extra[0x18] = 0x99
    rc, log = run_cli(make_page(extra))
    assert rc == 3, log
    assert "M7-closure:" in log


def test_old_m7_prefix_stays_closed_against_cpu1ro_slots():
    slots = base_slots()
    slots[0xDB] = 0x4350950000010000
    slots[0xDC] = 0x80000000
    slots[0xDD] = 0x410FD030
    slots[0xF8] = 0xA0B00000
    rc, log = run_cli(make_page(slots, prefix=OLD_M7_PREFIX), prefix=OLD_M7_PREFIX)
    assert rc == 3, log
    assert "M7-closure:" in log
    assert "0xDB" in log
