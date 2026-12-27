#!/usr/bin/env python3
"""exp43 decoder seventh-key contract (order-42 pthread NULL guard +
order-43 launchd-window cursors).

Truth sources:
  evidence/device-runs/Y35A-EXP-20261215-43/DESIGN.md pre-registered
  seventh-key clause: after the CI native run measures the exp43
  kernel, the decoder gains exactly one new closed key (the seventh);
  slot semantics true source = DESIGN.md plus the frozen patch pair
  patches/xnu/native-y35a-pthread-shim-null-guard-v1.patch (order 42,
  sha256 5523bd57f8d5a92b1c597e8dd370f99e4e7d3ef1749d16ae4daa6d93ad7fc4ad)
  and patches/xnu/native-y35a-launchd-window-probe-v1.patch (order 43,
  sha256 e4c64bfb573327111d300af1d51f97a1dad33d2299fa0f6f0e7859de77fb5334).
  The exp40/41 frozen tables stay untouched; the exp43 contract is an
  independent row.

Measured CI backfill anchor: native run 49407581796 (head
d21c2ef31301ae7dedbbf6dd88867ff837139501, manifest sha256 e62ea4c7...
pinned by native-build-plan), mach.development.t7001.unstripped sha256
db3d6604aae35aeaa7897b4b62355113a588e5b8127677f570172065faeaa5db
(13435000 B; candidate artifact id 16816323368, zip digest sha256:
f18e1551239b18f2d62c153b154b8aec2303b2c3eaab552ee4b3da4210b24a8f,
kernel-artifact.json sha256 field equals the macho bytes shasum).
Copying any prior generation's prefix is forbidden, including the
retired pre-rebind exp42 build f32de9dbc3a9f201. The package-side
kernel.macho + boot3.img embedded-prefix equality is the separate G3
confirmation step, never a second truth source.

Slot set: the exp42 28-slot contract inherited verbatim (order 41
guard adds no stores) + 8 new slots (0xC2/0xC9/0xD2/0xD3 markers,
0xD4/0xD5/0xD6/0xD7 snapshots) = 36. Marker semantics from the frozen
TMARK/BMARK macros: store value = the slot number itself, unhit = 0.
Snapshot legality = monotonicity B >= A (0xD6 >= 0xD4 for the 0x86
count, 0xD7 >= 0xD5 for the 0x8E mach_absolute_time ticks); a
violation is an instrument contradiction (rc3).

Adjudication (DESIGN pre-registered table, fixed evaluation order):
  1 instrument-not-effective (0xC5=3 with all four SR slots zero, or
    0x52 not hit; 0x52 is the order-21 pthread_init aux slot, outside
    the 36-slot contract, referencing it never extends the contract)
  2 M0 value-set legality (exp41 post-erratum table incl. M0-7 cb<6;
    new-slot marker value sets and snapshot monotonicity)
  3 panic -> M0-2 intercept, symbolication attribution
  4 no panic + 0xC2 hit + 0xD2/0xD3 both set -> success condition:
    REGISTER-PASS + MOUNTROOT-PASS + PTH-GUARD-PASS
  5 bsdthread/psynch NULL-crash shapes / launchd restart loops ->
    PTH-KEXT-REQUIRED (Phase B, page-level facts go to ADJUDICATION)
  6 0xC2 hit + 0xD3 unset + no panic -> M1-GAP window family
    (bsd_utaskbootstrap front/back segments and cloneproc internals)
  7 irq differential rate Hz = delta_count*19200000/delta_ticks
    (frozen denominator); over-bound registers SATURATED-IRQ as an
    observation only; ronly CC==1 + CB==7 is a legal terminal state.

Red controls (all must be red against the six-key decoder):
  - EXP43_KERNEL_PREFIX export missing / not the measured literal
  - PAGE_CONTRACTS holding six keys instead of seven
  - an exp43-prefix page refused rc1 "not in PAGE_CONTRACTS"
Negative controls stay green before and after:
  - unmapped prefix still refused rc1
  - exp43 prefix distinct from all six prior keys and the retired one
  - exp42-prefix pages keep routing through the exp41 branch
"""
from __future__ import annotations

import importlib.util
import os
import pathlib
import struct
import subprocess
import sys
import tempfile
import unittest

HERE = pathlib.Path(__file__).resolve().parent
REPO = HERE.parent
DECODER = pathlib.Path(os.environ.get(
    "EXP43_DECODER", str(REPO / "scripts/y35a/decode_y35a_page.py")))

spec = importlib.util.spec_from_file_location("decode_y35a_page", DECODER)
dec = importlib.util.module_from_spec(spec)
sys.modules["decode_y35a_page"] = dec
spec.loader.exec_module(dec)

# Measured CI backfill anchor (native run 49407581796, head d21c2ef3);
# the decoder constant must equal this literal and must never reuse any
# prior generation's value — including the retired pre-rebind exp42
# build 49174127143 prefix f32de9dbc3a9f201.
MEASURED_PREFIX = "db3d6604aae35aea"
FORBIDDEN_LEGACY = ("eb1c6a3fe29ec73c", "787732273eaf8d99")
FORBIDDEN_30B = "9d63edf8680cdc46"
FORBIDDEN_EXP40 = "6e4dc340cd2e8f48"
FORBIDDEN_EXP41 = "468a4f48f01ea4e2"
FORBIDDEN_EXP42 = "7566d8da7f2f9c03"
FORBIDDEN_EXP42_PRE_REBIND = "f32de9dbc3a9f201"
OIDP = 0xFFFFFFF0079AB120
RET = 0x8000000000000000
EXP43_NEW = (0xC2, 0xC9, 0xD2, 0xD3, 0xD4, 0xD5, 0xD6, 0xD7)
EXP43_MARKERS = (0xC2, 0xC9, 0xD2, 0xD3)


def base43(over=None):
    """Chain-consistent base: exp42 28-slot geometry + order-21 aux
    slot 0x52 hit + the eight order-42/43 slots zero."""
    p = {
        0x25: 2, 0x26: 321144419963,
        0x4D: 1, 0x4E: 1, 0x4F: 1,
        0x83: 50, 0x84: 900, 0x85: 50,
        0x86: 50016, 0x87: 50001,
        0x69: 50000, 0x6A: 50006,
        0xC3: 17, 0xC4: 17,
        0xBC: 50001, 0xBD: 1,
        0xBE: 321144439214 + 72_576_000,
        0xBF: 321144439000 + 72_576_000,
        0xC1: 321144439000,
        0x5E: 0, 0x66: 0x66, 0x67: 0, 0x68: 0,
        0x6E: 0x6E, 0x6F: 0x6F, 0xBA: 1, 0xBB: 0,
        0xA2: 1, 0x61: 0, 0x63: 0,
        0x89: 321144419963, 0x88: 321125219981, 0x8E: 321144439214,
        0x6B: 72618586, 0x62: 50016, 0x64: 1,
        0xC0: 0,
        0xC5: 0, 0xC6: 0, 0xC7: 0, 0xC8: 0,
        0xCA: 0, 0xCB: 0, 0xCC: 0, 0xCD: 0,
        0xCE: 0, 0xCF: 0, 0xD0: 0, 0xD1: 0,
        0x52: 0x52,
        0xC2: 0, 0xC9: 0, 0xD2: 0, 0xD3: 0,
        0xD4: 0, 0xD5: 0, 0xD6: 0, 0xD7: 0,
    }
    p.update(over or {})
    return p


def success43(over=None):
    """DESIGN row-4 success shape: registration passed (C5=4, walk
    returned 9), mountroot success (C6=8, 0x67 true), both cursors set
    with monotone snapshots, NULL-guard hit inside the window."""
    p = base43({
        0xC5: 4, 0xCE: RET | 9, 0xCF: OIDP, 0xD0: 5, 0xD1: OIDP,
        0xC6: 8, 0x67: 1, 0xCB: 7, 0xCC: 3, 0xCD: 2,
        0xC2: 0xC2, 0xD2: 0xD2, 0xD3: 0xD3,
        0xD4: 50000, 0xD5: 321144430000,
        0xD6: 50016, 0xD7: 321144439214,
    })
    p.update(over or {})
    return p


def make_page(slots: dict, prefix: str = MEASURED_PREFIX) -> bytes:
    buf = bytearray(dec.PAGE_SIZE)
    buf[0x100:0x108] = b"Y35ACIN2"
    buf[0xF000:0xF008] = b"Y35ATL06"
    buf[0x10000:0x10008] = b"Y35AXNU2"
    buf[0x10008:0x10010] = bytes.fromhex(prefix)
    for s, v in slots.items():
        struct.pack_into("<Q", buf, dec.MARKER_BASE + 8 * s, int(v))
    return bytes(buf)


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


def sr(ce, d0, cf=OIDP, d1=OIDP, c5=3):
    return base43({0xC5: c5, 0xCE: ce, 0xCF: cf, 0xD0: d0, 0xD1: d1})


class SeventhKeyExports(unittest.TestCase):
    """封闭键纪律:恰七键,exp43 键经 EXP43_KERNEL_PREFIX 常量单点定义。"""

    def test_exp43_prefix_export_is_measured_not_copied(self):
        prefix = getattr(dec, "EXP43_KERNEL_PREFIX", None)
        self.assertIsNotNone(prefix,
                             "decoder must export EXP43_KERNEL_PREFIX (seventh key)")
        self.assertEqual(prefix, MEASURED_PREFIX)
        for forbidden in (FORBIDDEN_30B, FORBIDDEN_EXP40, FORBIDDEN_EXP41,
                          FORBIDDEN_EXP42, FORBIDDEN_EXP42_PRE_REBIND,
                          *FORBIDDEN_LEGACY):
            self.assertNotEqual(prefix, forbidden,
                                "exp43 prefix must never reuse " + forbidden)

    def test_exp43_exports(self):
        for name in ("EXP43_KERNEL_PREFIX", "EXP43_NEW_SLOTS",
                     "EXP43_INSTRUMENTATION_SLOTS", "EXP43_BRANCH_TOKENS",
                     "adjudicate_exp43"):
            self.assertTrue(hasattr(dec, name),
                            f"decoder must export {name} (exp43)")
        self.assertEqual(tuple(dec.EXP43_NEW_SLOTS), EXP43_NEW)
        self.assertEqual(len(dec.EXP43_INSTRUMENTATION_SLOTS), 36)
        self.assertEqual(tuple(dec.EXP43_INSTRUMENTATION_SLOTS),
                         tuple(dec.EXP41_INSTRUMENTATION_SLOTS) + EXP43_NEW,
                         "exp43 slot set = exp42 28-slot contract verbatim "
                         "+ the eight order-42/43 slots")
        missing = [hex(s) for s in dec.EXP43_NEW_SLOTS
                   if s not in dec.SLOT_LABELS]
        self.assertEqual(missing, [])

    def test_page_contracts_hold_exactly_seven_keys(self):
        contracts = dec.PAGE_CONTRACTS
        exp43_key = getattr(dec, "EXP43_KERNEL_PREFIX", MEASURED_PREFIX)
        # exp rows are the original seven keys; the M7 ios12 bringup
        # group is a separate measured set appended after them, one key
        # per measured generation. Exact equality on the whole table,
        # never a subset assertion.
        exp_keys = set(contracts) - set(dec.M7_KERNEL_PREFIXES) - set(dec.M7_CPU1_RO_PROBE_PREFIXES)
        self.assertEqual(exp_keys,
                         {"eb1c6a3fe29ec73c", "787732273eaf8d99",
                          dec.EXP30B_KERNEL_PREFIX, dec.EXP40_KERNEL_PREFIX,
                          dec.EXP41_KERNEL_PREFIX, dec.EXP42_KERNEL_PREFIX,
                          exp43_key})
        self.assertEqual(set(contracts), exp_keys | set(dec.M7_KERNEL_PREFIXES) | set(dec.M7_CPU1_RO_PROBE_PREFIXES),
                         "the table is exactly the seven exp keys plus the "
                         "measured M7 generation keys, nothing else")
        for old in ("eb1c6a3fe29ec73c", "787732273eaf8d99"):
            self.assertEqual(tuple(contracts[old][0]),
                             dec.EXP30_INSTRUMENTATION_SLOTS)
            self.assertEqual(tuple(contracts[old][1]), dec.DEFAULT_RESERVED)
        slots30, res30 = contracts[dec.EXP30B_KERNEL_PREFIX]
        self.assertEqual(set(slots30), set(dec.EXP30B_INSTRUMENTATION_SLOTS))
        self.assertEqual(tuple(res30), (0xC0,))
        slots40, res40 = contracts[dec.EXP40_KERNEL_PREFIX]
        self.assertEqual(set(slots40), set(dec.EXP40_INSTRUMENTATION_SLOTS))
        self.assertEqual(tuple(res40), (0xC0,))
        slots41, res41 = contracts[dec.EXP41_KERNEL_PREFIX]
        self.assertEqual(set(slots41), set(dec.EXP41_INSTRUMENTATION_SLOTS))
        self.assertEqual(tuple(res41), (0xC0,))
        slots42, res42 = contracts[dec.EXP42_KERNEL_PREFIX]
        self.assertEqual(tuple(slots42), tuple(dec.EXP41_INSTRUMENTATION_SLOTS),
                         "exp42 slot set must keep inheriting exp41 verbatim")
        self.assertEqual(tuple(res42), (0xC0,))
        slots43, res43 = contracts[exp43_key]
        self.assertEqual(tuple(slots43), tuple(dec.EXP43_INSTRUMENTATION_SLOTS),
                         "exp43 slot set = exp41 28 slots + eight new "
                         "(36-slot contract, DESIGN seventh-key clause)")
        self.assertEqual(tuple(res43), (0xC0,))


class Exp43Adjudication(unittest.TestCase):
    """exp43 前缀页走独立 exp43 合同行:DESIGN 判读表行 1/2/3/4/6/7。"""

    def _exp43(self, expected_rc, rc, log, token):
        # UNIXNU-77-EXP43-RC-ASSERTION-001: the real subprocess return
        # code must be compared against the caller-declared expectation;
        # a self-comparison silently discards it (mutation rc0->3 stayed
        # green under the old helper).
        self.assertEqual(rc, expected_rc, log)
        self.assertEqual(last_status(log), token, log)
        self.assertIn("== exp43 adjudication ==", log,
                      "exp43 pages must route through the independent exp43 "
                      "adjudication branch (36-slot contract)")
        return log

    def test_row4_success_guard_and_both_cursors(self):
        rc, log = evaluate_bytes_cli(make_page(success43()))
        log = self._exp43(0, rc, log, "PTH-GUARD-PASS")
        for fact in ("REGISTER-PASS", "MOUNTROOT-PASS"):
            self.assertIn(fact, log, "row-4 success triple must be present")

    def test_row4_ronly_terminal_is_legal(self):
        # DESIGN row-7 ronly sub-axis: CC==1 + CB==7 legal terminal;
        # registration passed + mountroot ronly success still row 4.
        rc, log = evaluate_bytes_cli(make_page(success43({
            0xCC: 1, 0xCD: 0, 0xC6: 7})))
        self._exp43(0, rc, log, "PTH-GUARD-PASS")

    def test_row6_c2_hit_d3_unset_window_family(self):
        # 0xC2 hit, cursor A set, cursor B unset, no panic: the hang
        # sits inside the window (bsd_utaskbootstrap front/back segments
        # and cloneproc internals), exp40 M1 family extension.
        rc, log = evaluate_bytes_cli(make_page(success43({
            0xD3: 0, 0xD6: 0, 0xD7: 0})))
        log = self._exp43(0, rc, log, "M1-GAP-WINDOW")
        self.assertIn("bsd_utaskbootstrap", log)
        self.assertIn("cloneproc", log)

    def test_row6_cursor_a_unset_front_segment(self):
        rc, log = evaluate_bytes_cli(make_page(success43({
            0xD2: 0, 0xD3: 0, 0xD4: 0, 0xD5: 0, 0xD6: 0, 0xD7: 0})))
        log = self._exp43(0, rc, log, "M1-GAP-WINDOW")
        self.assertIn("前段", log)

    def test_row2_default_b_snapshots_not_monotonic_violation(self):
        # DESIGN row-2 erratum (RULING-EXP43-ROW2-DEFAULT-B): the
        # monotonicity clause B >= A binds only when BOTH cursors are
        # set; cursor B unset with default-zero B snapshots is the
        # row-6 window shape, never an instrument contradiction.
        # Guard: adjudicate_exp43 "if d2 != 0 and d3 != 0:" — dropping
        # it makes this page fail rc3 on 0xD6=0 < 0xD4=50000.
        rc, log = evaluate_bytes_cli(make_page(success43({
            0xD3: 0, 0xD6: 0, 0xD7: 0})))
        log = self._exp43(0, rc, log, "M1-GAP-WINDOW")
        self.assertNotIn("单调违例", log)

    def test_row1_sr_all_zero_c5_3_not_effective(self):
        rc, log = evaluate_bytes_cli(make_page(base43({0xC5: 3})))
        self.assertEqual(rc, 3, log)
        self.assertIn("== exp43 adjudication ==", log)
        self.assertIn("M0-exp43", log)

    def test_row1_aux_0x52_missing_not_effective(self):
        # 0x52 is the order-21 pthread_init aux slot outside the 36-slot
        # contract; its absence means the instrument chain never ran.
        rc, log = evaluate_bytes_cli(make_page(success43({0x52: 0})))
        self.assertEqual(rc, 3, log)
        self.assertIn("0x52", log)

    def test_row2_marker_value_set_violation_rc3(self):
        rc, log = evaluate_bytes_cli(make_page(success43({0xC2: 1})))
        self.assertEqual(rc, 3, log)
        self.assertIn("M0-exp43", log)
        self.assertIn("0xC2", log)

    def test_row2_snapshot_count_monotonic_violation_rc3(self):
        rc, log = evaluate_bytes_cli(make_page(success43({0xD6: 49999})))
        self.assertEqual(rc, 3, log)
        self.assertIn("M0-exp43", log)
        self.assertIn("单调", log)

    def test_row2_snapshot_ticks_monotonic_violation_rc3(self):
        rc, log = evaluate_bytes_cli(make_page(success43({0xD7: 321144429999})))
        self.assertEqual(rc, 3, log)
        self.assertIn("M0-exp43", log)

    def test_row2_inherited_m0_7_erratum_cb_lt_6(self):
        # M0-7 post-erratum caliber: CC==1 with CB<6 is a contradiction.
        rc, log = evaluate_bytes_cli(make_page(success43({0xCC: 1, 0xCB: 5,
                                                          0xCD: 0, 0xC6: 7})))
        self.assertEqual(rc, 3, log)
        self.assertIn("M0-7", log)

    def test_row3_panic_page_intercepted_rc3(self):
        raw = bytearray(make_page(success43()))
        raw[0x74:0x74 + len(b"panic(")] = b"panic("
        rc, log = evaluate_bytes_cli(bytes(raw))
        self.assertEqual(rc, 3, log)
        self.assertIn("M0-2", log)

    def _abort_page(self, pc_hex):
        # Synthetic Kernel data abort panic page after the exp10
        # capture layout: KNUF header + panic line + register dump with
        # the pc/cpsr/esr/far line (measured text format).
        raw = bytearray(make_page(success43()))
        raw[0:4] = b"KNUF"
        text = (
            b"panic(cpu 0 caller 0xfffffff007250130): Kernel data abort. "
            b"(saved state: 0xfffffff006f8b4d0)\n"
            b"\t  x0: 0x0000000000000000  x1:  0x0000000000000010\n"
            b"pc:  0x" + pc_hex + b" cpsr: 0x20000204         "
            b"esr: 0x96000005          far: 0x000000000000000b\n"
            b"\nDebugger message: panic\n"
        )
        assert 0x200 + len(text) < 0xF000  # MARKER_BASE measured 0xf000
        raw[0x200:0x200 + len(text)] = text
        return bytes(raw)

    def test_row5a_data_abort_pc_in_stub_range_pth_kext_required(self):
        # DESIGN row 5a: pc inside the shims stub range refines M0-2
        # to PTH-KEXT-REQUIRED; rc stays 3 (no second boot shot).
        rc, log = evaluate_bytes_cli(self._abort_page(b"fffffff00751d340"))
        self.assertEqual(rc, 3, log)
        self.assertEqual(last_status(log),
                         "PTH-KEXT-REQUIRED (M0-2 panic subtype; pthread kext required, Phase B; no second boot shot)", log)
        self.assertIn("M0-2", log)
        self.assertIn("行5a", log)
        self.assertIn("0xfffffff00751d1f0", log)

    def test_row5a_data_abort_pc_outside_stub_range_stays_m0_2(self):
        # exp10 measured pc, outside the stub range: generic M0-2
        # INCONCLUSIVE stays; no PTH-KEXT-REQUIRED promotion (guard
        # against widening the family beyond bsdthread/psynch).
        rc, log = evaluate_bytes_cli(self._abort_page(b"fffffff00724623c"))
        self.assertEqual(rc, 3, log)
        self.assertIn("INCONCLUSIVE", last_status(log), log)
        self.assertIn("M0-2", log)
        self.assertNotIn("PTH-KEXT-REQUIRED", log)

    def test_row5_explicit_panic_without_abort_stays_inconclusive(self):
        # exp15 shape: explicit panic("...") without a data abort
        # register dump keeps the generic M0-2 status.
        raw = bytearray(make_page(success43()))
        raw[0x74:0x74 + len(b"panic(")] = b"panic("
        rc, log = evaluate_bytes_cli(bytes(raw))
        self.assertEqual(rc, 3, log)
        self.assertIn("INCONCLUSIVE", last_status(log), log)
        self.assertNotIn("PTH-KEXT-REQUIRED", log)

    def test_row7_saturated_irq_observation_only(self):
        # delta_count=384000 over delta_ticks=1920 (0.0001 s) -> 3.84 GHz,
        # far above the frozen 5000 Hz bound: observation registered,
        # verdict unchanged (row 4 still passes).
        rc, log = evaluate_bytes_cli(make_page(success43({
            0xD4: 100, 0xD6: 384100,
            0xD5: 321144430000, 0xD7: 321144431920})))
        log = self._exp43(0, rc, log, "PTH-GUARD-PASS")
        self.assertIn("SATURATED-IRQ", log)

    def test_row7_bounds_are_design_dual_not_legacy_storm(self):
        # EXP30B-126-EXP43-IRQ-BOUND-001 (guardian batch 126): DESIGN
        # :119/:205-209 row-7 upper bounds are rate > 100000 Hz OR
        # count delta > 1000000, each independent; the legacy 5000 Hz
        # storm threshold belongs to the old-generation branches only.
        # Strict >: equality on either bound does not register. All
        # cases keep the row-4 verdict unchanged (observation only).
        a = 321144430000
        cases = (
            # (name, delta_count, delta_ticks, expect SATURATED-IRQ)
            ("6000 Hz legacy-threshold zone, DESIGN silent",
             6, 1920, False),
            ("100000 Hz exactly at rate bound", 100, 19200, False),
            ("110000 Hz above rate bound", 110, 19200, True),
            ("count delta 1000000 exactly at count bound",
             1_000_000, 19_200_000_000_000, False),
            ("count delta 1000001 with ~1 Hz rate (count-only)",
             1_000_001, 19_200_001_000_000, True),
        )
        for name, dc, dt, expect in cases:
            with self.subTest(case=name):
                rc, log = evaluate_bytes_cli(make_page(success43({
                    0xD4: 0, 0xD6: dc, 0xD5: a, 0xD7: a + dt})))
                log = self._exp43(0, rc, log, "PTH-GUARD-PASS")
                if expect:
                    self.assertIn("SATURATED-IRQ", log)
                else:
                    self.assertNotIn("SATURATED-IRQ", log)

    def test_sr_insert_spin_inherited_under_exp43(self):
        rc, log = evaluate_bytes_cli(make_page(sr(3, 3)))
        self._exp43(0, rc, log, "SR-INSERT-SPIN")

    def test_registration_passed_inherited_under_exp43(self):
        rc, log = evaluate_bytes_cli(make_page(base43({0xC5: 4})))
        self._exp43(0, rc, log, "REGISTRATION-PASSED")

    def test_reserved_violation_rc2(self):
        rc, log = evaluate_bytes_cli(make_page(success43({0xC0: 1})))
        self.assertEqual(rc, 2, log)
        self.assertEqual(last_status(log), "RESERVED_SLOT_VIOLATION", log)


class NegativeControls(unittest.TestCase):
    def test_unmapped_prefix_still_refused_rc1(self):
        rc, log = evaluate_bytes_cli(make_page(sr(3, 3), prefix="0123456789abcdef"))
        self.assertEqual(rc, 1, log)
        self.assertIn("not in PAGE_CONTRACTS", log)

    def test_prefix_mismatch_still_refused_rc1(self):
        # exp43 page bytes presented with the exp42 expected prefix:
        # generation discrimination stays pinned to the expected prefix.
        rc, log = evaluate_bytes_cli(make_page(sr(3, 3)),
                                     expect_prefix=FORBIDDEN_EXP42)
        self.assertEqual(rc, 1, log)

    def test_exp42_pages_keep_exp41_routing(self):
        rc, log = evaluate_bytes_cli(
            make_page(sr(3, 3), prefix=FORBIDDEN_EXP42))
        self.assertEqual(rc, 0, log)
        self.assertEqual(last_status(log), "SR-INSERT-SPIN", log)
        self.assertIn("== exp41 adjudication ==", log)
        self.assertNotIn("== exp43 adjudication ==", log)


if __name__ == "__main__":
    unittest.main(verbosity=2)