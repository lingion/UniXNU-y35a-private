#!/usr/bin/env python3
"""Read-only decoder for the exp-27 GICv2 and live IRQ-wait diagnostic page."""
import argparse
import hashlib
import pathlib
import struct


PAGE_SIZE = 69632
MARKER_BASE = 0xF000
PREFIX_OFFSET = 0x10008
EXPECTED_PREFIX_HEX = "ac070b22c2df2616"

SLOTS = {
    0x80: "wait entry",
    0x81: "assert_wait returned",
    0x82: "sleep branch",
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
    0xA0: "exp-27 build mark",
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
}

RESERVED = [slot for slot in range(0x80, 0xC0) if slot not in SLOTS]


def slot_value(page, slot):
    offset = MARKER_BASE + 8 * slot
    return struct.unpack_from("<Q", page, offset)[0]


def validate(path, expected_prefix, require_prefix=False):
    data = pathlib.Path(path).read_bytes()
    if len(data) != PAGE_SIZE:
        raise SystemExit("%s size %d != %d" % (path, len(data), PAGE_SIZE))
    if data[0x100:0x108] != b"Y35ACIN2" or data[0x10000:0x10008] != b"Y35AXNU2":
        raise SystemExit("%s magic mismatch" % path)
    prefix = data[PREFIX_OFFSET:PREFIX_OFFSET + 8]
    if require_prefix and prefix != expected_prefix:
        raise SystemExit("candidate prefix %s != %s" % (prefix.hex(), expected_prefix.hex()))
    return {
        "path": str(path),
        "sha256": hashlib.sha256(data).hexdigest(),
        "prefix": prefix.hex(),
        "panic": b"panic(" in data or b"Kernel data abort" in data,
    }


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("baseline")
    parser.add_argument("candidate")
    parser.add_argument("--expect-kernel-prefix", default=EXPECTED_PREFIX_HEX)
    args = parser.parse_args()
    if len(args.expect_kernel_prefix) != 16:
        raise SystemExit("expected 16-hex kernel prefix, got %r" % args.expect_kernel_prefix)
    expected_prefix = bytes.fromhex(args.expect_kernel_prefix)
    if args.expect_kernel_prefix != EXPECTED_PREFIX_HEX:
        raise SystemExit("this exp-27 decoder only accepts %s" % EXPECTED_PREFIX_HEX)

    baseline = validate(args.baseline, expected_prefix)
    candidate = validate(args.candidate, expected_prefix, require_prefix=True)
    raw_candidate = pathlib.Path(args.candidate).read_bytes()
    values = {slot: slot_value(raw_candidate, slot) for slot in SLOTS}
    reserved_values = {slot: slot_value(raw_candidate, slot) for slot in RESERVED}

    print("== identity ==")
    for item in (baseline, candidate):
        print("%s size=%d sha256=%s prefix=%s panic=%s" % (
            item["path"], PAGE_SIZE, item["sha256"], item["prefix"], item["panic"]))
    print("== slots ==")
    for slot, meaning in SLOTS.items():
        print("0x%02X %-34s %d (%#x)" % (slot, meaning, values[slot], values[slot]))
    print("== reserved ==")
    for slot, value in reserved_values.items():
        print("0x%02X %d" % (slot, value))

    print("== decoded ==")
    en = values[0xA7]
    pend = values[0xB6]
    icfgr1 = values[0xAD]
    wait_daif = values[0xB3]
    cval = values[0xB4]
    pct = values[0xB5]
    hppir = values[0xB7]
    print("gicv2=%d configured_timer_intid=%d build_mark=%#x" % (values[0xA2], values[0xA1], values[0xA0]))
    print("enableGic_ISENABLER0=%#x ppi19_enabled=%d ppi20_enabled=%d" % (en, (en >> 19) & 1, (en >> 20) & 1))
    print("enableGic_ICFGR1=%#x ppi19_cfg=%#x ppi20_cfg=%#x" % (icfgr1, (icfgr1 >> 6) & 3, (icfgr1 >> 8) & 3))
    print("wait_DAIF=%#x daif_I=%d daif_F=%d" % (wait_daif, (wait_daif >> 7) & 1, (wait_daif >> 6) & 1))
    delta = (pct - cval) & ((1 << 64) - 1)
    if delta >= (1 << 63):
        delta -= (1 << 64)
    print("wait_CNTPCT_minus_CVAL=%d" % delta)
    if pend != 0xFFFFFFFFFFFFFFFF:
        print("wait_ISPENDR0=%#x ppi19_pending=%d ppi20_pending=%d" % (pend, (pend >> 19) & 1, (pend >> 20) & 1))
    else:
        print("wait_ISPENDR0=UNAVAILABLE")
    if hppir != 0xFFFFFFFFFFFFFFFF:
        print("wait_GICC_HPPIR=%#x intid=%d" % (hppir, hppir & 0x3FF))
    else:
        print("wait_GICC_HPPIR=UNAVAILABLE")

    print("== verdict ==")
    if values[0xA0] != 0x27000002:
        print("PROBE_NOT_REACHED: exp-27 build mark missing")
    elif values[0xAB] > 0 or values[0x90] > 0:
        print("DISPATCH_ENTERED: dispatch=%d interrupt=%d latest_intid=%d rtclock=%d" % (
            values[0xAB], values[0x90], values[0x91], values[0x86]))
    elif values[0xA2] == 1 and ((en >> 19) & 1) == 0:
        print("CONFIRMED_PPI19_MASKED: timer_intid=%d enable=%#x pend=%#x hppir=%#x daif=%#x" % (
            values[0xA1], en, pend, hppir, wait_daif))
    else:
        print("NO_IRQ_OTHER: enable=%#x ctlr=%#x gicc_ctlr=%#x pmr=%#x daif=%#x pend=%#x hppir=%#x" % (
            en, values[0xA8], values[0xA9], values[0xAA], wait_daif, pend, hppir))
    if any(value != 0 for value in reserved_values.values()):
        print("status: RESERVED_SLOT_VIOLATION")
    if candidate["panic"] or baseline["panic"]:
        print("status: PANIC_EVIDENCE_PRESENT")


if __name__ == "__main__":
    main()
