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
# G4 draft RED/GREEN anchor support: EXP40_DECODER_DIR injects the decoder
# copy directory ahead of the repo path; landing default is the repo path.
import os as _os
sys.path.insert(0, str(ROOT / "scripts/y35a"))
if _os.environ.get("EXP40_DECODER_DIR"):
    sys.path.insert(0, _os.environ["EXP40_DECODER_DIR"])
import decode_y35a_page as dec

EXP29 = ROOT / "evidence/device-runs/Y35A-EXP-20261208-29/captures"

# exp40 G4 append (same landing batch as the decoder change): the closed
# key set grows to exactly four keys -- the three frozen keys plus the
# exp40 key resolved through EXP40_KERNEL_PREFIX (draft period: documented
# sentinel 0000000000000040; G3 backfill replaces the constant and this
# resolution retires). Old three keys' slot/reserved semantics unchanged.
EXP40_DRAFT_SENTINEL = "0000000000000040"


def _exp40_key():
    # Resolve without asserting first: on the pre-G4 decoder the key-set
    # assertion below must fire with the exp40-key-missing symptom (the
    # export requirement is asserted right after the set comparison).
    prefix = getattr(dec, "EXP40_KERNEL_PREFIX", None)
    if prefix is None or prefix == "PENDING-CI":
        return EXP40_DRAFT_SENTINEL
    return prefix


EXP40_SLOTS = (0x25, 0x26, 0x4D, 0x4E, 0x4F, 0x83, 0x84, 0x85,
               0x87, 0xBC, 0xBD, 0xBE, 0xBF, 0xC1, 0xC3, 0xC4,
               0xC5, 0xC6, 0xC7, 0xC8, 0xCA, 0xCB, 0xCC, 0xCD)
PREFIX_HEX = "b255bce64ed01fef"
PREFIX = bytes.fromhex(PREFIX_HEX)
ASM_SLOTS = (0x61, 0x62, 0x63, 0x64, 0x69, 0x6A, 0x6B)
TICKS_PER_SEC = 19_200_000


def make_page(prefix=PREFIX, slots=None, knuf=False):
    page = bytearray(dec.PAGE_SIZE)
    if knuf:
        page[0x0000:0x0004] = b"KNUF"
        # slice assignment must keep the length: a short bytes value would
        # shrink the page below PAGE_SIZE (latent fixture bug, no test
        # used knuf=True before the N1 boundary cases)
        page[0x0074:0x0090] = b"panic(\"fixture\")".ljust(0x1C, b"\x00")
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

    # N1 (storage audit, rev6.11): KNUF paniclog acceptance is historical
    # compatibility (4762bf168) and stays; these lock the boundary --
    # KNUF alone must never substitute for the 0x100 magic, the panic
    # text in the first 0x4000 bytes is a required co-condition.
    def test_knuf_without_panic_text_is_rejected(self):
        base = self.write_page("base.bin")
        page = bytearray(make_page(knuf=True))
        page[0x0074:0x0090] = b"\x00" * 0x1C
        cand = self.root / "cand-knuf-nopanic.bin"
        cand.write_bytes(bytes(page))
        with self.assertRaises(AssertionError) as ctx:
            self.run_decoder(base, cand)
        self.assertIn("0x100 magic", str(ctx.exception))

    def test_knuf_paniclog_page_is_accepted_and_flagged(self):
        base = self.write_page("base.bin")
        cand = self.write_page("cand.bin", knuf=True,
                               slots={s: 1 for s in ASM_SLOTS})
        rc, out = self.run_decoder(base, cand)
        self.assertEqual(rc, 0)
        self.assertIn("KNUF-paniclog", out)
        self.assertIn("panic=True", out)

    def test_string_pair_forges_clean_page_is_known_exemption(self):
        # N1 follow-up (helper recheck): KNUF magic plus any "panic("
        # string in the first 0x4000 bytes forges acceptance of a page
        # with a broken 0x100 magic. This is the historical paniclog
        # compatibility path (4762bf168), kept by design; the forged
        # page is always visibly flagged KNUF-paniclog + panic=True,
        # never silently clean. Pinned as an audited fact so any future
        # header-structure tightening is a deliberate design change.
        base = self.write_page("base.bin")
        page = bytearray(make_page(knuf=True, slots={s: 1 for s in ASM_SLOTS}))
        page[0x0100:0x0108] = b"\x00" * 8  # break the clean-page magic
        cand = self.root / "cand-forged.bin"
        cand.write_bytes(bytes(page))
        rc, out = self.run_decoder(base, cand)
        self.assertEqual(rc, 0)
        self.assertIn("KNUF-paniclog", out)
        self.assertIn("panic=True", out)
        self.assertNotIn("Y35ACIN2-clean", out.split("== all non-zero")[0]
                         .split(str(cand))[1])

    def test_malformed_reserved_slots_fail_closed_not_traceback(self):
        # N4 follow-up (helper recheck): stray commas used to raise an
        # uncaught ValueError traceback instead of a clean refusal.
        for raw in (",", "0xC0,", "0x50,,0x60"):
            with self.assertRaises(SystemExit) as ctx:
                dec.parse_hex_slots(raw)
            self.assertIn("slot", str(ctx.exception))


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


class Exp30bContractExports(DecoderTestBase):
    """design §5.1 / Rulings 16: the decoder exports the 30b contract as
    closed constants; the gate and the probe generator read the same table."""

    EXP30B_SLOTS = (0x25, 0x26, 0x4D, 0x4E, 0x4F, 0x83, 0x84, 0x85,
                    0x87, 0xBC, 0xBD, 0xBE, 0xBF, 0xC1, 0xC3, 0xC4)

    def test_exports_sixteen_slot_contract(self):
        slots = getattr(dec, "EXP30B_INSTRUMENTATION_SLOTS", None)
        self.assertIsNotNone(slots, "decoder must export EXP30B_INSTRUMENTATION_SLOTS")
        self.assertEqual(set(slots), set(self.EXP30B_SLOTS))
        self.assertEqual(len(slots), 16)

    def test_page_contracts_hold_exactly_seven_keys(self):
        # G4 closed-key upgrade (exp40) + exp41 append + exp42 append
        # + exp43 append: exactly seven keys (three frozen + exp40 +
        # exp41 + exp42 + exp43). Never a subset assertion; arbitrary
        # extra keys must still fail. Prior keys keep their
        # slot/reserved semantics byte-for-byte.
        contracts = getattr(dec, "PAGE_CONTRACTS", None)
        self.assertIsNotNone(contracts, "decoder must export PAGE_CONTRACTS")
        prefix = getattr(dec, "EXP30B_KERNEL_PREFIX", None)
        self.assertIsNotNone(prefix, "decoder must export EXP30B_KERNEL_PREFIX")
        self.assertRegex(prefix, r"^[0-9a-f]{16}$")
        exp40_key = _exp40_key()
        exp41_key = getattr(dec, "EXP41_KERNEL_PREFIX", None)
        self.assertIsNotNone(exp41_key, "decoder must export EXP41_KERNEL_PREFIX")
        self.assertRegex(exp41_key, r"^[0-9a-f]{16}$")
        exp42_key = getattr(dec, "EXP42_KERNEL_PREFIX", None)
        self.assertIsNotNone(exp42_key, "decoder must export EXP42_KERNEL_PREFIX")
        self.assertRegex(exp42_key, r"^[0-9a-f]{16}$")
        exp43_key = getattr(dec, "EXP43_KERNEL_PREFIX", None)
        self.assertIsNotNone(exp43_key, "decoder must export EXP43_KERNEL_PREFIX")
        self.assertRegex(exp43_key, r"^[0-9a-f]{16}$")
        exp_keys = set(contracts) - set(dec.M7_KERNEL_PREFIXES) - set(dec.M7_CPU1_RO_PROBE_PREFIXES)
        self.assertEqual(exp_keys,
                         {"eb1c6a3fe29ec73c", "787732273eaf8d99", prefix,
                          exp40_key, exp41_key, exp42_key, exp43_key})
        self.assertEqual(set(contracts), exp_keys | set(dec.M7_KERNEL_PREFIXES) | set(dec.M7_CPU1_RO_PROBE_PREFIXES),
                         "the table is exactly the seven exp keys plus the "
                         "measured M7 generation keys, nothing else")
        self.assertIsNotNone(getattr(dec, "EXP40_KERNEL_PREFIX", None),
                             "decoder must export EXP40_KERNEL_PREFIX (G4)")
        for old in ("eb1c6a3fe29ec73c", "787732273eaf8d99"):
            self.assertEqual(tuple(contracts[old][0]), dec.EXP30_INSTRUMENTATION_SLOTS)
            self.assertEqual(tuple(contracts[old][1]), dec.DEFAULT_RESERVED)
        slots, reserved = contracts[prefix]
        self.assertEqual(set(slots), set(self.EXP30B_SLOTS))
        self.assertEqual(tuple(reserved), (0xC0,))
        slots40, reserved40 = contracts[exp40_key]
        self.assertEqual(set(slots40), set(EXP40_SLOTS))
        self.assertEqual(tuple(reserved40), (0xC0,))
        slots41, reserved41 = contracts[exp41_key]
        self.assertEqual(set(slots41), set(dec.EXP41_INSTRUMENTATION_SLOTS))
        self.assertEqual(tuple(reserved41), (0xC0,))
        slots42, reserved42 = contracts[exp42_key]
        self.assertEqual(tuple(slots42), tuple(dec.EXP41_INSTRUMENTATION_SLOTS))
        self.assertEqual(tuple(reserved42), (0xC0,))
        slots43, reserved43 = contracts[exp43_key]
        self.assertEqual(tuple(slots43), tuple(dec.EXP43_INSTRUMENTATION_SLOTS))
        self.assertEqual(tuple(reserved43), (0xC0,))
        self.assertNotEqual(exp43_key, exp42_key,
                            "exp43 prefix must never reuse the exp42 value")
        self.assertNotEqual(exp43_key, exp41_key,
                            "exp43 prefix must never reuse the exp41 value")
        self.assertNotEqual(exp40_key, prefix,
                            "exp40 prefix must never reuse the 30B value")
        self.assertNotEqual(exp41_key, prefix,
                            "exp41 prefix must never reuse the 30B value")
        self.assertNotEqual(exp41_key, exp40_key,
                            "exp41 prefix must never reuse the exp40 value")
        self.assertNotEqual(exp42_key, exp41_key,
                            "exp42 prefix must never reuse the exp41 value")
        self.assertNotEqual(exp42_key, exp40_key,
                            "exp42 prefix must never reuse the exp40 value")
        self.assertNotEqual(exp42_key, prefix,
                            "exp42 prefix must never reuse the 30B value")

    def test_backfilled_prefix_is_the_ci_verified_value(self):
        # rev6.11: the placeholder period is over. The constant is pinned
        # to the CI-verified kernel prefix (native run 48529967159, head
        # 29b5737, kernel-artifact.json kernel_sha256 9d63edf8680cdc46...
        # shasum-verified against the unstripped bytes). Nothing here may
        # drift from that closure without a new CI run.
        self.assertEqual(dec.EXP30B_KERNEL_PREFIX, "9d63edf8680cdc46")

    def test_all_sixteen_slots_have_labels(self):
        missing = [hex(s) for s in self.EXP30B_SLOTS if s not in dec.SLOT_LABELS]
        self.assertEqual(missing, [], f"exp-30b slots unlabeled: {missing}")

    def test_branch_tokens_frozen_from_run_plan_rulings_16(self):
        expected = {"C1", "C1-M", "C2", "C2-NA", "C3", "C4",
                    "C5-DISAPPEARED", "C5-DURATION-SHORTENED",
                    "C6-LONG-SLEEP", "C6-NOT-LONG-SLEEP", "C6-MIDBAND",
                    "INCONCLUSIVE-SAMPLE", "INCONCLUSIVE-ATTRIBUTION",
                    "INCONCLUSIVE-SHORT-BOOT", "INCONCLUSIVE-UNLISTED",
                    "RESERVED_SLOT_VIOLATION"}
        tokens = getattr(dec, "EXP30B_BRANCH_TOKENS", None)
        self.assertIsNotNone(tokens, "decoder must export EXP30B_BRANCH_TOKENS")
        self.assertEqual(set(tokens), expected)


# --- exp-30b generation fixture (values mirror the read-only reference
# matrix /tmp/exp30b-helper/probe-pages/, rev6.6 payload discipline:
# 0xC3/0xC4 store baseline+1, rate_window=(0x69-(0xC4-1))/1s) -------------
EXP30B_PREFIX = "9d63edf8680cdc46"  # CI backfill: native run 48529967159


def exp30b_slots(over=None):
    slots = {
        0x25: 2,                      # CTL+1, true CTL=1 (enable=1)
        0x26: 321_144_419_963,        # last real reprogram deadline
        0x4D: 1, 0x4E: 1, 0x4F: 1,
        0x62: 50016,
        0x66: 0x66, 0x67: 0, 0x68: 0xEF000013, 0x5E: 0,
        0x6E: 0x6E, 0x6F: 0x6F, 0xBA: 1,
        0x69: 50000, 0x6A: 50006, 0x6B: 72_618_586,
        0x83: 50, 0x84: 900, 0x85: 50,
        0x86: 50016, 0x87: 50001,     # P=50000
        0x88: 321_125_219_981, 0x8E: 321_144_439_214,
        0xA2: 1,
        0xBC: 50001, 0xBD: 1,         # RQ=50000, RQn=0 (armed, never expired)
        0xBE: 321_217_015_214,        # abstime gap 72,576,000 (far)
        0xBF: 321_217_015_000, 0xC1: 321_144_439_000,  # CNTPCT gap far
        0xC3: 17, 0xC4: 17,           # baselines 16; rate_window=49984
    }
    slots.update(over or {})
    return slots


class Exp30bPageContract(DecoderTestBase):
    """design §5 items 1-11 + §6 criteria, frozen evaluation order
    C1 -> C1-M -> C2 (incl. C2-NA) -> C3 -> C4 -> C5 (rev6.6 Rulings 16).
    Pages are decoded against the placeholder 30b prefix; real-page
    regression stays on the old-generation contracts."""

    def run30b(self, slots=None, baseline_slots=None, extra=()):
        base = self.write_page("base30b.bin", slots=baseline_slots or {})
        cand = self.write_page("cand30b.bin",
                               prefix=bytes.fromhex(EXP30B_PREFIX),
                               slots=exp30b_slots(slots))
        return self.run_decoder(base, cand, prefix=EXP30B_PREFIX, extra=extra)

    # ---- §5.1 page-generation scoped reserved sets ----------------------
    def test_30b_page_0x83_pollution_is_legal_nmin(self):
        rc, out = self.run30b({0x83: 0xDEAD})
        self.assertEqual(rc, 0)
        self.assertNotIn("RESERVED_SLOT_VIOLATION", out)

    def test_30b_page_canary_c0_pollution_exits_2(self):
        rc, out = self.run30b({0xC0: 0xDEAD})
        self.assertEqual(rc, 2)
        self.assertIn("RESERVED_SLOT_VIOLATION", out)

    def test_old_page_0x83_pollution_still_exits_2_under_30b_decoder(self):
        base = self.write_page("base.bin", slots={s: 1 for s in ASM_SLOTS})
        cand = self.write_page("cand.bin", prefix=bytes.fromhex("eb1c6a3fe29ec73c"),
                               slots={**{s: 1 for s in ASM_SLOTS}, 0x83: 0xDEAD})
        rc, out = self.run_decoder(base, cand, prefix="eb1c6a3fe29ec73c")
        self.assertEqual(rc, 2)
        self.assertIn("RESERVED_SLOT_VIOLATION", out)

    def test_exp31_prefix_maps_to_old_seven_slot_contract(self):
        base = self.write_page("base.bin", slots={s: 1 for s in ASM_SLOTS})
        cand = self.write_page("cand.bin", prefix=bytes.fromhex("787732273eaf8d99"),
                               slots={s: 1 for s in ASM_SLOTS})
        rc, out = self.run_decoder(base, cand, prefix="787732273eaf8d99")
        self.assertEqual(rc, 0)
        self.assertNotIn("INCONCLUSIVE", out)

    def test_explicit_reserved_slots_override_page_generation(self):
        rc, out = self.run30b({0x50: 7}, extra=("--reserved-slots", "0x50"))
        self.assertEqual(rc, 2)
        self.assertIn("0x50", out)

    def test_empty_reserved_slots_flag_is_refused_not_gate_disable(self):
        # N4 (storage audit MAJOR, rev6.11): the rev6.10 semantics locked
        # an explicit empty list as an intentional override; adjudication
        # upgrade -- Device operations must never be able to wash the
        # 0xC0 canary gate by passing "". Omission is the only default
        # entry; explicit empty/whitespace lists fail closed.
        for raw in ("", "   "):
            with self.assertRaises(AssertionError) as ctx:
                self.run30b({0xC0: 9}, extra=("--reserved-slots", raw))
            self.assertIn("empty --reserved-slots", str(ctx.exception))
        # omission keeps the generation default: canary still rc2
        rc, out = self.run30b({0xC0: 9})
        self.assertEqual(rc, 2)
        self.assertIn("RESERVED_SLOT_VIOLATION", out)

    def test_unmapped_prefix_with_complete_old_slots_is_rejected(self):
        # rev6.3 frozen clause: prefixes outside the contract table are
        # refused even when the page prefix matches --expect-kernel-prefix.
        # (exp-29's own prefix stays on the legacy regression path; a
        # truly unknown prefix must be refused.)
        unknown = "ffffffffffffffff"
        base = self.write_page("base.bin")
        cand = self.write_page("cand.bin", prefix=bytes.fromhex(unknown),
                               slots={s: 1 for s in ASM_SLOTS})
        rc, out = self.run_decoder(base, cand, prefix=unknown)
        self.assertEqual(rc, 1)
        self.assertIn("INCONCLUSIVE", out)

    def test_unmapped_prefix_with_missing_slots_is_refused_rc1(self):
        # rev6.10 (audit P1): §5.8 "prefixes outside the table are refused"
        # must not be conditioned on old-slot completeness -- an unknown
        # prefix with missing slots (or the GICv2 exemption shape) used to
        # slip into the legacy path and return rc3/rc0. Only the exp-29
        # legacy regression whitelist keeps its rc3 semantics.
        unknown = "ffffffffffffffff"
        base = self.write_page("base.bin")
        cand = self.write_page("cand.bin", prefix=bytes.fromhex(unknown),
                               slots={s: 1 for s in ASM_SLOTS if s != 0x62})
        rc, out = self.run_decoder(base, cand, prefix=unknown)
        self.assertEqual(rc, 1)
        self.assertIn("refusing to adjudicate", out)

    def test_unmapped_prefix_gicv2_exempt_shape_is_refused_rc1(self):
        unknown = "ffffffffffffffff"
        base = self.write_page("base.bin")
        cand = self.write_page("cand.bin", prefix=bytes.fromhex(unknown),
                               slots={**{s: 1 for s in ASM_SLOTS
                                         if s not in (0x61, 0x63)},
                                      0xA2: 1})
        rc, out = self.run_decoder(base, cand, prefix=unknown)
        self.assertEqual(rc, 1)
        self.assertNotIn("branch:", out)

    # ---- §5.8 generation discrimination pinned to the prefix ------------
    def test_30b_prefix_with_all_new_slots_zero_is_rc3(self):
        zeroed = {s: 0 for s in Exp30bContractExports.EXP30B_SLOTS}
        rc, out = self.run30b(zeroed)
        self.assertEqual(rc, 3)
        self.assertNotEqual(rc, 0)

    # ---- §5.2 completeness / self-consistency ---------------------------
    def test_0x87_zero_readback_is_missing(self):
        rc, out = self.run30b({0x87: 0})
        self.assertEqual(rc, 3)
        self.assertIn("0x87", out)

    def test_w_zero_with_nonzero_window_is_missing(self):
        rc, out = self.run30b({0x4D: 0})
        self.assertEqual(rc, 3)
        self.assertIn("0x4D", out)

    def test_buckets_all_zero_with_6b_nonzero_is_instrument_failure(self):
        rc, out = self.run30b({0x83: 0, 0x84: 0, 0x85: 0})
        self.assertEqual(rc, 3)

    def test_bc_zero_missing_vs_bc_one_armed_never_expired_legal(self):
        rc, _ = self.run30b({0xBC: 0})
        self.assertEqual(rc, 3)
        rc, _ = self.run30b({0xBC: 1})
        self.assertEqual(rc, 0)

    def test_25_zero_missing_vs_25_one_true_ctl_zero_legal(self):
        rc, _ = self.run30b({0x25: 0})
        self.assertEqual(rc, 3)
        rc, out = self.run30b({0x25: 1})
        self.assertEqual(rc, 0)
        self.assertIn("C6-NOT-LONG-SLEEP", out)

    def test_c3_zero_with_nonzero_window_is_missing(self):
        rc, out = self.run30b({0xC3: 0})
        self.assertEqual(rc, 3)
        self.assertIn("0xC3", out)

    def test_c4_zero_with_nonzero_69_is_missing(self):
        rc, out = self.run30b({0xC4: 0})
        self.assertEqual(rc, 3)
        self.assertIn("0xC4", out)

    def test_69_below_c4_minus_one_is_self_consistency_failure(self):
        rc, out = self.run30b({0x69: 100, 0x6A: 150, 0xC3: 201, 0xC4: 201})
        self.assertEqual(rc, 3)
        self.assertIn("INCONCLUSIVE", out)

    def test_69_above_86_is_self_consistency_failure_rev69(self):
        rc, out = self.run30b({0x69: 6000, 0x6A: 6000, 0x86: 5000,
                               0xC3: 17, 0xC4: 16})
        self.assertEqual(rc, 3)
        self.assertIn("INCONCLUSIVE", out)

    def test_window_number_above_w_is_self_consistency_failure(self):
        rc, out = self.run30b({0x4E: 2, 0x4F: 2})
        self.assertEqual(rc, 3)
        self.assertIn("INCONCLUSIVE", out)

    def test_window_number_equal_w_is_current_window_legal(self):
        rc, out = self.run30b({0x4D: 2, 0x4E: 2, 0x4F: 2})
        self.assertEqual(rc, 0)
        self.assertIn("C1", out)

    def test_88_zero_with_w_nonzero_is_explicit_capture_transient_rc3(self):
        # rev6.9 registration 2: capture landed inside the invalidate
        # window (or the guard was cleared); never silently reuse a stale
        # full-boot denominator.
        rc, out = self.run30b({0x88: 0})
        self.assertEqual(rc, 3)
        self.assertIn("捕获落失效期或守卫中断,证据缺失", out)

    # --- rev6.16 accumulate-not-return (storage-audit 17415 three-state
    #     observation, adjudicated 2026-12-11 18:51): the W>=1/start==0
    #     branch returned immediately, swallowing every independent §5.2
    #     completeness failure (e.g. 0x87=0) into the capture-transient
    #     reason alone -- same class as the rev6.10 SHORT-BOOT and rev6.11
    #     N6 early-return fixes. Both anchors below. ---
    def test_88_zero_plus_87_zero_reports_both_diagnostics_rc3(self):
        # stacked zeros: the capture-transient reason AND the independent
        # P-mirror miss must both surface; rc stays 3 via the fails gate
        rc, out = self.run30b({0x87: 0, 0x88: 0})
        self.assertEqual(rc, 3)
        self.assertIn("捕获落失效期或守卫中断,证据缺失", out)
        self.assertIn("0x87=0:P 镜像缺失", out)

    def test_87_zero_alone_keeps_p_mirror_miss_without_transient(self):
        # green twin: single-zero state unchanged by the accumulate fix
        rc, out = self.run30b({0x87: 0})
        self.assertEqual(rc, 3)
        self.assertIn("0x87=0:P 镜像缺失", out)
        self.assertNotIn("捕获落失效期", out)

    def test_26_zero_is_missing(self):
        rc, out = self.run30b({0x26: 0})
        self.assertEqual(rc, 3)
        self.assertIn("0x26", out)

    # ---- §5.4/§5.5 bias and clock-domain outputs ------------------------
    def test_bias_decode_outputs_true_values(self):
        rc, out = self.run30b()
        self.assertEqual(rc, 0)
        self.assertIn("P=50000", out)
        self.assertIn("RQ=50000", out)
        self.assertIn("RQn=0", out)
        self.assertIn("CTL=1", out)
        self.assertIn("末窗基值=16", out)
        self.assertIn("首快照基值=16", out)

    def test_rate_window_uses_same_instant_baseline(self):
        rc, out = self.run30b()
        self.assertEqual(rc, 0)
        self.assertIn("rate_window=49984", out)
        self.assertIn("rate_storm=50000", out)

    def test_zero_baseline_positive_page_rate_window_5001_hits_c4(self):
        # rev6.5: first protected wait before the first rtclock tick;
        # 0xC3/0xC4 read back 1 (true baseline 0), legal, not missing.
        rc, out = self.run30b({0x69: 5001, 0x6A: 5006, 0xC3: 1, 0xC4: 1,
                               0x87: 5001, 0xBC: 1, 0xBD: 1,
                               0x83: 1000, 0x84: 3000, 0x85: 1000})
        self.assertEqual(rc, 0)
        self.assertIn("rate_window=5001", out)
        self.assertIn("C4", out)

    def test_cross_window_underflow_uses_c4_not_c3(self):
        # rev6.4 underflow form: W=2, last-window 0xC3 (60000) > 0x69
        # (51000); rate_window must still be 50000 via the same-instant
        # 0xC4=1000 baseline, never a spurious self-consistency failure.
        rc, out = self.run30b({0x4D: 2, 0x86: 61000, 0x87: 60001, 0xBC: 60001,
                               0x69: 51000, 0x6A: 61000,
                               0xC3: 60001, 0xC4: 1001,
                               0x8E: 321_125_219_981 + 19_200_000})
        self.assertEqual(rc, 0)
        self.assertIn("rate_window=50000", out)
        self.assertIn("C1", out)

    def test_cross_window_suppressed_uses_c4_not_c3(self):
        # rev6.4 non-underflow suppression form: 0x69-0xC3 would read
        # 41000, the true same-window rate is 60000.
        rc, out = self.run30b({0x4D: 2, 0x86: 62000, 0x87: 61001, 0xBC: 61001,
                               0x69: 61000, 0x6A: 62000,
                               0xC3: 20001, 0xC4: 1001,
                               0x8E: 321_125_219_981 + 19_200_000})
        self.assertEqual(rc, 0)
        self.assertIn("rate_window=60000", out)
        self.assertIn("C1", out)

    def test_69_deduction_removes_pre_wait_history_false_positive(self):
        # 6000 pre-wait ticks, first window 0 ticks: rate_window=0, the
        # old 0x69/1s=6000 Hz false positive must not classify anything.
        rc, out = self.run30b({0x86: 6000, 0x87: 601, 0xBC: 1, 0xBD: 601,
                               0x69: 6000, 0x6A: 6000, 0xC3: 6001, 0xC4: 6001,
                               0x83: 60, 0x84: 540, 0x85: 0,
                               0x8E: 321_125_219_981 + 19_200_000})
        self.assertEqual(rc, 0)
        self.assertIn("rate_window=0", out)
        self.assertIn("INCONCLUSIVE-UNLISTED", out)

    def test_second_second_rate_suppressed_when_window_numbers_differ(self):
        rc, out = self.run30b({0x4D: 2, 0x4F: 2})  # 0x4E=1 != 0x4F=2
        self.assertEqual(rc, 0)
        self.assertNotIn("second_second_rate=", out)

    def test_clock_domain_offset_sidecar_not_a_criterion(self):
        # 0x8E-0xC1 = 214 ticks ~= cpu_base_timebase + tick handling;
        # printed as side evidence, never fed into any criterion.
        rc, out = self.run30b()
        self.assertEqual(rc, 0)
        self.assertIn("域偏移旁证", out)
        self.assertIn("214", out)

    def test_negative_denominator_mixed_rate_undefined_explicit(self):
        rc, out = self.run30b({0x8E: 321_125_219_981 - 1000})
        self.assertEqual(rc, 0)
        self.assertIn("C1", out)  # storm judged by rate_window, not geometry
        self.assertIn("混合口径不可用", out)

    def test_short_boot_double_zero_with_w_zero_is_missing_rc3(self):
        # rev6.10 (audit P1): §5.10 requires "其余槽自洽" BEFORE the
        # SHORT-BOOT classification; the early return used to swallow
        # completeness -- a double-zero short-window page with 0x4D=0
        # (protected wait never entered) must be rc3, never rc0.
        rc, out = self.run30b({0x69: 0, 0x6A: 0, 0xC4: 0, 0x4D: 0,
                               0x8E: 321_125_219_981 + 19_000_000})
        self.assertEqual(rc, 3)
        self.assertIn("0x4D", out)
        self.assertNotIn("INCONCLUSIVE-SHORT-BOOT", out)

    def test_short_boot_double_zero_with_87_zero_is_missing_rc3(self):
        rc, out = self.run30b({0x69: 0, 0x6A: 0, 0xC4: 0, 0x87: 0,
                               0x8E: 321_125_219_981 + 19_000_000})
        self.assertEqual(rc, 3)
        self.assertIn("0x87", out)
        self.assertNotIn("INCONCLUSIVE-SHORT-BOOT", out)

    def test_6a_below_69_antimonotonic_is_self_consistency_failure(self):
        # rev6.10 (helper probe B): 0x69/0x6A are whole-boot cumulative
        # write-once snapshots, 0x6A>=0x69 is a mechanical invariant.
        # The old code silently degraded to "second-second evidence
        # unavailable" and a self-inconsistent page declared C5-DISAPPEARED.
        rc, out = self.run30b({0x4D: 2, 0x4E: 2, 0x4F: 2,
                               0x86: 50000, 0x87: 50001, 0xBC: 1, 0xBD: 1,
                               0x62: 50000, 0x69: 5000, 0x6A: 4000,
                               0xC3: 17, 0xC4: 17,
                               0x83: 100, 0x84: 800, 0x85: 100,
                               0x8E: 321_125_219_981 + 19_219_233})
        self.assertEqual(rc, 3)
        self.assertIn("0x6A", out)
        self.assertNotIn("C5-DISAPPEARED", out)

    def test_6a_above_86_is_self_consistency_failure_rev611(self):
        # rev6.11 clause A: 0x6A's only writer is the WINDOW macro, value
        # = same-instant read of the TICK-only-increments 0x86; after the
        # snapshot the whole-boot count only grows, so 0x6A<=0x86 is a
        # mechanical invariant (cpus=1). Mirrors negative page 77
        # (0x69=4000, 0x6A=60000 > S=50016): must be rc3, never a silent
        # UNLISTED pass.
        rc, out = self.run30b({0x69: 4000, 0x6A: 60000, 0x86: 50016,
                               0xC3: 17, 0xC4: 16})
        self.assertEqual(rc, 3)
        self.assertIn("0x6A>0x86", out)

    def test_6a_equal_86_is_legal_boundary_rev611(self):
        # Boundary guard page 79 (0x6A==0x86==50016): equality is legal
        # (second window may add no new tick); the check must use > not
        # >=, or this healthy page is killed.
        rc, out = self.run30b({0x69: 4000, 0x6A: 50016, 0x86: 50016,
                               0xC3: 17, 0xC4: 16})
        self.assertEqual(rc, 0)
        self.assertNotIn("0x6A>0x86", out)

    def test_contract_generation_discrimination_is_value_not_identity(self):
        # N3 (storage audit, rev6.11): main() discriminated the 30b
        # generation with `contract[0] is EXP30B_INSTRUMENTATION_SLOTS`.
        # An equal-but-distinct tuple (e.g. rebuilt from JSON/list) made
        # the whole exp30b adjudication block vanish silently: a complete
        # page still exited 0 via the legacy path, and an inconsistent
        # page was judged by the wrong generation's missing-slot rules.
        # Generation selection is a value comparison; lock it.
        original = dec.PAGE_CONTRACTS[EXP30B_PREFIX]
        rebuilt = (tuple(list(original[0])), tuple(list(original[1])))
        self.assertEqual(rebuilt[0], dec.EXP30B_INSTRUMENTATION_SLOTS)
        self.assertIsNot(rebuilt[0], dec.EXP30B_INSTRUMENTATION_SLOTS)
        dec.PAGE_CONTRACTS[EXP30B_PREFIX] = rebuilt
        self.addCleanup(dec.PAGE_CONTRACTS.__setitem__, EXP30B_PREFIX, original)
        rc, out = self.run30b()
        self.assertEqual(rc, 0)
        self.assertIn("== exp30b adjudication ==", out)
        self.assertIn("branch: C1", out)
        rc, out = self.run30b({0x69: 4000, 0x6A: 60000, 0x86: 50016,
                               0xC3: 17, 0xC4: 16})
        self.assertEqual(rc, 3)
        self.assertIn("0x6A>0x86", out)

    # ---- §5.10 SHORT-BOOT precedence and single-zero refinement ---------
    def test_double_zero_short_window_is_short_boot_not_missing(self):
        rc, out = self.run30b({0x69: 0, 0x6A: 0, 0xC4: 0,
                               0x8E: 321_125_219_981 + 19_000_000})
        self.assertEqual(rc, 0)
        self.assertIn("INCONCLUSIVE-SHORT-BOOT", out)
        self.assertNotIn("rate_window=", out)

    def test_illegal_double_zero_accumulates_independent_missing_slots(self):
        # N6 (storage audit, rev6.11): the illegal double-zero early return
        # swallowed independent completeness failures (same class as the
        # rev6.10 SHORT-BOOT early-return fix). An illegal double-zero page
        # with 0x87=0 must report BOTH failures, not just the double-zero
        # one; rc stays 3, reserved-slot rc2 precedence is untouched.
        rc, out = self.run30b({0x69: 0, 0x6A: 0, 0xC4: 0, 0x87: 0,
                               0x8E: 321_125_219_981 + 38_400_000})
        self.assertEqual(rc, 3)
        self.assertIn("双零", out)
        self.assertIn("0x87=0", out)

    def test_single_zero_short_window_exempts_missing_not_short_boot_token(self):
        # rev6.8 page-72 adjudication: single-zero short window only
        # exempts the 0x6A missing check; 0x69>0 keeps rate_window defined
        # and criteria evaluation proceeds (here: C1).
        rc, out = self.run30b({0x6A: 0, 0x4F: 0,
                               0x8E: 321_125_219_981 + 19_200_000})
        self.assertEqual(rc, 0)
        self.assertNotIn("INCONCLUSIVE-SHORT-BOOT", out)
        self.assertIn("C1", out)

    def test_single_zero_long_window_is_instrument_failure(self):
        rc, out = self.run30b({0x6A: 0, 0x4F: 0,
                               0x8E: 321_125_219_981 + 38_400_000})
        self.assertEqual(rc, 3)
        self.assertIn("0x6A", out)

    def test_page72_single_zero_stale_snapshot_is_attribution_not_short_boot(self):
        # W=2, 0x4E=1<W, 0x6A=0, first-window rate_window=4000, window
        # shorter than 2 s: completeness exemption then C5 attribution
        # guard -> INCONCLUSIVE-ATTRIBUTION (rev6.8, page bytes frozen).
        rc, out = self.run30b({0x4D: 2, 0x86: 5000, 0x87: 5001,
                               0xBC: 1, 0xBD: 50001, 0x62: 5000,
                               0x69: 4016, 0x6A: 0, 0x4F: 0,
                               0xC3: 17, 0xC4: 17,
                               0x8E: 321_125_219_981 + 19_200_000,
                               0xBE: 321_216_995_981})
        self.assertEqual(rc, 0)
        self.assertIn("INCONCLUSIVE-ATTRIBUTION", out)
        self.assertNotIn("INCONCLUSIVE-SHORT-BOOT", out)

    # ---- §6 frozen criteria order C1 -> C1-M -> C2 -> C3 -> C4 -> C5 ----
    def test_c1_full_hit_with_rqn_zero_beats_c2_na(self):
        # rev6.6 audit counterexample: S=P=N_LT=RQ=50000, RQn=0,
        # rate_window=40000 must judge C1, never C2-NA.
        rc, out = self.run30b({0x86: 50000, 0x87: 50001, 0xBC: 50001, 0xBD: 1,
                               0x83: 50, 0x84: 50000, 0x85: 50,
                               0x69: 40016, 0x6A: 40021, 0x62: 50000})
        self.assertEqual(rc, 0)
        self.assertIn("branch: C1", out)
        self.assertNotIn("branch: C2-NA", out)

    def test_c1m_multi_event_branch(self):
        rc, out = self.run30b({0x87: 75001})  # P/S=1.5
        self.assertEqual(rc, 0)
        self.assertIn("branch: C1-M", out)

    def test_c2_quantum_branch(self):
        rc, out = self.run30b({0xBC: 1, 0xBD: 50001})
        self.assertEqual(rc, 0)
        self.assertIn("branch: C2", out)

    def test_c2_na_true_zero_rqn(self):
        rc, out = self.run30b({0xBC: 1, 0xBD: 1})
        self.assertEqual(rc, 0)
        self.assertIn("branch: C2-NA", out)

    def test_c2_sample_low_s_is_inconclusive_sample(self):
        rc, out = self.run30b({0x86: 1000, 0x87: 1001, 0xBC: 1, 0xBD: 1001,
                               0x69: 900, 0x6A: 1000, 0x62: 1000,
                               0x8E: 321_125_219_981 + 19_200_000})
        self.assertEqual(rc, 0)
        self.assertIn("branch: INCONCLUSIVE-SAMPLE", out)

    def test_c3_min_ring_branch(self):
        rc, out = self.run30b({0x87: 5002, 0x83: 40020, 0x84: 80, 0x85: 16,
                               0x69: 5017, 0x6A: 5100})
        self.assertEqual(rc, 0)
        self.assertIn("branch: C3", out)

    def test_c4_redelivery_branch(self):
        rc, out = self.run30b({0x87: 5002, 0x83: 1000, 0x84: 3000, 0x85: 1000,
                               0x69: 5017, 0x6A: 5100})
        self.assertEqual(rc, 0)
        self.assertIn("branch: C4", out)

    def test_c4_s5000_boundary_reject_side_falls_to_c5(self):
        # rev6.3 B2: hit side unobservable on self-consistent pages;
        # S=5000 with dual low rates falls through to C5-DISAPPEARED.
        rc, out = self.run30b({0x86: 5000, 0x87: 5002, 0xBC: 1, 0xBD: 1,
                               0x62: 5000, 0x69: 5000, 0x6A: 5000,
                               0x83: 100, 0x84: 800, 0x85: 100,
                               0x8E: 321_125_219_981 + 19_200_000,
                               0xBE: 321_216_995_981})
        self.assertEqual(rc, 0)
        self.assertIn("branch: C5-DISAPPEARED", out)

    def test_c5_w1_dual_low_disappeared(self):
        rc, out = self.run30b({0x86: 5000, 0x87: 5001, 0xBC: 1, 0xBD: 1,
                               0x62: 5000, 0x69: 4000, 0x6A: 5000,
                               0x83: 100, 0x84: 800, 0x85: 100,
                               0x8E: 321_125_219_981 + 19_200_000,
                               0xBE: 321_216_995_981})
        self.assertEqual(rc, 0)
        self.assertIn("branch: C5-DISAPPEARED", out)

    def test_c5_w1_mixed_low_window_high_is_duration_shortened(self):
        # RQn=1 (read-back 2): nonzero but far below the C2 band, so the
        # C2-NA precondition (true zero) never fires ahead of C5 in the
        # frozen evaluation order.
        # rev6.11 fixture repair (helper page-20 ruling, same shape): the
        # old S=5017 with 0x6A=5100 was physically impossible (0x6A is a
        # same-instant copy of the only-increments 0x86). Raise S to 5200;
        # snapshot values and branch semantics unchanged.
        rc, out = self.run30b({0x86: 5200, 0x87: 5001, 0xBC: 1, 0xBD: 2,
                               0x62: 5200, 0x69: 5017, 0x6A: 5100,
                               0x83: 100, 0x84: 800, 0x85: 100,
                               0x8E: 321_125_219_981 + 28_800_000})
        self.assertEqual(rc, 0)
        self.assertIn("branch: C5-DURATION-SHORTENED", out)

    def test_c5_duration_shortened_with_anchor_ba_zero_is_attribution(self):
        # N5 (storage audit, rev6.11): design §6 line 129 -- any progress
        # anchor deviation means the instrumentation changed the storage
        # path and must take the behavior-neutrality failure branch; it
        # must never be reported as an ordinary duration-shortened shape.
        # The anchor group gates every C5 verdict, not only DISAPPEARED.
        rc, out = self.run30b({0x86: 5200, 0x87: 5001, 0xBC: 1, 0xBD: 2,
                               0x62: 5200, 0x69: 5017, 0x6A: 5100,
                               0x83: 100, 0x84: 800, 0x85: 100, 0xBA: 0,
                               0x8E: 321_125_219_981 + 28_800_000})
        self.assertEqual(rc, 0)
        self.assertIn("INCONCLUSIVE-ATTRIBUTION", out)
        self.assertIn("进度锚偏离", out)
        self.assertNotIn("C5-DURATION-SHORTENED", out)

    def test_c5_duration_shortened_with_anchor_68_zero_is_attribution(self):
        rc, out = self.run30b({0x86: 5200, 0x87: 5001, 0xBC: 1, 0xBD: 2,
                               0x62: 5200, 0x69: 5017, 0x6A: 5100,
                               0x83: 100, 0x84: 800, 0x85: 100, 0x68: 0,
                               0x8E: 321_125_219_981 + 28_800_000})
        self.assertEqual(rc, 0)
        self.assertIn("INCONCLUSIVE-ATTRIBUTION", out)
        self.assertIn("进度锚偏离", out)
        self.assertNotIn("C5-DURATION-SHORTENED", out)

    def test_c5_early_window_precedes_anchor_gate_overlap_lock(self):
        # N5 order lock (review MINOR, rev6.11): design §6 frozen text says
        # the sample floor and early-window attribution precede the anchor
        # gate ("不可评估优先于复核失败"). Overlap shape W=2, e<W AND an
        # anchor deviation must emit the early-window line, never the
        # anchor line -- locks the order itself, not just existence.
        # Payload shape of the stale-window guard test (reaches C5, no
        # earlier criterion preempts), plus the anchor deviation 0x68=0.
        rc, out = self.run30b({0x4D: 2, 0x86: 100000, 0x87: 100001,
                               0xBC: 1, 0xBD: 50001, 0x68: 0,
                               0x69: 4016, 0x6A: 54016, 0xC3: 17, 0xC4: 17,
                               0x8E: 321_125_219_981 + 19_219_233})
        self.assertEqual(rc, 0)
        self.assertIn("首快照属早窗", out)
        self.assertNotIn("进度锚偏离", out)

    def test_c5_s4999_low_rates_is_sample_not_disappeared(self):
        # rev6.10 (helper probe A): C5 joins the S>=5000 sample floor shared
        # by C1-M/C2/C3/C4; S=4000 with dual-low rates must never declare
        # disappearance. S=5000 hit side is locked by the boundary test.
        rc, out = self.run30b({0x86: 4000, 0x87: 4001, 0xBC: 1, 0xBD: 1,
                               0x62: 4000, 0x69: 3900, 0x6A: 4000,
                               0x83: 100, 0x84: 800, 0x85: 100,
                               0x8E: 321_125_219_981 + 19_200_000,
                               0xBE: 321_216_995_981})
        self.assertEqual(rc, 0)
        self.assertIn("branch: INCONCLUSIVE-SAMPLE", out)
        self.assertNotIn("C5-DISAPPEARED", out)

    def test_c5_anchor_68_deviation_downgrades_to_attribution(self):
        rc, out = self.run30b({0x86: 5000, 0x87: 5001, 0xBC: 1, 0xBD: 1,
                               0x62: 5000, 0x69: 4000, 0x6A: 5000,
                               0x83: 100, 0x84: 800, 0x85: 100, 0x68: 0,
                               0x8E: 321_125_219_981 + 19_200_000,
                               0xBE: 321_216_995_981})
        self.assertEqual(rc, 0)
        self.assertIn("branch: INCONCLUSIVE-ATTRIBUTION", out)
        self.assertNotIn("C5-DISAPPEARED", out)

    def test_c5_anchor_ba_deviation_downgrades_to_attribution(self):
        rc, out = self.run30b({0x86: 5000, 0x87: 5001, 0xBC: 1, 0xBD: 1,
                               0x62: 5000, 0x69: 4000, 0x6A: 5000,
                               0x83: 100, 0x84: 800, 0x85: 100, 0xBA: 0,
                               0x8E: 321_125_219_981 + 19_200_000,
                               0xBE: 321_216_995_981})
        self.assertEqual(rc, 0)
        self.assertIn("branch: INCONCLUSIVE-ATTRIBUTION", out)

    def test_c5_w2_stale_first_window_is_attribution_guard(self):
        # rev6.6 counterexample: first window dual-low but 0x4E=1<W=2 and
        # the last window runs full speed; never declare disappearance.
        # rev6.11 fixture repair (same class as page 20): old S=5000 with
        # 0x6A=54016 violated the mechanical 0x6A<=0x86 invariant, so the
        # page never reached the attribution guard it locks. Raise S to
        # 100000: RQn/S=0.5 stays outside the C2 band (S=55000 would put
        # it at 0.909 and the C2 sample branch would preempt the guard);
        # last window full speed preserved; guard assertions unchanged.
        rc, out = self.run30b({0x4D: 2, 0x86: 100000, 0x87: 100001,
                               0xBC: 1, 0xBD: 50001,
                               0x69: 4016, 0x6A: 54016, 0xC3: 17, 0xC4: 17,
                               0x8E: 321_125_219_981 + 19_219_233})
        self.assertEqual(rc, 0)
        self.assertIn("branch: INCONCLUSIVE-ATTRIBUTION", out)
        self.assertIn("首快照属早窗,末窗速率缺失", out)

    def test_c5_w2_current_window_dual_low_disappeared(self):
        rc, out = self.run30b({0x4D: 2, 0x4E: 2, 0x4F: 2,
                               0x86: 5000, 0x87: 5001, 0xBC: 1, 0xBD: 1,
                               0x62: 5000, 0x69: 4000, 0x6A: 4200,
                               0x83: 100, 0x84: 800, 0x85: 100,
                               0x8E: 321_125_219_981 + 19_200_000,
                               0xBE: 321_216_995_981})
        self.assertEqual(rc, 0)
        self.assertIn("branch: C5-DISAPPEARED", out)

    def test_c5_w2_second_evidence_unavailable_degrades_single_condition(self):
        rc, out = self.run30b({0x4D: 2, 0x4E: 2, 0x4F: 1,
                               0x86: 5000, 0x87: 5001, 0xBC: 1, 0xBD: 1,
                               0x62: 5000, 0x69: 4000, 0x6A: 4200,
                               0x83: 100, 0x84: 800, 0x85: 100,
                               0x8E: 321_125_219_981 + 19_200_000,
                               0xBE: 321_216_995_981})
        self.assertEqual(rc, 0)
        self.assertIn("branch: C5-DISAPPEARED", out)
        self.assertIn("多窗第二秒证据不可用", out)

    def test_negative_denominator_c5_degrades_to_rate_window(self):
        rc, out = self.run30b({0x86: 5000, 0x87: 5001, 0xBC: 1, 0xBD: 1,
                               0x62: 5000, 0x69: 4000, 0x6A: 5000,
                               0x83: 100, 0x84: 800, 0x85: 100,
                               0x8E: 321_125_219_981 - 1000})
        self.assertEqual(rc, 0)
        self.assertIn("branch: C5-DISAPPEARED", out)
        self.assertIn("混合口径不可用", out)

    def test_mixed_band_is_attribution(self):
        rc, out = self.run30b({0x87: 40013})  # P/S=0.79998 in (0.1,0.8)
        self.assertEqual(rc, 0)
        self.assertIn("branch: INCONCLUSIVE-ATTRIBUTION", out)

    def test_unlisted_combination_is_unlisted_never_invented(self):
        rc, out = self.run30b({0xBC: 10005, 0xBD: 50001})
        self.assertEqual(rc, 0)
        self.assertIn("branch: INCONCLUSIVE-UNLISTED", out)

    # ---- §6 C6 stop-point terminal state (auxiliary) ---------------------
    def test_c6_hug_boundary_192000_is_not_long_sleep(self):
        rc, out = self.run30b({0xBF: 321_144_439_000 + 192_000})
        self.assertEqual(rc, 0)
        self.assertIn("C6-NOT-LONG-SLEEP", out)

    def test_c6_192001_is_midband(self):
        rc, out = self.run30b({0xBF: 321_144_439_000 + 192_001})
        self.assertEqual(rc, 0)
        self.assertIn("C6-MIDBAND", out)

    def test_c6_far_19199999_is_midband(self):
        rc, out = self.run30b({0xBF: 321_144_439_000 + 19_199_999})
        self.assertEqual(rc, 0)
        self.assertIn("C6-MIDBAND", out)

    def test_c6_dual_domain_far_is_long_sleep(self):
        rc, out = self.run30b({0xBF: 321_144_439_000 + 19_200_000})
        self.assertEqual(rc, 0)
        self.assertIn("C6-LONG-SLEEP", out)

    def test_c6_negative_margin_is_hug(self):
        rc, out = self.run30b({0xBF: 321_144_439_000 - 100})
        self.assertEqual(rc, 0)
        self.assertIn("C6-NOT-LONG-SLEEP", out)

    def test_c6_abstime_leg_short_breaks_long_sleep_rev69(self):
        # rev6.9 dual-domain clause: CNTPCT far but abstime leg < 1 s is
        # literally NOT long sleep, never midband.
        rc, out = self.run30b({0xBF: 321_144_439_000 + 19_200_000,
                               0xBE: 321_144_439_214 + 1_000_000})
        self.assertEqual(rc, 0)
        self.assertIn("C6-NOT-LONG-SLEEP", out)

    def test_c6_abstime_leg_one_tick_short_is_not_long_sleep(self):
        rc, out = self.run30b({0xBF: 321_144_439_000 + 19_200_000,
                               0xBE: 321_144_439_214 + 19_199_999})
        self.assertEqual(rc, 0)
        self.assertIn("C6-NOT-LONG-SLEEP", out)

    def test_c6_both_legs_exactly_one_second_is_long_sleep(self):
        rc, out = self.run30b({0xBF: 321_144_439_000 + 19_200_000,
                               0xBE: 321_144_439_214 + 19_200_000})
        self.assertEqual(rc, 0)
        self.assertIn("C6-LONG-SLEEP", out)

    def test_c6_ctl_imask_far_margin_is_not_long_sleep(self):
        rc, out = self.run30b({0x25: 3,  # true CTL=2 (imask=1)
                               0xBF: 321_144_439_000 + 19_200_000})
        self.assertEqual(rc, 0)
        self.assertIn("C6-NOT-LONG-SLEEP", out)

    def test_c6_ctl_zero_dual_far_is_not_long_sleep(self):
        # rev6.10 enumeration completion (helper probe C): CTL==0 (read-back
        # 1) with both domains far is NOT long sleep even though neither
        # imask nor istatus is set -- the enable bit is off.
        rc, out = self.run30b({0x25: 1,
                               0xBF: 321_144_439_000 + 19_200_000})
        self.assertEqual(rc, 0)
        self.assertIn("C6-NOT-LONG-SLEEP", out)
        self.assertNotIn("\nC6-LONG-SLEEP", out)

    # ---- §5.8 / Rulings 3 real-page regression ---------------------------
    def test_exp30_real_page_still_rc0_under_old_contract(self):
        run30 = ROOT / "evidence/device-runs/Y35A-EXP-20261209-30/captures"
        if not (run30 / "candidate-page.bin").exists():
            self.skipTest("exp-30 committed capture pages unavailable")
        rc, out = self.run_decoder(run30 / "baseline-page.bin",
                                   run30 / "candidate-page.bin",
                                   prefix="eb1c6a3fe29ec73c")
        self.assertEqual(rc, 0)

    def test_exp31_real_page_still_rc0_under_old_contract(self):
        run31 = ROOT / "evidence/device-runs/Y35A-EXP-20261210-31/captures"
        if not (run31 / "candidate-page.bin").exists():
            self.skipTest("exp-31 committed capture pages unavailable")
        rc, out = self.run_decoder(run31 / "baseline-page.bin",
                                   run31 / "candidate-page.bin",
                                   prefix="787732273eaf8d99")
        self.assertEqual(rc, 0)


if __name__ == "__main__":
    unittest.main()