"""M7 v59: the v58 chain (103 patches, orders 0..102) is unchanged, byte for
byte and in the same order, and order 103 adds
patches/xnu/native-y35a-cur-bt-v59.patch.

v58 measured the frame that still reaches the driver empty: layers=0
valid=00000000 mask=00000001 why=2. The last kernel-side question is whether
IOMFBDisplay::use_assembly_surface() (0x185493178) is TRUE, because
current_page_surface() (0x1854931e0) uses it to decide whether the page
surface slot survives (0x185493228-0x185493240: TRUE keeps the slot, FALSE
unrefs it and stores zero). v59 prints the fields that boolean is computed
from and nothing else:

  y35a_asm:  d449 + bit7, d992, d994, the 48-bit pair d1540/d1544 with
             bit 20, the inline Display::Mode at +432 with its kind field
             (mode >> 57) & 0xF, the +416 word with bit 3, and the +448
             word with bit 15, which is +449 bit 7 read a second way.
  y35a_page: the current and previous page index (+596, +600), the page
             object at display + 624 + 48 * idx, and both surface slots
             (+40 and +32) when the page object exists.

The probe never calls use_assembly_surface(): it is a QuartzCore C++ member
that needs a live vptr, so the kernel prints raw words and the branch is
decided from the disassembly by scripts/y35a/decode_y35a_asm.py.

Two renames land with it, both in the same patch:

  y35a_gate   lh -> host   the field reads Context+296, which is the
                           LayerHost pointer, not a layer handle. The value
                           and the position are unchanged.
  y35a_swpx   disp1b0 -> dmode, and d992 d994 d449 d1540 d1544 are appended.
                           The format prefix through d25c=0x%x is untouched,
                           so every earlier consumer keeps matching.

decoder: v59 needs no change to scripts/y35a/decode_y35a_page.py, which
decodes RAM page slots and never parsed probe lines. The branch decoder is
the new scripts/y35a/decode_y35a_asm.py, and it reads both namings (dmode or
the old disp1b0, host or the old lh) so a pre-v59 capture still decodes.

Stage 2 is "UniXNU native build"; the downloaded kernel is pinned by run id
and sha256 once CI finishes, and must carry the y35a_asm: and y35a_page:
lines plus dmode= on y35a_swpx: and host= on y35a_gate:.
"""
import json
import re
import subprocess
import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts" / "y35a"))
sys.path.insert(0, str(ROOT / "scripts" / "ci"))

V58 = ROOT / "ci/native-build-manifest.r208-ios12-bringup-v58.json"
V58P = ROOT / "ci/native-source-provenance.r208-ios12-bringup-v58.json"
PATCH = ROOT / "patches/xnu/native-y35a-cur-bt-v59.patch"
DECODER = ROOT / "scripts/y35a/decode_y35a_asm.py"
SERIES_PREV = "patches/xnu/native-y35a-gate-v2.patch"


def _added(patch_text):
    return "\n".join(ln for ln in patch_text.splitlines()
                     if ln.startswith("+") and not ln.startswith("+++"))


def _removed(patch_text):
    return "\n".join(ln for ln in patch_text.splitlines()
                     if ln.startswith("-") and not ln.startswith("---"))


def test_v58_chain_is_unchanged():
    for rel in ("ci/native-build-manifest.r208-ios12-bringup-v58.json",
                "ci/native-source-provenance.r208-ios12-bringup-v58.json"):
        r = subprocess.run(["git", "diff", "--quiet", "HEAD", "--", rel],
                           cwd=ROOT)
        assert r.returncode == 0, rel


def test_v58_series_ends_with_the_gate_patch():
    """v59 stacks on the chain, so the last patch of the v58 series must be
    the one v59's hunk context was generated against."""
    m = json.loads(V58.read_text())
    last = max(m["patches"], key=lambda e: e["order"])
    assert last["path"] == SERIES_PREV, last


def test_patch_reads_the_gate_fields_and_only_those():
    added = _added(PATCH.read_text())
    reads = [
        ("y35a_disp + 0x1c1ULL", "y35a_d449"),
        ("y35a_disp + 0x3e0ULL", "y35a_d992"),
        ("y35a_disp + 0x3e2ULL", "y35a_d994"),
        ("y35a_disp + 0x608ULL", "y35a_d1544"),
        ("y35a_disp + 0x258ULL", "y35a_d600"),
        ("y35a_disp + 0x270ULL +", "y35a_page"),
        ("y35a_page + 40ULL", "y35a_s40"),
        ("y35a_page + 32ULL", "y35a_s32"),
    ]
    for addr, dst in reads:
        assert f"y35a_cbt_read({addr}" in added, addr
        assert f"&{dst}," in added, dst
    # the three byte loads are byte wide: a 4-byte read of +449 would drag
    # +452 in, and a 4-byte read of +1544 would drag +1546 into the pair.
    assert "uint8_t y35a_d449 = 0, y35a_d992 = 0, y35a_d994 = 0;" in added
    assert "uint16_t y35a_d1544 = 0;" in added
    assert "uint64_t y35a_dmode = 0" in added
    # the pair is merged the way 0x185493198 bfi does it: +1544 is the high
    # half, so bit 20 of the gate is bit 20 of the low word.
    assert "y35a_g1540 = ((uint64_t)y35a_d1544 << 32) |" in added
    assert "y35a_g1540b20 = (uint32_t)((y35a_g1540 >> 20) & 1ULL);" in added
    assert "y35a_a_mode = (uint32_t)(((uint32_t)y35a_dmode >> 25) & 0xfU);" in added


def test_patch_does_not_call_into_quartzcore():
    """The names may appear in comments; no added statement may call them.
    A kernel-side call would need a live vptr for this or any other C++
    member of IOMFBDisplay, so the probe prints raw words instead."""
    text = PATCH.read_text()
    code = [ln for ln in text.splitlines()
            if ln.startswith("+") and not ln.lstrip("+\t ").startswith("*")]
    for ln in code:
        for name in ("use_assembly_surface", "needs_passthrough",
                     "has_hdr_clone"):
            assert f"{name}(" not in ln, ln
    assert "0x185493178" not in text


def test_patch_renames_both_fields():
    added, removed = _added(PATCH.read_text()), _removed(PATCH.read_text())
    assert "dmode=0x%llx" in added and "disp1b0=0x%llx" in removed
    assert "host=0x%llx" in added and "lh=0x%llx" in removed
    assert "y35a_disp1b0" in removed
    # the value read is the same word; only the name moves.
    assert "y35a_disp + 0x1b0ULL, &y35a_dmode" in added
    # nothing else in the gate line moves: the rest of the format is context.
    assert "\"lh=0x%llx g5=0x%x pid=%u p172=0x%x p176=0x%x\\n\"," in PATCH.read_text()
    assert "d254=%u d450=0x%x d604=0x%x d1a0=0x%x d608=0x%x d2fc=0x%x" in added


def test_patch_prints_the_two_new_lines():
    text = PATCH.read_text()
    assert ('"y35a_asm: swap=%u why=%u d449=0x%x b7=%u d992=%u b1=%u d994=%u b1=%u "' in text)
    assert ('"d1540=0x%x d1544=0x%x g1540=0x%llx b20=%u dmode=0x%llx m57=%x "' in text)
    assert ('"d416=0x%x b3=%u d448=0x%x b15=%u\\n",' in text)
    assert ('"y35a_page: swap=%u why=%u idx=%u pidx=%u page=0x%llx ok=%u "' in text)
    assert ('"s40=0x%llx s32=0x%llx\\n",' in text)


def test_patch_applies_cleanly_to_the_v58_chain(tmp_path):
    """Apply the whole v58 chain to a fresh xnu-4903.270.47 checkout, then
    v59 on top. The tree is optional (the source volume is not always
    mounted), but when it is present the apply must be clean and leave no
    reject file."""
    src = Path("/Users/lingion_k/unixnu-offline-scratch/v59-prep/xnu")
    if not src.is_dir():
        pytest.skip("v58 chain tree not present")
    r = subprocess.run(["git", "apply", "--check", str(PATCH)],
                       cwd=src, capture_output=True, text=True)
    assert r.returncode == 0, r.stderr


def test_patch_is_a_single_file_hunk():
    text = PATCH.read_text()
    assert text.count("diff --git ") == 1
    assert "a/osfmk/kern/kern_stackshot.c" in text
    assert not re.search(r"^\+\+\+ b/(?!osfmk/kern/kern_stackshot\.c)", text, re.M)


# ---------------------------------------------------------------------------
# decoder: the branch arithmetic must follow the disassembly, not a guess
# ---------------------------------------------------------------------------
import decode_y35a_asm as dec  # noqa: E402

MODE_6 = (6 << 57)


def _asm(**kw):
    r = dict(swap=1, why=2, d449="0x0", b7=0, d992=0, d994=0,
             d1540="0x0", d1544="0x0", g1540="0x0", b20=0,
             dmode=f"0x{MODE_6:x}", m57="6", d416="0x0", b3=0,
             d448="0x0", b15=0)
    r.update(kw)
    return r


def test_gate1_needs_both_bit7_and_bit20():
    # 0x18549318c and 0x18549319c are two separate branches; either one
    # falls through, so both must hold for TRUE-G1.
    assert dec.verdict(_asm(b7=1, b20=1, d1540="0x100000"))[0] == "TRUE-G1"
    assert dec.verdict(_asm(b7=1, b20=0))[0] != "TRUE-G1"
    assert dec.verdict(_asm(b7=0, b20=1))[0] != "TRUE-G1"


def test_gate2_is_exactly_two():
    assert dec.verdict(_asm(d992=2))[0] == "TRUE-G2"
    for v in (0, 1, 3, 255):
        assert dec.verdict(_asm(d992=v))[0] != "TRUE-G2", v


def test_passthrough_mode_unset_returns_zero():
    # 0x1852ca938 add x9, x8, #1 ; cmp x9, #2 ; b.lo -> 0, and +1 of -1 is 0.
    ok, why = dec.needs_passthrough(0xFFFFFFFFFFFFFFFF, 0)
    assert ok is None and "-1" in why
    ok, why = dec.needs_passthrough(0xFFFFFFFFFFFFFFFE, 0)   # -2
    assert ok is None


def test_passthrough_mode_kind_range_is_6_to_13():
    # 0x1852ca944 ubfx x8, x8, #57, #4 ; sub w8, w8, #6 ; cmp w8, #7 ;
    # b.hi -> 0, so kinds 6..13 continue and everything else returns 0.  The
    # subtract is 32-bit, so kinds 0..5 wrap and b.hi takes them too; that
    # wrap is the case a plain Python "kind - 6 > 7" gets wrong.
    for kind in range(16):
        ok, _ = dec.needs_passthrough(kind << 57, 0)
        if 6 <= kind <= 13:
            assert ok is True, kind
        else:
            assert ok is None, kind


def test_passthrough_tests_bit_37_of_the_pair():
    # 0x1852ca960 tst x9, #0x2000000000 ; cset w0, eq: TRUE when clear.
    assert dec.needs_passthrough(MODE_6, 1 << 37)[0] is False
    assert dec.needs_passthrough(MODE_6, 0)[0] is True
    # bit 20 of +1540 is NOT what needs_passthrough looks at; the two
    # halves of the pair are independent.
    assert dec.needs_passthrough(MODE_6, 1 << 20)[0] is True


def test_false_when_all_three_inputs_say_no_and_the_clone_bit_is_clear():
    # 0x1853470d4 ldr w8, [x0, #416] ; tbz w8, #3 -> mov w0, #0, so a clear
    # bit 3 settles the whole question even after all three short-circuits.
    r = _asm(b7=0, b20=0, d992=0, dmode="0xffffffffffffffff", b3=0)
    assert dec.verdict(r)[0] == "FALSE"


def test_a_set_clone_bit_leaves_the_answer_to_the_clone_chain():
    # The v58 capture read +416 (d1a0) as 0x40, so bit 3 is clear there and
    # the verdict is FALSE. This case is the other way round: bit 3 set (the
    # value 0x3f of the OGL context in emit_shadow_path, 0x185429f60, has
    # bit 3 clear too, so 0x40 is the only Display value seen so far) means
    # the gate falls into has_hdr_clone's walk over Display+32 and v59's
    # fields do not settle it. The decoder says so instead of guessing.
    r = _asm(b7=0, b20=0, d992=0, dmode="0xffffffffffffffff", b3=1,
             d416="0x48")
    assert dec.verdict(r)[0] == "UNKNOWN-HDR"


def test_report_parses_the_v59_lines_and_says_false(capsys):
    """The v58 capture, filled with what v59 would print for it: +448
    (d1c0) 0x540100 so +449 bit7 = 0, +992 0, +1540 0x81001 (d604) so bit20
    = 0, Mode -1, and +416 (d1a0) 0x40 so bit3 = 0.
    """
    lines = [
        "y35a_asm: swap=6 why=2 d449=0x0 b7=0 d992=0 b1=0 d994=0 b1=0 "
        "d1540=0x81001 d1544=0x0 g1540=0x81001 b20=0 "
        "dmode=0xffffffffffffffff m57=f d416=0x40 b3=0 d448=0x540100 b15=0",
        "y35a_page: swap=6 why=2 idx=1 pidx=0 page=0x101b03550 ok=1 "
        "s40=0x0 s32=0x0",
        "y35a_swpx: swap=6 why=2 srv108=0x10 srvb0=0x3 ctxn=3 updb8=0x10 "
        "updc0=0x0 upd10=0x5a01401 upd20=0x1 upd210=0x7f800000 upd218=0xa40808 "
        "dmode=0xffffffffffffffff d1c0=0x540100 d254=1 d450=0x3f800000 "
        "d604=0x81001 d1a0=0x40 d608=0x0 d2fc=0x0 d25c=0x3 "
        "d992=0 d994=0 d449=0x0 d1540=0x81001 d1544=0x0",
        "y35a_gate: ci=0 fl=0x420003 set=0x101b76ac0 lid=15 rh=0x101b76520 "
        "host=0x0 g5=0xbf800000 pid=36 p172=0x0 p176=0x3203",
    ]
    assert dec.report(lines) == 0
    out = capsys.readouterr().out
    assert "FALSE: 1 line(s)" in out
    assert "naming: dmode" in out
    # d1540 0x81001 fails the ctor check (0x9004 is the only field the ctor
    # sets unconditionally), so the bit21 and bit6 notes derived from it are
    # suppressed rather than printed off an untrusted word.
    assert "+1540 0x81001 misses 0x8004 of 0x9004" in out
    assert "the bit6 and bit21 notes are skipped" in out
    assert "+1540 bit21 clear" not in out
    assert "both slots empty on swap(s) [6]" in out
    assert "use_assembly_surface is FALSE" in out
    assert "+416 bit3 clear: has_hdr_clone returns 0 early" in out


def test_report_reads_a_pre_v59_capture_by_the_old_names(capsys):
    lines = [
        "y35a_asm: swap=3 why=0 d449=0x80 b7=1 d992=1 b1=0 d994=1 b1=0 "
        "d1540=0x100000 d1544=0x0 g1540=0x100000 b20=1 dmode=0x0 m57=0 "
        "d416=0x8 b3=1 d448=0x8000 b15=1",
        "y35a_swpx: swap=3 why=0 srv108=0x10 disp1b0=0x0 d1c0=0x0 d254=0 "
        "d450=0x0 d604=0x100000 d1a0=0x0 d608=0x0",
        "y35a_gate: ci=1 fl=0x0 set=0x0 lid=15 rh=0x1 lh=0x0 g5=0x0 pid=35",
    ]
    assert dec.report(lines) == 0
    out = capsys.readouterr().out
    assert "naming: disp1b0" in out
    assert "TRUE-G1" in out


def test_bit21_is_reported_independently_of_bit3(capsys):
    # +416 bit3 lands in +1540 bit6, not bit21 (0x185488184 lsl #3;
    # 0x185488188 and #0x40), so bit21 comes only from the captured word.
    lines = [
        "y35a_asm: swap=2 why=2 d449=0x0 b7=0 d992=0 b1=0 d994=0 b1=0 "
        "d1540=0x3fcee d1544=0x0 g1540=0x3fcee b20=0 "
        "dmode=0xffffffffffffffff m57=f d416=0x48 b3=1 d448=0x0 b15=0",
    ]
    assert dec.report(lines) == 0
    out = capsys.readouterr().out
    assert "UNKNOWN-HDR" in out
    assert "+1540 bit21 clear" in out
    assert "+416 bit3 clear" not in out

    # +1540 bit6 must carry the +416 bit3 mirror (0x185488184-0x18548819c),
    # so a consistent word is 0x40 (bit6) | 0x200000 (bit21).
    lines[0] = lines[0].replace("d1540=0x3fcee", "d1540=0x23fcee").replace(
        "g1540=0x3fcee", "g1540=0x23fcee")
    assert dec.report(lines) == 0
    out = capsys.readouterr().out
    assert "swap=2: consistent" in out

    # and a word whose bit6 disagrees with +416 bit3 is called out
    lines[0] = lines[0].replace("d1540=0x23fcee", "d1540=0x23fcae")
    assert dec.report(lines) == 0
    out = capsys.readouterr().out
    assert "+1540 bit6=0 but +416 bit3=1" in out


def test_ctor_invariant_flags_a_foreign_d1540(capsys):
    """AppleDisplayC2 0x1852cc61c orr w9,w9,#0x9004 then 0x1852cc628
    str w9,[x19,#1540] runs with no branch in front of it, so bits 2, 12 and
    15 are set at construction and kept by every later writer. A capture
    missing any of them is not a CLCD Display, and the decoder must say so
    instead of judging bits of that word."""
    lines = [
        "y35a_asm: swap=1 why=2 d449=0x0 b7=0 d992=0 b1=0 d994=0 b1=0 "
        "d1540=0x81001 d1544=0x0 g1540=0x81001 b20=0 "
        "dmode=0xffffffffffffffff m57=f d416=0x40 b3=0 d448=0x540100 b15=0",
    ]
    assert dec.report(lines) == 0
    out = capsys.readouterr().out
    assert "+1540 0x81001 misses 0x8004 of 0x9004" in out
    assert "d1540 does not match a constructed Display" in out

    # a word that carries the one unconditionally set field is not flagged.
    # 0x3fcee is what the ctor produces when malloc hands back zeroed memory;
    # the mask bits outside 0x9004 are leftovers, so any value works as long
    # as it has 0x9004, e.g. 0x9004 alone or 0xffffff with bit2/12/15.
    good = lines[0].replace("d1540=0x81001", "d1540=0x3fcee").replace(
        "g1540=0x81001", "g1540=0x3fcee")
    assert dec.report([good]) == 0
    out = capsys.readouterr().out
    assert "misses 0x" not in out


def test_gate6_line_is_parsed_into_a_verdict(capsys):
    """v60 prints the add_context gates as verdicts. The decoder must read them
    back and state which context the G5 compare rejects."""
    lines = [
        "y35a_asm: swap=3 why=2 d449=0x0 b7=0 d992=0 b1=0 d994=0 b1=0 "
        "d1540=0x3fcee d1544=0x0 g1540=0x3fcee b20=0 "
        "dmode=0xffffffffffffffff m57=f d416=0x40 b3=0 d448=0x540100 b15=0",
        "y35a_gate6: ci=1 ptr=0x101e01310 base=1 disp=1 dx20=0x101b03550 "
        "G0=-1 G2a=1 G2b=1 G3=1 G4=1 G5=0 "
        "s0=0x453b7000 s1=0x447a0000 u536=0x0 u538=0x0 u232=0x0 u244=0x0 "
        "lh=0x0 lh8=0x0 c220=0x0 root=0x101b04f90 rootc=0x101b04f90 rlyr=0x101b63310 ok24=1 verdict=reject",
    ]
    assert dec.report(lines) == 0
    out = capsys.readouterr().out
    assert "add_context gates (v60 y35a_gate6)" in out
    assert ("ci=1 ptr=0x101e01310 base=1 disp=1 dx20=0x101b03550 "
            "G0=-1 G2a=1 G2b=1 G3=1 G4=1 G5=0 -> reject" in out)
    assert "G3: Update+536 bit4 = 0 Context+220 = 0x0 -> pass" in out
    assert "G4: Update+232=0x0 Update+244=0x0 -> pass" in out
    assert "0x185364c18 b.gt rejects, s0 > s1" in out
    assert "rejected context(s): [1]" in out


def test_gate6_flags_a_wrong_update_base(capsys):
    """Update+536 bit 11 survives all three of its writers, and the
    constructor invariants at +528/+232/+244 hold for every Update, so a word
    missing them means the Update pointer is wrong and every update field on
    the line is void."""
    lines = [
        "y35a_asm: swap=3 why=2 d449=0x0 b7=0 d992=0 b1=0 d994=0 b1=0 "
        "d1540=0x3fcee d1544=0x0 g1540=0x3fcee b20=0 "
        "dmode=0xffffffffffffffff m57=f d416=0x40 b3=0 d448=0x540100 b15=0",
        "y35a_gate6: ci=1 ptr=0x101e01310 base=0 disp=1 dx20=0x101b03550 "
        "G0=-1 G2a=1 G2b=1 G3=1 G4=1 "
        "G5=0 s0=0x453b7000 s1=0x447a0000 u536=0x808 u538=0xa4 u232=0x0 "
        "u244=0x0 lh=0x0 lh8=0x0 c220=0x0 root=0x101b04f90 rootc=0x101b04f90 rlyr=0x101b63310 ok24=1 verdict=reject",
    ]
    assert dec.report(lines) == 0
    out = capsys.readouterr().out
    assert "BASE CHECK FAILED" in out
    assert "every update field on this line is void" in out


def test_gate6_says_unknown_when_g4_needs_the_callee(capsys):
    """+232 non-zero means 0x18535cd98 blr decides, and the probe must not
    pretend to know that answer."""
    lines = [
        "y35a_asm: swap=3 why=2 d449=0x0 b7=0 d992=0 b1=0 d994=0 b1=0 "
        "d1540=0x3fcee d1544=0x0 g1540=0x3fcee b20=0 "
        "dmode=0xffffffffffffffff m57=f d416=0x40 b3=0 d448=0x540100 b15=0",
        "y35a_gate6: ci=2 ptr=0x101b02c70 base=1 disp=1 dx20=0x101b03550 "
        "G0=-1 G2a=1 G2b=1 G3=1 G4=-1 G5=1 "
        "s0=0x0 s1=0x447a0000 u536=0x0 u538=0x0 u232=0x101b00100 "
        "u244=0x0 lh=0x0 lh8=0x0 c220=0x0 root=0x101b04f90 rootc=0x101b04f90 rlyr=0x101b63310 ok24=1 verdict=unknown",
    ]
    assert dec.report(lines) == 0
    out = capsys.readouterr().out
    assert "G4: Update+232=0x101b00100 Update+244=0x0 -> unknown" in out
    assert "+232 is non-zero, so 0x18535cd98 blr decides" in out
    # an undecidable gate must land in the undecided bucket, not rejected
    assert "undecided context(s): [2]" in out
    assert "rejected context(s)" not in out


def test_d1540_bit0_is_never_set_by_any_writer(capsys):
    """The ctor mask 0x8F8200036CEA and its orr 0x9004 both leave bit 0 clear,
    and all ten later stores are read-modify-write with masks 0x...EFFF and
    0x...FFFD or ors of 0x20000000/0x200000/0x80/0x8000. Bit 0 therefore never
    becomes 1, so a word carrying it is not a Display flag word."""
    line = ("y35a_asm: swap=1 why=2 d449=0x0 b7=0 d992=0 b1=0 d994=0 b1=0 "
            "d1540=%s d1544=0x0 g1540=%s b20=0 "
            "dmode=0xffffffffffffffff m57=f d416=0x40 b3=0 "
            "d448=0x540100 b15=0")
    assert dec.report([line % ("0x1001", "0x1001")]) == 0
    out = capsys.readouterr().out
    assert "has bit 0 set" in out
    assert "this word is not a Display flag word" in out

    # 0x9004 has bit 0 clear and all three orr bits, so it is not flagged
    assert dec.report([line % ("0x9004", "0x9004")]) == 0
    out = capsys.readouterr().out
    assert "has bit 0 set" not in out


def test_d1540_report_names_the_bits_that_cannot_coexist(capsys):
    """A ctor word has bit 0 clear and bits 2 and 15 set. The only masks in the
    file clear bit 12 (0x1852ca83c), bit 1 (0x185491408) and bit 35 of +1544
    (0x185451e68), so nothing produces a word with bit 0 set and bits 2/15
    clear. The report names those bits instead of only the missing ones."""
    line = ("y35a_asm: swap=1 why=2 d449=0x0 b7=0 d992=0 b1=0 d994=0 b1=0 "
            "d1540=0x81001 d1544=0x0 g1540=0x81001 b20=0 "
            "dmode=0xffffffffffffffff m57=f d416=0x40 b3=0 "
            "d448=0x540100 b15=0")
    assert dec.report([line]) == 0
    out = capsys.readouterr().out
    assert "bit0 set (ctor leaves it clear)" in out
    assert "bit2 clear (ctor sets it)" in out
    assert "bit15 clear (ctor sets it)" in out
    assert "clears bit 2/15 but also " in out
    assert "no writer produces that combination" in out


def test_d1544_range_check_flags_bits_outside_the_ctor_mask(capsys):
    """+1544 is written by 0x1852cc608 and x8,x9,x8 ; 0x1852cc620 lsr x8,x8,#32
    ; 0x1852cc624 strh w8,[x19,#1544], so it can only carry bits of 0x8F82.
    The check is a range test, never an equality test: an and does not set,
    so 0x8F82 itself is not required."""
    line = ("y35a_asm: swap=1 why=2 d449=0x0 b7=0 d992=0 b1=0 d994=0 b1=0 "
            "d1540=0x3fcee d1544=%s g1540=0x3fcee b20=0 "
            "dmode=0xffffffffffffffff m57=f d416=0x40 b3=0 "
            "d448=0x540100 b15=0")
    assert dec.report([line % "0x0001"]) == 0
    out = capsys.readouterr().out
    assert "+1544 0x0001 has bits outside the ctor mask 0x8F82" in out

    # a subset of the mask, and zero, are both legal
    for v in ("0x8f82", "0x0000", "0x0100"):
        assert dec.report([line % v]) == 0
        out = capsys.readouterr().out
        assert "has bits outside the ctor mask" not in out, v


def test_report_refuses_a_capture_without_the_new_line(capsys):
    assert dec.report(["y35a_swpx: swap=1 why=2 srv108=0x0"]) == 1
    out = capsys.readouterr().out
    assert "no y35a_asm line" in out
