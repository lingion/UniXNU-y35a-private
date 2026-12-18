"""M7 v34: v33 patches (0..80) unchanged + order 81 native-y35a-sb-bt-v8.patch
(osfmk/kern/kern_stackshot.c: Y35A_SB_BT_MAX 48 -> 64, Y35A_SB_BT_NPROC 14 -> 19,
adds lockdownd class 14 (cap 6), mobileactivationd class 15, AppleCredentialManager class 16,
MobileGestaltHelper class 17, and cfprefsd class 18) = 82 patches.
All four driver artifacts are byte-identical to v33."""
import hashlib
import json
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts" / "ci"))
import run_native_build  # noqa: E402

V33 = ROOT / "ci/native-build-manifest.r208-ios12-bringup-v33.json"
V33P = ROOT / "ci/native-source-provenance.r208-ios12-bringup-v33.json"
V34 = ROOT / "ci/native-build-manifest.r208-ios12-bringup-v34.json"
V34P = ROOT / "ci/native-source-provenance.r208-ios12-bringup-v34.json"
SB_BT_V7 = "patches/xnu/native-y35a-sb-bt-v7.patch"
SB_BT_V8 = "patches/xnu/native-y35a-sb-bt-v8.patch"
SB_BT_V8_SHA = "c09aef5cb2c72a6c51d25bc18eb230f36606a47338e89bf7914a7ec35ad85c0c"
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


def test_v34_patches_are_v33_plus_sb_bt_v8():
    m, v33 = load(V34), load(V33)
    assert m["m7_bringup"]["patch_count"] == 82 == len(m["patches"])
    assert [p["order"] for p in m["patches"]] == list(range(82))
    assert m["patches"][:81] == v33["patches"]
    e81 = m["patches"][81]
    assert e81 == {"order": 81, "path": SB_BT_V8, "sha256": SB_BT_V8_SHA, "target_tree": "xnu-source"}
    assert h(ROOT / SB_BT_V8) == SB_BT_V8_SHA
    assert m["m7_bringup"]["order81_entry"] == e81
    assert m["patches"][78]["path"] == SB_BT_V7
    for p in m["patches"]:
        assert h(ROOT / p["path"]) == p["sha256"], p["path"]


def test_sb_bt_v8_proc_table_slots_and_cap():
    text, added, removed = _added(SB_BT_V8)
    assert "+++ b/osfmk/kern/kern_stackshot.c" in text
    assert len([l for l in text.splitlines() if l.startswith("+++ ")]) == 1
    assert re.search(r"#define\s+Y35A_SB_BT_MAX\s+64\b", added)
    assert re.search(r"#define\s+Y35A_SB_BT_MAX\s+48\b", removed)
    assert re.search(r"#define\s+Y35A_SB_BT_NPROC\s+19\b", added)
    assert re.search(r"#define\s+Y35A_SB_BT_NPROC\s+14\b", removed)
    assert re.search(r'strncmp\(y35a_bn, "lockdownd", 10\) == 0\)\s*\{\s*y35a_bp = 14;', added)
    assert re.search(r'strncmp\(y35a_bn, "mobileactivation", 16\) == 0\)\s*\{\s*y35a_bp = 15;', added)
    assert re.search(r'strncmp\(y35a_bn, "AppleCredentialM", 16\) == 0\)\s*\{\s*y35a_bp = 16;', added)
    assert re.search(r'strncmp\(y35a_bn, "MobileGestaltHel", 16\) == 0\)\s*\{\s*y35a_bp = 17;', added)
    assert re.search(r'strncmp\(y35a_bn, "cfprefsd", 9\) == 0\)\s*\{\s*y35a_bp = 18;', added)
    assert re.search(
        r"y35a_sb_bt_pn\[y35a_bp\] < \(\(y35a_bp == 0 \|\| y35a_bp == 11 \|\| y35a_bp == 14\) \? "
        r"Y35A_SB_BT_SB_PER_PROC : Y35A_SB_BT_PER_PROC\)\)",
        added,
    )
    assert re.search(
        r"y35a_sb_bt_pn\[y35a_bp\] < \(\(y35a_bp == 0 \|\| y35a_bp == 11\) \? "
        r"Y35A_SB_BT_SB_PER_PROC : Y35A_SB_BT_PER_PROC\)\)",
        removed,
    )
    assert "v8:" in added


def test_v34_manifest_and_provenance():
    m, pv, v33, v33p = load(V34), load(V34P), load(V33), load(V33P)
    b = m["m7_bringup"]
    assert b["name"] == "r208-ios12-bringup-v34" and b["base"] == "r208-ios12-bringup-v33"
    assert b["patch_count"] == 82
    assert b["adds"] == [SB_BT_V8]
    assert b["replaces"] == [SB_BT_V7]
    assert "v34" in m["kind"] and "82 patches" in m["kind"]
    assert m["source_provenance"] == "ci/native-source-provenance.r208-ios12-bringup-v34.json"
    assert m["source_provenance_sha256"] == h(V34P)
    assert pv["patches"] == m["patches"] and pv["m7_bringup"] == b
    assert pv["source_provenance_sha256"] == "0" * 64
    old = v33["m7_bringup"]
    for k, v in old.items():
        if k not in ("name", "base", "adds", "replaces", "patch_count"):
            assert b[k] == v, k
    assert set(b) - set(old) == {"order81_entry"}
    for k in DRIVER_KEYS:
        assert m[k] == v33[k], k
        if k in v33p:
            assert pv[k] == m[k], k
    skip = {"patches", "m7_bringup", "kind", "source_provenance", "source_provenance_sha256"}
    assert {k: v for k, v in m.items() if k not in skip} == {k: v for k, v in v33.items() if k not in skip}
    pskip = {"patches", "m7_bringup", "source_provenance_sha256"}
    assert {k: v for k, v in pv.items() if k not in pskip} == {k: v for k, v in v33p.items() if k not in pskip}
    run_native_build.validate_native_provenance(m, ROOT)


def test_v1_to_v33_unmodified():
    files = [
        f"ci/native-{k}.r208-ios12-bringup-v{i}.json"
        for i in range(1, 34)
        for k in ("build-manifest", "source-provenance")
    ]
    files = [f for f in files if (ROOT / f).exists()]
    r = subprocess.run(["git", "diff", "--quiet", "HEAD", "--", *files], cwd=ROOT)
    assert r.returncode == 0
