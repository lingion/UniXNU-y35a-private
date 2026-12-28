#!/usr/bin/env python3
"""Unified read-only decoder for Y35A diagnostic RAM capture pages.

Replaces per-experiment copy-pasted expNN_analyze.py scripts. Fixes:
- accurate 0x6F (IOFindBSDRoot md0 branch) vs 0x70 (non-md0 UUID wait loop) labels
- full dump of every non-zero slot across 0x00..0xFF so no written slot is hidden
- acceptance of both clean Y35ACIN2 pages and valid KNUF paniclog pages
- strict 16-hex-character (8-byte) KERNEL_PREFIX verification
- explicit 19.2 MHz rtclock_intr window and IRQ-storm (>5000 Hz) diagnostic
"""

from __future__ import annotations

import argparse
import hashlib
import pathlib
import re
import struct
import sys


PAGE_SIZE = 69632
MARKER_BASE = 0xF000
PREFIX_OFFSET = 0x10008
TIMER_FREQ_HZ = 19_200_000
IRQ_STORM_THRESHOLD_HZ = 5_000.0
# DESIGN row-7 dual upper bounds (EXP30B-126-EXP43-IRQ-BOUND-001):
# rate > 100000 Hz OR count delta > 1000000 registers SATURATED-IRQ;
# the legacy 5000 Hz storm threshold stays old-generation-only.
EXP43_IRQ_RATE_BOUND_HZ = 100_000.0
EXP43_IRQ_COUNT_BOUND = 1_000_000

SLOT_LABELS: dict[int, str] = {
    0x38: "bsd_init setconf returned (T)",
    0x39: "bsd_init vfs_mountroot ok (T)",
    0x3A: "startup bsd_init returned (T)",
    0x58: "bsd_init throttle_init",
    0x59: "bsd_init domaininit",
    0x5A: "bsd_init bsd_autoconf done",
    0x5B: "bsd_init init_system_override done",
    0x5C: "bsdinit_task entry (PID 1)",
    0x5D: "vm_init_before_launchd done",
    0x5E: "load_init_program entry",
    0x5F: "load_init_program returned",
    0x60: "startup bsd_init returned (B)",
    0x61: "exp30 counter() readback validity marker",
    0x62: "exp30 EOI path execution count",
    0x63: "exp30 SGI send path execution count",
    0x64: "exp30 enableCPUTimeBase call value",
    0x65: "bsd_init setconf entry",
    0x66: "bsd_init setconf returned",
    0x67: "bsd_init vfs_mountroot ok",
    0x68: "bsd_init vfs_mountroot err",
    0x69: "exp30 rtclock count at wait second 2",
    0x6A: "exp30 rtclock count at wait second 3",
    0x6B: "exp30 last deadline_to_decrementer return",
    0x6C: "IOFindBSDRoot entry",
    0x6D: "IOFindBSDRoot wait returned",
    0x6E: "IOFindBSDRoot md0 branch entry",
    0x6F: "IOFindBSDRoot md0 resolved before goto iofrootx",
    0x70: "IOFindBSDRoot non-md0 UUID wait loop",
    0x71: "IOFindBSDRoot gIOBSD wait callsite",
    0x72: "IOFindBSDRoot gIOBSD wait returned",
    0x73: "IOFindBSDRoot waitForMatchingService pre-call",
    0x74: "waitForMatchingService entry",
    0x75: "copyExistingServices ok",
    0x76: "setNotification ok",
    0x77: "SLEEPNOTIFYTO returned",
    0x78: "waitForMatchingService unlock",
    0x79: "notifier remove entry",
    0x7A: "notifier remove wait done",
    0x7B: "IOLockSleepDeadline entry",
    0x7C: "IOLockSleepDeadline return",
    0x7D: "IOLockSleepDeadline wait result",
    0x7E: "IOLockSleepDeadline lock reacquired",
    0x7F: "IOLockSleepDeadline completion sentinel",
    0x80: "lck_mtx_sleep_deadline wait entry",
    0x81: "assert_wait_deadline returned",
    0x82: "lck_mtx_sleep_deadline sleep branch exit",
    0x86: "rtclock_intr count",
    0x88: "wait entry timestamp",
    0x89: "wait deadline",
    0x8A: "assert_wait result",
    0x8B: "CNTP_CTL_EL0 after assert",
    0x8C: "CNTV_CTL_EL0 after assert",
    0x8D: "CNTP_TVAL_EL0 after assert",
    0x8E: "latest rtclock timestamp",
    0x8F: "CNTP_CTL_EL0 before assert",
    0x90: "ArmCpu interrupt count",
    0x91: "latest INTID",
    0x92: "configured timer INTID hits",
    0x93: "physical PPI30 hits",
    0x94: "unexpected architectural IRQ count",
    0x95: "GICv3 GICR ISENABLER0",
    0x96: "ArmCpu start entry count",
    0x97: "ArmCpu start exit reason",
    0x98: "validateBootCPU result",
    0x99: "skipGic value",
    0x9A: "prepareGic result",
    0x9B: "mapGic result",
    0x9C: "initDistributor result",
    0x9D: "wakeRedistributor result",
    0x9E: "IOCPU::start result",
    0x9F: "enableGic entry count",
    0xA0: "ArmCpu build mark",
    0xA1: "armcpu_timer_intid",
    0xA2: "gGicV2 flag",
    0xA3: "prepareGic GICD_ISENABLER0",
    0xA4: "prepareGic GICD_CTLR",
    0xA5: "prepareGic GICC_PMR",
    0xA6: "prepareGic GICC_CTLR",
    0xA7: "enableGic GICD_ISENABLER0",
    0xA8: "enableGic GICD_CTLR",
    0xA9: "enableGic GICC_CTLR",
    0xAA: "enableGic GICC_PMR",
    0xAB: "ArmCpu::dispatch count",
    0xAC: "enableGic GICD_IGROUPR0",
    0xAD: "enableGic GICD_ICFGR1",
    0xAE: "enableGic GICD_IPRIORITYR4",
    0xAF: "enableGic GICD_IPRIORITYR5",
    0xB0: "enableGic GICD_ITARGETSR4",
    0xB1: "enableGic GICD_ITARGETSR5",
    0xB2: "enableGic DAIF",
    0xB3: "wait DAIF",
    0xB4: "wait CNTP_CVAL_EL0",
    0xB5: "wait CNTPCT_EL0",
    0xB6: "wait GICD_ISPENDR0",
    0xB7: "wait GICC_HPPIR",
    0xB8: "wait GICD_ISACTIVER0",
    0xB9: "wait GICC_RPR",
    0xBA: "SHA256_Init fallback count",
    0xBB: "SHA1Init fallback count",
}

DEFAULT_RESERVED = (0x83, 0x84, 0x85, 0x87, 0xBC, 0xBD, 0xBE, 0xBF)

# exp-30 instrumentation contract (docs/board/exp30-reference-and-design.md §3.1,
# amendment 2026-12-10 exp-30/exp-31 adjudication):
# a candidate page missing any unconditional written slot cannot adjudicate
# H-EXP30-ASM and is INCONCLUSIVE, not a pass and not a fail.
EXP30_INSTRUMENTATION_SLOTS = (0x61, 0x62, 0x63, 0x64, 0x69, 0x6A, 0x6B)

# Path-conditional slots: zero means the instrumented path was never reached,
# not lost instrumentation, when the page itself proves the alternate path.
#   0x61 counter() is only called from waitClear; every waitClear callsite
#        (initDistributor, wakeRedistributor, armcpu_spi_attach) is on the
#        GICv3 branch, unreachable when slot 0xA2 gGicV2 == 1.
#   0x63 signalCPU() only runs with boot-arg armcpu-self-ipi=1 (gSelfIpi);
#        without it no SGI send happens on either GIC revision.
# Composition evidence: patches/xnu/native-y35a-armcpu-gic-v1.patch (counter,
# waitClear callsites), native-y35a-armcpu-init-probe-v1.patch (0x9A branch),
# native-y35a-exp30-instrumentation-v1.patch (slot semantics).
EXP30_CONDITIONAL_SLOTS = (0x61, 0x63)

# --- exp-30b contract (docs/board/exp30b-observation-design.md rev6.9 §5,
# run plan Y35A-EXP-20261210-30B Rulings 16). Generation discrimination is
# pinned to the expected KERNEL_PREFIX (§5.8); new-slot presence never
# decides the generation.
EXP30B_INSTRUMENTATION_SLOTS = (
    0x25, 0x26, 0x4D, 0x4E, 0x4F, 0x83, 0x84, 0x85,
    0x87, 0xBC, 0xBD, 0xBE, 0xBF, 0xC1, 0xC3, 0xC4,
)

# rev6.6 closed-key clause: exactly one prefix constant. Backfilled from
# CI native run 48529967159 (head 29b5737, manifest r208-exp30b-v1):
# kernel-artifact.json kernel_sha256 9d63edf8680cdc464641cdd0e2b1cccbe7
# 7a66781aa9e5dd15700db53b546b5f, unstripped bytes shasum-verified equal.
EXP30B_KERNEL_PREFIX = "9d63edf8680cdc46"

# --- exp-40 contract (GATES-PLAN G4; exp40-compare-plan.md §0/§1/§2 sha
# 7bc2fce0...; m0-m6-criteria.md v2 with A1/A2/A3/A4 adjudications and
# D1/D2/D3 registered deviations; slot semantics true source =
# patches/xnu/native-y35a-mountroot-path-probe-v2.patch sha e3c142d3...).
# Generation discrimination stays pinned to the expected KERNEL_PREFIX;
# new-slot presence never decides the generation (exp30b §5.8 inherited).
#
# G4 "25 slots" = exp30b 16 instrumentation slots + 8 new mountroot slots
# + the (0xC0,) reserved canary (m0-m6 M0 item 1 counts the canary).
EXP40_NEW_SLOTS = (0xC5, 0xC6, 0xC7, 0xC8, 0xCA, 0xCB, 0xCC, 0xCD)
EXP40_INSTRUMENTATION_SLOTS = EXP30B_INSTRUMENTATION_SLOTS + EXP40_NEW_SLOTS

# Measured CI backfill (G3 receipt): first 16 hex of the exp40 package
# kernel.macho sha256 6e4dc340cd2e8f48386b2aa9402de063f7fc46b5f4433acc
# 191df271fc5a0639 (package run 48968635211, pinned in exp40-binding.json
# kernel_sha / kernel_prefix). Reusing the 30B value 9d63edf8680cdc46 is
# forbidden (compare-plan §0). Single-point constant: the PAGE_CONTRACTS
# key below goes through this same constant; the run-plan mapping table
# is backfilled in the G7 batch (three write points).
EXP40_KERNEL_PREFIX = "6e4dc340cd2e8f48"

# Branch tokens frozen at G4 landing (2026-12-12 review): the criteria
# name the branches but never freeze the emitted label strings; the 18
# labels below follow the criteria branch names one-to-one, and the
# machine-checkable truth is expected.tsv + probe-matrix.json in
# tests/fixtures/exp40-probe-pages (same discipline as the exp30b
# 45-page draft tokens frozen at their landing).
EXP40_BRANCH_TOKENS = (
    "M1-REGISTER-HANG", "M1-FSADD-FAILED", "M1-GAP-SEGMENT-A",
    "H1-PINNED", "M3-B-LOST-WAKEUP", "M2-BUF-WAIT", "M2-TAIL-WAIT",
    "M2-RONLY-SKIP-FLUSH", "M2-EARLY-LADDER", "POST-FLUSH-HANG",
    "M4-BUSY-LOOP", "M5-IO-ATTRIBUTES", "M5-PROBE-TAIL", "M5-VNODE-LABEL",
    "M5-TAIL-PASS", "ENODEV-RECUR",
    "INCONCLUSIVE-UNLISTED", "RESERVED_SLOT_VIOLATION",
)

SLOT_LABELS.update({
    0xC5: "exp40 S1 hfs_register stage cursor (1..4, 0xE0|ret=fail)",
    0xC6: "exp40 S2 vfs_mountroot cursor (1/2/0x1X/0x2X/5/6/7/8/0xE0|e)",
    0xC7: "exp40 S3 buf_biowait entry count (+1 bias, readback n = n-1)",
    0xC8: "exp40 S4 last-wait bp pointer, bit0 = woke mark (A2)",
    0xCA: "exp40 S5 sub=low32 submit / done=high32 complete (A3 3-exit)",
    0xCB: "exp40 S6 hfs_mountfs stage cursor (write-once 1..7)",
    0xCC: "exp40 S7 success-tail ladder (0/1/2/3, A1)",
    0xCD: "exp40 S8 vnode_label pre=1 / post=2|(err<<8)",
})

# Kernel heap VA sanity window for the stripped 0xC8 pointer (A2/D1:
# vm_param.h:179 VM_MIN_KERNEL_ADDRESS; sanity annotation only, M0 item 8
# explicitly non-hard, never a criterion).
EXP40_VA_MIN = 0xFFFFFFE000000000
EXP40_VA_MAX = 0xFFFFFFF3FFFFFFFF
ENODEV_ENCODED = 0xEF000006  # root-mount-probe: 0xEF000000 | ENODEV(6)


def _exp40_c6_legal(v: int) -> bool:
    """M0 item 4 (D2 full anchor-line definition): plain cursor set,
    0x10|(i<<8)|t pre-call and 0x20|(i<<8)|e post-call forms with i>=1
    (low byte carries the 0x10/0x20 tag bit), and 0xE0|e bdevvp failure."""
    if v in (0, 1, 2, 5, 6, 7, 8):
        return True
    if 0xE0 <= v <= 0xFF:
        return True
    # pre form 0x10|(i<<8)|t carries bit4, post form 0x20|(i<<8)|e
    # carries bit5; either tag bit plus idx = v>>8 >= 1.
    return v >= 0x100 and (v & 0x30) != 0 and (v >> 8) >= 1


def _exp40_c5_legal(v: int) -> bool:
    return v in (0, 1, 2, 3, 4) or 0xE1 <= v <= 0xFF


def _exp40_cd_legal(v: int) -> bool:
    return v in (0, 1) or ((v & 0xFF) == 2 and (v >> 16) == 0)


def adjudicate_exp40(raw: bytes) -> tuple[str, list[str], list[str]]:
    """exp-40 criteria (m0-m6-criteria.md v2, frozen evaluation order
    M0 -> M1 -> M2 -> M3 -> M4 -> M5 -> M6). Returns (branch token,
    completeness/contradiction failures, output lines).

    rc decisions stay with the caller: reserved violation -> 2 (checked
    first, exp30b precedence inherited); fails non-empty -> 3
    (INCONCLUSIVE instrument defect, M0 any failure = no second boot
    shot); otherwise the branch token -> 0.

    Draft single-page operationalizations (registered in the G4 draft
    README, adjudication pending at G10 with real pages):
    - "0xCA stopped incrementing" (compare-plan §2 row 1) on a single
      page = sub-done >= 2 (M3-a form: completions stalled behind
      submissions); "still incrementing" (row 2) = |sub-done| <= 1.
      True stall confirmation needs two-window/rate_window evidence.
    - Intra-M3 order: M3-c (sub==0, path assumption broken) is checked
      before M3-a/M3-b because zero submissions excludes both.
    - compare-plan §2 row 3 (CC==3 + 0x67/0x68 both 0) is the family
      token POST-FLUSH-HANG; M5 tail sub-stage tokens refine it when
      0xC6/0xCD locate the hang (m0-m6 M2 cross / M5 rows).
    - compare-plan §2 row 4 (CC==1) is a listed rc0 branch; the m0-m6
      M2 cross "归 M6" is read as path-assumption review routing (the
      M6 rc3 bullet list does not include CC==1/CB==6).
    """
    g = lambda s: slot_value(raw, s)
    out: list[str] = []
    fails: list[str] = []
    c5, c6, c7, c8 = g(0xC5), g(0xC6), g(0xC7), g(0xC8)
    ca, cb, cc, cd = g(0xCA), g(0xCB), g(0xCC), g(0xCD)
    sub = ca & 0xFFFFFFFF
    done = ca >> 32
    vfs_ok = g(0x67)
    vfs_err = g(0x68)
    setconf = g(0x66)
    woke = (c8 & 1) == 1
    unawake = c7 >= 2 and c8 != 0 and not woke
    bp = c8 & ~1

    # ---- M0 instrument completeness (any failure = INCONCLUSIVE,
    # no second boot shot; prefix equality is the caller's rc1 layer,
    # canary is the caller's rc2 layer) ----
    is_knuf = raw[0x0000:0x0004] == b"KNUF" and b"panic(" in raw[:0x4000]
    panic = is_knuf or (b"panic(" in raw) or (b"Kernel data abort" in raw)
    if panic:
        fails.append("M0-2: panic 页,仪器现场不可判读")
    if not _exp40_c5_legal(c5):
        fails.append(f"M0-4: 0xC5={c5:#x} 越出合法值集 {{0..4}}∪{{0xE0|e,e∈[1,255]}}")
    if not _exp40_c6_legal(c6):
        fails.append(f"M0-4: 0xC6={c6:#x} 越出合法值集(D2 完整锚行定义)")
    if not (0 <= cb <= 7):
        fails.append(f"M0-4: 0xCB={cb:#x} 越出合法值集 {{0..7}}")
    if not (0 <= cc <= 3):
        fails.append(f"M0-4: 0xCC={cc:#x} 越出阶梯合法值集 {{0,1,2,3}}")
    if not _exp40_cd_legal(cd):
        fails.append(f"M0-4: 0xCD={cd:#x} 越出合法值集 {{0,1}}∪{{2|(e<<8)}}")
    if c7 >= 1 and c8 == 0:
        fails.append("M0-5: 0xC7>=1 而 0xC8==0:等待场景指针缺失,仪器缺失")
    if c7 == 0 and c8 != 0:
        fails.append("M0-5: 0xC7==0 而 0xC8 非零:配对自洽失败")
    if done > sub + 1:
        fails.append(f"M0-6: done={done} > sub+1={sub + 1}:S5 反单调锁(±1 带宽外)")
    # M0-7 勘正(2026-12-15,RULING-M0-7-ERRATUM):冻结文 :49 原文是
    # 「0xCC∈{1,2} 而 0xCB<6」;cb!=6 系转录偏离,把 probe-v2 ronly
    # 合法终态(CC=1 存于 ronly 判断前,hfs_free 后 CB=7)误判死。
    if cc in (1, 2) and cb < 6:
        fails.append(f"M0-7: 0xCC={cc} 而 0xCB={cb}<6:阶梯一致性矛盾")
    if cc == 3 and cb not in (6, 7):
        fails.append(f"M0-7: 0xCC==3 而 0xCB={cb}∉{{6,7}}:阶梯矛盾(窄窗 CB==6 容许)")

    # ---- M6 contradiction locks (single-page provable subset; the
    # write-once cursor regression bullet needs two windows and is not
    # decidable here, registered as such) ----
    cd_post = (cd & 0xFF) == 2 and cd >= 2
    c6_post_success = c6 >= 0x100 and (c6 & 0x20) != 0 and (c6 & 0xFF) == 0x20
    if c6 == 8 and vfs_ok == 0:
        fails.append("M6: 0xC6==8 而 0x67==0:成功返回与里程碑矛盾")
    if vfs_err != 0 and c5 == 0 and c6 == 0:
        fails.append("M6: 0x68 非零而 0xC5/0xC6 全零:错误码无来源")
    if cd_post and c6 not in (7, 8):
        fails.append(f"M6: 0xCD==2 族而 0xC6={c6:#x} 不为 7/8")
    # M6 盲区勘正(2026-12-15,RULING-M6-RONLY-ERRATUM):冻结文 :101 蕴含
    # 前提对 ronly 路径错(与 :70 同根);probe-v2 C6 写序 5/6/7/8 全在
    # vfs_mountroot 成功路径与 hfs flush 无关,CC==1 且 CB==7 配
    # C6∈{5,6,7} 是合法真实页,豁免;CC==0/2 仍真矛盾保持拦截。
    if cc < 3 and c6 in (5, 6, 7) and not (cc == 1 and cb == 7):
        fails.append(f"M6: 0xCC={cc}<3 而 0xC6∈{{5,6,7}}:M5 蕴含矛盾(尾段须 flush 已完成;CC==1 且 CB==7 ronly 终态豁免)")
    if c6 == 7 and cd_post and vfs_ok == 0:
        fails.append("M6: 0xC6==7 且 0xCD==2 族而 0x67==0:尾段全过与里程碑矛盾")
    if 0xE0 <= c5 <= 0xFF and vfs_err == 0:
        fails.append("M6: 0xC5==0xE0|ret(vfs_fsadd 失败)而 0x68 仍 0:应写 ENODEV")
    if c6_post_success and unawake:
        fails.append("M6: 0xC6==0x20|(i<<8)|0 成功返回而 0xC8 未醒:mountroot 外新等待,矛盾")

    if fails:
        return "INCONCLUSIVE-INSTRUMENT", fails, out

    # ---- decode outputs (bias / bit0 strip / A3 coverage caliber) ----
    waits = c7 - 1 if c7 >= 1 else 0
    out.append(f"S3 等待次数={waits} (0xC7 读回 {c7},+1 偏置)")
    out.append(f"S4 bp={bp:#x} 已醒={woke} (bit0 剥除,A2/D1;规格 bit63 恒空操作禁判读)")
    out.append(f"S5 sub={sub} done={done} sub-done={sub - done} (±1 带宽;done 三出口全覆盖 A3,无早退盲区)")
    out.append(f"游标: C5={c5:#x} C6={c6:#x} CB={cb} CC={cc} CD={cd:#x}")
    if woke:
        if EXP40_VA_MIN <= bp <= EXP40_VA_MAX:
            out.append("M0-8 sanity: 剥位指针落内核堆 VA 区间(非硬判据)")
        else:
            out.append(f"M0-8 sanity 警告: 剥位指针 {bp:#x} 不在内核堆 VA 区间(仅标注,非硬判据)")

    # ---- M1 registration-segment hang (H4) ----
    if c5 in (1, 2, 3) and c6 == 0:
        out.append(f"M1: 挂在 y35a_hfs_register 游标 {c5} 对应调用内(1=vfs_fsadd 2=hfs_init_zones 3=hfs_sysctl_register)")
        return "M1-REGISTER-HANG", fails, out
    if 0xE0 <= c5 <= 0xFF:
        out.append("M1: vfs_fsadd 失败但循环继续,hfs 未注册;0x68 已写错误码")
        return "M1-FSADD-FAILED", fails, out
    if c5 == 4 and c6 == 0:
        out.append("M1: 注册全过,挂在 bsd_init 段 A 出口到 vfs_mountroot 入口之间(含 order37 插入点),该缝隙无既有仪器")
        return "M1-GAP-SEGMENT-A", fails, out
    if c5 == 0 and setconf == 0x66 and c6 == 0:
        out.append("M1: 未进入 y35a_hfs_register,挂点更早;禁现场发明解释")
        return "INCONCLUSIVE-UNLISTED", fails, out

    # ---- compare-plan §2 row 6: ENODEV recurrence ----
    if vfs_err == ENODEV_ENCODED:
        out.append("§2 行6: 0x68=ENODEV 复现,与 exp-31 不同型;查 exp40 清单与 fallback-v3 链差,禁双变量归因(30B 教训)")
        return "ENODEV-RECUR", fails, out

    # ---- M2/M3: buf wait confirmed, S7 first scene has priority ----
    if cc == 2:
        out.append("S7 第一现场: 0xCC==2,flush(HFS_FVH_WAIT) 已调用未返回(A1)")
        if unawake:
            if sub == 0:
                out.append("M3-c: sub==0 而等待在场,等待的 buf 不经 spec_strategy,路径假设错;禁现场发明解释")
                return "INCONCLUSIVE-UNLISTED", fails, out
            if sub - done >= 2:
                out.append("§2 行1: CC=2 终值 + 0xC8 未醒 + 0xCA 停滞(单页口径 sub-done>=2)三条件联合,H1 直接证据钉死")
                out.append("H1 钉死须三条件联合;CC=2 单独必要非充分。真停滞确认待两窗/rate_window 佐证(G10)")
                return "H1-PINNED", fails, out
            out.append("§2 行2: CC=2 而 |sub-done|<=1,I/O 在完成但唤醒丢失(M3-b 丢唤醒),非 H1 原形")
            return "M3-B-LOST-WAKEUP", fails, out
        out.append("CC==2 而末次等待已醒或无等待:§2 未列形态")
        return "INCONCLUSIVE-UNLISTED", fails, out

    if unawake:
        out.append("M2: 0xC7>=2 且 0xC8 bit0==0,末次 buf_biowait 未返回,挂起=无期限 buf 等待(H1 证实)")
        if cc == 3 and cb == 7 and c6 in (5, 6):
            out.append("M2 交叉: CB=7 CC=3 C6∈{5,6},mountfs 已成功,等待在段 E 尾段")
            branch = "M2-TAIL-WAIT"
        elif cc == 0:
            if c6 >= 0x100 and (c6 & 0x10) != 0 and cb in (2, 3, 4):
                out.append(f"M2 交叉: 等待发生在 hfs_mountfs 第 {cb - 1} 阶段读之后(CB=2 首 VH/MDB 读;CB=3 首读后;CB=4 第二 MDB 读后)")
            elif cb in (5, 6):
                out.append("M2 交叉: CB∈{5,6} 且 CC=0,等待在 journal 决定点之后或 MountHFSPlusVolume 内(B-tree/catalog buf 读)")
            branch = "M2-BUF-WAIT"
        else:
            out.append("未列的未醒组合(CC 非 0/3 或 CB 非 7)")
            return "INCONCLUSIVE-UNLISTED", fails, out
        if sub == 0:
            out.append("M3-c: sub==0 而等待在场,路径假设错")
            return "INCONCLUSIVE-UNLISTED", fails, out
        if sub - done >= 2:
            out.append("M3-a: sub-done>=2,提交后 strategy 未完成/未被调;查 spec_strategy→mdevstrategy 路由")
        else:
            out.append("M3-b: |sub-done|<=1 且未醒,丢唤醒竞态;离线审 buf_mtxp 窗口与同 bp 复用")
        return branch, fails, out

    # ---- compare-plan §2 row 3 family (CC==3, 0x67/0x68 both 0),
    # refined by M5 tail sub-stage location ----
    if cc == 3 and vfs_ok == 0 and vfs_err == 0:
        if c6 == 5:
            out.append("M5: 停在 vfs_init_io_attributes 内(DK ioctl 族);§2 行3 族:flush 已完成仍不返回")
            return "M5-IO-ATTRIBUTES", fails, out
        if cd == 1:
            out.append("M5: vnode_label 内挂起(H5 证实);只读审 phase-a-amfi mac_vnode_label 钩子")
            return "M5-VNODE-LABEL", fails, out
        if c6 == 6:
            out.append("M5: 停在 VFS_START 返回后的 getattr/能力探测段;§2 行3 族")
            return "M5-PROBE-TAIL", fails, out
        out.append("§2 行3: CC=3 + 0x67/0x68 双 0,flush 已完成仍不返回,挂点在成功尾之后;焦点转 hfs_mountroot 后续/launchd 前链")
        return "POST-FLUSH-HANG", fails, out

    # ---- compare-plan §2 row 4 ----
    if cc == 1:
        out.append("§2 行4: root 只读挂载,flush 未执行;ramdisk 读写属性单变量方向已撤销(RULING-M0-7-ERRATUM)")
        out.append("M2 交叉注记(勘正 2026-12-15): 4903 vfs_rootmountalloc_internal 初挂 root 即置 MNT_RDONLY(vfs_subr.c :1022),CC==1 是预期行为;冻结表 :70「预期 ronly==0」条款错,勘误以 RULING-M0-7-ERRATUM.md 为据,冻结原文不回改;CB==7 且 CC==1 为 ronly 合法终态")
        return "M2-RONLY-SKIP-FLUSH", fails, out

    # ---- M4 busy loop (H2) ----
    if c7 == 1 and c6 >= 0x100 and (c6 & 0x10) != 0 and cb <= 4 and cc == 0:
        s86 = g(0x86)
        start = g(0x88)
        last = g(0x8E)
        rate_note = "0x86 增量不可算"
        if start != 0 and last > start:
            hz = s86 / ((last - start) / TIMER_FREQ_HZ)
            rate_note = f"0x86 全程速率={hz:.1f} Hz" + (">100 Hz,CPU 忙转佐证" if hz > 100 else "(<=100 Hz,忙转佐证不足)")
        out.append(f"M4: 零次 buf 等待停在 hfs 计算段(CB={cb});{rate_note};对 MountHFSPlusVolume/B-tree 加带上界迭代计数槽")
        return "M4-BUSY-LOOP", fails, out

    # ---- M5 tail-all-pass (0x67 same-truth required, else M6 above) ----
    if c6 == 7 and cd_post and vfs_ok != 0:
        out.append("M5: 尾段全过,0x67 同真;R6 纪律:挂起消失只可判时序敏感进 ADJUDICATION,禁宣布修复")
        return "M5-TAIL-PASS", fails, out

    # ---- compare-plan §2 row 5: CC==0 early ladder ----
    if cc == 0:
        ladder = (("CB", cb), ("C6", c6), ("C5", c5))
        out.append(f"§2 行5: 未达成功尾,按 S1-S6 阶梯定位最后到达槽:CB={cb} C6={c6:#x} C5={c5:#x} C7={c7} CA={ca:#x}")
        return "M2-EARLY-LADDER", fails, out

    out.append("判据矩阵未覆盖组合;R6 纪律:挂起消失只可判时序敏感进 ADJUDICATION;禁读成 H1 证实")
    return "INCONCLUSIVE-UNLISTED", fails, out
# --- exp-41 contract (order-40 sysctl-register probe; truth sources =
# evidence/device-runs/Y35A-EXP-20261213-41/DESIGN.md with the three
# cursor errata notes, and the frozen probe patch
# patches/xnu/native-y35a-sysctl-register-probe-v1.patch sha 6b49ec7b...).
# Generation discrimination stays pinned to the expected KERNEL_PREFIX;
# new-slot presence never decides the generation (exp30b §5.8 inherited).
EXP41_NEW_SLOTS = (0xCE, 0xCF, 0xD0, 0xD1)
EXP41_INSTRUMENTATION_SLOTS = EXP40_INSTRUMENTATION_SLOTS + EXP41_NEW_SLOTS

# Measured CI backfill: first 16 hex of the exp41 native kernel sha256
# 468a4f48f01ea4e22e2c87dbf33fea20661640fd6b167b6c7c3d2b151b954d36
# (native run 49086810539, head 02b9340, receipt
# round-exp41-native-build-20261213-1640: candidate zip mach == kernel
# zip mach byte-equal). The package-side kernel.macho + boot3.img
# embedded-prefix equality is the G3 confirmation step, never a second
# truth source. Reusing the 30B 9d63edf8680cdc46 or exp40
# 6e4dc340cd2e8f48 values is forbidden.
EXP41_KERNEL_PREFIX = "468a4f48f01ea4e2"

# Measured CI backfill (exp42 sixth key, m42 re-dispatch erratum): first
# 16 hex of the exp42 native kernel sha256
# 7566d8da7f2f9c0321cc9f48bc2ab801a9871d2f709b3e45c8a67b0edd427cf7
# (native run 49185493956, head 9de27909, manifest sha256 892f22cf...
# pinned by native-build-plan; receipts m42-49185493956-kernel /
# m42-49185493956-candidate: candidate zip mach == kernel bytes
# byte-equal). The pre-rebind build 49174127143 prefix f32de9dbc3a9f201
# is retired and forbidden: the two kernels differ only in build
# metadata (LC_UUID + version timestamp, __LINKEDIT debug-map offsets);
# __TEXT_EXEC and all data segments are byte-equal. The package-side
# kernel.macho + boot3.img embedded-prefix equality is the G3
# confirmation step, never a second truth source. Reusing the 30B
# 9d63edf8680cdc46, exp40 6e4dc340cd2e8f48, exp41 468a4f48f01ea4e2 or
# retired pre-rebind f32de9dbc3a9f201 values is forbidden. Order 41 adds
# the idempotence guard only (zero new stores), so the exp42 slot set
# inherits EXP41_INSTRUMENTATION_SLOTS verbatim and the slot-set-equality
# mode discrimination routes exp42 pages through the exp41 adjudication
# table (post-erratum 9-version) with zero new adjudication lines.
EXP42_KERNEL_PREFIX = "7566d8da7f2f9c03"

# --- exp-43 contract (order-42 pthread NULL guard + order-43 launchd
# window cursors; truth sources =
# evidence/device-runs/Y35A-EXP-20261215-43/DESIGN.md pre-registered
# seventh-key clause and the frozen patch pair
# native-y35a-pthread-shim-null-guard-v1.patch sha 5523bd57... /
# native-y35a-launchd-window-probe-v1.patch sha e4c64bfb...). The
# exp40/41 frozen tables stay untouched; the exp43 contract is an
# independent row. Generation discrimination stays pinned to the
# expected KERNEL_PREFIX (exp30b §5.8 inherited).
#
# Measured CI backfill (native run 49407581796, head
# d21c2ef31301ae7dedbbf6dd88867ff837139501): first 16 hex of the exp43
# native kernel sha256
# db3d6604aae35aeaa7897b4b62355113a588e5b8127677f570172065faeaa5db
# (mach.development.t7001.unstripped 13435000 B; candidate artifact id
# 16816323368, zip digest sha256:f18e1551..., kernel-artifact.json
# sha256 field equals the macho bytes shasum). The package-side
# kernel.macho + boot3.img embedded-prefix equality is the G3
# confirmation step, never a second truth source. Reusing any prior
# generation's value (30B 9d63edf8680cdc46, exp40 6e4dc340cd2e8f48,
# exp41 468a4f48f01ea4e2, exp42 7566d8da7f2f9c03, retired pre-rebind
# f32de9dbc3a9f201) is forbidden.
EXP43_KERNEL_PREFIX = "db3d6604aae35aea"

# 28-slot exp42 contract inherited verbatim (order 41 guard adds no
# stores) + 8 new slots = 36. Markers (TMARK/BMARK store value = slot
# number itself, unhit = 0): 0xC2 pth_proc_hashinit NULL-guard hit,
# 0xC9 pth_proc_hashdelete NULL-guard hit, 0xD2 cursor A
# (bsd_utaskbootstrap 前), 0xD3 cursor B (cloneproc 返回后).
# Snapshots: 0xD4/0xD5 = A-point 0x86/0x8E, 0xD6/0xD7 = B-point
# 0x86/0x8E; legality = monotonicity B >= A when both cursors are set.
EXP43_NEW_SLOTS = (0xC2, 0xC9, 0xD2, 0xD3, 0xD4, 0xD5, 0xD6, 0xD7)

# DESIGN row-5a erratum (RULING-EXP43-ROW5-REACHABILITY): the shim
# syscall stub range measured by nm -n on the exp43 candidate macho
# (local rehearsal caliber; formal CI re-verification PENDING, logged
# in DESIGN). _bsdthread_create .. _psynch_rw_downgrade, next symbol
# _kdp_pthread_find_owner marks the exclusive end. fchdir/chdir live
# elsewhere and stay out (DESIGN wording: bsdthread/psynch family only).
EXP43_SHIM_STUB_RANGE = (0xFFFFFFF00751D1F0, 0xFFFFFFF00751D5C4)
EXP43_INSTRUMENTATION_SLOTS = EXP41_INSTRUMENTATION_SLOTS + EXP43_NEW_SLOTS
EXP43_MARKER_SLOTS = (0xC2, 0xC9, 0xD2, 0xD3)

SLOT_LABELS.update({
    0xC2: "exp43 pth_proc_hashinit NULL-guard hit (marker=0xC2)",
    0xC9: "exp43 pth_proc_hashdelete NULL-guard hit (marker=0xC9)",
    0xD2: "exp43 cursor A before bsd_utaskbootstrap (marker=0xD2)",
    0xD3: "exp43 cursor B after cloneproc return (marker=0xD3)",
    0xD4: "exp43 A-point snapshot of 0x86 rtclock_intr count",
    0xD5: "exp43 A-point snapshot of 0x8E mach_absolute_time ticks",
    0xD6: "exp43 B-point snapshot of 0x86 rtclock_intr count",
    0xD7: "exp43 B-point snapshot of 0x8E mach_absolute_time ticks",
})

# exp47 reservation (labels only; no PAGE_CONTRACTS key until the CI kernel
# prefix is known, so the closed seven-key contract stays frozen): static
# libpthread-330.250.2 registration in bsd_init before pthread_init().
EXP47_NEW_SLOTS = (0xDE, 0xDF)
SLOT_LABELS.update({
    0xDE: "exp47 about to call static pthread_start (marker=0xDE)",
    0xDF: "exp47 pthread_kext_register observed, pthread_functions set (marker=0xDF)",
    0xDB: "cpu1ro probe stage/state word (magic 0x43509500xxxxxxxx)",
    0xDC: "cpu1ro boot MPIDR_EL1",
    0xDD: "cpu1ro boot MIDR_EL1",
    0xE5: "cpu1beacon magic written by CPU1 (0x435095000000c100)",
    0xE6: "cpu1beacon/scmprobev2 last raw x0",
    0xE7: "cpu1beacon/scmprobev2 last raw x1",
    0xE8: "cpu1beacon/scmprobev2 stage/status word",
    0xF8: "cpu1ro ResetHandlerData physical address",
    0xF9: "cpu1ro ResetHandlerData.cpu_data_entries",
    0xFA: "cpu1ro CpuDataEntries[0].cpu_data_paddr",
    0xFB: "cpu1ro CpuDataEntries[1].cpu_data_paddr",
    0xFC: "cpu1ro acc0 (0x0b088000+0x04/+0x14)",
    0xFD: "cpu1ro acc1 (0x0b098000+0x04/+0x14)",
    0xFE: "cpu1ro l2   (0x0b008000+0x14/+0x18)",
    0xFF: "cpu1ro saw2 (0x0b012000+0xfd0)",
})


# ---- M7 iOS 12 bringup row ------------------------------------------
#
# M7 is the r208 ios12 bringup chain (ci/native-build-manifest.r208-
# ios12-bringup-v35 .. v45), not an exp generation. Until this row the
# eleven M7 kernels had no contract at all, so every M7 page was refused
# by the fail-closed branch below with "prefix ... not in
# PAGE_CONTRACTS" and never adjudicated. This row closes that gap.
#
# The set is MEASURED, not derived. It was taken from the 21 candidate
# pages under m7-v35-runs .. m7-v45-runs: all 21 carry byte-identical
# slot sets (diff 0/+0), so the row is one set, not one per build. It is
# 193 slots: 39 that also appear in an exp row, plus 154 M7-only slots.
# It is NOT EXP43 + a delta, and must not be written that way: exp slots
# 0x61, 0x63, 0xC2 and 0xC9 are absent here because those 21 pages never
# carry them (0xC2/0xC9 are exp43 pthread hash-guard markers and 0x52
# stays zero because order 47 registers pthread_functions before
# pthread_init runs, so the exp43 row-1 guard would misfire on a healthy
# M7 page -- see adjudicate_m7 row 1).
#
# Every slot below is non-zero on all 21 measured pages (checked per
# slot: 193/193 always non-zero, 0 sometimes), which is what makes the
# completeness gate in adjudicate_m7 exact rather than a floor.
#
# Slot names, by manifest order, are recorded in
# evidence/m7-slot-contract-provenance.md. Neither EXP30_CONDITIONAL_SLOTS
# entry belongs to this mandatory row. SMP pages handle 0x63 separately.
M7_INSTRUMENTATION_SLOTS = (
    0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0A, 0x0B, 0x0C,
    0x0D, 0x0E, 0x0F, 0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x19,
    0x1B, 0x1D, 0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26, 0x27, 0x28, 0x29,
    0x2A, 0x2B, 0x2C, 0x2D, 0x2E, 0x2F, 0x31, 0x32, 0x33, 0x34, 0x35, 0x36,
    0x37, 0x38, 0x39, 0x3A, 0x3B, 0x3C, 0x3D, 0x3E, 0x3F, 0x40, 0x41, 0x42,
    0x43, 0x44, 0x45, 0x46, 0x47, 0x48, 0x49, 0x4A, 0x4B, 0x4C, 0x4D, 0x4E,
    0x4F, 0x50, 0x51, 0x53, 0x54, 0x56, 0x57, 0x58, 0x59, 0x5A, 0x5B, 0x5C,
    0x5D, 0x5E, 0x5F, 0x60, 0x62, 0x64, 0x65, 0x66, 0x67, 0x69, 0x6A, 0x6B,
    0x6C, 0x6D, 0x6E, 0x71, 0x72, 0x73, 0x74, 0x75, 0x76, 0x77, 0x78, 0x79,
    0x7A, 0x7B, 0x7C, 0x7D, 0x7E, 0x7F, 0x80, 0x81, 0x82, 0x83, 0x84, 0x85,
    0x86, 0x87, 0x88, 0x89, 0x8A, 0x8B, 0x8D, 0x8E, 0x8F, 0x90, 0x91, 0x92,
    0x96, 0x98, 0x9E, 0x9F, 0xA0, 0xA1, 0xA2, 0xA5, 0xA7, 0xA8, 0xA9, 0xAA,
    0xAB, 0xAD, 0xAE, 0xAF, 0xB0, 0xB1, 0xB2, 0xB3, 0xB4, 0xB5, 0xB6, 0xB7,
    0xB9, 0xBC, 0xBD, 0xBE, 0xBF, 0xC1, 0xC3, 0xC4, 0xC5, 0xC6, 0xC7, 0xC8,
    0xCA, 0xCB, 0xCC, 0xCD, 0xCE, 0xCF, 0xD0, 0xD1, 0xD2, 0xD3, 0xD4, 0xD5,
    0xD6, 0xD7, 0xDE, 0xDF, 0xE2, 0xE3, 0xE4, 0xEB, 0xEC, 0xF4, 0xF5, 0xF6,
    0xF7,
)

# Only a proven v116/v117 four-core boot may skip the entire root wait path.
BRINGUP4C_PREFIXES = ("ab2fca837e0c777a", "744e8b792d24492d")
WAIT_SLOTS = (
    0x4D, 0x4E, 0x4F, 0x69, 0x6A, 0x76, 0x77, 0x79, 0x7A, 0x7B, 0x7C, 0x7D,
    0x7E, 0x7F, 0x80, 0x81, 0x82, 0x88, 0x89, 0x8A, 0x8B, 0x8D, 0x8F, 0xB3,
    0xB4, 0xB5, 0xB6, 0xB7, 0xB9, 0xC3, 0xC4,
)

# Measured kernel prefixes, one per M7 generation. Each value is the
# 16-hex prefix read from that generation's own decode.txt identity line
# ("prefix <hex> not in PAGE_CONTRACTS"), i.e. the first 8 bytes of the
# built kernel.macho sha256 embedded in the page. One key per build, not
# a tuple and never a wildcard: the lookup at main() is an exact dict get
# and the whole point of the frozen table is that an unmeasured kernel is
# refused. Values are in manifest order; a later generation is added here
# only after its own page has been measured.
M7_KERNEL_PREFIXES = {
    "60fb86e35bf0f1de": "m7-v96-devrun",
    "63bb1e276fee2633": "m7-v95-devrun",
    "596e62f4f10f5262": "m7-v94-devrun",
    "a0fed6bc1130ff66": "m7-v93-devrun",
    "5d855e4930c8e9a1": "m7-v92-devrun",
    "8bc21c3808817062": "m7-v91-devrun",
    "5015262a9bb27c16": "m7-v90-devrun",
    "62c04458e577d89c": "m7-v89-devrun",
    "75d6d8cee2ad6946": "m7-v88-devrun",
    "0a1e6c26d9faebfd": "m7-v87-devrun",
    "36bcaa29213babc8": "m7-v86-devrun",
    "7eae43fd45bcb4d1": "m7-v85-devrun",
    "771ad0633bdeffef": "m7-v84-devrun",
    "7c99a3a4f4d385dc": "m7-v83-devrun",
    "8522b037bb4ac5d9": "m7-v82-devrun",
    "c540805a584ced77": "m7-v81-devrun",
    "1be7abb0aa78c620": "m7-v80-devrun",
    "5c188aaa8f48586d": "m7-v79-devrun",
    "e6d4870f9241af5c": "m7-v78-devrun",
    "8f9cb5ac17ebf7ce": "m7-v77-devrun",
    "0fd97509639b0f55": "m7-v76-devrun",
    "01d38f2e3ba9aa07": "m7-v75-devrun",
    "1e5bcd3b9b06053e": "m7-v74-devrun",
    "f3a3fd7698dd4241": "m7-v73-devrun",
    "e9fdf4a956e33f84": "m7-v72-devrun",
    "f7b47ab903ad309a": "m7-v71-devrun",
    "271820f5789edcfd": "m7-v70-devrun",
    "9555382bdf19300f": "m7-v69-devrun",
    "464d4d1ce4bd8f93": "m7-v68-devrun",
    "6acb5e0299eb6207": "m7-v67-devrun",
    "a200429738b2fbab": "m7-v66-devrun",
    "260d48359854da83": "m7-v65-v65manifest",
    "5e868b1b5146d556": "m7-v64-v60manifest",
    "fff6c55e894554d0": "r208-ios12-bringup-v63",
    "22c2d7eb070eea32": "r208-ios12-bringup-v62",
    "77b0e4d26bfbc9b3": "r208-ios12-bringup-v61",
    "a1067f8141e6d272": "r208-ios12-bringup-v60-gate6",
    "dcfbc7a78d8c3d6a": "r208-ios12-bringup-v60",
    "488961ef25ab2ce7": "r208-ios12-bringup-v58",
    "a6010014efa86dd2": "r208-ios12-bringup-v57",
    "708b20e7bcd9f2ca": "r208-ios12-bringup-v55",
    "599662fcd1cf9f93": "r208-ios12-bringup-v54",
    "0204795a8ca28089": "r208-ios12-bringup-v53",
    "5baba052769c1a65": "r208-ios12-bringup-v35",
    "212fb5d8ca455fd4": "r208-ios12-bringup-v36",
    "e1c39fe09e6810b1": "r208-ios12-bringup-v37",
    "5d32b75bde69495a": "r208-ios12-bringup-v38",
    "73cbf68630b1c980": "r208-ios12-bringup-v39",
    "7da6883ae96c8f33": "r208-ios12-bringup-v40",
    "98df87eba7179174": "r208-ios12-bringup-v41",
    "91faf2c16fcc5d83": "r208-ios12-bringup-v42",
    "d5b28be72af4d225": "r208-ios12-bringup-v43",
    "323c15bf2f721432": "r208-ios12-bringup-v44",
    "58b33c19fb1b4bb0": "r208-ios12-bringup-v45",
    "c2ff29152f1bc51d": "r208-ios12-bringup-v47",
    "132dfc565b7cc1d3": "r208-ios12-bringup-v47-sbtrace",
    "2f6c6f68d2219d96": "r208-ios12-bringup-v47-swapwait",
    "d0adc4d157e5d792": "r208-ios12-bringup-v47-sbargs",
    "b0bb92001f942fa7": "r208-ios12-bringup-v47-swap0",
    "e484fa687a66d751": "r208-ios12-bringup-v47-swapsem",
    "3f34b7af707b5887": "r208-ios12-bringup-v48",
    "b62d59e3ff80e957": "r208-ios12-bringup-v49",
    "80fe5764f6372922": "r208-ios12-bringup-v52",
}


def adjudicate_m7(
    raw: bytes, *, allow_no_wait: bool = False,
) -> tuple[str, list[str], list[str]]:
    """M7 ios12 bringup criteria. Returns (branch token, failures, lines);
    rc decisions stay with the caller.

    Two fail-closed gates run before any judgement, and both return a
    failure rather than a pass:

      gate 1  completeness: every slot declared in M7_INSTRUMENTATION_SLOTS
              must be non-zero by default (193/193 on all 21 measured
              pages). Bringup4C can exempt only the entire WAIT_SLOTS
              group, with independent evidence of a successful boot.
      gate 2  closure: no non-zero slot may exist outside the declared
              set (the reserved 0xC0 canary excepted, which is checked by
              the caller). Without this gate the row would be a floor, not
              a closed set, and a page carrying stores the contract never
              declared would still adjudicate clean.

    This function must never be reachable with a contract whose slot tuple
    is not M7_INSTRUMENTATION_SLOTS. A key added without a branch would fall
    through every mode flag into the legacy exp-30 tail and return rc 0 with
    no adjudication at all, which is fail-OPEN. The branch and the gates are
    one unit; see tests/test_y35a_m7_decoder_key.py.
    """
    g = lambda s: slot_value(raw, s)
    out: list[str] = []
    fails: list[str] = []
    declared = set(M7_INSTRUMENTATION_SLOTS)

    # ---- gate 1: completeness ----
    zero = [s for s in M7_INSTRUMENTATION_SLOTS if g(s) == 0]
    markers = (0x6D, 0x71, 0x72, 0x73, 0x74, 0x75, 0x78, 0x66, 0x67, 0x5E, 0x5F)
    if (allow_no_wait and tuple(zero) == WAIT_SLOTS
            and all(g(s) == s for s in markers)
            and g(0x68) == 0 and g(0xC6) == 8 and g(0xCB) == 7 and g(0xCD) == 2):
        out.append("M7: Bringup4C wait-window absent, 31 conditional slots zero")
    elif zero:
        fails.append("M7-completeness: declared slot(s) zero: "
                     + ", ".join(f"0x{s:02X}" for s in zero))

    # ---- gate 2: closure (0xC0 is the caller-checked canary) ----
    extra = [s for s in range(0x01, 0x100)
             if s not in declared and s != 0xC0 and g(s) != 0]
    if extra:
        fails.append("M7-closure: non-zero slot(s) outside the declared set: "
                     + ", ".join(f"0x{s:02X}" for s in extra))

    if fails:
        return "M7-INSTRUMENT-DEFECT", fails, out

    # ---- branch facts, in fixed order, each a recorded observation ----
    # The bringup is judged on what the page proves, not on a hoped-for
    # end state. Each line is a stable token so the branch is diffable
    # across generations.
    c5 = g(0xC5)
    ce, cf, d0, d1 = g(0xCE), g(0xCF), g(0xD0), g(0xD1)
    c6, c7, cb, cc, cd = g(0xC6), g(0xC7), g(0xCB), g(0xCC), g(0xCD)
    c8 = g(0xC8)
    load_init = g(0x5E)
    vfs_ok, vfs_err = g(0x67), g(0x68)
    setconf = g(0x66)

    out.append(f"M7-sysctl: setconf=0x{setconf:x} vfs_mount_ok=0x{vfs_ok:x} "
               f"vfs_err=0x{vfs_err:x} load_init=0x{load_init:x}")
    out.append(f"M7-cursor: c5=0x{c5:x} ce=0x{ce:x} cf=0x{cf:x} "
               f"d0=0x{d0:x} d1=0x{d1:x}")
    out.append(f"M7-mount: c6=0x{c6:x} cb=0x{cb:x} cc=0x{cc:x} cd=0x{cd:x}")

    # Slot meanings reused verbatim from the exp40 row (SLOT_LABELS):
    # 0xC6 vfs_mountroot cursor, 0xCB hfs_mountfs stage cursor (1..7),
    # 0xCC success-tail ladder (0..3), 0xCD vnode_label pre=1 /
    # post=2|(err<<8). 0x5E is load_init_program entry.
    if not load_init:
        return "M7-NO-LOAD-INIT", fails, out
    if vfs_err and not vfs_ok:
        return "M7-VFS-MOUNT-FAILED", fails, out
    if not setconf:
        return "M7-SYSCONF-SHORT", fails, out
    # A boot that reached load_init with a mounted root still has to get
    # through hfs_mountfs (0xCB) and the vnode label step (0xCD) before
    # userspace is genuinely up. 0xCC is the success tail and may stay 0
    # on a healthy but early page, so it is recorded, never gated.
    if not cb:
        return "M7-HFS-MOUNTFS-NOT-REACHED", fails, out
    if not cd:
        return "M7-VNODE-LABEL-NOT-REACHED", fails, out

    # The page reached userspace with a mounted root, a completed sysctl
    # pass and a labelled root vnode. Everything past that point is
    # display and userspace behaviour, which this row records but does
    # not judge.
    out.append(f"M7-reached-userspace: c8=0x{c8:x} d1=0x{d1:x}")
    return "M7-REACHED-USERSPACE", fails, out


def adjudicate_exp43(raw: bytes) -> tuple[str, list[str], list[str]]:
    """exp-43 criteria (DESIGN pre-registered table, fixed evaluation
    order): row 1 instrument-not-effective -> row 2 new-slot legality
    (marker value sets + snapshot monotonicity) -> inherited exp41/exp40
    M0/M6 completeness (incl. M0-2 panic and the M0-7 cb<6 erratum) ->
    row 7 irq observation -> row 4 success triple -> row 6 window
    family -> inherited exp41 branch. Returns (branch token, failures,
    lines); rc decisions stay with the caller (reserved -> 2 first,
    fails -> 3, otherwise token -> 0).
    """
    g = lambda s: slot_value(raw, s)
    out: list[str] = []
    fails: list[str] = []
    c5 = g(0xC5)
    ce, cf, d0, d1 = g(0xCE), g(0xCF), g(0xD0), g(0xD1)
    c2, d2, d3 = g(0xC2), g(0xD2), g(0xD3)
    d4, d5, d6, d7 = g(0xD4), g(0xD5), g(0xD6), g(0xD7)

    # ---- row 1: instrument-not-effective. 0x52 is the order-21
    # pthread_init aux slot OUTSIDE the 36-slot contract; referencing
    # it here never extends the contract (DESIGN 行1 注). ----
    if c5 == 3 and ce == 0 and cf == 0 and d0 == 0 and d1 == 0:
        fails.append("M0-exp43: SR 四槽全零而 0xC5=3:仪器未生效,先审 patch 是否进链/宏是否编译")
    if g(0x52) == 0:
        fails.append("M0-exp43: 0x52 辅助槽(order-21 pthread_init,合同外)不命中:仪器链未运行,先审 patch 进链")
    if fails:
        return "INCONCLUSIVE-INSTRUMENT", fails, out

    # ---- row 2: new-slot value sets (marker semantics: hit value =
    # the slot number itself, unhit = 0) ----
    for s in EXP43_MARKER_SLOTS:
        v = g(s)
        if v not in (0, s):
            fails.append(f"M0-exp43: 0x{s:02X}={v:#x} 越出 marker 合法值集 {{0, 0x{s:02X}}}")
    # snapshot monotonicity only when both cursors are set: B unset
    # with zero B snapshots is DESIGN row 6 (window hang), not a
    # contradiction.
    if d2 != 0 and d3 != 0:
        if d6 < d4:
            fails.append(f"M0-exp43: 0xD6={d6} < 0xD4={d4}:B 点 count 快照单调违例,仪器矛盾")
        if d7 < d5:
            fails.append(f"M0-exp43: 0xD7={d7} < 0xD5={d5}:B 点时间戳快照单调违例,仪器矛盾")
    if fails:
        return "INCONCLUSIVE-INSTRUMENT", fails, out

    # ---- rows 2/3 inherited face: exp41 post-erratum value sets +
    # exp40 M0/M6 completeness (M0-2 panic intercept, M0-7 cb<6
    # erratum caliber) pass through verbatim; any failure -> rc3. ----
    branch41, fails41, out41 = adjudicate_exp41(raw)
    if fails41:
        # DESIGN row 5a (erratum): a Kernel data abort whose pc lands
        # inside the shims syscall stub range is the pre-registered
        # PTH-KEXT-REQUIRED shape. Row 3 M0-2 still intercepts (fails
        # kept verbatim, rc3, no second boot shot); the branch token
        # refines the attribution instead of masking the panic.
        is_knuf = raw[0:4] == b"KNUF" and b"panic(" in raw[:0x4000]
        panic = is_knuf or (b"panic(" in raw) or (b"Kernel data abort" in raw)
        m = re.search(rb"pc:\s*0x([0-9a-f]+)", raw)
        if panic and b"Kernel data abort" in raw and m:
            pc = int(m.group(1), 16)
            lo, hi = EXP43_SHIM_STUB_RANGE
            if lo <= pc < hi:
                fm = re.search(rb"far:\s*0x([0-9a-f]+)", raw)
                far = f"0x{int(fm.group(1), 16):x}" if fm else "未提取"
                out41 = out41 + [
                    f"DESIGN 行5a: Kernel data abort pc={pc:#x} 落 shims syscall 桩区间 [{lo:#x}, {hi:#x}),far={far}",
                    "PTH-KEXT-REQUIRED: HACK(Y35A-PTH-GUARD) 预注册形态,M0-2 子分类,定性 pthread kext 缺失,转 Phase B 立项;rc3 保持,禁第二次 boot",
                ]
                return "PTH-KEXT-REQUIRED", fails41, out + out41
        return "INCONCLUSIVE-INSTRUMENT", fails41, out + out41

    # ---- row 7: irq differential rate observation (frozen denominator
    # 19200000, DESIGN 行7 依据链四层; observation only, never changes
    # the verdict). Upper bounds are DESIGN's own pair (rate > 100000 Hz
    # OR count delta > 1000000, EXP30B-126-EXP43-IRQ-BOUND-001), each
    # independent, strict >; the legacy 5000 Hz storm threshold belongs
    # to the old-generation branches and must not gate this row. ----
    if d2 != 0 and d3 != 0 and d7 > d5:
        dc = d6 - d4
        hz = dc * TIMER_FREQ_HZ / (d7 - d5)
        reasons = []
        if hz > EXP43_IRQ_RATE_BOUND_HZ:
            reasons.append(f"差分速率={hz:.1f} Hz 超速率上界 {EXP43_IRQ_RATE_BOUND_HZ:.0f} Hz")
        if dc > EXP43_IRQ_COUNT_BOUND:
            reasons.append(f"count 差分={dc} 超 count 上界 {EXP43_IRQ_COUNT_BOUND}")
        if reasons:
            out.append("SATURATED-IRQ 观察项: " + ";".join(reasons) + ",只登记不改判读")
    if g(0xCC) == 1 and g(0xCB) == 7:
        out.append("ronly 副轴: 0xCC==1 且 0xCB==7 按勘正后判读表为合法终态(RULING-M0-7-ERRATUM)")

    # ---- row 4: success condition (no panic + guard hit + both
    # cursors). Registration/mountroot facts reported as-is. ----
    if c2 == 0xC2 and d2 == 0xD2 and d3 == 0xD3:
        reg = "REGISTER-PASS" if c5 == 4 else f"注册面如实登记: 0xC5={c5:#x}"
        mount = ("MOUNTROOT-PASS" if g(0xC6) in (7, 8) and g(0x67) != 0
                 else f"mountroot 面如实登记: 0xC6={g(0xC6):#x} 0x67={g(0x67):#x}")
        out.append(f"DESIGN 行4: {reg}+{mount}+PTH-GUARD-PASS(NULL 守卫命中且双游标置位,无 panic)")
        out.append("boot 终态按下一阻塞点如实判读(launchd 起否/新挂点/看门狗),禁双变量归因")
        return "PTH-GUARD-PASS", fails, out + out41

    # ---- row 6: guard hit but cursor B unset, no panic: the hang sits
    # between A and B (bsd_utaskbootstrap front/back segments and
    # cloneproc internals, 58622 裁决第四点放宽口径). ----
    if c2 == 0xC2 and d3 == 0:
        seg = "窗内后段(游标 A 已置位)" if d2 != 0 else "窗前段(游标 A 未置位)"
        out.append(f"DESIGN 行6: 0xC2 命中而 0xD3 不置位且无 panic,{seg};挂点在 A 与 B 之间,含 bsd_utaskbootstrap 前后段与 cloneproc 内部,按 exp40 M1 表族延伸")
        return "M1-GAP-WINDOW", fails, out + out41

    # ---- every other shape: inherited exp41 verdict verbatim. ----
    return branch41, fails41, out + out41


# Branch tokens frozen at the exp41 decoder landing: SR-* rows follow
# the DESIGN pre-registered table one-to-one; the exp40 family tokens
# stay reachable under the exp41 key for every non-refined形态.
EXP41_BRANCH_TOKENS = (
    "SR-INSERT-SPIN", "SR-MAXSCAN-SPIN", "SR-LOCK-WAIT", "SR-PRE-STAGE1",
    "SR-UNLOCK-HANG", "SR-WALK-GAP", "SR-WALK-TAIL", "SR-CHAIN-EMPTY",
    "SR-NOT-EFFECTIVE", "REGISTRATION-PASSED",
    "M1-REGISTER-HANG", "M1-FSADD-FAILED", "M1-GAP-SEGMENT-A",
    "H1-PINNED", "M3-B-LOST-WAKEUP", "M2-BUF-WAIT", "M2-TAIL-WAIT",
    "M2-RONLY-SKIP-FLUSH", "M2-EARLY-LADDER", "POST-FLUSH-HANG",
    "M4-BUSY-LOOP", "M5-IO-ATTRIBUTES", "M5-PROBE-TAIL", "M5-VNODE-LABEL",
    "M5-TAIL-PASS", "ENODEV-RECUR",
    "INCONCLUSIVE-UNLISTED", "RESERVED_SLOT_VIOLATION",
)

# exp43 rows extend the inherited exp41 token set; PTH-KEXT-REQUIRED
# (DESIGN row 5a erratum, RULING-EXP43-ROW5-REACHABILITY) is page-level
# reachable: a Kernel data abort panic whose pc lands inside
# EXP43_SHIM_STUB_RANGE refines the row-3 M0-2 intercept (fails kept,
# rc3, no second boot shot). Row 5b launchd restart loops stay at the
# multi-window ADJUDICATION layer; SATURATED-IRQ is an observation
# line, never a branch verdict (DESIGN row 7).
EXP43_BRANCH_TOKENS = EXP41_BRANCH_TOKENS + (
    "PTH-GUARD-PASS", "M1-GAP-WINDOW", "PTH-KEXT-REQUIRED",
)

SLOT_LABELS.update({
    0xCE: "exp41 S9 walk oid index 1..9 / return mark 0x8000...|k",
    0xCF: "exp41 S9 current walk oid pointer (e->oid, kernel VA)",
    0xD0: "exp41 S10 register_oid stage cursor (1..5 overwrite)",
    0xD1: "exp41 S10 new_oidp at stage1 / resolved oidp after unlock",
})

# Kernel-image VA sanity window for 0xCF/0xD1 pointers: the exp41
# kernel __TEXT..__BOOTDATA span 0xfffffff007004000..0xfffffff007860000
# (kernel-artifact.json segments); sysctl oid structs live in the
# kernel image (__sysctl_set linker set / static tables), not the heap.
EXP41_OID_VA_MIN = 0xFFFFFFF000000000
EXP41_OID_VA_MAX = 0xFFFFFFF0FFFFFFFF


def _exp41_ce_legal(v: int) -> bool:
    """0xCE: 0 (walk not entered) / plain index 1..9 / return mark
    0x8000000000000000|k with k in 1..9 (patch :4392/:4396; erratum
    2026-12-14: compile-face chain = 8 ctors + static allocated tail
    = 9, see EV41 ADJUDICATION.md; pre-registered 1..8 was an
    instrument enumeration defect, historical decode unchanged)."""
    if 0 <= v <= 9:
        return True
    return (v & 0x8000000000000000) != 0 and 1 <= (v & 0x7FFFFFFFFFFFFFFF) <= 9 \
        and (v >> 32) == 0x80000000


def _exp41_ptr_legal(v: int) -> bool:
    return v == 0 or EXP41_OID_VA_MIN <= v <= EXP41_OID_VA_MAX


def adjudicate_exp41(raw: bytes) -> tuple[str, list[str], list[str]]:
    """exp-41 criteria (DESIGN pre-registered table, fixed evaluation
    order): instrument-not-effective -> M0 four-slot legality -> SR-*
    rows -> 0xC5=4 family -> structural-unreachable defense ->
    INCONCLUSIVE-UNLISTED. Returns (branch token, failures, lines).

    rc decisions stay with the caller: reserved violation -> 2 first;
    fails non-empty -> 3 (instrument defect, no second boot shot);
    otherwise branch token -> 0. For 0xC5 != 3 the exp40 adjudication
    is reused verbatim (single variable: only the 0xC5=3 family is
    refined by the four new cursors).
    """
    g = lambda s: slot_value(raw, s)
    out: list[str] = []
    fails: list[str] = []
    c5 = g(0xC5)
    ce, cf, d0, d1 = g(0xCE), g(0xCF), g(0xD0), g(0xD1)

    # ---- instrument-not-effective (DESIGN 不可判定节, scope pinned to
    # 0xC5=3): all four new slots zero while the walk was entered means
    # the probe never fired; audit patch-in-chain / macro compile first,
    # never adjudicate the scene. 0xC5=4 with four zeros is DESIGN 行8
    # (symptom gone, report as-is per the exp40 instrument), NOT this
    # defect branch -- the DESIGN 不可判定 clause lists only 0xC5=3. ----
    if ce == 0 and cf == 0 and d0 == 0 and d1 == 0 and c5 == 3:
        fails.append("M0-exp41: 四新槽全零而 0xC5=3:仪器未生效,先审 patch 是否进链/宏是否编译")
        return "SR-NOT-EFFECTIVE", fails, out

    # ---- M0 four-slot legality (value sets from the frozen patch) ----
    if not _exp41_ce_legal(ce):
        fails.append(f"M0-exp41: 0xCE={ce:#x} 越出合法值集 {{0..9}}∪{{0x8000...|k,k∈1..9}}")
    if d0 not in (0, 1, 2, 3, 4, 5):
        fails.append(f"M0-exp41: 0xD0={d0:#x} 越出阶段游标合法值集 {{0..5}}")
    if not _exp41_ptr_legal(cf):
        fails.append(f"M0-exp41: 0xCF={cf:#x} 不在内核映像 VA 窗口(oid 指针)")
    if not _exp41_ptr_legal(d1):
        fails.append(f"M0-exp41: 0xD1={d1:#x} 不在内核映像 VA 窗口(oidp 指针)")
    ret_marked = (ce & 0x8000000000000000) != 0
    if ret_marked and d0 != 5:
        fails.append(f"M0-exp41: 0xCE 已打返回标记而 0xD0={d0}!=5:register 已返回必过解锁写 5")
    if ce != 0 and cf == 0:
        fails.append("M0-exp41: 0xCE 非零而 0xCF==0:walk 索引在场而 oid 指针缺失")
    if d0 != 0 and d1 == 0:
        fails.append("M0-exp41: 0xD0 非零而 0xD1==0:阶段 1 已写而 new_oidp 缺失")
    if fails:
        return "INCONCLUSIVE-INSTRUMENT", fails, out

    # ---- 0xC5=3: the exp41 experiment question (DESIGN table order) ----
    if c5 == 3:
        # C5=3 前置闸: exp40 M0 完备性与 M6 矛盾锁先跑。SR-* 阶梯只
        # 允许在仪器完备的页上发言;任何 M0/M6 失败原样透传,调用方给
        # rc3,与 exp40 路径同语义(M0 失败即无第二次开机窗口)。
        _gate_branch, gate_fails, _gate_out = adjudicate_exp40(raw)
        if gate_fails:
            fails.extend(gate_fails)
            return "INCONCLUSIVE-INSTRUMENT", fails, out
        k = ce & 0x7FFFFFFFFFFFFFFF
        out.append(f"S9/S10: CE={ce:#x} CF={cf:#x} D0={d0} D1={d1:#x}")
        if not ret_marked and 1 <= k <= 9:
            if d0 == 3:
                out.append(f"SR 行1: 第 {k} 个 oid 停在插入定位 scan(阶段 3 后),自旋实证(H-SR 核心形态)")
                return "SR-INSERT-SPIN", fails, out
            if d0 == 2:
                out.append(f"SR 行2: 第 {k} 个 oid 停在 OID_AUTO max-scan(阶段 2 后);与 early 全注册预期矛盾,先离线审 early 段")
                return "SR-MAXSCAN-SPIN", fails, out
            if d0 == 1:
                out.append(f"SR 行3: 第 {k} 个 oid 已过版本检查/MALLOC 段,写锁等待实证(H-LOCK),锁持有者另查")
                return "SR-LOCK-WAIT", fails, out
            if d0 == 5:
                src = "early 注册终值" if k == 1 else f"第 {k - 1} 个 oid 终值"
                out.append(f"SR 行4: 第 {k} 个 oid 已进入 register_oid 但未达阶段 1 store,残值 5 来源={src}(勘误注 2/3);挂在 parent 解析/版本检查/OID2 MALLOC 段")
                return "SR-PRE-STAGE1", fails, out
            if d0 == 0:
                out.append("SR 行9 防御条目: 0xD0=0 且 0xC5=3 结构性不可达(early 注册已写 5,勘误注 3);先怀疑页代混读或仪器缺陷")
                return "INCONCLUSIVE-UNLISTED", fails, out
        if d0 == 4:
            out.append("SR 行5: 插入已完成(阶段 4 后),挂在解锁段;离线审 lck_rw_unlock 路径")
            return "SR-UNLOCK-HANG", fails, out
        if ret_marked and d0 == 5:
            if 1 <= k <= 8:
                out.append(f"SR 行6: walk 第 {k} 个已返回,挂在第 {k + 1} 个进入前(仪器缝隙)或 e->next 损坏;审构造器链 next 指针完整性")
                return "SR-WALK-GAP", fails, out
            if k == 9:
                out.append("SR 行7: walk 9 个全返回但 0xC5 未写 4,挂在 walk 返回到 S1 写 4 之间(printf 或返回路径);审 y35a_hfs_register 尾段")
                return "SR-WALK-TAIL", fails, out
        if ce == 0 and d0 == 5:
            out.append("SR 行9 等价证据: 0xD0=5(early 终值)且 0xCE=0,从未进首个 oid:构造器链空/首指针损坏;审构造器执行与链头")
            return "SR-CHAIN-EMPTY", fails, out
        out.append("判据矩阵未覆盖组合;禁现场发明解释,补样或修仪器")
        return "INCONCLUSIVE-UNLISTED", fails, out

    if c5 == 4:
        out.append("SR 行8: 注册全过,exp40 症状未复现;按 exp40 M1 表 0xC5=4 行处理,禁归因观测本身(R6)")

    # ---- every other 0xC5 (含 c5==4): exp40 adjudication verbatim.
    # exp40 M0/M6 完整性锁先行,失败原样透传(rc3);仅当 exp40 落
    # M1-GAP-SEGMENT-A(c5==4 且 c6==0,DESIGN 行8 所指行)时状态映射
    # REGISTRATION-PASSED——exp41 问题得答:挂点已移出注册段。 ----
    branch, fails40, out40 = adjudicate_exp40(raw)
    if c5 == 4 and not fails40 and branch == "M1-GAP-SEGMENT-A":
        out40 = out40 + [
            "exp40 等价行=M1-GAP-SEGMENT-A;后续按 exp40 该行下一步(段 A 缝隙补仪器),禁同候选重试",
        ]
        return "REGISTRATION-PASSED", fails40, out + out40
    return branch, fails40, out + out40


# prefix -> (instrumentation slot set, reserved set). Exactly seven keys
# (rev6.6 closed-key discipline + G4 exp40 append + exp41 append +
# exp42 append + exp43 append); any other prefix is refused (rc 1),
# never heuristically judged. The exp41/exp42/exp43 keys go through the
# single-point EXP41_KERNEL_PREFIX / EXP42_KERNEL_PREFIX /
# EXP43_KERNEL_PREFIX constants (measured CI native backfill; package
# receipt confirms, never replaces). The exp42 slot set inherits
# EXP41_INSTRUMENTATION_SLOTS verbatim (order 41 adds a guard, zero new
# stores), so exp42 pages adjudicate through the exp41 table by
# slot-set equality; the exp43 slot set is the independent 36-slot row
# (28 inherited + 8 new) with its own adjudication branch.
PAGE_CONTRACTS = {
    "eb1c6a3fe29ec73c": (EXP30_INSTRUMENTATION_SLOTS, DEFAULT_RESERVED),
    "787732273eaf8d99": (EXP30_INSTRUMENTATION_SLOTS, DEFAULT_RESERVED),
    EXP30B_KERNEL_PREFIX: (EXP30B_INSTRUMENTATION_SLOTS, (0xC0,)),
    EXP40_KERNEL_PREFIX: (EXP40_INSTRUMENTATION_SLOTS, (0xC0,)),
    EXP41_KERNEL_PREFIX: (EXP41_INSTRUMENTATION_SLOTS, (0xC0,)),
    EXP42_KERNEL_PREFIX: (EXP41_INSTRUMENTATION_SLOTS, (0xC0,)),
    EXP43_KERNEL_PREFIX: (EXP43_INSTRUMENTATION_SLOTS, (0xC0,)),
}

# M7 ios12 bringup keys, added as a separate group so the exp contract
# above stays literally untouched. One key per measured M7 generation,
# each mapping to the single measured slot set. A key WITHOUT the
# m7_mode branch in main() would be fail-OPEN (it would fall through
# every mode flag into the legacy exp-30 tail and return rc 0 with no
# adjudication), so the keys and the branch are one unit.
for _m7_prefix in M7_KERNEL_PREFIXES:
    PAGE_CONTRACTS[_m7_prefix] = (M7_INSTRUMENTATION_SLOTS, (0xC0,))
del _m7_prefix

# Separate closed-set contract for v97+ kernels carrying native-y35a-cpu1-ro-probe-v1.patch
# (order=123). Keeps M7_INSTRUMENTATION_SLOTS (193 slots) and M7_KERNEL_PREFIXES untouched:
# the 11 probe slots must all be zero when y35a_cpu1_probe is off, and must carry the
# 0x43509500xxxxxx stage magic plus MPIDR/MIDR/ResetHandlerData when y35a_cpu1_probe=1.
CPU1_RO_PROBE_NEW_SLOTS = (
    0xDB, 0xDC, 0xDD, 0xF8, 0xF9, 0xFA, 0xFB, 0xFC, 0xFD, 0xFE, 0xFF,
)
CPU1_RO_PROBE_MAGIC_HI = 0x43509500
M7_CPU1_RO_PROBE_SLOTS = tuple(sorted(set(M7_INSTRUMENTATION_SLOTS) | set(CPU1_RO_PROBE_NEW_SLOTS)))
CPU1_BEACON_NEW_SLOTS = (0xE5, 0xE6, 0xE7, 0xE8)
CPU1_SMP_BEACON = 0x435095000000C104
M7_CPU1_BEACON_SLOTS = tuple(sorted(set(M7_CPU1_RO_PROBE_SLOTS) | set(CPU1_BEACON_NEW_SLOTS)))
M7_CPU1_BEACON_PREFIXES = ("b61245b01ad23b1e", "49bb0d3f1f5b1dde", "e9aed267faefe5ed", "d4cd6ecd24617475", "cedb2ee386f5e479", "60d13a70b0e9080c", "263980d4cb0d3bd1", "340bed2acd3e32bd", "b9b7f58ec77b4180", "38b4ebade0de6dae", "b873aaab8a76cca2", "b68abd6f3939ea74", "c35651c8bbf41819", "0ac4012afa62b8a5", "15992d7194cf9a24", "ab2fca837e0c777a", "744e8b792d24492d")
M7_CPU1_RO_PROBE_PREFIXES = {
    "89529d03df513ed5": "m7-v97-devrun",
    "351d90c3e43f15aa": "m7-v98-devrun",
    "c25e374deda085cd": "m7-v99-devrun",
    "b61245b01ad23b1e": "m7-v100-devrun",
    "49bb0d3f1f5b1dde": "m7-v101-devrun",
    "e9aed267faefe5ed": "m7-v102-devrun",
    "d4cd6ecd24617475": "m7-v103-devrun",
    "cedb2ee386f5e479": "m7-v104-devrun",
    "60d13a70b0e9080c": "m7-v105-devrun",
    "263980d4cb0d3bd1": "m7-v106-devrun",
    "340bed2acd3e32bd": "m7-v107-devrun",
    "b9b7f58ec77b4180": "m7-v108-devrun",
    "38b4ebade0de6dae": "m7-v109-devrun",
    "b873aaab8a76cca2": "m7-v110-devrun",
    "b68abd6f3939ea74": "m7-v112-devrun",
    "c35651c8bbf41819": "m7-v113-devrun",
    "0ac4012afa62b8a5": "m7-v114-devrun",
    "15992d7194cf9a24": "m7-v115-devrun",
    "ab2fca837e0c777a": "m7-v116-devrun",
    "744e8b792d24492d": "m7-v117-devrun",
}
for _cpu1ro_prefix in M7_CPU1_RO_PROBE_PREFIXES:
    _slots = M7_CPU1_BEACON_SLOTS if _cpu1ro_prefix in M7_CPU1_BEACON_PREFIXES else M7_CPU1_RO_PROBE_SLOTS
    PAGE_CONTRACTS[_cpu1ro_prefix] = (_slots, (0xC0,))
del _cpu1ro_prefix


def adjudicate_m7_cpu1_ro(
    raw: bytes, *, allow_no_wait: bool = False,
) -> tuple[str, list[str], list[str]]:
    g = lambda s: slot_value(raw, s)
    stage = g(0xDB)
    probe_vals = {s: g(s) for s in CPU1_RO_PROBE_NEW_SLOTS}
    out: list[str] = []
    fails: list[str] = []
    if stage == 0:
        stray = [s for s in CPU1_RO_PROBE_NEW_SLOTS if probe_vals[s] != 0]
        if stray:
            fails.append(
                "CPU1RO-off: non-zero probe slot(s) while 0xDB==0: "
                + ", ".join(f"0x{s:02X}" for s in stray)
            )
            return "M7-INSTRUMENT-DEFECT", fails, out
        out.append("CPU1RO: probe=off (all 11 slots zero)")
        b, f2, l2 = adjudicate_m7(raw, allow_no_wait=allow_no_wait)
        return b, fails + f2, out + l2
    if (stage >> 32) != CPU1_RO_PROBE_MAGIC_HI:
        fails.append(f"CPU1RO-magic: 0xDB={stage:#x} high32 != {CPU1_RO_PROBE_MAGIC_HI:#x}")
    for req, name in ((0xDC, "mpidr"), (0xDD, "midr"), (0xF8, "rhd")):
        if probe_vals[req] == 0:
            fails.append(f"CPU1RO-missing: 0x{req:02X} ({name}) is zero while probe is active")
    out.append(
        "CPU1RO: "
        f"stage={stage:#x} mpidr={probe_vals[0xDC]:#x} midr={probe_vals[0xDD]:#x} "
        f"rhd={probe_vals[0xF8]:#x} entries={probe_vals[0xF9]:#x} "
        f"p0={probe_vals[0xFA]:#x} p1={probe_vals[0xFB]:#x} "
        f"acc0={probe_vals[0xFC]:#x} acc1={probe_vals[0xFD]:#x} "
        f"l2={probe_vals[0xFE]:#x} saw2={probe_vals[0xFF]:#x}"
    )
    masked = bytearray(raw)
    for s in CPU1_RO_PROBE_NEW_SLOTS:
        struct.pack_into("<Q", masked, MARKER_BASE + 8 * s, 0)
    b, f2, l2 = adjudicate_m7(bytes(masked), allow_no_wait=allow_no_wait)
    return b, fails + f2, out + l2

# Historical regression prefixes kept on the legacy exp-30 decode path
# (HACK retirement discipline: adjudicated historical pages keep their
# original contract forever). Not part of PAGE_CONTRACTS, which holds
# exactly the three frozen keys; exp-29 real pages still classify rc 3
# because they lack the exp-30 slots.
LEGACY_REGRESSION_PREFIXES = ("b255bce64ed01fef",)

# Frozen branch label table (run plan Rulings 16 true source; the 45-page
# draft tokens were suggestions only).
EXP30B_BRANCH_TOKENS = (
    "C1", "C1-M", "C2", "C2-NA", "C3", "C4",
    "C5-DISAPPEARED", "C5-DURATION-SHORTENED",
    "C6-LONG-SLEEP", "C6-NOT-LONG-SLEEP", "C6-MIDBAND",
    "INCONCLUSIVE-SAMPLE", "INCONCLUSIVE-ATTRIBUTION",
    "INCONCLUSIVE-SHORT-BOOT", "INCONCLUSIVE-UNLISTED",
    "RESERVED_SLOT_VIOLATION",
)

SLOT_LABELS.update({
    0x25: "exp30b CNTP_CTL_EL0 at rtclock exit (+1 bias)",
    0x26: "exp30b last real reprogram deadline (setPop)",
    0x4D: "exp30b protected wait-entry count W",
    0x4E: "exp30b 0x69 snapshot window number",
    0x4F: "exp30b 0x6A snapshot window number",
    0x83: "exp30b DEC bucket N_MIN (v == 0xA)",
    0x84: "exp30b DEC bucket N_LT (0xA < v < 1920)",
    0x85: "exp30b DEC bucket N_GE (v >= 1920)",
    0x87: "exp30b past_deadline_timers mirror (+1 bias)",
    0xBC: "exp30b queue-expire rearm count RQ (+1 bias)",
    0xBD: "exp30b quantum-expire rearm count RQn (+1 bias)",
    0xBE: "exp30b rtcPop at rtclock exit (abstime domain)",
    0xBF: "exp30b CNTP_CVAL_EL0 at rtclock exit (CNTPCT domain)",
    0xC0: "exp30b reserved canary (must stay zero)",
    0xC1: "exp30b CNTPCT_EL0 at rtclock exit (CNTPCT domain)",
    0xC3: "exp30b last wait-entry 0x86 baseline (+1 bias, auxiliary)",
    0xC4: "exp30b first-snapshot same-instant baseline (+1 bias)",
})


def adjudicate_exp30b(raw: bytes) -> tuple[str, list[str], list[str]]:
    """exp-30b criteria (design §6, frozen evaluation order rev6.6:
    C1 -> C1-M -> C2 (incl. C2-NA) -> C3 -> C4 -> C5). Returns
    (branch token, completeness/self-consistency failures, output lines).
    All rates use rate_window=(0x69-(0xC4-1))/1s (rev6.5); 0xC3 and
    rate_storm are annotation-only, never criteria. rc decisions stay
    with the caller: failures -> 3, INCONCLUSIVE-* tokens -> 0."""
    g = lambda s: slot_value(raw, s)
    out: list[str] = []
    fails: list[str] = []
    S = g(0x86)
    W = g(0x4D)
    start = g(0x88)
    last = g(0x8E)
    snap69 = g(0x69)
    snap6a = g(0x6A)
    e = g(0x4E)
    f = g(0x4F)
    c3 = g(0xC3)
    c4 = g(0xC4)

    # rev6.9 registration 2: capture inside the invalidate window or the
    # sampling guard was cleared -- explicit evidence loss, never a
    # silent full-boot denominator.
    if W >= 1 and start == 0:
        # rev6.16 (storage-audit 17415 three-state observation): accumulate,
        # never early-return -- the old return swallowed independent §5.2
        # completeness failures (e.g. 0x87=0) into the capture-transient
        # reason alone, same class as the rev6.10 SHORT-BOOT and rev6.11
        # N6 fixes. The appended failure guarantees the `if fails:` gate
        # below still exits before any rate evaluation, so rc stays 3.
        fails.append("0x88==0 而 0x4D>=1:捕获落失效期或守卫中断,证据缺失")

    elapsed = last - start if (start != 0 and last >= start) else None
    double_zero_short = (
        snap69 == 0 and snap6a == 0 and last != 0 and S > 0 and start != 0
        and elapsed is not None and elapsed < TIMER_FREQ_HZ)
    if snap69 == 0 and snap6a == 0 and not double_zero_short:
        # N6 (storage audit, rev6.11): accumulate, never early-return --
        # the old return swallowed independent completeness failures
        # (e.g. 0x87=0) into the double-zero reason alone, same class as
        # the rev6.10 SHORT-BOOT early-return fix. The appended failure
        # guarantees the `if fails:` gate below still exits before any
        # rate evaluation, so rc stays 3 and rc2 precedence is untouched.
        fails.append("0x69/0x6A 双零且不满足合法短 boot 形态:仪器缺失")
    single_zero_exempt = False
    if snap6a == 0 and snap69 > 0:
        if elapsed is not None and elapsed < 2 * TIMER_FREQ_HZ:
            # rev6.4/6.8: exemption of the 0x6A missing check only; the
            # SHORT-BOOT token is reserved for the double-zero form.
            single_zero_exempt = True
            out.append("0x6A 单零短窗豁免(rev6.8:仅豁免缺失判定,判据评估照常)")
        else:
            fails.append("0x6A 单零而窗已过 2 s:真仪器故障")

    # §5.2 completeness (read-back 0 = missing; biased slots read 1 = true 0)
    if W < 1:
        fails.append("0x4D=0:受保护等待未进入,仪器缺失")
    if start != 0 and c3 == 0:
        fails.append("0xC3=0 而 0x88 非零:等待入口基值未写,仪器缺失")
    if snap69 != 0 and c4 == 0:
        fails.append("0xC4=0 而 0x69 非零:同拍基值未写,仪器缺失")
    if g(0x83) + g(0x84) + g(0x85) == 0:
        fails.append("三桶全零而 0x6B 非零:DEC 仪器故障" if g(0x6B) != 0
                     else "三桶全零:DEC 仪器故障")
    for slot, name in ((0x87, "P 镜像"), (0xBC, "RQ 布防"), (0xBD, "RQn 布防"),
                       (0xBE, "rtcPop"), (0xBF, "CNTP_CVAL"), (0xC1, "CNTPCT"),
                       (0x25, "CTL 偏置"), (0x26, "重编程 deadline")):
        if g(slot) == 0:
            fails.append(f"0x{slot:02X}=0:{name}缺失")
    if S == 0:
        fails.append("0x86=0:无 tick 流,交叉核对失败")
    if snap69 != 0 and (e == 0 or e > W):
        fails.append(f"0x4E={e} 越界(窗号>W 或缺失):仪器自洽失败")
    if snap6a != 0 and (f == 0 or f > W):
        fails.append(f"0x4F={f} 越界(窗号>W 或缺失):仪器自洽失败")
    if snap69 != 0 and c4 != 0 and snap69 < c4 - 1:
        fails.append("0x69<0xC4-1:同窗计数单调违反,自洽失败")
    if snap69 > S:
        fails.append("0x69>0x86:快照超全程计数,自洽失败(rev6.9)")
    if snap69 != 0 and snap6a != 0 and snap6a < snap69:
        fails.append("0x6A<0x69:累积快照反单调,自洽失败(rev6.10)")
    # rev6.11 clause A: 0x6A is a same-instant read of the only-increments
    # 0x86 (WINDOW macro), so snap6a<=S is mechanical on cpus=1; equality
    # is legal (page 79), snap6a==0 stays with the missing/short-window
    # clauses above.
    if snap6a != 0 and snap6a > S:
        fails.append("0x6A>0x86:第二快照超全程计数,自洽失败(rev6.11)")
    if fails:
        return "INCONCLUSIVE-ATTRIBUTION", fails, out
    # §5.10 (rev6.10): the legal double-zero short-boot form classifies
    # only AFTER completeness passes ("其余槽自洽"); the old early return
    # swallowed missing 0x4D/0x87 etc. into an rc0 SHORT-BOOT token.
    if double_zero_short:
        out.append("status: INCONCLUSIVE-SHORT-BOOT (双零快照,首个等待窗不足 1 s,rate 无定义)")
        return "INCONCLUSIVE-SHORT-BOOT", fails, out

    # §5.4 bias decode outputs (0xC4 baseline suppressed on short boot)
    P = g(0x87) - 1
    RQ = g(0xBC) - 1
    RQn = g(0xBD) - 1
    CTL = g(0x25) - 1
    n_min, n_lt, n_ge = g(0x83), g(0x84), g(0x85)
    n_dec = n_min + n_lt + n_ge
    out.append(f"P={P} RQ={RQ} RQn={RQn} CTL={CTL} 末窗基值={c3 - 1}")
    if snap69 != 0:
        out.append(f"首快照基值={c4 - 1}")
    # §5.3 window attribution
    out.append(f"窗归属: 0x4E={e} 0x4F={f} W={W}")
    if e != f:
        out.append("0x4E!=0x4F:第 2 秒速率辅助行抑制")

    # §5.11 rate outputs
    rate_window = float(snap69 - (c4 - 1))
    out.append(f"rate_window={rate_window:.0f} rate_storm={snap69} (rate_storm 含等待前历史,仅标注)")
    out.append(f"末窗形态标注: 0x69-(0xC3-1)={snap69 - (c3 - 1)} (辅助,禁入判据)")
    rate_mixed = None
    if elapsed is not None and elapsed > 0:
        rate_mixed = S / (elapsed / TIMER_FREQ_HZ)
    else:
        out.append("末窗无 tick 或 elapsed<=0:混合口径不可用(rate_mixed 无定义)")
    second_rate = None
    if snap6a != 0 and e == f:
        # snap6a >= snap69 is guaranteed by the rev6.10 completeness check
        second_rate = float(snap6a - snap69)
        out.append(f"second_second_rate={second_rate:.0f}")

    # §5.5 clock-domain outputs (cross-domain diffs never enter criteria)
    gap = g(0xBF) - g(0xC1)
    abgap = g(0xBE) - last
    out.append(f"停止点硬件余量=0xBF-0xC1={gap} (CNTPCT 域)")
    offset = last - g(0xC1)
    out.append(f"域偏移旁证=0x8E-0xC1={offset} ticks (abstime/CNTPCT 域偏移+tick 处理时长)")
    if offset > 192_000:
        out.append("abstime/CNTPCT 域偏移在场或 tick 处理超长")

    storm = rate_window > IRQ_STORM_THRESHOLD_HZ
    ps = P / S if S else 0.0
    rqs = RQ / S if S else 0.0
    rqns = RQn / S if S else 0.0

    # frozen order: C1 -> C1-M -> C2 (incl. C2-NA) -> C3 -> C4 -> C5
    if 0.8 <= ps <= 1.25 and n_dec > 0 and n_lt / n_dec >= 0.8 \
            and 0.8 <= rqs <= 1.25 and storm:
        branch = "C1"
    elif ps > 1.25 and n_dec > 0 and n_lt / n_dec >= 0.8 \
            and rqs >= 0.8 and storm and S >= 5000:
        branch = "C1-M"
    elif RQn == 0 and 0.8 <= ps <= 1.25 and rqs <= 0.2 and storm and S >= 5000:
        # rev6.6: C2-NA only inside the C2 candidate; C1/C1-M above win first
        branch = "C2-NA"
        out.append("C2 不适用(量子定时器未布防或全程未到期),非证伪")
    elif 0.8 <= ps <= 1.25 and 0.8 <= rqns <= 1.25 and rqs <= 0.2:
        if S >= 5000 and storm:
            branch = "C2"
        else:
            branch = "INCONCLUSIVE-SAMPLE"
    elif ps > 1.25 and rqns >= 0.8 and rqs <= 0.2:
        # quantum multi-event: family confirmed, structure pending (C2 同型)
        branch = "C2" if (S >= 5000 and storm) else "INCONCLUSIVE-SAMPLE"
    elif S > 0 and n_min / S >= 0.8 and ps <= 0.1 and storm and S >= 5000:
        branch = "C3"
    elif S > 0 and n_dec / S <= 0.1 and ps <= 0.1 and S >= 5000 and storm:
        branch = "C4"
    else:
        branch = _exp30b_c5(raw, W, e, f, rate_window, rate_mixed, second_rate,
                            snap6a, ps, out)

    # §6 C6 stop-point terminal state (auxiliary, rev6.9 dual-domain clause)
    enable = CTL & 1
    imask = (CTL >> 1) & 1
    istatus = (CTL >> 2) & 1
    if imask or istatus or CTL == 0 or gap <= 192_000:
        out.append("C6-NOT-LONG-SLEEP")
    elif gap >= TIMER_FREQ_HZ and abgap >= TIMER_FREQ_HZ \
            and enable == 1 and imask == 0 and istatus == 0:
        out.append("C6-LONG-SLEEP")
    elif gap >= TIMER_FREQ_HZ:
        # rev6.9: CNTPCT far but abstime leg not far -> literally not long
        # sleep, never midband
        out.append("C6-NOT-LONG-SLEEP")
    else:
        out.append("C6-MIDBAND")
    # C7 window attribution (auxiliary)
    if W >= 2 and (e < W or (snap6a != 0 and f < W)):
        out.append("C7: 跨窗混叠在场(快照属早窗),第 2 秒判读式作废入 LEARN")
    return branch, fails, out


def _exp30b_c5(raw, W, e, f, rate_window, rate_mixed, second_rate,
               snap6a, ps, out) -> str:
    """C5 branch (design §6 rev6.3/6.6): disappearance needs the progress
    anchor group plus the per-W rate conditions; anything unlisted stays
    INCONCLUSIVE, never an invented explanation."""
    g = lambda s: slot_value(raw, s)
    # rev6.10 (helper probe A): C5 joins the S>=5000 sample floor shared by
    # C1-M/C2/C3/C4; a low-sample page never declares disappearance.
    if g(0x86) < 5000:
        out.append("C5 样本不足(S<5000):低样本不判风暴消失(rev6.10)")
        return "INCONCLUSIVE-SAMPLE"
    anchors_ok = (g(0x66) == 0x66 and g(0x6E) == 0x6E and g(0x6F) == 0x6F
                  and g(0x67) == 0 and g(0x68) == 0xEF000013
                  and g(0x5E) == 0 and g(0xBA) >= 1)
    # Frozen order (design §6 rev6.11, review MINOR): sample floor and
    # early-window attribution precede the anchor gate -- "不可评估优先
    # 于复核失败". The overlap shape (W>=2, e<W, anchor deviation) must
    # emit the early-window line, locked by the overlap contract test.
    if W >= 2 and e < W:
        out.append("首快照属早窗,末窗速率缺失:C5 任何分支不可评估")
        return "INCONCLUSIVE-ATTRIBUTION"
    # N5 (storage audit, rev6.11): design §6 anchor clause gates every C5
    # verdict, not only DISAPPEARED -- a deviating anchor means the
    # instrumentation changed the storage path, so DURATION-SHORTENED
    # must never be reported on such a page either.
    if not anchors_ok:
        out.append("C5 进度锚偏离:仪器可能改变存储路径,按行为中性复核失败分支降级归因")
        return "INCONCLUSIVE-ATTRIBUTION"
    low = rate_window <= IRQ_STORM_THRESHOLD_HZ
    if W == 1:
        if rate_mixed is None:
            disappeared = low  # negative-denominator degeneration (rev6)
        else:
            disappeared = low and rate_mixed <= IRQ_STORM_THRESHOLD_HZ
            if rate_mixed <= IRQ_STORM_THRESHOLD_HZ and not low:
                return "C5-DURATION-SHORTENED"
    else:
        if second_rate is not None and snap6a != 0 and e == f:
            disappeared = low and second_rate <= IRQ_STORM_THRESHOLD_HZ
        else:
            out.append("多窗第二秒证据不可用:退化 rate_window 单条件")
            disappeared = low
    if disappeared:
        if anchors_ok:
            return "C5-DISAPPEARED"
        out.append("C5 进度锚偏离:仪器可能改变存储路径,按行为中性复核失败分支降级归因")
        return "INCONCLUSIVE-ATTRIBUTION"
    if 0.1 < ps < 0.8:
        return "INCONCLUSIVE-ATTRIBUTION"
    return "INCONCLUSIVE-UNLISTED"


def slot_value(page: bytes, slot: int) -> int:
    return struct.unpack_from("<Q", page, MARKER_BASE + 8 * slot)[0]


def validate_page(path: pathlib.Path, expected_prefix: bytes | None, require_prefix: bool) -> tuple[dict, bytes]:
    data = path.read_bytes()
    if len(data) != PAGE_SIZE:
        raise SystemExit(f"{path}: size {len(data)} != {PAGE_SIZE}")
    if data[0xF000:0xF008] != b"Y35ATL06" or data[0x10000:0x10008] != b"Y35AXNU2":
        raise SystemExit(f"{path}: tail/xnu magic mismatch")
    is_knuf = data[0x0000:0x0004] == b"KNUF" and b"panic(" in data[:0x4000]
    if data[0x100:0x108] != b"Y35ACIN2" and not is_knuf:
        raise SystemExit(f"{path}: 0x100 magic mismatch without valid KNUF paniclog")
    prefix = data[PREFIX_OFFSET:PREFIX_OFFSET + 8]
    if require_prefix and expected_prefix is not None and prefix != expected_prefix:
        raise SystemExit(f"{path}: candidate prefix {prefix.hex()} != {expected_prefix.hex()}")
    info = {
        "path": str(path),
        "size": len(data),
        "sha256": hashlib.sha256(data).hexdigest(),
        "prefix": prefix.hex(),
        "header_mode": "KNUF-paniclog" if is_knuf else "Y35ACIN2-clean",
        "panic": is_knuf or (b"panic(" in data) or (b"Kernel data abort" in data),
    }
    return info, data


def extract_ascii_snippets(data: bytes) -> list[str]:
    spans: list[str] = []
    for region in (data[0x0074:0xF000], data[0x10010:]):
        for match in re.finditer(rb"[\x20-\x7e\r\n]{16,}", region):
            text = match.group(0).decode("ascii", errors="replace").strip()
            if text:
                spans.append(text)
    return spans[:30]


def parse_hex_slots(raw: str) -> tuple[int, ...]:
    # N4 (storage audit MAJOR, rev6.11): an explicit empty/whitespace list
    # used to silently disable the reserved-slot gate (0xC0 canary wash).
    # Fail closed: omission (None) is the only way to get the generation
    # default; an explicit value must be a non-empty well-formed list.
    if not raw.strip():
        raise SystemExit("empty --reserved-slots list: omit the flag to use "
                         "the page-generation default (N4 fail-closed)")
    slots = []
    for part in raw.split(","):
        # N4 follow-up (helper recheck): fail closed on malformed lists
        # (stray/empty segments) with the same clean refusal as an
        # out-of-range slot, never an uncaught ValueError traceback.
        try:
            val = int(part.strip(), 0)
        except ValueError:
            raise SystemExit(f"malformed slot entry: {part!r}") from None
        if not (0 <= val <= 0xFF):
            raise SystemExit(f"slot out of range 0x00..0xFF: {part!r}")
        slots.append(val)
    return tuple(slots)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("baseline", type=pathlib.Path)
    parser.add_argument("candidate", type=pathlib.Path)
    parser.add_argument(
        "--expect-kernel-prefix",
        required=True,
        help="16-hex-character (8-byte) SHA-256 prefix of the expected kernel.macho",
    )
    parser.add_argument(
        "--reserved-slots",
        default=None,
        help="Comma-separated slot indices that must remain zero; when "
             "omitted the reserved set is chosen by page generation "
             "(PAGE_CONTRACTS, design §5.1). Explicit values must be "
             "non-empty well-formed lists; empty or malformed lists are "
             "refused (N4 fail-closed), never a silent gate disable",
    )
    parser.add_argument(
        "--profile", choices=("strict", "Bringup4C"), default="strict",
        help="Bringup4C permits an absent wait group on fresh v116/v117 four-core boots",
    )
    args = parser.parse_args(argv)
    bringup4c = args.profile == "Bringup4C"

    if len(args.expect_kernel_prefix) != 16 or not re.fullmatch(r"[0-9a-fA-F]{16}", args.expect_kernel_prefix):
        if bringup4c:
            print("status: INCONCLUSIVE (Bringup4C requires a 16-hex kernel prefix)")
            return 3
        raise SystemExit(f"expected 16-hex kernel prefix, got {args.expect_kernel_prefix!r}")
    expected_prefix = bytes.fromhex(args.expect_kernel_prefix)
    explicit_reserved = (parse_hex_slots(args.reserved_slots)
                         if args.reserved_slots is not None else None)

    base_info, base_raw = validate_page(args.baseline, expected_prefix, require_prefix=False)
    # Bringup4C handles a prefix mismatch as inconclusive (rc 3) below.
    cand_info, raw = validate_page(args.candidate, expected_prefix, require_prefix=not bringup4c)

    # Page generation is pinned to the expected prefix (§5.8); slot
    # presence never decides the generation. Unmapped prefixes keep the
    # legacy exp-30 regression contract (exp-29 real pages stay rc 3);
    # a fully-instrumented page under an unmapped prefix is refused.
    contract = PAGE_CONTRACTS.get(cand_info["prefix"])
    # N3 (storage audit, rev6.11): value comparison, not object identity.
    # `is` silently dropped the whole exp30b adjudication block for an
    # equal-but-distinct slot tuple (e.g. rebuilt from a serialized
    # contract), routing the page to the wrong generation's rules.
    exp30b_mode = contract is not None and contract[0] == EXP30B_INSTRUMENTATION_SLOTS
    exp40_mode = contract is not None and contract[0] == EXP40_INSTRUMENTATION_SLOTS
    exp41_mode = contract is not None and contract[0] == EXP41_INSTRUMENTATION_SLOTS
    exp43_mode = contract is not None and contract[0] == EXP43_INSTRUMENTATION_SLOTS
    m7_mode = contract is not None and contract[0] == M7_INSTRUMENTATION_SLOTS
    m7_cpu1_ro_mode = contract is not None and contract[0] == M7_CPU1_RO_PROBE_SLOTS
    m7_cpu1_beacon_mode = contract is not None and contract[0] == M7_CPU1_BEACON_SLOTS
    reserved = (explicit_reserved if explicit_reserved is not None
                else (contract[1] if contract is not None else DEFAULT_RESERVED))

    if bringup4c:
        if (not m7_cpu1_beacon_mode or cand_info["prefix"] not in BRINGUP4C_PREFIXES
                or cand_info["prefix"] != expected_prefix.hex()):
            print("status: INCONCLUSIVE (Bringup4C requires a matching v116/v117 beacon prefix, "
                  f"expected={expected_prefix.hex()} candidate={cand_info['prefix']})")
            return 3
        if 0xC0 not in reserved:
            reserved += (0xC0,)

    print("== identity ==")
    for item in (base_info, cand_info):
        print(
            f"{item['path']} size={item['size']} sha256={item['sha256']} "
            f"prefix={item['prefix']} header={item['header_mode']} panic={item['panic']}"
        )

    print("== all non-zero slots (0x01..0xFF) ==")
    for slot in range(0x01, 0x100):
        val = slot_value(raw, slot)
        if val != 0:
            label = SLOT_LABELS.get(slot, "<unlabeled>")
            print(f"0x{slot:02X} {label:<48s} {val} ({val:#x})")

    print("== reserved check ==")
    reserved_bad = False
    for slot in reserved:
        val = slot_value(raw, slot)
        print(f"0x{slot:02X} {val} ({val:#x})")
        if val != 0:
            reserved_bad = True

    wait_start = slot_value(raw, 0x88)
    wait_deadline = slot_value(raw, 0x89)
    last_rtc = slot_value(raw, 0x8E)
    rtc_count = slot_value(raw, 0x86)
    print("== timer rate check (19.2 MHz) ==")
    storm_detected = False
    if wait_start and last_rtc >= wait_start:
        elapsed_ticks = last_rtc - wait_start
        elapsed_s = elapsed_ticks / TIMER_FREQ_HZ
        rate_hz = (rtc_count / elapsed_s) if elapsed_s > 0 else 0.0
        deadline_delta_s = (wait_deadline - wait_start) / TIMER_FREQ_HZ if wait_deadline >= wait_start else 0.0
        storm_detected = rate_hz > IRQ_STORM_THRESHOLD_HZ
        print(
            f"rtclock_intr={rtc_count} elapsed_ticks={elapsed_ticks} ({elapsed_s:.6f} s) "
            f"wait_span={deadline_delta_s:.6f} s effective_rate_hz={rate_hz:.1f} "
            f"irq_storm={storm_detected}"
        )
    else:
        print(f"rtclock_intr={rtc_count} wait_start={wait_start} last_rtc={last_rtc}")

    if cand_info["header_mode"] == "KNUF-paniclog":
        print("== knuf_paniclog ==")
        print(raw[0x74:0x0A50].split(b"\x00", 1)[0].decode("ascii", errors="replace").rstrip())

    snippets = extract_ascii_snippets(raw)
    if snippets:
        print("== ascii_snippets ==")
        for snippet in snippets:
            print("TEXT:", snippet)

    print("== summary ==")
    vfs_ok = slot_value(raw, 0x67)
    vfs_err = slot_value(raw, 0x68)
    setconf_ret = slot_value(raw, 0x66)
    md0_resolved = slot_value(raw, 0x6F)
    load_init = slot_value(raw, 0x5E)
    print(
        f"setconf_ret={setconf_ret:#x} md0_resolved={md0_resolved:#x} "
        f"vfs_mount_ok={vfs_ok:#x} vfs_err={vfs_err:#x} load_init={load_init:#x} "
        f"sha256_fb={slot_value(raw, 0xBA)} sha1_fb={slot_value(raw, 0xBB)} "
        f"irq_storm={storm_detected} reserved_bad={reserved_bad} panic={cand_info['panic']}"
    )
    if exp30b_mode:
        print("== exp30b adjudication ==")
        branch, fails, lines = adjudicate_exp30b(raw)
        for line in lines:
            print(line)
        if reserved_bad:
            print("status: RESERVED_SLOT_VIOLATION")
            return 2
        if fails:
            for reason in fails:
                print("exp30b completeness/self-consistency failure:", reason)
            print("status: INCONCLUSIVE (exp-30b instrumentation missing or inconsistent)")
            return 3
        print(f"branch: {branch}")
        print(f"status: {branch}")
        return 0

    if m7_mode or m7_cpu1_ro_mode or m7_cpu1_beacon_mode:
        print("== M7 adjudication ==")
        if m7_cpu1_beacon_mode:
            beacon_vals = {s_: slot_value(raw, s_) for s_ in CPU1_BEACON_NEW_SLOTS}
            print(
                "CPU1BEACON: "
                + " ".join(f"e{s_-0xe0}={beacon_vals[s_]:#x}" for s_ in CPU1_BEACON_NEW_SLOTS)
            )
            allow_no_wait = bringup4c and not reserved_bad
            if allow_no_wait:
                if (cand_info["panic"] or slot_value(raw, 0x96) != 4
                        or beacon_vals[0xE5] != CPU1_SMP_BEACON or not all(beacon_vals.values())):
                    print("status: INCONCLUSIVE (Bringup4C requires a panic-free four-core beacon)")
                    return 3
                # A/B snapshots are taken at boot. Later log or tick changes alone
                # cannot distinguish a new boot from a second read of the same one.
                if all(slot_value(raw, s) == slot_value(base_raw, s)
                       for s in (0xD4, 0xD5, 0xD6, 0xD7)):
                    print("status: INCONCLUSIVE (Bringup4C stale boot snapshots 0xD4..0xD7)")
                    return 3
            _masked = bytearray(raw)
            for s_ in CPU1_BEACON_NEW_SLOTS:
                struct.pack_into("<Q", _masked, MARKER_BASE + 8 * s_, 0)
            # EXP30's armcpu-self-ipi=1 SGI count is optional. The v114
            # capture lacks the boot line, so require both its CPU1 beacon
            # and multiple ArmCpu starts before excluding it from closure.
            if beacon_vals[0xE5] == CPU1_SMP_BEACON and slot_value(raw, 0x96) > 1:
                struct.pack_into("<Q", _masked, MARKER_BASE + 8 * 0x63, 0)
            branch, fails, lines = adjudicate_m7_cpu1_ro(
                bytes(_masked), allow_no_wait=allow_no_wait,
            )
        else:
            branch, fails, lines = (
                adjudicate_m7_cpu1_ro(raw) if m7_cpu1_ro_mode else adjudicate_m7(raw)
            )
        for line in lines:
            print(line)
        if reserved_bad:
            print("status: RESERVED_SLOT_VIOLATION")
            return 2
        if fails:
            for reason in fails:
                print("M7 completeness/closure failure:", reason)
            print(f"defect-branch: {branch}")
            print("status: INCONCLUSIVE (M7 instrument defect; the declared set is "
                  "closed, so a zero declared slot or an undeclared non-zero slot "
                  "means the kernel or its stores are not what the prefix claims)")
            return 3
        print(f"branch: {branch}")
        print(f"status: {branch}")
        return 0

    if exp43_mode:
        print("== exp43 adjudication ==")
        branch, fails, lines = adjudicate_exp43(raw)
        for line in lines:
            print(line)
        if reserved_bad:
            print("status: RESERVED_SLOT_VIOLATION")
            return 2
        if fails:
            for reason in fails:
                print("exp43 completeness/contradiction failure:", reason)
            print(f"defect-branch: {branch}")
            if branch == "PTH-KEXT-REQUIRED":
                print("status: PTH-KEXT-REQUIRED (M0-2 panic subtype; pthread kext required, Phase B; no second boot shot)")
            else:
                print("status: INCONCLUSIVE (exp-43 instrument defect or contradiction; M0 failure = no second boot shot)")
            return 3
        print(f"branch: {branch}")
        print(f"status: {branch}")
        return 0

    if exp41_mode:
        print("== exp41 adjudication ==")
        branch, fails, lines = adjudicate_exp41(raw)
        for line in lines:
            print(line)
        if reserved_bad:
            print("status: RESERVED_SLOT_VIOLATION")
            return 2
        if fails:
            for reason in fails:
                print("exp41 completeness/contradiction failure:", reason)
            print(f"defect-branch: {branch}")
            print("status: INCONCLUSIVE (exp-41 instrument defect or contradiction; M0 failure = no second boot shot)")
            return 3
        print(f"branch: {branch}")
        print(f"status: {branch}")
        return 0

    if exp40_mode:
        print("== exp40 adjudication ==")
        branch, fails, lines = adjudicate_exp40(raw)
        for line in lines:
            print(line)
        if reserved_bad:
            print("status: RESERVED_SLOT_VIOLATION")
            return 2
        if fails:
            for reason in fails:
                print("exp40 completeness/contradiction failure:", reason)
            print("status: INCONCLUSIVE (exp-40 instrument defect or contradiction; M0 failure = no second boot shot)")
            return 3
        print(f"branch: {branch}")
        print(f"status: {branch}")
        return 0

    if contract is None and cand_info["prefix"] not in LEGACY_REGRESSION_PREFIXES:
        # §5.8 (rev6.10, audit P1): prefixes outside the frozen table are
        # refused outright; the refusal must NOT be conditioned on old-slot
        # completeness (missing-slot and GICv2-exempt unknown-prefix pages
        # used to slip into the legacy path). Only the exp-29 legacy
        # regression whitelist keeps its rc3 semantics.
        print(f"prefix {cand_info['prefix']} not in PAGE_CONTRACTS: refusing to adjudicate")
        print("status: INCONCLUSIVE (prefix outside the frozen contract table)")
        return 1

    zero_instr = [s for s in EXP30_INSTRUMENTATION_SLOTS if slot_value(raw, s) == 0]
    gicv2 = slot_value(raw, 0xA2) == 1
    # 0x61: unreachable on the GICv2 branch (all counter()/waitClear callers
    # are GICv3-only). 0x63: requires armcpu-self-ipi=1; its absence is the
    # normal single-CPU boot configuration on either GIC revision.
    path_not_reached = [s for s in zero_instr if s in EXP30_CONDITIONAL_SLOTS
                        and (s != 0x61 or gicv2)]
    missing_instr = [s for s in zero_instr if s not in path_not_reached]
    if zero_instr:
        print("== exp30 instrumentation check ==")
        if missing_instr:
            print("missing slots:", ", ".join(f"0x{s:02X}" for s in missing_instr))
        if path_not_reached:
            print("path not reached (instrumentation live, alternate path proven):",
                  ", ".join(f"0x{s:02X}" for s in path_not_reached),
                  f"gGicV2={slot_value(raw, 0xA2)}")
    if reserved_bad:
        print("status: RESERVED_SLOT_VIOLATION")
        return 2
    if missing_instr:
        print("status: INCONCLUSIVE (exp-30 instrumentation slots missing)")
        return 3
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
