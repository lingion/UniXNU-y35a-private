#!/usr/bin/env python3
"""exp-30b PROBE-GATE 门禁测试(表驱动,仓库版)。

夹具随 tests/fixtures/exp30b-probe-pages(69 页主阵)与
tests/fixtures/exp30b-rev611-pages(77/79 附集)走,默认路径基于 __file__,
零环境变量自跑;环境变量 EXP30B_PAGES/EXP30B_DECODER/EXP30B_REV611 可覆盖。
本稿吃 69 页矩阵与 expected.tsv;
边界两侧用例在内存里按基线页补槽,落临时文件过 validate_page,夹具目录零增量。

门禁分组:
  1. 结构拒判 rc1(页长/尾 magic/0x100 magic/前缀)
  2. 保留槽 rc2(0xC0 金丝雀、旧页代 0x83)
  3. 矩阵逐页 rc + primary token + C6 辅助行 + C7 注记
  4. 判据顺序锁(C1 先于 C2-NA、C5 分支、SHORT-BOOT 只认双零)
  5. 边界两侧(rate 5000/5001、ps 0.8/1.25、rqs 0.2、ps 0.1、
     短 boot 19200000、单零 38400000、各必备槽独立置零)
  6. rev6.10 落字回归锁(样本下限、快照反单调、短 boot 先序澄清、
     未映射 prefix 无条件 rc1)

口径:设计 rev6.11(N1/N3/N4/N5/N6 修复批后)+真 prefix 9d63edf8680cdc46;
期望表随样本下限同步,
11 页(S=4999)改 INCONCLUSIVE-SAMPLE,73 页载荷升到 S=5000 仍锁
单零豁免后 C5-DISAPPEARED。矩阵 69 页 rc/token 全对。

运行: python3 -I tests/test_y35a_exp30b_gates.py(含真实 CLI 子进程,约 15-20 s)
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

REPO_ROOT = pathlib.Path(__file__).resolve().parents[1]
# 默认路径用仓库相对字面量:tests/test_y35a_workflow_path_coverage.py 的
# GATE_INPUTS 按这些字面串登记本 gate 的真实输入,改名须两处同步。
PAGES = pathlib.Path(os.environ.get(
    "EXP30B_PAGES", str(REPO_ROOT / "tests/fixtures/exp30b-probe-pages")))
DECODER = pathlib.Path(os.environ.get(
    "EXP30B_DECODER", str(REPO_ROOT / "scripts/y35a/decode_y35a_page.py")))
BASELINE = PAGES / "01-complete-c1.bin"
REV611 = pathlib.Path(os.environ.get(
    "EXP30B_REV611", str(REPO_ROOT / "tests/fixtures/exp30b-rev611-pages")))

spec = importlib.util.spec_from_file_location("decode_y35a_page", DECODER)
dec = importlib.util.module_from_spec(spec)
sys.modules["decode_y35a_page"] = dec
spec.loader.exec_module(dec)

S = 0x86
SLOT_FREQ = 19_200_000
# 契约表内 30b 前缀:默认取解码器常量;回填窗口内用 EXP30B_EXPECT_PREFIX
# 显式覆盖,落库后常量与真前缀同批同步,该覆盖即可弃用。
EXP30B_PREFIX = os.environ.get(
    "EXP30B_EXPECT_PREFIX", dec.EXP30B_KERNEL_PREFIX).lower()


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


def evaluate_bytes(raw: bytes) -> tuple[int, str, list[str], list[str]]:
    """写临时文件后走 validate_page 全链,rc 四层推导与解码器契约一致。"""
    with tempfile.NamedTemporaryFile(suffix=".bin", delete=False) as fh:
        fh.write(raw)
        tmp = pathlib.Path(fh.name)
    try:
        return evaluate_path(tmp)
    finally:
        tmp.unlink()


def page_prefix(path: pathlib.Path) -> str:
    return path.read_bytes()[0x10008:0x10010].hex()


def evaluate_cli(path: pathlib.Path,
                 expect_prefix: str = "") -> tuple[int, str]:
    """按用户真实用法跑 main(),rc 取进程退出码。

    CLI 形态:decode_y35a_page.py <baseline> <candidate> --expect-kernel-prefix <16hex>
    单页夹具把 baseline 与 candidate 指向同一文件;期望前缀默认取页内实际值。
    """
    expect_prefix = expect_prefix or page_prefix(path)
    proc = subprocess.run(
        [sys.executable, "-I", str(DECODER), str(path), str(path),
         "--expect-kernel-prefix", expect_prefix],
        capture_output=True, text=True)
    return proc.returncode, proc.stdout + proc.stderr


def evaluate_bytes_cli(raw: bytes,
                       expect_prefix: str = "") -> tuple[int, str]:
    with tempfile.NamedTemporaryFile(suffix=".bin", delete=False) as fh:
        fh.write(raw)
        tmp = pathlib.Path(fh.name)
    try:
        return evaluate_cli(tmp, expect_prefix)
    finally:
        tmp.unlink()


def evaluate_path(path: pathlib.Path,
                  expect_prefix: str = "") -> tuple[int, str, list[str], list[str]]:
    """rc 与 token 一律取真实 CLI 输出,不做内部函数近似。

    token 取最后一条 `status:` 行;rc3 形态 CLI 统一输出
    「INCONCLUSIVE (exp-30b instrumentation missing or inconsistent)」,
    与设计「fails 非空优先于 token」一致,期望表对这些页只锁 rc。
    fails/out 仅作失败诊断,从纯函数取,不参与 rc/token 判定。
    """
    rc, log = evaluate_cli(path, expect_prefix)
    token = ""
    for line in log.splitlines():
        if line.startswith("status: "):
            token = line.split(":", 1)[1].strip()
    raw = path.read_bytes()
    _t, fails, out = dec.adjudicate_exp30b(raw)
    return rc, token, fails, out


def expected_rows() -> dict[str, dict]:
    # 主阵期望表 tests/fixtures/exp30b-probe-pages/expected.tsv 是本 gate
    # 声明输入(GATE_INPUTS 登记),表驱动保证声明与实物一致。
    rows = {}
    lines = (PAGES / "expected.tsv").read_text().splitlines()
    for line in lines[1:]:
        page, rc, primary, aux, state = line.split("\t")
        rows[page] = {"rc": int(rc),
                      "primary": "" if primary == "-" else primary,
                      "aux": "" if aux == "-" else aux,
                      "state": state}
    return rows


EXPECTED = expected_rows()
MATRIX = {r["page"]: r for r in
          json.loads((PAGES / "probe-matrix.json").read_text())}


class StructureRejections(unittest.TestCase):
    """rc1:页长、尾 magic、0x100 magic、未映射前缀。"""

    def test_matrix_rejections(self):
        for name, row in EXPECTED.items():
            if row["rc"] != 1:
                continue
            with self.subTest(page=name):
                # 结构拒判必须按契约表前缀调用:49 页页内前缀是旧代白名单,
                # 用页内值会得到 rc3,测不到「前缀与契约不符」这条。
                rc, _log = evaluate_cli(PAGES / f"{name}.bin", EXP30B_PREFIX)
                self.assertEqual(rc, 1)

    def test_truncated_page(self):
        raw = raw_of("01-complete-c1")[:-8]
        rc, _log = evaluate_bytes_cli(raw)
        self.assertEqual(rc, 1)

    def test_tail_magic(self):
        raw = bytearray(raw_of("01-complete-c1"))
        raw[0xF000:0xF008] = b"XXXXXXXX"
        rc, _log = evaluate_bytes_cli(bytes(raw))
        self.assertEqual(rc, 1)

    def test_xnu_magic(self):
        raw = bytearray(raw_of("01-complete-c1"))
        raw[0x10000:0x10008] = b"XXXXXXXX"
        rc, _log = evaluate_bytes_cli(bytes(raw))
        self.assertEqual(rc, 1)

    def test_unmapped_prefix(self):
        raw = bytearray(raw_of("01-complete-c1"))
        raw[0x10008:0x10010] = bytes.fromhex("1122334455667788")
        rc, _log = evaluate_bytes_cli(bytes(raw), "1122334455667788")
        self.assertEqual(rc, 1)


class ReservedSlots(unittest.TestCase):
    def test_matrix_reserved(self):
        for name, row in EXPECTED.items():
            if row["rc"] != 2:
                continue
            with self.subTest(page=name):
                rc, _log = evaluate_cli(PAGES / f"{name}.bin")
                _rc, token, _f, _o = evaluate_path(PAGES / f"{name}.bin")
                self.assertEqual((rc, token), (2, "RESERVED_SLOT_VIOLATION"))

    def test_empty_reserved_flag_cannot_launder_matrix_violations(self):
        # N4 rev6.11: an explicit empty/blank/malformed list is rejected at
        # the argument layer (rc 1, single stderr line). It must never
        # behave like "no reserved set" and let a canary-violating page
        # reach the verdict layer (rc 2 / rc 0). Three assertions per
        # shape, all required: exact rc1 (not merely nonzero), no verdict
        # or branch line on stdout, stderr exactly one line (a Traceback
        # regression is multi-line and would slip past a substring check).
        cases = (("40-neg-canary-c0", "9d63edf8680cdc46"),
                 ("41-neg-old-contract-0x83", "eb1c6a3fe29ec73c"))
        for page, prefix in cases:
            path = PAGES / f"{page}.bin"
            base = subprocess.run(
                [sys.executable, "-I", str(DECODER), str(path), str(path),
                 "--expect-kernel-prefix", prefix],
                capture_output=True, text=True)
            self.assertEqual(base.returncode, 2,
                             f"{page}: omitted flag must stay rc2")
            self.assertIn("status: RESERVED_SLOT_VIOLATION", base.stdout)
            for bad, expected in (("", "empty --reserved-slots list"),
                                  ("   ", "empty --reserved-slots list"),
                                  (",", "malformed slot entry: ''")):
                with self.subTest(page=page, flag=bad):
                    r = subprocess.run(
                        [sys.executable, "-I", str(DECODER), str(path),
                         str(path), "--expect-kernel-prefix", prefix,
                         "--reserved-slots", bad],
                        capture_output=True, text=True)
                    self.assertEqual(r.returncode, 1)
                    self.assertNotIn("status:", r.stdout)
                    self.assertNotIn("branch:", r.stdout)
                    self.assertIn(expected, r.stderr)
                    lines = [l for l in r.stderr.splitlines() if l.strip()]
                    self.assertEqual(len(lines), 1)


class MatrixPages(unittest.TestCase):
    """69 页逐页锁 rc、primary token、C6 辅助行、C7 注记。"""

    def test_rc_and_primary_token(self):
        for name, row in EXPECTED.items():
            if row["rc"] in (1, 2) or row["primary"] == "":
                continue
            with self.subTest(page=name):
                rc, _log = evaluate_cli(PAGES / f"{name}.bin")
                _rc, token, fails, _o = evaluate_path(PAGES / f"{name}.bin")
                self.assertEqual(rc, row["rc"], f"{name} fails={fails}")
                self.assertEqual(token, row["primary"])

    def test_rc3_pages_lock_real_cli_exit(self):
        # primary 为空的 rc3 页同样逐页过真实 CLI,不吃「跳过」的便宜。
        for name, row in EXPECTED.items():
            if row["rc"] != 3:
                continue
            with self.subTest(page=name):
                rc, token, fails, _o = evaluate_path(PAGES / f"{name}.bin")
                self.assertEqual(rc, 3)
                self.assertTrue(token.startswith("INCONCLUSIVE"), token)
                self.assertTrue(fails, f"{name} 缺失败明细")

    def test_aux_lines(self):
        for name, row in EXPECTED.items():
            if not row["aux"].startswith("C6-"):
                continue
            with self.subTest(page=name, aux=row["aux"]):
                _rc, _t, _f, out = evaluate_path(PAGES / f"{name}.bin")
                self.assertIn(row["aux"], out)

    def test_c7_notes(self):
        for name, row in EXPECTED.items():
            if not row["aux"].startswith("C7-"):
                continue
            with self.subTest(page=name, aux=row["aux"]):
                _rc, _t, _f, out = evaluate_path(PAGES / f"{name}.bin")
                c7 = [o for o in out if o.startswith("C7:")]
                if "CROSS-WINDOW" in row["aux"]:
                    self.assertTrue(c7, f"{name} 缺跨窗注记 out={out}")
                else:
                    self.assertFalse(c7, f"{name} 单窗出现跨窗注记 out={out}")


class PrefixGate(unittest.TestCase):
    """回填闸:期望表全为 final 前,门禁必须显式红(设计 §4 键封闭条款)。

    不用 expectedFailure:那不是拒绝门,进程照样 exit 0,占位期会被记绿。
    prefix 回填后本组自动转绿,无需改测试。
    """

    def test_all_expected_rows_have_final_prefix(self):
        states = sorted({row["state"] for row in EXPECTED.values()})
        self.assertEqual(states, ["final"],
                         f"expect.tsv 仍含占位前缀状态 {states}")


class OrderLocks(unittest.TestCase):
    def test_c1_before_c2na(self):
        rc, token, _f, _o = evaluate_path(PAGES / "70-c1-rqn-zero.bin")
        self.assertEqual((rc, token), (0, "C1"))

    def test_c5_duration_shortened_not_swallowed(self):
        rc, token, _f, _o = evaluate_path(
            PAGES / "20-c5-duration-shortened.bin")
        self.assertEqual((rc, token), (0, "C5-DURATION-SHORTENED"))

    def test_single_zero_exempt_then_c5(self):
        rc, token, _f, _o = evaluate_path(
            PAGES / "73-single-zero-exempt-c5.bin")
        self.assertEqual((rc, token), (0, "C5-DISAPPEARED"))

    def test_short_boot_double_zero_only(self):
        rc, token, _f, _o = evaluate_path(PAGES / "25-short-boot.bin")
        self.assertEqual((rc, token), (0, "INCONCLUSIVE-SHORT-BOOT"))
        _rc, token, _f, _o = evaluate_path(
            PAGES / "55-short-boot-single-zero.bin")
        self.assertNotEqual(token, "INCONCLUSIVE-SHORT-BOOT")


def criteria_page(**slots: int) -> bytes:
    return patch(BASELINE.read_bytes(), slots)


class Boundaries(unittest.TestCase):
    """判据门限两侧:一侧命中、另一侧换路。"""

    def test_rate_window_5000_rejects_storm(self):
        # rate_window = 0x69-(0xC4-1),0xC4=17 -> 基值 16
        rc, token, _t, _o = evaluate_bytes(criteria_page(**{"0x69": 5016}))
        self.assertEqual((rc, token), (0, "INCONCLUSIVE-UNLISTED"))

    def test_rate_window_5001_keeps_storm(self):
        rc, token, _f, _o = evaluate_bytes(criteria_page(**{"0x69": 5017}))
        self.assertEqual((rc, token), (0, "C1"))

    def test_ps_above_1_25_moves_to_c1m(self):
        # S=50016,P=62526 -> ps=1.25005,n_lt/n_dec=0.9,rqs=0.99968
        rc, token, _f, _o = evaluate_bytes(criteria_page(**{"0x87": 62526}))
        self.assertEqual((rc, token), (0, "C1-M"))

    def test_rqs_0_2_boundary_on_c2(self):
        base = {"0x86": 50006, "0x62": 50006, "0x87": 50001,
                "0xBD": 50001, "0x69": 50000, "0x6A": 50006}
        rc, token, _f, _o = evaluate_bytes(criteria_page(**base, **{"0xBC": 10001}))
        self.assertEqual((rc, token), (0, "C2"))
        rc, token, _f, _o = evaluate_bytes(criteria_page(**base, **{"0xBC": 10007}))
        self.assertEqual((rc, token), (0, "INCONCLUSIVE-UNLISTED"))

    def test_ps_0_1_boundary_on_c3(self):
        base = {"0x86": 50016, "0x62": 50016, "0x83": 45000,
                "0x84": 2500, "0x85": 2500}
        rc, token, _f, _o = evaluate_bytes(criteria_page(**base, **{"0x87": 5001}))
        self.assertEqual((rc, token), (0, "C3"))
        rc, token, _f, _o = evaluate_bytes(criteria_page(**base, **{"0x87": 5006}))
        self.assertEqual((rc, token), (0, "INCONCLUSIVE-ATTRIBUTION"))

    def test_short_boot_exact_19200000(self):
        start = 321125219981
        base = {"0x69": 0, "0x6A": 0, "0x88": start}
        rc, token, _f, _o = evaluate_bytes(
            criteria_page(**base, **{"0x8E": start + SLOT_FREQ - 1}))
        self.assertEqual((rc, token), (0, "INCONCLUSIVE-SHORT-BOOT"))
        # 恰 1 s:落入双零非合法形态,判仪器缺失
        rc, token, fails, _o = evaluate_bytes(
            criteria_page(**base, **{"0x8E": start + SLOT_FREQ}))
        self.assertEqual(rc, 3)
        self.assertTrue(fails)

    def test_single_zero_exact_38400000(self):
        start = 321125219981
        base = {"0x69": 5000, "0x6A": 0, "0x88": start, "0xC4": 17}
        rc, token, fails, _o = evaluate_bytes(
            criteria_page(**base, **{"0x8E": start + 2 * SLOT_FREQ - 1}))
        self.assertEqual(rc, 0)
        self.assertEqual(fails, [])
        rc, token, fails, _o = evaluate_bytes(
            criteria_page(**base, **{"0x8E": start + 2 * SLOT_FREQ}))
        self.assertEqual(rc, 3)
        self.assertTrue(fails)

    def test_required_slots_zero_individually(self):
        cases = {"0xBD": "RQn", "0xBE": "rtcPop", "0xBF": "CNTP_CVAL",
                 "0xC1": "CNTPCT", "0x25": "CTL", "0x26": "deadline"}
        for slot_name in cases:
            s = int(slot_name, 16)
            with self.subTest(slot=slot_name):
                rc, _t, fails, _o = evaluate_bytes(criteria_page(**{slot_name: 0}))
                self.assertEqual(rc, 3)
                self.assertTrue(any(f"0x{s:02X}" in f for f in fails),
                                f"{slot_name} 缺失败明细 fails={fails}")

    def test_c4_zero_with_69_nonzero(self):
        rc, _t, fails, _o = evaluate_bytes(criteria_page(**{"0xC4": 0}))
        self.assertEqual(rc, 3)
        self.assertTrue(fails)


class DesignRulings(unittest.TestCase):
    """rev6.10 落字后的回归锁:审计 v2 六条实证缺口已由实现链吸收。"""

    def test_c5_needs_sample_floor(self):
        # rev6.10: C5 与 C1-M/C2/C3/C4 统一 S>=5000,不足归 INCONCLUSIVE-SAMPLE。
        page = criteria_page(**{"0x86": 4000, "0x62": 4000, "0x83": 3600,
                                "0x84": 200, "0x85": 200, "0x87": 51,
                                "0xBC": 21, "0xBD": 201, "0x69": 3900,
                                "0x6A": 3900})
        rc, token, fails, _o = evaluate_bytes(page)
        self.assertEqual((rc, token, fails),
                         (0, "INCONCLUSIVE-SAMPLE", []))

    def test_counter_regression_flagged(self):
        # rev6.10: 0x69/0x6A 均为累积快照,0x6A<0x69 判自洽失败 rc3,
        # 禁走「第二秒证据不可用」退化侧。
        page = criteria_page(**{"0x86": 50000, "0x62": 50000, "0x83": 100,
                                "0x84": 49900, "0x85": 0, "0x87": 301,
                                "0xBC": 301, "0xBD": 2, "0x69": 5000,
                                "0x6A": 4000, "0x4D": 2, "0x4E": 2, "0x4F": 2,
                                "0x8E": 321125219981 + 2 * SLOT_FREQ})
        rc, _t, fails, _o = evaluate_bytes(page)
        self.assertEqual(rc, 3)
        self.assertTrue(any("0x6A" in f and "0x69" in f for f in fails), fails)

    def test_short_boot_w0_still_requires_completeness(self):
        # rev6.10 先序澄清:SHORT-BOOT 只先于旧七槽口径的快照缺失判定,
        # 不豁免 30b 自身齐全性;双零短窗页缺 0x4D 仍 rc3。
        start = 321125219981
        page = criteria_page(**{"0x69": 0, "0x6A": 0, "0x88": start,
                                "0x8E": start + 1000, "0x4D": 0})
        rc, token, fails, _o = evaluate_bytes(page)
        self.assertEqual(rc, 3)
        self.assertTrue(any("0x4D" in f for f in fails), fails)
        self.assertNotEqual(token, "INCONCLUSIVE-SHORT-BOOT")

    def test_w0_with_nonzero_snapshots_is_rc3(self):
        # 非双零形态走齐全性路径,0x4D=0 必须落 rc3
        rc, _t, fails, _o = evaluate_bytes(criteria_page(**{"0x4D": 0}))
        self.assertEqual(rc, 3)
        self.assertTrue(any("0x4D" in f for f in fails), fails)

    def test_unmapped_prefix_missing_slot_is_rc1(self):
        # rev6.10: 契约表外 prefix 一律 rc1,不以旧七槽齐全为前置。
        raw = bytearray(raw_of("01-complete-c1"))
        raw[0x10008:0x10010] = bytes.fromhex("1122334455667788")
        raw = bytearray(patch(bytes(raw), {0xBD: 0}))
        rc, _log = evaluate_bytes_cli(bytes(raw), "1122334455667788")
        self.assertEqual(rc, 1)


class CrossSlotInvariants(unittest.TestCase):
    """同域交叉核对(rev6.11 候选,先红留痕)。

    设计 §3 时钟域标注:0xBE/0x26/0x8E/0x88/0x89/0x69/0x6A=abstime 域,
    0xBF/0xC1=CNTPCT 域,跨域差分禁入判据(rev4 M1)。已撤销三条:
    74(0xC1>=0x88)跨域;76(W<=CNTPCT 跨度)跨域且 W 可同 tick 多次进入;
    75(0xBE>=0x8E)有两条合法反例——tick 上下文 panic 落在 0x8E 写后、
    0xBE 写前(风暴期毫秒级窗口),以及 0xBE 的实参取值与槽写入之间可嵌套
    tick,外层旧值覆盖嵌套新值。已落字并实现(解码器 rev6.11 块在位):
    0x6A<=0x86:0x69/0x6A 均为全 boot 累积快照,与 0x69<=S(已落字)
    同族,第二秒快照不得超过全程 tick 计数;前提 cpus=1。
    """

    def test_second_window_snapshot_within_sample_count(self):
        # 0x6A 为第二秒累积快照,不得超过总 tick 计数 0x86(同 0x69<=S 族)。
        page = criteria_page(**{"0x69": 4000, "0x6A": 60000})
        rc, _t, fails, _o = evaluate_bytes(page)
        self.assertEqual(rc, 3)
        self.assertTrue(any("0x6A" in f for f in fails), fails)

    def test_second_window_snapshot_equal_is_legal(self):
        # 闭区间边界:0x6A==0x86 合法(第二秒窗无新 tick 时快照值等于全程计数)。
        # 此条现在就是绿的,作用是防实现把 > 写成 >= 误杀合法页。
        raw = raw_of("01-complete-c1")
        page = patch(raw, {"0x69": 4000, "0x6A": slot(raw, 0x86)})
        rc, token, fails, _o = evaluate_bytes(page)
        self.assertEqual(rc, 0, fails)
        self.assertFalse(any("0x6A" in f for f in fails), fails)

    def test_boundary_page_artifact_79(self):
        # 落盘版等号边界页(rev611-pages/79):现行 rc0,条款 A 实现后仍须 rc0。
        # 目录存在时直接吃页文件;搬库后走内存构造,两处口径同源。
        artifact = REV611 / "79-boundary-6a-equals-samples.bin"
        if artifact.exists():
            rc, token, fails, _o = evaluate_path(artifact, EXP30B_PREFIX)
        else:
            raw = raw_of("01-complete-c1")
            rc, token, fails, _o = evaluate_bytes(
                patch(raw, {"0x69": 4000, "0x6A": slot(raw, 0x86)}))
        self.assertEqual(rc, 0, fails)
        self.assertFalse(any("0x6A" in f for f in fails), fails)

    def test_rev611_expected_table_matches_artifacts(self):
        # 附集期望表逐行驱动:77 负例 rc3+0x6A 失败行、79 边界 rc0 无 0x6A。
        # 期望表 tests/fixtures/exp30b-rev611-pages/expected.tsv 是本 gate
        # 声明输入(GATE_INPUTS 登记),表驱动保证声明与实物一致。
        lines = (REV611 / "expected.tsv").read_text().splitlines()
        self.assertEqual(lines[0].split("\t"), ["page", "exp_rc", "note"])
        self.assertEqual(len(lines) - 1, 2)
        for line in lines[1:]:
            name, exp_rc, _note = line.split("\t")
            with self.subTest(page=name):
                rc, _token, fails, _o = evaluate_path(
                    REV611 / f"{name}.bin", EXP30B_PREFIX)
                self.assertEqual(rc, int(exp_rc), fails)
                if int(exp_rc) == 3:
                    self.assertTrue(any("0x6A" in f for f in fails), fails)
                else:
                    self.assertFalse(any("0x6A" in f for f in fails), fails)


if __name__ == "__main__":
    unittest.main(verbosity=2)