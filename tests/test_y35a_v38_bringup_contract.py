"""M7 v38: v37 patches (0..85, 86 patches) unchanged + order 86
native-y35a-sb-bt-v11.patch (osfmk/kern/kern_stackshot.c: the
timer-triggered y35a_sb_dump walk no longer calls task_threads(), which
returns an array of thread port names, not thread_t; the port names were
passed to thread_deallocate and tripped the "bad thread magic
0x480000001" panic in thread.c. The walk now collects thread_t under
task_lock through queue_iterate(&task->threads), references each thread,
caps the list at 16, unlocks and dumps, then deallocates) = 87 patches.
Selector 0x6 is deliberately not implemented in v38; the QcomIOSurface
change of this version is only the EDR factor pair 0/1 and bounded
observability budgets.
Display driver artifact moves to the first DisplayBundle run on top of
the v38 QcomIOSurface commits."""
import hashlib
import json
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts" / "ci"))
import run_native_build  # noqa: E402

V37 = ROOT / "ci/native-build-manifest.r208-ios12-bringup-v37.json"
V37P = ROOT / "ci/native-source-provenance.r208-ios12-bringup-v37.json"
V38 = ROOT / "ci/native-build-manifest.r208-ios12-bringup-v38.json"
V38P = ROOT / "ci/native-source-provenance.r208-ios12-bringup-v38.json"
SB_BT_V11 = "patches/xnu/native-y35a-sb-bt-v11.patch"
SB_BT_V11_SHA = "8d73caffe8302cb3ba80f469782c2698cd216e51759eaf01cd68b8b4139a3b78"
SB_BT_V10 = "patches/xnu/native-y35a-sb-bt-v10.patch"
SB_BT_V10_SHA = "cb474a76f16c5923cbcbe7bcdbc3cbd5d06dd2aa08bec209eabee06087d67310"
BURN_DB_V1 = "patches/xnu/native-y35a-burn-darkboot-v1.patch"
BURN_DB_V1_SHA = "4dd8fd00c53facb651db11c9c663f2681ac81a14087d074589a4f29af17b7d2d"
DISPLAY_SHA = "62c4c9840f43b8b674628f4374fa83564ad1de1a"
DISPLAY_RUN = 50516503522
DISPLAY_ARTIFACT_ID = 17321132786
DISPLAY_CREATED = "2026-12-20T01:22:04Z"
DISPLAY_ARCHIVE_SHA = "d574d725213610bbc3968bc5a72e05f42bb68043eb9da823291316dc6ea0107c"
DISPLAY_BUNDLE_SHA = "53b67273e0e087729aea33dc7ff9d92ad572999825ee098af7c25f674d42a8f2"


def h(p):
    return hashlib.sha256(Path(p).read_bytes()).hexdigest()


def load(p):
    return json.loads(Path(p).read_text())


def _added(path):
    text = (ROOT / path).read_text()
    added = "\n".join(l[1:] for l in text.splitlines() if l.startswith("+") and not l.startswith("+++"))
    removed = "\n".join(l[1:] for l in text.splitlines() if l.startswith("-") and not l.startswith("---"))
    return text, added, removed


def test_v38_patches_are_v37_plus_sb_bt_v11():
    m, v37 = load(V38), load(V37)
    assert m["m7_bringup"]["patch_count"] == 87 == len(m["patches"])
    assert [p["order"] for p in m["patches"]] == list(range(87))
    assert m["patches"][:86] == v37["patches"]
    e86 = {"order": 86, "path": SB_BT_V11, "sha256": SB_BT_V11_SHA, "target_tree": "xnu-source"}
    assert m["patches"][86] == e86
    assert m["m7_bringup"]["order86_entry"] == e86
    assert h(ROOT / SB_BT_V11) == SB_BT_V11_SHA
    assert h(ROOT / SB_BT_V10) == SB_BT_V10_SHA
    assert h(ROOT / BURN_DB_V1) == BURN_DB_V1_SHA
    for p in m["patches"]:
        assert h(ROOT / p["path"]) == p["sha256"], p["path"]


def test_sb_bt_v11_walks_task_threads_under_task_lock():
    text, added, removed = _added(SB_BT_V11)
    targets = [l for l in text.splitlines() if l.startswith("+++ ")]
    assert targets == ["+++ b/osfmk/kern/kern_stackshot.c"]
    # task_threads() returned thread port names, not thread_t; it is gone
    assert "task_threads(y35a_task" not in added
    assert "task_threads(y35a_task" in removed
    assert "extern int               task_threads(" in removed
    assert "kfree(y35a_tl," in removed and "kfree(y35a_tl," not in added
    # the walk is a local 16-slot thread_t array filled under task_lock
    assert re.search(r"thread_t\s+y35a_tl\[Y35A_SB_T_THREADS\];", added)
    assert re.search(r"unsigned int\s+y35a_tn = 0;", added)
    assert re.search(r"#define\s+Y35A_SB_T_THREADS\s+16\b", added)
    walk = text[text.index("\ttask_lock(y35a_task);"):]
    order = ["task_lock(y35a_task);", "y35a_task->active",
             "queue_iterate(&y35a_task->threads, y35a_th, thread_t, task_threads)",
             "if (y35a_tn >= Y35A_SB_T_THREADS) {",
             "thread_reference(y35a_th);", "y35a_tl[y35a_tn++] = y35a_th;",
             "task_unlock(y35a_task);"]
    pos = [walk.index(s) for s in order]
    assert pos == sorted(pos)
    assert walk.index("task_unlock(y35a_task);") < walk.index("y35a_sb_timer_thread(")
    # every collected thread is released after its dump
    assert walk.index("thread_deallocate(y35a_tl[y35a_i]);") > walk.index("y35a_sb_timer_thread(")
    # v11 only replaces the thread walk; the dump header and the arm sites of
    # v10 are outside its hunks and stay as v10 shipped them
    assert "v11:" in added


def test_v38_manifest_and_provenance():
    m, pv, v37, v37p = load(V38), load(V38P), load(V37), load(V37P)
    b = m["m7_bringup"]
    assert b["name"] == "r208-ios12-bringup-v38" and b["base"] == "r208-ios12-bringup-v37"
    assert b["patch_count"] == 87
    assert b["adds"] == [SB_BT_V11]
    assert b["replaces"] == []
    assert "v38" in m["kind"] and "87 patches" in m["kind"]
    assert "sb-bt-v11" in m["kind"]
    assert str(DISPLAY_RUN) in m["kind"]
    assert m["source_provenance"] == "ci/native-source-provenance.r208-ios12-bringup-v38.json"
    assert m["source_provenance_sha256"] == h(V38P)
    assert pv["patches"] == m["patches"] and pv["m7_bringup"] == b
    assert pv["source_provenance_sha256"] == "0" * 64
    old = v37["m7_bringup"]
    for k, v in old.items():
        if k not in ("name", "base", "adds", "replaces", "patch_count", "driver_pins"):
            assert b[k] == v, k
    assert set(b) - set(old) == {"order86_entry"}
    pins, old_pins = b["driver_pins"], old["driver_pins"]
    changed = {k for k in pins if pins[k] != old_pins.get(k)}
    assert changed == {"display_commit", "display_run_id"}
    assert pins["display_commit"] == DISPLAY_SHA and pins["display_run_id"] == DISPLAY_RUN
    assert pv["m7_bringup"]["driver_pins"] == pins
    for k in ("driver_artifact", "input_driver_artifact", "keystore_driver_artifact"):
        assert m[k] == v37[k], k
        if k in v37p:
            assert pv[k] == m[k], k
    d = m["display_driver_artifact"]
    assert pv["display_driver_artifact"] == d
    assert d["name"] == d["artifact_name"] == f"r208-display-bundle-{DISPLAY_RUN}"
    assert (d["run_id"], d["artifact_id"]) == (DISPLAY_RUN, DISPLAY_ARTIFACT_ID)
    assert d["head_branch"] == "codex/unixnu-ci-package-v2" and d["head_sha"] == DISPLAY_SHA
    assert d["workflow_name"] == "R208 display validation"
    assert d["created_at"] == DISPLAY_CREATED
    assert d["archive"]["name"] == "libQcomDisplay.a"
    assert d["archive"]["sha256"] == DISPLAY_ARCHIVE_SHA
    assert d["bundle_manifest"] == {"path": "driver-bundle.json", "sha256": DISPLAY_BUNDLE_SHA}
    assert d["components"] == ["QcomDisplay", "QcomIOSurface"]
    assert list(d) == list(v37["display_driver_artifact"])
    skip = {"patches", "m7_bringup", "kind", "source_provenance", "source_provenance_sha256",
            "display_driver_artifact"}
    assert {k: v for k, v in m.items() if k not in skip} == {k: v for k, v in v37.items() if k not in skip}
    pskip = {"patches", "m7_bringup", "source_provenance_sha256", "display_driver_artifact"}
    assert {k: v for k, v in pv.items() if k not in pskip} == {k: v for k, v in v37p.items() if k not in pskip}
    run_native_build.validate_native_provenance(m, ROOT)


def test_v1_to_v37_unmodified():
    files = [
        f"ci/native-{k}.r208-ios12-bringup-v{i}.json"
        for i in range(1, 38)
        for k in ("build-manifest", "source-provenance")
    ]
    files = [f for f in files if (ROOT / f).exists()]
    r = subprocess.run(["git", "diff", "--quiet", "HEAD", "--", *files], cwd=ROOT)
    assert r.returncode == 0
