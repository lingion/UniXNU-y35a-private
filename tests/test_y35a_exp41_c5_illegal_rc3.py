"""c5==3 非法现场 rc3 回归锁(C5 越闸修复成对批落库版)。

锁的对象:0xC5==3 家族里,exp40 的 M0 完备性与 M6 矛盾锁必须先于 SR-* 阶梯
生效(DESIGN :69 前置条款,真源
evidence/device-runs/Y35A-EXP-20261213-41/DESIGN.md「前置:身份四验+M0 沿用
exp40 口径」)。任何一条 exp40 M0/M6 失败都必须让 c5==3 现场落到
INCONCLUSIVE-INSTRUMENT(main 层 rc3,无第二次开机窗口),SR-* 阶梯只允许在
仪器完备的页上发言。:533-535 四新槽全零专属分支自带 fails,先于本闸,零改动。

RED 锚跑法:EXP41_DECODER=<修前解码器 sha b797612a… 副本> 再跑本文件,
I1..I4 四用例必须 RED(L1 恒 GREEN);GREEN=HEAD 解码器五用例全过。
交付原件 sha256=0f802e90d458c691beef3d1b7dbe7f38eb57b3889ac3ce6b8b76e06cc3de6fa8
(5434 B,五用例 CLI 形态);本文件为同语义 pytest 落库形态。
"""

from __future__ import annotations

import importlib.util
import os
import pathlib
import struct
import sys

import pytest

sys.dont_write_bytecode = True

ROOT = pathlib.Path(__file__).resolve().parent.parent
DECODER = pathlib.Path(os.environ.get(
    "EXP41_DECODER", str(ROOT / "scripts/y35a/decode_y35a_page.py")))

spec = importlib.util.spec_from_file_location("decode_y35a_page", DECODER)
dec = importlib.util.module_from_spec(spec)
sys.modules["decode_y35a_page"] = dec
spec.loader.exec_module(dec)

PAGE_SIZE = 69632
MARKER_BASE = 0xF000
PREFIX_OFFSET = 0x10008
EXP41_PREFIX_HEX = "468a4f48f01ea4e2"

# exp41 四游标全部合法、exp40 M0/M6 全部通过的最小现场：
# CE=1 在场、CF/D1 落内核映像 VA 窗口、D0=1（阶段 1 已写）、C6=2。
BASE_SLOTS = {
    0xC5: 3,
    0xCE: 1,
    0xCF: 0xFFFFFFF000001000,
    0xD0: 1,
    0xD1: 0xFFFFFFF000002000,
    0xC6: 2,
    0x67: 1,
}


def build_page(slots):
    page = bytearray(PAGE_SIZE)
    page[0x100:0x108] = b"Y35ACIN2"
    page[0xF000:0xF008] = b"Y35ATL06"
    page[0x10000:0x10008] = b"Y35AXNU2"
    page[PREFIX_OFFSET:PREFIX_OFFSET + 8] = bytes.fromhex(EXP41_PREFIX_HEX)
    for slot, value in slots.items():
        struct.pack_into("<Q", page, MARKER_BASE + 8 * slot, value)
    return bytes(page)


def merge(overrides):
    slots = dict(BASE_SLOTS)
    slots.update(overrides)
    return slots


CASES = [
    {
        "id": "L1",
        "name": "合法 c5==3 基线仍由 SR-* 阶梯判读",
        "slots": merge({}),
        "expect_branch": "SR-LOCK-WAIT",
        "expect_fails_empty": True,
        "expect_token_substr": None,
    },
    {
        "id": "I1",
        "name": "M0-4 0xCC=4 越出阶梯合法值集",
        "slots": merge({0xCC: 4}),
        "expect_branch": "INCONCLUSIVE-INSTRUMENT",
        "expect_fails_empty": False,
        "expect_token_substr": "M0-4",
    },
    {
        "id": "I2",
        "name": "M0-7 0xCC==3 而 0xCB==0 阶梯矛盾",
        "slots": merge({0xCC: 3, 0xCB: 0}),
        "expect_branch": "INCONCLUSIVE-INSTRUMENT",
        "expect_fails_empty": False,
        "expect_token_substr": "M0-7",
    },
    {
        "id": "I3",
        "name": "M6 0xCC==0 小于 3 而 0xC6==7 尾段矛盾",
        "slots": merge({0xC6: 7}),
        "expect_branch": "INCONCLUSIVE-INSTRUMENT",
        "expect_fails_empty": False,
        "expect_token_substr": "M6",
    },
    {
        "id": "I4",
        "name": "M6 0xC6==8 而 0x67==0 成功返回与里程碑矛盾",
        "slots": merge({0xC6: 8, 0x67: 0}),
        "expect_branch": "INCONCLUSIVE-INSTRUMENT",
        "expect_fails_empty": False,
        "expect_token_substr": "M6",
    },
]



@pytest.mark.parametrize("case", CASES, ids=[c["id"] for c in CASES])
def test_exp41_c5_illegal_scene_rc3(case):
    raw = build_page(case["slots"])
    branch, fails, lines = dec.adjudicate_exp41(raw)
    assert branch == case["expect_branch"], (
        "branch 期望 %s 实得 %s(out=%s)" % (case["expect_branch"], branch, lines[:2]))
    if case["expect_fails_empty"]:
        assert not fails, "合法现场 fails 应为空,实得 %s" % fails[:2]
    else:
        assert fails, "非法现场被 SR-* 阶梯吞掉(fails 空,越闸回归)"
        if case["expect_token_substr"]:
            assert any(case["expect_token_substr"] in f for f in fails), (
                "fails 期望含 %s 实得 %s" % (case["expect_token_substr"], fails[:3]))


def test_c5_gate_prefix_scope_pinned():
    """越闸修复范围锁:四新槽全零专属分支(:533-535 语义)先于 exp40 前置闸,
    SR-NOT-EFFECTIVE 自带 fails;exp40 M0 缺陷叠加时仍先落专属分支。"""
    raw = build_page({0xC5: 3, 0xCE: 0, 0xCF: 0, 0xD0: 0, 0xD1: 0,
                      0xC6: 2, 0x67: 1, 0xCC: 4})
    branch, fails, _ = dec.adjudicate_exp41(raw)
    assert branch == "SR-NOT-EFFECTIVE"
    assert fails and "仪器未生效" in fails[0]
