"""M7 v29: v28 patches (0..76) unchanged + order 77 native-y35a-crash-tap-body-v4.patch
(bsd/kern/sys_generic.c: y35a_crash_body_budget 16 -> 32, " Crashed:" and "crashed with ARM"
markers replace "Thread 0 Crashed", ReportCrash fd >= 3 length floor 256 -> 64)
+ order 78 native-y35a-sb-bt-v7.patch (osfmk/kern/kern_stackshot.c: y35a_sb_runs 2 -> 3,
Y35A_SB_MIN_GAP_TICKS 65s -> 55s, Y35A_SB_BT_NPROC 11 -> 14, Y35A_SB_BT_MAX 36 -> 48,
accountsd class 11 / securityd class 12 / keybagd class 13, accountsd shares SpringBoard cap 6)
= 79 patches. All four driver artifacts are byte-identical to v28."""
import hashlib
import json
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts" / "ci"))
import run_native_build  # noqa: E402

V16 = ROOT / "ci/native-build-manifest.r208-ios12-bringup-v16.json"
V27 = ROOT / "ci/native-build-manifest.r208-ios12-bringup-v27.json"
V28 = ROOT / "ci/native-build-manifest.r208-ios12-bringup-v28.json"
V28P = ROOT / "ci/native-source-provenance.r208-ios12-bringup-v28.json"
V29 = ROOT / "ci/native-build-manifest.r208-ios12-bringup-v29.json"
V29P = ROOT / "ci/native-source-provenance.r208-ios12-bringup-v29.json"
CRASH_V3 = "patches/xnu/native-y35a-crash-tap-body-v3.patch"
CRASH_V4 = "patches/xnu/native-y35a-crash-tap-body-v4.patch"
CRASH_V4_SHA = "219107236792acc87f65f3f6e1e10fb2ac23e338ef91417f29ea26866871d4c2"
SB_BT = "patches/xnu/native-y35a-sb-bt-v6.patch"
SB_BT_V7 = "patches/xnu/native-y35a-sb-bt-v7.patch"
SB_BT_V7_SHA = "843d09c46fc606aa63115b58a759eea6175d45e596969a298047ffe2dc3571b4"
INPUT_SHA = "f2c78c303f0cee5bdca8a3e14c892ee201a83b77"
DISPLAY_SHA = "a482bf4f60fc3bf69a51833d295cd28badec4c3b"
V16_DRIVER_COMMIT = "abdd613fc19e9ec0d8b1ded9abd3024201f1037c"
INPUT_RUN = 50224730257
INPUT_ARTIFACT_ID = 17195156737
DRIVER_KEYS = ("driver_artifact", "input_driver_artifact", "display_driver_artifact", "keystore_driver_artifact")


def h(p):
    return hashlib.sha256(Path(p).read_bytes()).hexdigest()


def load(p):
    return json.loads(Path(p).read_text())


def _added(path):
    text = (ROOT / path).read_text()
    added = "\n".join(l[1:] for l in text.splitlines() if l.startswith("+") and not l.startswith("+++"))
    removed = "\n".join(l[1:] for l in text.splitlines() if l.startswith("-") and not l.startswith("---"))
    return text, added, removed


def test_v29_patches_are_v28_plus_crash_v4_and_sb_bt_v7():
    m, v28 = load(V29), load(V28)
    assert m["m7_bringup"]["patch_count"] == 79 == len(m["patches"])
    assert [p["order"] for p in m["patches"]] == list(range(79))
    assert m["patches"][:77] == v28["patches"]
    e77 = m["patches"][77]
    e78 = m["patches"][78]
    assert e77 == {"order": 77, "path": CRASH_V4, "sha256": CRASH_V4_SHA, "target_tree": "xnu-source"}
    assert e78 == {"order": 78, "path": SB_BT_V7, "sha256": SB_BT_V7_SHA, "target_tree": "xnu-source"}
    assert h(ROOT / CRASH_V4) == CRASH_V4_SHA
    assert h(ROOT / SB_BT_V7) == SB_BT_V7_SHA
    assert m["m7_bringup"]["order77_entry"] == e77
    assert m["m7_bringup"]["order78_entry"] == e78
    for key in ("order70_entry", "order71_entry", "order72_entry", "order73_entry",
                "order74_entry", "order75_entry", "order76_entry"):
        assert m["m7_bringup"][key] == v28["m7_bringup"][key]
    assert m["patches"][66]["path"] == CRASH_V3  # v4 layers on top of v3
    assert m["patches"][76]["path"] == SB_BT  # v7 layers on top of v6
    for p in m["patches"]:
        assert h(ROOT / p["path"]) == p["sha256"], p["path"]


def test_crash_tap_body_v4_budget_markers_and_floor():
    text, added, removed = _added(CRASH_V4)
    assert "+++ b/bsd/kern/sys_generic.c" in text
    assert len([l for l in text.splitlines() if l.startswith("+++ ")]) == 1
    assert re.search(r"static volatile SInt32 y35a_crash_body_budget = 32;", added)
    assert re.search(r"static volatile SInt32 y35a_crash_body_budget = 16;", removed)
    assert re.search(r'y35a_cb_has\(h, hlen, " Crashed:"\) \|\|', added)
    assert re.search(r'y35a_cb_has\(h, hlen, "crashed with ARM"\) \|\|', added)
    assert re.search(r'y35a_cb_has\(h, hlen, "Thread 0 Crashed"\) \|\|', removed)
    assert re.search(r"if \(fd >= 3 && nbyte >= 64 &&", added)
    assert re.search(r"if \(fd >= 3 && nbyte >= 256 &&", removed)
    # y35a_cb_dump's 3072-byte cap and y35a_crash_tap must be untouched by v4.
    assert "3072" not in added and "3072" not in removed
    assert "y35a_crash_tap(struct proc" not in added


def test_sb_bt_v7_runs_gap_proc_table_and_caps():
    text, added, removed = _added(SB_BT_V7)
    assert "+++ b/osfmk/kern/kern_stackshot.c" in text
    assert len([l for l in text.splitlines() if l.startswith("+++ ")]) == 1
    assert re.search(r"static volatile SInt32  y35a_sb_runs = 3;", added)
    assert re.search(r"static volatile SInt32  y35a_sb_runs = 2;", removed)
    assert re.search(r"#define\s+Y35A_SB_BT_NPROC\s+14\b", added)
    assert re.search(r"#define\s+Y35A_SB_BT_NPROC\s+11\b", removed)
    assert re.search(r"#define\s+Y35A_SB_BT_MAX\s+48\b", added)
    assert re.search(r"#define\s+Y35A_SB_BT_MAX\s+36\b", removed)
    assert re.search(r"#define\s+Y35A_SB_MIN_GAP_TICKS\s+\(55ULL \* 19200000ULL\)", added)
    assert re.search(r"#define\s+Y35A_SB_MIN_GAP_TICKS\s+\(65ULL \* 19200000ULL\)", removed)
    assert re.search(r'strncmp\(y35a_bn, "accountsd", 10\) == 0\)\s*\{\s*y35a_bp = 11;', added)
    assert re.search(r'strncmp\(y35a_bn, "securityd", 10\) == 0\)\s*\{\s*y35a_bp = 12;', added)
    assert re.search(r'strncmp\(y35a_bn, "keybagd", 8\) == 0\)\s*\{\s*y35a_bp = 13;', added)
    assert re.search(r"y35a_sb_bt_pn\[y35a_bp\] < \(\(y35a_bp == 0 \|\| y35a_bp == 11\) \? "
                     r"Y35A_SB_BT_SB_PER_PROC : Y35A_SB_BT_PER_PROC\)\)", added)
    assert re.search(r"y35a_sb_bt_pn\[y35a_bp\] < \(\(y35a_bp == 0\) \? "
                     r"Y35A_SB_BT_SB_PER_PROC : Y35A_SB_BT_PER_PROC\)\)", removed)
    assert "11=accountsd 12=securityd 13=keybagd" in added
    assert "v7:" in added
    # PER_PROC stays 3 for all non-SpringBoard, non-accountsd classes.
    assert "Y35A_SB_BT_PER_PROC 3" not in added and "Y35A_SB_BT_PER_PROC 3" not in removed


def test_v29_manifest_and_provenance():
    m, pv, v28, v28p, v16 = load(V29), load(V29P), load(V28), load(V28P), load(V16)
    b = m["m7_bringup"]
    assert b["name"] == "r208-ios12-bringup-v29" and b["base"] == "r208-ios12-bringup-v28"
    assert b["patch_count"] == 79
    assert b["adds"] == [CRASH_V4, SB_BT_V7]
    assert b["replaces"] == [CRASH_V3, SB_BT]
    assert "v29" in m["kind"] and "79 patches" in m["kind"]
    assert m["source_provenance"] == "ci/native-source-provenance.r208-ios12-bringup-v29.json"
    assert m["source_provenance_sha256"] == h(V29P)
    assert pv["patches"] == m["patches"] and pv["m7_bringup"] == b
    assert pv["source_provenance_sha256"] == "0" * 64
    old = v28["m7_bringup"]
    for k, v in old.items():
        if k not in ("name", "base", "patch_count", "adds", "replaces"):
            assert b[k] == v, k
    assert set(b) - set(old) == {"order77_entry", "order78_entry"}
    pins = b["driver_pins"]
    assert pins == old["driver_pins"]
    assert pins["commit"] == pins["input_commit"] == INPUT_SHA
    assert pins["input_run_id"] == INPUT_RUN
    assert pins["display_commit"] == DISPLAY_SHA and pins["display_run_id"] == 50205612481
    assert pins["keystore_commit"] == V16_DRIVER_COMMIT
    for k in DRIVER_KEYS:
        assert m[k] == v28[k], k
        if k in v28p:
            assert pv[k] == m[k], k
    assert m["driver_artifact"] == v16["driver_artifact"]
    assert m["keystore_driver_artifact"] == v16["keystore_driver_artifact"]
    a = m["input_driver_artifact"]
    assert (a["run_id"], a["artifact_id"], a["head_sha"]) == (INPUT_RUN, INPUT_ARTIFACT_ID, INPUT_SHA)
    skip = {"patches", "m7_bringup", "kind", "source_provenance", "source_provenance_sha256"}
    assert {k: v for k, v in m.items() if k not in skip} == {k: v for k, v in v28.items() if k not in skip}
    pskip = {"patches", "m7_bringup", "source_provenance_sha256"}
    assert {k: v for k, v in pv.items() if k not in pskip} == {k: v for k, v in v28p.items() if k not in pskip}
    run_native_build.validate_native_provenance(m, ROOT)


def test_v1_to_v28_unmodified():
    files = [
        f"ci/native-{k}.r208-ios12-bringup-v{i}.json"
        for i in range(1, 29)
        for k in ("build-manifest", "source-provenance")
    ]
    files = [f for f in files if (ROOT / f).exists()]
    r = subprocess.run(["git", "diff", "--quiet", "HEAD", "--", *files], cwd=ROOT)
    assert r.returncode == 0
