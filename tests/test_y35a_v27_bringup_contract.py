"""M7 v27: v26 patches (0..73) unchanged + order 74 native-y35a-sandbox-allow-stub-v4.patch
(bsd/kern/kern_y35a_sandbox_stub.c: 0x03 note, 0x05 extension_issue copyout non-"invalid" token,
0x08 extension_update_file, 0x0d set_container_path, 0x0f user_state_item_buffer_send,
0x10 sb_inspect_subsystem zeroed 8-byte empty packbuff, 0x1c reference_retain copyout handle,
0x1d reference_release; 0x104 kept ENOSYS) + order 75 native-y35a-sb-bt-v5.patch
(osfmk/kern/kern_stackshot.c: NPROC 8 -> 9, MAX 24 -> 27, containermanager as class 8) = 76 patches.
All four driver artifacts (storage, input, display, keystore) are byte-identical to v26."""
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
V26 = ROOT / "ci/native-build-manifest.r208-ios12-bringup-v26.json"
V26P = ROOT / "ci/native-source-provenance.r208-ios12-bringup-v26.json"
V27 = ROOT / "ci/native-build-manifest.r208-ios12-bringup-v27.json"
V27P = ROOT / "ci/native-source-provenance.r208-ios12-bringup-v27.json"
SBX_V3 = "patches/xnu/native-y35a-sandbox-allow-stub-v3.patch"
SBX = "patches/xnu/native-y35a-sandbox-allow-stub-v4.patch"
SBX_SHA = "205c26b93c9fdbe458f5e675afdbb6aad8a7e1fc422703a94e7a3d9f4d92642b"
SB_BT_V4 = "patches/xnu/native-y35a-sb-bt-v4.patch"
SB_BT = "patches/xnu/native-y35a-sb-bt-v5.patch"
SB_BT_SHA = "f7f3571057e19ae1d8633331465dd6206a50d9a18350bfaa4ee20c34d987f0ea"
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


def test_v27_patches_are_v26_plus_sbx_v4_and_sb_bt_v5():
    m, v26 = load(V27), load(V26)
    assert m["m7_bringup"]["patch_count"] == 76 == len(m["patches"])
    assert [p["order"] for p in m["patches"]] == list(range(76))
    assert m["patches"][:74] == v26["patches"]
    e74, e75 = m["patches"][74], m["patches"][75]
    assert e74 == {"order": 74, "path": SBX, "sha256": SBX_SHA, "target_tree": "xnu-source"}
    assert e75 == {"order": 75, "path": SB_BT, "sha256": SB_BT_SHA, "target_tree": "xnu-source"}
    assert h(ROOT / SBX) == SBX_SHA and h(ROOT / SB_BT) == SB_BT_SHA
    assert m["m7_bringup"]["order74_entry"] == e74
    assert m["m7_bringup"]["order75_entry"] == e75
    for key in ("order70_entry", "order71_entry", "order72_entry", "order73_entry"):
        assert m["m7_bringup"][key] == v26["m7_bringup"][key]
    assert m["patches"][72]["path"] == SBX_V3  # v4 layers on top of v3
    assert m["patches"][73]["path"] == SB_BT_V4  # v5 layers on top of v4
    for p in m["patches"]:
        assert h(ROOT / p["path"]) == p["sha256"], p["path"]


def test_sandbox_allow_stub_v4_contract():
    text, added, _ = _added(SBX)
    assert "+++ b/bsd/kern/kern_y35a_sandbox_stub.c" in text
    for name, code in (
        ("NOTE", "0x03"),
        ("EXT_ISSUE", "0x05"),
        ("EXT_UPDATE_FILE", "0x08"),
        ("SET_CONTAINER_PATH", "0x0d"),
        ("USER_STATE_SEND", "0x0f"),
        ("INSPECT_SUBSYSTEM", "0x10"),
        ("REF_RETAIN", "0x1c"),
        ("REF_RELEASE", "0x1d"),
    ):
        assert re.search(rf"#define\s+Y35A_SBX_CALL_{name}\s+{code}\b", added), name
    assert '"y35a;00000000;0;stub"' in added
    assert re.search(r"#define\s+Y35A_SBX_USER_STATE_MAX\s+0x100000ULL\b", added)
    assert "copyout(&zero, (user_addr_t)args[2], sizeof(zero))" in added
    assert "copyout(&out_sz, (user_addr_t)args[4], sizeof(out_sz))" in added
    assert "OSIncrementAtomic64(&y35a_sbx_ext_handle)" in added
    assert re.search(r"case\s+0x104\b", added) is None
    assert "Y35A Sandbox allow-stub v4 (full bringup)" in added


def test_sb_bt_v5_proc_table_contract():
    text, added, removed = _added(SB_BT)
    assert "+++ b/osfmk/kern/kern_stackshot.c" in text
    assert re.search(r"#define\s+Y35A_SB_BT_NPROC\s+9\b", added)
    assert re.search(r"#define\s+Y35A_SB_BT_NPROC\s+8\b", removed)
    assert re.search(r"#define\s+Y35A_SB_BT_MAX\s+27\b", added)
    assert re.search(r"#define\s+Y35A_SB_BT_MAX\s+24\b", removed)
    assert re.search(r'strncmp\(y35a_bn, "containermanager", 16\) == 0\)\s*\{\s*y35a_bp = 8;', added)


def test_v27_manifest_and_provenance():
    m, pv, v26, v16 = load(V27), load(V27P), load(V26), load(V16)
    b = m["m7_bringup"]
    assert b["name"] == "r208-ios12-bringup-v27" and b["base"] == "r208-ios12-bringup-v26"
    assert "v27" in m["kind"]
    assert m["source_provenance"] == "ci/native-source-provenance.r208-ios12-bringup-v27.json"
    assert m["source_provenance_sha256"] == h(V27P)
    assert pv["patches"] == m["patches"] and pv["m7_bringup"] == b
    assert pv["source_provenance_sha256"] == "0" * 64
    old = v26["m7_bringup"]
    for k, v in old.items():
        if k not in ("name", "base", "patch_count"):
            assert b[k] == v, k
    assert set(b) - set(old) == {"order74_entry", "order75_entry"}
    pins = b["driver_pins"]
    assert pins["commit"] == pins["input_commit"] == INPUT_SHA
    assert pins["input_run_id"] == INPUT_RUN
    assert pins["display_commit"] == DISPLAY_SHA and pins["display_run_id"] == 50205612481
    assert pins["keystore_commit"] == V16_DRIVER_COMMIT
    v26p = load(V26P)
    for k in DRIVER_KEYS:
        assert m[k] == v26[k], k
        if k in v26p:
            assert pv[k] == m[k], k
    assert m["driver_artifact"] == v16["driver_artifact"]
    assert m["keystore_driver_artifact"] == v16["keystore_driver_artifact"]
    a = m["input_driver_artifact"]
    assert (a["run_id"], a["artifact_id"], a["head_sha"]) == (INPUT_RUN, INPUT_ARTIFACT_ID, INPUT_SHA)
    skip = {"patches", "m7_bringup", "kind", "source_provenance", "source_provenance_sha256"}
    assert {k: v for k, v in m.items() if k not in skip} == {k: v for k, v in v26.items() if k not in skip}
    pskip = {"patches", "m7_bringup"}
    assert {k: v for k, v in pv.items() if k not in pskip} == {k: v for k, v in v26p.items() if k not in pskip}
    run_native_build.validate_native_provenance(m, ROOT)


def test_v1_to_v26_unmodified():
    files = [
        f"ci/native-{k}.r208-ios12-bringup-v{i}.json"
        for i in range(1, 27)
        for k in ("build-manifest", "source-provenance")
    ]
    files = [f for f in files if (ROOT / f).exists()]
    r = subprocess.run(["git", "diff", "--quiet", "HEAD", "--", *files], cwd=ROOT)
    assert r.returncode == 0
