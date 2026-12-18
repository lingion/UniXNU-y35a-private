"""M7 v26: v25 patches (0..71) unchanged + order 72 native-y35a-sandbox-allow-stub-v3.patch
(bsd/kern/kern_y35a_sandbox_stub.c: 0x16 builtin-profile probe returns 0, 0x04 container_path_for_pid
returns ENOENT silently, 0x00/0x01/0x02/0x06/0x07/0x15 preserved, per-call 256-bit OSCompareAndSwap64
dedup bitmap + handled witness log for 0x00/0x01/0x16 and tccd / nehelper) + order 73
native-y35a-sb-bt-v4.patch (osfmk/kern/kern_stackshot.c: NPROC 6 -> 8, MAX 18 -> 24, com.apple.migrat
split into class 6, exact-match installd as class 7) = 74 patches. All four driver artifacts (storage,
input, display, keystore) are byte-identical to v25."""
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
V25 = ROOT / "ci/native-build-manifest.r208-ios12-bringup-v25.json"
V25P = ROOT / "ci/native-source-provenance.r208-ios12-bringup-v25.json"
V26 = ROOT / "ci/native-build-manifest.r208-ios12-bringup-v26.json"
V26P = ROOT / "ci/native-source-provenance.r208-ios12-bringup-v26.json"
SBX_V2 = "patches/xnu/native-y35a-sandbox-allow-stub-v2.patch"
SBX = "patches/xnu/native-y35a-sandbox-allow-stub-v3.patch"
SBX_SHA = "f4ce5c2bdd1bcc92052668fac0e92c995fdb01c483ddb73b7b675c7ae3786370"
SB_BT_V3 = "patches/xnu/native-y35a-sb-bt-v3.patch"
SB_BT = "patches/xnu/native-y35a-sb-bt-v4.patch"
SB_BT_SHA = "125177bc77229c54ce119e8491a00c88dd2ce9a1c28f718b1f7ca72ca387b94c"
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


def test_v26_patches_are_v25_plus_sbx_v3_and_sb_bt_v4():
    m, v25 = load(V26), load(V25)
    assert m["m7_bringup"]["patch_count"] == 74 == len(m["patches"])
    assert [p["order"] for p in m["patches"]] == list(range(74))
    assert m["patches"][:72] == v25["patches"]
    e72, e73 = m["patches"][72], m["patches"][73]
    assert e72 == {"order": 72, "path": SBX, "sha256": SBX_SHA, "target_tree": "xnu-source"}
    assert e73 == {"order": 73, "path": SB_BT, "sha256": SB_BT_SHA, "target_tree": "xnu-source"}
    assert h(ROOT / SBX) == SBX_SHA and h(ROOT / SB_BT) == SB_BT_SHA
    assert m["m7_bringup"]["order72_entry"] == e72
    assert m["m7_bringup"]["order73_entry"] == e73
    assert m["m7_bringup"]["order70_entry"] == v25["m7_bringup"]["order70_entry"]
    assert m["m7_bringup"]["order71_entry"] == v25["m7_bringup"]["order71_entry"]
    assert m["patches"][70]["path"] == SBX_V2  # v3 layers on top of v2
    assert m["patches"][71]["path"] == SB_BT_V3  # v4 layers on top of v3
    for p in m["patches"]:
        assert h(ROOT / p["path"]) == p["sha256"], p["path"]


def test_sandbox_allow_stub_v3_contract():
    text, added, _ = _added(SBX)
    assert "+++ b/bsd/kern/kern_y35a_sandbox_stub.c" in text
    for name, code in (("SET_PROFILE", "0x00"), ("SET_NAMED", "0x01"), ("CHECK", "0x02"),
                       ("CONTAINER_PATH", "0x04"), ("EXT_CONSUME", "0x06"), ("EXT_RELEASE", "0x07"),
                       ("CHECK_BULK", "0x15"), ("PROFILE_BUILTIN", "0x16")):
        assert re.search(rf"#define\s+Y35A_SBX_CALL_{name}\s+{code}\b", added), name
    assert re.search(r"#define\s+Y35A_SBX_CALL_MAX\s+256\b", added)
    assert re.search(r"y35a_sbx_unhandled_seen\[Y35A_SBX_CALL_MAX / 64\]", added)
    assert "OSCompareAndSwap64(" in added
    assert "return ENOENT;" in added
    assert 'strcmp(comm, "tccd") == 0' in added and 'strcmp(comm, "nehelper") == 0' in added
    assert "y35a_sbx: allow call=0x%x pid=%d comm=%s" in added
    assert "y35a_sbx: unhandled call=0x%x pid=%d comm=%s" in added
    for wit in ("SET_PROFILE", "SET_NAMED", "PROFILE_BUILTIN"):
        assert re.search(rf"#define\s+Y35A_SBX_WIT_{wit}\s+0x[124]U\b", added), wit


def test_sb_bt_v4_proc_table_contract():
    text, added, removed = _added(SB_BT)
    assert "+++ b/osfmk/kern/kern_stackshot.c" in text
    assert re.search(r"#define\s+Y35A_SB_BT_NPROC\s+8\b", added)
    assert re.search(r"#define\s+Y35A_SB_BT_NPROC\s+6\b", removed)
    assert re.search(r"#define\s+Y35A_SB_BT_MAX\s+24\b", added)
    assert re.search(r"#define\s+Y35A_SB_BT_MAX\s+18\b", removed)
    assert re.search(r'strncmp\(y35a_bn, "com\.apple\.migrat", 16\) == 0\) \{\s*y35a_bp = 6;', added)
    assert re.search(r'strncmp\(y35a_bn, "installd", 9\) == 0\) \{\s*y35a_bp = 7;', added)


def test_v26_manifest_and_provenance():
    m, pv, v25, v16 = load(V26), load(V26P), load(V25), load(V16)
    b = m["m7_bringup"]
    assert b["name"] == "r208-ios12-bringup-v26" and b["base"] == "r208-ios12-bringup-v25"
    assert "v26" in m["kind"]
    assert m["source_provenance"] == "ci/native-source-provenance.r208-ios12-bringup-v26.json"
    assert m["source_provenance_sha256"] == h(V26P)
    assert pv["patches"] == m["patches"] and pv["m7_bringup"] == b
    assert pv["source_provenance_sha256"] == "0" * 64
    old = v25["m7_bringup"]
    for k, v in old.items():
        if k not in ("name", "base", "patch_count"):
            assert b[k] == v, k
    assert set(b) - set(old) == {"order72_entry", "order73_entry"}
    pins = b["driver_pins"]
    assert pins["commit"] == pins["input_commit"] == INPUT_SHA
    assert pins["input_run_id"] == INPUT_RUN
    assert pins["display_commit"] == DISPLAY_SHA and pins["display_run_id"] == 50205612481
    assert pins["keystore_commit"] == V16_DRIVER_COMMIT
    v25p = load(V25P)
    for k in DRIVER_KEYS:
        assert m[k] == v25[k], k
        if k in v25p:
            assert pv[k] == m[k], k
    assert m["driver_artifact"] == v16["driver_artifact"]
    assert m["keystore_driver_artifact"] == v16["keystore_driver_artifact"]
    a = m["input_driver_artifact"]
    assert (a["run_id"], a["artifact_id"], a["head_sha"]) == (INPUT_RUN, INPUT_ARTIFACT_ID, INPUT_SHA)
    # everything outside patches / m7_bringup / kind / provenance pointer is identical to v25
    skip = {"patches", "m7_bringup", "kind", "source_provenance", "source_provenance_sha256"}
    assert {k: v for k, v in m.items() if k not in skip} == {k: v for k, v in v25.items() if k not in skip}
    pskip = {"patches", "m7_bringup"}
    assert {k: v for k, v in pv.items() if k not in pskip} == {k: v for k, v in v25p.items() if k not in pskip}
    run_native_build.validate_native_provenance(m, ROOT)


def test_v1_to_v25_unmodified():
    files = [f"ci/native-{k}.r208-ios12-bringup-v{i}.json"
             for i in range(1, 26) for k in ("build-manifest", "source-provenance")]
    files = [f for f in files if (ROOT / f).exists()]
    r = subprocess.run(["git", "diff", "--quiet", "HEAD", "--", *files], cwd=ROOT)
    assert r.returncode == 0
