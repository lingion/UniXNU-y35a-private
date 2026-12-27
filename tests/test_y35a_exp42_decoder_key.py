#!/usr/bin/env python3
"""exp42 decoder sixth-key contract (order-41 sysctl idempotence guard).

Truth sources:
  evidence/device-runs/Y35A-EXP-20261214-42/DESIGN.md pre-registered
  sixth-key clause: after the CI native run measures the exp42 kernel,
  the decoder gains exactly one new closed key (the sixth), slot
  semantics and the adjudication table inherited verbatim from exp41
  (post-erratum 9-version); copying an old prefix is forbidden.

Measured CI backfill anchor (m42 re-dispatch erratum): native run
49185493956 (head 9de279096d33eea9890d6a1efebcece3161da3ab, manifest
sha256 892f22cf1cde3be23acbc37c058b1e83853d140ee336ce724d9342e4926077d0
pinned by native-build-plan), mach.development.t7001.unstripped sha256
7566d8da7f2f9c0321cc9f48bc2ab801a9871d2f709b3e45c8a67b0edd427cf7
(candidate zip mach == kernel bytes, receipts
m42-49185493956-kernel / m42-49185493956-candidate). The earlier
49174127143 build (f32de9dbc3a9f201) predates the R208 producer rebind;
its prefix is retired and forbidden as the exp42 key. Byte diff between
the two kernels is build metadata only (LC_UUID + version timestamp in
__TEXT, debug-map file-index offsets in __LINKEDIT); __TEXT_EXEC and
all data segments are byte-equal, so the slot-set inheritance below is
unchanged. The package-side kernel.macho + boot3.img embedded-prefix
equality is the separate G3 confirmation step, never a second truth
source.

The exp42 slot set equals EXP41_INSTRUMENTATION_SLOTS verbatim (order
41 adds a guard, zero new stores), so the decoder's slot-set-equality
mode discrimination routes exp42 pages through the exp41 adjudication
branch with zero new adjudication lines. This contract locks that
inheritance behaviourally, not just structurally.

Red controls (all must be red against the five-key decoder):
  - EXP42_KERNEL_PREFIX export missing / not the measured literal
  - PAGE_CONTRACTS holding five keys instead of six
  - an exp42-prefix SR page refused rc1 "not in PAGE_CONTRACTS"
Negative controls stay green before and after:
  - unmapped prefix still refused rc1
  - exp42 prefix distinct from all five prior keys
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
    "EXP42_DECODER", str(REPO / "scripts/y35a/decode_y35a_page.py")))

spec = importlib.util.spec_from_file_location("decode_y35a_page", DECODER)
dec = importlib.util.module_from_spec(spec)
sys.modules["decode_y35a_page"] = dec
spec.loader.exec_module(dec)

# Measured CI backfill anchor (m42 re-dispatch native run 49185493956,
# head 9de27909); the decoder constant must equal this literal and must
# never reuse any prior generation's value — including the retired
# pre-rebind exp42 build 49174127143 prefix f32de9dbc3a9f201.
MEASURED_PREFIX = "7566d8da7f2f9c03"
FORBIDDEN_LEGACY = ("eb1c6a3fe29ec73c", "787732273eaf8d99")
FORBIDDEN_30B = "9d63edf8680cdc46"
FORBIDDEN_EXP40 = "6e4dc340cd2e8f48"
FORBIDDEN_EXP41 = "468a4f48f01ea4e2"
FORBIDDEN_EXP42_PRE_REBIND = "f32de9dbc3a9f201"
OIDP = 0xFFFFFFF0079AB120
RET = 0x8000000000000000


def base42(over=None):
    """Chain-consistent base, byte-identical geometry to the exp41
    fixture generator base41 (order 41 adds no stores): exp30b 16-slot
    geometry + bsd anchors + exp40 eight slots zero + exp41 four new
    slots zero."""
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
    }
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
    return base42({0xC5: c5, 0xCE: ce, 0xCF: cf, 0xD0: d0, 0xD1: d1})


class SixthKeyExports(unittest.TestCase):
    """封闭键纪律:exp42 键经 EXP42_KERNEL_PREFIX 常量单点定义(第六键;
    exp43 第七键追加后表恰七键)。"""

    def test_exp42_prefix_export_is_measured_not_copied(self):
        prefix = getattr(dec, "EXP42_KERNEL_PREFIX", None)
        self.assertIsNotNone(prefix,
                             "decoder must export EXP42_KERNEL_PREFIX (sixth key)")
        self.assertEqual(prefix, MEASURED_PREFIX)
        for forbidden in (FORBIDDEN_30B, FORBIDDEN_EXP40, FORBIDDEN_EXP41,
                          FORBIDDEN_EXP42_PRE_REBIND, *FORBIDDEN_LEGACY):
            self.assertNotEqual(prefix, forbidden,
                                "exp42 prefix must never reuse " + forbidden)

    def test_page_contracts_hold_exactly_seven_keys(self):
        contracts = dec.PAGE_CONTRACTS
        exp42_key = getattr(dec, "EXP42_KERNEL_PREFIX", MEASURED_PREFIX)
        # exp rows are the original seven keys; the M7 ios12 bringup
        # group is a separate measured set appended after them, one key
        # per measured generation. Exact equality on the whole table,
        # never a subset assertion.
        exp_keys = set(contracts) - set(dec.M7_KERNEL_PREFIXES) - set(dec.M7_CPU1_RO_PROBE_PREFIXES)
        self.assertEqual(exp_keys,
                         {"eb1c6a3fe29ec73c", "787732273eaf8d99",
                          dec.EXP30B_KERNEL_PREFIX, dec.EXP40_KERNEL_PREFIX,
                          dec.EXP41_KERNEL_PREFIX, exp42_key,
                          dec.EXP43_KERNEL_PREFIX})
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
        slots42, res42 = contracts[exp42_key]
        self.assertEqual(tuple(slots42), tuple(dec.EXP41_INSTRUMENTATION_SLOTS),
                         "exp42 slot set must inherit exp41 verbatim (order 41 "
                         "adds a guard, zero new stores)")
        self.assertEqual(tuple(res42), (0xC0,))
        slots43, res43 = contracts[dec.EXP43_KERNEL_PREFIX]
        self.assertEqual(tuple(slots43), tuple(dec.EXP43_INSTRUMENTATION_SLOTS),
                         "exp43 slot set is the independent 36-slot row "
                         "(28 inherited + 8 new)")
        self.assertEqual(tuple(res43), (0xC0,))
        self.assertNotEqual(dec.EXP43_KERNEL_PREFIX, exp42_key,
                            "exp43 prefix must never reuse the exp42 value")


class InheritedAdjudication(unittest.TestCase):
    """exp42 前缀页走 exp41 判读表逐字继承:同一槽形态,同 token 同 rc。"""

    def _rc0(self, slots, token):
        rc, log = evaluate_bytes_cli(make_page(slots))
        self.assertEqual(rc, 0, log)
        self.assertEqual(last_status(log), token, log)
        self.assertIn("== exp41 adjudication ==", log,
                      "exp42 pages must route through the inherited exp41 "
                      "adjudication branch (slot-set equality)")
        return log

    def test_sr_insert_spin_inherited(self):
        # Post-erratum legal set includes plain index 9 and RET|9; the
        # exp41 ADJUDICATION root-cause shape (oid 3, cursor 3) must
        # adjudicate identically under the exp42 prefix.
        self._rc0(sr(3, 3), "SR-INSERT-SPIN")

    def test_sr_walk_tail_erratum_9_inherited(self):
        self._rc0(sr(RET | 9, 5), "SR-WALK-TAIL")

    def test_registration_passed_inherited(self):
        # exp42 experiment question: with the idempotence guard the
        # walk completes; 0xC5=4 maps REGISTRATION-PASSED verbatim.
        self._rc0(base42({0xC5: 4}), "REGISTRATION-PASSED")

    def test_instrument_not_effective_rc3_inherited(self):
        rc, log = evaluate_bytes_cli(make_page(base42({0xC5: 3})))
        self.assertEqual(rc, 3, log)

    def test_reserved_violation_rc2_inherited(self):
        rc, log = evaluate_bytes_cli(make_page(base42({0xC0: 1, 0xC5: 4})))
        self.assertEqual(rc, 2, log)
        self.assertEqual(last_status(log), "RESERVED_SLOT_VIOLATION", log)


class NegativeControls(unittest.TestCase):
    def test_unmapped_prefix_still_refused_rc1(self):
        rc, log = evaluate_bytes_cli(make_page(sr(3, 3), prefix="0123456789abcdef"))
        self.assertEqual(rc, 1, log)
        self.assertIn("not in PAGE_CONTRACTS", log)

    def test_prefix_mismatch_still_refused_rc1(self):
        # exp42 page bytes presented with the exp41 expected prefix:
        # generation discrimination stays pinned to the expected prefix.
        rc, log = evaluate_bytes_cli(make_page(sr(3, 3)),
                                     expect_prefix=FORBIDDEN_EXP41)
        self.assertEqual(rc, 1, log)


if __name__ == "__main__":
    unittest.main(verbosity=2)