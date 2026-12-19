"""M7 v36: v35 patches (0..81, 82 patches) unchanged + order 82
native-y35a-crash-tap-body-v6.patch (bsd/kern/sys_generic.c: drop CATransformLayer /
"transform-only layer" stderr writev noise before charging y35a_stderr_budget,
count in y35a_stderr_ca_dropped, log every 64 drops) + order 83
native-y35a-sb-bt-v9.patch (osfmk/kern/kern_stackshot.c: y35a_sb_runs 3 -> 4,
Y35A_SB_LATE_GAP_TICKS 100s for dump #3+, backboardd/lsd added to the 6-thread
high-cap set, Y35A_SB_BT_MAX 64 -> 80) = 84 patches.
Display driver artifact moves to DisplayBundle run 50478187914 (W75-1: vsync
heartbeat every 128 ticks and SwapEnd/BlitStat always logged when layers > 0)."""
import hashlib
import json
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts" / "ci"))
import run_native_build  # noqa: E402

V35 = ROOT / "ci/native-build-manifest.r208-ios12-bringup-v35.json"
V35P = ROOT / "ci/native-source-provenance.r208-ios12-bringup-v35.json"
V36 = ROOT / "ci/native-build-manifest.r208-ios12-bringup-v36.json"
V36P = ROOT / "ci/native-source-provenance.r208-ios12-bringup-v36.json"
CRASH_TAP_V6 = "patches/xnu/native-y35a-crash-tap-body-v6.patch"
CRASH_TAP_V6_SHA = "ec2487a44e41fdf4b6e0f125e032c9464e31c903b0b0439b0ec93363072bec51"
SB_BT_V9 = "patches/xnu/native-y35a-sb-bt-v9.patch"
SB_BT_V9_SHA = "2616f3a1d21a974e204661bf663f1310a49a22e77f2b3cb901bc648499e1fd3a"
DISPLAY_SHA = "da2b0da495779a5c0d330c2e44d58fe82be3acf9"
DISPLAY_RUN = 50478187914
DISPLAY_ARTIFACT_ID = 17306275762
DISPLAY_ARCHIVE_SHA = "31a1967a4a20708bc04221172be55c34f0d5e6483e22111b44c0718ae23e7dc6"
DISPLAY_BUNDLE_SHA = "707081306a281f9b30b3facb2e5dff154962fc069c4b3d83df898cd31b19e39d"


def h(p):
    return hashlib.sha256(Path(p).read_bytes()).hexdigest()


def load(p):
    return json.loads(Path(p).read_text())


def _added(path):
    text = (ROOT / path).read_text()
    added = "\n".join(l[1:] for l in text.splitlines() if l.startswith("+") and not l.startswith("+++"))
    removed = "\n".join(l[1:] for l in text.splitlines() if l.startswith("-") and not l.startswith("---"))
    return text, added, removed


def test_v36_patches_are_v35_plus_v6_and_v9():
    m, v35 = load(V36), load(V35)
    assert m["m7_bringup"]["patch_count"] == 84 == len(m["patches"])
    assert [p["order"] for p in m["patches"]] == list(range(84))
    assert m["patches"][:82] == v35["patches"]
    e82, e83 = m["patches"][82], m["patches"][83]
    assert e82 == {"order": 82, "path": CRASH_TAP_V6, "sha256": CRASH_TAP_V6_SHA, "target_tree": "xnu-source"}
    assert e83 == {"order": 83, "path": SB_BT_V9, "sha256": SB_BT_V9_SHA, "target_tree": "xnu-source"}
    assert m["m7_bringup"]["order82_entry"] == e82
    assert m["m7_bringup"]["order83_entry"] == e83
    assert h(ROOT / CRASH_TAP_V6) == CRASH_TAP_V6_SHA
    assert h(ROOT / SB_BT_V9) == SB_BT_V9_SHA
    for p in m["patches"]:
        assert h(ROOT / p["path"]) == p["sha256"], p["path"]


def test_crash_tap_v6_filters_ca_noise_before_budget():
    text, added, removed = _added(CRASH_TAP_V6)
    assert "+++ b/bsd/kern/sys_generic.c" in text
    assert len([l for l in text.splitlines() if l.startswith("+++ ")]) == 1
    assert re.search(r"static volatile SInt32 y35a_stderr_ca_dropped;", added)
    assert re.search(r'return y35a_cb_has\(h, hlen, "CATransformLayer"\) \|\|', added)
    assert re.search(r'y35a_cb_has\(h, hlen, "transform-only layer"\);', added)
    assert re.search(r"char hdr\[128\];", added)
    assert re.search(r"int nvecs = iovcnt < 2 \? iovcnt : 2;", added)
    assert re.search(r"if \(y35a_stderr_ca_noise\(p, iovp, iovcnt\)\) \{", added)
    assert re.search(r'printf\("y35a_stderrv_ca_drop: pid=%d count=%d\\n",', added)
    assert re.search(r"if \(\(y35a_ca & 63\) == 0\) \{", added)
    assert re.search(r"if \(OSDecrementAtomic\(&y35a_stderr_budget\) <= 0\) \{", text)
    # the noise filter must run before the budget is charged
    call = text.index("if (y35a_stderr_ca_noise(p, iovp, iovcnt)) {")
    budget = text.index("if (OSDecrementAtomic(&y35a_stderr_budget) <= 0) {")
    assert call < budget


def test_sb_bt_v9_fourth_dump_late_gap_and_high_cap():
    text, added, removed = _added(SB_BT_V9)
    assert "+++ b/osfmk/kern/kern_stackshot.c" in text
    assert len([l for l in text.splitlines() if l.startswith("+++ ")]) == 1
    assert re.search(r"static volatile SInt32\s+y35a_sb_runs = 4;", added)
    assert re.search(r"static volatile SInt32\s+y35a_sb_runs = 3;", removed)
    assert re.search(r"#define\s+Y35A_SB_LATE_GAP_TICKS\s+\(100ULL \* 19200000ULL\)", added)
    assert re.search(r"#define\s+Y35A_SB_BT_MAX\s+80\b", added)
    assert re.search(r"#define\s+Y35A_SB_BT_MAX\s+64\b", removed)
    assert re.search(r"if \(y35a_sb_dump_seq >= 2\) \{\s*y35a_gap = Y35A_SB_LATE_GAP_TICKS;", added)
    assert re.search(
        r"y35a_sb_bt_pn\[y35a_bp\] < \(\(y35a_bp == 0 \|\| y35a_bp == 11 \|\| y35a_bp == 14 "
        r"\|\| y35a_bp == 1 \|\| y35a_bp == 4\) \? Y35A_SB_BT_SB_PER_PROC : Y35A_SB_BT_PER_PROC\)\)",
        added,
    )
    assert "y35a_bp == 10" not in added
    assert "v9:" in added


def test_v36_manifest_and_provenance():
    m, pv, v35, v35p = load(V36), load(V36P), load(V35), load(V35P)
    b = m["m7_bringup"]
    assert b["name"] == "r208-ios12-bringup-v36" and b["base"] == "r208-ios12-bringup-v35"
    assert b["patch_count"] == 84
    assert b["adds"] == [CRASH_TAP_V6, SB_BT_V9]
    assert b["replaces"] == []
    assert "v36" in m["kind"] and "84 patches" in m["kind"]
    assert str(DISPLAY_RUN) in m["kind"]
    assert m["source_provenance"] == "ci/native-source-provenance.r208-ios12-bringup-v36.json"
    assert m["source_provenance_sha256"] == h(V36P)
    assert pv["patches"] == m["patches"] and pv["m7_bringup"] == b
    assert pv["source_provenance_sha256"] == "0" * 64
    old = v35["m7_bringup"]
    for k, v in old.items():
        if k not in ("name", "base", "adds", "replaces", "patch_count", "driver_pins"):
            assert b[k] == v, k
    assert set(b) - set(old) == {"order82_entry", "order83_entry"}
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
    assert d["artifact_size_bytes"] == 50558
    assert d["artifact_zip_digest"] == "sha256:ad2bd9811abd25d47e4b5155efdb13d3d8d131e0c025c56ca44718824ce872c3"
    assert d["head_branch"] == "codex/unixnu-ci-package-v2" and d["head_sha"] == DISPLAY_SHA
    assert d["workflow_name"] == "R208 display validation"
    assert d["created_at"] == "2026-12-19T10:51:10Z"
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


def test_v1_to_v35_unmodified():
    files = [
        f"ci/native-{k}.r208-ios12-bringup-v{i}.json"
        for i in range(1, 36)
        for k in ("build-manifest", "source-provenance")
    ]
    files = [f for f in files if (ROOT / f).exists()]
    r = subprocess.run(["git", "diff", "--quiet", "HEAD", "--", *files], cwd=ROOT)
    assert r.returncode == 0
