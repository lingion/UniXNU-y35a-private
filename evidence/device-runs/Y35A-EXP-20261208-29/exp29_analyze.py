#!/usr/bin/env python3
"""Read-only decoder for exp-29 built-in SHA-256/SHA-1 fallback & boot progression telemetry."""
import argparse
import hashlib
import pathlib
import re
import struct


PAGE_SIZE = 69632
MARKER_BASE = 0xF000
PREFIX_OFFSET = 0x10008
EXPECTED_PREFIX_HEX = "b255bce64ed01fef"

MILESTONE_SLOTS = {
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
    0x65: "bsd_init setconf entry",
    0x66: "bsd_init setconf returned",
    0x67: "bsd_init vfs_mountroot ok",
    0x68: "bsd_init vfs_mountroot err",
    0x6C: "IOFindBSDRoot entry",
    0x6D: "IOFindBSDRoot wait returned",
    0x6E: "IOFindBSDRoot md0 branch",
    0x70: "IOFindBSDRoot return",
    0x74: "waitForMatchingService entry",
    0x75: "copyExistingServices ok",
    0x76: "setNotification ok",
    0x77: "SLEEPNOTIFYTO returned",
    0x78: "waitForMatchingService unlock",
    0x79: "notifier remove entry",
    0x7A: "notifier remove wait done",
}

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
    0xA0: "exp-27/28/29 build mark",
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

RESERVED = [slot for slot in range(0x80, 0xC0) if slot not in SLOTS]


def slot_value(page, slot):
    return struct.unpack_from("<Q", page, MARKER_BASE + 8 * slot)[0]


def validate(path, expected_prefix, require_prefix=False):
    data = pathlib.Path(path).read_bytes()
    if len(data) != PAGE_SIZE:
        raise SystemExit("%s size %d != %d" % (path, len(data), PAGE_SIZE))
    if data[0xF000:0xF008] != b"Y35ATL06" or data[0x10000:0x10008] != b"Y35AXNU2":
        raise SystemExit("%s tail/xnu magic mismatch" % path)
    is_knuf = (data[0x0000:0x0004] == b"KNUF") and (b"panic(" in data[:0x4000])
    if data[0x100:0x108] != b"Y35ACIN2" and not is_knuf:
        raise SystemExit("%s 0x100 magic mismatch without valid KNUF paniclog" % path)
    header_mode = "KNUF-paniclog" if is_knuf else "Y35ACIN2-clean"
    prefix = data[PREFIX_OFFSET:PREFIX_OFFSET + 8]
    if require_prefix and prefix != expected_prefix:
        raise SystemExit("candidate prefix %s != %s" % (prefix.hex(), expected_prefix.hex()))
    return {
        "path": str(path),
        "sha256": hashlib.sha256(data).hexdigest(),
        "prefix": prefix.hex(),
        "header_mode": header_mode,
        "panic": is_knuf or (b"panic(" in data) or (b"Kernel data abort" in data),
    }


def extract_ascii_snippets(data):
    spans = []
    for region in (data[0x0074:0xF000], data[0x10010:]):
        for m in re.finditer(rb"[\x20-\x7e\r\n]{16,}", region):
            text = m.group(0).decode("ascii", errors="replace").strip()
            if text:
                spans.append(text)
    return spans[:30]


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
        raise SystemExit("this exp-29 decoder only accepts %s" % EXPECTED_PREFIX_HEX)

    baseline = validate(args.baseline, expected_prefix)
    candidate = validate(args.candidate, expected_prefix, require_prefix=True)
    raw = pathlib.Path(args.candidate).read_bytes()
    milestones = {slot: slot_value(raw, slot) for slot in MILESTONE_SLOTS}
    values = {slot: slot_value(raw, slot) for slot in SLOTS}
    reserved_values = {slot: slot_value(raw, slot) for slot in RESERVED}

    print("== identity ==")
    for item in (baseline, candidate):
        print("%s size=%d sha256=%s prefix=%s header=%s panic=%s" % (
            item["path"], PAGE_SIZE, item["sha256"], item["prefix"], item["header_mode"], item["panic"]))
    print("== milestones (0x38..0x7A) ==")
    for slot, meaning in MILESTONE_SLOTS.items():
        print("0x%02X %-36s %d (%#x)" % (slot, meaning, milestones[slot], milestones[slot]))
    print("== slots (0x80..0xBB) ==")
    for slot, meaning in SLOTS.items():
        print("0x%02X %-36s %d (%#x)" % (slot, meaning, values[slot], values[slot]))
    print("== reserved (0x83..0x85, 0x87, 0xBC..0xBF) ==")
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
    print("gicv2=%d configured_timer_intid=%d build_mark=%#x sha256_fb=%d sha1_fb=%d" % (
        values[0xA2], values[0xA1], values[0xA0], values[0xBA], values[0xBB]))
    print("enableGic_ISENABLER0=%#x ppi19_enabled=%d ppi20_enabled=%d" % (en, (en >> 19) & 1, (en >> 20) & 1))
    print("enableGic_ICFGR1=%#x ppi19_cfg=%#x" % (icfgr1, (icfgr1 >> 6) & 3))
    print("wait_DAIF=%#x daif_I=%d daif_F=%d" % (wait_daif, (wait_daif >> 7) & 1, (wait_daif >> 6) & 1))
    delta = (pct - cval) & ((1 << 64) - 1)
    if delta >= (1 << 63):
        delta -= (1 << 64)
    print("wait_CNTPCT_minus_CVAL=%d" % delta)
    if pend != 0xFFFFFFFFFFFFFFFF:
        print("wait_ISPENDR0=%#x ppi19_pending=%d" % (pend, (pend >> 19) & 1))
    if hppir != 0xFFFFFFFFFFFFFFFF:
        print("wait_GICC_HPPIR=%#x intid=%d" % (hppir, hppir & 0x3FF))

    if candidate["header_mode"] == "KNUF-paniclog":
        print("== knuf_paniclog ==")
        print(raw[0x74:0x0A50].split(b"\x00", 1)[0].decode("ascii", errors="replace").rstrip())
    snippets = extract_ascii_snippets(raw)
    if snippets:
        print("== ascii_snippets ==")
        for s in snippets:
            print("TEXT:", s)

    print("== verdict ==")
    reserved_bad = any(value != 0 for value in reserved_values.values())
    if values[0xBA] == 0:
        print("SHA256_FALLBACK_NOT_REACHED: slot 0xBA is 0")
    elif milestones[0x5E] == 0x5E or milestones[0x5F] == 0x5F:
        tag = "LAUNCHD_EXEC_REACHED"
        if candidate["panic"]:
            tag += "_LATER_PANIC"
        print("%s: sha256_fb=%d sha1_fb=%d vfs_mount=%#x bsdinit=%#x load_init=%#x load_ret=%#x rtclock=%d" % (
            tag, values[0xBA], values[0xBB], milestones[0x67], milestones[0x5C], milestones[0x5E], milestones[0x5F], values[0x86]))
    elif milestones[0x67] == 0x67 or milestones[0x66] == 0x66:
        tag = "ROOT_OR_SETCONF_PROGRESS"
        if candidate["panic"]:
            tag += "_LATER_PANIC"
        print("%s: sha256_fb=%d sha1_fb=%d setconf_ret=%#x vfs_mount=%#x vfs_err=%#x rtclock=%d" % (
            tag, values[0xBA], values[0xBB], milestones[0x66], milestones[0x67], milestones[0x68], values[0x86]))
    elif candidate["panic"]:
        print("LATER_PANIC_AFTER_SHA256_FALLBACK: sha256_fb=%d sha1_fb=%d rtclock=%d interrupt=%d" % (
            values[0xBA], values[0xBB], values[0x86], values[0x90]))
    else:
        print("POST_SHA256_STILL_BLOCKED_NO_PANIC: sha256_fb=%d sha1_fb=%d rtclock=%d wait_exit=%#x" % (
            values[0xBA], values[0xBB], values[0x86], values[0x82]))
    if reserved_bad:
        print("status: RESERVED_SLOT_VIOLATION")
    if candidate["panic"]:
        print("status: PANIC_EVIDENCE_PRESENT")


if __name__ == "__main__":
    main()
