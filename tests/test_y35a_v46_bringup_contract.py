"""M7 v46: the 95 XNU patches (orders 0..94) of v45 are unchanged, byte for byte
and in the same order, and order 95 adds one patch. Order 95,
patches/xnu/native-y35a-cur-bt-v6.patch, replaces the single-chain y35a_lyr
CA::Render::Layer walk (first child only, bounded depth) with a full sibling
walk over the root layer of every attached context, capped at depth 7 and 20
siblings per level under the existing y35a_lrem line budget, and adds the
position doubles at +0x28/+0x30 plus the decoded hidden (bit 24), opaque
(bit 31) and masksToBounds (bit 29) flags of the +0x24 word to the y35a_lyr
line. Nothing else moves: no driver pin changes and the display driver artifact
stays on Stage 1 DisplayBundle run 50571724021 with the same libQcomDisplay.a.

Stage 2 is "UniXNU native build"; the downloaded kernel is pinned by run id
and sha256 once CI finishes, and must carry the v46 y35a_ctx_walk: log line and
the extended y35a_lyr: format alongside the unchanged v45 y35a_lyr_begin: line.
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

V45 = ROOT / "ci/native-build-manifest.r208-ios12-bringup-v45.json"
V45P = ROOT / "ci/native-source-provenance.r208-ios12-bringup-v45.json"
V46 = ROOT / "ci/native-build-manifest.r208-ios12-bringup-v46.json"
V46P = ROOT / "ci/native-source-provenance.r208-ios12-bringup-v46.json"
DISPLAY_SHA = "3b63534ee966dedfcd52cd31ab0739286aa32011"
DISPLAY_RUN = 50571724021
DISPLAY_ARTIFACT_ID = 17343717607
DISPLAY_ARCHIVE_SHA = "6f13853bdb977d3036e8078f5dfdef22f7ecbef43b97011a93ce7a981e322ab7"
DISPLAY_ARCHIVE_SIZE = 145048
PATCH95 = {"order": 95, "path": "patches/xnu/native-y35a-cur-bt-v6.patch",
           "sha256": "e30b58a94e6789bec890704e1a8e808655ce0fbbc2030a19c26b367d5befb627",
           "target_tree": "xnu-source"}
PATCH95_FILE = ROOT / PATCH95["path"]
POST94 = Path("/tmp/w96-build/post-v5.c")
KERNEL_RUN = 0
KERNEL_SHA = ""
V45_KERNEL_SHA = ""
LAYER_FMT_OLD = ("y35a_lyr: ci=%u d=%u p=%u j=%u ptr=0x%llx fl=0x%x lb=0x%llx op=%u "
                 "bg=%x,%x,%x,%x cnt=0x%llx cvt=0x%llx cid=0x%x/%x sub=%u anim=0x%llx "
                 "w=0x%llx h=0x%llx")
LAYER_FMT = (LAYER_FMT_OLD + " px=0x%llx py=0x%llx hid=%u opq=%u msb=%u")
BEGIN_FMT = "y35a_lyr_begin: swap=%u round=%u ctxn=%llu"
CTX_WALK_FMT = "y35a_ctx_walk: swap=%u ci=%u pid=%u rooth=0x%llx lrem=%u"
MAXD = "7U"
SIBS = "20U"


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


def fmt_text(src):
    """Join the C string literals of the y35a_lyr printf format lines."""
    lines = re.sub(r"^[ \t]+", "", src, flags=re.M).splitlines()
    i = next(n for n, ln in enumerate(lines) if ln.startswith('printf("y35a_lyr: '))
    out = [lines[i]]
    n = i + 1
    while not out[-1].rstrip().endswith('\\n",'):
        out.append(lines[n])
        n += 1
    return "y35a_lyr: " + "".join(out).split("y35a_lyr: ", 1)[1].split('\\n"', 1)[0].replace('"', "")


def apply_patch95(post94):
    """Copy post94 to osfmk/kern/kern_stackshot.c in a temp tree, apply order
    95 with -F 0, and return the patched text."""
    with tempfile.TemporaryDirectory() as d:
        f = Path(d) / "osfmk" / "kern" / "kern_stackshot.c"
        f.parent.mkdir(parents=True)
        f.write_bytes(Path(post94).read_bytes())
        r = subprocess.run(["patch", "-F", "0", "-p1", "-i", str(PATCH95_FILE)],
                           cwd=d, capture_output=True, text=True)
        assert r.returncode == 0, r.stdout + r.stderr
        return f.read_text()


def test_v46_patches_are_v45_plus_order_95():
    m, v45 = load(V46), load(V45)
    b = m["m7_bringup"]
    assert b["patch_count"] == 96 == len(m["patches"])
    assert [p["order"] for p in m["patches"]] == list(range(96))
    assert m["patches"][:95] == v45["patches"]
    assert m["patches"][95] == PATCH95
    assert b["adds"] == [PATCH95] and b["replaces"] == []
    assert b["order95_entry"] == PATCH95
    old = v45["m7_bringup"]
    assert set(b) == set(old) | {"order95_entry"}
    assert b["order94_entry"] == old["order94_entry"]
    for k, v in old.items():
        if k not in ("name", "base", "adds", "patch_count"):
            assert b[k] == v, k
    for p in m["patches"]:
        assert h(ROOT / p["path"]) == p["sha256"], p["path"]
    files = {ln.split()[1][2:] for ln in PATCH95_FILE.read_text().splitlines()
             if ln.startswith("--- a/")}
    assert files == {"osfmk/kern/kern_stackshot.c"}
    heads = {ln.split()[1][2:] for ln in PATCH95_FILE.read_text().splitlines()
             if ln.startswith("+++ b/")}
    assert heads == files


def test_v46_manifest_and_provenance():
    m, pv, v45, v45p = load(V46), load(V46P), load(V45), load(V45P)
    b = m["m7_bringup"]
    assert b["name"] == "r208-ios12-bringup-v46" and b["base"] == "r208-ios12-bringup-v45"
    assert "v46" in m["kind"] and "96 patches" in m["kind"]
    assert PATCH95["path"] in m["kind"]
    assert "sibling" in m["kind"] and "y35a_lyr" in m["kind"]
    assert str(DISPLAY_RUN) in m["kind"]
    assert m["source_provenance"] == "ci/native-source-provenance.r208-ios12-bringup-v46.json"
    assert m["source_provenance_sha256"] == h(V46P)
    assert m["source_ref"] == "494ffe1c29d37ca720c37328feb83069c9641b67"
    assert pv["patches"] == m["patches"] and pv["m7_bringup"] == b
    assert pv["source_provenance_sha256"] == "0" * 64
    assert b["driver_pins"] == v45["m7_bringup"]["driver_pins"]
    assert b["driver_pins"]["display_commit"] == DISPLAY_SHA
    assert b["driver_pins"]["display_run_id"] == DISPLAY_RUN
    assert m["display_driver_artifact"] == v45["display_driver_artifact"]
    assert pv["display_driver_artifact"] == m["display_driver_artifact"]
    d = m["display_driver_artifact"]
    assert (d["run_id"], d["artifact_id"]) == (DISPLAY_RUN, DISPLAY_ARTIFACT_ID)
    assert d["archive"] == {"name": "libQcomDisplay.a", "sha256": DISPLAY_ARCHIVE_SHA,
                            "size": DISPLAY_ARCHIVE_SIZE}
    skip = {"patches", "m7_bringup", "kind", "source_provenance", "source_provenance_sha256"}
    assert {k: v for k, v in m.items() if k not in skip} == {k: v for k, v in v45.items() if k not in skip}
    pskip = {"patches", "m7_bringup", "source_provenance_sha256"}
    assert {k: v for k, v in pv.items() if k not in pskip} == {k: v for k, v in v45p.items() if k not in pskip}
    run_native_build.validate_native_provenance(m, ROOT)


def test_v45_files_unmodified():
    files = [f"ci/native-{k}.r208-ios12-bringup-v45.json" for k in ("build-manifest", "source-provenance")]
    r = subprocess.run(["git", "diff", "--quiet", "HEAD", "--", *files], cwd=ROOT)
    assert r.returncode == 0


def test_v46_kernel_pins_are_a_new_build():
    if KERNEL_RUN == 0 or not KERNEL_SHA:
        pytest.skip("v46 Stage 2 kernel not yet built and pinned")
    assert KERNEL_RUN not in (0, DISPLAY_RUN)
    assert KERNEL_SHA and KERNEL_SHA != V45_KERNEL_SHA


def test_order_95_extends_the_layer_line():
    added = added_lines(PATCH95_FILE)
    removed = removed_lines(PATCH95_FILE)
    assert LAYER_FMT_OLD not in removed
    # apply order 95 to the post-order-94 source and read the resulting format
    post94 = POST94
    fmt_src = None
    if post94.is_file():
        fmt_src = apply_patch95(post94)
        assert LAYER_FMT_OLD in fmt_text(fmt_src)
        assert LAYER_FMT in fmt_text(fmt_src)
    # the first two format lines are untouched context, so the old prefix
    # through h=0x%llx stays byte-identical and v44/v45 contract strings still
    # match the binary
    for keep in ('"y35a_lyr: ci=%u d=%u p=%u j=%u ptr=0x%llx fl=0x%x lb=0x%llx op=%u "',
                 '"bg=%x,%x,%x,%x cnt=0x%llx cvt=0x%llx cid=0x%x/%x sub=%u anim=0x%llx "'):
        assert keep not in added and keep not in removed, keep
    # position doubles at +0x28 and +0x30, raw 64-bit payload
    assert "(void)y35a_cbt_read(y35a_lyr + 0x28ULL, &y35a_px, sizeof(y35a_px));" in added
    assert "(void)y35a_cbt_read(y35a_lyr + 0x30ULL, &y35a_py, sizeof(y35a_py));" in added
    # flag decode from the word already read at +0x24
    assert "y35a_hid = (uint32_t)((y35a_lb >> 24) & 1ULL);" in added
    assert "y35a_opq = (uint32_t)((y35a_lb >> 31) & 1ULL);" in added
    assert "y35a_msb = (uint32_t)((y35a_lb >> 29) & 1ULL);" in added
    # every v44 offset read survives unchanged (they are context lines, so check
    # the applied source; the two new reads are checked in `added` above)
    text = fmt_src if fmt_src is not None else added
    for off in ("0x08ULL", "0x10ULL", "0x20ULL", "0x24ULL", "0x50ULL", "0x58ULL",
                "0x60ULL", "0x68ULL", "0x78ULL"):
        assert f"y35a_lyr + {off}" in text, off
        assert f"y35a_lyr + {off}" not in removed, off
    for off in ("y35a_cnt + 0x00ULL", "y35a_cnt + 0x0cULL", "y35a_cnt + 0x10ULL",
                "y35a_subs + 0x0cULL", "y35a_ext + 0x08ULL"):
        assert f"y35a_cbt_read({off}," in text, off
        assert f"y35a_cbt_read({off}," not in removed, off


def test_order_95_walks_every_context_with_both_caps():
    added = added_lines(PATCH95_FILE)
    removed = removed_lines(PATCH95_FILE)
    # caps are named constants with the mandated values
    assert "#define Y35A_LYR_MAXD 7U" in added
    assert "#define Y35A_LYR_SIBS 20U" in added
    # one helper, recursing over all children of a parent
    assert "y35a_cbt_walk(uint32_t y35a_ci, uint64_t y35a_lyr, uint32_t y35a_d," in added
    assert "for (y35a_k = 0; y35a_k < Y35A_LYR_SIBS && y35a_k < y35a_subn &&" in added
    # the recursive call is gated on depth and on the line budget
    assert "y35a_d >= Y35A_LYR_MAXD" in added
    assert "y35a_cbt_walk(y35a_ci, y35a_c, y35a_d + 1U, y35a_j, y35a_k," in added
    # called once per context, for every context, from the root layer
    assert "if (y35a_do_lyr && y35a_crooth != 0 && y35a_lrem > 0) {" in added
    assert "y35a_cbt_walk(y35a_ci, y35a_rlyr, 0U, 0U, 0U, y35a_slide," in added
    # the index-1 special case and the chain walk are gone
    assert "y35a_ci == 1" not in added
    assert "y35a_ci == 1" in removed
    assert "y35a_op4a" not in added
    # the v45 round mechanism and budget survive
    assert "y35a_lyr_round" not in added
    assert "y35a_lyr_done" not in added
    assert "y35a_lyr_round" not in removed
    # the per-context header, printed before the walk
    assert CTX_WALK_FMT in added
    head = added.index(CTX_WALK_FMT)
    walk = added.index("y35a_cbt_walk(y35a_ci, y35a_rlyr")
    assert head < walk


def _downloaded_v46_kernels():
    if KERNEL_RUN == 0 or not KERNEL_SHA:
        return []
    base = Path("/Volumes/Mobile/unixnu-builds")
    if not base.is_dir():
        return []
    found = []
    for k in sorted(base.glob("m7-v46-*/kernel/mach.development.t7001.unstripped")):
        art = k.parent.parent / "kernel-artifact.json"
        if not art.is_file():
            continue
        a = load(art)
        if a.get("run_id") == KERNEL_RUN and a.get("kernel_sha256") == KERNEL_SHA:
            found.append(k)
    return found


def test_downloaded_v46_kernel_is_present_and_identified():
    if KERNEL_RUN == 0 or not KERNEL_SHA:
        pytest.skip("v46 Stage 2 kernel not yet built and pinned")
    kernels = _downloaded_v46_kernels()
    if not Path("/Volumes/Mobile/unixnu-builds").is_dir():
        pytest.skip("unixnu-builds volume not mounted")
    assert kernels, f"no m7-v46 download identified as run {KERNEL_RUN} with sha {KERNEL_SHA}"
    assert len(kernels) == 1, kernels


@pytest.mark.parametrize("kernel", _downloaded_v46_kernels())
def test_downloaded_v46_kernel_carries_the_v46_strings(kernel):
    assert h(kernel) == KERNEL_SHA
    bp = load(kernel.parent.parent / "build-provenance.json")
    assert bp["display_driver_integration"]["archive_sha256"] == DISPLAY_ARCHIVE_SHA
    assert bp["display_driver_integration"]["status"] == "passed"
    assert bp["display_driver_integration"]["missing_symbols"] == []
    strings = shutil.which("strings")
    if not strings:
        pytest.skip("strings unavailable")
    out = subprocess.run([strings, str(kernel)], capture_output=True, text=True, check=True).stdout
    assert LAYER_FMT in out
    assert CTX_WALK_FMT in out
    assert BEGIN_FMT in out
    assert "y35a_ctx:" in out
    assert "y35a_swpx:" in out
