"""M7 v39: v38 patches (0..86, 87 patches) unchanged + order 87
native-y35a-burn-darkboot-v2.patch (bsd/kern/kern_sysctl.c: the
y35a_darkboot write record moves inside if (req->newptr), above the
PRIV_DARKBOOT check, so a write refused with EPERM is recorded before
its goto exit; the v1 block in front of exit: is removed) and order 88
native-y35a-sb-bt-v12.patch (osfmk/kern/kern_stackshot.c: Y35A_SB_T_N 3
-> 2 and the +360s offset dropped from y35a_sb_t_off, so the timer
produces two dumps) = 89 patches.
No display or IOSurface behavior changes: the driver commits of this
version only add bounded log budgets for backboardd (pid 36).
Display driver artifact moves to the first DisplayBundle run on top of
the v39 QcomIOSurface and QcomDisplay commits."""
import hashlib
import json
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts" / "ci"))
import run_native_build  # noqa: E402

V38 = ROOT / "ci/native-build-manifest.r208-ios12-bringup-v38.json"
V38P = ROOT / "ci/native-source-provenance.r208-ios12-bringup-v38.json"
V39 = ROOT / "ci/native-build-manifest.r208-ios12-bringup-v39.json"
V39P = ROOT / "ci/native-source-provenance.r208-ios12-bringup-v39.json"
SB_BT_V11 = "patches/xnu/native-y35a-sb-bt-v11.patch"
SB_BT_V11_SHA = "8d73caffe8302cb3ba80f469782c2698cd216e51759eaf01cd68b8b4139a3b78"
SB_BT_V10 = "patches/xnu/native-y35a-sb-bt-v10.patch"
SB_BT_V10_SHA = "cb474a76f16c5923cbcbe7bcdbc3cbd5d06dd2aa08bec209eabee06087d67310"
BURN_DB_V1 = "patches/xnu/native-y35a-burn-darkboot-v1.patch"
BURN_DB_V1_SHA = "4dd8fd00c53facb651db11c9c663f2681ac81a14087d074589a4f29af17b7d2d"
BURN_DB_V2 = "patches/xnu/native-y35a-burn-darkboot-v2.patch"
SB_BT_V12 = "patches/xnu/native-y35a-sb-bt-v12.patch"
DISPLAY_SHA = "e7cf594da874bea2cffd78422cffde75574e1f1a"
DISPLAY_RUN = 50541214768
DISPLAY_ARTIFACT_ID = 17331033465
DISPLAY_CREATED = "2026-12-19T21:23:39Z"
DISPLAY_ARCHIVE_SHA = "248f4949fccf536b717bddc6479a3a530dfe2d2ef1dc78caac4a8546e9a5a844"
DISPLAY_BUNDLE_SHA = "253e051580bd4f56d1f82c3d11888f4abdf2a027a2cdd14a46f186be8e40735d"


def h(p):
    return hashlib.sha256(Path(p).read_bytes()).hexdigest()


def load(p):
    return json.loads(Path(p).read_text())


def _added(path):
    text = (ROOT / path).read_text()
    added = "\n".join(l[1:] for l in text.splitlines() if l.startswith("+") and not l.startswith("+++"))
    removed = "\n".join(l[1:] for l in text.splitlines() if l.startswith("-") and not l.startswith("---"))
    return text, added, removed


def test_v39_patches_are_v38_plus_darkboot_v2_and_sb_bt_v12():
    m, v38 = load(V39), load(V38)
    b = m["m7_bringup"]
    assert b["patch_count"] == 89 == len(m["patches"])
    assert [p["order"] for p in m["patches"]] == list(range(89))
    assert m["patches"][:87] == v38["patches"]
    e87 = {"order": 87, "path": BURN_DB_V2, "sha256": h(ROOT / BURN_DB_V2), "target_tree": "xnu-source"}
    e88 = {"order": 88, "path": SB_BT_V12, "sha256": h(ROOT / SB_BT_V12), "target_tree": "xnu-source"}
    assert m["patches"][87:] == [e87, e88]
    assert b["order87_entry"] == e87 and b["order88_entry"] == e88
    assert h(ROOT / SB_BT_V11) == SB_BT_V11_SHA
    assert h(ROOT / SB_BT_V10) == SB_BT_V10_SHA
    assert h(ROOT / BURN_DB_V1) == BURN_DB_V1_SHA
    for p in m["patches"]:
        assert h(ROOT / p["path"]) == p["sha256"], p["path"]


def test_darkboot_v2_moves_the_record_above_the_privilege_check():
    text, added, removed = _added(BURN_DB_V2)
    targets = [l for l in text.splitlines() if l.startswith("+++ ")]
    assert targets == ["+++ b/bsd/kern/kern_sysctl.c"]
    fn = text[text.index("@@ -3995,6"):text.index(" exit:")]
    hook = "if (y35a_exec_trace_on()) {"
    check = "if (priv_check_cred(kauth_cred_get(), PRIV_DARKBOOT, 0) != 0) {"
    assert fn.count(hook) == 1 and fn.count(check) == 1
    # the v2 hook is inside if (req->newptr) and above the PRIV_DARKBOOT check
    assert fn.index("\tif (req->newptr) {") < fn.index(hook) < fn.index(check)
    assert "y35a_darkboot: pid=%d val=%d err=%d darkboot=%d ts=0x%llx" in added and added.count("printf(\"y35a_darkboot:") == 1
    assert "(unsigned long long)mach_absolute_time());" in added
    # the v1 block in front of exit: is gone, with its req->newptr guard
    assert "/* y35a_darkboot (v1): opt-in record of a kern.darkboot write. */" in removed
    assert "if (req->newptr != USER_ADDR_NULL && y35a_exec_trace_on()) {" in removed
    assert "(v1):" not in added and "(v2):" in added
    minus = [l for l in text.splitlines() if l.startswith("-") and not l.startswith("---")]
    plus = [l for l in text.splitlines() if l.startswith("+") and not l.startswith("+++")]
    assert len(minus) == 7 and len(plus) == 8
    # nothing after exit: changes: the return and the closing brace are context only
    tail = text[text.index(" exit:"):]
    assert not any(l.startswith("+") or l.startswith("-") for l in tail.splitlines()[1:])


def test_sb_bt_v12_caps_the_timer_at_two_dumps():
    text, added, removed = _added(SB_BT_V12)
    targets = [l for l in text.splitlines() if l.startswith("+++ ")]
    assert targets == ["+++ b/osfmk/kern/kern_stackshot.c"]
    assert "#define Y35A_SB_T_N 2" in added and "#define Y35A_SB_T_N 3" in removed
    assert "360ULL * 19200000ULL" in removed and "360ULL * 19200000ULL" not in added
    assert "\t180ULL * 19200000ULL, 270ULL * 19200000ULL" in added
    assert "\t180ULL * 19200000ULL, 270ULL * 19200000ULL, 360ULL * 19200000ULL" in removed
    # exactly one hunk; the arm sites and the re-arm logic are outside it
    assert len([l for l in text.splitlines() if l.startswith("@@ ")]) == 1
    assert "y35a_sb_tcall" not in added and "y35a_sb_tcall" not in removed
    assert "v12:" in added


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


def test_v39_manifest_and_provenance():
    m, pv, v38, v38p = load(V39), load(V39P), load(V38), load(V38P)
    b = m["m7_bringup"]
    assert b["name"] == "r208-ios12-bringup-v39" and b["base"] == "r208-ios12-bringup-v38"
    assert b["patch_count"] == 89
    assert b["adds"] == [BURN_DB_V2, SB_BT_V12]
    assert b["replaces"] == []
    assert "v39" in m["kind"] and "89 patches" in m["kind"]
    assert "darkboot-v2" in m["kind"] and "sb-bt-v12" in m["kind"]
    assert str(DISPLAY_RUN) in m["kind"]
    assert m["source_provenance"] == "ci/native-source-provenance.r208-ios12-bringup-v39.json"
    assert m["source_provenance_sha256"] == h(V39P)
    assert pv["patches"] == m["patches"] and pv["m7_bringup"] == b
    assert pv["source_provenance_sha256"] == "0" * 64
    old = v38["m7_bringup"]
    for k, v in old.items():
        if k not in ("name", "base", "adds", "replaces", "patch_count", "driver_pins"):
            assert b[k] == v, k
    assert set(b) - set(old) == {"order87_entry", "order88_entry"}
    pins, old_pins = b["driver_pins"], old["driver_pins"]
    changed = {k for k in pins if pins[k] != old_pins.get(k)}
    assert changed == {"display_commit", "display_run_id"}
    assert pins["display_commit"] == DISPLAY_SHA and pins["display_run_id"] == DISPLAY_RUN
    assert pv["m7_bringup"]["driver_pins"] == pins
    for k in ("driver_artifact", "input_driver_artifact", "keystore_driver_artifact"):
        assert m[k] == v38[k], k
        if k in v38p:
            assert pv[k] == m[k], k
    d = m["display_driver_artifact"]
    assert pv["display_driver_artifact"] == d
    assert d["name"] == d["artifact_name"] == f"r208-display-bundle-{DISPLAY_RUN}"
    assert (d["run_id"], d["artifact_id"]) == (DISPLAY_RUN, DISPLAY_ARTIFACT_ID)
    assert d["head_branch"] == "codex/unixnu-ci-package-v2" and d["head_sha"] == DISPLAY_SHA
    assert d["workflow_name"] == "R208 display validation"
    assert d["created_at"] == DISPLAY_CREATED
    assert d["artifact_size_bytes"] == 52626
    assert d["artifact_zip_digest"] == ("sha256:51cba999f9cd3bb50e61c95cae6c3d542e7468998e"
                                        "663c0d0dabe4d440ead66a")
    assert d["archive"]["name"] == "libQcomDisplay.a"
    assert d["archive"]["sha256"] == DISPLAY_ARCHIVE_SHA
    assert d["archive"]["size"] == 139224
    assert d["bundle_manifest"] == {"path": "driver-bundle.json", "sha256": DISPLAY_BUNDLE_SHA}
    assert d["components"] == ["QcomDisplay", "QcomIOSurface"]
    assert list(d) == list(v38["display_driver_artifact"])
    # the pinned archive is a new build, not the v38 one
    assert DISPLAY_ARCHIVE_SHA != v38["display_driver_artifact"]["archive"]["sha256"]
    skip = {"patches", "m7_bringup", "kind", "source_provenance", "source_provenance_sha256",
            "display_driver_artifact"}
    assert {k: v for k, v in m.items() if k not in skip} == {k: v for k, v in v38.items() if k not in skip}
    pskip = {"patches", "m7_bringup", "source_provenance_sha256", "display_driver_artifact"}
    assert {k: v for k, v in pv.items() if k not in pskip} == {k: v for k, v in v38p.items() if k not in pskip}
    run_native_build.validate_native_provenance(m, ROOT)


def test_v1_to_v38_unmodified():
    files = [
        f"ci/native-{k}.r208-ios12-bringup-v{i}.json"
        for i in range(1, 39)
        for k in ("build-manifest", "source-provenance")
    ]
    files = [f for f in files if (ROOT / f).exists()]
    r = subprocess.run(["git", "diff", "--quiet", "HEAD", "--", *files], cwd=ROOT)
    assert r.returncode == 0
