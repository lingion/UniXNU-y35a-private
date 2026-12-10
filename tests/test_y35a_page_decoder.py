"""Offline contract tests for the unified Y35A page decoder.

Locks the exp-30 decoder contract (docs/board/exp30-reference-and-design.md
§3.1): stale-prefix rejection, reserved-slot violation exit 2, full non-zero
slot dump, accurate 0x6F/0x70 labels, the seven exp-30 instrumentation slots
0x61/0x62/0x63/0x64/0x69/0x6A/0x6B, INCONCLUSIVE classification when those
slots are absent, and the 19.2 MHz timer-storm boundary at 5000 Hz.

Pure offline: synthetic pages via struct.pack plus the committed exp-29
capture pages as real-data controls. No device or build operations.
"""
import io
import re
import struct
import sys
import tempfile
import unittest
from contextlib import redirect_stdout
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts/y35a"))
import decode_y35a_page as dec

EXP29 = ROOT / "evidence/device-runs/Y35A-EXP-20261208-29/captures"
PREFIX_HEX = "b255bce64ed01fef"
PREFIX = bytes.fromhex(PREFIX_HEX)
ASM_SLOTS = (0x61, 0x62, 0x63, 0x64, 0x69, 0x6A, 0x6B)
TICKS_PER_SEC = 19_200_000


def make_page(prefix=PREFIX, slots=None, knuf=False):
    page = bytearray(dec.PAGE_SIZE)
    if knuf:
        page[0x0000:0x0004] = b"KNUF"
        page[0x0074:0x0090] = b"panic(\"fixture\")"
    else:
        page[0x0100:0x0108] = b"Y35ACIN2"
    page[0xF000:0xF008] = b"Y35ATL06"
    page[0x10000:0x10008] = b"Y35AXNU2"
    page[0x10008:0x10010] = prefix
    for slot, value in (slots or {}).items():
        struct.pack_into("<Q", page, dec.MARKER_BASE + 8 * slot, value)
    return bytes(page)


class DecoderTestBase(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory(prefix="y35a-decoder-test-")
        self.addCleanup(self.tmp.cleanup)
        self.root = Path(self.tmp.name)

    def write_page(self, name, **kw):
        path = self.root / name
        path.write_bytes(make_page(**kw))
        return path

    def run_decoder(self, baseline, candidate, prefix=PREFIX_HEX, extra=()):
        argv = [str(baseline), str(candidate),
                "--expect-kernel-prefix", prefix, *extra]
        out = io.StringIO()
        with redirect_stdout(out):
            try:
                rc = dec.main(argv)
            except SystemExit as exc:
                # argparse / validation failures surface as SystemExit
                if isinstance(exc.code, int):
                    return exc.code, out.getvalue()
                raise AssertionError(f"decoder rejected page: {exc}") from exc
        return rc, out.getvalue()


class Exp30InstrumentationLabels(DecoderTestBase):
    def test_all_seven_asm_slots_have_labels(self):
        missing = [hex(s) for s in ASM_SLOTS if s not in dec.SLOT_LABELS]
        self.assertEqual(missing, [], f"exp-30 instrumentation slots unlabeled: {missing}")

    def test_labels_match_design_semantics(self):
        expected = {
            0x61: "counter", 0x62: "EOI", 0x63: "SGI", 0x64: "enableCPUTimeBase",
            0x69: "second 2", 0x6A: "second 3", 0x6B: "deadline_to_decrementer",
        }
        for slot, needle in expected.items():
            self.assertIn(needle, dec.SLOT_LABELS.get(slot, ""),
                          f"slot {slot:#x} label must mention {needle!r}")

    def test_asm_slots_absent_reports_inconclusive_exit3(self):
        base = self.write_page("base.bin", slots={0x86: 10})
        cand = self.write_page("cand.bin", slots={0x86: 10})
        rc, out = self.run_decoder(base, cand)
        self.assertEqual(rc, 3)
        self.assertIn("INCONCLUSIVE", out)

    def test_asm_slots_present_but_all_zero_still_inconclusive(self):
        base = self.write_page("base.bin")
        cand = self.write_page("cand.bin", slots={s: 0 for s in ASM_SLOTS})
        rc, out = self.run_decoder(base, cand)
        self.assertEqual(rc, 3)
        self.assertIn("INCONCLUSIVE", out)

    def test_asm_slots_nonzero_clears_inconclusive(self):
        base = self.write_page("base.bin")
        cand = self.write_page("cand.bin", slots={s: 1 for s in ASM_SLOTS})
        rc, out = self.run_decoder(base, cand)
        self.assertEqual(rc, 0)
        self.assertNotIn("INCONCLUSIVE", out)

    def test_gicv2_zero_conditional_slots_are_path_not_reached(self):
        # exp-30/exp-31 adjudication (2026-12-10): on GICv2 (gGicV2=1) every
        # counter()/waitClear callsite is GICv3-only and signalCPU needs
        # armcpu-self-ipi=1, so 0x61/0x63 stay zero with instrumentation live.
        base = self.write_page("base.bin")
        cand = self.write_page("cand.bin", slots={
            **{s: 1 for s in ASM_SLOTS}, 0x61: 0, 0x63: 0, 0xA2: 1})
        rc, out = self.run_decoder(base, cand)
        self.assertEqual(rc, 0)
        self.assertNotIn("INCONCLUSIVE", out)
        self.assertIn("0x61", out)
        self.assertIn("path not reached", out)

    def test_gicv3_zero_conditional_slots_stay_inconclusive(self):
        base = self.write_page("base.bin")
        cand = self.write_page("cand.bin", slots={
            **{s: 1 for s in ASM_SLOTS}, 0x61: 0, 0x63: 0, 0xA2: 0})
        rc, out = self.run_decoder(base, cand)
        self.assertEqual(rc, 3)
        self.assertIn("INCONCLUSIVE", out)

    def test_missing_unconditional_slot_stays_inconclusive_even_on_gicv2(self):
        base = self.write_page("base.bin")
        cand = self.write_page("cand.bin", slots={
            **{s: 1 for s in ASM_SLOTS}, 0x61: 0, 0x63: 0, 0x62: 0, 0xA2: 1})
        rc, out = self.run_decoder(base, cand)
        self.assertEqual(rc, 3)
        self.assertIn("0x62", out)
        self.assertIn("INCONCLUSIVE", out)


class PrefixAndReserved(DecoderTestBase):
    def test_stale_candidate_prefix_is_rejected(self):
        base = self.write_page("base.bin")
        cand = self.write_page("cand.bin", prefix=b"\xaa" * 8)
        with self.assertRaises(AssertionError) as ctx:
            self.run_decoder(base, cand)
        self.assertIn("prefix", str(ctx.exception))

    def test_bad_prefix_argument_length_is_rejected(self):
        base = self.write_page("base.bin")
        cand = self.write_page("cand.bin")
        with self.assertRaises(AssertionError):
            self.run_decoder(base, cand, prefix="b255bce6")

    def test_reserved_slot_nonzero_exits_2(self):
        base = self.write_page("base.bin")
        cand = self.write_page("cand.bin",
                               slots={**{s: 1 for s in ASM_SLOTS}, 0x83: 0xDEAD})
        rc, out = self.run_decoder(base, cand)
        self.assertEqual(rc, 2)
        self.assertIn("RESERVED_SLOT_VIOLATION", out)

    def test_custom_reserved_list_is_honored(self):
        base = self.write_page("base.bin")
        cand = self.write_page("cand.bin",
                               slots={**{s: 1 for s in ASM_SLOTS}, 0x50: 7})
        rc, out = self.run_decoder(base, cand, extra=("--reserved-slots", "0x50"))
        self.assertEqual(rc, 2)
        self.assertIn("0x50", out)


class SlotDumpAndLabels(DecoderTestBase):
    def test_every_nonzero_slot_is_dumped_even_unlabeled(self):
        base = self.write_page("base.bin")
        cand = self.write_page("cand.bin", slots={
            **{s: 1 for s in ASM_SLOTS},
            0x02: 42, 0x66: 0x66, 0x6F: 0x6F, 0x70: 5,
        })
        rc, out = self.run_decoder(base, cand)
        self.assertEqual(rc, 0)
        self.assertRegex(out, r"0x02 .*<unlabeled>.* 42 ")
        self.assertRegex(out, r"0x66 .*bsd_init setconf returned")
        self.assertRegex(out, r"0x6F .*md0 resolved")
        self.assertRegex(out, r"0x70 .*non-md0 UUID wait loop")

    def test_zero_slots_are_not_dumped(self):
        base = self.write_page("base.bin")
        cand = self.write_page("cand.bin", slots={s: 1 for s in ASM_SLOTS})
        rc, out = self.run_decoder(base, cand)
        self.assertEqual(rc, 0)
        dump = out.split("== reserved check ==")[0]
        self.assertNotRegex(dump, r"0x66 ")


class TimerStormBoundary(DecoderTestBase):
    def page_with_rate(self, count):
        return {**{s: 1 for s in ASM_SLOTS},
                0x86: count, 0x88: TICKS_PER_SEC, 0x8E: 2 * TICKS_PER_SEC}

    def test_5000_hz_is_not_a_storm(self):
        base = self.write_page("base.bin")
        cand = self.write_page("cand.bin", slots=self.page_with_rate(5000))
        rc, out = self.run_decoder(base, cand)
        self.assertEqual(rc, 0)
        self.assertIn("irq_storm=False", out)

    def test_5001_hz_is_a_storm(self):
        base = self.write_page("base.bin")
        cand = self.write_page("cand.bin", slots=self.page_with_rate(5001))
        rc, out = self.run_decoder(base, cand)
        self.assertEqual(rc, 0)
        self.assertIn("irq_storm=True", out)

    def test_zero_elapsed_window_reports_no_storm(self):
        base = self.write_page("base.bin")
        cand = self.write_page("cand.bin", slots={
            **{s: 1 for s in ASM_SLOTS},
            0x86: 99, 0x88: TICKS_PER_SEC, 0x8E: TICKS_PER_SEC})
        rc, out = self.run_decoder(base, cand)
        self.assertEqual(rc, 0)
        self.assertIn("irq_storm=False", out)


@unittest.skipUnless((EXP29 / "candidate-page.bin").exists(),
                     "exp-29 committed capture pages unavailable")
class Exp29RealPageControls(DecoderTestBase):
    """Real-data controls: exp-29 pages predate the exp-30 instrumentation,
    so the unified decoder must classify them INCONCLUSIVE-for-exp30 while
    still reproducing the adjudicated storm facts (50,014 intr / ~50 kHz)."""

    def test_exp29_pages_are_valid_and_storm_is_reproduced(self):
        base = EXP29 / "baseline-page.bin"
        cand = EXP29 / "candidate-page.bin"
        rc, out = self.run_decoder(base, cand)
        self.assertEqual(rc, 3, "exp-29 page lacks exp-30 slots, must be INCONCLUSIVE")
        self.assertIn("INCONCLUSIVE", out)
        self.assertIn("irq_storm=True", out)
        self.assertIn("rtclock_intr=50014", out)
        self.assertRegex(out, r"setconf_ret=0x66")
        self.assertRegex(out, r"vfs_err=0xef000013")
        self.assertRegex(out, r"md0_resolved=0x6f")

    def test_exp29_candidate_prefix_matches_adjudicated_kernel(self):
        data = (EXP29 / "candidate-page.bin").read_bytes()
        self.assertEqual(data[0x10008:0x10010].hex(), PREFIX_HEX)


if __name__ == "__main__":
    unittest.main()