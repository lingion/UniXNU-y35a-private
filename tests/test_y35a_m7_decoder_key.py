"""M7 ios12 bringup decoder key contract.

Before this row the eleven M7 kernels (r208-ios12-bringup-v35 .. v45) had no
contract in decode_y35a_page.py, so every one of the 21 measured M7 pages was
refused by the fail-closed branch with "prefix ... not in PAGE_CONTRACTS" and
never adjudicated. This file locks the replacement.

The row is one measured slot set plus one key per measured generation. The
danger it guards is specific: a PAGE_CONTRACTS key added WITHOUT the m7_mode
branch is fail-OPEN, because the contract would no longer be None, the refusal
at the end of main() would be skipped, every exp mode flag would be false, and
the legacy exp-30 tail would return rc 0 with no adjudication at all. That is
worse than the refusal it replaces. So these tests assert both halves:
the keys exist AND the branch runs AND an undeclared non-zero slot is red.
"""
import struct
import subprocess
import sys
import tempfile
import pathlib

import pytest

ROOT = pathlib.Path(__file__).resolve().parents[1]
DECODER = ROOT / "scripts" / "y35a" / "decode_y35a_page.py"
sys.path.insert(0, str(ROOT / "scripts" / "y35a"))
import decode_y35a_page as dec  # noqa: E402

# Measured prefixes, one per generation, from each generation's own
# decode.txt identity line. Never copied between generations.
MEASURED = {
    "60fb86e35bf0f1de": "m7-v96-devrun",
    "63bb1e276fee2633": "m7-v95-devrun",
    "596e62f4f10f5262": "m7-v94-devrun",
    "a0fed6bc1130ff66": "m7-v93-devrun",
    "5d855e4930c8e9a1": "m7-v92-devrun",
    "8bc21c3808817062": "m7-v91-devrun",
    "5015262a9bb27c16": "m7-v90-devrun",
    "62c04458e577d89c": "m7-v89-devrun",
    "75d6d8cee2ad6946": "m7-v88-devrun",
    "0a1e6c26d9faebfd": "m7-v87-devrun",
    "36bcaa29213babc8": "m7-v86-devrun",
    "7eae43fd45bcb4d1": "m7-v85-devrun",
    "771ad0633bdeffef": "m7-v84-devrun",
    "7c99a3a4f4d385dc": "m7-v83-devrun",
    "8522b037bb4ac5d9": "m7-v82-devrun",
    "c540805a584ced77": "m7-v81-devrun",
    "1be7abb0aa78c620": "m7-v80-devrun",
    "5c188aaa8f48586d": "m7-v79-devrun",
    "e6d4870f9241af5c": "m7-v78-devrun",
    "8f9cb5ac17ebf7ce": "m7-v77-devrun",
    "0fd97509639b0f55": "m7-v76-devrun",
    "01d38f2e3ba9aa07": "m7-v75-devrun",
    "1e5bcd3b9b06053e": "m7-v74-devrun",
    "f3a3fd7698dd4241": "m7-v73-devrun",
    "e9fdf4a956e33f84": "m7-v72-devrun",
    "f7b47ab903ad309a": "m7-v71-devrun",
    "271820f5789edcfd": "m7-v70-devrun",
    "9555382bdf19300f": "m7-v69-devrun",
    "464d4d1ce4bd8f93": "m7-v68-devrun",
    "6acb5e0299eb6207": "m7-v67-devrun",
    "a200429738b2fbab": "m7-v66-devrun",
    "260d48359854da83": "m7-v65-v65manifest",
    "5e868b1b5146d556": "m7-v64-v60manifest",
    "fff6c55e894554d0": "r208-ios12-bringup-v63",
    "22c2d7eb070eea32": "r208-ios12-bringup-v62",
    "77b0e4d26bfbc9b3": "r208-ios12-bringup-v61",
    "a1067f8141e6d272": "r208-ios12-bringup-v60-gate6",
    "dcfbc7a78d8c3d6a": "r208-ios12-bringup-v60",
    "488961ef25ab2ce7": "r208-ios12-bringup-v58",
    "a6010014efa86dd2": "r208-ios12-bringup-v57",
    "708b20e7bcd9f2ca": "r208-ios12-bringup-v55",
    "599662fcd1cf9f93": "r208-ios12-bringup-v54",
    "0204795a8ca28089": "r208-ios12-bringup-v53",
    "5baba052769c1a65": "r208-ios12-bringup-v35",
    "212fb5d8ca455fd4": "r208-ios12-bringup-v36",
    "e1c39fe09e6810b1": "r208-ios12-bringup-v37",
    "5d32b75bde69495a": "r208-ios12-bringup-v38",
    "73cbf68630b1c980": "r208-ios12-bringup-v39",
    "7da6883ae96c8f33": "r208-ios12-bringup-v40",
    "98df87eba7179174": "r208-ios12-bringup-v41",
    "91faf2c16fcc5d83": "r208-ios12-bringup-v42",
    "d5b28be72af4d225": "r208-ios12-bringup-v43",
    "323c15bf2f721432": "r208-ios12-bringup-v44",
    "58b33c19fb1b4bb0": "r208-ios12-bringup-v45",
    "c2ff29152f1bc51d": "r208-ios12-bringup-v47",
    "132dfc565b7cc1d3": "r208-ios12-bringup-v47-sbtrace",
    "2f6c6f68d2219d96": "r208-ios12-bringup-v47-swapwait",
    "d0adc4d157e5d792": "r208-ios12-bringup-v47-sbargs",
    "b0bb92001f942fa7": "r208-ios12-bringup-v47-swap0",
    "e484fa687a66d751": "r208-ios12-bringup-v47-swapsem",
    "3f34b7af707b5887": "r208-ios12-bringup-v48",
    "b62d59e3ff80e957": "r208-ios12-bringup-v49",
    "80fe5764f6372922": "r208-ios12-bringup-v52",
}
M7_PREFIX = "58b33c19fb1b4bb0"
# Slots the exp43 row requires but the M7 chain never writes. Reusing the
# exp43 row for an M7 page would fail its row-1 guard on a healthy page.
ABSENT_IN_M7 = (0x52, 0x61, 0x63, 0xC2, 0xC9)


def make_page(slots: dict, prefix: str = M7_PREFIX) -> bytes:
    buf = bytearray(dec.PAGE_SIZE)
    buf[0x100:0x108] = b"Y35ACIN2"
    buf[0xF000:0xF008] = b"Y35ATL06"
    buf[0x10000:0x10008] = b"Y35AXNU2"
    buf[0x10008:0x10010] = bytes.fromhex(prefix)
    for s, v in slots.items():
        struct.pack_into("<Q", buf, dec.MARKER_BASE + 8 * s, int(v))
    return bytes(buf)


def good_page(prefix: str = M7_PREFIX) -> bytes:
    """A page carrying the full measured set with every slot non-zero."""
    return make_page({s: 0x10 + s for s in dec.M7_INSTRUMENTATION_SLOTS},
                     prefix=prefix)


def evaluate_bytes_cli(raw: bytes, expect_prefix: str = "") -> tuple[int, str]:
    with tempfile.NamedTemporaryFile(suffix=".bin", delete=False) as fh:
        fh.write(raw)
        tmp = pathlib.Path(fh.name)
    try:
        expect_prefix = expect_prefix or raw[0x10008:0x10010].hex()
        proc = subprocess.run(
            [sys.executable, "-I", str(DECODER), str(tmp), str(tmp),
             "--expect-kernel-prefix", expect_prefix],
            capture_output=True, text=True)
        return proc.returncode, proc.stdout + proc.stderr
    finally:
        tmp.unlink()


def last_status(log: str) -> str:
    token = ""
    for line in log.splitlines():
        if line.startswith("status: "):
            token = line.split(":", 1)[1].strip()
    return token


def test_exports_the_m7_row():
    for name in ("M7_INSTRUMENTATION_SLOTS", "M7_KERNEL_PREFIXES",
                 "adjudicate_m7"):
        assert hasattr(dec, name), f"decoder must export {name}"


def test_slot_set_is_the_measured_set():
    """193 slots, ascending, unique, and 0x00 (the tail magic) excluded."""
    slots = dec.M7_INSTRUMENTATION_SLOTS
    assert len(slots) == 193
    assert list(slots) == sorted(slots)
    assert len(set(slots)) == 193
    assert 0x00 not in slots


def test_slot_set_is_not_exp43_plus_delta():
    """The M7 set must not be written as EXP43 + a delta. Four exp slots are
    absent because the M7 chain never stores them: 0x61 and 0x63 belong to the
    exp30 row (the GICv3-only counter/EOI pair, 0x61 unreachable on GICv2) and
    0xC2/0xC9 belong to the exp43 row (pthread hash-guard markers). A row that
    inherited them would gate on slots a healthy M7 boot never writes."""
    exp30 = set(dec.EXP30_INSTRUMENTATION_SLOTS)
    exp43 = set(dec.EXP43_INSTRUMENTATION_SLOTS)
    m7 = set(dec.M7_INSTRUMENTATION_SLOTS)
    for absent in (0x61, 0x63):
        assert absent in exp30
        assert absent not in m7
    for absent in (0xC2, 0xC9):
        assert absent in exp43
        assert absent not in m7
    exp_union = (set(dec.EXP30_INSTRUMENTATION_SLOTS)
                 | set(dec.EXP30B_INSTRUMENTATION_SLOTS)
                 | set(dec.EXP40_INSTRUMENTATION_SLOTS)
                 | set(dec.EXP41_INSTRUMENTATION_SLOTS)
                 | set(dec.EXP43_INSTRUMENTATION_SLOTS))
    assert len(exp_union) == 43
    assert len(m7 & exp_union) == 39
    assert len(m7 - exp_union) == 154
    # the four exp slots the M7 chain never writes
    assert (exp_union - m7) == {0x61, 0x63, 0xC2, 0xC9}


def test_every_prefix_has_its_own_key_and_no_others():
    assert set(dec.M7_KERNEL_PREFIXES) == set(MEASURED)
    assert dict(dec.M7_KERNEL_PREFIXES) == MEASURED
    for prefix in MEASURED:
        assert prefix in dec.PAGE_CONTRACTS
        assert dec.PAGE_CONTRACTS[prefix] == (dec.M7_INSTRUMENTATION_SLOTS, (0xC0,))


def test_exp_keys_keep_their_semantics():
    """Adding the M7 keys must not disturb any exp row."""
    contracts = dec.PAGE_CONTRACTS
    for old in ("eb1c6a3fe29ec73c", "787732273eaf8d99"):
        assert contracts[old][0] == dec.EXP30_INSTRUMENTATION_SLOTS
        assert contracts[old][1] == dec.DEFAULT_RESERVED
    assert contracts[dec.EXP30B_KERNEL_PREFIX][0] == dec.EXP30B_INSTRUMENTATION_SLOTS
    assert contracts[dec.EXP40_KERNEL_PREFIX][0] == dec.EXP40_INSTRUMENTATION_SLOTS
    assert contracts[dec.EXP41_KERNEL_PREFIX][0] == dec.EXP41_INSTRUMENTATION_SLOTS
    assert contracts[dec.EXP43_KERNEL_PREFIX][0] == dec.EXP43_INSTRUMENTATION_SLOTS
    for key in (dec.EXP30B_KERNEL_PREFIX, dec.EXP40_KERNEL_PREFIX,
                dec.EXP41_KERNEL_PREFIX, dec.EXP43_KERNEL_PREFIX):
        assert contracts[key][1] == (0xC0,)


def test_m7_page_is_adjudicated_not_refused():
    """The whole point of the row: a healthy M7 page gets a branch token."""
    rc, log = evaluate_bytes_cli(good_page())
    assert rc == 0, log
    assert "== M7 adjudication ==" in log
    assert "not in PAGE_CONTRACTS" not in log
    assert last_status(log) == "M7-REACHED-USERSPACE", log


def test_branch_is_not_the_legacy_exp30_tail():
    """Fail-OPEN guard: the branch must run, so the exp30 tail must not."""
    rc, log = evaluate_bytes_cli(good_page())
    assert "== exp30 instrumentation check ==" not in log
    assert "M7-sysctl:" in log
    assert "M7-mount:" in log


def test_zero_declared_slot_is_rc3():
    slots = {s: 0x10 + s for s in dec.M7_INSTRUMENTATION_SLOTS}
    slots[0x02] = 0
    rc, log = evaluate_bytes_cli(make_page(slots))
    assert rc == 3, log
    assert "M7-completeness" in log
    assert last_status(log).startswith("INCONCLUSIVE"), log


def test_planted_extra_slot_is_rc3():
    """Closure gate: a store the contract never declared must be red.
    This is the negative control that keeps the row a closed set."""
    slots = {s: 0x10 + s for s in dec.M7_INSTRUMENTATION_SLOTS}
    slots[0x18] = 0x99          # a ternary arm M7 never takes
    rc, log = evaluate_bytes_cli(make_page(slots))
    assert rc == 3, log
    assert "M7-closure" in log
    assert "0x18" in log


def test_canary_violation_is_rc2():
    slots = {s: 0x10 + s for s in dec.M7_INSTRUMENTATION_SLOTS}
    slots[0xC0] = 1
    rc, log = evaluate_bytes_cli(make_page(slots))
    assert rc == 2, log
    assert last_status(log) == "RESERVED_SLOT_VIOLATION"


def test_unmapped_prefix_is_still_refused():
    """The fail-closed default is unchanged: an unmeasured kernel is rc 1."""
    rc, log = evaluate_bytes_cli(good_page(prefix="0123456789abcdef"))
    assert rc == 1, log
    assert "not in PAGE_CONTRACTS" in log


def test_exp43_page_still_routes_to_exp43():
    """An exp43 prefix must not be captured by the M7 branch."""
    rc, log = evaluate_bytes_cli(
        make_page({0xC5: 3, 0xCE: 0, 0xCF: 0, 0xD0: 3, 0xD1: 0},
                  prefix=dec.EXP43_KERNEL_PREFIX))
    assert "== exp43 adjudication ==" in log
    assert "== M7 adjudication ==" not in log


def test_every_measured_prefix_maps_to_a_branch():
    """Each of the eleven generations must reach the branch, not the tail."""
    for prefix in MEASURED:
        rc, log = evaluate_bytes_cli(good_page(prefix=prefix))
        assert rc == 0, (prefix, log)
        assert "== M7 adjudication ==" in log, prefix
