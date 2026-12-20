"""M7 v45: the 93 XNU patches (orders 0..92) of v44 are unchanged, byte for byte
and in the same order, and orders 93 and 94 add two patches. Order 93,
patches/xnu/native-y35a-pageout-shortage-fail-closed-v1.patch, puts the
vm_pageout_scan page-shortage jetsam kill behind the compile-time switch
VM_PAGEOUT_SHORTAGE_KILL (0: force_anonymous = TRUE, 1: stock
memorystatus_kill_on_VM_page_shortage(FALSE)). Order 94,
patches/xnu/native-y35a-cur-bt-v5.patch, repeats the y35a_lyr CA::Render::Layer
tree dump on the first six why=2 swaps whose swap number a is at most 8, each
round with a fresh 96-then-40 line budget and a y35a_lyr_begin header. Nothing
else moves: no driver pin changes and the display driver artifact stays on
Stage 1 DisplayBundle run 50571724021 with the same libQcomDisplay.a.

Stage 2 is "UniXNU native build"; the downloaded kernel is pinned by run id
and sha256 once CI finishes, and must carry the v45 y35a_lyr_begin: log line
alongside the unchanged v44 y35a_lyr: format."""
import hashlib
import json
import shutil
import subprocess
import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts" / "ci"))
import run_native_build  # noqa: E402

V44 = ROOT / "ci/native-build-manifest.r208-ios12-bringup-v44.json"
V44P = ROOT / "ci/native-source-provenance.r208-ios12-bringup-v44.json"
V45 = ROOT / "ci/native-build-manifest.r208-ios12-bringup-v45.json"
V45P = ROOT / "ci/native-source-provenance.r208-ios12-bringup-v45.json"
DISPLAY_SHA = "3b63534ee966dedfcd52cd31ab0739286aa32011"
DISPLAY_RUN = 50571724021
DISPLAY_ARTIFACT_ID = 17343717607
DISPLAY_ARCHIVE_SHA = "6f13853bdb977d3036e8078f5dfdef22f7ecbef43b97011a93ce7a981e322ab7"
DISPLAY_ARCHIVE_SIZE = 145048
PATCH93 = {"order": 93,
           "path": "patches/xnu/native-y35a-pageout-shortage-fail-closed-v1.patch",
           "sha256": "adbf0c0c9329f2791379565b636a018b82c01c110376e22775fd31c568fc114e",
           "target_tree": "xnu-source"}
PATCH94 = {"order": 94, "path": "patches/xnu/native-y35a-cur-bt-v5.patch",
           "sha256": "cc2e4cbb70f47ba9cbc2d55d3a26c4dcc7b7f39099538c6ad502daa30950f0ae",
           "target_tree": "xnu-source"}
PATCH93_FILE = ROOT / PATCH93["path"]
PATCH94_FILE = ROOT / PATCH94["path"]
KERNEL_RUN = 0
KERNEL_SHA = ""
V44_KERNEL_SHA = "323c15bf2f721432da83b5e17a3b8ced6a8fd5932cfca81dc8ec63ea10a99ea6"
LAYER_FMT = ("y35a_lyr: ci=%u d=%u p=%u j=%u ptr=0x%llx fl=0x%x lb=0x%llx op=%u "
             "bg=%x,%x,%x,%x cnt=0x%llx cvt=0x%llx cid=0x%x/%x sub=%u anim=0x%llx "
             "w=0x%llx h=0x%llx")
BEGIN_FMT = "y35a_lyr_begin: swap=%u round=%u ctxn=%llu"


def h(p):
    return hashlib.sha256(Path(p).read_bytes()).hexdigest()


def load(p):
    return json.loads(Path(p).read_text())


def added_lines(p):
    return "\n".join(ln for ln in Path(p).read_text().splitlines()
                     if ln.startswith("+") and not ln.startswith("+++"))


def test_v45_patches_are_v44_plus_orders_93_94():
    m, v44 = load(V45), load(V44)
    b = m["m7_bringup"]
    assert b["patch_count"] == 95 == len(m["patches"])
    assert [p["order"] for p in m["patches"]] == list(range(95))
    assert m["patches"][:93] == v44["patches"]
    assert m["patches"][93] == PATCH93
    assert m["patches"][94] == PATCH94
    assert b["adds"] == [PATCH93, PATCH94] and b["replaces"] == []
    assert b["order93_entry"] == PATCH93 and b["order94_entry"] == PATCH94
    old = v44["m7_bringup"]
    assert set(b) == set(old) | {"order93_entry", "order94_entry"}
    for k, v in old.items():
        if k not in ("name", "base", "adds", "patch_count"):
            assert b[k] == v, k
    for p in m["patches"]:
        assert h(ROOT / p["path"]) == p["sha256"], p["path"]
    for patch, target in ((PATCH93_FILE, {"osfmk/vm/vm_pageout.c"}),
                          (PATCH94_FILE, {"osfmk/kern/kern_stackshot.c"})):
        files = {ln.split()[1][2:] for ln in patch.read_text().splitlines()
                 if ln.startswith("--- a/")}
        assert files == target
        heads = {ln.split()[1][2:] for ln in patch.read_text().splitlines()
                 if ln.startswith("+++ b/")}
        assert heads == target


def test_v45_manifest_and_provenance():
    m, pv, v44, v44p = load(V45), load(V45P), load(V44), load(V44P)
    b = m["m7_bringup"]
    assert b["name"] == "r208-ios12-bringup-v45" and b["base"] == "r208-ios12-bringup-v44"
    assert "v45" in m["kind"] and "95 patches" in m["kind"]
    assert PATCH93["path"] in m["kind"] and PATCH94["path"] in m["kind"]
    assert "VM_PAGEOUT_SHORTAGE_KILL" in m["kind"] and "y35a_lyr" in m["kind"]
    assert str(DISPLAY_RUN) in m["kind"]
    assert m["source_provenance"] == "ci/native-source-provenance.r208-ios12-bringup-v45.json"
    assert m["source_provenance_sha256"] == h(V45P)
    assert m["source_ref"] == "494ffe1c29d37ca720c37328feb83069c9641b67"
    assert pv["patches"] == m["patches"] and pv["m7_bringup"] == b
    assert pv["source_provenance_sha256"] == "0" * 64
    assert b["driver_pins"] == v44["m7_bringup"]["driver_pins"]
    assert b["driver_pins"]["display_commit"] == DISPLAY_SHA
    assert b["driver_pins"]["display_run_id"] == DISPLAY_RUN
    assert m["display_driver_artifact"] == v44["display_driver_artifact"]
    assert pv["display_driver_artifact"] == m["display_driver_artifact"]
    d = m["display_driver_artifact"]
    assert (d["run_id"], d["artifact_id"]) == (DISPLAY_RUN, DISPLAY_ARTIFACT_ID)
    assert d["archive"] == {"name": "libQcomDisplay.a", "sha256": DISPLAY_ARCHIVE_SHA,
                            "size": DISPLAY_ARCHIVE_SIZE}
    skip = {"patches", "m7_bringup", "kind", "source_provenance", "source_provenance_sha256"}
    assert {k: v for k, v in m.items() if k not in skip} == {k: v for k, v in v44.items() if k not in skip}
    pskip = {"patches", "m7_bringup", "source_provenance_sha256"}
    assert {k: v for k, v in pv.items() if k not in pskip} == {k: v for k, v in v44p.items() if k not in pskip}
    run_native_build.validate_native_provenance(m, ROOT)


def test_v44_files_unmodified():
    files = [f"ci/native-{k}.r208-ios12-bringup-v44.json" for k in ("build-manifest", "source-provenance")]
    r = subprocess.run(["git", "diff", "--quiet", "HEAD", "--", *files], cwd=ROOT)
    assert r.returncode == 0


def test_v45_kernel_pins_are_a_new_build():
    if KERNEL_RUN == 0 or not KERNEL_SHA:
        pytest.skip("v45 Stage 2 kernel not yet built and pinned")
    assert KERNEL_RUN not in (0, DISPLAY_RUN)
    assert KERNEL_SHA and KERNEL_SHA != V44_KERNEL_SHA


def _patch_hunks(text):
    """Return [(old_start, old_len, [body lines with prefix])] for each hunk."""
    hunks, cur = [], None
    for ln in text.splitlines():
        if ln.startswith("@@"):
            head = ln.split("@@")[1].strip()
            old = head.split(" ")[0]
            start = int(old[1:].split(",")[0])
            length = int(old[1:].split(",")[1]) if "," in old else 1
            cur = []
            hunks.append((start, length, cur))
            continue
        if ln.startswith("diff --git") or ln.startswith("--- ") or ln.startswith("+++ "):
            cur = None
            continue
        if cur is not None:
            cur.append(ln)
    return hunks


def test_order_93_gates_the_shortage_kill():
    text = PATCH93_FILE.read_text()
    added = added_lines(PATCH93_FILE)
    assert "#define VM_PAGEOUT_SHORTAGE_KILL 0" in added
    assert "#if VM_PAGEOUT_SHORTAGE_KILL" in added
    assert "#else /* !VM_PAGEOUT_SHORTAGE_KILL */" in added
    assert "#endif /* VM_PAGEOUT_SHORTAGE_KILL */" in added

    # The stock kill body is not rewritten: the patch shows it as unchanged
    # context, split across two adjacent hunks with the
    # memorystatus_kill_on_VM_page_shortage(FALSE) call itself sitting in the
    # untouched gap between them (old lines 3101..3105). So the patch must never
    # carry that call on a + or - line, and the switch must open in the earlier
    # hunk and close in the later one, enclosing the whole body.
    changed = [ln for ln in text.splitlines()
               if ln[:1] in ("+", "-") and not ln.startswith(("+++ ", "--- "))]
    assert not any("memorystatus_kill_on_VM_page_shortage" in ln for ln in changed)
    assert text.count("memorystatus_kill_on_VM_page_shortage") == 0
    removed = [ln for ln in text.splitlines() if ln.startswith("-") and not ln.startswith("---")]
    assert removed == []

    hunks = _patch_hunks(text)
    switch = [(i, s, l, body) for i, (s, l, body) in enumerate(hunks)
              if any(ln[1:].startswith("#if VM_PAGEOUT_SHORTAGE_KILL") for ln in body)]
    assert len(switch) == 1
    i_open, open_start, open_len, open_body = switch[0]
    i_close = i_open + 1
    assert i_close < len(hunks)
    close_start, close_len, close_body = hunks[i_close]

    # Opening hunk: the #if is added after the limit recomputation and before the
    # stock body, whose first lines follow it as unchanged context.
    j = next(n for n, ln in enumerate(open_body)
             if ln[1:].startswith("#if VM_PAGEOUT_SHORTAGE_KILL"))
    assert open_body[j].startswith("+#if VM_PAGEOUT_SHORTAGE_KILL")
    before = open_body[:j]
    assert any("vm_pageout_inactive_external_forced_reactivate_limit = vm_page_active_count + vm_page_inactive_count;" in ln
               for ln in before)
    after = open_body[j + 1:]
    for stock in ("assert(object);", "vm_object_unlock(object);", "vm_page_unlock_queues();"):
        hits = [ln for ln in after if stock in ln]
        assert hits, stock
        assert all(ln.startswith(" ") for ln in hits), stock

    # Gap between the hunks: the kill call lives here, untouched.
    gap_first = open_start + open_len
    assert close_start - gap_first == 5, (gap_first, close_start)
    assert gap_first <= 3105 < close_start

    # Closing hunk: the stock tail follows as unchanged context, then the added
    # #else, the comment, the single statement, and the added #endif.
    k = next(n for n, ln in enumerate(close_body)
             if ln[1:].startswith("#else /* !VM_PAGEOUT_SHORTAGE_KILL"))
    assert close_body[k].startswith("+#else /* !VM_PAGEOUT_SHORTAGE_KILL */")
    tail = close_body[:k]
    for stock in ("vm_page_lock_queues();", "delayed_unlock = 1;"):
        hits = [ln for ln in tail if stock in ln]
        assert hits, stock
        assert all(ln.startswith(" ") for ln in hits), stock
    rest = close_body[k + 1:]
    i_end = next(n for n, ln in enumerate(rest)
                 if ln[1:].startswith("#endif /* VM_PAGEOUT_SHORTAGE_KILL"))
    assert rest[i_end].startswith("+#endif /* VM_PAGEOUT_SHORTAGE_KILL */")
    false_arm = rest[:i_end]
    assert all(ln.startswith("+") for ln in false_arm), false_arm
    assert any(ln.lstrip("+").strip() == "force_anonymous = TRUE;" for ln in false_arm)
    assert sum(1 for ln in false_arm if ln.lstrip("+").strip().startswith("/*")) == 1


def test_order_94_repeats_the_layer_dump():
    text = PATCH94_FILE.read_text()
    added = added_lines(PATCH94_FILE)
    for needle in (
        "static uint32_t y35a_lyr_round = 0;",
        "uint32_t y35a_do_lyr = (b == 2U && a <= 8U && y35a_lyr_round < 6U) ? 1U : 0U;",
        "uint32_t y35a_lrem = (y35a_lyr_round == 0U) ? 96U : 40U;",
        'printf("y35a_lyr_begin: swap=%u round=%u ctxn=%llu\\n",',
        "y35a_lyr_round++;",
    ):
        assert needle in added, needle
    # the one-shot flag is gone and the per-layer format is untouched
    removed = [ln for ln in text.splitlines() if ln.startswith("-") and not ln.startswith("---")]
    assert any("static int y35a_lyr_done = 0;" in ln for ln in removed)
    assert "y35a_lyr_done" not in added
    assert "y35a_lyr: ci=%u" not in added and LAYER_FMT not in added


def _downloaded_v45_kernels():
    if KERNEL_RUN == 0 or not KERNEL_SHA:
        return []
    base = Path("/Volumes/Mobile/unixnu-builds")
    if not base.is_dir():
        return []
    found = []
    for k in sorted(base.glob("m7-v45-*/kernel/mach.development.t7001.unstripped")):
        art = k.parent.parent / "kernel-artifact.json"
        if not art.is_file():
            continue
        a = load(art)
        if a.get("run_id") == KERNEL_RUN and a.get("kernel_sha256") == KERNEL_SHA:
            found.append(k)
    return found


def test_downloaded_v45_kernel_is_present_and_identified():
    if KERNEL_RUN == 0 or not KERNEL_SHA:
        pytest.skip("v45 Stage 2 kernel not yet built and pinned")
    kernels = _downloaded_v45_kernels()
    if not Path("/Volumes/Mobile/unixnu-builds").is_dir():
        pytest.skip("unixnu-builds volume not mounted")
    assert kernels, f"no m7-v45 download identified as run {KERNEL_RUN} with sha {KERNEL_SHA}"
    assert len(kernels) == 1, kernels


@pytest.mark.parametrize("kernel", _downloaded_v45_kernels())
def test_downloaded_v45_kernel_carries_the_v45_strings(kernel):
    assert h(kernel) == KERNEL_SHA
    bp = load(kernel.parent.parent / "build-provenance.json")
    assert bp["display_driver_integration"]["archive_sha256"] == DISPLAY_ARCHIVE_SHA
    assert bp["display_driver_integration"]["status"] == "passed"
    assert bp["display_driver_integration"]["missing_symbols"] == []
    strings = shutil.which("strings")
    if not strings:
        pytest.skip("strings unavailable")
    out = subprocess.run([strings, str(kernel)], capture_output=True, text=True, check=True).stdout
    assert BEGIN_FMT in out
    assert LAYER_FMT in out
    assert "y35a_ctx:" in out
    assert "y35a_swpx:" in out
