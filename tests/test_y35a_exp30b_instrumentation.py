"""Contract for the exp-30b instrumentation patch (order 38 main chain /
order 36 in the experiment manifest variant).

Locks the sixteen observational slots from docs/board/exp30b-observation-design.md
rev6.5 §3 against the composed post-chain sources:

  0x4D protected wait-entry count W        (locks.c, next to the 0x88 write)
  0x4E 0x69 snapshot window number         (rtclock.c Y35A_EXP30_WINDOW, 0x69 branch)
  0x4F 0x6A snapshot window number         (rtclock.c Y35A_EXP30_WINDOW, 0x6A branch)
  0x83 DEC bucket N_MIN  (v == 0xA)        (rtclock.c Y35A_EXP30_DEC, after 0x6B)
  0x84 DEC bucket N_LT   (0xA < v < 1920)  (same)
  0x85 DEC bucket N_GE   (v >= 1920)       (same)
  0x87 past_deadline_timers mirror +1      (rtclock.c rtclock_intr EXIT, after timer_intr)
  0xBC queue-expire rearm count +1         (arm_timer.c timer_intr entry arm, :102 branch)
  0xBD quantum-expire rearm count +1       (arm_timer.c timer_intr entry arm, :111 branch)
  0xBE rtcPop at exit                      (rtclock.c rtclock_intr EXIT)
  0xBF CNTP_CVAL_EL0 at exit               (same, standalone mrs)
  0x25 CNTP_CTL_EL0 +1 at exit             (same, standalone mrs)
  0xC1 CNTPCT_EL0 at exit                  (same, standalone mrs)
  0x26 last real reprogram deadline        (arm_timer.c after setPop call)
  0xC3 last wait-entry tick baseline +1    (locks.c, rev6.7 four-store entry
                                            protocol: 0x88=0 invalidate,
                                            0x4D, 0xC3, 0x88=now publish;
                                            auxiliary, never a criterion)
  0xC4 first-snapshot same-instant         (rtclock.c, inside the 0x69
       baseline +1                            write-once branch, copies the
                                            already-biased y35a_win[0xC3];
                                            rate_window = (0x69-(0xC4-1))/1s)

Exit-sampling discipline (rev6 semantics blocker): 0x87/0xBE/0xBF/0x25/0xC1
must sit AFTER the timer_intr(user_mode, pc) call inside rtclock_intr; the
entry anchors Y35A_RTC_TICK()/0x8E stay byte-identical.

Two tiers, same shape as tests/test_y35a_exp30_instrumentation.py:
  - small tests: parse the checked-in patch; slot set equals the decoder's
    EXP30B contract (16 slots, rev6.5); observational-only added lines;
    HACK(Y35A-EXP30B)
    marker; no ';' inline-asm templates; manifest/provenance/variant
    binding incl. cross-file sha anchor and pin-three flags.
  - composition tests (pinned XNU tree required): apply the experiment
    chain and assert each slot write sits inside its target host with
    guards intact and exit slots after timer_intr.

Red controls: chain without the exp30b patch must lack all sixteen slots;
a mutated slot index must break the slot-set contract.
"""
import hashlib
import json
import os
import re
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
PATCH = ROOT / "patches/xnu/native-y35a-exp30b-instrumentation-v1.patch"
MAIN_MANIFEST = ROOT / "ci/native-build-manifest.r208-fallback-v3.json"
VARIANT_MANIFEST = ROOT / "ci/native-build-manifest.r208-exp30b-v1.json"
PIN_HEAD = "925773a151084628125edb1b143ae980414aaa4b"
PIN_FLAGS = ["--y35a-a53", "--phase-a-amfi", "--y35a-storage-fallback"]
XNU_COMMIT = "494ffe1c29d37ca720c37328feb83069c9641b67"
EXP30B_SLOTS = (0x25, 0x26, 0x4D, 0x4E, 0x4F, 0x83, 0x84, 0x85,
                0x87, 0xBC, 0xBD, 0xBE, 0xBF, 0xC1, 0xC3, 0xC4)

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
    prefix = getattr(decode_y35a_page, "EXP40_KERNEL_PREFIX", None)
    if prefix is None or prefix == "PENDING-CI":
        return EXP40_DRAFT_SENTINEL
    return prefix


EXP40_SLOTS = (0x25, 0x26, 0x4D, 0x4E, 0x4F, 0x83, 0x84, 0x85,
               0x87, 0xBC, 0xBD, 0xBE, 0xBF, 0xC1, 0xC3, 0xC4,
               0xC5, 0xC6, 0xC7, 0xC8, 0xCA, 0xCB, 0xCC, 0xCD)
EXIT_SLOTS = (0x87, 0xBE, 0xBF, 0x25, 0xC1)
TOUCHED_FILES = {"osfmk/kern/locks.c", "osfmk/arm/rtclock.c",
                 "osfmk/arm/arm_timer.c"}
# Frozen from git show 9046b72:ci/native-build-manifest.r208-fallback-v3.json
# (orders 0..37, 38 entries). The 30b append must not rewrite any of them.
FROZEN_MAIN_CHAIN_PREFIX = (
    (0, "patches/arm-driver-4903/0003-kernel-personalities.patch", "5f89b26aa1c39c79306fa0fcb5e26109b963016487e76d494ffcfdca82ade033"),
    (1, "patches/arm-driver-4903/0005-qcom-sdcc-personality.patch", "9fac5ea8e9d090a73f974643201cb23d66ba646b2958db4726716a6409d1a8db"),
    (2, "patches/arm-driver-4903/0006-qcom-sdcard-personality.patch", "51a61655b607b10bb913da3b7d969a3e933fffeaad1ff0146cdfb0d2cc33e93d"),
    (3, "patches/xnu/local-availability.patch", "dd873642eaebf3df84bdff857a13c52764abbf01476bbba61cd6fb3b224a9ab0"),
    (4, "patches/xnu/native-y35a-tf-emmc-root-fallback-v3.patch", "01c105678d3c959a868bafb774cbded77bde3e5b01b31fd4f34db845e7a5cf25"),
    (5, "patches/xnu/native-y35a-prelink-abi-v1.patch", "558deb072e71a66501354e7d1bbfe1321e662ca081a12a0c0fe62cdc1eb69c41"),
    (6, "patches/xnu/native-y35a-phase-a-amfi-pid1.patch", "ca9856c120096d64fb100865961239d06f088e29231a93561b7faf264681c49b"),
    (7, "patches/xnu/native-y35a-apfs-preroot-provider-v2.patch", "10b945d63c650eb4051a9b128637c5307c8b8f146a0826ac9ce63bfc492b45d7"),
    (8, "patches/xnu/native-y35a-data-mount-v2.patch", "c77c0f66733a507c8f569f9a411919952aaa3a1292685344847ea30379bedfc8"),
    (9, "patches/xnu/native-y35a-nonapple-coldboot-v1.patch", "70c290657f41dc82a34fd9a7ee4f7f84b20fe801f67f4e2cb07c4013de8f5096"),
    (10, "patches/xnu/native-y35a-mmuon-witness-v1.patch", "1b0a9b11938f91870cb4764694c212edc534e4a7d7f3f6140957c2a875458f3b"),
    (11, "patches/xnu/native-y35a-arminit-ladder-v1.patch", "73fd7dfeeaeb3776067938e78aef96dcc65fdf7475b2b26215c1b9551c814b5b"),
    (12, "patches/xnu/native-y35a-console-tail-v1.patch", "86f9a744558e5105d8b921b4ff91851537a707a6a4354a5ab2938c0ceca331a7"),
    (13, "patches/xnu/native-y35a-el3-guard-v1.patch", "13b4bfdfc405260cdf233ab2633f25dc2186a0ba809f0a0d35d177769b0c683e"),
    (14, "patches/xnu/native-y35a-s2r-guard-v1.patch", "2139b5fdd17e1623686218b4e7a47d62578a8207f64e9b96ea7b283986bf973e"),
    (15, "patches/xnu/native-y35a-devsw-order-v1.patch", "c271efab9f72d933425fd9f5bee671fb40204685fa5ff07e387b89a30573eb5d"),
    (16, "patches/xnu/native-y35a-armdt-platform-builtin-v1.patch", "178f704211787ef0f57584d21bf4bf8e547cc34be5945aa2fd92fe3ac8b7b7d6"),
    (17, "patches/xnu/native-y35a-prng-fallback-v1.patch", "c98e5f5473b5cf10783dbd9bf627a40becb9c057ea1963f8d07b5a1742110cd9"),
    (18, "patches/xnu/native-y35a-post16-trace-v1.patch", "7cd2624e64a57d8b633f3553ee3e5234c74383885139c6759c8bc01bb34df197"),
    (19, "patches/xnu/native-y35a-commpage-trace-v1.patch", "5b4201ae769d9141a9931dd7e2e9d9991e6d853c5b34f0cc648e70e506fd4fd6"),
    (20, "patches/xnu/native-y35a-commpage-max-cpus-v2.patch", "68915f957c26da3368652c39d59ecdb99a0d4b2579e5fc1e7230a53cc24bb639"),
    (21, "patches/xnu/native-y35a-pthread-kpi-probe-v1.patch", "5f56789f09dda7f8e7460abdaec5e43a3bef07a94fd9443e87a6e7d4e9a70936"),
    (22, "patches/xnu/native-y35a-tfo-crypto-guard-v1.patch", "3af5d914932387caa12b46d6a9a68f1570ff737b9e83e248e6ae0629bf153647"),
    (23, "patches/xnu/native-y35a-bsd-milestone-probe-v1.patch", "5ebbb37e9c958d795b846de11963e41efe902611872e95ac3af435bc1de02277"),
    (24, "patches/xnu/native-y35a-root-mount-probe-v1.patch", "74e1f15ef65d575ef146f604adcb7dd25647ff02325020628ff4da3b44ba4469"),
    (25, "patches/xnu/native-y35a-giobsd-wait-bound-v1.patch", "907f5c0c679358f443a9397db7a87c3a5aed8808f3eb534b9dfc2d377788536f"),
    (26, "patches/xnu/native-y35a-giobsd-return-probe-v1.patch", "d1b9394d1f23a9de888ec9d44e5a7cc92a5182f3f92d8d475934fa3f7af3e09b"),
    (27, "patches/xnu/native-y35a-giobsd-wait-inner-probe-v1.patch", "66d5105d50e47c4c49194add64e00e79a2f661309649e47a9e4cbcf9098e3398"),
    (28, "patches/xnu/native-y35a-iolock-sleep-return-probe-v1.patch", "0fa886ca928474561d0a6e5154e86fd2c3ceaf701c16b238adead1cb822851f0"),
    (29, "patches/xnu/native-y35a-timer-wait-probe-v1.patch", "2fab0d4aa4cfe248e6d20ad39ab1171681085236be63846c3dc49a0f0f2d7372"),
    (30, "patches/xnu/native-y35a-armcpu-gic-v1.patch", "65be074ef72c650c0ff62755b7314249df64ea26ec8c3337f8bf7ce74db0a69b"),
    (31, "patches/xnu/native-y35a-armcpu-init-probe-v1.patch", "18a4270ade9db53c755555834b288b044e93ca31992d72b7e0f701bed6c6f918"),
    (32, "patches/xnu/native-y35a-armcpu-exp27-irq-probe-v1.patch", "01d94f6e4fb05bd710bb127de17510bd4e2e1f56ba0b7e95494671f716f33e7a"),
    (33, "patches/xnu/native-y35a-armcpu-gicv2-phys-timer-v1.patch", "823d39cbea6735a3901b78d48566e6c0a22b058325f9681da8be8c1e91f20a43"),
    (34, "patches/xnu/native-y35a-corecrypto-digest-fallback-v1.patch", "4ee48876d3e24e968edcd318bb725585530e90f9ba3c2218b23cffc6f052a1d9"),
    (35, "patches/xnu/native-y35a-exp30-instrumentation-v1.patch", "2ca1e726d9fd42abed79ec21ae7a396d79f3ab4dbc5dba5bc330549d734cad41"),
    (36, "patches/xnu/native-y35a-minicrypto-v1.patch", "85804045fa59a73d42c3a93ffaa63c5dd77318a50b8ef5f4512bd770894eab01"),
    (37, "patches/xnu/native-y35a-hfs-root-v1.patch", "bdff16f95f20924adf0877320e6742871d6220a7f9a6da27dccd113525aa5822"),
)

# G4 draft RED/GREEN anchor support: EXP40_DECODER_DIR injects the decoder
# copy directory ahead of the repo path; landing default is the repo path.
sys.path.insert(0, str(ROOT / "scripts" / "y35a"))
if os.environ.get("EXP40_DECODER_DIR"):
    sys.path.insert(0, os.environ["EXP40_DECODER_DIR"])
import decode_y35a_page  # noqa: E402

ASM_SEMICOLON = re.compile(r'__asm__\s+volatile\s*\(\s*"[^"]*;[^"]*"')
SLOT_WRITE = re.compile(
    r"(?:Y35A_TIMER_SLOT|Y35A_RTC_SLOT|Y35A_EXP30B_SLOT|Y35A_EXP30B_COUNT)"
    r"\s*\(\s*(0x[0-9A-Fa-f]+)")


def slot_call(text: str, slot: str) -> re.Pattern:
    """Write-call locator for one slot; never matches HACK comments."""
    return re.compile(
        r"(?:Y35A_TIMER_SLOT|Y35A_RTC_SLOT|Y35A_EXP30B_SLOT|"
        r"Y35A_EXP30B_COUNT)\s*\(\s*" + slot + r"\s*,")


def call_positions(body: str, slot: str) -> list[int]:
    return [m.start() for m in slot_call(body, slot).finditer(body)]


def strip_comments(text: str) -> str:
    # Block comments are removed whole by the first regex; no line-level
    # star heuristic afterwards -- a line starting with "*" can be a legal
    # C statement continuation (*ptr = value;), audit P2: the old skip
    # deleted real code from the assertion input.
    text = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
    return "\n".join(l.split("//", 1)[0] for l in text.split("\n"))


def patch_text() -> str:
    return PATCH.read_text()


def added_lines(text: str) -> list[str]:
    return [l[1:] for l in text.split("\n")
            if l.startswith("+") and not l.startswith("+++")]


def file_sections(text: str) -> dict[str, str]:
    sections: dict[str, str] = {}
    current = None
    buf: list[str] = []
    for line in text.split("\n"):
        if line.startswith("+++ b/"):
            if current is not None:
                sections[current] = "\n".join(buf)
            current = line[6:]
            buf = []
        elif current is not None:
            buf.append(line)
    if current is not None:
        sections[current] = "\n".join(buf)
    return sections


class PatchShapeContract(unittest.TestCase):
    """Small tier: the checked-in patch alone, no XNU tree needed."""

    def test_patch_exists(self):
        self.assertTrue(PATCH.is_file(), f"missing {PATCH}")

    def test_touched_files_exactly_three_hosts(self):
        self.assertEqual(set(file_sections(patch_text())), TOUCHED_FILES,
                         "exp30b must touch only locks.c/rtclock.c/arm_timer.c")

    # Ruling 2026-12-10 16:45 (slot-set assertion scope): the frozen patch
    # re-emits two inherited-slot write forms on its added lines -- 0x6B
    # (the DEC macro rewrite keeps the exp-30 slot alive) and 0x88 (the
    # rev6.7/6.9 four-store publish protocol). The sixteen-slot contract
    # covers the NEW slots; inherited writers are whitelisted explicitly,
    # anything else still fails. This narrows the assertion's expression,
    # not its strength: an unknown extra slot or a missing new slot is red.
    INHERITED_SLOT_WRITERS = {0x6B, 0x88}

    def test_slot_set_equals_decoder_contract(self):
        text = "\n".join(added_lines(patch_text()))
        found = {int(m.group(1), 16) for m in SLOT_WRITE.finditer(text)}
        self.assertTrue(set(EXP30B_SLOTS) <= found,
                        f"missing new-slot writes: "
                        f"{sorted(hex(s) for s in set(EXP30B_SLOTS) - found)}")
        self.assertTrue(found - set(EXP30B_SLOTS) <= self.INHERITED_SLOT_WRITERS,
                        f"unexpected slot writes {sorted(hex(s) for s in found - set(EXP30B_SLOTS))} "
                        "outside the sixteen-slot contract and the inherited whitelist")
        decoder_slots = getattr(
            decode_y35a_page, "EXP30B_INSTRUMENTATION_SLOTS", None)
        self.assertIsNotNone(
            decoder_slots,
            "decoder must export EXP30B_INSTRUMENTATION_SLOTS (design §5)")
        self.assertEqual(set(decoder_slots), set(EXP30B_SLOTS))

    def test_patch_never_writes_canary_c0(self):
        text = "\n".join(added_lines(patch_text()))
        self.assertEqual(call_positions(text, "0xC0"), [],
                         "0xC0 is the migrated canary; patch must not write it")
        self.assertTrue(call_positions(text, "0xC1"),
                        "CNTPCT slot must be 0xC1, never 0xC2")
        self.assertEqual(call_positions(text, "0xC2"), [])

    def test_reserved_sets_are_page_generation_scoped(self):
        """rev6.3: old generations keep the original eight reserved slots
        (pollution detection intact); only the 30b generation reserves 0xC0.
        A global migration would let old-page 0x83 pollution pass."""
        self.assertEqual(tuple(decode_y35a_page.DEFAULT_RESERVED),
                         (0x83, 0x84, 0x85, 0x87, 0xBC, 0xBD, 0xBE, 0xBF),
                         "old-generation reserved set must stay unchanged")
        contracts = getattr(decode_y35a_page, "PAGE_CONTRACTS", None)
        self.assertIsNotNone(contracts,
                             "decoder must export PAGE_CONTRACTS (design §5.1)")
        prefix = getattr(decode_y35a_page, "EXP30B_KERNEL_PREFIX", None)
        self.assertIsNotNone(
            prefix,
            "decoder must export EXP30B_KERNEL_PREFIX (rev6.6 closed keys)")
        self.assertRegex(prefix, r"^[0-9a-f]{16}$",
                         "EXP30B_KERNEL_PREFIX must be a real 16-hex prefix")
        self.assertNotEqual(
            prefix, "0000000000000000",
            "EXP30B_KERNEL_PREFIX is still the pending placeholder; "
            "CI must backfill the real prefix before this contract can "
            "pass (explicit red during placeholder period, rev6.6)")
        exp40_key = _exp40_key()
        exp41_key = getattr(decode_y35a_page, "EXP41_KERNEL_PREFIX", None)
        self.assertIsNotNone(exp41_key,
                             "decoder must export EXP41_KERNEL_PREFIX (exp41)")
        exp42_key = getattr(decode_y35a_page, "EXP42_KERNEL_PREFIX", None)
        self.assertIsNotNone(exp42_key,
                             "decoder must export EXP42_KERNEL_PREFIX (exp42)")
        exp43_key = getattr(decode_y35a_page, "EXP43_KERNEL_PREFIX", None)
        self.assertIsNotNone(exp43_key,
                             "decoder must export EXP43_KERNEL_PREFIX (exp43)")
        exp_keys = set(contracts) - set(decode_y35a_page.M7_KERNEL_PREFIXES) - set(decode_y35a_page.M7_CPU1_RO_PROBE_PREFIXES)
        self.assertEqual(
            exp_keys,
            {"eb1c6a3fe29ec73c", "787732273eaf8d99", prefix, exp40_key,
             exp41_key, exp42_key, exp43_key},
            "PAGE_CONTRACTS must hold exactly the seven expected exp keys "
            "(three frozen + exp40 G4 + exp41 append + exp42 append "
            "+ exp43 append); "
            "arbitrary extra keys must fail (rev6.6 closed-key discipline)")
        self.assertEqual(
            set(contracts),
            exp_keys | set(decode_y35a_page.M7_KERNEL_PREFIXES) | set(decode_y35a_page.M7_CPU1_RO_PROBE_PREFIXES),
            "the table is exactly the seven exp keys plus the measured "
            "M7 ios12 bringup generation keys, nothing else")
        self.assertIsNotNone(
            getattr(decode_y35a_page, "EXP40_KERNEL_PREFIX", None),
            "decoder must export EXP40_KERNEL_PREFIX (G4)")
        old = contracts["eb1c6a3fe29ec73c"]
        exp31 = contracts["787732273eaf8d99"]
        self.assertEqual(tuple(old[1]), tuple(decode_y35a_page.DEFAULT_RESERVED))
        self.assertEqual(tuple(exp31[1]), tuple(decode_y35a_page.DEFAULT_RESERVED))
        slots, reserved = contracts[prefix]
        self.assertEqual(tuple(reserved), (0xC0,))
        self.assertEqual(set(slots), set(EXP30B_SLOTS))
        slots40, reserved40 = contracts[exp40_key]
        self.assertEqual(tuple(reserved40), (0xC0,))
        self.assertEqual(set(slots40), set(EXP40_SLOTS))
        slots41, reserved41 = contracts[exp41_key]
        self.assertEqual(tuple(reserved41), (0xC0,))
        self.assertEqual(set(slots41),
                         set(decode_y35a_page.EXP41_INSTRUMENTATION_SLOTS))
        slots42, reserved42 = contracts[exp42_key]
        self.assertEqual(tuple(reserved42), (0xC0,))
        self.assertEqual(tuple(slots42),
                         tuple(decode_y35a_page.EXP41_INSTRUMENTATION_SLOTS))
        slots43, reserved43 = contracts[exp43_key]
        self.assertEqual(tuple(reserved43), (0xC0,))
        self.assertEqual(tuple(slots43),
                         tuple(decode_y35a_page.EXP43_INSTRUMENTATION_SLOTS))
        self.assertNotEqual(exp43_key, exp42_key,
                            "exp43 prefix must never reuse the exp42 value")
        self.assertNotEqual(exp40_key, prefix,
                            "exp40 prefix must never reuse the 30B value")
        self.assertNotEqual(exp41_key, prefix,
                            "exp41 prefix must never reuse the 30B value")
        self.assertNotEqual(exp41_key, exp40_key,
                            "exp41 prefix must never reuse the exp40 value")
        self.assertNotEqual(exp42_key, exp41_key,
                            "exp42 prefix must never reuse the exp41 value")

    def test_red_control_mutated_slot_breaks_contract(self):
        text = patch_text()
        m = SLOT_WRITE.search(text)
        self.assertIsNotNone(m, "no slot write anchor found")
        bad = text[:m.start(1)] + "0xC2" + text[m.end(1):]
        found = {int(mm.group(1), 16) for mm in SLOT_WRITE.finditer(bad)}
        self.assertFalse(
            set(EXP30B_SLOTS) <= found
            and found - set(EXP30B_SLOTS) <= self.INHERITED_SLOT_WRITERS,
            "mutating a contract slot to 0xC2 must break the slot-set contract")

    def test_hack_marker_and_replacement_plan_present(self):
        text = patch_text()
        self.assertIn("HACK(Y35A-EXP30B)", text)
        self.assertIn("replacement", text.lower())

    def test_no_semicolon_asm_in_added_lines(self):
        hits = [l.strip() for l in added_lines(patch_text())
                if ASM_SEMICOLON.search(l)]
        self.assertEqual(hits, [], f"semicolon asm in exp30b patch: {hits}")

    def test_added_lines_are_observational_only(self):
        forbidden = re.compile(
            r"\b(panic|IOLog|printf|kalloc|kfree|IOMalloc|IOFree|OSSafeRelease|"
            r"lck_mtx_lock|lck_mtx_unlock|thread_block|assert_wait|msleep|wakeup|"
            r"IOSleep|delay|spin)\b")
        hits = []
        for l in added_lines(patch_text()):
            code = l.split("//", 1)[0]
            if code.strip().startswith(("*", "/*")):
                continue
            if forbidden.search(code):
                hits.append(l.strip())
        self.assertEqual(hits, [], f"non-observational code added: {hits}")

    def test_no_new_control_flow(self):
        """goto never added; return replaced one-for-one only (DEC bucket
        if/else inside the statement expression is observational branching
        and allowed; it must not change the expression's value)."""
        added, removed = [], []
        for l in patch_text().split("\n"):
            if l.startswith("+") and not l.startswith("+++"):
                added.append(l[1:])
            elif l.startswith("-") and not l.startswith("---"):
                removed.append(l[1:])
        added_code = strip_comments("\n".join(added))
        removed_code = strip_comments("\n".join(removed))
        hits = [l.strip() for l in added_code.split("\n")
                if re.search(r"\bgoto\b", l)]
        self.assertEqual(hits, [], f"goto added: {hits}")
        added_returns = sum(1 for l in added_code.split("\n")
                            if re.search(r"\breturn\b", l))
        removed_returns = sum(1 for l in removed_code.split("\n")
                              if re.search(r"\breturn\b", l))
        self.assertEqual(added_returns, removed_returns,
                         "return statements must be replaced one-for-one")

    def test_exit_slot_mrs_reads_are_standalone(self):
        """0xBF/0x25/0xC1 each read via their own single-instruction asm."""
        text = "\n".join(added_lines(patch_text()))
        for reg in ("cntp_cval_el0", "cntp_ctl_el0", "cntpct_el0"):
            hits = re.findall(
                r'__asm__\s+volatile\s*\(\s*"mrs %0, ' + reg + r'"', text)
            self.assertEqual(len(hits), 1,
                             f"{reg}: exactly one standalone mrs required")

    def test_bias_slots_add_one_in_value_expression(self):
        """0x25/0x87/0xBC/0xBD/0xC3 carry +1 bias; a bare store makes
        true-zero indistinguishable from missing (design §3 ruling 2;
        rev6.5: wait entry can precede the first rtclock tick, so a true
        zero baseline is legal and 0xC3 must be biased too)."""
        added = "\n".join(added_lines(patch_text()))
        code = strip_comments(added)
        for slot in ("0x25", "0x87", "0xC3"):
            calls = [m for m in slot_call(code, slot).finditer(code)]
            self.assertTrue(calls, f"{slot} write missing")
            for m in calls:
                tail = code[m.end():m.end() + 220]
                self.assertRegex(tail, r"\+\s*1",
                                 f"{slot} value expression must add 1")
        pd = [m for m in slot_call(code, "0x87").finditer(code)]
        self.assertTrue(any("past_deadline_timers" in
                            code[m.end():m.end() + 220] for m in pd),
                        "0x87 must mirror past_deadline_timers")

    def test_c4_copies_biased_c3_without_second_bias(self):
        """rev6.5: 0xC4 copies the already-biased y35a_win[0xC3]; adding
        another +1 would double-bias and break rate_window by one tick."""
        code = strip_comments("\n".join(added_lines(patch_text())))
        calls = list(slot_call(code, "0xC4").finditer(code))
        self.assertEqual(len(calls), 1,
                         "0xC4 is write-once: exactly one write call")
        seg = code[calls[0].end():calls[0].end() + 200]
        seg = seg.split(");", 1)[0]
        self.assertIn("0xC3", seg,
                      "0xC4 must copy the 0xC3 slot value")
        self.assertNotRegex(seg, r"\+\s*1",
                            "0xC4 must not add a second +1 to the "
                            "already-biased 0xC3 value")

    def test_rearm_arming_is_conditional_not_unconditional_one(self):
        """0xBC/0xBD arming must be read-check-zero-then-write-1; an
        unconditional =1 every tick erases armed-never-expired vs missing."""
        code = strip_comments("\n".join(added_lines(patch_text())))
        for slot in ("0xBC", "0xBD"):
            calls = list(slot_call(code, slot).finditer(code))
            self.assertGreaterEqual(len(calls), 2,
                                    f"{slot} needs arming + increment writes")
            arming = code[max(0, calls[0].start() - 260):
                          calls[0].end() + 320]
            self.assertRegex(arming, r"==\s*0",
                             f"{slot} arming must test the slot for zero")
            incr = code[calls[-1].end():calls[-1].end() + 320]
            self.assertRegex(incr, r"8ULL\s*\*\s*" + slot,
                             f"{slot} increment must read-modify-write "
                             "its own slot")

    def test_w_and_buckets_are_read_modify_write(self):
        code = strip_comments("\n".join(added_lines(patch_text())))
        for slot in ("0x4D", "0x83", "0x84", "0x85"):
            calls = list(slot_call(code, slot).finditer(code))
            self.assertTrue(calls, f"{slot} write missing")
            self.assertTrue(
                any(re.search(r"8ULL\s*\*\s*" + slot,
                              code[m.end():m.end() + 320]) for m in calls),
                f"{slot} must increment by reading its own slot back")

    def test_no_new_bare_panic_page_store(self):
        """All stores go through existing macro family; no second raw
        0xF000 store path may be added (guard bypass, F1)."""
        code = strip_comments("\n".join(added_lines(patch_text())))
        bad = [m.group(0) for m in re.finditer(
            r"\*\s*\(volatile[^;]*gPanicBase\s*\+\s*0xF000[^;]*=",
            code) if "8ULL" not in m.group(0)]
        self.assertEqual(
            bad, [],
            "every raw panic-page store must carry an 8ULL read-back "
            "term or macro guard, not a new guarded-store bypass")

    def test_be_samples_cdp_rtcpop_and_26_samples_deadline(self):
        code = strip_comments("\n".join(added_lines(patch_text())))
        be = list(slot_call(code, "0xBE").finditer(code))
        self.assertTrue(be)
        self.assertTrue(any("rtcPop" in code[m.end():m.end() + 200]
                            for m in be),
                        "0xBE must sample cdp->rtcPop")
        s26 = list(slot_call(code, "0x26").finditer(code))
        self.assertTrue(s26)
        self.assertTrue(any(re.search(r"\s*deadline\s*\)",
                                      code[m.end():m.end() + 80])
                            for m in s26),
                        "0x26 must sample the deadline variable, not decr")

    def test_bf_c1_same_instant_adjacent_mrs(self):
        code = strip_comments("\n".join(added_lines(patch_text())))
        bf = re.search(r'__asm__\s+volatile\s*\(\s*"mrs %0, cntp_cval_el0"',
                       code)
        c1 = re.search(r'__asm__\s+volatile\s*\(\s*"mrs %0, cntpct_el0"',
                       code)
        self.assertIsNotNone(bf)
        self.assertIsNotNone(c1)
        lo, hi = sorted((bf.end(), c1.start()))
        between = code[lo:hi]
        # asm output constraints ("=r") are not stores; strip them first
        between = between.replace('"=r"', '""')
        self.assertNotRegex(between, r"=\s*[^=]",
                            "no store between the paired CVAL/CNTPCT reads")
        # rev6.6: one standalone isb between the two reads kills
        # speculative-reorder skew of the same-instant pair
        isbs = re.findall(r'__asm__\s+volatile\s*\(\s*"isb"', between)
        self.assertEqual(len(isbs), 1,
                         "exactly one standalone isb statement between "
                         "the CVAL and CNTPCT reads")

    def test_past_deadline_extern_self_contained(self):
        self.assertIn("extern uint64_t past_deadline_timers",
                      patch_text(),
                      "timer_call.c has no header extern; patch carries it")


class ManifestBindingContract(unittest.TestCase):
    def test_patch_is_order_38_in_main_chain(self):
        manifest = json.loads(MAIN_MANIFEST.read_text())
        entry = [p for p in manifest["patches"]
                 if p["path"] ==
                 "patches/xnu/native-y35a-exp30b-instrumentation-v1.patch"]
        self.assertEqual(len(entry), 1)
        self.assertEqual(entry[0]["order"], 38)
        self.assertEqual(entry[0]["target_tree"], "xnu-source")
        self.assertEqual(entry[0]["sha256"],
                         hashlib.sha256(PATCH.read_bytes()).hexdigest())

    def test_main_chain_prefix_bytes_unchanged(self):
        """Orders 0..37 must equal the frozen 38-entry table (incl.
        minicrypto 36 and hfs 37 — the entries most at risk of drift)."""
        manifest = json.loads(MAIN_MANIFEST.read_text())
        main_prefix = [(p["order"], p["path"], p["sha256"])
                       for p in sorted(manifest["patches"],
                                       key=lambda p: p["order"])
                       if p["order"] <= 37]
        self.assertEqual(main_prefix, list(FROZEN_MAIN_CHAIN_PREFIX),
                         "orders 0..37 must be byte-identical to the "
                         "frozen pre-30b manifest (9046b72)")

    def test_variant_manifest_binds_same_patch_sha(self):
        variant = json.loads(VARIANT_MANIFEST.read_text())
        entry = [p for p in variant["patches"]
                 if p["path"] ==
                 "patches/xnu/native-y35a-exp30b-instrumentation-v1.patch"]
        self.assertEqual(len(entry), 1)
        self.assertEqual(entry[0]["order"], 36,
                         "experiment chain segment order is 36")
        self.assertEqual(entry[0]["sha256"],
                         hashlib.sha256(PATCH.read_bytes()).hexdigest(),
                         "cross-file sha anchor: variant == main == bytes")

    def test_variant_chain_is_pin_plus_observation_only(self):
        variant = json.loads(VARIANT_MANIFEST.read_text())
        paths = [p["path"] for p in variant["patches"]]
        self.assertNotIn("patches/xnu/native-y35a-minicrypto-v1.patch", paths)
        self.assertNotIn("patches/xnu/native-y35a-hfs-root-v1.patch", paths)
        self.assertEqual(len(variant["patches"]), 37,
                         "pin 36 entries + one observation patch")

    def test_variant_flags_take_pin_three(self):
        variant = json.loads(VARIANT_MANIFEST.read_text())
        flags = variant.get("build", {}).get("flags")
        self.assertEqual(flags, PIN_FLAGS,
                         "variant flags must be the pin three, never the "
                         "five-flag main chain (minicrypto/HFS absent)")

    def test_variant_provenance_hash_closure(self):
        variant = json.loads(VARIANT_MANIFEST.read_text())
        prov_path = ROOT / variant["source_provenance"]
        self.assertTrue(prov_path.is_file())
        self.assertEqual(variant["source_provenance_sha256"],
                         hashlib.sha256(prov_path.read_bytes()).hexdigest())
        prov = json.loads(prov_path.read_text())
        key = lambda p: {k: p.get(k) for k in
                         ("order", "target_tree", "path", "sha256")}
        self.assertEqual([key(p) for p in variant["patches"]],
                         [key(p) for p in prov["patches"]])

    def test_package_gates_admit_variant(self):
        sys.path.insert(0, str(ROOT / "scripts" / "ci"))
        import build_y35a_ci_package as package_ci
        rel = "ci/native-build-manifest.r208-exp30b-v1.json"
        self.assertIn(rel, package_ci.ALLOWED_NATIVE_MANIFESTS)
        self.assertIn(rel, package_ci.PACKAGE_SOURCE_FILES)
        self.assertIn("ci/native-source-provenance.r208-exp30b-v1.json",
                      package_ci.PACKAGE_SOURCE_FILES)

    def test_workflow_manifest_selection_admits_variant(self):
        """Third admission gate (audit P2): y35a-ci-package.yml 'Resolve
        native manifest selection' case list gates the validate job before
        the Python allowlist ever runs; the experiment path must have its
        own case arm, and unknown paths must still fall to exit 1."""
        wf = (ROOT / ".github/workflows/y35a-ci-package.yml").read_text()
        start = wf.index("Resolve native manifest selection")
        block = wf[start:wf.index("Resolve successful native run", start)]
        rel = "ci/native-build-manifest.r208-exp30b-v1.json"
        self.assertIn(f"{rel})\n", block,
                      "workflow case arm for the experiment manifest missing "
                      "(validate job would exit 1 before Python gates run)")
        self.assertIn(f"NATIVE_MANIFEST={rel} ;;", block)
        self.assertIn("exit 1 ;;", block,
                      "unknown-selection rejection arm must stay in place")


class CompositionContract(unittest.TestCase):
    """Apply the experiment chain (variant manifest) onto pinned sources."""

    @classmethod
    def setUpClass(cls):
        cls.xnu = Path(os.environ.get(
            "XNU_PINNED_SOURCE", "/Users/lingion_k/exp25-scratch/xnu"))
        probe = subprocess.run(
            ["git", "-C", str(cls.xnu), "cat-file", "-e",
             f"{XNU_COMMIT}:osfmk/arm/rtclock.c"], capture_output=True)
        if probe.returncode:
            raise unittest.SkipTest("pinned XNU tree unavailable (CI clones it)")
        if not VARIANT_MANIFEST.is_file():
            raise unittest.SkipTest("variant manifest not yet composed")

    def _compose(self, tmp: Path, include_30b: bool = True,
                 manifest_path: Path = VARIANT_MANIFEST) -> Path:
        manifest = json.loads(manifest_path.read_text())
        patches = sorted(
            (p for p in manifest["patches"]
             if p.get("target_tree") == "xnu-source"),
            key=lambda p: p["order"])
        if not include_30b:
            patches = [p for p in patches
                       if "exp30b-instrumentation" not in p["path"]]
        tree = tmp / "xnu"
        tree.mkdir(parents=True, exist_ok=True)
        subprocess.run(["git", "init", "-q", str(tree)], check=True)
        needed, created = set(), set()
        for p in patches:
            # hfs-root embeds non-UTF-8 bytes in comment payloads;
            # latin-1 is byte-preserving for the header scan, apply
            # below still reads raw bytes via git
            lines = (ROOT / p["path"]).read_text(
                encoding="latin-1").split("\n")
            prev = None
            for i, line in enumerate(lines):
                if line.startswith("--- "):
                    prev = line
                elif line.startswith("+++ b/") and prev is not None:
                    rel = line[6:]
                    hunk = lines[i + 1] if i + 1 < len(lines) else ""
                    if prev == "--- /dev/null" or hunk.startswith("@@ -0,0 "):
                        created.add(rel)
                    else:
                        needed.add(prev[6:])
                    prev = None
        needed -= created
        for rel in sorted(needed):
            result = subprocess.run(
                ["git", "-C", str(self.xnu), "show",
                 f"{XNU_COMMIT}:{rel}"], capture_output=True)
            if result.returncode:
                raise AssertionError(
                    f"pinned XNU missing {rel}: {result.stderr}")
            dst = tree / rel
            dst.parent.mkdir(parents=True, exist_ok=True)
            dst.write_bytes(result.stdout)
        for p in patches:
            # audit P2: verify every applied patch byte-matches its
            # manifest sha256 -- a drifted on-disk patch must fail here,
            # not silently compose a different tree.
            data = (ROOT / p["path"]).read_bytes()
            actual = hashlib.sha256(data).hexdigest()
            if actual != p["sha256"]:
                raise AssertionError(
                    f"patch {p['path']} sha256 {actual} != manifest "
                    f"{p['sha256']} (order {p['order']})")
            result = subprocess.run(
                ["git", "-C", str(tree), "apply", str(ROOT / p["path"])],
                capture_output=True, text=True)
            if result.returncode:
                raise AssertionError(
                    f"chain apply failed at order {p['order']}: "
                    f"{result.stderr}")
        return tree

    @staticmethod
    def _if_blocks(text: str) -> list[tuple[str, int, int]]:
        """audit P2: brace-domination helper. Returns (condition,
        body_start, body_end) for every if-statement block; a write is
        dominated by a guard only if it lies inside that guard's braces,
        not merely after the guard text."""
        blocks = []
        for m in re.finditer(r"\bif\s*\(", text):
            i = m.end() - 1
            depth = 0
            j = i
            while j < len(text):
                if text[j] == "(":
                    depth += 1
                elif text[j] == ")":
                    depth -= 1
                    if depth == 0:
                        break
                j += 1
            cond = text[i + 1:j]
            k = text.find("{", j)
            if k == -1:
                continue
            depth = 0
            for e in range(k, len(text)):
                if text[e] == "{":
                    depth += 1
                elif text[e] == "}":
                    depth -= 1
                    if depth == 0:
                        blocks.append((cond, k, e))
                        break
        return blocks

    @staticmethod
    def _function_body(source: str, signature: str) -> str:
        start = source.index(signature)
        i = source.index("{", start)
        depth = 0
        for j in range(i, len(source)):
            if source[j] == "{":
                depth += 1
            elif source[j] == "}":
                depth -= 1
                if depth == 0:
                    return source[i:j + 1]
        raise AssertionError(f"unbalanced braces after {signature}")

    def test_wait_entry_invalidate_update_publish_protocol(self):
        """rev6.7 (collaboration MINOR + storage-audit escalation absorbed):
        the wait entry runs FOUR stores in order:
          Y35A_TIMER_SLOT(0x88, 0)            -- invalidate the old window
          Y35A_TIMER_SLOT(0x4D, ... + 1)      -- W belongs to the new window
          Y35A_TIMER_SLOT(0xC3, 0x86 + 1)     -- new baseline
          Y35A_TIMER_SLOT(0x88, mach_absolute_time())  -- publish
        A tick between any pair of stores sees 0x88==0 (WINDOW samples
        nothing) or the complete old window; it never pairs a new
        baseline with an old start or vice versa. A plain 0xC3/0x88 swap
        does NOT close the race: a tick between the publish and 0xC3
        still copies the old baseline into write-once 0x69/0xC4 with the
        new window start, inflating rate_window undetectably."""
        with tempfile.TemporaryDirectory(prefix="exp30b-compose-") as td:
            tree = self._compose(Path(td))
            src = (tree / "osfmk/kern/locks.c").read_text()
            # line-anchored: the first textual hit of the signature is a
            # comment mention at locks.c:111, not the definition at :986
            body = self._function_body(src, "\nlck_mtx_sleep_deadline(")
            inv = body.index("Y35A_TIMER_SLOT(0x88, 0)")
            # rev6.9: timestamp sampled BEFORE the invalidate store, so the
            # published start is never later than the baseline sampling
            # instant -- preemption between stores can only shrink the
            # measured window (safe under-count), never inflate it.
            ts = re.search(r"uint64_t\s+y35a_wait_start\s*=\s*"
                           r"mach_absolute_time\(\)", body)
            self.assertIsNotNone(ts,
                                 "rev6.9: timestamp must be captured into "
                                 "y35a_wait_start before the protocol")
            self.assertLess(ts.start(), inv,
                            "rev6.9: timestamp sample BEFORE invalidate -- "
                            "start no later than baseline, skew direction "
                            "safe under preemption (IRQs enabled in the "
                            "wait-entry mutex context)")
            self.assertIn("Y35A_TIMER_SLOT(0x88, y35a_wait_start)", body,
                          "rev6.9: publish must store the pre-sampled "
                          "timestamp, not a fresh mach_absolute_time()")
            hits = call_positions(body, "0x4D")
            self.assertTrue(hits, "0x4D must go through Y35A_TIMER_SLOT")
            self.assertLess(inv, hits[0],
                            "rev6.7: invalidate BEFORE the W increment")
            c3 = call_positions(body, "0xC3")
            self.assertTrue(c3, "0xC3 baseline write missing")
            self.assertLess(hits[0], c3[0],
                            "rev6.3 invariant kept: W before the baseline")
            pub = body.index("Y35A_TIMER_SLOT(0x88, y35a_wait_start)")
            self.assertLess(c3[0], pub,
                            "rev6.7: publish AFTER the baseline -- a tick "
                            "between any stores sees 0x88==0 or the complete "
                            "old window, never a torn pairing")
            tail = body[c3[0]:c3[0] + 260]
            self.assertIn("0x86", tail,
                          "0xC3 must read back the 0x86 tick count")
            macro = src[src.index("#define Y35A_TIMER_SLOT"):]
            macro = macro[:macro.index("#define Y35A_SYSREG_PROBE")]
            for cond in ("y35a_wait_probe_armed != 0",
                         "y35a_iolock_sleep_active != 0",
                         "current_thread() == y35a_wait_probe_thread",
                         "gPanicBase != 0"):
                self.assertIn(cond, macro,
                              f"guard condition lost: {cond}")
            self.assertEqual(
                src.count("#define Y35A_TIMER_SLOT(v, value) do { \\\n"
                          "\tif (y35a_wait_probe_armed"), 1,
                "the four-condition guarded macro must be the single "
                "definition, unmodified")
            # audit P2: exactly-once + adjacency + uniqueness, scanned on
            # comment-stripped code so HACK prose can neither satisfy nor
            # break the assertions.
            code = strip_comments(body)
            inv_c = code.index("Y35A_TIMER_SLOT(0x88, 0)")
            pub_c = code.index("Y35A_TIMER_SLOT(0x88, y35a_wait_start)")
            self.assertEqual(
                code.count("Y35A_TIMER_SLOT(0x88, 0)"), 1,
                "exactly one invalidate store in the wait entry")
            self.assertEqual(
                code.count("Y35A_TIMER_SLOT(0x88, y35a_wait_start)"), 1,
                "exactly one publish store in the wait entry")
            for slot in ("0x4D", "0xC3"):
                self.assertEqual(
                    len(call_positions(code, slot)), 1,
                    f"{slot}: exactly one store in the wait entry")
            w_c = call_positions(code, "0x4D")[0]
            c3_c = call_positions(code, "0xC3")[0]
            protocol = code[inv_c:pub_c]
            others = [m for m in re.finditer(
                r"Y35A_TIMER_SLOT\s*\(\s*(0x[0-9A-Fa-f]+)\s*,", protocol)
                if m.group(1) not in ("0x88", "0x4D", "0xC3")]
            self.assertEqual(
                others, [],
                "the four protocol stores must be adjacent: no other "
                "Y35A_TIMER_SLOT call between invalidate and publish")
            self.assertLess(inv_c, w_c)
            self.assertLess(w_c, c3_c)
            self.assertLess(c3_c, pub_c)

    def test_tick_precedes_window_snapshot_value_nonzero(self):
        """Rebuttal lemma (audit zero-tick rewrite P1, refuted): inside
        rtclock_intr, Y35A_RTC_TICK() runs BEFORE Y35A_EXP30_WINDOW(),
        so the triggering tick has already incremented 0x86 and any
        written 0x69/0x6A snapshot is >= 1. The sentinel 0 and the legal
        snapshot value domain are disjoint; the write-once guard can
        never re-fire. If this order is ever changed the lemma dies and
        the design must be re-adjudicated."""
        with tempfile.TemporaryDirectory(prefix="exp30b-compose-") as td:
            tree = self._compose(Path(td))
            src = (tree / "osfmk/arm/rtclock.c").read_text()
            body = self._function_body(
                src, "rtclock_intr(__unused unsigned int is_user_context)")
            tick = body.index("Y35A_RTC_TICK()")
            window = body.index("Y35A_EXP30_WINDOW()")
            self.assertLess(tick, window,
                            "TICK must precede WINDOW: snapshot values "
                            "are >= 1, sentinel/value domains disjoint")
            self.assertEqual(body.count("Y35A_EXP30_WINDOW()"), 1,
                             "exactly one WINDOW call site")

    def test_chain_unique_writer_of_snapshot_slots(self):
        """Rebuttal lemma second premise: across the whole main chain,
        the ONLY writer of 0x69/0x6A is the WINDOW macro (exp-30 patch);
        exp30b adds companions inside the same branches, never a second
        0x69/0x6A store. minicrypto/hfs hex tables are data, not slot
        writes -- scan write-call shapes only."""
        manifest = json.loads(MAIN_MANIFEST.read_text())
        writers = []
        for p in sorted((p for p in manifest["patches"]
                         if p.get("target_tree") == "xnu-source"),
                        key=lambda p: p["order"]):
            # hfs-root embeds non-UTF-8 payload bytes; latin-1 is
            # byte-preserving and slot write shapes are pure ASCII
            text = "\n".join(added_lines(
                (ROOT / p["path"]).read_text(encoding="latin-1")))
            code = strip_comments(text)
            for slot in ("0x69", "0x6A"):
                for m in slot_call(code, slot).finditer(code):
                    writers.append((p["path"], slot, m.start()))
        by_slot = {}
        for path, slot, _ in writers:
            by_slot.setdefault(slot, []).append(path)
        for slot in ("0x69", "0x6A"):
            self.assertEqual(
                len(by_slot.get(slot, [])), 1,
                f"{slot} must have exactly one writer in the chain, "
                f"got {by_slot.get(slot)}")
            self.assertIn("exp30-instrumentation", by_slot[slot][0],
                          f"{slot} writer must be the exp-30 WINDOW macro")

    def test_window_companion_slots_in_branches(self):
        with tempfile.TemporaryDirectory(prefix="exp30b-compose-") as td:
            tree = self._compose(Path(td))
            src = strip_comments(
                (tree / "osfmk/arm/rtclock.c").read_text())
            blocks = self._if_blocks(src)
            b69 = [(c, s, e) for c, s, e in blocks
                   if re.search(r"y35a_win\[0x69\]\s*==\s*0", c)]
            b6a = [(c, s, e) for c, s, e in blocks
                   if re.search(r"y35a_win\[0x6A\]\s*==\s*0", c)]
            self.assertEqual(len(b69), 1, "one 0x69 write-once guard block")
            self.assertEqual(len(b6a), 1, "one 0x6A write-once guard block")
            for slot, block in (("0x4E", b69[0]), ("0x4F", b6a[0])):
                hits = call_positions(src, slot)
                self.assertEqual(len(hits), 1,
                                 f"{slot}: exactly one write")
                self.assertTrue(
                    block[1] < hits[0] < block[2],
                    f"{slot} must lie inside the guard's braces "
                    "(audit P2: position-after is not domination)")

    def test_c4_in_69_write_once_branch_reads_c3(self):
        """rev6.4/6.5: 0xC4 sits inside the same write-once branch as the
        0x69 snapshot (before the 0x6A branch), copying y35a_win[0xC3];
        cross-window mismatch is impossible by construction."""
        with tempfile.TemporaryDirectory(prefix="exp30b-compose-") as td:
            tree = self._compose(Path(td))
            src = (tree / "osfmk/arm/rtclock.c").read_text()
            i69 = src.index("Y35A_RTC_SLOT(0x69,")
            i6a = src.index("Y35A_RTC_SLOT(0x6A,")
            c4 = call_positions(src, "0xC4")
            self.assertEqual(len(c4), 1, "0xC4 must be written exactly once")
            self.assertLess(i69, c4[0],
                            "0xC4 follows the 0x69 write in the same branch")
            blocks = self._if_blocks(strip_comments(src))
            b69 = [(s, e) for c, s, e in blocks
                   if re.search(r"y35a_win\[0x69\]\s*==\s*0", c)]
            self.assertEqual(len(b69), 1, "one 0x69 write-once guard block")
            code = strip_comments(src)
            c4c = call_positions(code, "0xC4")[0]
            self.assertTrue(
                b69[0][0] < c4c < b69[0][1],
                "0xC4 must lie inside the 0x69 guard's braces "
                "(audit P2: brace domination, not text position)")
            seg = src[c4[0]:c4[0] + 240].split(");", 1)[0]
            self.assertIn("0xC3", seg,
                          "0xC4 value must read y35a_win[0xC3]")

    def test_dec_buckets_after_6b_in_macro(self):
        with tempfile.TemporaryDirectory(prefix="exp30b-compose-") as td:
            tree = self._compose(Path(td))
            src = (tree / "osfmk/arm/rtclock.c").read_text()
            i6b = src.index("Y35A_RTC_SLOT(0x6B,")
            for slot in ("0x83", "0x84", "0x85"):
                hits = [h for h in call_positions(src, slot) if h > i6b]
                self.assertTrue(hits, f"{slot} bucket write missing")
            window = strip_comments(src[i6b:i6b + 1600])
            for cond in (r"==\s*0xA", r"<\s*1920", r">=\s*1920"):
                self.assertRegex(window, cond,
                                 f"bucket condition missing: {cond}")
            macro = src[src.index("#define Y35A_EXP30_DEC"):]
            macro = macro[:macro.index("\n\n")]
            tail = strip_comments(macro).rstrip()
            self.assertRegex(tail, r"y35a_dec;\s*\}\s*\)\s*$",
                             "DEC statement-expression must still evaluate "
                             "to its argument")

    def test_exit_slots_after_timer_intr_call(self):
        with tempfile.TemporaryDirectory(prefix="exp30b-compose-") as td:
            tree = self._compose(Path(td))
            src = (tree / "osfmk/arm/rtclock.c").read_text()
            body = self._function_body(
                src, "rtclock_intr(__unused unsigned int is_user_context)")
            call = body.index("timer_intr(user_mode, pc);")
            for slot in EXIT_SLOTS:
                # patch text uses upper-case hex literals (0xBE); hex()
                # yields lower case and would never match -- format 0x%02X
                label = f"0x{slot:02X}"
                hits = call_positions(body, label)
                self.assertTrue(hits, f"exit slot {label} write missing")
                self.assertTrue(any(h > call for h in hits),
                                f"{label} must sample AFTER timer_intr")
            tick = body.index("Y35A_RTC_TICK()")
            w8e = body.index("Y35A_RTC_SLOT(0x8E,")
            self.assertLess(tick, call)
            self.assertLess(w8e, call, "entry anchors stay at entry")
            ref = self._compose(Path(td) / "without", include_30b=False)
            ref_body = self._function_body(
                (ref / "osfmk/arm/rtclock.c").read_text(),
                "rtclock_intr(__unused unsigned int is_user_context)")
            for anchor in ("Y35A_RTC_TICK()", "Y35A_RTC_SLOT(0x8E,"):
                def line_of(b, a):
                    i = b.index(a)
                    return b[b.rfind("\n", 0, i) + 1:b.index("\n", i)]
                self.assertEqual(line_of(body, anchor),
                                 line_of(ref_body, anchor),
                                 f"entry anchor line changed: {anchor}")

    def test_rearm_counts_arm_at_entry_increment_in_branches(self):
        with tempfile.TemporaryDirectory(prefix="exp30b-compose-") as td:
            tree = self._compose(Path(td))
            src = (tree / "osfmk/arm/arm_timer.c").read_text()
            body = self._function_body(src, "timer_intr(")
            queue = body.index("timer_queue_expire(&mytimer->queue")
            quantum = body.index("quantum_timer_expire(abstime)")
            code = strip_comments(body)
            blocks = self._if_blocks(code)
            qcall = code.index("timer_queue_expire(&mytimer->queue")
            ncall = code.index("quantum_timer_expire(abstime)")
            qblocks = [(s, e) for c, s, e in blocks if s < qcall < e]
            nblocks = [(s, e) for c, s, e in blocks if s < ncall < e]
            self.assertTrue(qblocks and nblocks,
                            "expire calls must sit inside if blocks")
            qb = min(qblocks, key=lambda se: se[1] - se[0])
            nb = min(nblocks, key=lambda se: se[1] - se[0])
            bc = call_positions(code, "0xBC")
            bd = call_positions(code, "0xBD")
            self.assertEqual(len(bc), 2, "0xBC: arming + increment")
            self.assertEqual(len(bd), 2, "0xBD: arming + increment")
            qc = code.index("timer_queue_expire(&mytimer->queue")
            self.assertTrue(any(h < qc for h in bc),
                            "0xBC arming must precede the expire branches")
            self.assertTrue(any(qb[0] < h < qb[1] for h in bc),
                            "0xBC increment inside the queue-expire "
                            "branch braces (audit P2)")
            self.assertTrue(any(h < qc for h in bd),
                            "0xBD arming must precede the expire branches")
            self.assertTrue(any(nb[0] < h < nb[1] for h in bd),
                            "0xBD increment inside the quantum-expire "
                            "branch braces (audit P2)")

    def test_26_after_setpop_call(self):
        with tempfile.TemporaryDirectory(prefix="exp30b-compose-") as td:
            tree = self._compose(Path(td))
            src = (tree / "osfmk/arm/arm_timer.c").read_text()
            body = self._function_body(src, "timer_resync_deadlines(void)")
            call = body.index("decr = setPop(deadline);")
            hits = [h for h in call_positions(body, "0x26") if h > call]
            self.assertTrue(hits, "0x26 write must follow the setPop call")

    def test_neighbor_lck_mtx_sleep_body_untouched(self):
        """F8 (test review): locks.c hosts two wait implementations; the
        patch must touch only lck_mtx_sleep_deadline. The neighbor
        lck_mtx_sleep body must be byte-identical to the no-30b tree."""
        with tempfile.TemporaryDirectory(prefix="exp30b-compose-") as td:
            base = Path(td)
            tree = self._compose(base / "with")
            ref = self._compose(base / "without", include_30b=False)
            def neighbor_body(root):
                src = (root / "osfmk/kern/locks.c").read_text()
                start = src.index("\nlck_mtx_sleep(") + 1
                return self._function_body(src[start:], "lck_mtx_sleep(")
            self.assertEqual(neighbor_body(tree), neighbor_body(ref),
                             "lck_mtx_sleep (non-deadline) body must be "
                             "byte-identical with and without the patch")

    def test_variant_and_main_chain_hosts_byte_equal(self):
        """Test-review omission: after applying the same observation patch,
        the three host files must be byte-equal between the experiment
        chain (pin 0..35 + 30b at 36) and the main chain (0..37 + 30b at
        38); minicrypto/hfs touch conf/files, never these hosts. Guards
        against manifest-variant drift."""
        with tempfile.TemporaryDirectory(prefix="exp30b-compose-") as td:
            base = Path(td)
            variant_tree = self._compose(base / "variant")
            main_tree = self._compose(base / "main",
                                      manifest_path=MAIN_MANIFEST)
            for rel in sorted(TOUCHED_FILES):
                vf, mf = variant_tree / rel, main_tree / rel
                # D6 (协作 58622): a host untouched by BOTH chains is never
                # staged on either side -- both-absent means the chains'
                # net effect on the host is identical (zero writes) and
                # passes trivially; one-side-absent still fails. Keeps the
                # test reproducible on any committed state, including one
                # where the main manifest has no order-38 entry yet.
                if not vf.is_file() and not mf.is_file():
                    continue
                self.assertTrue(vf.is_file() and mf.is_file(),
                                f"{rel} staged on only one side of the "
                                "variant/main chain pair")
                self.assertEqual(
                    vf.read_bytes(), mf.read_bytes(),
                    f"{rel} differs between variant and main chain")

    def test_red_control_chain_without_30b_lacks_slots(self):
        with tempfile.TemporaryDirectory(prefix="exp30b-red-") as td:
            tree = self._compose(Path(td), include_30b=False)
            for rel in TOUCHED_FILES:
                f = tree / rel
                # a host untouched by the no-30b chain is never staged;
                # absent file == zero writes, which is exactly the claim
                src = f.read_text() if f.is_file() else ""
                for slot in EXP30B_SLOTS:
                    label = f"0x{slot:02X}"
                    self.assertIsNone(
                        SLOT_WRITE.search(
                            "\n".join(l for l in src.split("\n")
                                      if f"({label}" in l
                                      or f"({label.lower()}" in l)),
                        f"{rel} must not write {label} without the patch")


if __name__ == "__main__":
    unittest.main()