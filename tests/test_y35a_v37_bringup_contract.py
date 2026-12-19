"""M7 v37: v36 patches (0..83, 84 patches) unchanged + order 84
native-y35a-sb-bt-v10.patch (osfmk/kern/kern_stackshot.c +
bsd/kern/kern_exec.c: thread_call timer dumps of y35a_sb_dump at
+180/+270/+360s from the first SpringBoard exec or first ReportCrash dump,
printed with src=t, independent of ReportCrash asking for a stackshot;
ReportCrash dumps print src=r and keep their own gap counter; Setup
(class 10) joins the 6-thread high-cap set) + order 85
native-y35a-burn-darkboot-v1.patch (osfmk/kern/thread.c y35a_burn PC/LR
line before "caught burning CPU", bsd/kern/kern_sysctl.c y35a_darkboot
line on a kern.darkboot write) = 86 patches.
Display driver artifact moves to DisplayBundle run 50502450337 (W78-1:
vsync heartbeat every 2048 delivered ticks, about one line per 34 s)."""
import hashlib
import json
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts" / "ci"))
import run_native_build  # noqa: E402

V36 = ROOT / "ci/native-build-manifest.r208-ios12-bringup-v36.json"
V36P = ROOT / "ci/native-source-provenance.r208-ios12-bringup-v36.json"
V37 = ROOT / "ci/native-build-manifest.r208-ios12-bringup-v37.json"
V37P = ROOT / "ci/native-source-provenance.r208-ios12-bringup-v37.json"
SB_BT_V10 = "patches/xnu/native-y35a-sb-bt-v10.patch"
SB_BT_V10_SHA = "cb474a76f16c5923cbcbe7bcdbc3cbd5d06dd2aa08bec209eabee06087d67310"
BURN_DB_V1 = "patches/xnu/native-y35a-burn-darkboot-v1.patch"
BURN_DB_V1_SHA = "4dd8fd00c53facb651db11c9c663f2681ac81a14087d074589a4f29af17b7d2d"
DISPLAY_SHA = "83c112a7ad1b04508ab9276c6ef2743cbb1d74fb"
DISPLAY_RUN = 50502450337
DISPLAY_ARTIFACT_ID = 17315751573
DISPLAY_ARCHIVE_SHA = "5ec0f0935e008e6d44c970bce268f0f25a0912eac5e199dcffb4a7a6ee0f52f3"
DISPLAY_BUNDLE_SHA = "e16405b06711cdf1ecde8debb652d20c79a7d2871dc1960c5aa5fcd4185424b5"


def h(p):
    return hashlib.sha256(Path(p).read_bytes()).hexdigest()


def load(p):
    return json.loads(Path(p).read_text())


def _added(path):
    text = (ROOT / path).read_text()
    added = "\n".join(l[1:] for l in text.splitlines() if l.startswith("+") and not l.startswith("+++"))
    removed = "\n".join(l[1:] for l in text.splitlines() if l.startswith("-") and not l.startswith("---"))
    return text, added, removed


def test_v37_patches_are_v36_plus_v10_and_burn_darkboot():
    m, v36 = load(V37), load(V36)
    assert m["m7_bringup"]["patch_count"] == 86 == len(m["patches"])
    assert [p["order"] for p in m["patches"]] == list(range(86))
    assert m["patches"][:84] == v36["patches"]
    e84, e85 = m["patches"][84], m["patches"][85]
    assert e84 == {"order": 84, "path": SB_BT_V10, "sha256": SB_BT_V10_SHA, "target_tree": "xnu-source"}
    assert e85 == {"order": 85, "path": BURN_DB_V1, "sha256": BURN_DB_V1_SHA, "target_tree": "xnu-source"}
    assert m["m7_bringup"]["order84_entry"] == e84
    assert m["m7_bringup"]["order85_entry"] == e85
    assert h(ROOT / SB_BT_V10) == SB_BT_V10_SHA
    assert h(ROOT / BURN_DB_V1) == BURN_DB_V1_SHA
    for p in m["patches"]:
        assert h(ROOT / p["path"]) == p["sha256"], p["path"]


def test_sb_bt_v10_timer_dumps_and_setup_high_cap():
    text, added, removed = _added(SB_BT_V10)
    targets = [l for l in text.splitlines() if l.startswith("+++ ")]
    assert targets == ["+++ b/osfmk/kern/kern_stackshot.c", "+++ b/bsd/kern/kern_exec.c"]
    # three timer dumps at +180s, +270s, +360s on the 19.2 MHz tick base
    assert re.search(r"#define\s+Y35A_SB_T_N\s+3\b", added)
    assert re.search(r"180ULL \* 19200000ULL, 270ULL \* 19200000ULL, 360ULL \* 19200000ULL", added)
    assert re.search(r"static volatile SInt32\s+y35a_sb_t_runs = Y35A_SB_T_N;", added)
    assert "y35a_sb_tcall = thread_call_allocate(y35a_sb_timer_fn, NULL);" in added
    assert "thread_call_enter_delayed(y35a_sb_tcall, y35a_now + y35a_sb_t_off[0]);" in added
    assert "thread_call_enter_delayed(y35a_sb_tcall, y35a_sb_t0 + y35a_sb_t_off[y35a_idx]);" in added
    # armed once, from SpringBoard exec (e) or the first ReportCrash dump (r)
    assert "OSCompareAndSwap(0, 1, &y35a_sb_t_armed)" in added
    assert "y35a_sb_timer_arm('e');" in added
    assert "y35a_sb_timer_arm('r');" in added
    assert 'strncmp(p->p_comm, "SpringBoard", 11) == 0' in added
    # the timer walk runs in thread context under the stackshot mutex,
    # through proc_iterate + task_threads, never through a stackshot request
    call = text.index("proc_iterate(1U << 0, y35a_sb_timer_proc, NULL, NULL, NULL);")
    lock = text.rindex("STACKSHOT_SUBSYS_LOCK();", 0, call)
    unlock = text.index("STACKSHOT_SUBSYS_UNLOCK();", call)
    assert lock < call < unlock
    # proc_exiting and task_threads have no header visible from osfmk, so both
    # are declared here; kfree is the two-argument kalloc.h macro
    assert "task_threads(y35a_task, &y35a_tl, &y35a_tn) != 0" in added
    assert "extern int               proc_exiting(void *p);" in added
    assert "extern int               task_threads(task_t task, thread_act_array_t *out," in added
    assert "extern void              kfree(void *addr, vm_size_t size);" not in text
    # the stackshot mutex and its lock macros are declared above the timer
    # callout, and only once in the file
    mutex_decl = "static lck_mtx_t        stackshot_subsys_mutex;"
    assert added.count(mutex_decl) == 1 and removed.count(mutex_decl) == 1
    assert text.index(mutex_decl) < text.index("y35a_sb_timer_fn(thread_call_param_t")
    for macro in ("#define STACKSHOT_SUBSYS_LOCK()", "#define STACKSHOT_SUBSYS_TRY_LOCK()",
                  "#define STACKSHOT_SUBSYS_UNLOCK()"):
        assert added.count(macro) == 1 and removed.count(macro) == 1
    assert "thread_deallocate(y35a_tl[y35a_i]);" in added
    assert "kfree(y35a_tl," in added
    assert "stack_snapshot" not in added
    # dump header carries the source; timer prints src=t, ReportCrash src=r
    assert 'printf("y35a_sb_dump: seq=%u ts=0x%llx src=%c\\n",' in added
    assert "y35a_sb_print('t', mach_absolute_time());" in added
    assert "y35a_sb_print('r', y35a_sb_last_dump);" in added
    assert 'printf("y35a_sb_dump: seq=%u ts=0x%llx\\n",' in removed
    # the ReportCrash gap keeps counting only its own dumps
    assert "if (y35a_sb_r_seq >= 2) {" in added
    assert "if (y35a_sb_dump_seq >= 2) {" in removed
    assert "y35a_sb_r_seq++;" in added
    # Setup (class 10) joins the 6-thread high-cap set through the shared cap
    cap = re.search(r"#define\s+Y35A_SB_BT_CAP\(y35a_bp\) \\\n.*?Y35A_SB_BT_PER_PROC\)", added, re.S)
    assert cap
    for cls in (0, 1, 4, 10, 11, 14):
        assert f"(y35a_bp) == {cls}" in cap.group(0)
    assert "(y35a_bp) == 2)" not in cap.group(0)
    assert "y35a_sb_bt_pn[y35a_bp] < Y35A_SB_BT_CAP(y35a_bp)" in added
    assert "(y35a_bp) == 10 ||" in cap.group(0)
    assert "v10:" in added


def test_burn_darkboot_v1_hooks():
    text, added, removed = _added(BURN_DB_V1)
    targets = [l for l in text.splitlines() if l.startswith("+++ ")]
    assert targets == ["+++ b/osfmk/kern/thread.c", "+++ b/bsd/kern/kern_sysctl.c"]
    assert removed.strip() == ""
    assert 'printf("y35a_burn: pid=%d tid=%llu pc=0x%llx lr=0x%llx\\n",' in added
    assert "arm_saved_state_t *y35a_ss = get_user_regs(thread);" in added
    assert "if (y35a_ss != NULL) {" in added
    assert "get_saved_state_pc(y35a_ss)" in added and "get_saved_state_lr(y35a_ss)" in added
    # the burn line is printed right before the first "caught burning CPU" line
    burn = text.index('printf("y35a_burn: pid=%d tid=%llu pc=0x%llx lr=0x%llx')
    cpu = text.index('printf("process %s[%d] thread %llu caught burning CPU! "', burn)
    assert cpu - burn < 600 and "caught burning CPU" not in text[burn:cpu]
    assert 'printf("y35a_darkboot: pid=%d val=%d err=%d darkboot=%d ts=0x%llx\\n",' in added
    assert "if (req->newptr != USER_ADDR_NULL && y35a_exec_trace_on()) {" in added
    hook = text.index("y35a_darkboot: pid=%d val=%d err=%d darkboot=%d ts=0x%llx")
    ret = text.index("return err;", text.index(" exit:", hook))
    assert ret - hook < 500
    # both hooks are opt-in through the same boot-arg as the other y35a output
    assert added.count("y35a_exec_trace_on()") == 2


def test_v37_manifest_and_provenance():
    m, pv, v35, v35p = load(V37), load(V37P), load(V36), load(V36P)
    b = m["m7_bringup"]
    assert b["name"] == "r208-ios12-bringup-v37" and b["base"] == "r208-ios12-bringup-v36"
    assert b["patch_count"] == 86
    assert b["adds"] == [SB_BT_V10, BURN_DB_V1]
    assert b["replaces"] == []
    assert "v37" in m["kind"] and "86 patches" in m["kind"]
    assert str(DISPLAY_RUN) in m["kind"]
    assert m["source_provenance"] == "ci/native-source-provenance.r208-ios12-bringup-v37.json"
    assert m["source_provenance_sha256"] == h(V37P)
    assert pv["patches"] == m["patches"] and pv["m7_bringup"] == b
    assert pv["source_provenance_sha256"] == "0" * 64
    old = v35["m7_bringup"]
    for k, v in old.items():
        if k not in ("name", "base", "adds", "replaces", "patch_count", "driver_pins"):
            assert b[k] == v, k
    assert set(b) - set(old) == {"order84_entry", "order85_entry"}
    pins, old_pins = b["driver_pins"], old["driver_pins"]
    changed = {k for k in pins if pins[k] != old_pins.get(k)}
    assert changed == {"display_commit", "display_run_id"}
    assert pins["display_commit"] == DISPLAY_SHA and pins["display_run_id"] == DISPLAY_RUN
    assert pv["m7_bringup"]["driver_pins"] == pins
    for k in ("driver_artifact", "input_driver_artifact", "keystore_driver_artifact"):
        assert m[k] == v35[k], k
        if k in v35p:
            assert pv[k] == m[k], k
    d = m["display_driver_artifact"]
    assert pv["display_driver_artifact"] == d
    assert d["name"] == d["artifact_name"] == f"r208-display-bundle-{DISPLAY_RUN}"
    assert (d["run_id"], d["artifact_id"]) == (DISPLAY_RUN, DISPLAY_ARTIFACT_ID)
    assert d["artifact_size_bytes"] == 50563
    assert d["artifact_zip_digest"] == "sha256:3cfcc3efed85c6ac48869cde33a726cc13802f9eb3e1eab583b22c73ea08ce30"
    assert d["head_branch"] == "codex/unixnu-ci-package-v2" and d["head_sha"] == DISPLAY_SHA
    assert d["workflow_name"] == "R208 display validation"
    assert d["created_at"] == "2026-12-19T15:03:38Z"
    assert d["archive"] == {
        "name": "libQcomDisplay.a",
        "path": "libQcomDisplay.a",
        "sha256": DISPLAY_ARCHIVE_SHA,
        "size": 134536,
    }
    assert d["bundle_manifest"] == {"path": "driver-bundle.json", "sha256": DISPLAY_BUNDLE_SHA}
    assert d["components"] == ["QcomDisplay", "QcomIOSurface"]
    assert list(d) == list(v35["display_driver_artifact"])
    skip = {"patches", "m7_bringup", "kind", "source_provenance", "source_provenance_sha256",
            "display_driver_artifact"}
    assert {k: v for k, v in m.items() if k not in skip} == {k: v for k, v in v35.items() if k not in skip}
    pskip = {"patches", "m7_bringup", "source_provenance_sha256", "display_driver_artifact"}
    assert {k: v for k, v in pv.items() if k not in pskip} == {k: v for k, v in v35p.items() if k not in pskip}
    run_native_build.validate_native_provenance(m, ROOT)


def test_v1_to_v36_unmodified():
    files = [
        f"ci/native-{k}.r208-ios12-bringup-v{i}.json"
        for i in range(1, 37)
        for k in ("build-manifest", "source-provenance")
    ]
    files = [f for f in files if (ROOT / f).exists()]
    r = subprocess.run(["git", "diff", "--quiet", "HEAD", "--", *files], cwd=ROOT)
    assert r.returncode == 0
