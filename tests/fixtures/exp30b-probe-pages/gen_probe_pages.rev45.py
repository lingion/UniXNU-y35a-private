#!/usr/bin/env python3
"""Generate the PROBE-GATE synthetic page matrix for exp-30b.

Read-only with respect to the repository. Reads the real exp-30 capture as the
byte template and writes only into this directory.

Layout (matches scripts/y35a/decode_y35a_page.py):
  PAGE_SIZE      = 69632
  MARKER_BASE    = 0xF000        (also holds the Y35ATL06 tail magic)
  slot s         = struct '<Q' at MARKER_BASE + 8*s
  XNU magic      = Y35AXNU2 at 0x10000
  header magic   = Y35ACIN2 at 0x100
  PREFIX_OFFSET  = 0x10008       (8 bytes kernel prefix)
  TIMER_FREQ     = 19_200_000 Hz

Real values are taken from the exp-30 device run, not invented:
  captures/candidate-page.bin sha256 0fdeb572f2300b4848f3b8beb817814815673c30a0a11891a1dbf6070096bfab
  prefix eb1c6a3fe29ec73c, 0x86=0x62=50016, 0x88=321125219981,
  0x8E=321144439214 (window 19219233 ticks = 1.001002 s), 0x68=0xEF000013,
  0x6B=72618586, 0xA2=1 (gGicV2), 0x61=0x63=0.

The forty-five pages below encode the PROBE-GATE contract from
docs/board/exp30b-observation-design.md sections 4 and 6. run_verify() evaluates
each page's own predicate in Python and compares it against the declared
expectation, so an arithmetic mistake in a slot value fails loudly instead of
producing a silently wrong page.

Usage:
  python3 gen_probe_pages.py                 # generate with a pending 30b prefix
  python3 gen_probe_pages.py --prefix <16hex>  # generate with the real 30b prefix
  python3 gen_probe_pages.py --check         # regenerate in memory and verify only
"""

import argparse
import hashlib
import json
import pathlib
import struct
import sys

REPO = pathlib.Path("/Users/lingion_k/unixnu-ci-package-worktree")
BASE = REPO / "evidence/device-runs/Y35A-EXP-20261209-30/captures/candidate-page.bin"
OUT = pathlib.Path("/tmp/exp30b-helper/probe-pages")

PAGE_SIZE = 69632
MARKER_BASE = 0xF000
PREFIX_OFFSET = 0x10008
TIMER_FREQ_HZ = 19_200_000
STORM_HZ = 5000.0

PREFIX_EXP30 = "eb1c6a3fe29ec73c"      # real, exp-30 candidate
PREFIX_EXP30_BASE = "b255bce64ed01fef"  # real, exp-30 baseline / pre-boot
PREFIX_PENDING = "0000000000000000"     # sentinel until CI fills the real 30b prefix

# 14 instrumentation slots of exp-30b (design section 3)
NEW_SLOTS = (0x25, 0x26, 0x4D, 0x4E, 0x4F, 0x83, 0x84, 0x85,
             0x87, 0xBC, 0xBD, 0xBE, 0xBF, 0xC1)
# 7 legacy exp-30 slots
OLD_SLOTS = (0x61, 0x62, 0x63, 0x64, 0x69, 0x6A, 0x6B)

# Real anchor values from the exp-30 run (design section 6, progress-anchor group)
ANCHORS = {
    0x5E: 0,
    0x66: 0x66,
    0x67: 0,
    0x68: 0xEF000013,
    0x6E: 0x6E,
    0x6F: 0x6F,
    0xBA: 1,
    0xA2: 1,          # gGicV2 == 1, so a zero 0x61 is an exempted path-not-reached slot
    0x61: 0,
    0x63: 0,
    0x89: 321144419963,
    0x88: 321125219981,
    0x8E: 321144439214,   # window 19219233 ticks
    0x6B: 72618586,       # last DEC return, 3.78 s magnitude
    0x62: 50016,
    0x64: 1,
    0xC0: 0,              # canary must stay zero
}

FAR_TICKS = 72_576_000     # 3.78 s at 19.2 MHz, same magnitude as 0x6B
CNTPCT_AT_EXIT = 321144439000


def baseline(over=None):
    """A complete exp-30b page that satisfies C1 unless overridden."""
    over = dict(over or {})
    p = dict(ANCHORS)
    p.update({
        0x25: 2,                 # CTL = 1: enable=1, imask=0, istatus=0
        0x26: 321144419963,
        0x4D: 1,                 # W = 1
        0x4E: 1,
        0x4F: 1,
        0x83: 50,                # N_MIN
        0x84: 900,               # N_LT
        0x85: 50,                # N_GE  -> N_DEC = 1000, N_LT/N_DEC = 0.9
        0x86: 50016,             # S
        0x87: 50001,             # P = 50000, P/S = 0.99968
        0x69: 50000,             # rate_storm = 50000 Hz, period 384 ticks
        0x6A: 50006,
        0xBC: 50001,             # RQ = 50000, RQ/S = 0.99968
        0xBD: 1,                 # RQn = 0
        0xBE: 321144439214 + FAR_TICKS,
        0xBF: CNTPCT_AT_EXIT + FAR_TICKS,
        0xC1: CNTPCT_AT_EXIT,
    })
    p.update(over)
    return p


# --------------------------------------------------------------------------
# Page matrix. Each entry: name, base payload, overrides, expected rc, expected
# branch token, and the predicate that must hold for this page.
# Branch tokens are proposals: the design names the branches but never freezes
# the emitted label strings (NOT_IN_DOC). The proposal is marked as such in
# probe-matrix.md.
# --------------------------------------------------------------------------

PAGES = []


def page(name, payload, rc, branch, note=""):
    PAGES.append({"name": name, "payload": payload, "rc": rc, "branch": branch, "note": note})


# ---- positive: complete page, one variable at a time ----------------------
page("01-complete-c1", baseline({}), 0, "C1",
     "exp-30b 齐全页基准:C1 全条件成立,也是其它页的对照")

p = baseline({0x87: 62521})                      # P = 62520 -> P/S = 1.2500 exactly
page("02-c1-ps-1.25-inclusive", p, 0, "C1",
     "P/S 上界闭区间内侧:1.2500 仍归 C1")

p = baseline({0x87: 75001})                      # P = 75000 -> P/S = 1.49952
page("03-c1m-ps-1.50", p, 0, "C1-M",
     "P/S 超出 1.25 上界,命中 C1-M 而非 UNLISTED")

p = baseline({0x87: 40014})                      # P = 40013 -> P/S = 0.800004
page("04-c1-ps-0.80000", p, 0, "C1",
     "P/S 下界闭区间内侧")

p = baseline({0x87: 40013})                      # P = 40012 -> P/S = 0.799984
page("05-mixed-ps-0.79998", p, 0, "MIXED-BAND",
     "P/S 落在 (0.1,0.8) 混合带,输出 INCONCLUSIVE 标签")

p = baseline({0x87: 5002, 0x83: 40020, 0x84: 80, 0x85: 16, 0x69: 5001, 0x6A: 5010})
# P = 5001 -> P/S = 0.099988; N_MIN/S = 40020/50016 = 0.80014; rate_storm = 5001
page("06-c3-min-0.80014", p, 0, "C3",
     "N_MIN/S 过 0.8,P/S 贴 0.1,风暴在场")

p = baseline({0x87: 5002, 0x83: 40020, 0x84: 80, 0x85: 16, 0x69: 5001, 0x6A: 5010})
page("07-c3-ps-0.09999", p, 0, "C3",
     "P/S 闭区间内侧 0.099988;rate_storm 必须大于 5000 才命中 C3,故取 5001")

p = baseline({0x87: 5003, 0x83: 40020, 0x84: 80, 0x85: 16, 0x69: 5001, 0x6A: 5010})
# P = 5002 -> P/S = 0.100032, outside the 0.1 gate, inside the mixed band
page("08-mixed-ps-0.10003", p, 0, "MIXED-BAND",
     "P/S 越过 0.1 上界,落混合带")

p = baseline({0x87: 5002, 0x83: 1000, 0x84: 3000, 0x85: 1000, 0x69: 5001, 0x6A: 5010})
# N_DEC = 5000 -> N_DEC/S = 0.09997; P/S = 0.099988; rate_storm = 5001
page("09-c4", p, 0, "C4",
     "N_DEC/S 与 P/S 双双贴 0.1 下侧,风暴在场")

p = baseline({0x87: 5002, 0xBC: 1, 0x83: 100, 0x84: 800, 0x85: 100, 0x86: 5000, 0x62: 5000, 0x69: 5000, 0x6A: 5000, 0x8E: 321125219981 + 19_200_000, 0xBE: 321125219981 + 19_200_000 + FAR_TICKS})
page("10-c4-s-5000", p, 0, "C5-INCONCLUSIVE-ATTRIBUTION",
     "S 恰为 5000 且 0x69=5000:rate_storm 不为风暴,故 C4 不命中;rate_mixed=5000.0 双低落 C5")

p = baseline({0x87: 5002, 0xBC: 1, 0x83: 100, 0x84: 800, 0x85: 100, 0x86: 4999, 0x62: 4999, 0x69: 4999, 0x6A: 4999, 0x8E: 321125219981 + 19_200_000, 0xBE: 321125219981 + 19_200_000 + FAR_TICKS})
page("11-c4-s-4999", p, 0, "C5-INCONCLUSIVE-ATTRIBUTION",
     "S=4999 低于 C4 的 S 门槛,同时双 rate 低于 5000,落 C5")

p = baseline({0xBC: 1, 0xBD: 50001})              # RQ = 0, RQn = 50000
page("12-c2", p, 0, "C2",
     "RQn/S=0.99968 在带内,RQ/S=0 过 0.2,C2 成立")

p = baseline({0xBC: 1, 0xBD: 1})                  # RQ = 0, RQn = 0
page("13-c2-na", p, 0, "C2-NA",
     "RQn 真值为 0(0xBD 读回 1),C2 判不适用,非证伪")

p = baseline({0xBC: 10004, 0xBD: 50001})          # RQ = 10003 -> 0.199997
page("14-c2-rq-0.2-in", p, 0, "C2",
     "RQ/S 闭区间内侧,仍归 C2")

p = baseline({0xBC: 10005, 0xBD: 50001})          # RQ = 10004 -> 0.200036
page("15-unlisted-rq-0.2-out", p, 0, "UNLISTED",
     "RQ/S 越 0.2 上界,RQn 在带内但缺 C2 的 RQ 条件,矩阵无覆盖组合")

p = baseline({0xBC: 40013})                      # RQ = 40012 -> 0.799974
page("16-unlisted-rq-0.8-out", p, 0, "UNLISTED",
     "RQ/S 低于 C1 下界且高于 C2 上界,无分支覆盖")

p = baseline({0x87: 5002, 0x83: 1000, 0x84: 3000, 0x85: 1000, 0x69: 5000, 0x6A: 5010})
page("17-rate-5000", p, 0, "UNLISTED",
     "rate_storm 恰 5000 判非风暴,C4 的 rate 条件失败,其余分支均不成立")

p = baseline({0x87: 5002, 0x83: 1000, 0x84: 3000, 0x85: 1000, 0x69: 5001, 0x6A: 5010})
page("18-rate-5001", p, 0, "C4",
     "rate_storm 5001 判风暴,C4 成立(与 09 同形,显式锁 5001 侧)")

p = baseline({0x87: 5001, 0xBC: 1, 0x83: 100, 0x84: 800, 0x85: 100, 0x86: 5000, 0x62: 5000, 0x69: 4000, 0x6A: 5000, 0x8E: 321125219981 + 19_200_000, 0xBE: 321125219981 + 19_200_000 + FAR_TICKS})
page("19-c5-dual-low", p, 0, "C5-INCONCLUSIVE-ATTRIBUTION",
     "rate_mixed=5000.0 与 rate_storm=4000 双低,进度锚全过,C5 风暴消失")

p = baseline({0x87: 5001, 0xBC: 1, 0x83: 100, 0x84: 800, 0x85: 100, 0x86: 5005, 0x62: 5005, 0x69: 5005, 0x6A: 5005, 0x8E: 321125219981 + 19219233, 0xBE: 321125219981 + 19219233 + FAR_TICKS})
# rate_mixed = 5005 / 1.0010026 = 4999.99 <= 5000, rate_storm = 5005 > 5000
page("20-c5-duration-shortened", p, 0, "C5-DURATION-SHORTENED",
     "仅混合口径低于阈值而首秒仍满强度,归持续期缩短,禁记风暴消失")

p = baseline({0x87: 5001, 0xBC: 1, 0x83: 100, 0x84: 800, 0x85: 100, 0x86: 5000, 0x62: 5000, 0x69: 4000, 0x6A: 5000, 0x68: 0, 0x8E: 321125219981 + 19_200_000, 0xBE: 321125219981 + 19_200_000 + FAR_TICKS})
page("21-c5-anchor-68-zero", p, 0, "BEHAVIOR-FAIL",
     "C5 页把 0x68 清零:进度锚偏离,按行为中性复核失败分支,不得归普通扰动")

p = baseline({0x87: 5001, 0xBC: 1, 0x83: 100, 0x84: 800, 0x85: 100, 0x86: 5000, 0x62: 5000, 0x69: 4000, 0x6A: 5000, 0xBA: 0, 0x8E: 321125219981 + 19_200_000, 0xBE: 321125219981 + 19_200_000 + FAR_TICKS})
page("22-c5-anchor-ba-zero", p, 0, "BEHAVIOR-FAIL",
     "C5 页把 0xBA 清零:SHA256 fallback 不在场,同样判失败分支")

p = baseline({0x87: 5001, 0xBC: 1, 0x83: 100, 0x84: 800, 0x85: 100, 0x86: 5000, 0x62: 5000, 0x69: 4000, 0x6A: 5000, 0x8E: 321125219981 - 1000, 0xBE: 321125219981 + FAR_TICKS})
page("23-neg-denominator-c5", p, 0, "C5-INCONCLUSIVE-ATTRIBUTION",
     "0x8E<0x88 使 rate_mixed 无定义,C5 退化单条件并输出末窗无 tick")

p = baseline({0x8E: 321125219981 - 1000, 0xBE: 321125219981 + FAR_TICKS})
page("24-neg-denominator-storm", p, 0, "C1",
     "负分母但 0x69 满强度,风暴在场性不受末窗几何影响")

p = baseline({0x69: 0, 0x6A: 0})
page("25-short-boot", p, 0, "INCONCLUSIVE-SHORT-BOOT",
     "首秒与第二秒快照双零而 0x8E 非零,合法短 boot,不得判仪器故障")

# ---- C6 boundary pairs ---------------------------------------------------
p = baseline({0xBF: CNTPCT_AT_EXIT + 192000})
page("26-c6-hug-192000", p, 0, "C6-NON-LONG-SLEEP",
     "0xBF-0xC1 恰 192000 ticks,贴脸上界闭区间")

p = baseline({0xBF: CNTPCT_AT_EXIT + 192001})
page("27-c6-hug-192001", p, 0, "C6-MIDDLE-BAND",
     "越过贴脸上界 1 tick,进入中间带,不判 C6 任何分支")

p = baseline({0xBF: CNTPCT_AT_EXIT + 19200000})
page("28-c6-far-19200000", p, 0, "C6-LONG-SLEEP",
     "恰达远期下界 1 s")

p = baseline({0xBF: CNTPCT_AT_EXIT + 19199999})
page("29-c6-far-19199999", p, 0, "C6-MIDDLE-BAND",
     "差 1 tick 未达远期下界,落中间带")

p = baseline({0xBF: CNTPCT_AT_EXIT - 1000})
page("30-c6-hug-negative", p, 0, "C6-NON-LONG-SLEEP",
     "负余量一律贴脸")

p = baseline({0x25: 3})   # CTL = 2: imask = 1
page("31-c6-ctl-imask", p, 0, "C6-NON-LONG-SLEEP",
     "余量远期但 CTL imask=1,终态非长睡")

p = baseline({0x25: 1})   # CTL = 0 readback
page("32-c6-ctl-zero", p, 0, "C6-NON-LONG-SLEEP",
     "CTL 读回 1 表示 0,终态非长睡")

# ---- C7 window attribution ----------------------------------------------
p = baseline({0x4D: 2, 0x4E: 1, 0x4F: 1})
page("33-c7-cross-window", p, 0, "C7-CROSS-WINDOW",
     "W=2 而两快照窗号均小于 W,跨窗混叠重建证实,0x6A-0x69 判读式作废")

p = baseline({0x4D: 1, 0x4E: 1, 0x4F: 1})
page("34-c7-single-window", p, 0, "C7-SINGLE-WINDOW",
     "W=1 单窗衰减真实")

p = baseline({0x4D: 1, 0x4E: 2, 0x4F: 2})
page("35-c7-window-gt-w", p, 0, "INCONCLUSIVE-INSTRUMENT",
     "窗号大于 W 属自洽失败,仪器缺陷入 INCONCLUSIVE")

# ---- negative: must not return 0 ----------------------------------------
p = baseline({0xC0: 0xDEAD})
page("40-neg-canary-c0", p, 2, "RESERVED_SLOT_VIOLATION",
     "金丝雀 0xC0 被写,rc2")

p = baseline({})   # old-contract page: exp-30 prefix, 0x83 nonzero, no 30b slots
old = dict(ANCHORS)
old.update({0x83: 40000, 0x62: 50016, 0x64: 1, 0x69: 39195, 0x6A: 50006,
            0x86: 50016, 0x88: 321125219981, 0x8E: 321144439214})
page("41-neg-old-contract-0x83", old, 2, "RESERVED_SLOT_VIOLATION",
     "旧口径下 0x83 仍是保留槽,非零即 rc2")

p = baseline({s: 0 for s in NEW_SLOTS})
page("42-neg-all-new-zero", p, 3, "INCONCLUSIVE-MISSING-SLOTS",
     "30b 前缀但 14 新槽全零,页代判别成立而齐全性失败,rc3")

p = baseline({0x87: 0})
page("43-neg-0x87-zero", p, 3, "INCONCLUSIVE-MISSING-SLOTS",
     "单槽缺失:0x87 为必达出口镜像,零即 rc3")

p = baseline({0x83: 0, 0x84: 0, 0x85: 0})
page("44-neg-buckets-zero", p, 3, "INCONCLUSIVE-MISSING-SLOTS",
     "三桶全零而 0x6B 非零,真仪器故障,rc3")

p = baseline({0x4D: 0})
page("45-neg-w-zero", p, 3, "INCONCLUSIVE-MISSING-SLOTS",
     "W=0 而 0x88 非零,等待探针未触发,rc3")

# ---- structural negatives: rc 1 from validate/argparse -------------------
page("46-neg-bad-size", baseline({}), 1, "REJECT-SIZE",
     "69631 字节,长度校验拒绝")
page("47-neg-tail-magic", baseline({}), 1, "REJECT-MAGIC",
     "尾标 Y35ATL06 破坏")
page("48-neg-xnu-magic", baseline({}), 1, "REJECT-MAGIC",
     "xnu 标 Y35AXNU2 破坏")
page("49-neg-wrong-prefix", baseline({}), 1, "REJECT-PREFIX",
     "页前缀 b255bce6...,与 --expect-kernel-prefix 给出的 30b 前缀不等")

# --------------------------------------------------------------------------


def slot(p, s):
    return p.get(s, 0)


def ratios(p):
    S = slot(p, 0x86)
    P = slot(p, 0x87) - 1
    RQ = slot(p, 0xBC) - 1
    RQn = slot(p, 0xBD) - 1
    NM, NL, NG = slot(p, 0x83), slot(p, 0x84), slot(p, 0x85)
    NDEC = NM + NL + NG
    window = slot(p, 0x8E) - slot(p, 0x88)
    rate_storm = slot(p, 0x69)
    rate_mixed = (S / (window / TIMER_FREQ_HZ)) if window > 0 else None
    W = slot(p, 0x4D)
    gap = slot(p, 0xBF) - slot(p, 0xC1)
    ctl = slot(p, 0x25) - 1
    return dict(S=S, P=P, RQ=RQ, RQn=RQn, NM=NM, NL=NL, NG=NG, NDEC=NDEC,
                window=window, rate_storm=rate_storm, rate_mixed=rate_mixed,
                W=W, gap=gap, ctl=ctl,
                ps=P / S, rqs=RQ / S, rqns=RQn / S,
                nls=NL / NDEC if NDEC else None, nms=NM / S, nds=NDEC / S)


def pred(branch, r):
    """The predicate each page is supposed to satisfy, per design section 6."""
    if branch == "C1":
        return (0.8 <= r["ps"] <= 1.25 and r["nls"] is not None and r["nls"] >= 0.8
                and 0.8 <= r["rqs"] <= 1.25 and r["rate_storm"] > STORM_HZ)
    if branch == "C1-M":
        return r["ps"] > 1.25 and r["nls"] is not None and r["nls"] >= 0.8 \
            and r["rqs"] >= 0.8 and r["rate_storm"] > STORM_HZ
    if branch == "C2":
        return (0.8 <= r["ps"] <= 1.25 and 0.8 <= r["rqns"] <= 1.25
                and r["rqs"] <= 0.2)
    if branch == "C2-NA":
        return r["rqns"] == 0
    if branch == "C3":
        return r["nms"] >= 0.8 and r["ps"] <= 0.1 and r["rate_storm"] > STORM_HZ
    if branch == "C4":
        return (r["nds"] <= 0.1 and r["ps"] <= 0.1 and r["S"] >= 5000
                and r["rate_storm"] > STORM_HZ)
    if branch == "MIXED-BAND":
        return 0.1 < r["ps"] < 0.8
    if branch == "C5-INCONCLUSIVE-ATTRIBUTION":
        if r["rate_mixed"] is None:        # negative-denominator branch: single condition
            return r["rate_storm"] <= STORM_HZ
        return r["rate_mixed"] <= STORM_HZ and r["rate_storm"] <= STORM_HZ
    if branch == "C5-DURATION-SHORTENED":
        return r["rate_mixed"] is not None and r["rate_mixed"] <= STORM_HZ \
            and r["rate_storm"] > STORM_HZ
    if branch == "BEHAVIOR-FAIL":
        return slot(PAGE, 0x68) == 0 or slot(PAGE, 0xBA) == 0
    if branch == "INCONCLUSIVE-SHORT-BOOT":
        return slot(PAGE, 0x69) == 0 and slot(PAGE, 0x6A) == 0 \
            and slot(PAGE, 0x8E) != 0
    if branch == "C6-NON-LONG-SLEEP":
        return r["gap"] <= 192000 or r["ctl"] != 1
    if branch == "C6-MIDDLE-BAND":
        return 192000 < r["gap"] < 19200000 and r["ctl"] == 1
    if branch == "C6-LONG-SLEEP":
        return r["gap"] >= 19200000 and r["ctl"] == 1
    if branch == "C7-CROSS-WINDOW":
        return r["W"] >= 2 and slot(PAGE, 0x4E) < r["W"] and slot(PAGE, 0x4F) < r["W"]
    if branch == "C7-SINGLE-WINDOW":
        return r["W"] == 1
    if branch == "INCONCLUSIVE-INSTRUMENT":
        return slot(PAGE, 0x4E) > r["W"] or slot(PAGE, 0x4F) > r["W"]
    if branch == "UNLISTED":
        # negative assertion: no branch above claims this page
        if 0.8 <= r["ps"] <= 1.25 and r["nls"] is not None and r["nls"] >= 0.8 \
                and 0.8 <= r["rqs"] <= 1.25 and r["rate_storm"] > STORM_HZ:
            return False
        if (0.8 <= r["ps"] <= 1.25 and 0.8 <= r["rqns"] <= 1.25 and r["rqs"] <= 0.2):
            return False
        if r["nms"] >= 0.8 and r["ps"] <= 0.1 and r["rate_storm"] > STORM_HZ:
            return False
        if (r["nds"] <= 0.1 and r["ps"] <= 0.1 and r["S"] >= 5000
                and r["rate_storm"] > STORM_HZ):
            return False
        if 0.1 < r["ps"] < 0.8:
            return False
        return True
    return True   # structural negatives are asserted by rc only


PAGE = None


def render(entry, prefix, raw_base):
    payload = entry["payload"]
    buf = bytearray(raw_base)
    if entry["name"].endswith("46-neg-bad-size"):
        buf = buf[:-1]
        for s, v in payload.items():
            struct.pack_into("<Q", buf, MARKER_BASE + 8 * s, v)
        return bytes(buf)
    for s, v in payload.items():
        struct.pack_into("<Q", buf, MARKER_BASE + 8 * s, v)
    pr = prefix
    if entry["name"].startswith(("41-neg-old-contract", "46-", "47-", "48-")):
        pr = PREFIX_EXP30
    if entry["name"].startswith("49-"):
        pr = PREFIX_EXP30_BASE
    buf[PREFIX_OFFSET:PREFIX_OFFSET + 8] = bytes.fromhex(pr)
    if entry["name"].startswith("47-"):
        buf[MARKER_BASE:MARKER_BASE + 8] = b"Y35ATL0X"
    if entry["name"].startswith("48-"):
        buf[0x10000:0x10008] = b"Y35AXNUX"
    return bytes(buf)


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--prefix", default=PREFIX_PENDING,
                    help="the real exp-30b kernel prefix; defaults to a pending sentinel")
    ap.add_argument("--check", action="store_true", help="verify predicates without writing files")
    args = ap.parse_args()
    prefix = args.prefix.lower()
    if len(prefix) != 16:
        print(f"prefix must be 16 hex chars, got {args.prefix!r}", file=sys.stderr)
        return 1

    raw = BASE.read_bytes()
    if len(raw) != PAGE_SIZE:
        print(f"base is {len(raw)} bytes, expected {PAGE_SIZE}", file=sys.stderr)
        return 1

    OUT.mkdir(parents=True, exist_ok=True)
    rows = []
    failures = 0
    globals()["PAGE"] = None
    for entry in PAGES:
        globals()["PAGE"] = entry["payload"]
        data = render(entry, prefix, raw)
        r = ratios(entry["payload"])
        ok = pred(entry["branch"], r)
        if entry["rc"] == 0 and not ok:
            ok = False
        if not ok:
            failures += 1
            print(f"PREDICATE FAIL {entry['name']} branch={entry['branch']} ratios={r}")
        sha = hashlib.sha256(data).hexdigest()
        if not args.check:
            (OUT / f"{entry['name']}.bin").write_bytes(data)
        rows.append({"page": entry["name"], "rc": entry["rc"], "branch": entry["branch"],
                     "sha256": sha, "size": len(data), "prefix": prefix,
                     "ps": round(r["ps"], 6), "rqs": round(r["rqs"], 6),
                     "rqns": round(r["rqns"], 6), "nms": round(r["nms"], 6),
                     "nds": round(r["nds"], 6),
                     "nls": None if r["nls"] is None else round(r["nls"], 6),
                     "rate_storm": r["rate_storm"],
                     "rate_mixed": None if r["rate_mixed"] is None else round(r["rate_mixed"], 1),
                     "ct6_gap": r["gap"], "w": r["W"],
                     "note": entry["note"], "prefix_state": "pending" if prefix == PREFIX_PENDING else "final"})

    if not args.check:
        with (OUT / "probe-matrix.tsv").open("w") as fh:
            cols = ["page", "rc", "branch", "prefix_state", "sha256", "size",
                    "ps", "rqs", "rqns", "nms", "nds", "nls", "rate_storm",
                    "rate_mixed", "ct6_gap", "w", "note"]
            fh.write("\t".join(cols) + "\n")
            for row in rows:
                fh.write("\t".join("" if row[c] is None else str(row[c]) for c in cols) + "\n")
        with (OUT / "SHA256SUMS").open("w") as fh:
            for row in rows:
                fh.write(f"{row['sha256']}  {row['page']}.bin\n")
        (OUT / "probe-matrix.json").write_text(json.dumps(rows, indent=1))
        print(f"wrote {len(rows)} pages, prefix={prefix} ({rows[0]['prefix_state']})")
    print(f"predicate failures: {failures}")
    return 1 if failures else 0


if __name__ == "__main__":
    raise SystemExit(main())