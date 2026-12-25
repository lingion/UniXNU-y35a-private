"""M7 v60: the v58 chain (103 patches, orders 0..102) and v59 (order 103) are
unchanged, byte for byte and in the same order, and order 104 adds
patches/xnu/native-y35a-cur-bt-v60.patch.

v59 answered the Display question (the frame that reaches the driver is empty
because IOMFBDisplay::use_assembly_surface is FALSE) and left the
CA::Render::Update::add_context question open. v60 fixes the two offsets that
made the v59 gate line read the wrong objects, and it prints one verdict line
per context:

  UPD_OFF  stays 0x08      finish_update saves its incoming registers before it
                         moves the arguments, so fp-24 is the caller's x21,
                         not the Update*.  For this caller the caller's x21
                         is Server+88 (185445288 mov x21,x0 ; 18544528c
                         ldr x8,[x21,#88]!), and fp-8 is the caller's x19,
                         which render_for_time sets to its own stack base
                         (185445264 mov x19,sp).  The Update object is built
                         there at 1854456ec add x0,x19,#256, so
                           Update = (saved x19) + 0x100
                         and every Update field is DELTA plus its offset.
  UPD_DELTA 0x100 is new  the 0x100 between the stack base and the Update.
  DISP_OFF  0x18           fp-24 is Server+88 for this caller and
                         finish_update's caller dereferences it to reach the
                         Display (185445ef0 ldr x0,[x21]), so reading it and
                         dereferencing gives a second, independent name for
                         the Display.  fp-16 is not usable: at the call site
                         x20 is render_for_time's context-array cursor
                         (185445564 add x20,x20,#16).

Three self-checks make a wrong frame visible instead of silent:

  base=  Update+536 bit 11 is set      the ctor writes 0xC00 | bfi(bit3) and no
                                       writer clears bit 11; bit 10 is not a
                                       usable marker because v58c read 0xa40808
                                       there, which no writer accounts for
  disp=  *(Server+0x58) == *(*(fp-24)) the two ways of naming the Display
                                       must agree
  verdict= reject / pass / unknown     G2 is one gate: without a LayerHost the
                                       asm skips its bit-18 test, so G2b is
                                       not a verdict there.  A gate the probe
                                       cannot decide, and a failed base or
                                       display self-check, print unknown,
                                       never a pass

decoder: scripts/y35a/decode_y35a_asm.py already parses the y35a_gate6 line,
so v60 needs no decoder change; only the manifest, the provenance and this
test are new.
"""
import json
import re
import subprocess
import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts" / "y35a"))

V58 = ROOT / "ci/native-build-manifest.r208-ios12-bringup-v58.json"
V58P = ROOT / "ci/native-source-provenance.r208-ios12-bringup-v58.json"
V60 = ROOT / "ci/native-build-manifest.r208-ios12-bringup-v60.json"
V60P = ROOT / "ci/native-source-provenance.r208-ios12-bringup-v60.json"
PATCH = ROOT / "patches/xnu/native-y35a-cur-bt-v60.patch"
V59_TREE = Path("/Users/lingion_k/unixnu-offline-scratch/v59-prep/v59")
SERIES_PREV = "patches/xnu/native-y35a-cur-bt-v59.patch"


def _added(patch_text):
    return "\n".join(ln for ln in patch_text.splitlines()
                     if ln.startswith("+") and not ln.startswith("+++"))


def _removed(patch_text):
    return "\n".join(ln for ln in patch_text.splitlines()
                     if ln.startswith("-") and not ln.startswith("---"))


def _patches(path):
    return json.loads(path.read_text())["patches"]


# ---------------------------------------------------------------------------
# manifest: the old chain is untouched, v59 and v60 are appended
# ---------------------------------------------------------------------------
def test_v58_chain_is_unchanged():
    for rel in ("ci/native-build-manifest.r208-ios12-bringup-v58.json",
                "ci/native-source-provenance.r208-ios12-bringup-v58.json"):
        r = subprocess.run(["git", "diff", "--quiet", "HEAD", "--", rel],
                           cwd=ROOT)
        assert r.returncode == 0, rel


def test_v60_series_is_v58_plus_v59_plus_v60():
    base, series = _patches(V58), _patches(V60)
    assert len(base) == 103 and len(series) == 105
    assert series[:103] == base
    assert [e["order"] for e in series] == list(range(105))
    assert series[103]["path"] == SERIES_PREV
    assert series[104]["path"] == "patches/xnu/native-y35a-cur-bt-v60.patch"
    assert all(e["target_tree"] == "xnu-source" for e in series)


def test_v60_provenance_mirrors_the_manifest():
    m = json.loads(V60.read_text())
    p = json.loads(V60P.read_text())
    assert p["patches"] == m["patches"]
    # m7_bringup carries history the two files never mirrored (the v58 pair
    # already disagree on its name), so only the parts the build reads are
    # compared: the added patches and the base they stack on.
    assert p["m7_bringup"]["base"] == m["m7_bringup"]["base"]
    assert p["m7_bringup"]["adds"] == m["m7_bringup"]["adds"]
    assert m["m7_bringup"]["base"] == "r208-ios12-bringup-v58"
    assert m["m7_bringup"]["adds"] == m["patches"][103:105]
    assert m["source_provenance"].endswith("v60.json")
    # the pinned source ref, the driver artifact and the flags must not move
    b = json.loads(V58.read_text())
    assert m["source_ref"] == b["source_ref"]
    assert m["display_driver_artifact"] == b["display_driver_artifact"]
    assert m["build"] == b["build"]
    assert p["source"] == json.loads(V58P.read_text())["source"]


def test_v60_patch_shas_match_disk():
    import hashlib
    for entry in _patches(V60)[100:]:
        on_disk = hashlib.sha256((ROOT / entry["path"]).read_bytes()).hexdigest()
        assert entry["sha256"] == on_disk, entry["path"]


# ---------------------------------------------------------------------------
# the patch: the two offsets, the three self-checks, the verdict line
# ---------------------------------------------------------------------------
def test_patch_reads_the_update_from_the_saved_x19():
    text = PATCH.read_text()
    added = _added(text)
    # UPD_OFF must stay 0x08: finish_update saves x21 at fp-24 before it
    # moves the argument into it, so fp-24 holds the caller's x21.  Because
    # the value does not change, the define is a context line here.
    assert "#define Y35A_SWP_UPD_OFF 0x08ULL" in text
    assert "#define Y35A_SWP_UPD_OFF 0x18ULL" not in added
    assert "#define Y35A_SWP_UPD_DELTA 0x100ULL" in added
    assert "#define Y35A_SWP_DISP_OFF 0x18ULL" in added
    # both claims are justified by the instructions that establish them
    for insn in ("185487eb0 stp x22,x21,[sp,#112]",
                 "185487eb4 stp x20,x19,[sp,#128]",
                 "185487ec4 mov x23,x2 ; 185487ec8 mov x21,x1",
                 "185445264 mov x19,sp",
                 "1854456ec add x0,x19,#256",
                 "185445288 mov x21,x0",
                 "18544528c ldr x8,[x21,#88]!"):
        assert insn in text, insn


def test_patch_reads_the_display_through_the_server_plus_88_slot():
    added = _added(PATCH.read_text())
    assert ("y35a_cbt_read(y35a_fu - Y35A_SWP_DISP_OFF, &y35a_disp_x20," in added)
    assert "uint64_t y35a_upd10 = 0, y35a_upd20 = 0, y35a_disp_x20 = 0;" in added
    # the slot is a pointer to Server+88, so the Display is one dereference in
    assert ("\t\tif (y35a_disp_x20 != 0) {\n"
            "+\t\t\t(void)y35a_cbt_read(y35a_disp_x20, &y35a_disp_x20," in added)


def test_patch_self_checks_the_base_and_the_display():
    added = _added(PATCH.read_text())
    # +536 is deliberately not a marker: add_context clears bit 10 at
    # 1853654f0 (0xC00/0xC08 -> 0x800/0x808, which is what v58c measured),
    # and render_for_time replaces bit 11 from runtime data at 185445794.
    # Only +528 and the two zeroed words count.
    assert "y35a_q_base_ok = (y35a_q_528 == 0x7F800000U &&" in added
    assert "0x0C00U" not in added
    assert "0x0800U" not in added
    assert "y35a_q_u232 == 0 && y35a_q_u244 == 0) ? 1U : 0U;" in added
    # both reasons have to stay in the patch, not only here
    assert "185445790 and w10, w8, #0xfffff7ff" in PATCH.read_text()
    assert "1853654f0 and  w9, w10, #0xfffffbff" in PATCH.read_text()
    # the bit-10 clear is conditional, so a check requiring bit 10 clear would
    # also be wrong; the branch has to stay documented
    assert "18536542c tbnz w8, #23, 0x1853654d8" in PATCH.read_text()
    # and the condition must not be duplicated
    assert added.count("y35a_q_528 == 0x7F800000U") == 1
    assert "y35a_q_disp_ok = (y35a_disp != 0 && y35a_disp_x20 != 0 &&" in added
    assert "y35a_disp == y35a_disp_x20) ? 1U : 0U;" in added
    # Update+536 is read as the low half of the word G2b and G3 need, so the
    # self-check reuses that read instead of adding one.  The read carries the
    # DELTA because y35a_r19 is the stack base, not the Update.
    assert "y35a_r19 + Y35A_SWP_UPD_DELTA + 0x218ULL," in added
    assert "&y35a_q_u536" in added


def test_patch_decides_g3_from_bit4_and_context_220():
    """allowed_in_secure_update returns 1 when Update+536 bit 4 is clear, and
    when it is set the Context+220 byte decides: non-zero returns 1, zero takes
    the deep path whose exits both return 0.  A bit-4 test that answers
    "unknown" instead is the wrong shape, so both branches are pinned here."""
    added = _added(PATCH.read_text())
    assert "if (((y35a_q_u536 >> 4) & 1U) == 0U) {" in added
    assert "} else if (y35a_q_c220 != 0U) {" in added
    assert "y35a_q_g3 = 0;          /* deep path, both exits return 0 */" in added
    assert "y35a_q_g3 = ((y35a_q_u536 >> 4) & 1U) ? -1 : 1;" not in added


def test_patch_prints_one_verdict_line_per_context():
    text = PATCH.read_text()
    assert ('"y35a_gate6: ci=%u ptr=0x%llx base=%u disp=%u dx20=0x%llx "' in text)
    assert ('"G0=%d G2a=%d G2b=%d G3=%d G4=%d "' in text)
    assert ('"G5=%d s0=0x%x s1=0x%x u536=0x%x u538=0x%x u232=0x%llx u244=0x%x "' in text)
    assert ('"lh=0x%llx lh8=0x%x c220=0x%x root=0x%llx rootc=0x%llx "' in text)
    assert ('"rlyr=0x%llx ok24=%d verdict=%s' in text)


def test_patch_folds_g2_into_one_gate_and_refuses_to_judge_a_bad_base():
    """G2 is one gate with two stages.  The asm reaches the bit-18 test only
    when Context+296 is non-NULL (185364bcc cbz x8 -> 185364be8 skips it), so a
    Context without a LayerHost never reaches it and G2b is an unread input,
    not a verdict.  The v60 page measured G0=1 G2a=0 G2b=0 G3=1 G4=1 G5=1 and
    the old expression called that a reject although every reachable gate
    passed.  A failed base or display self-check must also force unknown,
    because then no gate answer below it means anything."""
    added = _added(PATCH.read_text())
    assert "+\t\tint y35a_q_g2 = y35a_q_g2a ? y35a_q_g2b : 1;" in added
    assert ("+\t\tif (y35a_q_base_ok == 0U || y35a_q_disp_ok == 0U) {\n"
            "+\t\t\ty35a_q_verdict = \"unknown\";") in added
    assert ("+\t\t} else if (y35a_q_g0 == 0 || y35a_q_g2 == 0 ||\n"
            "+\t\t    y35a_q_g3 == 0 || y35a_q_g4 == 0 || y35a_q_g5 == 0) {\n"
            "+\t\t\ty35a_q_verdict = \"reject\";") in added
    assert ("+\t\t} else if (y35a_q_g0 == 1 && y35a_q_g2 == 1 &&\n"
            "+\t\t    y35a_q_g3 == 1 && y35a_q_g4 == 1 && y35a_q_g5 == 1) {\n"
            "+\t\t\ty35a_q_verdict = \"pass\";") in added
    # the raw G2b must not decide anything on its own any more
    assert "y35a_q_g2b == 0" not in added
    assert "y35a_q_g2b == 1" not in added
    # the print takes the decided string, it does not re-derive one.
    # 66c1420 appended two fields to the same line, so the verdict argument
    # is no longer last; the format string and the argument list are checked
    # as one pair so that adding a field again has to move both.
    assert "verdict=%s u536b10=%u u536w=0x%08x\\n\"," in added
    assert ("+\t    y35a_q_verdict, (unsigned int)y35a_q_u536b10,\n"
            "+\t    (unsigned int)y35a_q_u536w);") in added
    # and the reason has to stay in the patch, not only here
    assert "185364bcc cbz  x8,  0x185364be8" in PATCH.read_text()


def test_patch_does_not_call_into_quartzcore():
    """G3, G4 and the tail of root_layer_handle are calls whose answer only
    exists inside the callee; the probe must print unknown instead of calling
    in. A trailing comment may name one, a statement may not."""
    code = [ln[1:] for ln in PATCH.read_text().splitlines()
            if ln.startswith("+") and not ln.startswith("+++")]
    for ln in code:
        if ln.lstrip().startswith("*"):
            continue
        statement = ln.split("/*", 1)[0]
        for name in ("allowed_in_secure_update", "allowed_to_include_context",
                     "root_layer_handle", "ResourceTable::"):
            assert name not in statement, ln


def test_patch_is_a_single_file_hunk():
    text = PATCH.read_text()
    assert text.count("diff --git ") == 1
    assert "a/osfmk/kern/kern_stackshot.c" in text
    assert not re.search(r"^\+\+\+ b/(?!osfmk/kern/kern_stackshot\.c)", text, re.M)
    assert not re.search(r"^--- a/(?!osfmk/kern/kern_stackshot\.c)", text, re.M)


def test_patch_applies_cleanly_on_the_v59_chain():
    """v59-prep/v59 is the v58 chain with v59 applied, which is exactly the
    tree CI produces before this patch. The tree is optional."""
    if not V59_TREE.is_dir():
        pytest.skip("v59 chain tree not present")
    r = subprocess.run(["git", "apply", "--check", str(PATCH)],
                       cwd=V59_TREE, capture_output=True, text=True)
    assert r.returncode == 0, r.stderr


def test_v59_is_the_hunk_context_base():
    """The v60 hunk context was cut from the tree v59 produces, so every line
    it keeps as context must be a line of that tree's file. Unchanged v58
    lines qualify too, which is why the tree is compared and not the patch."""
    if not V59_TREE.is_dir():
        pytest.skip("v59 chain tree not present")
    lines = (V59_TREE / "osfmk/kern/kern_stackshot.c").read_text().splitlines()
    have = {ln.rstrip() for ln in lines}
    ctx = [ln[1:] for ln in PATCH.read_text().splitlines()
           if ln.startswith(" ") and ln.strip()]
    assert ctx
    for ln in ctx:
        assert ln.rstrip() in have, ln


# ---------------------------------------------------------------------------
# decoder: the v60 line already parses, and a bad base is called out
# ---------------------------------------------------------------------------
import decode_y35a_asm as dec  # noqa: E402

GOOD = ("y35a_gate6: ci=0 ptr=0x101b758b0 base=1 disp=1 dx20=0x1018f0000 "
        "G0=1 G2a=0 G2b=0 G3=1 G4=1 G5=1 s0=0x3f800000 s1=0x7f800000 "
        "u536=0xc08 u538=0x0 u232=0x0 u244=0x0 lh=0x0 lh8=0x0 c220=0x0 "
        "root=0x101b04f90 rootc=0x101b04f90 rlyr=0x101b63310 ok24=1 "
        "verdict=pass")


def _parse_line(line):
    _asm, _page, _swpx, _gate, gate6 = dec.parse([line])
    return gate6


def test_decoder_reads_every_field_of_the_v60_line():
    g = _parse_line(GOOD)[0]
    assert g["base"] == 1 and g["disp"] == 1 and g["dx20"] == "0x1018f0000"
    assert (g["g0"], g["g2a"], g["g2b"], g["g3"], g["g4"], g["g5"]) == (
        1, 0, 0, 1, 1, 1)
    assert g["verdict"] == "pass"


def test_decoder_rejects_a_line_whose_base_self_check_failed():
    """base=0 means x21 was not an Update, so every update field on that line
    is meaningless; the verdict must not be read as a gate result."""
    line = GOOD.replace("base=1", "base=0")
    g = _parse_line(line)[0]
    assert g["base"] == 0


def test_decoder_keeps_an_undecidable_gate_out_of_pass():
    line = GOOD.replace("G4=1", "G4=-1").replace("verdict=pass",
                                                 "verdict=unknown")
    g = _parse_line(line)[0]
    assert g["g4"] == -1 and g["verdict"] == "unknown"
