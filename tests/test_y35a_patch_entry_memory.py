"""Contract for scripts/y35a/patch_entry_memory.py.

The script moves four 64-bit window fields inside a built entry.bin and leaves
the kernel untouched. The failure this row guards is a half-applied window: if
boot_args says 1.5 GiB but the device tree still says 1 GiB, arm_vm_init and
the ADT disagree and the bring-up fails somewhere far from the real cause.

Measured on the device 2026-12-22 (m7-v47-runs/m7-v50-mem15-live1 and
m7-v47-runs/m7-v51-mem15-trace-live1): the 1 GiB window left about 102 MiB
available, memorystatus killed mediaserverd for vm-pageshortage, and
SpringBoard's main thread blocked forever inside
+[AVSystemController sharedAVSystemController] waiting on that dead service.
With the 0x5fe00000 window the same kernel reached a healthy
FBSystemAppMain -> UIApplicationMain -> CFRunLoopRun main thread and killed
nothing.
"""
import struct
import subprocess
import sys
import pathlib

import pytest

ROOT = pathlib.Path(__file__).resolve().parents[1]
SCRIPT = ROOT / "scripts" / "y35a" / "patch_entry_memory.py"
sys.path.insert(0, str(ROOT / "scripts" / "y35a"))
import patch_entry_memory as pem  # noqa: E402

OLD = 0x40000000
NEW = 0x5FE00000


def build_entry(window=OLD, cmdline=b"-v serial=3 cpus=1"):
    """A minimal entry.bin with the same field layout the real shim has."""
    blob = bytearray(0x2000)
    blob[0:0x20] = b"\x00" * 0x20
    blob[pem.CMD_LINE_OFFSET:pem.CMD_LINE_OFFSET + len(cmdline)] = cmdline
    adt = 0x600
    blob[adt:adt + len(pem.ADT_HEAD)] = pem.ADT_HEAD
    base = pem.CMD_LINE_OFFSET - pem.CMD_LINE_OFFSET  # boot_args struct base is 0 here
    struct.pack_into("<Q", blob, base + 0x18, window)
    struct.pack_into("<Q", blob, base + 0x178, window)
    struct.pack_into("<Q", blob, adt + 0x288, window)
    struct.pack_into("<Q", blob, adt + 0x2b4, window)
    return bytes(blob)


def test_locate_finds_struct_and_tree():
    base, adt = pem.locate(build_entry())
    assert base == 0
    assert adt == 0x600


def test_widen_moves_all_four_fields():
    out = pem.widen(build_entry())
    boot, tree = pem.read_window(out)
    assert boot == [NEW, NEW]
    assert tree == [NEW, NEW]


def test_widen_preserves_every_other_byte():
    src = build_entry()
    out = pem.widen(src)
    assert len(out) == len(src)
    touched = {0x18, 0x19, 0x1A, 0x1B, 0x1C, 0x1D, 0x1E, 0x1F,
               0x178, 0x179, 0x17A, 0x17B, 0x17C, 0x17D, 0x17E, 0x17F}
    touched |= {0x600 + 0x288 + i for i in range(8)}
    touched |= {0x600 + 0x2b4 + i for i in range(8)}
    for i, (a, b) in enumerate(zip(src, out)):
        if i in touched:
            continue
        assert a == b, "byte %#x changed" % i


def test_widen_is_idempotent_on_its_own_output():
    once = pem.widen(build_entry())
    twice = pem.widen(once, expected=NEW)
    assert once == twice


@pytest.mark.parametrize("window", [0x5FE00000, 0x5FC00000, 0x10000000])
def test_windows_inside_the_measured_bank_are_accepted(window):
    out = pem.widen(build_entry(), window=window)
    boot, tree = pem.read_window(out)
    assert set(boot + tree) == {window}


@pytest.mark.parametrize("window,reason", [
    (0x60000000, "past the measured bank end"),
    (0x5FE00001, "not 2 MiB aligned"),
    (0x8000000, "below the shim minimum"),
])
def test_refused_windows_never_produce_output(window, reason):
    with pytest.raises(ValueError):
        pem.widen(build_entry(), window=window)


def test_wrong_input_window_is_refused_not_guessed():
    """A layout drift must be a hard failure, not a silent double-apply."""
    with pytest.raises(ValueError, match="expected"):
        pem.widen(build_entry(window=NEW))


def test_missing_tree_is_refused():
    blob = bytearray(build_entry())
    blob[0x600:0x600 + len(pem.ADT_HEAD)] = b"\x00" * len(pem.ADT_HEAD)
    with pytest.raises(ValueError, match="device tree"):
        pem.widen(bytes(blob))


def test_missing_cmdline_is_refused():
    with pytest.raises(ValueError, match="command line"):
        pem.widen(bytes(0x2000))


def test_cli_round_trip(tmp_path):
    src = tmp_path / "entry.bin"
    dst = tmp_path / "entry-wide.bin"
    src.write_bytes(build_entry())
    r = subprocess.run([sys.executable, str(SCRIPT), str(src), str(dst)],
                       capture_output=True, text=True)
    assert r.returncode == 0, r.stderr
    boot, tree = pem.read_window(dst.read_bytes())
    assert set(boot + tree) == {NEW}
    assert "0xa0004000..0xffe04000" in r.stdout


def test_cli_refusal_exits_nonzero_and_writes_nothing(tmp_path):
    src = tmp_path / "entry.bin"
    dst = tmp_path / "entry-wide.bin"
    src.write_bytes(build_entry())
    r = subprocess.run([sys.executable, str(SCRIPT), str(src), str(dst),
                        "--window", "0x60000000"], capture_output=True, text=True)
    assert r.returncode != 0
    assert "refused" in (r.stdout + r.stderr)
    assert not dst.exists()


def test_default_window_matches_the_measured_run():
    """The shipped image used 0x5fe00000; the default must stay that value."""
    assert pem.DEFAULT_WINDOW == NEW
    assert pem.WINDOW_BASE == 0xA0004000
    assert pem.WINDOW_BASE + pem.DEFAULT_WINDOW == 0xFFE04000
    assert pem.BANK_END == 0xFFFFF000
