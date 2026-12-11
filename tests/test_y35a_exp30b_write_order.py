#!/usr/bin/env python3
"""exp-30b 七页裁决批:机械写序卫生断言(storage audit torque 表落规)。

裁决输入:LOG 2026-12-11 21:38 节七页跨窗物理冲突(33/52/53/54/57/71/72),
torque 表原文见 storage 审计报告 657-671 行,逐行对照实读记录在
/tmp/exp30b-helper/linked-gate-30b-replay-checklist.md §10.11。
物理前提从插桩补丁源码实证(非设计文字复述):
  - native-y35a-exp30b-instrumentation-v1.patch:等待入口四 store 发布协议
    0x88=0 失效 -> 0x4D 递增 -> 0xC3=读回 0x86 加 1 -> 0x88=起点发布;
    0xC3 每次等待入口覆盖,值=入口时刻全程计数+1。
  - native-y35a-exp30-instrumentation-v1.patch:WINDOW 宏 y35a_delta =
    now - y35a_win[0x88](当前窗起点),0x69/0x6A write-once 快照分别在
    delta>=19200000/38400000 触发,0x4E/0x4F 同分支记当前 0x4D,
    0xC4 同拍复制 0xC3;0x8E 每 tick 写 mach_absolute_time()。
  - 0x86 TICK 纯自增(cpus=1),快照与基值都是它的同拍读。
由此推出写序不变量(write_order_violations 机械检查,W1-W10):
  W1 快照窗号不大于 W;W2 快照在场性与窗号读回一致;
  W3 双快照在场时首快照窗号不大于第二快照窗号(write-once 触发序);
  W4 F<W 且第二快照在场:第二窗入口晚于第二快照,C3>=0x6A+1;
  W5 E<W 且首快照在场:C3>=0x69+1;
  W6 W>=2 且 F==W 且第二快照在场:第二快照在当前窗内触发,
     0x8E-0x88>=38400000(torque 裁决域=跨窗页,W=1 同型几何残余另行登记);
  W7 E==W 且首快照在场:0x8E-0x88>=19200000;
  W8 E==W 且首快照在场:0xC4 与 0xC3 同窗同值(同拍复制);
  W9 基值不超全程计数:C3<=0x86+1;W10 同拍基值不超快照:C4-1<=0x69。
刻意物理不可能页(23/24 负分母降级 robustness 锁)显式登记豁免,
豁免页不得声称物理可实现;rc!=0 负例由解码器拒判,不在本断言定义域。
已知残余(不在七页裁决域,登记待下轮裁决):W=1 默认几何页 0x6A>0 而
0x8E-0x88 约 1.001 s,第二快照按 WINDOW 宏需窗长>=2 s;rc0 合法期望页
恰 41 页(01-22/26-32/34/50/58/59/60/64-70,三方独立复算相等);成员
谓词精确形=W==1 且 0x6A>0 且 rc==0 且 0<0x8E-0x88<38400000(窗为正
不可省:23/24 两登记不可能页 0x6A>0 且 rc0 通过前两级,靠窗为负
-1000 被剔,43 到 41 剔的正是这两页;只写「窗<2s」或「扣两不可能
页」都会算出 43,18778 04:51 回执指出,我从提交态载荷分阶段复算
判等后采纳);该矛盾
对 W=1 判据惰性(C5 单窗用 rate_mixed,不用第二秒增量,second_rate 只进
W>=2 分支),不动这批冻结字节;未来若把第二秒证据下放单窗,须扩 W6 到
W=1 或生成期拒绝,否则判据会静默落在物理不可能页上。
恒等式两条件分列(18778 复核收窄):F<W 时 C3-1>=0x6A(W4);E<W 时
C3-1>=0x69(W5);单凭 E<W 推不出 >=0x6A(反例 W=2/E=1/F=2 末窗入口可落
两快照之间)。53 页几何 E=F=1<W=2 两句同时成立,正压低不可构造;
单等待窗模型下不存在非下溢正压低形态。

运行: python3 -I -m pytest tests/test_y35a_exp30b_write_order.py -q
"""
from __future__ import annotations

import importlib.util
import pathlib
import struct
import sys
import unittest

REPO_ROOT = pathlib.Path(__file__).resolve().parents[1]
# Repository inputs this gate reads (declared in GATE_INPUTS of
# tests/test_y35a_workflow_path_coverage.py; the full literals must stay
# present so the declaration-to-source assertion keeps holding):
#   tests/fixtures/exp30b-probe-pages/gen_probe_pages.py  (checker + PAGES)
#   tests/fixtures/exp30b-probe-pages/33-c7-cross-window.bin  (landed bins,
#   one anchor per adjudicated page; the sweep reads every PAGES entry)
FIXTURE = REPO_ROOT / "tests/fixtures/exp30b-probe-pages"
GEN_PATH = FIXTURE / "gen_probe_pages.py"

spec = importlib.util.spec_from_file_location("gpp_write_order", GEN_PATH)
gpp = importlib.util.module_from_spec(spec)
sys.modules["gpp_write_order"] = gpp
spec.loader.exec_module(gpp)


def slots_of(name: str) -> dict:
    raw = (FIXTURE / f"{name}.bin").read_bytes()
    out = {}
    for s in list(gpp.NEW_SLOTS) + list(gpp.OLD_SLOTS) + [
            0x86, 0x88, 0x8E, 0x89, 0xA2, 0x68, 0xBA, 0xC0]:
        out[s] = struct.unpack_from("<Q", raw, gpp.MARKER_BASE + 8 * s)[0]
    return out


# 裁决前旧载荷(torque 表指认值,torque-compare.py 已逐字段实证相等)。
# 这些形态物理不可能,检查器必须拒绝;它们是 RED 锚,禁随生成器修复改绿。
OLD_VIOLATING_PAYLOADS = {
    "33": dict(W=2, E=1, F=1, s69=50000, s6A=50006, C3=17, C4=17,
               S=50016, start=321125219981, end=321144439214),
    "52": dict(W=2, E=1, F=1, s69=51000, s6A=61000, C3=60001, C4=1001,
               S=61000, start=321125219981, end=321125219981 + 19200000),
    "53": dict(W=2, E=1, F=1, s69=61000, s6A=62000, C3=20001, C4=1001,
               S=62000, start=321125219981, end=321125219981 + 19200000),
    "54": dict(W=2, E=2, F=2, s69=50000, s6A=50006, C3=17, C4=17,
               S=50016, start=321125219981, end=321144439214),
    "57": dict(W=2, E=2, F=2, s69=4000, s6A=4200, C3=17, C4=17,
               S=5000, start=321125219981, end=321125219981 + 19200000),
    "71": dict(W=2, E=1, F=1, s69=4016, s6A=54016, C3=17, C4=17,
               S=54100, start=321125219981, end=321144439214),
    "72": dict(W=2, E=1, F=0, s69=4016, s6A=0, C3=17, C4=17,
               S=5000, start=321125219981, end=321125219981 + 19200000),
    # 连带项:59 页 E==W 而 C4!=C3(16 vs 17),同窗基值复制不可能不等
    "59": dict(W=1, E=1, F=1, s69=64, s6A=100, C3=17, C4=16,
               S=50016, start=321125219981, end=321144439214),
}


def to_slots(d: dict) -> dict:
    return {0x4D: d["W"], 0x4E: d["E"], 0x4F: d["F"], 0x69: d["s69"],
            0x6A: d["s6A"], 0xC3: d["C3"], 0xC4: d["C4"], 0x86: d["S"],
            0x88: d["start"], 0x8E: d["end"]}


class WriteOrderCheckerRejectsOldForms(unittest.TestCase):
    """RED 锚:torque 表指认的旧形态必须被检查器逐页拒绝。"""

    def test_checker_exists(self):
        self.assertTrue(hasattr(gpp, "write_order_violations"),
                        "generator must export write_order_violations")

    def test_old_seven_plus_59_are_rejected(self):
        for name, d in OLD_VIOLATING_PAYLOADS.items():
            with self.subTest(page=name):
                v = gpp.write_order_violations(to_slots(d))
                self.assertTrue(v, f"old page {name} form must be rejected")

    def test_53_positive_suppression_is_physically_impossible(self):
        # 裁决要点:E<W 时第二窗入口晚于首快照,C3-1>=0x69 恒成立,
        # 「0x69-0xC3 为正但压低」形态在 cpus=1 单调计数下不可构造。
        # 任何声称正压低的载荷(0<C3-1<0x69 且 E<W)必被拒。
        d = dict(OLD_VIOLATING_PAYLOADS["53"])
        d["C3"] = 30001   # 0x69-(C3-1)=31000 正压低,但 C3<0x6A+1
        self.assertTrue(gpp.write_order_violations(to_slots(d)))

    def test_fixed_forms_are_accepted(self):
        # 裁决后新几何(与重生页一致)必须零违例
        fixed = {
            "33": dict(OLD_VIOLATING_PAYLOADS["33"], C3=50007),
            "52": dict(OLD_VIOLATING_PAYLOADS["52"], C3=61001),
            "53": dict(OLD_VIOLATING_PAYLOADS["53"], C3=62001),
            "54": dict(OLD_VIOLATING_PAYLOADS["54"],
                       end=321125219981 + 38419233),
            "57": dict(OLD_VIOLATING_PAYLOADS["57"],
                       end=321125219981 + 38400000),
            "71": dict(OLD_VIOLATING_PAYLOADS["71"], C3=54017),
            "72": dict(OLD_VIOLATING_PAYLOADS["72"], C3=4017),
            "59": dict(OLD_VIOLATING_PAYLOADS["59"], C4=17),
        }
        for name, d in fixed.items():
            with self.subTest(page=name):
                self.assertEqual(gpp.write_order_violations(to_slots(d)), [],
                                 f"fixed page {name} form must pass")


class FixtureMatrixSweep(unittest.TestCase):
    """机械普查:全部 rc0 30b 夹具页过检查器,豁免集显式闭集。"""

    # 刻意物理不可能页:负分母降级 robustness 锁(0x8E<0x88 而 W=1 且
    # 首快照在场),解码器必须降级不崩;它们不声称物理可实现。
    IMPOSSIBLE_REGISTERED = {"23-neg-denominator-c5", "24-neg-denominator-storm"}

    def test_every_rc0_fixture_page_passes_or_is_registered(self):
        checked = 0
        for entry in gpp.PAGES:
            if entry["rc"] != 0:
                continue
            if entry["name"].startswith(("41-", "46-", "47-", "48-", "49-")):
                continue   # 旧页代/结构负例,非 30b 契约
            name = entry["name"]
            with self.subTest(page=name):
                v = gpp.write_order_violations(entry["payload"])
                if name in self.IMPOSSIBLE_REGISTERED:
                    self.assertTrue(v, "registered impossible page must violate")
                else:
                    self.assertEqual(v, [], f"{name}: {v}")
            checked += 1
        self.assertGreaterEqual(checked, 50)

    def test_impossible_set_is_exactly_registered(self):
        violators = set()
        for entry in gpp.PAGES:
            if entry["rc"] != 0 or entry["name"].startswith(
                    ("41-", "46-", "47-", "48-", "49-")):
                continue
            if gpp.write_order_violations(entry["payload"]):
                violators.add(entry["name"])
        self.assertEqual(violators, self.IMPOSSIBLE_REGISTERED)

    def test_landed_fixture_bytes_match_generator_payloads(self):
        # 落库 bin 的槽值与生成器载荷逐槽相等(重生批后冻结锚)
        for entry in gpp.PAGES:
            name = entry["name"]
            path = FIXTURE / f"{name}.bin"
            if not path.exists():
                continue
            raw = path.read_bytes()
            for s, want in entry["payload"].items():
                got = struct.unpack_from("<Q", raw, gpp.MARKER_BASE + 8 * s)[0]
                self.assertEqual(got, want, f"{name} slot {hex(s)}")


if __name__ == "__main__":
    unittest.main()