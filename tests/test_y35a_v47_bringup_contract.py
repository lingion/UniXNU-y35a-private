"""M7 v47: the 96 XNU patches (orders 0..95) of v46 are unchanged, byte for byte
and in the same order, and order 96 adds one patch. Order 96,
patches/xnu/native-y35a-cur-bt-v7.patch, adds two fields to the existing
y35a_swpx: line and changes nothing else: d604 is the 32-bit display layout word
at IOMFBDisplay+0x604 and d1a0 is the 32-bit mode-state word at
IOMFBDisplay+0x1a0. Both are read from the display pointer the block already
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
y35a_swpx: line alongside the unchanged v46 y35a_ctx_walk: line.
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

V46 = ROOT / "ci/native-build-manifest.r208-ios12-bringup-v46.json"
V46P = ROOT / "ci/native-source-provenance.r208-ios12-bringup-v46.json"
V47 = ROOT / "ci/native-build-manifest.r208-ios12-bringup-v47.json"
V47P = ROOT / "ci/native-source-provenance.r208-ios12-bringup-v47.json"
DISPLAY_SHA = "3b63534ee966dedfcd52cd31ab0739286aa32011"
DISPLAY_RUN = 50571724021
DISPLAY_ARTIFACT_ID = 17343717607
DISPLAY_ARCHIVE_SHA = "6f13853bdb977d3036e8078f5dfdef22f7ecbef43b97011a93ce7a981e322ab7"
DISPLAY_ARCHIVE_SIZE = 145048
PATCH96 = {"order": 96, "path": "patches/xnu/native-y35a-cur-bt-v7.patch",
           "sha256": "bf0d1fd70127b4cf524c5bd97d2c63334e9f3e3dbeb5eb962e10d84783d20da4",
           "target_tree": "xnu-source"}
PATCH96_FILE = ROOT / PATCH96["path"]
POST95 = Path("/tmp/w97-build/post-v6.c")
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


def load(p):
    return json.loads(Path(p).read_text())


def added_lines(p):
    return "\n".join(ln for ln in Path(p).read_text().splitlines()
                     if ln.startswith("+") and not ln.startswith("+++"))


def removed_lines(p):
    return "\n".join(ln for ln in Path(p).read_text().splitlines()
                     if ln.startswith("-") and not ln.startswith("---"))


def test_patch96_sha_matches_manifest_and_provenance():
    assert h(PATCH96_FILE) == PATCH96["sha256"]
    m = load(V47)
    assert m["patches"][-1] == PATCH96
    assert load(V47P)["patches"][-1] == PATCH96
    assert load(V47P)["m7_bringup"]["adds"] == [PATCH96]
    assert load(V47P)["m7_bringup"]["order96_entry"]["path"] == PATCH96["path"]


def test_v47_keeps_the_v46_chain_byte_identical():
    old = load(V46)["patches"]
    new = load(V47)["patches"]
    assert len(old) == 96
    assert len(new) == 97
    assert new[:96] == old


def test_v47_patch_count_and_base():
    m = load(V47)
    p = load(V47P)
    assert len(m["patches"]) == 97
    assert p["m7_bringup"]["patch_count"] == 97
    assert p["m7_bringup"]["base"] == "r208-ios12-bringup-v46"
    assert load(V46)["m7_bringup"]["patch_count"] == 96


def test_v47_provenance_pin_is_the_file_on_disk():
    assert load(V47)["source_provenance_sha256"] == h(V47P)
    assert load(V47)["source_provenance"] == \
        "ci/native-source-provenance.r208-ios12-bringup-v47.json"


def test_v47_display_pin_is_unchanged():
    m = load(V47)
    art = m["display_driver_artifact"]
    assert art["head_sha"] == DISPLAY_SHA
    assert art["run_id"] == DISPLAY_RUN
    assert art["artifact_id"] == DISPLAY_ARTIFACT_ID
    assert art["archive"]["sha256"] == DISPLAY_ARCHIVE_SHA
    assert art["archive"]["size"] == DISPLAY_ARCHIVE_SIZE
    assert art["components"] == ["QcomDisplay", "QcomIOSurface"]


def test_v47_patch96_adds_exactly_the_two_fields():
    """The added lines must introduce d604 and d1a0 and nothing else new,
    and the removed lines must not remove any field the v46 line carries."""
    add = added_lines(PATCH96_FILE)
    rem = removed_lines(PATCH96_FILE)
    assert "y35a_d604" in add
    assert "y35a_d1a0" in add
    assert "d604=0x%x d1a0=0x%x" in add
    # exactly six added lines: one declaration, two reads, one format tail
    # and the arg continuation that carries the two new arguments.
    assert len(add.splitlines()) == 6, add
    # the removed lines are exactly the two the new tail replaces: the old
    # format continuation and the old argument continuation. Both carry every
    # field through d450, which is the point: nothing is dropped, only extended.
    assert len(rem.splitlines()) == 2, rem
    assert "d450=0x%x\\n\"," in rem
    assert "(unsigned int)y35a_d450);" in rem
    # every field of the v46 line survives: checked on the real post-patch
    # source below, and here on the text the new tail keeps verbatim.
    joined = rem.replace("-\t\t    ", "").replace("\\n\",", "").replace(");", "")
    for field in ("upd10=0x%llx", "upd20=0x%llx", "upd210=0x%x", "upd218=0x%x",
                  "disp1b0=0x%llx", "d1c0=0x%x", "d254=%u", "d450=0x%x"):
        assert field in joined, field
        assert field in add, field


def test_v47_reads_the_two_offsets_from_the_display_pointer():
    txt = PATCH96_FILE.read_text()
    assert "y35a_disp + 0x604ULL" in txt
    assert "y35a_disp + 0x1a0ULL" in txt
    # the display pointer is the same one the block already had
    assert "y35a_r26 + 0x58ULL, &y35a_disp" not in txt  # that line is context, not a new read
    assert "&y35a_d604" in txt and "&y35a_d1a0" in txt
    assert "sizeof(y35a_d604)" in txt and "sizeof(y35a_d1a0)" in txt


def test_v47_does_not_touch_the_v46_walk_or_the_layer_line():
    add = added_lines(PATCH96_FILE)
    assert "Y35A_LYR_MAXD" not in add
    assert "Y35A_LYR_SIBS" not in add
    assert "y35a_cbt_walk" not in add
    assert CTX_WALK_FMT not in add
    assert LYR_TAIL not in add
    assert "y35a_lyr:" not in add


def test_v47_kind_names_the_two_fields():
    kind = load(V47)["kind"]
    assert "d604" in kind
    assert "d1a0" in kind
    assert "97 patches" in kind
    assert "50571724021" in kind


def test_v47_applies_cleanly_to_the_post_order_95_source():
    if not POST95.exists():
        pytest.skip("post-order-95 source not staged")
    with tempfile.TemporaryDirectory() as td:
        t = Path(td)
        (t / "osfmk" / "kern").mkdir(parents=True)
        shutil.copy(POST95, t / "osfmk" / "kern" / "kern_stackshot.c")
        subprocess.run(["git", "init", "-q", str(t)], check=True)
        subprocess.run(["git", "-C", str(t), "add", "-A"], check=True)
        subprocess.run(["git", "-C", str(t), "-c", "user.email=a@b", "-c", "user.name=c",
                        "commit", "-qm", "base"], check=True)
        r = subprocess.run(["git", "-C", str(t), "apply", "--check", "--whitespace=error-all",
                            str(PATCH96_FILE)], capture_output=True, text=True)
        assert r.returncode == 0, r.stderr


def test_v47_patched_source_keeps_every_v46_field():
    """Apply order 96 to the post-order-95 source and prove that all fifteen
    v46 fields plus the two new ones are present in the resulting format
    string, in the v46 order. This is the assertion that makes "additive only"
    real rather than a reading of the diff."""
    if not POST95.exists():
        pytest.skip("post-order-95 source not staged")
    with tempfile.TemporaryDirectory() as td:
        t = Path(td)
        (t / "osfmk" / "kern").mkdir(parents=True)
        src = t / "osfmk" / "kern" / "kern_stackshot.c"
        shutil.copy(POST95, src)
        r = subprocess.run(["patch", "-F", "0", "-p0", "-s", str(src)],
                           input=PATCH96_FILE.read_bytes(), capture_output=True)
        assert r.returncode == 0, r.stdout + r.stderr
        text = src.read_text()
    # join the printf string literals of the y35a_swpx line
    flat = re.sub(r"\"\s*\n\s*\"", "", text)
    idx = flat.index("y35a_swpx: swap=%u")
    fmt = flat[idx:flat.index('\\n"', idx)]
    order = ["swap=%u", "why=%u", "srv108=0x%x", "srvb0=0x%x", "ctxn=%llu",
             "updb8=0x%x", "updc0=0x%x", "upd10=0x%llx", "upd20=0x%llx",
             "upd210=0x%x", "upd218=0x%x", "disp1b0=0x%llx", "d1c0=0x%x",
             "d254=%u", "d450=0x%x", "d604=0x%x", "d1a0=0x%x"]
    pos = 0
    for field in order:
        at = fmt.find(field, pos)
        assert at >= 0, (field, fmt)
        pos = at + len(field)
    assert fmt.count("%") == len(order)


def test_v47_pins_no_kernel_yet():
    """Stage 2 has not run, so the kernel fields must still be the empty
    placeholders and the kernel-side checks must skip rather than pass."""
    assert KERNEL_RUN == 0
    assert KERNEL_SHA == ""
    assert V46_KERNEL_SHA == ""


@pytest.mark.skipif(KERNEL_RUN == 0, reason="v47 Stage 2 kernel not yet built and pinned")
def test_v47_kernel_carries_the_swpx_tail():
    assert KERNEL_SHA
    assert SWPX_NEW in Path(KERNEL_SHA).read_text()
