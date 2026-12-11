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

# prefix -> (instrumentation slot set, reserved set). Exactly three keys
# (rev6.6); any other prefix is refused (rc 1), never heuristically judged.
PAGE_CONTRACTS = {
    "eb1c6a3fe29ec73c": (EXP30_INSTRUMENTATION_SLOTS, DEFAULT_RESERVED),
    "787732273eaf8d99": (EXP30_INSTRUMENTATION_SLOTS, DEFAULT_RESERVED),
    EXP30B_KERNEL_PREFIX: (EXP30B_INSTRUMENTATION_SLOTS, (0xC0,)),
}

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
    args = parser.parse_args(argv)

    if len(args.expect_kernel_prefix) != 16 or not re.fullmatch(r"[0-9a-fA-F]{16}", args.expect_kernel_prefix):
        raise SystemExit(f"expected 16-hex kernel prefix, got {args.expect_kernel_prefix!r}")
    expected_prefix = bytes.fromhex(args.expect_kernel_prefix)
    explicit_reserved = (parse_hex_slots(args.reserved_slots)
                         if args.reserved_slots is not None else None)

    base_info, _ = validate_page(args.baseline, expected_prefix, require_prefix=False)
    cand_info, raw = validate_page(args.candidate, expected_prefix, require_prefix=True)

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
    reserved = (explicit_reserved if explicit_reserved is not None
                else (contract[1] if contract is not None else DEFAULT_RESERVED))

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
