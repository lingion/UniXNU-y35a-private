#!/usr/bin/env python3
"""Generate the PROBE-GATE synthetic page matrix for exp-40 (G4 draft).

Same shape as tests/fixtures/exp30b-probe-pages/gen_probe_pages.py:
read-only with respect to the repository; reads the real exp-31 baseline
capture as the byte template (compare-plan §0: baseline 526471c4...,
HFS-in-chain form, same base-chain family as exp40) and writes only into
the output directory.

Layout (matches scripts/y35a/decode_y35a_page.py):
  PAGE_SIZE=69632, MARKER_BASE=0xF000, slot '<Q' at MARKER_BASE+8*s,
  Y35AXNU2@0x10000, Y35ACIN2@0x100, PREFIX_OFFSET=0x10008, 19.2 MHz.

Criteria true source: m0-m6-criteria.md v2 (A1/A2/A3/A4 adjudications,
D1/D2/D3 registered deviations) + exp40-compare-plan.md §2 seven-branch
ladder table. classify() below is an independent transcription of the
criteria text; --check regenerates every page in memory and compares the
declared expectation against classify() plus the mechanical write-order
hygiene invariants E1-E10 derived from the v2 probe patch store order,
so an arithmetic mistake fails loudly instead of producing a wrong page.

Draft prefix discipline (GATES-PLAN G3/G4): the real exp40 kernel prefix
is PENDING-CI until the G3 package artifact backfill. Draft pages carry
the documented sentinel 0000000000000040 (never a guessed real prefix,
never the 30B value 9d63edf8680cdc46). After backfill, regenerate with
--prefix <real 16hex>; prefix_state flips pending -> final.

Usage:
  python3 -I gen_probe_pages.py            # generate with draft sentinel
  python3 -I gen_probe_pages.py --prefix <16hex>
  python3 -I gen_probe_pages.py --check    # verify only, 0 failures = pass
"""

import argparse
import hashlib
import json
import pathlib
import struct
import sys

HERE = pathlib.Path(__file__).resolve().parent
# Repo root from __file__ (tests/fixtures/exp40-probe-pages -> repo), so
# the generator runs on any checkout incl. CI; BASE_SHA below still pins
# the template bytes (fail-closed on drift).
REPO = HERE.parents[2]
BASE = REPO / "evidence/device-runs/Y35A-EXP-20261210-31/captures/candidate-page.bin"
BASE_SHA = "526471c47decd36e2a81750f10d0b5c8f64083411e800273580afdb33c98fcbf"
OUT = HERE

PAGE_SIZE = 69632
MARKER_BASE = 0xF000
PREFIX_OFFSET = 0x10008
TIMER_FREQ_HZ = 19_200_000

PREFIX_EXP30 = "eb1c6a3fe29ec73c"       # real, exp-30 candidate (old gen)
PREFIX_EXP31 = "787732273eaf8d99"       # real, exp-31 baseline
PREFIX_SENTINEL = "0000000000000040"    # documented exp40 draft sentinel
PREFIX_UNMAPPED = "1122334455667788"    # outside every contract table

NEW_SLOTS = (0xC5, 0xC6, 0xC7, 0xC8, 0xCA, 0xCB, 0xCC, 0xCD)
EXP30B_SLOTS = (0x25, 0x26, 0x4D, 0x4E, 0x4F, 0x83, 0x84, 0x85,
                0x87, 0xBC, 0xBD, 0xBE, 0xBF, 0xC1, 0xC3, 0xC4)

BP = 0xFFFFFFE007123450   # 8-byte aligned kernel heap VA (A2/D1 window)
FAR_TICKS = 72_576_000
CNTPCT_AT_EXIT = 321144439000


def ca(sub, done):
    return (done << 32) | sub


def ov(b, o):
    d = dict(b)
    d.update(o)
    return d


# Chain-consistent base: exp30b 16-slot geometry (exp30b fixture baseline,
# W=1 single-window form) + bsd anchors + exp40 new slots all zero.
# 0x67/0x68 default 0: the exp40 hang scenario has vfs_mountroot not
# returned (exp-31 baseline real values 0x66=0x66, 0x67=0x68=0).
def base40(over=None):
    p = {
        0x25: 2, 0x26: 321144419963,
        0x4D: 1, 0x4E: 1, 0x4F: 1,
        0x83: 50, 0x84: 900, 0x85: 50,
        0x86: 50016, 0x87: 50001,
        0x69: 50000, 0x6A: 50006,
        0xC3: 17, 0xC4: 17,
        0xBC: 50001, 0xBD: 1,
        0xBE: 321144439214 + FAR_TICKS,
        0xBF: CNTPCT_AT_EXIT + FAR_TICKS,
        0xC1: CNTPCT_AT_EXIT,
        0x5E: 0, 0x66: 0x66, 0x67: 0, 0x68: 0,
        0x6E: 0x6E, 0x6F: 0x6F, 0xBA: 1, 0xBB: 0,
        0xA2: 1, 0x61: 0, 0x63: 0,
        0x89: 321144419963, 0x88: 321125219981, 0x8E: 321144439214,
        0x6B: 72618586, 0x62: 50016, 0x64: 1,
        0xC0: 0,
        0xC5: 0, 0xC6: 0, 0xC7: 0, 0xC8: 0,
        0xCA: 0, 0xCB: 0, 0xCC: 0, 0xCD: 0,
    }
    p.update(over or {})
    return p


# H1 first-scene base: registration done, mountfs in success tail, flush
# called not returned, last buf_biowait never woke, completions stalled.
H1 = {0xC5: 4, 0xC6: 0x11F, 0xC7: 3, 0xC8: BP,
      0xCA: ca(12, 9), 0xCB: 6, 0xCC: 2, 0xCD: 0}
# Post-flush base: flush completed, mountfs returned, tail hang.
POST = {0xC5: 4, 0xC6: 0x120, 0xC7: 3, 0xC8: BP | 1,
        0xCA: ca(12, 12), 0xCB: 7, 0xCC: 3, 0xCD: 0}
# Unawake buf-wait base inside hfs_mountfs (pre-success-tail).
WAIT = {0xC5: 4, 0xC6: 0x11F, 0xC7: 2, 0xC8: BP,
        0xCA: ca(6, 6), 0xCB: 3, 0xCC: 0, 0xCD: 0}

PAGES = []


def page(name, payload, rc, branch, note=""):
    PAGES.append({"name": name, "payload": payload, "rc": rc,
                  "branch": branch, "note": note})


# ---- compare-plan §2 row 1: H1 pinned (three conditions joint) ----------
page("01-h1-pinned", base40(H1), 0, "H1-PINNED",
     "§2 行1:CC=2 终值 + 0xC8 bit0=0 未醒 + 0xCA 停滞(单页口径 sub-done=3>=2)三条件联合,H1 直接证据钉死")
page("02-m3b-lost-wakeup", base40(ov(H1, {0xCA: ca(12, 12)})), 0,
     "M3-B-LOST-WAKEUP",
     "§2 行2:CC=2 而 |sub-done|=0<=1,I/O 在完成但唤醒丢失,非 H1 原形;CC=2 单独必要非充分")
page("03-m3b-done-plus-one-boundary", base40(ov(H1, {0xCA: ca(12, 13)})), 0,
     "M3-B-LOST-WAKEUP",
     "M0-6 闭区间边界:done=sub+1 在 ±1 带宽内合法,仍归 M3-b,不得误判反单调")
page("04-post-flush-hang", base40(POST), 0, "POST-FLUSH-HANG",
     "§2 行3:CC=3 + 0x67/0x68 双 0,flush 已完成仍不返回,挂点在成功尾之后")
page("05-ronly-skip-flush", base40({0xC5: 4, 0xC6: 0x120, 0xC7: 0, 0xC8: 0,
                                    0xCA: 0, 0xCB: 6, 0xCC: 1, 0xCD: 0}), 0,
     "M2-RONLY-SKIP-FLUSH",
     "§2 行4:CC=1 root 只读挂载 flush 未执行;4903 root 初挂即 MNT_RDONLY(vfs_subr.c :1022),CC==1 是预期行为,ramdisk 单变量方向已撤销(RULING-M0-7-ERRATUM),CB==7 且 CC==1 为 ronly 合法终态")
page("06-early-ladder-cb3", base40(ov(WAIT, {0xC8: BP | 1})), 0,
     "M2-EARLY-LADDER",
     "§2 行5:CC=0 未达成功尾,末次等待已醒,按 S1-S6 阶梯定位最后到达槽 CB=3")
page("07-enodev-recur", base40({0xC5: 4, 0xC6: 0x126, 0xC7: 0, 0xC8: 0,
                                0xCA: 0, 0xCB: 1, 0xCC: 0, 0xCD: 0,
                                0x68: 0xEF000006}), 0, "ENODEV-RECUR",
     "§2 行6:0x68=ENODEV(0xEF000006)复现,与 exp-31 不同型,查清单链差,禁双变量归因")

# ---- M1 registration segment (H4) ---------------------------------------
for idx, (c5, tag) in enumerate(((1, "vfs_fsadd"), (2, "hfs_init_zones"),
                                 (3, "hfs_sysctl_register"))):
    page(f"{8 + idx:02d}-m1-register-hang-{c5}",
         base40({0xC5: c5}), 0, "M1-REGISTER-HANG",
         f"M1:0xC5={c5} 且 0xC6=0,挂在 y35a_hfs_register 的 {tag} 调用内")
page("11-m1-fsadd-failed", base40({0xC5: 0xE5, 0x68: 0xEF000006}), 0,
     "M1-FSADD-FAILED",
     "M1:0xC5=0xE0|ret vfs_fsadd 失败但循环继续,0x68 已写 ENODEV")
page("12-m1-gap-segment-a", base40({0xC5: 4}), 0, "M1-GAP-SEGMENT-A",
     "M1:注册全过 C6=0,挂在 bsd_init 段 A 出口到 vfs_mountroot 入口之间(含 order37 插入点)")
page("13-m1-not-entered-unlisted", base40({}), 0, "INCONCLUSIVE-UNLISTED",
     "§2 行7/M1:C5=0 而 0x66 已写,未进入 y35a_hfs_register,挂点更早;禁现场发明解释")

# ---- M2 buf wait confirmed + cross location ------------------------------
page("14-m2-bufwait-cb2-m3a", base40(ov(WAIT, {0xCB: 2, 0xCA: ca(6, 3)})), 0,
     "M2-BUF-WAIT",
     "M2:C7>=2 未醒;交叉 CB=2 首个 VH/MDB 读之后;M3-a sub-done=3>=2 提交后 strategy 未完成")
page("15-m2-bufwait-cb3-m3a", base40(ov(WAIT, {0xCA: ca(6, 3)})), 0,
     "M2-BUF-WAIT",
     "M2 交叉 CB=3:首读之后第二读/journal/MountHFSPlusVolume 之前的 buf 读;M3-a")
page("16-m2-bufwait-cb4-m3a", base40(ov(WAIT, {0xCB: 4, 0xCA: ca(6, 3)})), 0,
     "M2-BUF-WAIT",
     "M2 交叉 CB=4:第二 MDB 读之后(HFS-wrapper 路径);M3-a")
page("17-m2-bufwait-cb5-m3b", base40(ov(WAIT, {0xCB: 5})), 0,
     "M2-BUF-WAIT",
     "M2 交叉 CB=5 CC=0:journal 决定点之后(A4 两路都过 5);M3-b |sub-done|=0 丢唤醒")
page("18-m2-bufwait-cb6-m3b", base40(ov(WAIT, {0xCB: 6})), 0,
     "M2-BUF-WAIT",
     "M2 交叉 CB=6 CC=0:MountHFSPlusVolume 内 B-tree/catalog buf 读;M3-b")
page("19-m2-tail-wait-m3a", base40({0xC5: 4, 0xC6: 5, 0xC7: 4, 0xC8: BP,
                                    0xCA: ca(20, 17), 0xCB: 7, 0xCC: 3, 0xCD: 0}), 0,
     "M2-TAIL-WAIT",
     "M2 交叉 CB=7 CC=3 C6=5:mountfs 已成功 flush 已完成,等待在段 E 尾段;M3-a")
page("20-m3c-sub-zero", base40(ov(WAIT, {0xCA: 0})), 0,
     "INCONCLUSIVE-UNLISTED",
     "§2 行7/M3-c:sub=0 而 C7>=2,等待的 buf 不经 spec_strategy,路径假设错;禁现场发明解释")
page("21-m3c-sub-zero-cc2", base40(ov(H1, {0xCA: 0})), 0,
     "INCONCLUSIVE-UNLISTED",
     "M3-c 在 S7 第一现场内:CC=2 未醒而 sub=0,路径假设错,不得读成 H1")

# ---- M4 busy loop (H2) ----------------------------------------------------
page("22-m4-busy-loop-cb3", base40({0xC5: 4, 0xC6: 0x11F, 0xC7: 1, 0xC8: BP | 1,
                                    0xCA: ca(2, 2), 0xCB: 3, 0xCC: 0, 0xCD: 0}), 0,
     "M4-BUSY-LOOP",
     "M4:C7 读回 1(零次等待)C6=0x1X CB=3<5 CC=0,无睡眠停在 hfs 计算段;0x86 速率约 50kHz>100Hz 忙转佐证")
page("23-m4-busy-loop-cb4", base40({0xC5: 4, 0xC6: 0x11F, 0xC7: 1, 0xC8: BP | 1,
                                    0xCA: ca(2, 2), 0xCB: 4, 0xCC: 0, 0xCD: 0}), 0,
     "M4-BUSY-LOOP",
     "M4:CB=4 变体,同样零等待停在计算段")

# ---- M5 tail hang (H5) -----------------------------------------------------
page("24-m5-io-attributes", base40(ov(POST, {0xC6: 5})), 0,
     "M5-IO-ATTRIBUTES",
     "M5:C6=5 停在 vfs_init_io_attributes 内(DK ioctl 族);蕴含 CC=3")
page("25-m5-probe-tail", base40(ov(POST, {0xC6: 6})), 0,
     "M5-PROBE-TAIL",
     "M5:C6=6 停在 VFS_START 返回后的 getattr/能力探测段")
page("26-m5-vnode-label", base40(ov(POST, {0xC6: 6, 0xCD: 1})), 0,
     "M5-VNODE-LABEL",
     "M5:CD=1 且无 2,vnode_label 内挂起(H5 证实);只读审 phase-a-amfi 钩子")
page("27-m5-tail-pass", base40(ov(POST, {0xC6: 7, 0xCD: 2, 0x67: 0x67})), 0,
     "M5-TAIL-PASS",
     "M5:C6=7 CD=2|e 尾段全过,0x67 同真;R6 挂起消失只判时序敏感。登记物理不可能页:0x67 写于 vfs_mountroot 返回后,彼时 C6 必已写 8(E8),判据文本冻结优先,单页窄窗不可实构")
page("28-complete-success-unlisted", base40(ov(POST, {0xC6: 8, 0xCD: 2, 0x67: 0x67})), 0,
     "INCONCLUSIVE-UNLISTED",
     "§2 行7:mountroot 全成功(C6=8 67 同真),挂起消失;R6 纪律只可判时序敏感进 ADJUDICATION,禁宣布修复")

# ---- boundary / annotation pages ------------------------------------------
page("29-cc2-woke-unlisted", base40(ov(H1, {0xC8: BP | 1, 0xCA: ca(6, 6)})), 0,
     "INCONCLUSIVE-UNLISTED",
     "CC=2 单独必要非充分:末次等待已醒,§2 行1 三条件不联合,未列形态禁读成 H1")
page("30-narrow-window-cc3-cb6", base40(ov(POST, {0xCB: 6})), 0,
     "POST-FLUSH-HANG",
     "M0-7 窄窗容许:CC=3 CB=6 恰停在 flush 完成与 CB=7 两 store 之间,登记不判死")
page("31-c8-va-sanity-out", base40(ov(POST, {0xC8: 0x1234 | 1})), 0,
     "POST-FLUSH-HANG",
     "M0-8 sanity 非硬判据:剥位指针 0x1234 不在内核堆 VA 区间,仅警告标注,rc 不变")
page("32-early-ladder-cb0", base40({0xC5: 4, 0xC6: 2, 0xC7: 0, 0xC8: 0,
                                    0xCA: 0, 0xCB: 0, 0xCC: 0, 0xCD: 0}), 0,
     "M2-EARLY-LADDER",
     "§2 行5:CC=0 CB=0,挂在 vfs_mountroot 候选调用之前,阶梯定位 C6=2")

# ---- M0 negatives (rc3, instrument defect, no second boot shot) -----------
page("40-neg-c5-illegal", base40(ov(H1, {0xC5: 5})), 3, "-",
     "M0-4:0xC5=5 越出 {0..4}∪{0xE0|e}")
page("41-neg-c6-illegal", base40(ov(H1, {0xC6: 9})), 3, "-",
     "M0-4:0xC6=9 越出 D2 完整合法值集")
page("42-neg-cb-illegal", base40(ov(H1, {0xCB: 8})), 3, "-",
     "M0-4:0xCB=8 越出 {0..7}")
page("43-neg-cc-illegal", base40(ov(H1, {0xCC: 4})), 3, "-",
     "M0-4:0xCC=4 越出阶梯 {0,1,2,3}")
page("44-neg-cd-illegal", base40(ov(H1, {0xCD: 3})), 3, "-",
     "M0-4:0xCD=3 越出 {0,1}∪{2|(e<<8)}")
page("45-neg-pair-c7-no-c8", base40(ov(H1, {0xC8: 0})), 3, "-",
     "M0-5:C7>=1 而 C8=0,等待场景指针缺失")
page("46-neg-pair-c8-no-c7", base40(ov(H1, {0xC7: 0})), 3, "-",
     "M0-5:C7=0 而 C8 非零,配对自洽失败")
page("47-neg-done-gt-sub-plus-one", base40(ov(H1, {0xCA: ca(6, 8)})), 3, "-",
     "M0-6:done=8>sub+1=7,±1 带宽外反单调锁")
page("48-neg-cc2-cb5", base40(ov(H1, {0xCB: 5})), 3, "-",
     "M0-7:CC=2 而 CB=5<6,阶梯一致性矛盾")
page("49-neg-cc3-cb5", base40(ov(POST, {0xCB: 5})), 3, "-",
     "M0-7:CC=3 而 CB=5∉{6,7},阶梯矛盾(窄窗仅容 CB=6)")
# M0-7 勘正(2026-12-15,RULING-M0-7-ERRATUM):payload 零改动(bin sha
# 不变),期望由误判 rc3 勘正为 rc0——CC=1 存于 ronly 判断前,hfs_free
# 后 CB=7,CB=7 且 CC=1 是 probe-v2 ronly 合法终态;历史页名保留。
page("50-neg-cc1-cb7", base40({0xC5: 4, 0xC6: 0x120, 0xC7: 0, 0xC8: 0,
                               0xCA: 0, 0xCB: 7, 0xCC: 1, 0xCD: 0}), 0,
     "M2-RONLY-SKIP-FLUSH",
     "勘正 2026-12-15:CB=7 且 CC=1 为 ronly 合法终态(冻结文 :49 是 CB<6 非 CB!=6),rc0 §2 行4")
page("51-neg-panic", base40(H1), 3, "-",
     "M0-2:panic 页,仪器现场不可判读(render 注入 panic 文本)")

# ---- M6 contradiction negatives (rc3) --------------------------------------
page("52-neg-c6-8-no67", base40(ov(POST, {0xC6: 8, 0xCD: 2})), 3, "-",
     "M6:C6=8 而 0x67=0,成功返回与里程碑矛盾")
page("53-neg-68-no-cursors", base40({0x68: 0xEF000006}), 3, "-",
     "M6:0x68 非零而 C5/C6 全零,错误码无来源")
page("54-neg-cdpost-c6-5", base40(ov(POST, {0xC6: 5, 0xCD: 2})), 3, "-",
     "M6:CD=2 族而 C6=5 不为 7/8")
page("55-neg-cc0-c6-5", base40(ov(POST, {0xC6: 5, 0xCC: 0})), 3, "-",
     "M6:CC=0<3 而 C6=5,M5 蕴含矛盾(尾段须 flush 已完成)")
page("56-neg-fsadd-fail-no68", base40({0xC5: 0xE5}), 3, "-",
     "M6:C5=0xE0|ret 而 0x68 仍 0,应写 ENODEV")
page("57-neg-success-return-unawake", base40(ov(H1, {0xC6: 0x120})), 3, "-",
     "M6:C6=0x20|(i<<8)|0 成功返回而 C8 未醒,mountroot 外新等待矛盾;fails 闸先于 CC=2 第一现场分支")

# ---- reserved / structural negatives ---------------------------------------
page("60-neg-canary-c0", base40(ov(H1, {0xC0: 0xDEAD})), 2,
     "RESERVED_SLOT_VIOLATION", "金丝雀 0xC0 被写,rc2 先于一切判读")
page("61-neg-bad-size", base40(H1), 1, "-", "69631 字节,长度校验拒绝")
page("62-neg-tail-magic", base40(H1), 1, "-", "尾标 Y35ATL06 破坏")
page("63-neg-xnu-magic", base40(H1), 1, "-", "xnu 标 Y35AXNU2 破坏")
page("64-neg-wrong-prefix", base40(H1), 1, "-",
     "页前缀 exp-31 78773227...,与 --expect-kernel-prefix 给出的 exp40 前缀不等")
page("65-neg-unmapped-prefix", base40(H1), 1, "-",
     "页前缀 11223344... 在契约表外,即使与期望前缀一致也无条件 rc1 fail-closed")
_old = {s: 0 for s in EXP30B_SLOTS}
_old.update({0x83: 40000, 0x62: 50016, 0x64: 1, 0x69: 39195, 0x6A: 50006,
             0x86: 50016, 0x88: 321125219981, 0x8E: 321144439214,
             0x66: 0x66, 0x6E: 0x6E, 0x6F: 0x6F, 0xBA: 1, 0xA2: 1,
             0x68: 0xEF000013, 0x89: 321144419963, 0x6B: 72618586})
page("66-neg-old-contract-0x83", _old, 2, "RESERVED_SLOT_VIOLATION",
     "旧页代 exp-30 前缀下 0x83 仍是保留槽,非零即 rc2(保留集按页代作用域)")


# ---------------------------------------------------------------------------
# Independent criteria transcription (m0-m6-criteria.md v2 + compare-plan §2).
# Written from the criteria text, not from the decoder implementation; the
# --check comparison is the cross-verification between the two.
# ---------------------------------------------------------------------------
def slot(p, s):
    return p.get(s, 0)


def c6_legal(v):
    if v in (0, 1, 2, 5, 6, 7, 8) or 0xE0 <= v <= 0xFF:
        return True
    # pre form 0x10|(i<<8)|t carries bit4, post form 0x20|(i<<8)|e
    # carries bit5; either tag bit plus idx = v>>8 >= 1.
    return v >= 0x100 and (v & 0x30) != 0 and (v >> 8) >= 1


def m0_m6_failures(p):
    f = []
    c5, c6, c7, c8 = slot(p, 0xC5), slot(p, 0xC6), slot(p, 0xC7), slot(p, 0xC8)
    cb, cc, cd = slot(p, 0xCB), slot(p, 0xCC), slot(p, 0xCD)
    sub, done = slot(p, 0xCA) & 0xFFFFFFFF, slot(p, 0xCA) >> 32
    if not (c5 in (0, 1, 2, 3, 4) or 0xE1 <= c5 <= 0xFF):
        f.append("M0-4 C5")
    if not c6_legal(c6):
        f.append("M0-4 C6")
    if not 0 <= cb <= 7:
        f.append("M0-4 CB")
    if not 0 <= cc <= 3:
        f.append("M0-4 CC")
    if not (cd in (0, 1) or ((cd & 0xFF) == 2 and cd >> 16 == 0)):
        f.append("M0-4 CD")
    if c7 >= 1 and c8 == 0:
        f.append("M0-5 pair")
    if c7 == 0 and c8 != 0:
        f.append("M0-5 pair0")
    if done > sub + 1:
        f.append("M0-6 antimonotone")
    # M0-7 勘正(2026-12-15):冻结文 :49 是 CB<6,与解码器同笔对齐。
    if cc in (1, 2) and cb < 6:
        f.append("M0-7 ladder12")
    if cc == 3 and cb not in (6, 7):
        f.append("M0-7 ladder3")
    cd_post = cd >= 2 and (cd & 0xFF) == 2
    unawake = c7 >= 2 and c8 != 0 and (c8 & 1) == 0
    post_success = c6 >= 0x100 and (c6 & 0x20) != 0 and (c6 & 0xFF) == 0x20
    if c6 == 8 and slot(p, 0x67) == 0:
        f.append("M6 c6-8")
    if slot(p, 0x68) != 0 and c5 == 0 and c6 == 0:
        f.append("M6 err-nocursor")
    if cd_post and c6 not in (7, 8):
        f.append("M6 cdpost")
    # M6 盲区勘正(2026-12-15,RULING-M6-RONLY-ERRATUM):cc==1 且 cb==7
    # ronly 终态豁免,与解码器同笔对齐。
    if cc < 3 and c6 in (5, 6, 7) and not (cc == 1 and cb == 7):
        f.append("M6 m5-implies")
    if c6 == 7 and cd_post and slot(p, 0x67) == 0:
        f.append("M6 tailpass")
    if 0xE0 <= c5 <= 0xFF and slot(p, 0x68) == 0:
        f.append("M6 fsadd-no68")
    if post_success and unawake:
        f.append("M6 success-unawake")
    return f


def classify(p):
    """Return (rc, token) from the criteria text alone (panic handled by
    the renderer flag, canary/structure by the caller)."""
    c5, c6, c7, c8 = slot(p, 0xC5), slot(p, 0xC6), slot(p, 0xC7), slot(p, 0xC8)
    cb, cc, cd = slot(p, 0xCB), slot(p, 0xCC), slot(p, 0xCD)
    sub, done = slot(p, 0xCA) & 0xFFFFFFFF, slot(p, 0xCA) >> 32
    ok67, err68 = slot(p, 0x67), slot(p, 0x68)
    unawake = c7 >= 2 and c8 != 0 and (c8 & 1) == 0
    if m0_m6_failures(p):
        return 3, "INCONCLUSIVE-INSTRUMENT"
    if c5 in (1, 2, 3) and c6 == 0:
        return 0, "M1-REGISTER-HANG"
    if 0xE0 <= c5 <= 0xFF:
        return 0, "M1-FSADD-FAILED"
    if c5 == 4 and c6 == 0:
        return 0, "M1-GAP-SEGMENT-A"
    if c5 == 0 and slot(p, 0x66) == 0x66 and c6 == 0:
        return 0, "INCONCLUSIVE-UNLISTED"
    if err68 == 0xEF000006:
        return 0, "ENODEV-RECUR"
    if cc == 2:
        if unawake:
            if sub == 0:
                return 0, "INCONCLUSIVE-UNLISTED"
            if sub - done >= 2:
                return 0, "H1-PINNED"
            return 0, "M3-B-LOST-WAKEUP"
        return 0, "INCONCLUSIVE-UNLISTED"
    if unawake:
        if cc == 3 and cb == 7 and c6 in (5, 6):
            branch = "M2-TAIL-WAIT"
        elif cc == 0:
            branch = "M2-BUF-WAIT"
        else:
            return 0, "INCONCLUSIVE-UNLISTED"
        if sub == 0:
            return 0, "INCONCLUSIVE-UNLISTED"
        return 0, branch
    if cc == 3 and ok67 == 0 and err68 == 0:
        if c6 == 5:
            return 0, "M5-IO-ATTRIBUTES"
        if cd == 1:
            return 0, "M5-VNODE-LABEL"
        if c6 == 6:
            return 0, "M5-PROBE-TAIL"
        return 0, "POST-FLUSH-HANG"
    if cc == 1:
        return 0, "M2-RONLY-SKIP-FLUSH"
    if c7 == 1 and c6 >= 0x100 and (c6 & 0x10) != 0 and cb <= 4 and cc == 0:
        return 0, "M4-BUSY-LOOP"
    if c6 == 7 and cd >= 2 and (cd & 0xFF) == 2 and ok67 != 0:
        return 0, "M5-TAIL-PASS"
    if cc == 0:
        return 0, "M2-EARLY-LADDER"
    return 0, "INCONCLUSIVE-UNLISTED"


# Mechanical write-order hygiene from the v2 patch store order (E1-E10,
# E7 reserved for the two-window cursor-regression lock, not decidable on
# a single page). rc0 exp40 pages only; deliberate impossible pages
# registered by name.
IMPOSSIBLE_REGISTERED = {"27-m5-tail-pass"}


def hygiene_violations(p):
    v = []
    c5, c6, c7, c8 = slot(p, 0xC5), slot(p, 0xC6), slot(p, 0xC7), slot(p, 0xC8)
    cb, cc, cd = slot(p, 0xCB), slot(p, 0xCC), slot(p, 0xCD)
    sub, done = slot(p, 0xCA) & 0xFFFFFFFF, slot(p, 0xCA) >> 32
    # E1/E2/E3 勘正(2026-12-15,RULING-M0-7-ERRATUM):probe-v2 实物
    # CC=1 存于 ronly 判断前(:440),hfs_free 后 CB=7(:447),ronly 路径
    # 合法终态 CB=7 且 CC=1;CC=2 仍要求 CB==6(flush 中 CB 未到 7)。
    # C6∈{5,6,7,8} 皆在 mountfs 返回后写入,ronly 时 CC 停 1,故容
    # CC∈{1,3}。冻结 M6 :319(c criteria :101)对 CC=1 尾段仍判矛盾,
    # 系冻结文 ronly 盲区,登记 errata 开放项交 58622,本批不改。
    if cc == 1 and cb not in (6, 7):
        v.append("E1: CC==1 requires CB in {6,7} (ronly terminal)")
    if cc == 2 and cb != 6:
        v.append("E1: CC==2 requires CB==6")
    if cc == 3 and cb not in (6, 7):
        v.append("E1: CC==3 requires CB in {6,7}")
    if c6 == 8 and not (cb == 7 and cc in (1, 3)):
        v.append("E2: C6==8 requires CB==7 and CC in {1,3}")
    if c6 in (5, 6, 7) and not (cc in (1, 3) and cb == 7):
        v.append("E3: C6 in {5,6,7} requires CC in {1,3} and CB==7")
    if cd == 1 and c6 != 6:
        v.append("E4: CD==1 requires C6==6 (pre-call store)")
    if cd >= 2 and (cd & 0xFF) == 2 and c6 not in (7, 8):
        v.append("E4: CD post requires C6 in {7,8}")
    if (c7 >= 1) != (c8 != 0):
        v.append("E5: C7>=1 iff C8!=0 (entry stores both)")
    if done > sub + 1:
        v.append("E6: done<=sub+1")
    if slot(p, 0x67) != 0 and c6 != 8:
        v.append("E8: 0x67 written after vfs_mountroot return implies C6==8")
    if c6 == 0 and (cb != 0 or cc != 0):
        v.append("E9: C6==0 implies mountfs never entered (CB==CC==0)")
    if cc >= 1 and c5 != 4:
        v.append("E10: success tail implies registration complete (C5==4)")
    return v


def render(entry, prefix, raw_base):
    payload = entry["payload"]
    name = entry["name"]
    buf = bytearray(raw_base)
    for s, val in payload.items():
        struct.pack_into("<Q", buf, MARKER_BASE + 8 * s, val)
    pr = prefix
    if name.startswith("64-"):
        pr = PREFIX_EXP31
    elif name.startswith("65-"):
        pr = PREFIX_UNMAPPED
    elif name.startswith("66-"):
        pr = PREFIX_EXP30
    buf[PREFIX_OFFSET:PREFIX_OFFSET + 8] = bytes.fromhex(pr)
    if name.startswith("62-"):
        buf[MARKER_BASE:MARKER_BASE + 8] = b"Y35ATL0X"
    if name.startswith("63-"):
        buf[0x10000:0x10008] = b"Y35AXNUX"
    if name.startswith("51-"):
        buf[0x0074:0x0090] = b'panic("fixture")'.ljust(0x1C, b"\x00")
    if name.startswith("61-"):
        buf = buf[:-1]
    return bytes(buf)


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--prefix", default=PREFIX_SENTINEL,
                    help="real exp40 kernel prefix (G3 backfill); defaults "
                         "to the documented draft sentinel")
    ap.add_argument("--check", action="store_true",
                    help="regenerate in memory and verify only")
    ap.add_argument("--out", default=str(OUT))
    args = ap.parse_args()
    prefix = args.prefix.lower()
    if len(prefix) != 16 or any(ch not in "0123456789abcdef" for ch in prefix):
        print(f"prefix must be 16 hex chars, got {args.prefix!r}", file=sys.stderr)
        return 1
    if prefix == "9d63edf8680cdc46":
        print("refusing the 30B prefix for exp40 (compare-plan §0)", file=sys.stderr)
        return 1
    out = pathlib.Path(args.out)

    raw = BASE.read_bytes()
    if len(raw) != PAGE_SIZE:
        print(f"base is {len(raw)} bytes, expected {PAGE_SIZE}", file=sys.stderr)
        return 1
    if hashlib.sha256(raw).hexdigest() != BASE_SHA:
        print("base template sha mismatch (frozen exp-31 baseline)", file=sys.stderr)
        return 1

    failures = 0
    rows = []
    state = "pending" if prefix == PREFIX_SENTINEL else "final"
    for entry in PAGES:
        p = entry["payload"]
        name = entry["name"]
        data = render(entry, prefix, raw)
        # structural / reserved / old-generation negatives: rc asserted by
        # the gates CLI layer; classifier domain is the exp40 clean page.
        if name.startswith(("61-", "62-", "63-", "64-", "65-", "66-")):
            pass
        elif name.startswith("60-"):
            if slot(p, 0xC0) == 0:
                failures += 1
                print(f"CANARY FAIL {name}: canary page must pollute 0xC0")
        elif name.startswith("51-"):
            if entry["rc"] != 3:
                failures += 1
                print(f"PANIC FAIL {name}: panic page must expect rc3")
        else:
            rc, token = classify(p)
            if rc != entry["rc"] or (entry["branch"] != "-" and token != entry["branch"]):
                failures += 1
                print(f"CLASSIFY FAIL {name}: declared rc={entry['rc']} "
                      f"branch={entry['branch']} got rc={rc} token={token}")
            if entry["rc"] == 0:
                hv = hygiene_violations(p)
                if name in IMPOSSIBLE_REGISTERED:
                    if not hv:
                        failures += 1
                        print(f"HYGIENE FAIL {name}: registered impossible "
                              "page no longer violates")
                elif hv:
                    failures += 1
                    print(f"HYGIENE FAIL {name}: {hv}")
        sha = hashlib.sha256(data).hexdigest()
        if not args.check:
            (out / f"{name}.bin").write_bytes(data)
        rows.append({"page": name, "rc": entry["rc"], "branch": entry["branch"],
                     "sha256": sha, "size": len(data),
                     "page_prefix": data[PREFIX_OFFSET:PREFIX_OFFSET + 8].hex()
                     if len(data) >= PREFIX_OFFSET + 8 else "",
                     "note": entry["note"], "prefix_state": state})

    if not args.check:
        out.mkdir(parents=True, exist_ok=True)
        with (out / "expected.tsv").open("w") as fh:
            fh.write("page\texp_rc\tprimary_token\taux_or_note\tprefix_state\n")
            for r in rows:
                fh.write(f"{r['page']}\t{r['rc']}\t{r['branch']}\t"
                         f"{r['note']}\t{r['prefix_state']}\n")
        with (out / "SHA256SUMS").open("w") as fh:
            for r in rows:
                fh.write(f"{r['sha256']}  {r['page']}.bin\n")
        with (out / "probe-matrix.tsv").open("w") as fh:
            cols = ["page", "rc", "branch", "prefix_state", "sha256", "size",
                    "page_prefix", "note"]
            fh.write("\t".join(cols) + "\n")
            for r in rows:
                fh.write("\t".join(str(r[c]) for c in cols) + "\n")
        (out / "probe-matrix.json").write_text(json.dumps(rows, indent=1))
        print(f"wrote {len(rows)} pages, prefix={prefix} ({state})")
    print(f"predicate failures: {failures}")
    return 1 if failures else 0


if __name__ == "__main__":
    raise SystemExit(main())