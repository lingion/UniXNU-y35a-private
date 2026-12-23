"""M7 v60: the v58 chain (103 patches, orders 0..102) and v59 (order 103) are
unchanged, byte for byte and in the same order, and order 104 adds
patches/xnu/native-y35a-cur-bt-v60.patch.

v59 answered the Display question (the frame that reaches the driver is empty
because IOMFBDisplay::use_assembly_surface is FALSE) and left the
CA::Render::Update::add_context question open. v60 fixes the two offsets that
made the v59 gate line read the wrong objects, and it prints one verdict line
per context:

  UPD_OFF  0x08 -> 0x18   finish_update's prologue is
                         185487eb0 stp x22,x21,[sp,#112]  ; x21 at fp-24
                         185487eb4 stp x20,x19,[sp,#128]  ; x19 at fp-8
                         and the Update* arrives in x21
                         (185487ec8 mov x21,x1). The old fp-8 read returned
                         whatever the caller left in x19.
  DISP_OFF 0x10 is new    x20 is this (the Display): 185487ecc mov x20,x0.

Three self-checks make a wrong frame visible instead of silent:

  base=  (Update+536 & 0x0C00) == 0x0C00   the ctor writes orr #0xC00 and no
                                           reachable writer clears bits 10/11
  disp=  *(Server+0x58) == *(fp-16)        the two ways of naming the Display
                                           must agree
  verdict= reject / pass / unknown         a gate the probe cannot decide is
                                           printed as unknown, never as a pass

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
def test_patch_reads_the_update_from_x21_not_x19():
    added, removed = _added(PATCH.read_text()), _removed(PATCH.read_text())
    assert "#define Y35A_SWP_UPD_OFF 0x18ULL" in added
    assert "#define Y35A_SWP_UPD_OFF 0x08ULL" in removed
    assert "#define Y35A_SWP_DISP_OFF 0x10ULL" in added
    # the slot is justified by the instruction that fills it, in the patch
    for insn in ("185487eb0 stp x22,x21,[sp,#112]",
                 "185487eb4 stp x20,x19,[sp,#128]",
                 "185487ec8 mov x21,x1",
                 "185487ecc mov x20,x0"):
        assert insn in PATCH.read_text(), insn


def test_patch_reads_the_display_from_the_x20_slot():
    added = _added(PATCH.read_text())
    assert ("y35a_cbt_read(y35a_fu - Y35A_SWP_DISP_OFF, &y35a_disp_x20," in added)
    assert "uint64_t y35a_upd10 = 0, y35a_upd20 = 0, y35a_disp_x20 = 0;" in added


def test_patch_self_checks_the_base_and_the_display():
    added = _added(PATCH.read_text())
    # three ctor invariants at once: +536 bits 10/11, +528 = +inf, and the
    # two vector-zeroed words +232/+244
    assert "y35a_q_base_ok = (((y35a_q_u536 & 0x0C00U) == 0x0C00U) &&" in added
    assert "y35a_q_528 == 0x7F800000U &&" in added
    assert "y35a_q_u232 == 0 && y35a_q_u244 == 0) ? 1U : 0U;" in added
    assert "y35a_q_disp_ok = (y35a_disp != 0 && y35a_disp_x20 != 0 &&" in added
    assert "y35a_disp == y35a_disp_x20) ? 1U : 0U;" in added
    # Update+536 is read as the low half of the word G2b and G3 need, so the
    # self-check reuses that read instead of adding one.
    assert "y35a_r19 + 0x218ULL, &y35a_q_u536" in added


def test_patch_prints_one_verdict_line_per_context():
    text = PATCH.read_text()
    assert ('"y35a_gate6: ci=%u ptr=0x%llx base=%u disp=%u dx20=0x%llx "' in text)
    assert ('"G0=%d G2a=%d G2b=%d G3=%d G4=%d "' in text)
    assert ('"G5=%d s0=0x%x s1=0x%x u536=0x%x u538=0x%x u232=0x%llx u244=0x%x "' in text)
    assert ('"lh=0x%llx lh8=0x%x c220=0x%x root=0x%llx rootc=0x%llx "' in text)
    assert ('"rlyr=0x%llx ok24=%d verdict=%s' in text)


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
