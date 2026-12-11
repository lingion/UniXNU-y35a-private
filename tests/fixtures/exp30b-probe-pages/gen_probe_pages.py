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

The pages below encode the PROBE-GATE contract from
docs/board/exp30b-observation-design.md rev6.4 sections 4 and 6 (16 slots,
rate_window = (0x69-0xC4)/1s). run_verify() evaluates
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

# 16 instrumentation slots of exp-30b (design rev6.4 section 3)
NEW_SLOTS = (0x25, 0x26, 0x4D, 0x4E, 0x4F, 0x83, 0x84, 0x85,
             0x87, 0xBC, 0xBD, 0xBE, 0xBF, 0xC1, 0xC3, 0xC4)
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
        0x69: 50000,             # first-window snapshot (whole-boot 0x86 copy at 1 s)
        0x6A: 50006,
        0xC3: 17,                # last wait-entry base = 16, stored +1 (rev6.5 bias)
        0xC4: 17,                # same-tick copy (already biased) -> rate_window = 50000-16 = 49984 Hz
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


def page(name, payload, rc, branch, note="", also=None):
    PAGES.append({"name": name, "payload": payload, "rc": rc, "branch": branch,
                  "note": note, "also": list(also or [])})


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
page("05-mixed-ps-0.79998", p, 0, "INCONCLUSIVE-ATTRIBUTION",
     "P/S 落在 (0.1,0.8) 混合带,输出 INCONCLUSIVE 标签")

p = baseline({0x87: 5002, 0x83: 40020, 0x84: 80, 0x85: 16, 0x69: 5017, 0x6A: 5100})
# P = 5001 -> P/S = 0.099988; N_MIN/S = 40020/50016 = 0.80014; rate_window = 5001
page("06-c3-min-0.80014", p, 0, "C3",
     "N_MIN/S 过 0.8,P/S 贴 0.1,rate_window 5001 判风暴在场")

p = baseline({0x87: 5002, 0x83: 40019, 0x84: 80, 0x85: 16, 0x69: 5017, 0x6A: 5100})
page("07-c3-ps-0.09999", p, 0, "C3",
     "P/S 闭区间内侧 0.099988,N_MIN/S=0.80012 仍过 0.8;"
     "rate_window 必须大于 5000 才命中 C3,故取 5001")

p = baseline({0x87: 5003, 0x83: 40020, 0x84: 80, 0x85: 16, 0x69: 5017, 0x6A: 5100})
# P = 5002 -> P/S = 0.100032, outside the 0.1 gate, inside the mixed band
page("08-mixed-ps-0.10003", p, 0, "INCONCLUSIVE-ATTRIBUTION",
     "P/S 越过 0.1 上界,落混合带")

p = baseline({0x87: 5002, 0x83: 1000, 0x84: 3000, 0x85: 1000, 0x69: 5017, 0x6A: 5100})
# N_DEC = 5000 -> N_DEC/S = 0.09997; P/S = 0.099988; rate_window = 5001
page("09-c4", p, 0, "C4",
     "N_DEC/S 与 P/S 双双贴 0.1 下侧,风暴在场")

p = baseline({0x87: 5002, 0xBC: 1, 0x83: 100, 0x84: 800, 0x85: 100, 0x86: 5000, 0x62: 5000, 0x69: 5000, 0x6A: 5000, 0x8E: 321125219981 + 19_200_000, 0xBE: 321125219981 + 19_200_000 + FAR_TICKS})
page("10-c4-s-5000", p, 0, "C5-DISAPPEARED",
     "S 恰为 5000 且 rate_window=4984:仅为 C4 拒绝侧(rev6.3 裁决);双 rate 低落 C5 风暴消失")

p = baseline({0x87: 5002, 0xBC: 1, 0x83: 100, 0x84: 800, 0x85: 100, 0x86: 4999, 0x62: 4999, 0x69: 4999, 0x6A: 4999, 0x8E: 321125219981 + 19_200_000, 0xBE: 321125219981 + 19_200_000 + FAR_TICKS})
page("11-c4-s-4999", p, 0, "INCONCLUSIVE-SAMPLE",
     "S=4999 低于 rev6.10 统一样本下限(与 C1-M/C2/C3/C4 同 5000),双 rate 虽"
     "低于 5000 也不得宣告风暴消失,归 INCONCLUSIVE-SAMPLE")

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
page("15-unlisted-rq-0.2-out", p, 0, "INCONCLUSIVE-UNLISTED",
     "RQ/S 越 0.2 上界,RQn 在带内但缺 C2 的 RQ 条件,矩阵无覆盖组合")

p = baseline({0xBC: 40013, 0xBD: 50001})         # RQ = 40012 -> 0.799974, RQn 在带内
page("16-unlisted-rq-0.8-out", p, 0, "INCONCLUSIVE-UNLISTED",
     "RQ/S 低于 C1 下界且高于 C2 上界,RQn 非零排除 C2 不适用,无分支覆盖")

p = baseline({0x87: 5002, 0x83: 1000, 0x84: 3000, 0x85: 1000, 0xBD: 50001, 0x69: 5016, 0x6A: 5100})
page("17-rate-5000", p, 0, "INCONCLUSIVE-UNLISTED",
     "rate_window 恰 5000 判非风暴,C4 的 rate 条件失败,其余分支均不成立")

p = baseline({0x87: 5002, 0x83: 1000, 0x84: 3000, 0x85: 1000, 0x69: 5017, 0x6A: 5100})
page("18-rate-5001", p, 0, "C4",
     "rate_window 5001 判风暴,C4 成立(与 09 同形,显式锁 5001 侧)")

p = baseline({0x87: 5001, 0xBC: 1, 0x83: 100, 0x84: 800, 0x85: 100, 0x86: 5000, 0x62: 5000, 0x69: 4000, 0x6A: 5000, 0x8E: 321125219981 + 19_200_000, 0xBE: 321125219981 + 19_200_000 + FAR_TICKS})
page("19-c5-dual-low", p, 0, "C5-DISAPPEARED",
     "rate_mixed=5000.0 与 rate_window=3984 双低,进度锚全过,C5 风暴消失")

p = baseline({0x87: 5001, 0xBC: 1, 0xBD: 2, 0x83: 100, 0x84: 800, 0x85: 100, 0x86: 5200, 0x62: 5200, 0x69: 5017, 0x6A: 5100, 0x8E: 321125219981 + 28_800_000, 0xBE: 321125219981 + 28_800_000 + FAR_TICKS})
# rate_mixed = 5017 / 1.5 = 3344.7 <= 5000, rate_window = 5001 > 5000
page("20-c5-duration-shortened", p, 0, "C5-DURATION-SHORTENED",
     "仅混合口径低于阈值而首秒仍满强度,归持续期缩短,禁记风暴消失")

p = baseline({0x87: 5001, 0xBC: 1, 0x83: 100, 0x84: 800, 0x85: 100, 0x86: 5000, 0x62: 5000, 0x69: 4000, 0x6A: 5000, 0x68: 0, 0x8E: 321125219981 + 19_200_000, 0xBE: 321125219981 + 19_200_000 + FAR_TICKS})
page("21-c5-anchor-68-zero", p, 0, "INCONCLUSIVE-ATTRIBUTION",
     "C5 页把 0x68 清零:进度锚偏离,按行为中性复核失败分支降级归因,不得记 C5 风暴消失")

p = baseline({0x87: 5001, 0xBC: 1, 0x83: 100, 0x84: 800, 0x85: 100, 0x86: 5000, 0x62: 5000, 0x69: 4000, 0x6A: 5000, 0xBA: 0, 0x8E: 321125219981 + 19_200_000, 0xBE: 321125219981 + 19_200_000 + FAR_TICKS})
page("22-c5-anchor-ba-zero", p, 0, "INCONCLUSIVE-ATTRIBUTION",
     "C5 页把 0xBA 清零:SHA256 fallback 不在场,同样降级归因")

p = baseline({0x87: 5001, 0xBC: 1, 0x83: 100, 0x84: 800, 0x85: 100, 0x86: 5000, 0x62: 5000, 0x69: 4000, 0x6A: 5000, 0x8E: 321125219981 - 1000, 0xBE: 321125219981 + FAR_TICKS})
page("23-neg-denominator-c5", p, 0, "C5-DISAPPEARED",
     "0x8E<0x88 使 rate_mixed 无定义,C5 退化 rate_window 单条件并输出末窗无 tick")

p = baseline({0x8E: 321125219981 - 1000, 0xBE: 321125219981 + FAR_TICKS})
page("24-neg-denominator-storm", p, 0, "C1",
     "负分母但 0x69 满强度,风暴在场性不受末窗几何影响")

p = baseline({0x69: 0, 0x6A: 0, 0xC4: 0, 0x4E: 0, 0x4F: 0,
              0x8E: 321125219981 + 19_000_000,
              0xBE: 321125219981 + 19_000_000 + FAR_TICKS})
page("25-short-boot", p, 0, "INCONCLUSIVE-SHORT-BOOT",
     "双零而 0x8E 非零、窗长 19.0M<19.2M,合法短 boot;0x69=0 时 0xC4=0 合法,不得判仪器故障")

# ---- C6 boundary pairs ---------------------------------------------------
p = baseline({0xBF: CNTPCT_AT_EXIT + 192000})
page("26-c6-hug-192000", p, 0, "C6-NOT-LONG-SLEEP",
     "0xBF-0xC1 恰 192000 ticks,贴脸上界闭区间")

p = baseline({0xBF: CNTPCT_AT_EXIT + 192001})
page("27-c6-hug-192001", p, 0, "C6-MIDBAND",
     "越过贴脸上界 1 tick,进入中间带,不判 C6 任何分支")

p = baseline({0xBF: CNTPCT_AT_EXIT + 19200000})
page("28-c6-far-19200000", p, 0, "C6-LONG-SLEEP",
     "恰达远期下界 1 s")

p = baseline({0xBF: CNTPCT_AT_EXIT + 19199999})
page("29-c6-far-19199999", p, 0, "C6-MIDBAND",
     "差 1 tick 未达远期下界,落中间带")

p = baseline({0xBF: CNTPCT_AT_EXIT - 1000})
page("30-c6-hug-negative", p, 0, "C6-NOT-LONG-SLEEP",
     "负余量一律贴脸")

p = baseline({0x25: 3})   # CTL = 2: imask = 1
page("31-c6-ctl-imask", p, 0, "C6-NOT-LONG-SLEEP",
     "余量远期但 CTL imask=1,终态非长睡")

p = baseline({0x25: 1})   # CTL = 0 readback
page("32-c6-ctl-zero", p, 0, "C6-NOT-LONG-SLEEP",
     "CTL 读回 1 表示 0,终态非长睡")

# ---- C7 window attribution ----------------------------------------------
p = baseline({0x4D: 2, 0x4E: 1, 0x4F: 1, 0xC3: 50007})
page("33-c7-cross-window", p, 0, "C7-CROSS-WINDOW",
     "W=2 而两快照窗号均小于 W,跨窗混叠重建证实,0x6A-0x69 判读式作废;"
     "写序批:第二窗入口晚于第二快照,0xC3>=0x6A+1=50007(torque W4)")

p = baseline({0x4D: 1, 0x4E: 1, 0x4F: 1})
page("34-c7-single-window", p, 0, "C7-SINGLE-WINDOW",
     "W=1 单窗衰减真实")

p = baseline({0x4D: 1, 0x4E: 2, 0x4F: 2})
page("35-c7-window-gt-w", p, 3, "RC3-SELF-CONSISTENCY",
     "窗号大于 W 属仪器自洽失败,rc3(设计 §5 负测试第 6 条)")

# ---- rev6.4 additions: 0xC4 deduction, cross-window, W>=2, sample gates ----
p = baseline({0x86: 6000, 0x62: 6000, 0x69: 6000, 0x6A: 6000,
              0xC3: 6001, 0xC4: 6001, 0x87: 601,
              0x83: 60, 0x84: 540, 0x85: 0, 0xBC: 1, 0xBD: 601,
              0x8E: 321125219981 + 19_200_000,
              0xBE: 321125219981 + 19_200_000 + FAR_TICKS})
page("50-c4-deduct-6000-history", p, 0, "INCONCLUSIVE-UNLISTED",
     "等待前历史 6000 tick、首窗 0 tick:rate_window=0(0x69-0xC4),旧口径 6000 Hz 假阳性被扣除")

p = baseline({0x69: 100, 0xC4: 201, 0xC3: 201, 0x6A: 150})
page("51-neg-69-lt-c4", p, 3, "RC3-SELF-CONSISTENCY",
     "0x69<0xC4 违反同窗计数单调,自洽失败 rc3")

p = baseline({0x4D: 2, 0x4E: 1, 0x4F: 1, 0x86: 61000, 0x62: 61000,
              0x69: 51000, 0x6A: 61000, 0xC3: 61001, 0xC4: 1001,
              0x87: 60001, 0xBC: 60001,
              0x8E: 321125219981 + 19_200_000,
              0xBE: 321125219981 + 19_200_000 + FAR_TICKS})
page("52-c7-mismatch-underflow", p, 0, "C1",
     "W=2 末窗 0xC3>0x69 下溢形态:rate_window 用 0xC4 得 50000,不得判自洽失败;"
     "写序批:0xC3>=0x6A+1=61001(torque W4),下溢语义保持")

p = baseline({0x4D: 2, 0x4E: 1, 0x4F: 1, 0x86: 62000, 0x62: 62000,
              0x69: 61000, 0x6A: 62000, 0xC3: 62001, 0xC4: 1001,
              0x87: 61001, 0xBC: 61001,
              0x8E: 321125219981 + 19_200_000,
              0xBE: 321125219981 + 19_200_000 + FAR_TICKS})
page("53-c7-mismatch-suppressed", p, 0, "C1",
     "写序批裁决:原「非下溢正压低」(C3=20001)物理不可构造——E<W 时第二窗入口"
     "晚于双快照,C3-1>=0x6A>=0x69 恒成立,0x69-(C3-1) 必<=0;重生为下溢变体"
     "(0xC3=62001>=0x6A+1,torque W4),rc0/C1 与 rate_window=60000 判据锁不变")

p = baseline({0x4D: 2, 0x4E: 2, 0x4F: 2,
              0x8E: 321125219981 + 38_419_233,
              0xBE: 321125219981 + 38_419_233 + FAR_TICKS})
page("54-c7-window-eq-w", p, 0, "C1",
     "窗号==W 归当前窗合法,不判跨窗混叠、不判仪器失败;"
     "写序批:第二快照当前窗内触发需窗长>=2 s,0x8E-0x88=38419233(torque W6)")

p = baseline({0x69: 5000, 0x6A: 0, 0xC3: 17, 0xC4: 17, 0xBD: 2, 0x4F: 0,
              0x8E: 321125219981 + 19_200_000,
              0xBE: 321125219981 + 19_200_000 + FAR_TICKS})
page("55-short-boot-single-zero", p, 0, "INCONCLUSIVE-UNLISTED",
     "0x6A 单零而窗<2 s:rev6.8 只豁免 0x6A 缺失判定,不判 SHORT-BOOT;"
     "0x69>0 判据照常,RQn 非零排除 C2-NA,双 rate 未双低,落未覆盖组合")

p = baseline({0x69: 5000, 0x6A: 0, 0xC3: 17, 0xC4: 17, 0x4F: 0,
              0x8E: 321125219981 + 38_400_000,
              0xBE: 321125219981 + 38_400_000 + FAR_TICKS})
page("56-neg-single-zero-long-window", p, 3, "RC3-MISSING-SLOTS",
     "0x6A 单零而窗已过 2 s,真仪器故障 rc3")

p = baseline({0x4D: 2, 0x4E: 2, 0x4F: 2, 0x86: 5000, 0x62: 5000,
              0x87: 5001, 0xBC: 1, 0x83: 100, 0x84: 800, 0x85: 100,
              0x69: 4000, 0x6A: 4200,
              0x8E: 321125219981 + 38_400_000,
              0xBE: 321125219981 + 38_400_000 + FAR_TICKS})
page("57-c5-w2-disappeared", p, 0, "C5-DISAPPEARED",
     "W>=2 分支:rate_window 与第二秒增量双低,第二秒证据可用,判风暴消失;"
     "写序批:第二快照当前窗内触发需窗长>=2 s,0x8E-0x88=38400000(torque W6)")

p = baseline({0x86: 1000, 0x62: 1000, 0x87: 1001, 0xBC: 1, 0xBD: 1001,
              0x69: 900, 0x6A: 1000, 0xC4: 17,
              0x8E: 321125219981 + 19_200_000,
              0xBE: 321125219981 + 19_200_000 + FAR_TICKS})
page("58-c2-sample-low-s", p, 0, "INCONCLUSIVE-SAMPLE",
     "C2 比值形态成立但 S=1000<5000,只作观察量,归低样本不判驱动源")

p = baseline({0x87: 50001, 0xBC: 1, 0xBD: 50016, 0x69: 64, 0x6A: 100, 0xC4: 17})
page("59-c2-sample-no-storm", p, 0, "INCONCLUSIVE-SAMPLE",
     "C2 比值形态成立但 rate_window=48<=5000,风暴不在场,归低样本;"
     "写序批连带:E==W 时 0xC4 同拍复制 0xC3=17(原 16 物理不可能,torque W8),"
     "rate_window=64-16=48 恰合本注记")

p = baseline({0xBE: 321144439214 + 1_000_000})
page("60-c6-abstime-short", p, 0, "C6-NOT-LONG-SLEEP",
     "CNTPCT 域远期但 0xBE-0x8E=1.0M<1 s,abstime 腿不满足,非长睡")

p = baseline({0x69: 5001, 0xC4: 1, 0xC3: 1, 0x6A: 5006, 0x87: 5001,
              0x83: 1000, 0x84: 3000, 0x85: 1000, 0xBC: 1})
page("64-c4-zero-base-positive", p, 0, "C4",
     "首窗零基值正例:0xC3/0xC4 读回 1 = 真基值 0,rate_window=5001 正常命中 C4,不得误判缺失")

p = baseline({0x87: 25001, 0x83: 300, 0x84: 300, 0x85: 300, 0xBC: 1})
page("65-mixed-nobucket", p, 0, "INCONCLUSIVE-ATTRIBUTION",
     "P/S=0.4999 落混合带且三桶最大占比 0.333<0.8(无桶),归混合带 INCONCLUSIVE")

# ---- rev6.6 additions: C6 abstime leg, C1/C2-NA precedence, C5 evidence ---
p = baseline({0xBF: CNTPCT_AT_EXIT + 19200000,
              0xBE: 321144439214 + 192000})
page("66-c6-abgap-192000", p, 0, "C6-NOT-LONG-SLEEP",
     "CNTPCT 域恰达 1 s,但 0xBE-0x8E=192000 贴脸,abstime 腿不满足,非长睡")

p = baseline({0xBF: CNTPCT_AT_EXIT + 19200000,
              0xBE: 321144439214 + 192001})
page("67-c6-abgap-192001", p, 0, "C6-NOT-LONG-SLEEP",
     "abstime 腿越过贴脸上界 1 tick 仍远小于 1 s,非长睡")

p = baseline({0xBF: CNTPCT_AT_EXIT + 19200000,
              0xBE: 321144439214 + 19199999})
page("68-c6-abgap-19199999", p, 0, "C6-NOT-LONG-SLEEP",
     "abstime 腿差 1 tick 未达 1 s,双域未同时成立,非长睡")

p = baseline({0xBF: CNTPCT_AT_EXIT + 19200000,
              0xBE: 321144439214 + 19200000})
page("69-c6-abgap-19200000", p, 0, "C6-LONG-SLEEP",
     "双域同时恰达 1 s,CTL 正常,判长睡")

p = baseline({0x86: 50000, 0x62: 50000, 0x87: 50001, 0x84: 50000,
              0x83: 50, 0x85: 50, 0xBC: 50001, 0xBD: 1,
              0x69: 40016, 0xC4: 17, 0x6A: 40021})
page("70-c1-rqn-zero", p, 0, "C1",
     "S=P=N_LT=RQ=50000、0xBD 读回 1(RQn=0)、rate_window=40000:RQ/S 满速使 C2-NA"
     "的 rqs<=0.2 不成立(C1 与 C2-NA 在 RQ 条件上互斥),C1 单独命中")

p = baseline({0x4D: 2, 0x4E: 1, 0x4F: 1, 0x86: 54100, 0x62: 54100,
              0x87: 54101, 0xBC: 1, 0xBD: 2, 0x69: 4016, 0xC3: 54017,
              0xC4: 17, 0x6A: 54016})
page("71-c5-w2-stale-first-window", p, 0, "INCONCLUSIVE-ATTRIBUTION",
     "W=2 首窗双低(4000)但快照窗号 1<W 且末窗 50000 满速,快照陈旧,禁判风暴消失;"
     "写序批:第二窗入口晚于第二快照,0xC3>=0x6A+1=54017(torque W4),"
     "S=54100>=54016 条款 A 保持")

p = baseline({0x4D: 2, 0x4E: 1, 0x4F: 0, 0x86: 5000, 0x62: 5000,
              0x87: 5001, 0xBC: 1, 0xBD: 50001, 0x69: 4016, 0xC3: 4017,
              0xC4: 17, 0x6A: 0,
              0x8E: 321125219981 + 19_200_000,
              0xBE: 321125219981 + 19_200_000 + FAR_TICKS})
page("72-c5-w2-second-evidence-missing", p, 0, "INCONCLUSIVE-ATTRIBUTION",
     "0x4E<W 且 0x6A=0:单零短窗只豁免 0x6A 缺失判定(rev6.8 §5.10 澄清),"
     "0x69>0 时判据照常,W>=2 且 0x4E<W 落 C5 归属 guard,降级归因;"
     "写序批:第二窗入口晚于首快照,0xC3>=0x69+1=4017(torque W5)")

# rev6.9 补页:55 页期望改 UNLISTED 后,单零豁免的「判据照常」正例由本页锁。
p = baseline({0x86: 5000, 0x62: 5000, 0x87: 5001, 0xBC: 1,
              0x83: 100, 0x84: 800, 0x85: 100,
              0x69: 4000, 0x6A: 0, 0xC3: 17, 0xC4: 17, 0x4F: 0,
              0x8E: 321125219981 + 19_200_000,
              0xBE: 321125219981 + 19_200_000 + FAR_TICKS})
page("73-single-zero-exempt-c5", p, 0, "C5-DISAPPEARED",
     "0x6A 单零而窗 1 s<2 s:rev6.8 只豁免缺失判定;S=5000 恰达 rev6.10 样本下限,"
     "rate_window=3984 与 rate_mixed=4000 双低、进度锚全过,落 C5 风暴消失")

p = baseline({0xC3: 0})
page("61-neg-c3-zero", p, 3, "RC3-MISSING-SLOTS",
     "0x88 非零而 0xC3=0,等待入口基值未写,仪器缺失 rc3")

p = baseline({0xC4: 0})
page("62-neg-c4-zero", p, 3, "RC3-MISSING-SLOTS",
     "0x69 非零而 0xC4=0,同拍基值未写,仪器缺失 rc3")

p = baseline({0x86: 5000, 0x62: 5000, 0x69: 6000, 0x6A: 6000, 0xC4: 16})
page("63-neg-69-gt-s", p, 3, "RC3-SELF-CONSISTENCY",
     "0x69>S 首窗计数超过全程计数,自洽失败 rc3(rev6.3 C4 S=5000 矛盾页)")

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
page("42-neg-all-new-zero", p, 3, "RC3-MISSING-SLOTS",
     "30b 前缀但 14 新槽全零,页代判别成立而齐全性失败,rc3")

p = baseline({0x87: 0})
page("43-neg-0x87-zero", p, 3, "RC3-MISSING-SLOTS",
     "单槽缺失:0x87 为必达出口镜像,零即 rc3")

p = baseline({0x83: 0, 0x84: 0, 0x85: 0})
page("44-neg-buckets-zero", p, 3, "RC3-MISSING-SLOTS",
     "三桶全零而 0x6B 非零,真仪器故障,rc3")

p = baseline({0x4D: 0})
page("45-neg-w-zero", p, 3, "RC3-MISSING-SLOTS",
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


# --------------------------------------------------------------------------
# Mechanical write-order hygiene (seven-page adjudication batch, storage
# audit torque table). Physical premises are read from the instrumentation
# patches, not restated from design prose:
#   exp30b wait entry: 0x88=0 -> 0x4D+=1 -> 0xC3=(0x86 readback)+1 -> publish;
#   exp30 WINDOW macro: delta = now - 0x88 (current window start); 0x69/0x6A
#   are write-once snapshots at delta>=19200000/38400000, 0x4E/0x4F record
#   the current 0x4D in the same branch, 0xC4 copies 0xC3 at the first
#   snapshot; 0x8E is written every tick; 0x86 only increments (cpus=1).
# A rc0 page that violates any invariant below is physically unconstructible
# and must be refused at generation time. Deliberate impossible pages
# (negative-denominator robustness locks) are exempted by name in the test
# sweep, never here: the checker itself has no exemption list.
# --------------------------------------------------------------------------
TWO_SNAPSHOT_TICKS = 38_400_000
ONE_SNAPSHOT_TICKS = 19_200_000


def write_order_violations(p):
    """Return a list of violated write-order invariants (empty = legal)."""
    v = []
    W, e, f = slot(p, 0x4D), slot(p, 0x4E), slot(p, 0x4F)
    s69, s6A = slot(p, 0x69), slot(p, 0x6A)
    c3, c4 = slot(p, 0xC3), slot(p, 0xC4)
    S = slot(p, 0x86)
    gap = slot(p, 0x8E) - slot(p, 0x88)
    # W1: a snapshot's window number never exceeds the final W
    if s69 != 0 and e > W:
        v.append("W1: 0x4E>W with first snapshot present")
    if s6A != 0 and f > W:
        v.append("W1: 0x4F>W with second snapshot present")
    # W2: snapshot presence and window-number readback agree
    if (s69 != 0) != (e != 0):
        v.append("W2: 0x69 presence != 0x4E presence")
    if (s6A != 0) != (f != 0):
        v.append("W2: 0x6A presence != 0x4F presence")
    # W3: write-once trigger order -- first snapshot no later window than second
    if s69 != 0 and s6A != 0 and e > f:
        v.append("W3: 0x4E>0x4F with both snapshots present")
    # W4: second window entered after the second snapshot -> its entry
    # baseline covers at least the second snapshot count
    if s6A != 0 and f < W and c3 < s6A + 1:
        v.append("W4: 0xC3<0x6A+1 while 0x4F<W (second window entered later)")
    # W5: same for the first snapshot
    if s69 != 0 and e < W and c3 < s69 + 1:
        v.append("W5: 0xC3<0x69+1 while 0x4E<W (later window entered later)")
    # W6: second snapshot fired inside the current window (torque domain
    # W>=2; the W=1 default-geometry residue is registered separately)
    if W >= 2 and s6A != 0 and f == W and gap < TWO_SNAPSHOT_TICKS:
        v.append("W6: 0x8E-0x88<38400000 while second snapshot is current-window")
    # W7: first snapshot fired inside the current window
    if s69 != 0 and e == W and gap < ONE_SNAPSHOT_TICKS:
        v.append("W7: 0x8E-0x88<19200000 while first snapshot is current-window")
    # W8: same-window baseline copy -- 0xC4 duplicates 0xC3 verbatim
    if s69 != 0 and e == W and c4 != c3:
        v.append("W8: 0xC4!=0xC3 while first snapshot is current-window")
    # W9: entry baseline is a same-instant read of the monotone whole-boot
    # count, so it can never exceed the final count (+1 bias)
    if c3 > S + 1:
        v.append("W9: 0xC3>0x86+1 (baseline exceeds whole-boot count)")
    # W10: the copied baseline cannot exceed its own snapshot
    if s69 != 0 and c4 != 0 and c4 - 1 > s69:
        v.append("W10: 0xC4-1>0x69 (copied baseline exceeds snapshot)")
    return v


def ratios(p):
    S = slot(p, 0x86)
    P = slot(p, 0x87) - 1
    RQ = slot(p, 0xBC) - 1
    RQn = slot(p, 0xBD) - 1
    NM, NL, NG = slot(p, 0x83), slot(p, 0x84), slot(p, 0x85)
    NDEC = NM + NL + NG
    window = slot(p, 0x8E) - slot(p, 0x88)
    rate_storm = slot(p, 0x69)                       # aux only, never a criterion
    # rev6.5: 0xC4 stores base+1; raw readback 0 means missing -> rate undefined.
    # 0x69==0 is short boot -> rate undefined as well.
    if slot(p, 0x69) == 0 or slot(p, 0xC4) == 0:
        rate_window = None
        second_second = None
    else:
        rate_window = slot(p, 0x69) - (slot(p, 0xC4) - 1)
        second_second = slot(p, 0x6A) - slot(p, 0x69)
    rate_mixed = (S / (window / TIMER_FREQ_HZ)) if window > 0 else None
    W = slot(p, 0x4D)
    gap = slot(p, 0xBF) - slot(p, 0xC1)
    ab_gap = slot(p, 0xBE) - slot(p, 0x8E)           # abstime domain, C6 second leg
    ctl = slot(p, 0x25) - 1
    return dict(S=S, P=P, RQ=RQ, RQn=RQn, NM=NM, NL=NL, NG=NG, NDEC=NDEC,
                window=window, rate_storm=rate_storm, rate_window=rate_window,
                rate_mixed=rate_mixed, second_second=second_second,
                W=W, gap=gap, ab_gap=ab_gap, ctl=ctl,
                ps=P / S, rqs=RQ / S, rqns=RQn / S,
                nls=NL / NDEC if NDEC else None, nms=NM / S, nds=NDEC / S,
                consistent=(slot(p, 0x69) >= slot(p, 0xC4) - 1 and slot(p, 0x69) <= S
                           and (rate_window is None or rate_window >= 0)))


def pred(branch, r):
    """The predicate each page is supposed to satisfy, per design rev6.4 section 6.

    All C1/C1-M/C2/C3/C4 rate gates use rate_window=(0x69-0xC4)/1s, never the
    legacy rate_storm=0x69/1s (which stays an output-only aux quantity).
    """
    ps, rqs, rqns, nms, nds, nls = (r["ps"], r["rqs"], r["rqns"],
                                    r["nms"], r["nds"], r["nls"])
    storm = (r["rate_window"] is not None and r["rate_window"] > STORM_HZ
             and r["S"] >= 5000 and r["consistent"])

    c1 = (0.8 <= ps <= 1.25 and nls is not None and nls >= 0.8
          and 0.8 <= rqs <= 1.25 and storm)
    c1m = (ps > 1.25 and nls is not None and nls >= 0.8
           and rqs >= 0.8 and storm)
    c2 = (0.8 <= ps <= 1.25 and 0.8 <= rqns <= 1.25 and rqs <= 0.2 and storm)
    c2_shape = (0.8 <= ps <= 1.25 and 0.8 <= rqns <= 1.25 and rqs <= 0.2)
    # C2-NA 是 C2 候选内的子情形,全条件与解码器一致;仅 rqns==0 不构成适用性排除。
    c2na = (rqns == 0 and 0.8 <= ps <= 1.25 and rqs <= 0.2 and storm)
    c3 = nms >= 0.8 and ps <= 0.1 and storm
    c4 = nds <= 0.1 and ps <= 0.1 and storm
    mixed = 0.1 < ps < 0.8
    nobucket = (r["NDEC"] > 0 and max(r["NM"], r["NL"], r["NG"]) / r["NDEC"] < 0.8
                and rqs < 0.8 and rqns < 0.8)   # 两路均不占优
    e4, e5 = slot(PAGE, 0x4E), slot(PAGE, 0x4F)
    rw = r["rate_window"]
    if rw is None:
        c5_low_shape = False
        c5_short_shape = False
    elif r["W"] == 1:
        c5_low_shape = (rw <= STORM_HZ
                        and (r["rate_mixed"] is None or r["rate_mixed"] <= STORM_HZ))
        c5_short_shape = (r["rate_mixed"] is not None and r["rate_mixed"] <= STORM_HZ
                          and rw > STORM_HZ)
    else:
        # rev6.6: W>=2 的第二秒证据只在窗号同指当前窗时可用;证据不全或末窗
        # 仍满速时不判风暴消失,降级归因(INCONCLUSIVE-ATTRIBUTION)。
        second_ok = (e4 == e5 == r["W"] and r["second_second"] is not None
                     and r["second_second"] <= STORM_HZ)
        c5_low_shape = rw <= STORM_HZ and second_ok
        c5_short_shape = False
    # rev6.10: C5 与 C1-M/C2/C3/C4 统一 S>=5000 样本下限,不足归 INCONCLUSIVE-SAMPLE。
    sample_floor = r["S"] >= 5000
    c5_low = sample_floor and c5_low_shape
    c5_short = sample_floor and c5_short_shape
    # C5 证据不足:快照窗号落后(<W)、两窗号不一致、或末窗仍满速。
    c5_evid_bad = (rw is not None and rw <= STORM_HZ and r["W"] >= 2
                   and not (e4 == e5 == r["W"]
                            and r["second_second"] is not None
                            and r["second_second"] <= STORM_HZ))
    sample = ((c2_shape and not storm)
              or (ps <= 0.1 and nms >= 0.8 and not storm)
              or (not sample_floor and (c5_low_shape or c5_short_shape)))
    anchor_ok = slot(PAGE, 0x68) != 0 and slot(PAGE, 0xBA) != 0

    claims = {"C1": c1, "C1-M": c1m, "C2": c2, "C2-NA": c2na,
              "C3": c3, "C4": c4,
              "INCONCLUSIVE-ATTRIBUTION": (mixed or nobucket or c5_evid_bad
                                           or not anchor_ok),
              "C5-DISAPPEARED": c5_low, "C5-DURATION-SHORTENED": c5_short,
              "INCONCLUSIVE-SAMPLE": sample}
    # rev6.9:声明分支必须同时是冻结判定顺序里第一个命中的 claim,
    # 只自证成立不排他 = 无效谓词(20 页被 C2-NA 截胡即此缺陷)。
    order = ("C1", "C1-M", "C2-NA", "C2", "C3", "C4",
             "C5-DISAPPEARED", "C5-DURATION-SHORTENED")
    if branch in claims:
        ok = claims[branch]
        for extra in PAGE.get("also", []):
            ok = ok and claims[extra]
        if branch in order:
            ok = ok and not any(claims[h] for h in order[:order.index(branch)])
        return ok
    if branch in ("UNLISTED", "INCONCLUSIVE-UNLISTED"):
        return not any(claims.values())
    if branch == "RC3-SELF-CONSISTENCY":
        return (not r["consistent"]) or e4 > r["W"] or e5 > r["W"]
    if branch == "INCONCLUSIVE-SHORT-BOOT":
        window = slot(PAGE, 0x8E) - slot(PAGE, 0x88)
        double_zero = slot(PAGE, 0x69) == 0 and slot(PAGE, 0x6A) == 0
        single_zero = (slot(PAGE, 0x6A) == 0 and slot(PAGE, 0x69) > 0
                       and window < 38400000)
        return (double_zero or single_zero) and slot(PAGE, 0x8E) != 0
    if branch == "C6-NOT-LONG-SLEEP":
        return r["gap"] <= 192000 or r["ctl"] != 1 or r["ab_gap"] < 19200000
    if branch == "C6-MIDBAND":
        return 192000 < r["gap"] < 19200000 and r["ctl"] == 1
    if branch == "C6-LONG-SLEEP":
        return (r["gap"] >= 19200000 and r["ab_gap"] >= 19200000
                and r["ctl"] == 1)
    if branch == "C7-CROSS-WINDOW":
        return r["W"] >= 2 and e4 < r["W"] and e5 < r["W"]
    if branch == "C7-SINGLE-WINDOW":
        return r["W"] == 1
    return True   # structural negatives are asserted by rc only


PAGE = None

# Deliberate physically-impossible rc0 pages: negative-denominator
# degeneration robustness locks (0x8E<0x88 with a current-window first
# snapshot). They exercise decoder degradation, never claim realizability;
# the exemption lives here at the generation gate, the checker itself
# stays exemption-free.
IMPOSSIBLE_REGISTERED = {"23-neg-denominator-c5", "24-neg-denominator-storm"}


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
        # mechanical write-order hygiene (seven-page adjudication batch):
        # a rc0 30b page that no store sequence can produce fails loudly
        # here, before any bytes are written
        if entry["rc"] == 0 and not entry["name"].startswith(
                ("41-", "46-", "47-", "48-", "49-")):
            wo = write_order_violations(entry["payload"])
            if entry["name"] in IMPOSSIBLE_REGISTERED:
                if not wo:
                    failures += 1
                    print(f"WRITE-ORDER FAIL {entry['name']}: registered "
                          "impossible page no longer violates")
            elif wo:
                failures += 1
                print(f"WRITE-ORDER FAIL {entry['name']}: {wo}")
        sha = hashlib.sha256(data).hexdigest()
        if not args.check:
            (OUT / f"{entry['name']}.bin").write_bytes(data)
        rows.append({"page": entry["name"], "rc": entry["rc"], "branch": entry["branch"],
                     "sha256": sha, "size": len(data), "prefix": prefix,
                     "page_prefix": data[PREFIX_OFFSET:PREFIX_OFFSET + 8].hex(),
                     "ps": round(r["ps"], 6), "rqs": round(r["rqs"], 6),
                     "rqns": round(r["rqns"], 6), "nms": round(r["nms"], 6),
                     "nds": round(r["nds"], 6),
                     "nls": None if r["nls"] is None else round(r["nls"], 6),
                     "rate_storm": r["rate_storm"],
                     "rate_window": r["rate_window"],
                     "second_second": r["second_second"],
                     "rate_mixed": None if r["rate_mixed"] is None else round(r["rate_mixed"], 1),
                     "ct6_gap": r["gap"], "w": r["W"],
                     "note": entry["note"], "prefix_state": "pending" if prefix == PREFIX_PENDING else "final"})

    if not args.check:
        with (OUT / "probe-matrix.tsv").open("w") as fh:
            cols = ["page", "rc", "branch", "prefix_state", "sha256", "size",
                    "ps", "rqs", "rqns", "nms", "nds", "nls", "rate_storm",
                    "rate_window", "second_second", "rate_mixed", "ct6_gap", "w", "note"]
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