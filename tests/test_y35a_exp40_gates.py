#!/usr/bin/env python3
"""exp-40 PROBE-GATE 门禁测试(表驱动,G4 已落库)。

同型参照 tests/test_y35a_exp30b_gates.py:每用例控制组拒+正例绿双锚;
rc/token 一律取真实 CLI 子进程输出,不做内部函数近似。

夹具默认路径基于 __file__:tests/fixtures/exp40-probe-pages(57 页主阵
+ expected.tsv + probe-matrix.json),环境变量 EXP40_PAGES/EXP40_DECODER
可覆盖。解码器默认指仓内 scripts/y35a/decode_y35a_page.py;
RED 锚跑法 = EXP40_DECODER=<修前解码器副本> 再跑本文件,exp40 用例
按行为断言失败(未映射 prefix rc1),禁 ImportError/环境错。

口径:m0-m6-criteria.md v2(A1/A2/A3/A4 裁决,D1/D2/D3 已登记偏差)+
exp40-compare-plan.md §2 七分支阶梯表。prefix 真值 = 解码器单点常量
EXP40_KERNEL_PREFIX(G3 实测回填 6e4dc340cd2e8f48,禁沿用 30B
9d63edf8680cdc46);PrefixGate 锁 expected.tsv 全 final(回填闸,
封闭键纪律,同 exp30b;草案期设计内红已随 G4 落库转绿)。

运行:
  GREEN: python3 -I -m pytest tests/test_y35a_exp40_gates.py -p no:cacheprovider -q
  RED:   EXP40_DECODER=<修前解码器 sha e0a70104… 副本路径> 同上
"""
from __future__ import annotations

import importlib.util
import json
import os
import pathlib
import struct
import subprocess
import sys
import tempfile
import unittest

# GATE_INPUTS 按这些字面串登记本 gate 的真实输入,改名须两处同步:
#   scripts/y35a/decode_y35a_page.py
#   tests/fixtures/exp40-probe-pages/expected.tsv
#   tests/fixtures/exp40-probe-pages/probe-matrix.json
#   tests/fixtures/exp40-probe-pages/gen_probe_pages.py
HERE = pathlib.Path(__file__).resolve().parent
REPO = HERE.parent
PAGES = pathlib.Path(os.environ.get(
    "EXP40_PAGES", str(HERE / "fixtures/exp40-probe-pages")))
DECODER = pathlib.Path(os.environ.get(
    "EXP40_DECODER", str(REPO / "scripts/y35a/decode_y35a_page.py")))
BASELINE = PAGES / "01-h1-pinned.bin"

spec = importlib.util.spec_from_file_location("decode_y35a_page", DECODER)
dec = importlib.util.module_from_spec(spec)
sys.modules["decode_y35a_page"] = dec
spec.loader.exec_module(dec)

SLOT_FREQ = 19_200_000
SENTINEL = "0000000000000040"
# Landed default = the decoder's single-point measured constant; the
# documented draft sentinel remains only as the PENDING-CI resolution in
# the placeholder-discipline test below (kept for drift detection).
EXP40_PREFIX = os.environ.get(
    "EXP40_EXPECT_PREFIX", dec.EXP40_KERNEL_PREFIX).lower()
BP = 0xFFFFFFE007123450


def raw_of(name: str) -> bytes:
    return (PAGES / f"{name}.bin").read_bytes()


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


def page_prefix(path: pathlib.Path) -> str:
    return path.read_bytes()[0x10008:0x10010].hex()


def evaluate_cli(path: pathlib.Path, expect_prefix: str = "",
                 extra=()) -> tuple[int, str]:
    expect_prefix = expect_prefix or page_prefix(path)
    proc = subprocess.run(
        [sys.executable, "-I", str(DECODER), str(path), str(path),
         "--expect-kernel-prefix", expect_prefix, *extra],
        capture_output=True, text=True)
    return proc.returncode, proc.stdout + proc.stderr


def evaluate_bytes_cli(raw: bytes, expect_prefix: str = "",
                       extra=()) -> tuple[int, str]:
    with tempfile.NamedTemporaryFile(suffix=".bin", delete=False) as fh:
        fh.write(raw)
        tmp = pathlib.Path(fh.name)
    try:
        return evaluate_cli(tmp, expect_prefix, extra)
    finally:
        tmp.unlink()


def last_status(log: str) -> str:
    token = ""
    for line in log.splitlines():
        if line.startswith("status: "):
            token = line.split(":", 1)[1].strip()
    return token


def expected_rows() -> dict[str, dict]:
    rows = {}
    lines = (PAGES / "expected.tsv").read_text().splitlines()
    assert lines[0].split("\t") == ["page", "exp_rc", "primary_token",
                                    "aux_or_note", "prefix_state"]
    for line in lines[1:]:
        page, rc, primary, note, state = line.split("\t")
        rows[page] = {"rc": int(rc),
                      "primary": "" if primary == "-" else primary,
                      "note": note, "state": state}
    return rows


EXPECTED = expected_rows()
MATRIX = {r["page"]: r for r in
          json.loads((PAGES / "probe-matrix.json").read_text())}


def exp40_expect_prefix(name: str) -> str:
    """契约表前缀调用:结构拒判页必须按 exp40 期望前缀调用才能测到
    「前缀与契约不符」这条;旧页代页按其自身契约前缀调用。"""
    if name.startswith("66-"):
        return "eb1c6a3fe29ec73c"
    return EXP40_PREFIX


class ContractExports(unittest.TestCase):
    """封闭键纪律:恰四键,exp40 键经 EXP40_KERNEL_PREFIX 常量单点定义。"""

    def test_exp40_exports(self):
        for name in ("EXP40_KERNEL_PREFIX", "EXP40_NEW_SLOTS",
                     "EXP40_INSTRUMENTATION_SLOTS", "EXP40_BRANCH_TOKENS",
                     "adjudicate_exp40"):
            self.assertTrue(hasattr(dec, name),
                            f"decoder must export {name} (G4)")
        self.assertEqual(tuple(dec.EXP40_NEW_SLOTS),
                         (0xC5, 0xC6, 0xC7, 0xC8, 0xCA, 0xCB, 0xCC, 0xCD))
        self.assertEqual(len(dec.EXP40_INSTRUMENTATION_SLOTS), 24)
        self.assertEqual(set(dec.EXP40_INSTRUMENTATION_SLOTS),
                         set(dec.EXP30B_INSTRUMENTATION_SLOTS)
                         | set(dec.EXP40_NEW_SLOTS))

    def test_page_contracts_hold_exactly_seven_keys(self):
        # G4 exp40 append + exp41 append + exp42 append + exp43 append:
        # exactly seven keys; the six prior keys keep their
        # slot/reserved semantics byte-for-byte (exp42 slot set inherits
        # exp41 verbatim; exp43 is the independent 36-slot row).
        contracts = dec.PAGE_CONTRACTS
        prefix = dec.EXP40_KERNEL_PREFIX
        key = prefix if prefix != "PENDING-CI" else SENTINEL
        exp_keys = set(contracts) - set(dec.M7_KERNEL_PREFIXES) - set(dec.M7_CPU1_RO_PROBE_PREFIXES)
        self.assertEqual(exp_keys,
                         {"eb1c6a3fe29ec73c", "787732273eaf8d99",
                          dec.EXP30B_KERNEL_PREFIX, key,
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
        slots40, res40 = contracts[key]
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
        self.assertNotEqual(dec.EXP41_KERNEL_PREFIX, key)
        self.assertNotEqual(dec.EXP41_KERNEL_PREFIX, dec.EXP30B_KERNEL_PREFIX)
        self.assertNotEqual(dec.EXP42_KERNEL_PREFIX, dec.EXP41_KERNEL_PREFIX)
        self.assertNotEqual(dec.EXP42_KERNEL_PREFIX, key)
        self.assertNotEqual(dec.EXP43_KERNEL_PREFIX, dec.EXP42_KERNEL_PREFIX)
        self.assertNotEqual(dec.EXP43_KERNEL_PREFIX, key)

    def test_placeholder_is_explicit_not_guessed(self):
        # G3 回填前常量必须是显式占位符;回填后必须是真 16hex 且非 30B 值。
        prefix = dec.EXP40_KERNEL_PREFIX
        if prefix == "PENDING-CI":
            self.assertEqual(SENTINEL, "0000000000000040")
        else:
            self.assertRegex(prefix, r"^[0-9a-f]{16}$")
            self.assertNotEqual(prefix, "9d63edf8680cdc46")

    def test_all_new_slots_have_labels(self):
        missing = [hex(s) for s in dec.EXP40_NEW_SLOTS
                   if s not in dec.SLOT_LABELS]
        self.assertEqual(missing, [])


class StructureRejections(unittest.TestCase):
    """rc1:页长/尾 magic/xnu magic/前缀不符/未映射前缀(双锚)。"""

    def test_matrix_structural_rejections(self):
        for name, row in EXPECTED.items():
            if row["rc"] != 1:
                continue
            with self.subTest(page=name):
                rc, log = evaluate_cli(PAGES / f"{name}.bin",
                                       exp40_expect_prefix(name))
                self.assertEqual(rc, 1, f"{name}: {log[-400:]}")

    def test_unmapped_prefix_control_and_positive(self):
        # 控制组:契约表外前缀即使与期望一致也无条件 rc1 fail-closed
        rc, log = evaluate_cli(PAGES / "65-neg-unmapped-prefix.bin",
                               "1122334455667788")
        self.assertEqual(rc, 1)
        self.assertIn("not in PAGE_CONTRACTS", log)
        # 正例:同载荷换 exp40 前缀必须绿(H1-PINNED)
        raw = patch(raw_of("65-neg-unmapped-prefix"), {})
        buf = bytearray(raw)
        buf[0x10008:0x10010] = bytes.fromhex(EXP40_PREFIX)
        rc, log = evaluate_bytes_cli(bytes(buf), EXP40_PREFIX)
        self.assertEqual(rc, 0, log[-400:])
        self.assertEqual(last_status(log), "H1-PINNED")

    def test_truncated_page(self):
        rc, _log = evaluate_bytes_cli(raw_of("01-h1-pinned")[:-8])
        self.assertEqual(rc, 1)

    def test_tail_magic(self):
        raw = bytearray(raw_of("01-h1-pinned"))
        raw[0xF000:0xF008] = b"XXXXXXXX"
        rc, _log = evaluate_bytes_cli(bytes(raw))
        self.assertEqual(rc, 1)

    def test_xnu_magic(self):
        raw = bytearray(raw_of("01-h1-pinned"))
        raw[0x10000:0x10008] = b"XXXXXXXX"
        rc, _log = evaluate_bytes_cli(bytes(raw))
        self.assertEqual(rc, 1)

    def test_prefix_mismatch(self):
        # 页内 exp40 前缀,期望前缀给 exp-31:validate 层拒
        rc, log = evaluate_cli(PAGES / "01-h1-pinned.bin",
                               "787732273eaf8d99")
        self.assertEqual(rc, 1)
        self.assertIn("prefix", log)


class ReservedSlots(unittest.TestCase):
    def test_canary_control_and_positive(self):
        rc, log = evaluate_cli(PAGES / "60-neg-canary-c0.bin")
        self.assertEqual((rc, last_status(log)),
                         (2, "RESERVED_SLOT_VIOLATION"))
        # 正例:同页清金丝雀必须绿
        raw = patch(raw_of("60-neg-canary-c0"), {0xC0: 0})
        rc, log = evaluate_bytes_cli(raw)
        self.assertEqual(rc, 0)
        self.assertEqual(last_status(log), "H1-PINNED")

    def test_old_generation_reserved_scoped(self):
        # 旧页代 0x83 保留槽污染 rc2;exp40 页代 0x83 是合法 N_MIN
        rc, log = evaluate_cli(PAGES / "66-neg-old-contract-0x83.bin")
        self.assertEqual((rc, last_status(log)),
                         (2, "RESERVED_SLOT_VIOLATION"))
        rc, log = evaluate_cli(PAGES / "01-h1-pinned.bin")
        self.assertEqual(rc, 0)
        self.assertNotIn("RESERVED_SLOT_VIOLATION", log)

    def test_empty_reserved_flag_cannot_launder_canary(self):
        # N4 继承:显式空串/空白/畸形列表参数层 rc1 拒,单行 stderr,
        # 不得洗掉金丝雀闸;省略旗标是唯一默认入口。
        path = PAGES / "60-neg-canary-c0.bin"
        base = subprocess.run(
            [sys.executable, "-I", str(DECODER), str(path), str(path),
             "--expect-kernel-prefix", EXP40_PREFIX],
            capture_output=True, text=True)
        self.assertEqual(base.returncode, 2)
        self.assertIn("status: RESERVED_SLOT_VIOLATION", base.stdout)
        for bad, expected in (("", "empty --reserved-slots list"),
                              ("   ", "empty --reserved-slots list"),
                              (",", "malformed slot entry: ''")):
            with self.subTest(flag=bad):
                r = subprocess.run(
                    [sys.executable, "-I", str(DECODER), str(path),
                     str(path), "--expect-kernel-prefix", EXP40_PREFIX,
                     "--reserved-slots", bad],
                    capture_output=True, text=True)
                self.assertEqual(r.returncode, 1)
                self.assertNotIn("status:", r.stdout)
                self.assertNotIn("branch:", r.stdout)
                self.assertIn(expected, r.stderr)
                lines = [l for l in r.stderr.splitlines() if l.strip()]
                self.assertEqual(len(lines), 1)


class MatrixPages(unittest.TestCase):
    """矩阵页锁(真实 CLI):rc 与 primary token 双锚实覆盖 50 页;
    60/61-66 七页由 :312 跳过,rc1 五页归 StructureRejections
    (61-64 另由 StructuralReasonAnchors 锁 stderr 理由),60/66
    由 ReservedSlots 命名测试锁 rc+token,rc3 十七页另由
    test_rc3_pages_lock_real_cli_exit 锁 exit。"""

    def test_rc_and_primary_token(self):
        for name, row in EXPECTED.items():
            if row["rc"] in (1, 2) or row["primary"] == "":
                continue
            with self.subTest(page=name):
                rc, log = evaluate_cli(PAGES / f"{name}.bin",
                                       exp40_expect_prefix(name))
                self.assertEqual(rc, row["rc"], f"{name}: {log[-400:]}")
                token = last_status(log)
                if row["rc"] == 3:
                    self.assertTrue(token.startswith("INCONCLUSIVE"), token)
                    self.assertIn("exp40 completeness/contradiction failure:",
                                  log)
                else:
                    self.assertEqual(token, row["primary"],
                                     f"{name}: {log[-400:]}")

    def test_rc3_pages_lock_real_cli_exit(self):
        for name, row in EXPECTED.items():
            if row["rc"] != 3:
                continue
            with self.subTest(page=name):
                rc, log = evaluate_cli(PAGES / f"{name}.bin",
                                       exp40_expect_prefix(name))
                self.assertEqual(rc, 3)
                self.assertTrue(last_status(log).startswith("INCONCLUSIVE"))


class ComparePlanBranches(unittest.TestCase):
    """compare-plan §2 七分支各至少一页,逐分支双锚。"""

    def test_row1_h1_pinned_needs_three_conditions(self):
        rc, log = evaluate_cli(PAGES / "01-h1-pinned.bin")
        self.assertEqual((rc, last_status(log)), (0, "H1-PINNED"))
        # 控制组1:CA 仍递增(done=sub)→ M3-b,非 H1 原形
        rc, log = evaluate_cli(PAGES / "02-m3b-lost-wakeup.bin")
        self.assertEqual((rc, last_status(log)), (0, "M3-B-LOST-WAKEUP"))
        # 控制组2:已醒 → 三条件不联合,未列形态
        rc, log = evaluate_cli(PAGES / "29-cc2-woke-unlisted.bin")
        self.assertEqual((rc, last_status(log)), (0, "INCONCLUSIVE-UNLISTED"))
        # 控制组3:CA 停滞但 CC=0 → 不得读成 H1
        raw = patch(raw_of("01-h1-pinned"), {0xCC: 0, 0xCB: 3})
        rc, log = evaluate_bytes_cli(raw)
        self.assertEqual(rc, 0)
        self.assertNotEqual(last_status(log), "H1-PINNED")

    def test_row2_cc2_ca_incrementing(self):
        rc, log = evaluate_cli(PAGES / "02-m3b-lost-wakeup.bin")
        self.assertEqual((rc, last_status(log)), (0, "M3-B-LOST-WAKEUP"))
        self.assertIn("唤醒丢失", log)

    def test_row3_cc3_dual_zero(self):
        rc, log = evaluate_cli(PAGES / "04-post-flush-hang.bin")
        self.assertEqual((rc, last_status(log)), (0, "POST-FLUSH-HANG"))

    def test_row4_cc1_ronly(self):
        rc, log = evaluate_cli(PAGES / "05-ronly-skip-flush.bin")
        self.assertEqual((rc, last_status(log)), (0, "M2-RONLY-SKIP-FLUSH"))
        self.assertIn("ramdisk", log)

    def test_row5_cc0_ladder(self):
        rc, log = evaluate_cli(PAGES / "06-early-ladder-cb3.bin")
        self.assertEqual((rc, last_status(log)), (0, "M2-EARLY-LADDER"))
        self.assertIn("阶梯", log)

    def test_row6_enodev_recur(self):
        rc, log = evaluate_cli(PAGES / "07-enodev-recur.bin")
        self.assertEqual((rc, last_status(log)), (0, "ENODEV-RECUR"))
        self.assertIn("禁双变量归因", log)

    def test_row7_unlisted_never_invented(self):
        for name in ("13-m1-not-entered-unlisted", "20-m3c-sub-zero",
                     "28-complete-success-unlisted"):
            with self.subTest(page=name):
                rc, log = evaluate_cli(PAGES / f"{name}.bin")
                self.assertEqual((rc, last_status(log)),
                                 (0, "INCONCLUSIVE-UNLISTED"))


class M0InstrumentLocks(unittest.TestCase):
    """M0 任一失败=INCONCLUSIVE 仪器缺陷,不上第二枪;逐条双锚。"""

    def test_m0_failure_path_no_second_shot(self):
        # 失败页必须 rc3 + INCONCLUSIVE + 明细行,且无 branch 判读行
        rc, log = evaluate_cli(PAGES / "45-neg-pair-c7-no-c8.bin")
        self.assertEqual(rc, 3)
        self.assertTrue(last_status(log).startswith("INCONCLUSIVE"))
        self.assertIn("no second boot shot", log)
        self.assertIn("M0-5", log)
        self.assertNotIn("branch: H1-PINNED", log)
        # 正例:补回 C8 即绿
        raw = patch(raw_of("45-neg-pair-c7-no-c8"), {0xC8: BP})
        rc, log = evaluate_bytes_cli(raw)
        self.assertEqual(rc, 0)
        self.assertEqual(last_status(log), "H1-PINNED")

    def test_cursor_value_sets_each_slot(self):
        cases = {
            "40-neg-c5-illegal": {0xC5: 4},
            "41-neg-c6-illegal": {0xC6: 0x11F},
            "42-neg-cb-illegal": {0xCB: 6},
            "43-neg-cc-illegal": {0xCC: 2},
            "44-neg-cd-illegal": {0xCD: 0},
        }
        for name, fix in cases.items():
            with self.subTest(page=name):
                rc, log = evaluate_cli(PAGES / f"{name}.bin")
                self.assertEqual(rc, 3)
                self.assertIn("M0-4", log)
                raw = patch(raw_of(name), fix)
                rc, log = evaluate_bytes_cli(raw)
                self.assertEqual(rc, 0, log[-400:])

    def test_pairing_both_directions(self):
        rc, log = evaluate_cli(PAGES / "46-neg-pair-c8-no-c7.bin")
        self.assertEqual(rc, 3)
        self.assertIn("M0-5", log)
        raw = patch(raw_of("46-neg-pair-c8-no-c7"), {0xC7: 3})
        rc, _log = evaluate_bytes_cli(raw)
        self.assertEqual(rc, 0)

    def test_antimonotone_band_boundary(self):
        # done=sub+1 合法(03 页);done=sub+2 拒(47 页)
        rc, log = evaluate_cli(PAGES / "03-m3b-done-plus-one-boundary.bin")
        self.assertEqual((rc, last_status(log)), (0, "M3-B-LOST-WAKEUP"))
        rc, log = evaluate_cli(PAGES / "47-neg-done-gt-sub-plus-one.bin")
        self.assertEqual(rc, 3)
        self.assertIn("M0-6", log)

    def test_panic_page_is_m0_failure(self):
        rc, log = evaluate_cli(PAGES / "51-neg-panic.bin")
        self.assertEqual(rc, 3)
        self.assertIn("M0-2", log)

    def test_ladder_consistency_locks(self):
        # M0-7 勘正(2026-12-15,58622 裁决+criteria/RULING-M0-7-ERRATUM.md):
        # 冻结文 :49 是「0xCC∈{1,2} 而 0xCB<6」,cb!=6 系解码器转录偏离;
        # CB=7 且 CC=1 是 probe-v2 ronly 合法终态(CC=1 存于 ronly 判断前,
        # hfs_free 后 CB=7),page50 由误判负页勘正为 rc0 正例。
        for name, needle in (("48-neg-cc2-cb5", "M0-7"),
                             ("49-neg-cc3-cb5", "M0-7")):
            with self.subTest(page=name):
                rc, log = evaluate_cli(PAGES / f"{name}.bin")
                self.assertEqual(rc, 3)
                self.assertIn(needle, log)
        # ronly 合法终态正例:CC=1 CB=7(page50 勘正后语义)
        rc, log = evaluate_cli(PAGES / "50-neg-cc1-cb7.bin")
        self.assertEqual((rc, last_status(log)), (0, "M2-RONLY-SKIP-FLUSH"))
        # 窄窗正例:CC=3 CB=6 容许
        rc, log = evaluate_cli(PAGES / "30-narrow-window-cc3-cb6.bin")
        self.assertEqual((rc, last_status(log)), (0, "POST-FLUSH-HANG"))

    def test_m07_ladder12_boundary_cb6_cb7_cb5(self):
        """cb<6 边界三点红绿(内存补丁,不加新 bin):CC=1 时 CB=5 仍红
        (真仪器矛盾),CB=6 绿(原正例形态),CB=7 绿(ronly 终态)。
        修前解码器对 CB=7 误判红——本用例即 58622 裁决要求的契约红绿。"""
        base = raw_of("50-neg-cc1-cb7")
        for cb, want_rc in ((5, 3), (6, 0), (7, 0)):
            with self.subTest(cb=cb):
                rc, log = evaluate_bytes_cli(patch(base, {0xCB: cb}))
                self.assertEqual(rc, want_rc, log[-400:])
                if want_rc == 0:
                    self.assertEqual(last_status(log),
                                     "M2-RONLY-SKIP-FLUSH")
                else:
                    self.assertIn("M0-7", log)

    def test_c8_va_sanity_is_annotation_only(self):
        rc, log = evaluate_cli(PAGES / "31-c8-va-sanity-out.bin")
        self.assertEqual(rc, 0)
        self.assertIn("sanity 警告", log)
        self.assertEqual(last_status(log), "POST-FLUSH-HANG")


class M6ContradictionLocks(unittest.TestCase):
    def test_each_m6_negative_and_positive_twin(self):
        twins = {
            "52-neg-c6-8-no67": {0x67: 0x67},
            "53-neg-68-no-cursors": {0xC5: 4, 0xC6: 0x126, 0xCB: 1},
            "54-neg-cdpost-c6-5": {0xC6: 7, 0x67: 0x67},
            "55-neg-cc0-c6-5": {0xCC: 3},
            "56-neg-fsadd-fail-no68": {0x68: 0xEF000006},
            "57-neg-success-return-unawake": {0xC6: 0x11F},
        }
        for name, fix in twins.items():
            with self.subTest(page=name):
                rc, log = evaluate_cli(PAGES / f"{name}.bin")
                self.assertEqual(rc, 3, log[-400:])
                self.assertIn("M6", log)
                raw = patch(raw_of(name), fix)
                rc, log = evaluate_bytes_cli(raw)
                self.assertEqual(rc, 0, f"{name} twin: {log[-400:]}")

    def test_m6_ronly_exemption_cc1cb7_c6_5_6_7(self):
        """M6 盲区勘正(2026-12-15,58622 裁决+criteria/RULING-M6-RONLY-ERRATUM.md):
        冻结文 :101「M5 各形态均蕴含 0xCC==3」对 ronly 路径错(与 :70 同根):
        probe-v2 C6 写序 5/6/7/8 全在 vfs_mountroot 成功路径,与 hfs flush
        无关,CC==1 且 CB==7 配 C6∈{5,6,7} 是合法真实页,豁免后须达
        M2-RONLY-SKIP-FLUSH。CC==0/CC==2 配 C6∈{5,6,7} 仍真矛盾保持拦截;
        CC==3 不受影响。修前解码器(M6 锁无豁免)对三绿组合误判 rc3——
        本用例即 58622 裁决要求的契约红绿(内存补丁,不加新 bin,57 页
        主阵与 expected.tsv 零字节变化)。"""
        base = raw_of("50-neg-cc1-cb7")
        for c6 in (5, 6, 7):
            with self.subTest(case="cc1cb7-green", c6=c6):
                rc, log = evaluate_bytes_cli(patch(base, {0xC6: c6}))
                self.assertEqual(rc, 0, log[-400:])
                self.assertEqual(last_status(log), "M2-RONLY-SKIP-FLUSH")
        for cc, c6 in ((0, 5), (2, 6)):
            with self.subTest(case="still-red", cc=cc, c6=c6):
                rc, log = evaluate_bytes_cli(
                    patch(base, {0xCC: cc, 0xC6: c6}))
                self.assertEqual(rc, 3, log[-400:])
                self.assertIn("M6", log)
        with self.subTest(case="cc3-unaffected"):
            rc, log = evaluate_bytes_cli(patch(base, {0xCC: 3, 0xC6: 5}))
            self.assertEqual(rc, 0, log[-400:])
            self.assertEqual(last_status(log), "M5-IO-ATTRIBUTES")


class Bit0AndBiasDecode(unittest.TestCase):
    def test_c8_bit0_strip_and_wake_mark(self):
        rc, log = evaluate_cli(PAGES / "01-h1-pinned.bin")
        self.assertEqual(rc, 0)
        self.assertIn(f"bp={BP:#x}", log)
        self.assertIn("已醒=False", log)
        rc, log = evaluate_cli(PAGES / "04-post-flush-hang.bin")
        self.assertEqual(rc, 0)
        self.assertIn(f"bp={BP:#x}", log)
        self.assertIn("已醒=True", log)

    def test_c7_bias_readback(self):
        rc, log = evaluate_cli(PAGES / "01-h1-pinned.bin")
        self.assertEqual(rc, 0)
        self.assertIn("S3 等待次数=2", log)   # 读回 3 = 2 次等待

    def test_ca_split_and_a3_caliber(self):
        rc, log = evaluate_cli(PAGES / "01-h1-pinned.bin")
        self.assertEqual(rc, 0)
        self.assertIn("sub=12 done=9", log)
        self.assertIn("三出口全覆盖", log)


class HygieneAndFixtureIntegrity(unittest.TestCase):
    """生成器卫生检查器与落盘夹具一致性(同型 exp30b write_order 锁)。"""

    @classmethod
    def setUpClass(cls):
        gen_path = PAGES / "gen_probe_pages.py"
        spec = importlib.util.spec_from_file_location("gpp40", gen_path)
        cls.gpp = importlib.util.module_from_spec(spec)
        sys.modules["gpp40"] = cls.gpp
        spec.loader.exec_module(cls.gpp)

    def test_every_rc0_page_passes_hygiene_or_registered(self):
        checked = 0
        for entry in self.gpp.PAGES:
            if entry["rc"] != 0 or entry["name"].startswith(
                    ("61-", "62-", "63-", "64-", "65-", "66-")):
                continue
            with self.subTest(page=entry["name"]):
                v = self.gpp.hygiene_violations(entry["payload"])
                if entry["name"] in self.gpp.IMPOSSIBLE_REGISTERED:
                    self.assertTrue(v, "registered impossible page must violate")
                else:
                    self.assertEqual(v, [], f"{entry['name']}: {v}")
            checked += 1
        self.assertGreaterEqual(checked, 30)

    def test_impossible_set_is_exactly_registered(self):
        violators = set()
        for entry in self.gpp.PAGES:
            if entry["rc"] != 0 or entry["name"].startswith(
                    ("61-", "62-", "63-", "64-", "65-", "66-")):
                continue
            if self.gpp.hygiene_violations(entry["payload"]):
                violators.add(entry["name"])
        self.assertEqual(violators, self.gpp.IMPOSSIBLE_REGISTERED)

    def test_all_57_bins_are_git_tracked(self):
        """回归锁(validation 48991452054 根因):.gitignore *.bin 曾把
        57 页全部吞掉,commit 只含 5 件文本,CI fresh checkout 无页可读
        (FileNotFoundError 症状)。本锁用 git ls-files 钉每页都必须
        被跟踪;白名单 !tests/fixtures/exp40-probe-pages/*.bin 是配套
        根因修复(30b :47-48 先例)。红=任一页未跟踪,禁空集假绿。"""
        rel = "tests/fixtures/exp40-probe-pages"
        r = subprocess.run(
            ["git", "-C", str(REPO), "ls-files", "--", rel],
            capture_output=True, text=True)
        self.assertEqual(r.returncode, 0, r.stderr)
        tracked = {line for line in r.stdout.splitlines()
                   if line.endswith(".bin")}
        want = {f"{rel}/{entry['name']}.bin" for entry in self.gpp.PAGES}
        self.assertEqual(len(want), 57)
        missing = sorted(want - tracked)
        self.assertEqual(missing, [], f"未跟踪的夹具页: {missing}")

    def test_landed_bins_match_generator_payloads(self):
        for entry in self.gpp.PAGES:
            path = PAGES / f"{entry['name']}.bin"
            # fail-closed:缺页即红,禁 continue 静默跳页(48991452054
            # 教训——缺页曾让本用例空转假绿)。
            self.assertTrue(path.exists(), f"夹具页缺失: {path}")
            raw = path.read_bytes()
            for s, want in entry["payload"].items():
                got = struct.unpack_from("<Q", raw, dec.MARKER_BASE + 8 * s)[0]
                self.assertEqual(got, want, f"{entry['name']} slot {hex(s)}")

    def test_matrix_covers_all_pages(self):
        self.assertEqual(set(EXPECTED), set(MATRIX))
        self.assertEqual(len(EXPECTED), 57)


class RonlyDirectionErratumLock(unittest.TestCase):
    """P2 UNIXNU-52-RONLY-STALE-RAMDISK-DIRECTION-001 回归锁(2026-12-15)。

    RULING-M0-7-ERRATUM 已撤销「查挂载 flags 来源,单变量核对 ramdisk
    读写属性」方向(vfs_subr.c :1022 root 初挂即 MNT_RDONLY,CC==1 是
    4903 预期行为);decoder §2 行4 注记已改现行 ronly 合法路径说明,
    但 page05 生成器注记与三件再生文本当时漏改(守护五十二批终裁)。
    本组锁两件事:①四份机读文本(gen/expected.tsv/probe-matrix.tsv/
    probe-matrix.json)永不得恢复已撤销方向措辞;②三件再生文本的
    page05 note 与生成器转录逐字判等(改注记必须同笔再生,单侧改
    =红)。run-plan :224 同句属 BOUND 冻结件,照「冻结原文不回改,
    勘误以 RULING 为据」先例不在本锁范围。
    """

    RETRACTED = ("查挂载 flags 来源", "单变量核对 ramdisk 读写属性")

    def test_four_machine_texts_carry_no_retracted_direction(self):
        texts = {
            "gen_probe_pages.py":
                (PAGES / "gen_probe_pages.py").read_text(encoding="utf-8"),
            "expected.tsv":
                (PAGES / "expected.tsv").read_text(encoding="utf-8"),
            "probe-matrix.tsv":
                (PAGES / "probe-matrix.tsv").read_text(encoding="utf-8"),
            "probe-matrix.json":
                (PAGES / "probe-matrix.json").read_text(encoding="utf-8"),
        }
        for name, text in texts.items():
            for phrase in self.RETRACTED:
                with self.subTest(file=name, phrase=phrase):
                    self.assertNotIn(
                        phrase, text,
                        f"{name} 携带已撤销方向「{phrase}」"
                        "(RULING-M0-7-ERRATUM,守护 52 批 P2)")

    def test_page05_note_matches_generator_transcription(self):
        gen_path = PAGES / "gen_probe_pages.py"
        spec = importlib.util.spec_from_file_location("gpp40_ronly", gen_path)
        gpp = importlib.util.module_from_spec(spec)
        sys.modules["gpp40_ronly"] = gpp
        spec.loader.exec_module(gpp)
        entry = next(e for e in gpp.PAGES if e["name"] == "05-ronly-skip-flush")
        want = entry["note"]
        self.assertIn("RULING-M0-7-ERRATUM", want,
                      "page05 注记必须引用勘误裁决件(现行 ronly 合法路径口径)")
        self.assertEqual(EXPECTED["05-ronly-skip-flush"]["note"], want,
                         "expected.tsv page05 note 与生成器转录脱钩:改注记须同笔再生")
        self.assertEqual(MATRIX["05-ronly-skip-flush"]["note"], want,
                         "probe-matrix.json page05 note 与生成器转录脱钩")
        tsv_lines = (PAGES / "probe-matrix.tsv").read_text(
            encoding="utf-8").splitlines()
        row = next(l for l in tsv_lines if l.startswith("05-ronly-skip-flush\t"))
        self.assertEqual(row.split("\t")[-1], want,
                         "probe-matrix.tsv page05 note 与生成器转录脱钩")


class PrefixGate(unittest.TestCase):
    """回填闸:期望表全为 final 前门禁必须显式红(封闭键纪律)。

    不用 expectedFailure:那不是拒绝门。G3 prefix 回填后本组自动转绿。
    草案期本组恰 1 红是设计内占位红,与 RED/GREEN 行为锚分开计数。
    """

    def test_all_expected_rows_have_final_prefix(self):
        states = sorted({row["state"] for row in EXPECTED.values()})
        self.assertEqual(states, ["final"],
                         f"expected.tsv 仍含占位前缀状态 {states}")


class StructuralReasonAnchors(unittest.TestCase):
    """P2(审计线第三件活,2026-12-15):61-64 四负页此前仅 rc1
    等价类单锚(test_matrix_structural_rejections),页内载荷腐坏
    回落到另一条 rc1 理由时矩阵断言仍绿。本组给四页各补 stderr
    理由子串锚,锚文案自真实解码器输出实测提取(2026-12-15),
    62/63 共享同一 magic mismatch 文案系解码器现行口径,如实登记;
    两页的区分由各自 bin 的破坏位(0xF000/0x10000)与 SHA256SUMS
    钉保证,本锁不重复建位锚。"""

    def test_bad_size_reason_anchor(self):
        rc, log = evaluate_cli(PAGES / "61-neg-bad-size.bin")
        self.assertEqual(rc, 1, log[-400:])
        self.assertIn("size 69631 != 69632", log,
                      "61 页拒绝理由必须是长度校验,回落他因不得放行")

    def test_tail_magic_reason_anchor(self):
        rc, log = evaluate_cli(PAGES / "62-neg-tail-magic.bin")
        self.assertEqual(rc, 1, log[-400:])
        self.assertIn("tail/xnu magic mismatch", log,
                      "62 页拒绝理由必须是 magic 校验,回落他因不得放行")

    def test_xnu_magic_reason_anchor(self):
        rc, log = evaluate_cli(PAGES / "63-neg-xnu-magic.bin")
        self.assertEqual(rc, 1, log[-400:])
        self.assertIn("tail/xnu magic mismatch", log,
                      "63 页拒绝理由必须是 magic 校验,回落他因不得放行")

    def test_wrong_prefix_reason_anchor(self):
        rc, log = evaluate_cli(PAGES / "64-neg-wrong-prefix.bin",
                               exp40_expect_prefix("64-neg-wrong-prefix"))
        self.assertEqual(rc, 1, log[-400:])
        self.assertIn("candidate prefix 787732273eaf8d99 != 6e4dc340cd2e8f48",
                      log,
                      "64 页拒绝理由必须是前缀失配双值,回落他因不得放行")


if __name__ == "__main__":
    unittest.main(verbosity=2)