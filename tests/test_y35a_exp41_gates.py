#!/usr/bin/env python3
"""exp41 decoder gates: order-40 sysctl-register probe four-slot contract.

Truth sources (slot semantics + pre-registered adjudication table):
  evidence/device-runs/Y35A-EXP-20261213-41/DESIGN.md (with the three
  cursor errata notes landed before this batch), and the frozen probe
  patches/xnu/native-y35a-sysctl-register-probe-v1.patch sha 6b49ec7b...

Closed-key discipline grows the frozen PAGE_CONTRACTS table to exactly
seven keys (exp42 sixth-key append: the exp42 slot set inherits exp41
verbatim, order 41 adds a guard with zero new stores; exp43 seventh-key
append: the independent 36-slot row, 28 inherited + 8 new): the six
prior keys keep their slot/reserved semantics
byte-for-byte, the exp41 key resolves through the single-point
EXP41_KERNEL_PREFIX constant. Prefix measured from the CI native run
49086810539 (head 02b9340) kernel bytes: sha256 468a4f48f01ea4e2...
(unstripped == candidate zip bytes, receipt
round-exp41-native-build-20261213-1640). The PACKAGE-side equality
(kernel.macho shasum + boot3.img embedded prefix) is a separate G3
backfill step; this constant is pinned to the native measurement and
the package receipt must confirm it, never the reverse.

Adjudication order is the DESIGN pre-registered table, fixed:
  instrument-not-effective -> M0 four-slot legality -> SR-* rows in
  table order -> 0xC5=4 family -> structural-unreachable defense ->
  INCONCLUSIVE-UNLISTED. exp40's 24 slots keep their semantics; the
  exp40 M1-REGISTER-HANG family is refined by the four new cursors
  whenever 0xC5=3 (the exp41 experiment question), and stays intact
  for every other 0xC5 value.

Red controls: a copied exp40/30B prefix, an out-of-set cursor value,
a return-mark/index contradiction, a canary wash, and an unlisted
combination must each turn the corresponding assertion red.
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
    "EXP41_DECODER", str(REPO / "scripts/y35a/decode_y35a_page.py")))

spec = importlib.util.spec_from_file_location("decode_y35a_page", DECODER)
dec = importlib.util.module_from_spec(spec)
sys.modules["decode_y35a_page"] = dec
spec.loader.exec_module(dec)

# Measured CI backfill anchor (native run 49086810539 receipt); the
# decoder constant must equal this literal, and must never reuse the
# 30B or exp40 values.
MEASURED_PREFIX = "468a4f48f01ea4e2"
FORBIDDEN_30B = "9d63edf8680cdc46"
FORBIDDEN_EXP40 = "6e4dc340cd2e8f48"
BP = 0xFFFFFFE007123450
OIDP = 0xFFFFFFF0079AB120

SLOT_FREQ = 19_200_000


def slot(raw: bytes, s: int) -> int:
    return struct.unpack_from("<Q", raw, dec.MARKER_BASE + 8 * s)[0]


def patch(raw: bytes, slots: dict) -> bytes:
    buf = bytearray(raw)
    for s, v in slots.items():
        if isinstance(s, str):
            s = int(s, 16)
        off = dec.MARKER_BASE + 8 * s
        buf[off:off + 8] = int(v).to_bytes(8, "little")
    return bytes(buf)


def ca(sub, done):
    return (done << 32) | sub


def base41(over=None):
    """Chain-consistent base: exp30b 16-slot geometry + bsd anchors +
    exp40 eight slots zero + exp41 four new slots zero (same geometry
    as the exp40 fixture generator base40, extended by four zeros)."""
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


def evaluate_bytes_cli(raw: bytes, expect_prefix: str = "",
                       extra=()) -> tuple[int, str]:
    with tempfile.NamedTemporaryFile(suffix=".bin", delete=False) as fh:
        fh.write(raw)
        tmp = pathlib.Path(fh.name)
    try:
        expect_prefix = expect_prefix or raw[0x10008:0x10010].hex()
        proc = subprocess.run(
            [sys.executable, "-I", str(DECODER), str(tmp), str(tmp),
             "--expect-kernel-prefix", expect_prefix, *extra],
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


# SR base: registration hang inside hfs_sysctl_register (exp40 M1
# family), walk entered oid k with the stage cursor at the given value.
def sr(ce, d0, cf=OIDP, d1=OIDP, c5=3):
    return base41({0xC5: c5, 0xCE: ce, 0xCF: cf, 0xD0: d0, 0xD1: d1})


RET = 0x8000000000000000


class ContractExports(unittest.TestCase):
    """封闭键纪律:恰七键(exp42 追加槽集逐字继承 exp41,exp43 追加独立
    36 槽行),exp41 键经 EXP41_KERNEL_PREFIX 常量单点定义。"""

    def test_exp41_exports(self):
        for name in ("EXP41_KERNEL_PREFIX", "EXP41_NEW_SLOTS",
                     "EXP41_INSTRUMENTATION_SLOTS", "EXP41_BRANCH_TOKENS",
                     "adjudicate_exp41"):
            self.assertTrue(hasattr(dec, name),
                            f"decoder must export {name} (exp41)")
        self.assertEqual(tuple(dec.EXP41_NEW_SLOTS), (0xCE, 0xCF, 0xD0, 0xD1))
        self.assertEqual(len(dec.EXP41_INSTRUMENTATION_SLOTS), 28)
        self.assertEqual(set(dec.EXP41_INSTRUMENTATION_SLOTS),
                         set(dec.EXP40_INSTRUMENTATION_SLOTS)
                         | set(dec.EXP41_NEW_SLOTS))

    def test_prefix_is_measured_not_copied(self):
        self.assertEqual(dec.EXP41_KERNEL_PREFIX, MEASURED_PREFIX)
        self.assertNotEqual(dec.EXP41_KERNEL_PREFIX, FORBIDDEN_30B)
        self.assertNotEqual(dec.EXP41_KERNEL_PREFIX, FORBIDDEN_EXP40)

    def test_page_contracts_hold_exactly_seven_keys(self):
        contracts = dec.PAGE_CONTRACTS
        # exp rows are the original seven keys; the M7 ios12 bringup
        # group is a separate measured set appended after them, one key
        # per measured generation. Exact equality on the whole table,
        # never a subset assertion.
        exp_keys = set(contracts) - set(dec.M7_KERNEL_PREFIXES) - set(dec.M7_CPU1_RO_PROBE_PREFIXES)
        self.assertEqual(exp_keys,
                         {"eb1c6a3fe29ec73c", "787732273eaf8d99",
                          dec.EXP30B_KERNEL_PREFIX, dec.EXP40_KERNEL_PREFIX,
                          dec.EXP41_KERNEL_PREFIX, dec.EXP42_KERNEL_PREFIX,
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
        slots42, res42 = contracts[dec.EXP42_KERNEL_PREFIX]
        self.assertEqual(tuple(slots42), tuple(dec.EXP41_INSTRUMENTATION_SLOTS))
        self.assertEqual(tuple(res42), (0xC0,))
        slots43, res43 = contracts[dec.EXP43_KERNEL_PREFIX]
        self.assertEqual(tuple(slots43), tuple(dec.EXP43_INSTRUMENTATION_SLOTS))
        self.assertEqual(tuple(res43), (0xC0,))
        self.assertNotEqual(dec.EXP42_KERNEL_PREFIX, dec.EXP41_KERNEL_PREFIX)
        self.assertNotEqual(dec.EXP43_KERNEL_PREFIX, dec.EXP42_KERNEL_PREFIX)
        self.assertNotEqual(dec.EXP43_KERNEL_PREFIX, dec.EXP41_KERNEL_PREFIX)

    def test_all_new_slots_have_labels(self):
        missing = [hex(s) for s in dec.EXP41_NEW_SLOTS
                   if s not in dec.SLOT_LABELS]
        self.assertEqual(missing, [])

    def test_branch_tokens_cover_design_table(self):
        want = {"SR-INSERT-SPIN", "SR-MAXSCAN-SPIN", "SR-LOCK-WAIT",
                "SR-PRE-STAGE1", "SR-UNLOCK-HANG", "SR-WALK-GAP",
                "SR-WALK-TAIL", "SR-CHAIN-EMPTY", "SR-NOT-EFFECTIVE",
                "REGISTRATION-PASSED", "INCONCLUSIVE-UNLISTED",
                "RESERVED_SLOT_VIOLATION"}
        self.assertTrue(want <= set(dec.EXP41_BRANCH_TOKENS),
                        want - set(dec.EXP41_BRANCH_TOKENS))


class SrBranchRows(unittest.TestCase):
    """DESIGN 预注册判读表逐行:评估顺序固定,禁现场发明解释。"""

    def _rc0(self, slots, token):
        rc, log = evaluate_bytes_cli(make_page(slots))
        self.assertEqual(rc, 0, log)
        self.assertEqual(last_status(log), token, log)
        return log

    def test_row1_insert_spin(self):
        log = self._rc0(sr(3, 3), "SR-INSERT-SPIN")
        self.assertIn("插入定位 scan", log)

    def test_row2_maxscan_spin(self):
        self._rc0(sr(2, 2), "SR-MAXSCAN-SPIN")

    def test_row3_lock_wait(self):
        self._rc0(sr(1, 1), "SR-LOCK-WAIT")

    def test_row4_pre_stage1_k_gt_1(self):
        # k=4 entered, cursor residue 5 from oid k-1 (erratum note 2).
        log = self._rc0(sr(4, 5), "SR-PRE-STAGE1")
        self.assertIn("第 4", log)

    def test_row4_pre_stage1_k1_early_residue(self):
        # k=1 residue 5 comes from the early __sysctl_set registration
        # (erratum note 3); same branch, different residue provenance.
        log = self._rc0(sr(1, 5), "SR-PRE-STAGE1")
        self.assertIn("early", log)

    def test_row5_unlock_hang(self):
        self._rc0(sr(6, 4), "SR-UNLOCK-HANG")

    def test_row6_walk_gap_k_lt_9(self):
        log = self._rc0(sr(RET | 3, 5), "SR-WALK-GAP")
        self.assertIn("第 4", log)

    def test_row7_walk_tail_all_returned(self):
        self._rc0(sr(RET | 9, 5), "SR-WALK-TAIL")

    def test_row8_c5_4_registration_passed(self):
        # Symptom gone: report as-is, never attribute to the probe
        # itself (R6 discipline inherited).
        rc, log = evaluate_bytes_cli(make_page(base41({0xC5: 4})))
        self.assertEqual(rc, 0, log)
        self.assertEqual(last_status(log), "REGISTRATION-PASSED", log)

    def test_row9_d0_zero_structural_unreachable(self):
        # early registration writes 0xD0=5 before the walk; a zero
        # cursor with 0xC5=3 is structurally unreachable -> defense
        # entry, INCONCLUSIVE-UNLISTED (erratum note 3).
        rc, log = evaluate_bytes_cli(make_page(sr(2, 0)))
        self.assertEqual(rc, 0, log)
        self.assertEqual(last_status(log), "INCONCLUSIVE-UNLISTED", log)
        self.assertIn("结构性不可达", log)

    def test_row9_equivalent_chain_empty(self):
        # 0xD0=5 + 0xCE=0 is the listed equivalent evidence for "never
        # entered the first oid" (chain empty / head pointer corrupt).
        self._rc0(sr(0, 5), "SR-CHAIN-EMPTY")

    def test_unlisted_never_invented(self):
        # M0-legal but unlisted combination: 0xC5=3, plain index 2 with
        # cursor 4 (insert done) but NO return mark -- DESIGN row 5
        # (SR-UNLOCK-HANG) requires 0xD0=4 with any 0xCE, so use cursor
        # 4 + return-marked CE instead? No: ret-mark forces D0=5 (M0).
        # The genuinely unlisted M0-legal shape: ret-marked CE=2 with
        # D0=5 is row 6 (listed). Use plain CE=0 with D0=3: walk never
        # entered yet stage cursor mid-register is not a listed row
        # (row 9 equivalent requires D0=5). M0 passes (CE=0 needs no CF,
        # D0=3 has D1), no SR row matches -> INCONCLUSIVE-UNLISTED.
        rc, log = evaluate_bytes_cli(make_page(sr(0, 3)))
        self.assertEqual(rc, 0, log)
        self.assertEqual(last_status(log), "INCONCLUSIVE-UNLISTED", log)


class InstrumentNotEffective(unittest.TestCase):
    def test_four_new_zero_with_c5_3(self):
        rc, log = evaluate_bytes_cli(make_page(base41({0xC5: 3})))
        self.assertEqual(rc, 3, log)
        self.assertIn("SR-NOT-EFFECTIVE", log)

    def test_c5_4_four_zero_is_row8_not_defect(self):
        # DESIGN 不可判定节只列 0xC5=3;行8 对 0xC5=4 无条件「按 exp40
        # M1 表 0xC5=4 行处理」。四新槽全零而 c5=4 不是仪器缺陷分支:
        # exp40 仪器已写 4(注册段返回),exp41 新游标只细分 c5=3 族。
        # 故落 exp40 M1-GAP-SEGMENT-A 语义 -> REGISTRATION-PASSED rc0,
        # 与 test_row8 同输入同结论(草稿曾误断 rc3,超出 DESIGN,已纠)。
        rc, log = evaluate_bytes_cli(make_page(base41({0xC5: 4})))
        self.assertEqual(rc, 0, log)
        self.assertEqual(last_status(log), "REGISTRATION-PASSED", log)
        self.assertNotIn("SR-NOT-EFFECTIVE", log)


class M0FourSlotLegality(unittest.TestCase):
    def _rc3(self, slots):
        rc, log = evaluate_bytes_cli(make_page(slots))
        self.assertEqual(rc, 3, log)
        self.assertIn("M0", log)
        return log

    def test_ce_out_of_set(self):
        self._rc3(sr(10, 3))
        self._rc3(sr(RET | 10, 5))
        self._rc3(sr(RET, 5))  # return mark with index 0

    def test_d0_out_of_set(self):
        self._rc3(sr(2, 6))
        self._rc3(sr(2, RET | 3))

    def test_cf_d1_va_window(self):
        self._rc3(sr(2, 3, cf=0x1234))
        self._rc3(sr(2, 3, d1=0x1234))

    def test_ce_return_mark_requires_d0_5(self):
        # The return mark is written after register_oid returned; the
        # last register stage cursor must read 5 (unlock done).
        self._rc3(sr(RET | 2, 2))

    def test_ce_index_implies_cf_written(self):
        self._rc3(sr(2, 3, cf=0))

    def test_d0_nonzero_implies_d1_written(self):
        self._rc3(sr(2, 3, d1=0))

    def test_exp40_m0_locks_survive(self):
        # exp40 M0 pairing lock must still fire under the exp41 key.
        self._rc3(base41({0xC5: 4, 0xC7: 2, 0xC8: 0,
                          0xCE: 2, 0xCF: OIDP, 0xD0: 3, 0xD1: OIDP}))


class Exp40FamilyPreserved(unittest.TestCase):
    """exp40 判读族在 exp41 键下除 0xC5=3 细分外逐字保留。"""

    def _rc0(self, slots, token):
        rc, log = evaluate_bytes_cli(make_page(slots))
        self.assertEqual(rc, 0, log)
        self.assertEqual(last_status(log), token, log)

    def test_m1_register_hang_1_2(self):
        # DESIGN slot table: every 0xD0 write pairs a 0xD1 write (stage1
        # new_oidp / post-unlock resolved oidp); D0=5 with D1=0 is an
        # M0 contradiction, so the preserved-family base carries D1.
        for c5 in (1, 2):
            self._rc0(base41({0xC5: c5, 0xD0: 5, 0xD1: OIDP}),
                      "M1-REGISTER-HANG")

    def test_m1_fsadd_failed(self):
        self._rc0(base41({0xC5: 0xE5, 0x68: 0xEF000006,
                          0xD0: 5, 0xD1: OIDP}), "M1-FSADD-FAILED")

    def test_h1_pinned(self):
        self._rc0(base41({0xC5: 4, 0xC6: 0x11F, 0xC7: 3, 0xC8: BP,
                          0xCA: ca(12, 9), 0xCB: 6, 0xCC: 2, 0xCD: 0,
                          0xD0: 5, 0xD1: OIDP}), "H1-PINNED")

    def test_post_flush_hang(self):
        self._rc0(base41({0xC5: 4, 0xC6: 0x120, 0xC7: 3, 0xC8: BP | 1,
                          0xCA: ca(12, 12), 0xCB: 7, 0xCC: 3, 0xCD: 0,
                          0xD0: 5, 0xD1: OIDP}), "POST-FLUSH-HANG")


class StructureAndReserved(unittest.TestCase):
    def test_canary_wash_rc2(self):
        rc, log = evaluate_bytes_cli(make_page(sr(3, 3, )))
        self.assertEqual(rc, 0, log)
        washed = patch(make_page(sr(3, 3)), {0xC0: 1})
        rc, log = evaluate_bytes_cli(washed)
        self.assertEqual(rc, 2, log)
        self.assertIn("RESERVED_SLOT_VIOLATION", log)

    def test_unmapped_prefix_refused(self):
        raw = make_page(sr(3, 3), prefix="1122334455667788")
        rc, log = evaluate_bytes_cli(raw, expect_prefix="1122334455667788")
        self.assertEqual(rc, 1, log)
        self.assertIn("not in PAGE_CONTRACTS", log)

    def test_exp40_prefix_page_still_exp40_rules(self):
        # An exp40-prefix page must keep the exp40 adjudication (four
        # new slots are not part of its contract; presence never
        # decides the generation).
        raw = make_page(base41({0xC5: 3}), prefix=FORBIDDEN_EXP40)
        rc, log = evaluate_bytes_cli(raw, expect_prefix=FORBIDDEN_EXP40)
        self.assertEqual(rc, 0, log)
        self.assertEqual(last_status(log), "M1-REGISTER-HANG", log)


if __name__ == "__main__":
    unittest.main(verbosity=2)