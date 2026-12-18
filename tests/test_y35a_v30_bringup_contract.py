"""M7 v30: v29 patches (0..78) unchanged + order 79 native-y35a-crash-tap-body-v5.patch
(bsd/kern/sys_generic.c: y35a_stderr_budget 64 -> 128, "Abort " / "terminating with" /
"NSException" crash markers, ReportCrash removed from the stderr comm list and replaced by
mediaserverd 12 / medialibraryd 13 / accountsd 9 / assertiond 10 / securityd 9, ReportCrash
fd >= 3 length floor 64 -> 16) = 80 patches. The Display driver artifact moves to
DisplayBundle run 50280718106 (QcomIOSurface multi-plane IOSurfacePlaneInfo, 420f/420v);
the Input driver artifact is unchanged."""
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
V28 = ROOT / "ci/native-build-manifest.r208-ios12-bringup-v28.json"
V29 = ROOT / "ci/native-build-manifest.r208-ios12-bringup-v29.json"
V29P = ROOT / "ci/native-source-provenance.r208-ios12-bringup-v29.json"
V30 = ROOT / "ci/native-build-manifest.r208-ios12-bringup-v30.json"
V30P = ROOT / "ci/native-source-provenance.r208-ios12-bringup-v30.json"
CRASH_V4 = "patches/xnu/native-y35a-crash-tap-body-v4.patch"
CRASH_V5 = "patches/xnu/native-y35a-crash-tap-body-v5.patch"
CRASH_V5_SHA = "87843956db70bd0b125fc85579ca883a60da774ea8ca43e8976a6ad06faf5f58"
CRASH_V5_ENTRY = {"order": 79, "path": CRASH_V5, "sha256": CRASH_V5_SHA, "target_tree": "xnu-source"}
INPUT_SHA = "f2c78c303f0cee5bdca8a3e14c892ee201a83b77"
DISPLAY_SHA = "01381f02095452663756da33a6fec86ffbb769af"
DISPLAY_RUN = 50280718106
DISPLAY_ARTIFACT_ID = 17219027246
DISPLAY_ARCHIVE_SHA = "99e9d639daddb9ff90f3413cc7a9a1560a63cd248602391d3230153da6d9e153"
DISPLAY_BUNDLE_SHA = "02db0875abe764eddd7fda250d88409680b337a931ac2d3ff30226486cffdd28"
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


def test_v30_patches_are_v29_plus_crash_v5():
    m, v29 = load(V30), load(V29)
    assert m["m7_bringup"]["patch_count"] == 80 == len(m["patches"])
    assert [p["order"] for p in m["patches"]] == list(range(80))
    assert m["patches"][:79] == v29["patches"]
    e79 = m["patches"][79]
    assert e79 == CRASH_V5_ENTRY
    assert h(ROOT / CRASH_V5) == CRASH_V5_SHA
    assert m["m7_bringup"]["order79_entry"] == e79
    for key in ("order70_entry", "order71_entry", "order72_entry", "order73_entry",
                "order74_entry", "order75_entry", "order76_entry", "order77_entry", "order78_entry"):
        assert m["m7_bringup"][key] == v29["m7_bringup"][key], key
    assert m["patches"][77]["path"] == CRASH_V4  # v5 layers on top of v4
    for p in m["patches"]:
        assert h(ROOT / p["path"]) == p["sha256"], p["path"]


def test_crash_tap_body_v5_budget_markers_comm_and_floor():
    text, added, removed = _added(CRASH_V5)
    assert "+++ b/bsd/kern/sys_generic.c" in text
    assert len([l for l in text.splitlines() if l.startswith("+++ ")]) == 1
    assert re.search(r"static volatile SInt32 y35a_stderr_budget = 128;", added)
    assert re.search(r"static volatile SInt32 y35a_stderr_budget = 64;", removed)
    # Crash markers.
    assert re.search(r'y35a_cb_has\(h, hlen, "Abort "\) \|\|', added)
    assert re.search(r'y35a_cb_has\(h, hlen, "terminating with"\) \|\|', added)
    assert re.search(r'y35a_cb_has\(h, hlen, "NSException"\) \|\|', added)
    # Stderr comm list: ReportCrash removed, five new entries added.
    assert re.search(r'strncmp\(p->p_comm, "mediaserverd", 12\) == 0 \|\|', added)
    assert re.search(r'strncmp\(p->p_comm, "medialibraryd", 13\) == 0 \|\|', added)
    assert re.search(r'strncmp\(p->p_comm, "accountsd", 9\) == 0 \|\|', added)
    assert re.search(r'strncmp\(p->p_comm, "assertiond", 10\) == 0 \|\|', added)
    assert re.search(r'strncmp\(p->p_comm, "securityd", 9\) == 0 \|\|', added)
    assert re.search(r'strncmp\(p->p_comm, "ReportCrash", 11\) == 0 \|\|', removed)
    # ReportCrash fd>=3 length floor 64 -> 16.
    assert re.search(r"if \(fd >= 3 && nbyte >= 16 &&", added)
    assert re.search(r"if \(fd >= 3 && nbyte >= 64 &&", removed)
    # v5 must not touch the ReportCrash peeking path's comm match or y35a_crash_tap itself.
    assert 'strncmp(p->p_comm, "ReportCrash", 11) == 0) {' not in removed
    assert "y35a_crash_tap(struct proc" not in added
    # The crash-body budget (v4's 32) and the 3072-byte dump cap are untouched.
    assert "y35a_crash_body_budget" not in added and "y35a_crash_body_budget" not in removed
    assert "3072" not in added and "3072" not in removed


def test_v30_manifest_and_provenance():
    m, pv, v29, v29p, v16 = load(V30), load(V30P), load(V29), load(V29P), load(V16)
    b = m["m7_bringup"]
    assert b["name"] == "r208-ios12-bringup-v30" and b["base"] == "r208-ios12-bringup-v29"
    assert b["patch_count"] == 80
    assert b["adds"] == [CRASH_V5]
    assert b["replaces"] == [CRASH_V4]
    assert "v30" in m["kind"] and "80 patches" in m["kind"]
    assert "native-y35a-crash-tap-body-v5.patch" in m["kind"] and "50280718106" in m["kind"]
    assert m["source_provenance"] == "ci/native-source-provenance.r208-ios12-bringup-v30.json"
    assert m["source_provenance_sha256"] == h(V30P)
    assert pv["patches"] == m["patches"] and pv["m7_bringup"] == b
    assert pv["source_provenance_sha256"] == "0" * 64
    old = v29["m7_bringup"]
    for k, v in old.items():
        if k not in ("name", "base", "adds", "replaces", "patch_count", "driver_pins"):
            assert b[k] == v, k
    assert set(b) - set(old) == {"order79_entry"}
    # Driver pins: only the display pin moved.
    pins, old_pins = b["driver_pins"], old["driver_pins"]
    changed = {k for k in pins if pins[k] != old_pins.get(k)}
    assert changed == {"display_commit", "display_run_id"}
    assert pins["display_commit"] == DISPLAY_SHA and pins["display_run_id"] == DISPLAY_RUN
    assert pins["commit"] == pins["input_commit"] == INPUT_SHA
    assert pins["input_run_id"] == INPUT_RUN
    assert pins["storage_commit"] == "5a17299c49e82e0eb7038671ca9eb7d016d49116"
    assert pins["storage_run_id"] == 49955293567
    assert pins["keystore_commit"] == V16_DRIVER_COMMIT
    assert pins["keystore_run_id"] == 50061077032
    assert pv["m7_bringup"]["driver_pins"] == pins
    # Storage / input / keystore artifacts byte-identical to v29; display moved to run 50280718106.
    for k in ("driver_artifact", "input_driver_artifact", "keystore_driver_artifact"):
        assert m[k] == v29[k], k
        if k in v29p:
            assert pv[k] == m[k], k
    assert m["driver_artifact"] == v16["driver_artifact"]
    assert m["keystore_driver_artifact"] == v16["keystore_driver_artifact"]
    a = m["input_driver_artifact"]
    assert (a["run_id"], a["artifact_id"], a["head_sha"]) == (INPUT_RUN, INPUT_ARTIFACT_ID, INPUT_SHA)
    d = m["display_driver_artifact"]
    assert pv["display_driver_artifact"] == d
    assert d["name"] == d["artifact_name"] == f"r208-display-bundle-{DISPLAY_RUN}"
    assert (d["run_id"], d["artifact_id"]) == (DISPLAY_RUN, DISPLAY_ARTIFACT_ID)
    assert d["artifact_size_bytes"] == 47825
    assert d["artifact_zip_digest"] == (
        "sha256:2635211d5a7cf1b92a0483ccf95522bcdfa1a8126a4f305d87f17771f20d2fe1")
    assert d["head_branch"] == "codex/unixnu-ci-package-v2" and d["head_sha"] == DISPLAY_SHA
    assert d["workflow_name"] == "R208 display validation"
    assert d["created_at"] == "2026-12-18T10:58:40Z"
    assert d["archive"] == {"name": "libQcomDisplay.a", "path": "libQcomDisplay.a",
                            "sha256": DISPLAY_ARCHIVE_SHA, "size": 125624}
    assert d["bundle_manifest"] == {"path": "driver-bundle.json", "sha256": DISPLAY_BUNDLE_SHA}
    assert d["components"] == ["QcomDisplay", "QcomIOSurface"]
    assert list(d) == list(v29["display_driver_artifact"])
    # Everything else is inherited from v29.
    skip = {"patches", "m7_bringup", "kind", "source_provenance", "source_provenance_sha256",
            "display_driver_artifact"}
    assert {k: v for k, v in m.items() if k not in skip} == {k: v for k, v in v29.items() if k not in skip}
    pskip = {"patches", "m7_bringup", "source_provenance_sha256", "display_driver_artifact"}
    assert {k: v for k, v in pv.items() if k not in pskip} == {k: v for k, v in v29p.items() if k not in pskip}
    run_native_build.validate_native_provenance(m, ROOT)


def test_v1_to_v29_unmodified():
    files = [
        f"ci/native-{k}.r208-ios12-bringup-v{i}.json"
        for i in range(1, 30)
        for k in ("build-manifest", "source-provenance")
    ]
    files = [f for f in files if (ROOT / f).exists()]
    r = subprocess.run(["git", "diff", "--quiet", "HEAD", "--", *files], cwd=ROOT)
    assert r.returncode == 0
