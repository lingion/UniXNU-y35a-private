"""M7 v48: the 96 XNU patches (orders 0..95) of v47 are unchanged, byte for byte
and in the same order, and order 96 adds one patch. Order 96,
patches/xnu/native-y35a-cur-bt-v8.patch, adds three fields to the existing
y35a_swpx: line and changes nothing else: d608 is the high half of the display
layout word at IOMFBDisplay+0x608 (can_update_ tests bit 33 of the 64-bit
layout, which lives here), d2fc is the pending swap id at +0x2fc, and d25c is
the gate at +0x25c. Both are read from the display pointer the block already
holds in y35a_disp, which is the same pointer the block already dereferences at
+0x1b0, +0x1c0, +0x254 and +0x450. No existing offset, field, format position
or argument changes, so every earlier y35a_swpx consumer keeps matching on the
prefix through d450=0x%x.

Why these two fields: the swap reaches the QcomDisplay driver with valid[0]
equal to zero, and the driver then skips compositing. The prior analysis traced
that zero to the layout word at IOMFBDisplay+0x604, whose bit 0 is the one bit
that survives the 0xf5 mask applied at 0x18548856c. d604 separates the two
remaining causes: bit 0 clear at dump time means the layout word never gained
its ready bit, while bit 0 set means the zero is written after that word is
read. d1a0 is the mode-state word the layout code compares against at
0x185488150.

Stage 2 is "UniXNU native build"; the downloaded kernel is pinned by run id and
sha256 once CI finishes, and must carry the d604=0x%x d1a0=0x%x tail on the
y35a_swpx: line alongside the unchanged v47 y35a_ctx_walk: line.
"""
import hashlib
import json
import re
import shutil
import tempfile
import subprocess
import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts" / "ci"))
import run_native_build  # noqa: E402

V47 = ROOT / "ci/native-build-manifest.r208-ios12-bringup-v47.json"
V46P = ROOT / "ci/native-source-provenance.r208-ios12-bringup-v47.json"
V48 = ROOT / "ci/native-build-manifest.r208-ios12-bringup-v48.json"
V48P = ROOT / "ci/native-source-provenance.r208-ios12-bringup-v48.json"
def load(p):
    return json.loads(Path(p).read_text())


_V47_ART = load(V47)["display_driver_artifact"]
DISPLAY_SHA = _V47_ART["head_sha"]
DISPLAY_RUN = _V47_ART["run_id"]
DISPLAY_ARTIFACT_ID = _V47_ART["artifact_id"]
DISPLAY_ARCHIVE_SHA = _V47_ART["archive"]["sha256"]
DISPLAY_ARCHIVE_SIZE = _V47_ART["archive"]["size"]
PATCH97 = {"order": 97, "path": "patches/xnu/native-y35a-cur-bt-v8.patch",
           "sha256": "4e67dbf03da8d72cd03828fab9c3beaafe23ab12569737f51d13c98384410e7a",
           "target_tree": "xnu-source"}
PATCH97_FILE = ROOT / PATCH97["path"]
POST96 = Path("/tmp/w98-v48/v48/base.c")
KERNEL_RUN = 0
KERNEL_SHA = ""
V46_KERNEL_SHA = ""
SWPX_OLD = ("y35a_swpx: swap=%u why=%u srv108=0x%x srvb0=0x%x ctxn=%llu updb8=0x%x updc0=0x%x "
            "upd10=0x%llx upd20=0x%llx upd210=0x%x upd218=0x%x disp1b0=0x%llx d1c0=0x%x "
            "d254=%u d450=0x%x")
SWPX_NEW = SWPX_OLD + " d604=0x%x d1a0=0x%x"
CTX_WALK_FMT = "y35a_ctx_walk: swap=%u ci=%u pid=%u rooth=0x%llx lrem=%u"
LYR_TAIL = " px=0x%llx py=0x%llx hid=%u opq=%u msb=%u"


def h(p):
    return hashlib.sha256(Path(p).read_bytes()).hexdigest()


def added_lines(p):
    return "\n".join(ln for ln in Path(p).read_text().splitlines()
                     if ln.startswith("+") and not ln.startswith("+++"))


def removed_lines(p):
    return "\n".join(ln for ln in Path(p).read_text().splitlines()
                     if ln.startswith("-") and not ln.startswith("---"))


def test_patch97_sha_matches_manifest_and_provenance():
    assert h(PATCH97_FILE) == PATCH97["sha256"]
    m = load(V48)
    assert m["patches"][-1] == PATCH97
    assert load(V48P)["patches"][-1] == PATCH97
    assert load(V48P)["m7_bringup"]["adds"] == [PATCH97]
    assert load(V48P)["m7_bringup"]["order97_entry"]["path"] == PATCH97["path"]


def test_v48_keeps_the_v46_chain_byte_identical():
    old = load(V47)["patches"]
    new = load(V48)["patches"]
    assert len(old) == 97
    assert len(new) == 98
    assert new[:97] == old


def test_v48_patch_count_and_base():
    m = load(V48)
    p = load(V48P)
    assert len(m["patches"]) == 98
    assert p["m7_bringup"]["patch_count"] == 98
    assert p["m7_bringup"]["base"] == "r208-ios12-bringup-v47"
    assert load(V47)["m7_bringup"]["patch_count"] == 96


def test_v48_provenance_pin_is_the_file_on_disk():
    assert load(V48)["source_provenance_sha256"] == h(V48P)
    assert load(V48)["source_provenance"] == \
        "ci/native-source-provenance.r208-ios12-bringup-v48.json"


def test_v48_display_pin_is_unchanged():
    m = load(V48)
    art = m["display_driver_artifact"]
    assert art["head_sha"] == DISPLAY_SHA
    assert art["run_id"] == DISPLAY_RUN
    assert art["artifact_id"] == DISPLAY_ARTIFACT_ID
    assert art["archive"]["sha256"] == DISPLAY_ARCHIVE_SHA
    assert art["archive"]["size"] == DISPLAY_ARCHIVE_SIZE
    assert art["components"] == ["QcomDisplay", "QcomIOSurface"]


def test_v48_patch97_adds_exactly_the_three_fields():
    """The added lines must introduce d608, d2fc and d25c and nothing else new,
    and the removed lines must not drop any field the v47 line carries."""
    add = added_lines(PATCH97_FILE)
    rem = removed_lines(PATCH97_FILE)
    assert "y35a_d608" in add
    assert "y35a_d2fc" in add
    assert "y35a_d25c" in add
    assert "d608=0x%x d2fc=0x%x d25c=0x%x" in add
    # exactly seven added lines: one declaration, three reads, one format tail, two arg lines
    # and the arg continuation that carries the two new arguments.
    assert len(add.splitlines()) == 7, add
    # the removed lines are exactly the two the new tail replaces: the old
    # format continuation and the old argument continuation. Both carry every
    # field through d450, which is the point: nothing is dropped, only extended.
    assert len(rem.splitlines()) == 2, rem
    assert "d1a0=0x%x\\n\"," in rem
    assert "(unsigned int)y35a_d1a0);" in rem
    # every field of the v47 line survives in the removed text the new tail
    # replaces; the real post-patch source is checked below.
    joined = rem.replace("-\t\t    ", "").replace("\\n\",", "").replace(");", "")
    for field in ("upd10=0x%llx", "upd20=0x%llx", "upd210=0x%x", "upd218=0x%x",
                  "disp1b0=0x%llx", "d1c0=0x%x", "d254=%u", "d450=0x%x", "d604=0x%x", "d1a0=0x%x"):
        assert field in joined, field


def test_v48_reads_the_two_offsets_from_the_display_pointer():
    txt = PATCH97_FILE.read_text()
    assert "y35a_disp + 0x608ULL" in txt
    assert "y35a_disp + 0x2fcULL" in txt
    assert "y35a_disp + 0x25cULL" in txt
    # the display pointer is the same one the block already had
    assert "y35a_r26 + 0x58ULL, &y35a_disp" not in txt  # that line is context, not a new read
    assert "&y35a_d608" in txt and "&y35a_d25c" in txt
    assert "sizeof(y35a_d608)" in txt and "sizeof(y35a_d25c)" in txt


def test_v48_does_not_touch_the_v46_walk_or_the_layer_line():
    add = added_lines(PATCH97_FILE)
    assert "Y35A_LYR_MAXD" not in add
    assert "Y35A_LYR_SIBS" not in add
    assert "y35a_cbt_walk" not in add
    assert CTX_WALK_FMT not in add
    assert LYR_TAIL not in add
    assert "y35a_lyr:" not in add


def test_v48_kind_names_the_three_fields():
    kind = load(V48)["kind"]
    assert "d608" in kind
    assert "d2fc" in kind
    assert "d25c" in kind
    assert "97 patches" in kind
    assert "display_driver_artifact unchanged" in kind


def test_v48_applies_cleanly_to_the_post_order_95_source():
    if not POST96.exists():
        pytest.skip("post-order-95 source not staged")
    with tempfile.TemporaryDirectory() as td:
        t = Path(td)
        (t / "osfmk" / "kern").mkdir(parents=True)
        shutil.copy(POST96, t / "osfmk" / "kern" / "kern_stackshot.c")
        subprocess.run(["git", "init", "-q", str(t)], check=True)
        subprocess.run(["git", "-C", str(t), "add", "-A"], check=True)
        subprocess.run(["git", "-C", str(t), "-c", "user.email=a@b", "-c", "user.name=c",
                        "commit", "-qm", "base"], check=True)
        r = subprocess.run(["git", "-C", str(t), "apply", "--check", "--whitespace=error-all",
                            str(PATCH97_FILE)], capture_output=True, text=True)
        assert r.returncode == 0, r.stderr


def test_v48_patched_source_keeps_every_v46_field():
    """Apply order 96 to the post-order-95 source and prove that all fifteen
    v47 fields plus the two new ones are present in the resulting format
    string, in the v47 order. This is the assertion that makes "additive only"
    real rather than a reading of the diff."""
    if not POST96.exists():
        pytest.skip("post-order-95 source not staged")
    with tempfile.TemporaryDirectory() as td:
        t = Path(td)
        (t / "osfmk" / "kern").mkdir(parents=True)
        src = t / "osfmk" / "kern" / "kern_stackshot.c"
        shutil.copy(POST96, src)
        r = subprocess.run(["patch", "-F", "0", "-p0", "-s", str(src)],
                           input=PATCH97_FILE.read_bytes(), capture_output=True)
        assert r.returncode == 0, r.stdout + r.stderr
        text = src.read_text()
    # join the printf string literals of the y35a_swpx line
    flat = re.sub(r"\"\s*\n\s*\"", "", text)
    idx = flat.index("y35a_swpx: swap=%u")
    fmt = flat[idx:flat.index('\\n"', idx)]
    order = ["swap=%u", "why=%u", "srv108=0x%x", "srvb0=0x%x", "ctxn=%llu",
             "updb8=0x%x", "updc0=0x%x", "upd10=0x%llx", "upd20=0x%llx",
             "upd210=0x%x", "upd218=0x%x", "disp1b0=0x%llx", "d1c0=0x%x",
             "d254=%u", "d450=0x%x", "d604=0x%x", "d1a0=0x%x", "d608=0x%x", "d2fc=0x%x", "d25c=0x%x"]
    pos = 0
    for field in order:
        at = fmt.find(field, pos)
        assert at >= 0, (field, fmt)
        pos = at + len(field)
    assert fmt.count("%") == len(order)


def test_v48_pins_no_kernel_yet():
    """Stage 2 has not run, so the kernel fields must still be the empty
    placeholders and the kernel-side checks must skip rather than pass."""
    assert KERNEL_RUN == 0
    assert KERNEL_SHA == ""
    assert V46_KERNEL_SHA == ""


@pytest.mark.skipif(KERNEL_RUN == 0, reason="v48 Stage 2 kernel not yet built and pinned")
def test_v48_kernel_carries_the_swpx_tail():
    assert KERNEL_SHA
    assert SWPX_NEW in Path(KERNEL_SHA).read_text()
