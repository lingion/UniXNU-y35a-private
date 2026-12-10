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
    if not raw.strip():
        return ()
    slots = []
    for part in raw.split(","):
        val = int(part.strip(), 0)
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
        default=",".join(f"0x{s:02X}" for s in DEFAULT_RESERVED),
        help="Comma-separated slot indices that must remain zero",
    )
    args = parser.parse_args(argv)

    if len(args.expect_kernel_prefix) != 16 or not re.fullmatch(r"[0-9a-fA-F]{16}", args.expect_kernel_prefix):
        raise SystemExit(f"expected 16-hex kernel prefix, got {args.expect_kernel_prefix!r}")
    expected_prefix = bytes.fromhex(args.expect_kernel_prefix)
    reserved = parse_hex_slots(args.reserved_slots)

    base_info, _ = validate_page(args.baseline, expected_prefix, require_prefix=False)
    cand_info, raw = validate_page(args.candidate, expected_prefix, require_prefix=True)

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
