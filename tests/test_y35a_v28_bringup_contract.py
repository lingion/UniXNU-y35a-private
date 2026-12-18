"""M7 v28: v27 patches (0..75) unchanged + order 76 native-y35a-sb-bt-v6.patch
(osfmk/kern/kern_stackshot.c: 65s Y35A_SB_MIN_GAP_TICKS spacing, Y35A_SB_BT_NPROC 9 -> 11,
Y35A_SB_BT_MAX 27 -> 36, SpringBoard cap 6, assertiond class 9, Setup class 10,
y35a_sb_dump seq/ts marker) = 77 patches. All four driver artifacts are byte-identical to v27."""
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
V27P = ROOT / "ci/native-source-provenance.r208-ios12-bringup-v27.json"
V28 = ROOT / "ci/native-build-manifest.r208-ios12-bringup-v28.json"
V28P = ROOT / "ci/native-source-provenance.r208-ios12-bringup-v28.json"
SB_BT_V5 = "patches/xnu/native-y35a-sb-bt-v5.patch"
SB_BT = "patches/xnu/native-y35a-sb-bt-v6.patch"
SB_BT_SHA = "e0c82aa8e283a1cf41c03bfd46aa1d36e5a09f7b45abb96f3abf99fc5abbaf78"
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


def test_v28_patches_are_v27_plus_sb_bt_v6():
    m, v27 = load(V28), load(V27)
    assert m["m7_bringup"]["patch_count"] == 77 == len(m["patches"])
    assert [p["order"] for p in m["patches"]] == list(range(77))
    assert m["patches"][:76] == v27["patches"]
    e76 = m["patches"][76]
    assert e76 == {"order": 76, "path": SB_BT, "sha256": SB_BT_SHA, "target_tree": "xnu-source"}
    assert h(ROOT / SB_BT) == SB_BT_SHA
    assert m["m7_bringup"]["order76_entry"] == e76
    for key in ("order70_entry", "order71_entry", "order72_entry", "order73_entry", "order74_entry", "order75_entry"):
        assert m["m7_bringup"][key] == v27["m7_bringup"][key]
    assert m["patches"][75]["path"] == SB_BT_V5  # v6 layers on top of v5
    for p in m["patches"]:
        assert h(ROOT / p["path"]) == p["sha256"], p["path"]


def test_sb_bt_v6_proc_table_and_gap_contract():
    text, added, removed = _added(SB_BT)
    assert "+++ b/osfmk/kern/kern_stackshot.c" in text
    assert re.search(r"#define\s+Y35A_SB_BT_NPROC\s+11\b", added)
    assert re.search(r"#define\s+Y35A_SB_BT_NPROC\s+9\b", removed)
    assert re.search(r"#define\s+Y35A_SB_BT_MAX\s+36\b", added)
    assert re.search(r"#define\s+Y35A_SB_BT_MAX\s+27\b", removed)
    assert re.search(r"#define\s+Y35A_SB_BT_SB_PER_PROC\s+6\b", added)
    assert re.search(r"#define\s+Y35A_SB_MIN_GAP_TICKS\s+\(65ULL \* 19200000ULL\)", added)
    assert "y35a_sb_dump: seq=%u ts=0x%llx" in added
    assert re.search(r'strncmp\(y35a_bn, "assertiond", 11\) == 0\)\s*\{\s*y35a_bp = 9;', added)
    assert re.search(r'strncmp\(y35a_bn, "Setup", 6\) == 0\)\s*\{\s*y35a_bp = 10;', added)


def test_v28_manifest_and_provenance():
    m, pv, v27, v16 = load(V28), load(V28P), load(V27), load(V16)
    b = m["m7_bringup"]
    assert b["name"] == "r208-ios12-bringup-v28" and b["base"] == "r208-ios12-bringup-v27"
    assert "v28" in m["kind"]
    assert m["source_provenance"] == "ci/native-source-provenance.r208-ios12-bringup-v28.json"
    assert m["source_provenance_sha256"] == h(V28P)
    assert pv["patches"] == m["patches"] and pv["m7_bringup"] == b
    assert pv["source_provenance_sha256"] == "0" * 64
    old = v27["m7_bringup"]
    for k, v in old.items():
        if k not in ("name", "base", "patch_count"):
            assert b[k] == v, k
    assert set(b) - set(old) == {"order76_entry"}
    pins = b["driver_pins"]
    assert pins["commit"] == pins["input_commit"] == INPUT_SHA
    assert pins["input_run_id"] == INPUT_RUN
    assert pins["display_commit"] == DISPLAY_SHA and pins["display_run_id"] == 50205612481
    assert pins["keystore_commit"] == V16_DRIVER_COMMIT
    v27p = load(V27P)
    for k in DRIVER_KEYS:
        assert m[k] == v27[k], k
        if k in v27p:
            assert pv[k] == m[k], k
    assert m["driver_artifact"] == v16["driver_artifact"]
    assert m["keystore_driver_artifact"] == v16["keystore_driver_artifact"]
    a = m["input_driver_artifact"]
    assert (a["run_id"], a["artifact_id"], a["head_sha"]) == (INPUT_RUN, INPUT_ARTIFACT_ID, INPUT_SHA)
    skip = {"patches", "m7_bringup", "kind", "source_provenance", "source_provenance_sha256"}
    assert {k: v for k, v in m.items() if k not in skip} == {k: v for k, v in v27.items() if k not in skip}
    pskip = {"patches", "m7_bringup"}
    assert {k: v for k, v in pv.items() if k not in pskip} == {k: v for k, v in v27p.items() if k not in pskip}
    run_native_build.validate_native_provenance(m, ROOT)


def test_v1_to_v27_unmodified():
    files = [
        f"ci/native-{k}.r208-ios12-bringup-v{i}.json"
        for i in range(1, 28)
        for k in ("build-manifest", "source-provenance")
    ]
    files = [f for f in files if (ROOT / f).exists()]
    r = subprocess.run(["git", "diff", "--quiet", "HEAD", "--", *files], cwd=ROOT)
    assert r.returncode == 0
