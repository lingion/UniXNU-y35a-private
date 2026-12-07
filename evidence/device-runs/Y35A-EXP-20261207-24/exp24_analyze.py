#!/usr/bin/env python3
"""
exp24_analyze.py -- 只读解码 Y35A exp-24 诊断页。

用法:
    python3 exp24_analyze.py <baseline-page.bin> <candidate-page.bin>

本脚本只读。它不写任何文件，不接触设备，不创建 .device.lock，不调用
fastboot。它只读取两份页镜像和 order 29 补丁本身。

段边界 (来自 order 29 补丁的 store 公式 gPanicBase + 0xF000ULL + 8ULL * (v)):

    页大小              69632 字节 = 0x11000
    标记段基址          0xF000
    槽宽                8 字节 (小端 u64)
    标记段上界          0xF800 (不含) = 0xF000 + 8 * 0x100
    槽号范围            0x00 .. 0xFF，共 256 槽
    exp-23 槽           0x7B .. 0x7F -> 文件偏移 0xF3D8 .. 0xF400 (含)
    exp-24 槽           0x80 .. 0x8F -> 文件偏移 0xF400 .. 0xF480 (含)
    magic A             0x100   .. 0x108   = "Y35ACIN2"
    magic B             0x10000 .. 0x10008 = "Y35AXNU2"
    kernel 前缀         0x10008 .. 0x10010 = kernel.macho SHA-256 前 8 字节

偏移换算: 文件偏移 = 0xF000 + 8 * 槽号。0x80 -> 0xF400，0x8F -> 0xF478。

槽位来源:
    order 29  patches/xnu/native-y35a-timer-wait-probe-v1.patch
              SHA-256 8058fa29f042cc11ecf3a6f00251be504c1ba8b51c32d2ce76ae09b532a8e419
    order 28  patches/xnu/native-y35a-iolock-sleep-return-probe-v1.patch
              提供 0x7B .. 0x7F (exp-23 槽，exp-24 仍然在镜像里)

判读表来源: LIVE-TARGET.md 「下一步：exp-24 定时器中断探针」。
    tick 恒 0                       -> 通用定时器中断从未执行
    tick 非零而 0x81 空             -> deadline 路径或调度器唤醒投递有问题
    0x81 落而 0x7F 空               -> thread_block 返回前的丢唤醒或锁竞争
"""

import argparse
import hashlib
import re
import sys
from pathlib import Path


PAGE_SIZE = 69632
PAGE_SIZE_HEX = 0x11000

MARKERS_BASE = 0xF000
MARKER_WIDTH = 8
SLOT_COUNT = 0x100
MARKERS_END = MARKERS_BASE + MARKER_WIDTH * SLOT_COUNT

MAGIC_A_OFFSET = 0x100
MAGIC_A = b"Y35ACIN2"
MAGIC_B_OFFSET = 0x10000
MAGIC_B = b"Y35AXNU2"
KERNEL_PREFIX_OFFSET = 0x10008
KERNEL_PREFIX_LEN = 8

PATCH_REL = Path("patches/xnu/native-y35a-timer-wait-probe-v1.patch")
PATCH_SHA256 = (
    "8058fa29f042cc11ecf3a6f00251be504c1ba8b51c32d2ce76ae09b532a8e419"
)
STORE_FORMULA = "gPanicBase + 0xF000ULL + 8ULL * (v)"

EXP23_SLOTS = {
    0x7B: "IORecursiveLockSleepDeadline 内，调用 lck_mtx_sleep_deadline 之前",
    0x7C: "lck_mtx_sleep_deadline 返回之后",
    0x7D: "lock->thread/count 两个 assert 之后",
    0x7E: "lock->thread/count 复原之后，return 之前",
    0x7F: (
        "lck_mtx_sleep_deadline 内，thread_block() 返回之后、"
        "重新加锁分支之前"
    ),
}

# 槽号 -> (语义, 值类别, 守卫)
#   守卫 guarded   : Y35A_TIMER_SLOT，四重守卫 (armed / sleep_active / 线程 / gPanicBase)
#   守卫 unguarded : Y35A_RTC_SLOT 与 Y35A_RTC_TICK，只守卫 gPanicBase != 0
EXP24_SLOTS = {
    0x80: ("进入 lck_mtx_sleep_deadline", "marker", "guarded"),
    0x81: ("assert_wait_deadline 返回", "marker", "guarded"),
    0x82: ("解锁/睡眠分支之后", "marker", "guarded"),
    0x86: ("rtclock_intr 无条件 tick 计数", "tick", "unguarded"),
    0x88: ("入口 mach_absolute_time()", "mat", "guarded"),
    0x89: ("deadline 入参", "mat", "guarded"),
    0x8A: ("assert_wait_deadline 返回值 (uint64_t)res", "wait_result", "guarded"),
    0x8B: ("assert 返回后 CNTP_CTL_EL0", "ctl", "guarded"),
    0x8C: ("assert 返回后 CNTV_CTL_EL0", "ctl", "guarded"),
    0x8D: ("assert 返回后 CNTP_TVAL_EL0", "tval", "guarded"),
    0x8E: ("最近一次 rtclock_intr tick 的 mach_absolute_time()", "mat", "unguarded"),
    0x8F: ("arming 前 CNTP_CTL_EL0 (assert_wait_deadline 之前)", "ctl", "guarded"),
}

# 补丁和 LIVE-TARGET.md 都没有分配的 exp-24 区间槽位，必须保持为空。
EXP24_RESERVED = (0x83, 0x84, 0x85, 0x87)

EXP23_RANGE = (0x7B, 0x7F)
EXP24_RANGE = (0x80, 0x8F)

# osfmk/kern/kern_types.h: typedef int wait_result_t;
WAIT_RESULT = {
    -1: "THREAD_WAITING",
    0: "THREAD_AWAKENED",
    1: "THREAD_TIMED_OUT",
    2: "THREAD_INTERRUPTED",
    3: "THREAD_RESTART",
    10: "THREAD_NOT_WAITING",
}

# osfmk/arm64/proc_reg.h: CNTP_CTL_EL0 与 CNTV_CTL_EL0 共用同一组位定义。
CTL_BITS = (
    (0, "ENABLE/IENABLE"),
    (1, "IMASKED/IM"),
    (2, "ISTATUS/STATUS"),
)

PANIC_STRINGS = (b"panic(", b"Kernel data abort", b"panic")


def slot_offset(slot):
    return MARKERS_BASE + MARKER_WIDTH * slot


def read_slot(data, slot):
    offset = slot_offset(slot)
    raw = data[offset : offset + MARKER_WIDTH]
    if len(raw) != MARKER_WIDTH:
        raise ValueError(
            f"槽 0x{slot:02X} 短读: 文件偏移 {offset:#x} 不足 {MARKER_WIDTH} 字节"
        )
    return raw, int.from_bytes(raw, byteorder="little", signed=False)


def validate_page(data, label):
    if len(data) != PAGE_SIZE:
        raise ValueError(
            f"{label}: 页长度必须是 {PAGE_SIZE} 字节 ({PAGE_SIZE_HEX:#x})，"
            f"实际 {len(data)}"
        )
    magic_a = data[MAGIC_A_OFFSET : MAGIC_A_OFFSET + len(MAGIC_A)]
    if magic_a != MAGIC_A:
        raise ValueError(
            f"{label}: {MAGIC_A_OFFSET:#x} 处 magic 不是 {MAGIC_A!r}，实际 {magic_a!r}"
        )
    magic_b = data[MAGIC_B_OFFSET : MAGIC_B_OFFSET + len(MAGIC_B)]
    if magic_b != MAGIC_B:
        raise ValueError(
            f"{label}: {MAGIC_B_OFFSET:#x} 处 magic 不是 {MAGIC_B!r}，实际 {magic_b!r}"
        )
    kernel_prefix = data[
        KERNEL_PREFIX_OFFSET : KERNEL_PREFIX_OFFSET + KERNEL_PREFIX_LEN
    ]
    if len(kernel_prefix) != KERNEL_PREFIX_LEN:
        raise ValueError(
            f"{label}: {KERNEL_PREFIX_OFFSET:#x} 处 kernel 前缀短读"
        )
    return {
        "label": label,
        "size": len(data),
        "sha256": hashlib.sha256(data).hexdigest(),
        "magic_a": magic_a.decode("ascii"),
        "magic_b": magic_b.decode("ascii"),
        "kernel_prefix": kernel_prefix.hex(),
    }


def derive_patch_slots(patch_path):
    """从补丁正文派生真实槽位表，不依赖文档描述。"""
    text = patch_path.read_text(encoding="utf-8")
    lines = text.splitlines()

    formula_lines = []
    timer = {}
    rtc = {}
    tick = {}
    in_tick_macro = False

    for number, line in enumerate(lines, start=1):
        if STORE_FORMULA in line:
            formula_lines.append(number)

        match = re.search(r"Y35A_TIMER_SLOT\((0x[0-9A-Fa-f]+)\s*,", line)
        if match:
            timer.setdefault(int(match.group(1), 16), []).append(number)

        match = re.search(r"Y35A_RTC_SLOT\((0x[0-9A-Fa-f]+)\s*,", line)
        if match:
            rtc.setdefault(int(match.group(1), 16), []).append(number)

        if re.search(r"#define\s+Y35A_RTC_TICK\s*\(\)", line):
            in_tick_macro = True
            continue
        if in_tick_macro:
            match = re.search(r"8ULL \* (0x[0-9A-Fa-f]+)", line)
            if match:
                tick.setdefault(int(match.group(1), 16), []).append(number)
            if "} while (0)" in line:
                in_tick_macro = False

    if len(formula_lines) < 2:
        raise ValueError(
            f"补丁里只找到 {len(formula_lines)} 行 store 公式，"
            f"预期至少 2 行 (Y35A_TIMER_SLOT 与 Y35A_RTC_SLOT)"
        )

    derived = {}
    for slot in timer:
        derived[slot] = "guarded"
    for slot in rtc:
        derived[slot] = "unguarded"
    for slot in tick:
        derived[slot] = "unguarded"

    return {
        "path": str(patch_path),
        "sha256": hashlib.sha256(patch_path.read_bytes()).hexdigest(),
        "formula_lines": formula_lines,
        "timer_slots": timer,
        "rtc_slots": rtc,
        "tick_slots": tick,
        "derived": derived,
    }


def compare_slot_maps(derived):
    implemented = {slot: guard for slot, (_, _, guard) in EXP24_SLOTS.items()}
    only_patch = sorted(set(derived) - set(implemented))
    only_script = sorted(set(implemented) - set(derived))
    guard_mismatch = sorted(
        slot
        for slot in set(derived) & set(implemented)
        if derived[slot] != implemented[slot]
    )
    return {
        "implemented": implemented,
        "only_patch": only_patch,
        "only_script": only_script,
        "guard_mismatch": guard_mismatch,
        "consistent": not (only_patch or only_script or guard_mismatch),
    }


def signed64(value):
    return value - (1 << 64) if value >= (1 << 63) else value


def describe_wait_result(value):
    if value == 0:
        return "0 = THREAD_AWAKENED"
    signed = signed64(value)
    name = WAIT_RESULT.get(signed)
    if name:
        return f"{signed} = {name}"
    if value >= (1 << 63):
        return f"{signed} (未在 kern_types.h 枚举中)"
    return f"{value} (未在 kern_types.h 枚举中)"


def describe_ctl(value):
    if value == 0:
        return "全零 (定时器未使能、未屏蔽、无挂起中断)"
    parts = []
    for bit, name in CTL_BITS:
        parts.append(f"{name}={1 if value & (1 << bit) else 0}")
    extra = value & ~0x7
    text = ", ".join(parts)
    if extra:
        text += f", 其他位={extra:#x}"
    return text


def describe_tval(value):
    if value == 0:
        return "0 (未装载倒计时)"
    low = value & 0xFFFFFFFF
    signed_low = low - (1 << 32) if low >= (1 << 31) else low
    text = f"低 32 位 {signed_low}"
    if value >> 32:
        text += f", 高 32 位非零 {value >> 32:#x} (CNTP_TVAL_EL0 应为 32 位)"
    return text


def landed(value, slot):
    """标记槽落值判定: 补丁把槽号本身写进槽里。"""
    return value == slot


def verdict_class(tick_nonzero, landed_81, landed_7f, landed_80=None,
                  tick_after_entry=None):
    """Classify a candidate page.

    0x86 is a monotonic counter and 0x8E only keeps the last tick timestamp, so
    "a tick happened during the wait" is decided by comparing 0x8E against the
    entry timestamp in 0x88. A tick count that is nonzero but entirely earlier
    than the wait does not prove the deadline could fire.
    """
    if not tick_nonzero:
        return "T0", "tick 恒 0: 通用定时器中断从未执行"
    # The tick counter is unguarded, so tick==0 is an answer about the timer
    # even when the guarded thread probe never wrote. Only after a nonzero
    # count does an empty 0x80 mean the guard chain failed.
    if landed_80 is False:
        return "T4", ("0x80 空而 0x7B 落值: 三重守卫失效 (armed / "
                      "iolock_sleep_active / 线程身份)，或该镜像根本不含 "
                      "order 29；先用 0x10008 内核前缀排除后者，前缀相符时"
                      "本轮守卫链作废，不得据此下定时器结论")
    if tick_after_entry is None:
        return "T6", ("tick 非零且 0x80 落，但 0x88 或 0x8E 为 0，无法判断 tick "
                      "是否落在等待期间。0x88 为 0 表示入口 store 没写进去，可能"
                      "是 y35a_iolock_sleep_active 这个全局量被另一个线程的进出"
                      "中途清零；0x8E 为 0 而 0x86 非零表示同一无守卫序列里 "
                      "Y35A_RTC_TICK 生效而 Y35A_RTC_SLOT 没生效。两种都属于"
                      "页内自相矛盾，本轮作废重跑")
    if tick_after_entry is False:
        return "T5", ("tick 全部早于本次等待入口 (0x8E <= 0x88): 定时器曾经工作，"
                      "但 deadline 窗口内没有任何 tick，等价于本次唤醒不可能发生")
    if not landed_81:
        return "T1", "tick 非零而 0x81 空: deadline 路径或调度器唤醒投递有问题"
    if not landed_7f:
        return "T2", "0x81 落而 0x7F 空: 定位于 thread_block 返回前的丢唤醒或锁竞争"
    return "T3", "0x81 与 0x7F 同时落值: 等待正常返回，exp-23 的 S2 需重审"


def parse_slot_range(text):
    slots = []
    for part in text.split(","):
        part = part.strip()
        if not part:
            continue
        if "-" in part:
            low_text, high_text = part.split("-", 1)
            low = int(low_text, 16)
            high = int(high_text, 16)
            if low > high:
                raise ValueError(f"槽区间上下界颠倒: {part}")
            slots.extend(range(low, high + 1))
        else:
            slots.append(int(part, 16))
    for slot in slots:
        if not 0 <= slot < SLOT_COUNT:
            raise ValueError(f"槽号越界: {slot:#x} (允许 0x00..0xFF)")
    return slots


def render(args, baseline, candidate, patch_info, map_check):
    lines = []
    add = lines.append

    add("== exp-24 诊断页解码 ==")
    add(f"baseline : {args.baseline_page}")
    add(f"           {baseline['size']} 字节  SHA-256 {baseline['sha256']}")
    add(f"candidate: {args.candidate_page}")
    add(f"           {candidate['size']} 字节  SHA-256 {candidate['sha256']}")
    add("")
    add("== 段边界 ==")
    add(f"页大小 {PAGE_SIZE} 字节 = {PAGE_SIZE_HEX:#x}")
    add(
        f"标记段 0x{MARKERS_BASE:X} .. 0x{MARKERS_END:X} (不含)，"
        f"槽宽 {MARKER_WIDTH} 字节，槽号 0x00 .. 0x{ SLOT_COUNT - 1:02X}"
    )
    add("文件偏移 = 0xF000 + 8 * 槽号；0x80 -> 0xF400，0x8F -> 0xF478")
    add(
        f"magic A {MAGIC_A_OFFSET:#x} = {MAGIC_A.decode('ascii')}；"
        f"magic B {MAGIC_B_OFFSET:#x} = {MAGIC_B.decode('ascii')}；"
        f"kernel 前缀 {KERNEL_PREFIX_OFFSET:#x}..{KERNEL_PREFIX_OFFSET + KERNEL_PREFIX_LEN:#x}"
    )
    add("")
    add("== 页校验 ==")
    for info in (baseline, candidate):
        add(
            f"{info['label']:9s} 长度 {info['size']} OK；"
            f"magic A {info['magic_a']} OK；magic B {info['magic_b']} OK；"
            f"kernel 前缀 {info['kernel_prefix']}"
        )
    add("")
    add("== order 29 补丁 ==")
    add(f"路径 {patch_info['path']}")
    add(f"SHA-256 {patch_info['sha256']}")
    add(
        "SHA-256 校验: "
        + ("通过" if patch_info["sha256"] == PATCH_SHA256 else "失败")
    )
    add(
        "store 公式行: "
        + ", ".join(str(number) for number in patch_info["formula_lines"])
    )
    add(
        "Y35A_TIMER_SLOT (guarded): "
        + ", ".join(
            f"0x{slot:02X}@L{numbers[0]}"
            for slot, numbers in sorted(patch_info["timer_slots"].items())
        )
    )
    add(
        "Y35A_RTC_SLOT (unguarded): "
        + ", ".join(
            f"0x{slot:02X}@L{numbers[0]}"
            for slot, numbers in sorted(patch_info["rtc_slots"].items())
        )
    )
    add(
        "Y35A_RTC_TICK (unguarded): "
        + ", ".join(
            f"0x{slot:02X}@L{numbers[0]}"
            for slot, numbers in sorted(patch_info["tick_slots"].items())
        )
    )
    add("")
    add("== 槽位表一致性 (补丁派生 vs 本脚本实现) ==")
    if map_check["consistent"]:
        add(
            "一致: 补丁派生槽位 "
            + ", ".join(f"0x{slot:02X}" for slot in sorted(map_check["implemented"]))
        )
        add(
            "LIVE-TARGET.md 记录的槽位与补丁一致，无差异。"
        )
    else:
        add("!!! 不一致 !!!")
        if map_check["only_patch"]:
            add(
                "补丁有而脚本没有: "
                + ", ".join(f"0x{slot:02X}" for slot in map_check["only_patch"])
            )
        if map_check["only_script"]:
            add(
                "脚本有而补丁没有: "
                + ", ".join(f"0x{slot:02X}" for slot in map_check["only_script"])
            )
        if map_check["guard_mismatch"]:
            add(
                "守卫类别不一致: "
                + ", ".join(f"0x{slot:02X}" for slot in map_check["guard_mismatch"])
            )
    add(
        "补丁与文档都未分配的保留槽 (必须为空): "
        + ", ".join(f"0x{slot:02X}" for slot in EXP24_RESERVED)
    )
    add("")

    add("== 全槽位表 ==")
    add("槽号 | 文件偏移 | baseline | candidate | 变")
    add("--- | ---: | ---: | ---: | ---")
    table_slots = (
        parse_slot_range(args.slot_range)
        if args.slot_range
        else list(range(SLOT_COUNT))
    )
    changed_slots = []
    for slot in table_slots:
        _, base_value = read_slot(baseline_data, slot)
        _, cand_value = read_slot(candidate_data, slot)
        changed = base_value != cand_value
        if changed:
            changed_slots.append(slot)
        add(
            f"0x{slot:02X} | {slot_offset(slot):#x} | "
            f"0x{base_value:016x} | 0x{cand_value:016x} | "
            f"{'变' if changed else '同'}"
        )
    add("")
    add(
        "表内变化槽: "
        + (", ".join(f"0x{slot:02X}" for slot in changed_slots) or "无")
    )
    add("")

    add("== exp-23 槽位 (0x7B .. 0x7F，order 28) ==")
    add("槽号 | 文件偏移 | baseline | candidate | 变 | 落值 | 语义")
    add("--- | ---: | ---: | ---: | --- | --- | ---")
    exp23_cand = {}
    for slot in range(EXP23_RANGE[0], EXP23_RANGE[1] + 1):
        _, base_value = read_slot(baseline_data, slot)
        _, cand_value = read_slot(candidate_data, slot)
        exp23_cand[slot] = cand_value
        changed = base_value != cand_value
        add(
            f"0x{slot:02X} | {slot_offset(slot):#x} | "
            f"0x{base_value:016x} | 0x{cand_value:016x} | "
            f"{'变' if changed else '同'} | "
            f"{'落' if landed(cand_value, slot) else '空'} | "
            f"{EXP23_SLOTS[slot]}"
        )
    add("")

    add("== exp-24 槽位解码 (0x80 .. 0x8F，order 29) ==")
    add("槽号 | 文件偏移 | baseline | candidate | 变 | 守卫 | 语义 | 判读")
    add("--- | ---: | ---: | ---: | --- | --- | --- | ---")
    exp24_cand = {}
    exp24_base = {}
    for slot in range(EXP24_RANGE[0], EXP24_RANGE[1] + 1):
        _, base_value = read_slot(baseline_data, slot)
        _, cand_value = read_slot(candidate_data, slot)
        exp24_base[slot] = base_value
        exp24_cand[slot] = cand_value
        changed = base_value != cand_value
        if slot in EXP24_SLOTS:
            meaning, kind, guard = EXP24_SLOTS[slot]
            if kind == "marker":
                reading = (
                    "落值" if landed(cand_value, slot) else "空"
                )
            elif kind == "tick":
                reading = f"tick 计数 {cand_value}"
            elif kind == "wait_result":
                reading = describe_wait_result(cand_value)
            elif kind == "ctl":
                reading = describe_ctl(cand_value)
            elif kind == "tval":
                reading = describe_tval(cand_value)
            else:
                reading = f"mach_absolute_time {cand_value}"
            guard_text = guard
        else:
            meaning = "补丁与文档都未分配 (保留)"
            guard_text = "-"
            reading = "空" if cand_value == 0 else f"异常非零 {cand_value:#x}"
        add(
            f"0x{slot:02X} | {slot_offset(slot):#x} | "
            f"0x{base_value:016x} | 0x{cand_value:016x} | "
            f"{'变' if changed else '同'} | {guard_text} | {meaning} | {reading}"
        )
    add("")

    add("== CNTP_CTL_EL0 / CNTV_CTL_EL0 位域 ==")
    add("位定义来自 osfmk/arm64/proc_reg.h: bit0 ENABLE，bit1 IMASKED，bit2 ISTATUS")
    for slot, label in (
        (0x8F, "0x8F arming 前 CNTP_CTL_EL0"),
        (0x8B, "0x8B assert 返回后 CNTP_CTL_EL0"),
        (0x8C, "0x8C assert 返回后 CNTV_CTL_EL0"),
    ):
        value = exp24_cand[slot]
        bits = ", ".join(
            f"{name}={1 if value & (1 << bit) else 0}"
            for bit, name in CTL_BITS
        )
        add(f"{label} = 0x{value:016x} -> {bits}")
    add("")

    add("== mach_absolute_time 关系 ==")
    entry = exp24_cand[0x88]
    deadline = exp24_cand[0x89]
    last_tick = exp24_cand[0x8E]
    add(f"0x88 入口 mach_absolute_time = {entry}")
    add(f"0x89 deadline 入参         = {deadline}")
    add(f"0x8E 最近一次 tick 时间戳  = {last_tick}")
    if entry and deadline:
        add(f"0x89 - 0x88 计划等待时长 = {deadline - entry}")
    else:
        add("0x89 - 0x88 计划等待时长 = 不可算 (入口或 deadline 为 0)")
    if entry and last_tick:
        add(f"0x8E - 0x88 最近 tick 相对入口 = {last_tick - entry}")
    else:
        add("0x8E - 0x88 最近 tick 相对入口 = 不可算 (入口或 tick 时间戳为 0)")
    add("")

    add("== 判读 ==")
    tick_value = exp24_cand[0x86]
    tick_nonzero = tick_value != 0
    landed_80 = landed(exp24_cand[0x80], 0x80)
    landed_81 = landed(exp24_cand[0x81], 0x81)
    landed_82 = landed(exp24_cand[0x82], 0x82)
    landed_7f = landed(exp23_cand[0x7F], 0x7F)

    add(f"0x86 tick 计数 = {tick_value} ({'非零' if tick_nonzero else '零'})")
    add(f"0x80 进入 lck_mtx_sleep_deadline = {'落' if landed_80 else '空'}")
    add(f"0x81 assert_wait_deadline 返回  = {'落' if landed_81 else '空'}")
    add(f"0x82 解锁/睡眠分支之后         = {'落' if landed_82 else '空'}")
    add(f"0x7F thread_block 返回之后     = {'落' if landed_7f else '空'}")
    add("")
    add("判读表 (LIVE-TARGET.md):")
    add("  tick 恒 0            -> 通用定时器中断从未执行")
    add("  tick 非零而 0x81 空  -> deadline 路径或调度器唤醒投递有问题")
    add("  0x81 落而 0x7F 空    -> thread_block 返回前的丢唤醒或锁竞争")
    add("")
    add("tick × 0x81 × 0x7F 交叉表:")
    add("tick | 0x81 | 0x7F | 类别 | 判读")
    add("--- | --- | --- | --- | ---")
    if tick_nonzero and entry and last_tick:
        tick_after_entry = last_tick > entry
    else:
        tick_after_entry = None
    actual_row = None
    for tick_flag in (False, True):
        for flag_81 in (False, True):
            for flag_7f in (False, True):
                code, text = verdict_class(tick_flag, flag_81, flag_7f)
                is_actual = (
                    tick_flag == tick_nonzero
                    and flag_81 == landed_81
                    and flag_7f == landed_7f
                )
                marker = "  <== 本页" if is_actual else ""
                if is_actual:
                    actual_row = (code, text)
                add(
                    f"{'非零' if tick_flag else '零'} | "
                    f"{'落' if flag_81 else '空'} | "
                    f"{'落' if flag_7f else '空'} | {code} | {text}{marker}"
                )
    add("")
    if not landed_80:
        add(
            "前置条件未满足: 0x80 空，说明探针从未进入 lck_mtx_sleep_deadline；"
            "此时 0x81、0x82 和 0x88..0x8F 必然全空，判读表不适用。"
        )
    if actual_row:
        add(f"判定类别: {actual_row[0]}")
        add(f"判读: {actual_row[1]}")
    refined_code, refined_text = verdict_class(
        tick_nonzero, landed_81, landed_7f, landed_80, tick_after_entry
    )
    add(
        f"精化类别: {refined_code} "
        f"(附加轴 0x80={'落' if landed_80 else '空'}, "
        f"tick 晚于入口="
        f"{'未知' if tick_after_entry is None else ('是' if tick_after_entry else '否')})"
    )
    add(f"精化判读: {refined_text}")
    if tick_nonzero and (not entry or not last_tick):
        add(
            "注意: 0x86 非零但 0x88 或 0x8E 为 0，页内自相矛盾，"
            "本轮按写异常作废。"
        )
    add("")

    add("== 保留槽检查 ==")
    reserved_failures = [
        f"0x{slot:02X}"
        for slot in EXP24_RESERVED
        if exp24_cand[slot] != 0
    ]
    if reserved_failures:
        add("异常: 保留槽非零: " + ", ".join(reserved_failures))
    else:
        add(
            "保留槽 "
            + ", ".join(f"0x{slot:02X}" for slot in EXP24_RESERVED)
            + " 全部为空。"
        )
    add("")

    add("== 页内字节差异 ==")
    diff_offsets = [
        offset
        for offset in range(PAGE_SIZE)
        if baseline_data[offset] != candidate_data[offset]
    ]
    add(f"两页差异字节数: {len(diff_offsets)}")
    if diff_offsets:
        runs = []
        start = previous = diff_offsets[0]
        for offset in diff_offsets[1:]:
            if offset == previous + 1:
                previous = offset
                continue
            runs.append((start, previous))
            start = previous = offset
        runs.append((start, previous))
        for low, high in runs:
            if low == high:
                span = f"{low:#x}"
            else:
                span = f"{low:#x}..{high:#x}"
            add(
                f"  {span}: "
                f"{baseline_data[low:high + 1].hex()} -> "
                f"{candidate_data[low:high + 1].hex()}"
            )
    add("")

    add("== panic 串扫描 ==")
    for info, data in (
        ("baseline", baseline_data),
        ("candidate", candidate_data),
    ):
        hits = [text for text in PANIC_STRINGS if text in data]
        add(
            f"{info:9s} "
            + (
                "命中: " + ", ".join(text.decode("ascii") for text in hits)
                if hits
                else "不含 panic(、Kernel data abort，裸串 panic 也没有"
            )
        )
    add("")

    return "\n".join(lines)


def check_exp23_regression(baseline_data, candidate_data):
    """exp-23 携带的镜像没有 order 29，用它做回归基线。"""
    failures = []
    _, base_7b = read_slot(baseline_data, 0x7B)
    _, cand_7b = read_slot(candidate_data, 0x7B)
    if cand_7b != 0x7B:
        failures.append(f"0x7B 候选值应为 0x7b，实际 0x{cand_7b:016x}")
    if base_7b == cand_7b:
        failures.append("0x7B 应当相对 baseline 发生变化，实际未变")
    for slot in range(0x7C, 0x80):
        _, base_value = read_slot(baseline_data, slot)
        _, cand_value = read_slot(candidate_data, slot)
        if base_value != cand_value:
            failures.append(
                f"0x{slot:02X} 应当相对 baseline 不变，"
                f"实际 0x{base_value:016x} -> 0x{cand_value:016x}"
            )
        if cand_value != 0:
            failures.append(
                f"0x{slot:02X} 应当为空，实际 0x{cand_value:016x}"
            )
    for slot in range(EXP24_RANGE[0], EXP24_RANGE[1] + 1):
        _, cand_value = read_slot(candidate_data, slot)
        if cand_value != 0:
            failures.append(
                f"0x{slot:02X} 应当为 0 (exp-23 没有 order 29)，"
                f"实际 0x{cand_value:016x}"
            )
    return failures


def main():
    global baseline_data, candidate_data

    parser = argparse.ArgumentParser(
        description="只读解码 Y35A exp-24 诊断页 (baseline 对比 candidate)。"
    )
    parser.add_argument("baseline_page", type=Path)
    parser.add_argument("candidate_page", type=Path)
    parser.add_argument(
        "--patch",
        type=Path,
        default=None,
        help="order 29 补丁路径，默认取仓库内 patches/xnu/ 下的固定位置",
    )
    parser.add_argument(
        "--slot-range",
        default=None,
        help="只列这些槽，例如 0x7B-0x8F 或 0x80,0x86；默认列 0x00..0xFF 全部槽",
    )
    parser.add_argument(
        "--expect-exp23-regression",
        action="store_true",
        help="断言 exp-23 回归: 0x7B 变为 0x7b，0x7C..0x7F 不变且为空，"
        "0x80..0x8F 全零",
    )
    parser.add_argument(
        "--expect-kernel-prefix",
        default=None,
        help="断言候选页 0x10008 的内核前缀等于绑定的 kernel.macho SHA-256 "
        "前 8 字节；不等则说明抓到的页不是本轮镜像，T4 必须按作废处理",
    )
    args = parser.parse_args()

    # evidence/device-runs/Y35A-EXP-20261207-24/exp24_analyze.py -> 仓库根
    repo_root = Path(__file__).resolve().parents[3]
    patch_path = args.patch if args.patch else repo_root / PATCH_REL

    baseline_data = args.baseline_page.read_bytes()
    candidate_data = args.candidate_page.read_bytes()

    baseline = validate_page(baseline_data, "baseline")
    candidate = validate_page(candidate_data, "candidate")

    patch_info = derive_patch_slots(patch_path)
    if patch_info["sha256"] != PATCH_SHA256:
        raise ValueError(
            f"补丁 SHA-256 不符: 预期 {PATCH_SHA256}，实际 {patch_info['sha256']}"
        )
    map_check = compare_slot_maps(patch_info["derived"])

    output = render(args, baseline, candidate, patch_info, map_check)
    print(output)

    exit_code = 0
    if not map_check["consistent"]:
        print(
            "ERROR: 槽位表与补丁不一致，见上方「槽位表一致性」段落。",
            file=sys.stderr,
        )
        exit_code = 2

    if args.expect_exp23_regression:
        failures = check_exp23_regression(baseline_data, candidate_data)
        print("== exp-23 回归断言 ==")
        if failures:
            print("失败:")
            for failure in failures:
                print(f"- {failure}")
            if exit_code == 0:
                exit_code = 3
        else:
            print(
                "通过: 0x7B 由 0 变为 0x7b；0x7C..0x7F 相对 baseline 不变且为空；"
                "0x80..0x8F 全部为 0 (exp-23 镜像不含 order 29)。"
            )

    if args.expect_kernel_prefix:
        expected = args.expect_kernel_prefix.lower().strip()
        actual = candidate["kernel_prefix"]
        print("== 内核前缀断言 ==")
        print(f"绑定前缀 {expected} / 候选页前缀 {actual}")
        if actual != expected:
            print(
                "失败: 候选页内核前缀与绑定值不符，抓到的页不属于本轮镜像，"
                "任何 T4/T5 结论都不得据此得出。",
                file=sys.stderr,
            )
            if exit_code == 0:
                exit_code = 4
        else:
            print("通过: 候选页内核前缀与绑定的 kernel.macho SHA-256 前 8 字节一致。")

    return exit_code


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (OSError, UnicodeError, ValueError) as error:
        print(f"ERROR: {error}", file=sys.stderr)
        sys.exit(1)
