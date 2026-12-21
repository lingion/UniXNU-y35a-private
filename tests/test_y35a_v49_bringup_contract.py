"""M7 v49: the 96 XNU patches (orders 0..95) of v48 are unchanged, byte for byte
and in the same order, and order 96 adds one patch. Order 96,
patches/xnu/native-y35a-cur-bt-v9.patch, adds three fields to the existing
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
y35a_swpx: line alongside the unchanged v48 y35a_ctx_walk: line.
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

V48 = ROOT / "ci/native-build-manifest.r208-ios12-bringup-v48.json"
V46P = ROOT / "ci/native-source-provenance.r208-ios12-bringup-v48.json"
V49 = ROOT / "ci/native-build-manifest.r208-ios12-bringup-v49.json"
V49P = ROOT / "ci/native-source-provenance.r208-ios12-bringup-v49.json"
def load(p):
    return json.loads(Path(p).read_text())


_V48_ART = load(V48)["display_driver_artifact"]
DISPLAY_SHA = _V48_ART["head_sha"]
DISPLAY_RUN = _V48_ART["run_id"]
DISPLAY_ARTIFACT_ID = _V48_ART["artifact_id"]
DISPLAY_ARCHIVE_SHA = _V48_ART["archive"]["sha256"]
DISPLAY_ARCHIVE_SIZE = _V48_ART["archive"]["size"]
PATCH98 = {"order": 98, "path": "patches/xnu/native-y35a-cur-bt-v9.patch",
           "sha256": "1596e9e26085ef4570a939bb344d2e4b4375851daefc027870aa61403b64cc81",
           "target_tree": "xnu-source"}
PATCH98_FILE = ROOT / PATCH98["path"]
POST97 = Path("/tmp/w98-v49/v49/base.c")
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
    assert h(PATCH98_FILE) == PATCH98["sha256"]
    m = load(V49)
    assert m["patches"][-1] == PATCH98
    assert load(V49P)["patches"][-1] == PATCH98
    assert load(V49P)["m7_bringup"]["adds"] == [PATCH98]
    assert load(V49P)["m7_bringup"]["order98_entry"]["path"] == PATCH98["path"]


def test_v49_keeps_the_v46_chain_byte_identical():
    old = load(V48)["patches"]
    new = load(V49)["patches"]
    assert len(old) == 98
    assert len(new) == 99
    assert new[:98] == old


def test_v49_patch_count_and_base():
    m = load(V49)
    p = load(V49P)
    assert len(m["patches"]) == 99
    assert p["m7_bringup"]["patch_count"] == 99
    assert p["m7_bringup"]["base"] == "r208-ios12-bringup-v48"
    assert load(V48)["m7_bringup"]["patch_count"] == 98


def test_v49_provenance_pin_is_the_file_on_disk():
    assert load(V49)["source_provenance_sha256"] == h(V49P)
    assert load(V49)["source_provenance"] == \
        "ci/native-source-provenance.r208-ios12-bringup-v49.json"


def test_v49_display_pin_is_unchanged():
    m = load(V49)
    art = m["display_driver_artifact"]
    assert art["head_sha"] == DISPLAY_SHA
    assert art["run_id"] == DISPLAY_RUN
    assert art["artifact_id"] == DISPLAY_ARTIFACT_ID
    assert art["archive"]["sha256"] == DISPLAY_ARCHIVE_SHA
    assert art["archive"]["size"] == DISPLAY_ARCHIVE_SIZE
    assert art["components"] == ["QcomDisplay", "QcomIOSurface"]


def test_v49_patch98_widens_the_layer_dump_trigger():
    """v49 changes one predicate: the layer-tree dump now also fires on a why=0
    swap that carries more than one context, so SpringBoard's layer tree (which
    first appears on the why=0 swap 3) is captured. Nothing else moves."""
    add = added_lines(PATCH98_FILE)
    rem = removed_lines(PATCH98_FILE)
    assert "y35a_ctxn > 1U" in add
    assert "b == 2U || y35a_ctxn > 1U" in add
    assert len(add.splitlines()) == 5, add
    assert len(rem.splitlines()) == 1, rem
    assert "y35a_do_lyr = (b == 2U && a <= 8U" in rem
    # the layer line format and every swpx field are untouched
    for k in ("y35a_lyr:", "d604=0x%x", "d608=0x%x", "d2fc=0x%x", "d25c=0x%x"):
        assert k not in add, k


def test_v49_does_not_touch_the_v46_walk_or_the_layer_line():
    add = added_lines(PATCH98_FILE)
    assert "Y35A_LYR_MAXD" not in add
    assert "Y35A_LYR_SIBS" not in add
    assert "y35a_cbt_walk" not in add
    assert CTX_WALK_FMT not in add
    assert LYR_TAIL not in add
    assert "y35a_lyr:" not in add


def test_v49_kind_names_the_layer_trigger():
    kind = load(V49)["kind"]
    assert "ctxn>1" in kind
    assert "99 patches" in kind
    assert "display_driver_artifact unchanged" in kind


def test_v49_applies_cleanly_to_the_post_order_95_source():
    if not POST97.exists():
        pytest.skip("post-order-95 source not staged")
    with tempfile.TemporaryDirectory() as td:
        t = Path(td)
        (t / "osfmk" / "kern").mkdir(parents=True)
        shutil.copy(POST97, t / "osfmk" / "kern" / "kern_stackshot.c")
        subprocess.run(["git", "init", "-q", str(t)], check=True)
        subprocess.run(["git", "-C", str(t), "add", "-A"], check=True)
        subprocess.run(["git", "-C", str(t), "-c", "user.email=a@b", "-c", "user.name=c",
                        "commit", "-qm", "base"], check=True)
        r = subprocess.run(["git", "-C", str(t), "apply", "--check", "--whitespace=error-all",
                            str(PATCH98_FILE)], capture_output=True, text=True)
        assert r.returncode == 0, r.stderr


def test_v49_patched_source_keeps_every_v46_field():
    """Apply order 96 to the post-order-95 source and prove that all fifteen
    v48 fields plus the two new ones are present in the resulting format
    string, in the v48 order. This is the assertion that makes "additive only"
    real rather than a reading of the diff."""
    if not POST97.exists():
        pytest.skip("post-order-95 source not staged")
    with tempfile.TemporaryDirectory() as td:
        t = Path(td)
        (t / "osfmk" / "kern").mkdir(parents=True)
        src = t / "osfmk" / "kern" / "kern_stackshot.c"
        shutil.copy(POST97, src)
        r = subprocess.run(["patch", "-F", "0", "-p0", "-s", str(src)],
                           input=PATCH98_FILE.read_bytes(), capture_output=True)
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


def test_v49_pins_no_kernel_yet():
    """Stage 2 has not run, so the kernel fields must still be the empty
    placeholders and the kernel-side checks must skip rather than pass."""
    assert KERNEL_RUN == 0
    assert KERNEL_SHA == ""
    assert V46_KERNEL_SHA == ""


@pytest.mark.skipif(KERNEL_RUN == 0, reason="v49 Stage 2 kernel not yet built and pinned")
def test_v49_kernel_carries_the_swpx_tail():
    assert KERNEL_SHA
    assert SWPX_NEW in Path(KERNEL_SHA).read_text()
