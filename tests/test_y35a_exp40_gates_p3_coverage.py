#!/usr/bin/env python3
"""三 P3 覆盖强度批草案锁(58622 台账 67.91 第五节①②③,离线草案)。

真源: tests/test_y35a_exp40_gates.py(内容 sha fbf3693a…)。本批对象是
gates 契约;落库 tree e5808320 内 tests/test_y35a_exp40_boot_capture.py
之 blob 为 880dfb450555886d08eda1f522849ca415e8020f(boot_capture 契约,
git ls-tree 实证;旧注 9f37bb0d 不可解析,已按真实 blob 重钉)。本文件
只加契约锁,不改任何 boot/capture/decoder 实现;母本 gates 文件零触碰。

三项缺口与对应锁(台账原文行号指 gates 文件):
  ① :174-181 prefix 负控只查 16hex 格式+非 30B,未钉实测值
     6e4dc340cd2e8f48 —— 另一合法格式错误常量可过。
     锁: P3Gap1PrefixPin.test_exp40_prefix_constant_pins_measured_value
  ② :330-333 控制组3 只 assertNotEqual H1-PINNED 不锁精确终态;
     :385-400 test_cursor_value_sets_each_slot 五非法值负例只查
     rc3+assertIn M0-4、修复后只查 rc0;
     :402-408 test_pairing_both_directions C8 无 C7 修复只查 rc0;
     :410-416 test_antimonotone_band_boundary 只查 rc3+assertIn M0-6
     —— 三段均为错误替代终态可过(三独立用例,行号已实读核对)。
     锁: P3Gap2ExactTerminalStates 三用例
  ③ :289-300 rc3 行只查 INCONCLUSIVE 前缀不绑详细 reason;
     :539-548 payload 只比声明槽未锁未声明槽;
     :550-552 matrix/expected 只比键集合+57 数。
     锁: P3Gap3CrossFileFieldLocks 三用例

红绿口径: 每用例控制组拒+正例绿双锚。RED 红因必须是症状句(断言消息),
禁环境错;红控用 sha 钉死的对抗性变异体(解码器行为变异/夹具字段变异),
禁 HEAD 相对基线。修前解码器 e0a70104(ed87aad^)整体缺 exp40 导出,
对本批锁只能产生收集期 AttributeError 环境错,故本批红控不用它,
改用逐点行为变异体(sha 见 REPORT.md 与 HASH_MANIFEST)。

运行:
  GREEN: python3 -m pytest -q -p no:cacheprovider tests/test_y35a_exp40_gates_p3_coverage.py
  RED:   EXP40_DECODER=<变异解码器副本> 或 EXP40_PAGES=<变异夹具目录> 同上

仓内输入锚(GATE_INPUTS 声明驱动,照母本 G4 注释锚先例;实际读取经母本
test_y35a_exp40_gates 导入的 dec/PAGES/EXPECTED/MATRIX 与本文件 BASELINE):
#   scripts/y35a/decode_y35a_page.py
#   tests/fixtures/exp40-probe-pages/expected.tsv
#   tests/fixtures/exp40-probe-pages/probe-matrix.json
#   tests/fixtures/exp40-probe-pages/gen_probe_pages.py
#   tests/fixtures/exp40-probe-pages/SHA256SUMS
#   evidence/device-runs/Y35A-EXP-20261210-31/captures/candidate-page.bin
#   evidence/device-runs/Y35A-EXP-20261212-40/exp40-binding.json
"""
from __future__ import annotations

import hashlib
import importlib.util
import json
import pathlib
import re
import struct
import sys
import unittest

from test_y35a_exp40_gates import (
    EXPECTED, MATRIX, PAGES, REPO, dec, evaluate_cli, evaluate_bytes_cli,
    last_status, patch, raw_of,
)

# 台账 67.91 ①: 实测前缀唯一真值(package run 48968635211 kernel.macho
# sha256 6e4dc340cd2e8f48386b2aa9402de063f7fc46b5f4433acc191df271fc5a0639
# 前 16 hex,exp40-binding.json kernel_prefix 同值)。
PINNED_PREFIX40 = "6e4dc340cd2e8f48"
FORBIDDEN_30B = "9d63edf8680cdc46"
# 冻结 exp-31 基线页(未声明槽的唯一字节真源,sha 钉死禁漂移)。
BASELINE = (REPO / "evidence/device-runs/Y35A-EXP-20261210-31"
            / "captures/candidate-page.bin")
BASELINE_SHA = ("526471c47decd36e2a81750f10d0b5c8f64083411e800273580afdb33c98fcbf")
MARKER_BASE = 0xF000
FAIL_LINE_PREFIX = "exp40 completeness/contradiction failure: "
RC3_STATUS = ("INCONCLUSIVE (exp-40 instrument defect or contradiction; "
              "M0 failure = no second boot shot)")
# SHA256SUMS 硬锁真源(域 2 静默跳过漏洞修复):57 常量与文件 sha 均从
# 冻结 exp40 binding 实读核对后钉死(2026-12-13 沙盒实物核对:
# probe_pages.main_matrix_pages==57,main_matrix_sha256sums_file_sha256
# ==2841b41c…,SHA256SUMS 实算 sha 同值),禁凭台账抄写。
BINDING40 = (REPO / "evidence/device-runs/Y35A-EXP-20261212-40"
             / "exp40-binding.json")
MAIN_MATRIX_PAGES = 57
SUMS_FILE_SHA256 = (
    "2841b41cfa6bef2c59abd74f5cec19b34a01fe1643ff97374b096736742f2f32")
SUMS_LINE_RE = re.compile(r"[0-9a-f]{64}  \S+\.bin")


def _slot(raw: bytes, s: int) -> int:
    return struct.unpack_from("<Q", raw, MARKER_BASE + 8 * s)[0]


def _fail_reasons(log: str) -> list[str]:
    return [line[len(FAIL_LINE_PREFIX):]
            for line in log.splitlines() if line.startswith(FAIL_LINE_PREFIX)]


def _reason_id(reason: str) -> str:
    return reason.split(":", 1)[0].strip()


def _locked_sums(case: unittest.TestCase) -> dict[str, str]:
    """SHA256SUMS 四道硬锁(在场/非空/恰 57 行且逐行格式/文件 sha 判等)。

    漏洞修复:原 test_matrix_expected_landed_fields_all_equal 用
    ``if sums_path.exists()`` 包裹解析且无 else 断言——SHA256SUMS
    缺失或空文件时 57 页三源交叉校验被静默跳过,测试照样绿。
    本函数把静默跳过改成硬断言:缺失/空/行数漂移/内容漂移任一发生
    即以症状句红,禁 skip 禁静默;返回 sums 供三源交叉必然执行。
    """
    sums_path = PAGES / "SHA256SUMS"
    case.assertTrue(
        sums_path.exists(),
        f"SHA256SUMS missing: {sums_path} 必须在场——缺失不得静默跳过"
        f"57 页三源交叉校验(域 2 静默跳过漏洞)")
    data = sums_path.read_bytes()
    case.assertGreater(
        len(data), 0,
        f"SHA256SUMS empty: {sums_path} 字节数必须>0——空文件不得"
        f"静默跳过三源交叉校验")
    lines = data.decode("utf-8").splitlines()
    case.assertGreater(len(lines), 0,
                       "SHA256SUMS 行数必须为正,空内容不得放行")
    binding = json.loads(BINDING40.read_text(encoding="utf-8"))
    pages_pin = binding["probe_pages"]["main_matrix_pages"]
    case.assertEqual(
        pages_pin, MAIN_MATRIX_PAGES,
        f"binding probe_pages.main_matrix_pages={pages_pin} 与钉死常量 "
        f"{MAIN_MATRIX_PAGES} 不符:57 真源漂移必须先对账再改锁")
    case.assertEqual(
        len(lines), MAIN_MATRIX_PAGES,
        f"SHA256SUMS line count {len(lines)} != {MAIN_MATRIX_PAGES}: "
        f"行数必须恰 {MAIN_MATRIX_PAGES}(binding main_matrix_pages 真源),"
        f"缺行/多行都不得放行")
    for i, line in enumerate(lines, 1):
        case.assertIsNotNone(
            SUMS_LINE_RE.fullmatch(line),
            f"SHA256SUMS 第 {i} 行格式非法: {line!r},"
            f"必须形如「64hex  文件名.bin」")
    file_sha = hashlib.sha256(data).hexdigest()
    binding_sha = binding["probe_pages"]["main_matrix_sha256sums_file_sha256"]
    case.assertEqual(
        file_sha, binding_sha,
        f"SHA256SUMS sha256 mismatch: 实算 {file_sha} != binding "
        f"main_matrix_sha256sums_file_sha256 {binding_sha}:内容漂移不得放行")
    case.assertEqual(
        file_sha, SUMS_FILE_SHA256,
        f"SHA256SUMS sha256 {file_sha} 与钉死常量 {SUMS_FILE_SHA256} "
        f"不符:文件内容漂移不得放行")
    sums: dict[str, str] = {}
    for line in lines:
        sha, fname = line.split()
        sums[fname.removesuffix(".bin")] = sha
    return sums


class P3Gap1PrefixPin(unittest.TestCase):
    """①prefix 负控钉实测值:合法格式错误常量必须拒,实测常量必须绿。"""

    def test_exp40_prefix_constant_pins_measured_value(self):
        prefix = dec.EXP40_KERNEL_PREFIX
        self.assertEqual(
            prefix, PINNED_PREFIX40,
            f"EXP40_KERNEL_PREFIX 必须钉实测值 {PINNED_PREFIX40},"
            f"实际 {prefix!r}:另一合法格式常量不得替代 G3 实测回填")
        self.assertNotEqual(prefix, FORBIDDEN_30B)
        self.assertIn(PINNED_PREFIX40, dec.PAGE_CONTRACTS,
                      "契约表键必须经实测常量单点定义")
        # 行为双锚:实测前缀正例绿;合法格式但错误的期望前缀控制组拒。
        rc, log = evaluate_cli(PAGES / "01-h1-pinned.bin", PINNED_PREFIX40)
        self.assertEqual((rc, last_status(log)), (0, "H1-PINNED"),
                         f"实测前缀正例必须绿: {log[-400:]}")
        wrong = "6e4dc340cd2e8f49"  # 合法 16hex、非 30B、非实测值
        rc, log = evaluate_cli(PAGES / "01-h1-pinned.bin", wrong)
        self.assertEqual(rc, 1, "合法格式错误期望前缀必须 rc1 拒")
        self.assertIn("prefix", log)


class P3Gap2ExactTerminalStates(unittest.TestCase):
    """②部分修复锁精确终态:错误替代终态(仍 rc0/仍非 H1)必须拒。"""

    def test_row1_control3_exact_terminal_m2_buf_wait(self):
        # 正例锚:原页 H1 三条件联合仍绿。
        rc, log = evaluate_cli(PAGES / "01-h1-pinned.bin")
        self.assertEqual((rc, last_status(log)), (0, "H1-PINNED"))
        # 控制组3:CA 停滞但 CC=0 → 精确终态 M2-BUF-WAIT(cc=0 未醒分支,
        # CB=3 交叉注记),sub-done=3>=2 走 M3-a;只查「非 H1」会放行
        # INCONCLUSIVE-UNLISTED 等错误替代终态。
        raw = patch(raw_of("01-h1-pinned"), {0xCC: 0, 0xCB: 3})
        rc, log = evaluate_bytes_cli(raw)
        self.assertEqual(
            (rc, last_status(log)), (0, "M2-BUF-WAIT"),
            f"控制组3 精确终态必须是 (0, M2-BUF-WAIT),"
            f"实际 ({rc}, {last_status(log)!r}):错误替代终态不得放行")
        self.assertIn("M3-a", log, "sub-done=3>=2 必须走 M3-a 注记")

    # 五非法值:负例锁槽位专属 M0-4 明细行+精确 rc3 状态行,
    # 修复后锁精确终态 (0, H1-PINNED)(五页修复后均还原 H1 载荷)。
    ILLEGAL_CASES = {
        "40-neg-c5-illegal": ({0xC5: 4}, "M0-4: 0xC5=0x5"),
        "41-neg-c6-illegal": ({0xC6: 0x11F}, "M0-4: 0xC6=0x9"),
        "42-neg-cb-illegal": ({0xCB: 6}, "M0-4: 0xCB=0x8"),
        "43-neg-cc-illegal": ({0xCC: 2}, "M0-4: 0xCC=0x4"),
        "44-neg-cd-illegal": ({0xCD: 0}, "M0-4: 0xCD=0x3"),
    }

    def test_five_illegal_repairs_exact_terminal_h1(self):
        for name, (fix, needle) in self.ILLEGAL_CASES.items():
            with self.subTest(page=name):
                rc, log = evaluate_cli(PAGES / f"{name}.bin")
                self.assertEqual(rc, 3, f"{name}: {log[-400:]}")
                self.assertEqual(
                    last_status(log), RC3_STATUS,
                    f"{name} rc3 状态行必须是精确仪器缺陷句,"
                    f"实际 {last_status(log)!r}")
                self.assertIn(
                    needle, log,
                    f"{name} 失败明细必须绑定本槽位({needle}),"
                    f"泛 M0-4 token 不得放行错槽明细")
                raw = patch(raw_of(name), fix)
                rc, log = evaluate_bytes_cli(raw)
                self.assertEqual(
                    (rc, last_status(log)), (0, "H1-PINNED"),
                    f"{name} 修复后精确终态必须是 (0, H1-PINNED),"
                    f"实际 ({rc}, {last_status(log)!r}):只查 rc0 会放行"
                    f"错误替代终态")

    def test_c8_no_c7_repair_exact_terminal_h1(self):
        # 负例锚:46 页 C7=0 而 C8 非零,精确明细+精确状态行。
        rc, log = evaluate_cli(PAGES / "46-neg-pair-c8-no-c7.bin")
        self.assertEqual(rc, 3)
        self.assertEqual(last_status(log), RC3_STATUS)
        self.assertIn("M0-5: 0xC7==0 而 0xC8 非零", log)
        # 修复:补回 C7=3 还原 H1 载荷,精确终态 (0, H1-PINNED)。
        raw = patch(raw_of("46-neg-pair-c8-no-c7"), {0xC7: 3})
        rc, log = evaluate_bytes_cli(raw)
        self.assertEqual(
            (rc, last_status(log)), (0, "H1-PINNED"),
            f"C8 无 C7 修复后精确终态必须是 (0, H1-PINNED),"
            f"实际 ({rc}, {last_status(log)!r})")


class P3Gap3CrossFileFieldLocks(unittest.TestCase):
    """③跨文件字段全锁:reason 绑 note、未声明槽绑冻结基线、
    matrix/expected/落盘字节逐字段判等。"""

    @classmethod
    def setUpClass(cls):
        spec = importlib.util.spec_from_file_location(
            "gpp40_p3", PAGES / "gen_probe_pages.py")
        cls.gpp = importlib.util.module_from_spec(spec)
        sys.modules["gpp40_p3"] = cls.gpp
        spec.loader.exec_module(cls.gpp)
        cls.base_raw = BASELINE.read_bytes()
        assert hashlib.sha256(cls.base_raw).hexdigest() == BASELINE_SHA, \
            "冻结 exp-31 基线页 sha 漂移"

    def test_rc3_reason_lines_bound_to_expected_notes(self):
        # 正例锚:rc0 页不得有任何失败明细行。
        rc, log = evaluate_cli(PAGES / "01-h1-pinned.bin")
        self.assertEqual((rc, last_status(log)), (0, "H1-PINNED"))
        self.assertEqual(_fail_reasons(log), [],
                         "rc0 页不得携带失败明细行")
        checked = 0
        for name, row in EXPECTED.items():
            if row["rc"] != 3:
                continue
            with self.subTest(page=name):
                rc, log = evaluate_cli(PAGES / f"{name}.bin")
                self.assertEqual(rc, 3, f"{name}: {log[-400:]}")
                self.assertEqual(
                    last_status(log), RC3_STATUS,
                    f"{name} rc3 状态行必须精确判等,前缀匹配不够")
                reasons = _fail_reasons(log)
                self.assertTrue(reasons, f"{name} 必须有明细失败行")
                note_ids = row["note"].split(":", 1)[0].split("/")
                fired = {_reason_id(r) for r in reasons}
                self.assertIn(
                    note_ids[0], fired,
                    f"{name} expected.tsv 登记的主 reason {note_ids[0]} "
                    f"未出现在实际明细 {sorted(fired)}:reason 与契约表脱钩")
                # 全集判等真源=生成器独立判据转录(与解码器互为交叉验证);
                # expected.tsv note 只登记主 reason(42 页 M0-4 连带 M0-7
                # 属登记口径,note 非全集),故全集锁向生成器,不向 note。
                entry = next(e for e in self.gpp.PAGES if e["name"] == name)
                want_ids = {_reason_id(f.replace(" ", ": ", 1))
                            for f in self.gpp.m0_m6_failures(entry["payload"])}
                if name.startswith("51-"):
                    # panic 由渲染器注入文本触发(生成器 classify 口径:
                    # panic handled by the renderer flag),不在 payload 判据里。
                    want_ids.add("M0-2")
                self.assertEqual(
                    fired, want_ids,
                    f"{name} 实际失败 reason 集 {sorted(fired)} 与判据转录 "
                    f"{sorted(want_ids)} 不符:漏报或多报失败原因都不得放行")
            checked += 1
        self.assertEqual(checked, 17,
                         "rc3 页数必须恰 17(M0-7 勘正 2026-12-15:page50 "
                         "CB=7/CC=1 系 ronly 合法终态改判 rc0,67.91 分布 "
                         "18->17,RULING-M0-7-ERRATUM)")

    def test_landed_bins_lock_undeclared_slots_against_frozen_baseline(self):
        # 全槽锁:声明槽=payload 值,未声明槽=冻结基线值。
        # 只比声明槽会放行未声明槽漂移(仪器几何被悄悄改写)。
        for entry in self.gpp.PAGES:
            name = entry["name"]
            path = PAGES / f"{name}.bin"
            self.assertTrue(path.exists(), f"夹具页缺失: {path}")
            raw = path.read_bytes()
            payload = entry["payload"]
            with self.subTest(page=name):
                for s in range(0x01, 0x100):
                    want = payload.get(s, _slot(self.base_raw, s))
                    got = _slot(raw, s)
                    kind = "声明槽" if s in payload else "未声明槽"
                    self.assertEqual(
                        got, want,
                        f"{name} {kind} {hex(s)} 漂移:期望 {want:#x} "
                        f"实际 {got:#x}(未声明槽真源=冻结基线 526471c4)")

    def test_matrix_expected_landed_fields_all_equal(self):
        self.assertEqual(set(EXPECTED), set(MATRIX))
        self.assertEqual(len(EXPECTED), 57)
        # 域 2 修复:四道硬锁先行,三源交叉在锁后必然执行,
        # 原 if exists 静默跳过路径已移除。
        sums = _locked_sums(self)
        for name, row in EXPECTED.items():
            with self.subTest(page=name):
                m = MATRIX[name]
                self.assertEqual(
                    m["rc"], row["rc"],
                    f"{name} matrix.rc={m['rc']} 与 expected.rc={row['rc']} 不符")
                want_branch = row["primary"] if row["primary"] else "-"
                self.assertEqual(
                    m["branch"], want_branch,
                    f"{name} matrix.branch={m['branch']!r} 与 expected "
                    f"primary={want_branch!r} 不符")
                self.assertEqual(m["note"], row["note"],
                                 f"{name} matrix.note 与 expected 注记不符")
                self.assertEqual(m["prefix_state"], row["state"],
                                 f"{name} prefix_state 跨文件不符")
                self.assertEqual(m["prefix_state"], "final")
                raw = (PAGES / f"{name}.bin").read_bytes()
                sha = hashlib.sha256(raw).hexdigest()
                self.assertEqual(
                    m["sha256"], sha,
                    f"{name} matrix.sha256 与落盘字节不符:键集合相等"
                    f"掩盖不了字段漂移")
                self.assertEqual(m["size"], len(raw),
                                 f"{name} matrix.size 与落盘长度不符")
                self.assertEqual(
                    m["page_prefix"], raw[0x10008:0x10010].hex(),
                    f"{name} matrix.page_prefix 与页内前缀不符")
                self.assertEqual(sums.get(name), sha,
                                 f"{name} SHA256SUMS 与落盘字节不符")


class P3Gap4SumsHardLocks(unittest.TestCase):
    """④SHA256SUMS 硬锁(域 2 静默跳过漏洞修复):在场/非空/恰 57 行
    且逐行格式/文件 sha 判等四道锁,每锁独立用例,RED 症状句直出。
    三源交叉逻辑由 P3Gap3 用例在 _locked_sums 之后必然执行。"""

    def test_sums_present_hard_lock(self):
        sums_path = PAGES / "SHA256SUMS"
        self.assertTrue(
            sums_path.exists(),
            f"SHA256SUMS missing: {sums_path} 必须在场——缺失不得静默跳过"
            f"57 页三源交叉校验(域 2 静默跳过漏洞)")

    def test_sums_nonempty_hard_lock(self):
        sums_path = PAGES / "SHA256SUMS"
        self.assertTrue(sums_path.exists(),
                        f"SHA256SUMS missing: {sums_path}")
        data = sums_path.read_bytes()
        self.assertGreater(
            len(data), 0,
            f"SHA256SUMS empty: {sums_path} 字节数必须>0——空文件不得"
            f"静默跳过三源交叉校验")
        self.assertGreater(len(data.decode("utf-8").splitlines()), 0,
                           "SHA256SUMS 行数必须为正,空内容不得放行")

    def test_sums_exactly_57_lines_well_formed(self):
        sums_path = PAGES / "SHA256SUMS"
        self.assertTrue(sums_path.exists(),
                        f"SHA256SUMS missing: {sums_path}")
        lines = sums_path.read_bytes().decode("utf-8").splitlines()
        binding = json.loads(BINDING40.read_text(encoding="utf-8"))
        pages_pin = binding["probe_pages"]["main_matrix_pages"]
        self.assertEqual(
            pages_pin, MAIN_MATRIX_PAGES,
            f"binding probe_pages.main_matrix_pages={pages_pin} 与钉死常量 "
            f"{MAIN_MATRIX_PAGES} 不符:57 真源漂移必须先对账再改锁")
        self.assertEqual(
            len(lines), MAIN_MATRIX_PAGES,
            f"SHA256SUMS line count {len(lines)} != {MAIN_MATRIX_PAGES}: "
            f"行数必须恰 {MAIN_MATRIX_PAGES}(binding main_matrix_pages 真源),"
            f"缺行/多行都不得放行")
        for i, line in enumerate(lines, 1):
            self.assertIsNotNone(
                SUMS_LINE_RE.fullmatch(line),
                f"SHA256SUMS 第 {i} 行格式非法: {line!r},"
                f"必须形如「64hex  文件名.bin」")

    def test_sums_file_sha256_equals_binding_pin(self):
        sums_path = PAGES / "SHA256SUMS"
        self.assertTrue(sums_path.exists(),
                        f"SHA256SUMS missing: {sums_path}")
        file_sha = hashlib.sha256(sums_path.read_bytes()).hexdigest()
        binding = json.loads(BINDING40.read_text(encoding="utf-8"))
        binding_sha = binding["probe_pages"]["main_matrix_sha256sums_file_sha256"]
        self.assertEqual(
            file_sha, binding_sha,
            f"SHA256SUMS sha256 mismatch: 实算 {file_sha} != binding "
            f"main_matrix_sha256sums_file_sha256 {binding_sha}:内容漂移不得放行")
        self.assertEqual(
            file_sha, SUMS_FILE_SHA256,
            f"SHA256SUMS sha256 {file_sha} 与钉死常量 {SUMS_FILE_SHA256} "
            f"不符:文件内容漂移不得放行")


class P3Gap5RonlyExemptionLock(unittest.TestCase):
    """b92 P3(RULING-M6-RONLY-ERRATUM,763dc104):生成器 :351
    cc==1 且 cb==7 ronly 终态豁免的直接分类契约。豁免只对 CC=1 且
    CB=7 成立;同形 CC=0/2 或 CB=6 仍须报 M6 m5-implies。
    红控=删豁免变异生成器(EXP40_PAGES 注入,scaffold 留
    offline-scratch,sha 见批 C1 commit verify 行);删豁免或扩义
    本类必红。"""

    @classmethod
    def setUpClass(cls):
        spec = importlib.util.spec_from_file_location(
            "gpp40_ronly", PAGES / "gen_probe_pages.py")
        cls.gpp = importlib.util.module_from_spec(spec)
        sys.modules["gpp40_ronly"] = cls.gpp
        spec.loader.exec_module(cls.gpp)

    def _payload(self, cb, cc, c6=5):
        return self.gpp.base40({0xC5: 4, 0xC6: c6, 0xC7: 0, 0xC8: 0,
                                0xCA: 0, 0xCB: cb, 0xCC: cc, 0xCD: 0})

    def test_page50_ronly_terminal_exempted_rc0_real_cli(self):
        # 实页锚:50-neg-cc1-cb7(C6=0x120 复合成功尾)豁免成立,
        # 生成器判据与真实 CLI 两端一致。
        entry = next(e for e in self.gpp.PAGES
                     if e["name"] == "50-neg-cc1-cb7")
        self.assertNotIn("M6 m5-implies",
                         self.gpp.m0_m6_failures(entry["payload"]),
                         "CC=1 且 CB=7 ronly 终态被误报 M6 m5-implies")
        self.assertEqual(self.gpp.classify(entry["payload"]),
                         (0, "M2-RONLY-SKIP-FLUSH"))
        rc, log = evaluate_cli(PAGES / "50-neg-cc1-cb7.bin")
        self.assertEqual((rc, last_status(log)),
                         (0, "M2-RONLY-SKIP-FLUSH"), log[-400:])

    def test_synthetic_cc1_cb7_plain_c6_exempted(self):
        # 合成正例:平槽 C6=5(非复合尾)同获豁免,证豁免不依赖
        # 0x120 复合值,只依赖 CC/CB 终态组合。
        p = self._payload(cb=7, cc=1)
        self.assertEqual(self.gpp.m0_m6_failures(p), [],
                         "CC=1 CB=7 C6=5 合法 ronly 终态不得报任何失败")
        self.assertEqual(self.gpp.classify(p), (0, "M2-RONLY-SKIP-FLUSH"))

    def test_cc1_cb6_same_shape_not_exempted(self):
        # 反例:CB=6(flush 中,未到 ronly 终态)不豁免。
        p = self._payload(cb=6, cc=1)
        self.assertIn("M6 m5-implies", self.gpp.m0_m6_failures(p),
                      "CB=6 不得享 ronly 终态豁免")
        self.assertEqual(self.gpp.classify(p),
                         (3, "INCONCLUSIVE-INSTRUMENT"))

    def test_cc0_cb7_same_shape_not_exempted(self):
        # 反例:CC=0 未进 flush 判定,豁免不得扩到 CC=0。
        p = self._payload(cb=7, cc=0)
        self.assertIn("M6 m5-implies", self.gpp.m0_m6_failures(p),
                      "CC=0 不得享 ronly 终态豁免")
        self.assertEqual(self.gpp.classify(p),
                         (3, "INCONCLUSIVE-INSTRUMENT"))

    def test_cc2_cb7_same_shape_not_exempted(self):
        # 反例:CC=2 flush 已调未返回,豁免不得扩到 CC=2。
        p = self._payload(cb=7, cc=2)
        self.assertIn("M6 m5-implies", self.gpp.m0_m6_failures(p),
                      "CC=2 不得享 ronly 终态豁免")
        self.assertEqual(self.gpp.classify(p),
                         (3, "INCONCLUSIVE-INSTRUMENT"))

    def test_cc1_cb8_upper_bound_not_exempted(self):
        # 反 E(审计线对抗复核 2f1849df 逃逸一):cb 上界扩义
        # (cb >= 7)会让 CB=8 骗过豁免少报 M6 m5-implies,
        # rc 由 M0-4 CB 兜住仍 3,记录面漂移。本锚锁失败项文本。
        p = self._payload(cb=8, cc=1)
        self.assertIn("M6 m5-implies", self.gpp.m0_m6_failures(p),
                      "CB=8 不得享 ronly 终态豁免,失败项不得少报")
        self.assertEqual(self.gpp.classify(p),
                         (3, "INCONCLUSIVE-INSTRUMENT"))

    def test_c6_zero_cc0_gap_segment_stays_rc0(self):
        # 反 F(逃逸二,真 rc 漂移):删 c6 in (5,6,7) 门限会把
        # M1 段零失败页(c6=0, cc=0)整段抬成 rc3 并多报 M6。
        # 本锚锁 M1-GAP-SEGMENT-A 零失败口径。
        p = self._payload(cb=0, cc=0, c6=0)
        self.assertEqual(self.gpp.m0_m6_failures(p), [],
                         "M1 段零失败页不得被 M6 门限扩义误报")
        self.assertEqual(self.gpp.classify(p), (0, "M1-GAP-SEGMENT-A"))

    def test_cc1_cb7_c6_6_exempted(self):
        # 反 G(逃逸三,真 rc 漂移):豁免再钉 c6==5 会把 c6=6
        # 的合法 ronly 终态翻成 rc3。本锚锁 c6=6 豁免成立。
        p = self._payload(cb=7, cc=1, c6=6)
        self.assertEqual(self.gpp.m0_m6_failures(p), [],
                         "CC=1 CB=7 C6=6 合法 ronly 终态不得报任何失败")
        self.assertEqual(self.gpp.classify(p), (0, "M2-RONLY-SKIP-FLUSH"))

    def test_cc1_cb7_c6_7_exempted(self):
        # 反 G 第二例:c6=7 同锁,豁免覆盖 (5,6,7) 全区间上端。
        p = self._payload(cb=7, cc=1, c6=7)
        self.assertEqual(self.gpp.m0_m6_failures(p), [],
                         "CC=1 CB=7 C6=7 合法 ronly 终态不得报任何失败")
        self.assertEqual(self.gpp.classify(p), (0, "M2-RONLY-SKIP-FLUSH"))

    def test_cc3_cb7_c6_5_not_flagged(self):
        # 反 X1(审计线第四形态复核 96a866dc 逃逸):cc 上界扩义
        # (cc <= 3)会把 CC=3 CB=7 C6=5 的合法 M5 页多报 M6
        # m5-implies 并翻成 rc3。本锚锁失败项空集与精确终态。
        p = self._payload(cb=7, cc=3, c6=5)
        self.assertEqual(self.gpp.m0_m6_failures(p), [],
                         "CC=3 CB=7 C6=5 合法 M5 页不得被 cc 上界扩义误报")
        self.assertEqual(self.gpp.classify(p), (0, "M5-IO-ATTRIBUTES"))

    def test_cc1_cb7_c6_8_only_c6_8_failure(self):
        # 契约侧 c6-8 臂边界锁(C5 勘正:原注释称反 X2 不确——纯 X2
        # (d2104981)保留同行豁免 not(cc==1 and cb==7),本页恰落豁免
        # 内,REF==X2 均 ['M6 c6-8'],本用例对纯 X2 零区分力;红控须用
        # 补偿变异 42e19229(X2+删 c6-8 臂)。反纯 X2 的真判别点见下方
        # P1/P4 两用例)。本锚锁失败项精确单元素集。
        p = self._payload(cb=7, cc=1, c6=8)
        self.assertEqual(self.gpp.m0_m6_failures(p), ["M6 c6-8"],
                         "C6=8 只报 c6-8,m5-implies 门限不得纳入 8")
        self.assertEqual(self.gpp.classify(p),
                         (3, "INCONCLUSIVE-INSTRUMENT"))

    def test_cc0_cb0_c6_13_only_m0_4_c6(self):
        # 反 X3(逃逸 5df6473b,最重):门限写作 (c6 & 7) in (5,6,7)
        # 会让 C6=13(0xD)这类非法值页在 M0-4 C6 之外多报 M6
        # m5-implies,并波及全部复合成功尾页。本锚锁失败项精确集。
        p = self._payload(cb=0, cc=0, c6=13)
        self.assertEqual(self.gpp.m0_m6_failures(p), ["M0-4 C6"],
                         "C6=13 只报 M0-4 C6,位掩码形态门限不得放行低三位")
        self.assertEqual(self.gpp.classify(p),
                         (3, "INCONCLUSIVE-INSTRUMENT"))

    def test_c6_8_cc0_cb0_s67_nonzero_not_flagged(self):
        # P1 反纯 X2 真判别点(审计线 X2/T2 判真,C5 批):CC=0 CB=0
        # 不在豁免内,c6 门限纳入 8 会把 0x67 非零的 M2 早梯页多报
        # M6 m5-implies 并抬 rc0→3。T2(cc1/cb7)恰落豁免内零区分力,
        # 本例才是纯 X2(d2104981)的直接红控锚。_payload 不设 0x67,
        # 须 base40 直接构造。
        p = self.gpp.base40({0xC5: 4, 0xC6: 8, 0xC7: 0, 0xC8: 0,
                             0xCA: 0, 0xCB: 0, 0xCC: 0, 0xCD: 0,
                             0x67: 1})
        self.assertEqual(self.gpp.m0_m6_failures(p), [],
                         "C6=8 且 0x67 非零的 M2 早梯页不得被门限扩义误报")
        self.assertEqual(self.gpp.classify(p), (0, "M2-EARLY-LADDER"))

    def test_c6_8_cc0_cb0_s67_zero_exact_c6_8_only(self):
        # P4 孪生(0x67=0):同槽位早梯不成立,M6 c6-8 兜底 rc3。
        # 纯 X2 下本页失败项扩成双元素,精确列表锁直接分辨;与 P1
        # 成对锁住 0x67 两侧。
        p = self.gpp.base40({0xC5: 4, 0xC6: 8, 0xC7: 0, 0xC8: 0,
                             0xCA: 0, 0xCB: 0, 0xCC: 0, 0xCD: 0,
                             0x67: 0})
        self.assertEqual(self.gpp.m0_m6_failures(p), ["M6 c6-8"],
                         "0x67=0 时 C6=8 只报 c6-8,门限扩义不得多报")
        self.assertEqual(self.gpp.classify(p),
                         (3, "INCONCLUSIVE-INSTRUMENT"))


class P3Gap6ZeroTriggerArms(unittest.TestCase):
    """hygiene 五臂与 M6 tailpass 臂的零触发补锁(P3Gap6,审计线复核
    判真+我线 E2/E8 反证勘正后定钉,2026-12-15)。

    缺口: 母本 hygiene 消费面(test_every_rc0_page_passes_hygiene_or_
    registered / test_impossible_set_is_exactly_registered)只扫 rc0
    实页,m0 短路使 rc3 负页与合成违例形态零消费——E1/E2/E4pre/E8/E9
    五臂与 m0 tailpass 臂删臂后母本全绿。本类以合成形态整表判等
    (hygiene_violations 与 m0_m6_failures 各自返回列表整体判等,禁
    assertIn;classify 只作第三锚)锁每臂触发文本与不触发边界。

    定钉勘正两处(预演实跑发现,禁凭记忆):
    - E2 负例取 0x67=1 形态,E8 判据 c6!=8 使 c6==8 恰豁免,hyg 恰
      单元素 E2(审计线原钉 {'E2','E8'} 系推演过度,已回函反证)。
    - E9 负/正例前提须 C5=4:C5=0 会连带触发 E10 遮蔽 E9 纯度。

    红控(全部预演实证,副本落 offline-scratch/exp43-fixA/p3gap6/):
    - gen 六臂逐臂 if False 整行替换(EXP40_PAGES 注入),分歧形态恰
      为对应负例:m0-tailpass→tailpass-neg;hyg-e1-cc1→e1-neg 与
      e1-neg-c6five;hyg-e2→e2-neg;hyg-e4pre→e4-neg;hyg-e8→
      tailpass-pos;hyg-e9→e9-neg。
    - tailpass 真 CLI 用例红控=解码器删臂副本(EXP40_DECODER 注入,
      sha256 6faac326312335225a59024eeaea95a832bece2e6f2c79785f4bf5781fd5be7b):
      rc 3→0,status 翻 POST-FLUSH-HANG,fail lines 清空。
    """

    @classmethod
    def setUpClass(cls):
        spec = importlib.util.spec_from_file_location(
            "gpp40_gap6", PAGES / "gen_probe_pages.py")
        cls.gpp = importlib.util.module_from_spec(spec)
        sys.modules["gpp40_gap6"] = cls.gpp
        spec.loader.exec_module(cls.gpp)

    def _payload(self, **over):
        slots = {0xC5: 4, 0xC6: 0, 0xC7: 0, 0xC8: 0, 0xCA: 0,
                 0xCB: 0, 0xCC: 0, 0xCD: 0, 0x67: 0}
        mapping = {"c5": 0xC5, "c6": 0xC6, "c7": 0xC7, "c8": 0xC8,
                   "ca": 0xCA, "cb": 0xCB, "cc": 0xCC, "cd": 0xCD,
                   "s67": 0x67}
        for k, v in over.items():
            slots[mapping[k]] = v
        return self.gpp.base40(slots)

    def test_tailpass_neg_exact_m6_tailpass(self):
        # 尾段全过(C6=7 CD=2 族)而 0x67=0:恰报 M6 tailpass 单元素,
        # rc3;hygiene 干净(CD post 要求 C6∈{7,8} 已满足)。
        p = self._payload(c6=7, cb=7, cc=3, cd=2, s67=0)
        self.assertEqual(self.gpp.m0_m6_failures(p), ["M6 tailpass"],
                         "尾段全过而 0x67=0 须恰报 M6 tailpass")
        self.assertEqual(self.gpp.hygiene_violations(p), [])
        self.assertEqual(self.gpp.classify(p),
                         (3, "INCONCLUSIVE-INSTRUMENT"))

    def test_tailpass_pos_m5_tail_pass_with_e8_only(self):
        # 同形 0x67 非零:M6 解除,classify 落 M5-TAIL-PASS rc0;
        # E8(0x67 蕴含 C6==8)单元素违例须纳入期望——这是契约现状,
        # 不是本批要修的缺陷,锁住防 E8 臂静默漂移。
        p = self._payload(c6=7, cb=7, cc=3, cd=2, s67=0x67)
        self.assertEqual(self.gpp.m0_m6_failures(p), [])
        self.assertEqual(
            self.gpp.hygiene_violations(p),
            ["E8: 0x67 written after vfs_mountroot return implies C6==8"],
            "M5-TAIL-PASS 页 E8 单元素违例是契约现状,删 E8 臂本例必红")
        self.assertEqual(self.gpp.classify(p), (0, "M5-TAIL-PASS"))

    def test_tailpass_neg_real_cli_decoder_mirror(self):
        # 真 CLI 半边:page27 patch(C7=0,C8=0,0x67=0)走真解码器,
        # M6 通道文本与生成器镜像一致;红控=解码器删臂(rc3→0 翻
        # POST-FLUSH-HANG),锁解码器侧而非仅生成器侧。
        raw = patch(raw_of("27-m5-tail-pass"), {0xC7: 0, 0xC8: 0, 0x67: 0})
        rc, log = evaluate_bytes_cli(raw)
        self.assertEqual(rc, 3, log[-400:])
        self.assertEqual(last_status(log),
                         "INCONCLUSIVE (exp-40 instrument defect or "
                         "contradiction; M0 failure = no second boot shot)")
        self.assertEqual(
            _fail_reasons(log),
            ["M6: 0xC6==7 且 0xCD==2 族而 0x67==0:尾段全过与里程碑矛盾"],
            "解码器 M6 tailpass 通道文本漂移或删臂本例必红")

    def test_e2_neg_exact_single_e2(self):
        # E2 负例定钉取 0x67=1:E8 判据 c6!=8,c6==8 恰豁免,hyg 恰
        # 单元素 E2(审计线 {'E2','E8'} 反证勘正);m0 干净(M2 早梯)。
        p = self._payload(c6=8, cb=0, cc=0, s67=1)
        self.assertEqual(self.gpp.m0_m6_failures(p), [])
        self.assertEqual(
            self.gpp.hygiene_violations(p),
            ["E2: C6==8 requires CB==7 and CC in {1,3}"],
            "C6=8 CB=0 CC=0 须恰报 E2 单元素,E8 不得连坐")
        self.assertEqual(self.gpp.classify(p), (0, "M2-EARLY-LADDER"))

    def test_e2_pos_clean_ronly_terminal(self):
        # E2 正例:C6=8 CB=7 CC=1 且 0x67 非零,全空,ronly 终态 rc0。
        p = self._payload(c6=8, cb=7, cc=1, s67=1)
        self.assertEqual(self.gpp.m0_m6_failures(p), [])
        self.assertEqual(self.gpp.hygiene_violations(p), [])
        self.assertEqual(self.gpp.classify(p), (0, "M2-RONLY-SKIP-FLUSH"))

    def test_e9_neg_exact_single_e9(self):
        # E9 负例:C5=4(注册完成)而 C6=0 CB=7 CC=1——mountfs 已进入
        # 却零里程碑。C5=0 形态会连带 E10 遮蔽纯度(定钉勘正)。
        p = self._payload(c5=4, c6=0, cb=7, cc=1)
        self.assertEqual(self.gpp.m0_m6_failures(p), [])
        self.assertEqual(
            self.gpp.hygiene_violations(p),
            ["E9: C6==0 implies mountfs never entered (CB==CC==0)"],
            "C6=0 而 CB/CC 非零须恰报 E9 单元素")
        self.assertEqual(self.gpp.classify(p), (0, "M1-GAP-SEGMENT-A"))

    def test_e9_pos_clean_gap_segment(self):
        # E9 正例:C5=4 C6=0 CB=0 CC=0,全空,M1-GAP-SEGMENT-A rc0。
        p = self._payload(c5=4, c6=0, cb=0, cc=0)
        self.assertEqual(self.gpp.m0_m6_failures(p), [])
        self.assertEqual(self.gpp.hygiene_violations(p), [])
        self.assertEqual(self.gpp.classify(p), (0, "M1-GAP-SEGMENT-A"))

    def test_e4_pre_neg_exact_single_e4(self):
        # E4 pre-call 臂负例:CD=1 而 C6=5(非 6),hyg 恰单元素;
        # m0 干净,classify 落 M5-IO-ATTRIBUTES(C5=4 CC=3 CB=7)。
        p = self._payload(c6=5, cb=7, cc=3, cd=1)
        self.assertEqual(self.gpp.m0_m6_failures(p), [])
        self.assertEqual(
            self.gpp.hygiene_violations(p),
            ["E4: CD==1 requires C6==6 (pre-call store)"],
            "CD=1 而 C6!=6 须恰报 E4 pre-call 单元素")
        self.assertEqual(self.gpp.classify(p), (0, "M5-IO-ATTRIBUTES"))

    def test_e1_neg_cb0_full_ladder_and_e1(self):
        # E1 负例(C6=1):hyg 恰 E1 单元素,但 m0 非空(M0-7 ladder12)
        # 须写全——m0 短路使 classify 落 rc3,禁只锁 hyg 漏 m0。
        p = self._payload(c6=1, cb=0, cc=1)
        self.assertEqual(self.gpp.m0_m6_failures(p), ["M0-7 ladder12"],
                         "E1 负例 m0 通道 M0-7 ladder12 须一并锁住")
        self.assertEqual(
            self.gpp.hygiene_violations(p),
            ["E1: CC==1 requires CB in {6,7} (ronly terminal)"])
        self.assertEqual(self.gpp.classify(p),
                         (3, "INCONCLUSIVE-INSTRUMENT"))

    def test_e1_neg_c6five_double_masking(self):
        # 互为遮蔽实证(C6=5 变体):m0 双元素 ladder12+m5-implies,
        # hyg 双元素 E1+E3。整表判等锁住两通道全部元素,任何一臂
        # 删臂或文本漂移都红。
        p = self._payload(c6=5, cb=0, cc=1)
        self.assertEqual(self.gpp.m0_m6_failures(p),
                         ["M0-7 ladder12", "M6 m5-implies"])
        self.assertEqual(
            self.gpp.hygiene_violations(p),
            ["E1: CC==1 requires CB in {6,7} (ronly terminal)",
             "E3: C6 in {5,6,7} requires CC in {1,3} and CB==7"])
        self.assertEqual(self.gpp.classify(p),
                         (3, "INCONCLUSIVE-INSTRUMENT"))

    def test_e1_pos_clean_ronly_terminal(self):
        # E1 正例:C6=5 CB=7 CC=1,全空,ronly 终态 rc0(与 P3Gap5
        # 豁免锁同形,此处以整表口径复证 E1 不触发边界)。
        p = self._payload(c6=5, cb=7, cc=1)
        self.assertEqual(self.gpp.m0_m6_failures(p), [])
        self.assertEqual(self.gpp.hygiene_violations(p), [])
        self.assertEqual(self.gpp.classify(p), (0, "M2-RONLY-SKIP-FLUSH"))


if __name__ == "__main__":
    unittest.main(verbosity=2)