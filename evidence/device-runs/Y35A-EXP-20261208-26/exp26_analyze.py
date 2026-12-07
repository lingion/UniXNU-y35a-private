#!/usr/bin/env python3
"""Read-only decoder for the exp-26 GIC routing page."""
import argparse
import hashlib
import pathlib
import struct


PAGE_SIZE = 69632
MARKER_BASE = 0xF000
PREFIX_OFFSET = 0x10008
PREFIX = bytes.fromhex("094b1c5005395eb9")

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
    0x95: "GIC ISENABLER0",
}

EXP26 = {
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
}
SLOTS.update(EXP26)

RESERVED = [slot for slot in range(0x80, 0xA0) if slot not in SLOTS]



def slot_value(page, slot):
    offset = MARKER_BASE + 8 * slot
    return struct.unpack_from("<Q", page, offset)[0]


def validate(path, require_prefix=False):
    data = pathlib.Path(path).read_bytes()
    if len(data) != PAGE_SIZE:
        raise SystemExit("%s size %d != %d" % (path, len(data), PAGE_SIZE))
    if data[0x100:0x108] != b"Y35ACIN2" or data[0x10000:0x10008] != b"Y35AXNU2":
        raise SystemExit("%s magic mismatch" % path)
    prefix = data[PREFIX_OFFSET:PREFIX_OFFSET + len(PREFIX)]
    if require_prefix and prefix != PREFIX:
        raise SystemExit("candidate prefix %s != %s" % (prefix.hex(), PREFIX.hex()))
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
    parser.add_argument("--expect-kernel-prefix", default=PREFIX.hex())
    args = parser.parse_args()
    if args.expect_kernel_prefix and args.expect_kernel_prefix != PREFIX.hex():
        raise SystemExit("this exp-26 decoder only accepts %s" % PREFIX.hex())

    baseline = validate(args.baseline)
    candidate = validate(args.candidate, require_prefix=True)
    values = {slot: slot_value(pathlib.Path(args.candidate).read_bytes(), slot) for slot in SLOTS}
    reserved_values = {slot: slot_value(pathlib.Path(args.candidate).read_bytes(), slot) for slot in RESERVED}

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

    print("== verdict ==")
    if values[0x90] == 0:
        print("R0: no IRQ reached ArmCpu interrupt(); inspect initialization slots 0x96..0x9F")
    elif values[0x93] > 0:
        print("R1: physical PPI30 reached ArmCpu")
    elif values[0x92] > 0:
        print("R2: configured timer INTID reached ArmCpu, but PPI30 did not")
    elif values[0x94] > 0:
        print("R3: unexpected architectural IRQ reached ArmCpu; correlate 0x91 and panic")
    else:
        print("R4: IRQ dispatch entered, but no selected timer/unexpected counter hit; latest INTID in 0x91")

    if values[0x86] > 0:
        print("timer: rtclock_intr executed")
        if values[0x88] and values[0x8E] > values[0x88]:
            print("timer: latest rtclock tick occurred after exp-24 wait entry")
    else:
        print("timer: rtclock_intr never executed")
    if values[0x80] == 0x80:
        print("wait: exp-24 target wait entered")
    if values[0x81] == 0x81:
        print("wait: assert_wait_deadline returned")
    if values[0x8A] == 0xFFFFFFFFFFFFFFFF:
        print("wait result: THREAD_WAITING")
    if any(value != 0 for value in reserved_values.values()):
        print("status: RESERVED_SLOT_VIOLATION")
    if candidate["panic"] or baseline["panic"]:
        print("status: PANIC_EVIDENCE_PRESENT")


if __name__ == "__main__":
    main()
