"""M7 v25: v24 patches (0..69) unchanged + order 70 native-y35a-sandbox-allow-stub-v2.patch
(bsd/kern/kern_y35a_sandbox_stub.c: 0x00 set_profile, 0x01 set_named_profile / sandbox_init, 0x06
extension_consume with positive int64 handle copyout, 0x07 extension_release, bounded "y35a_sbx: unhandled
call" log) + order 71 native-y35a-sb-bt-v3.patch (osfmk/kern/kern_stackshot.c: NPROC 4 -> 6, MAX 12 -> 18,
adds exact-match lsd + profiled) = 72 patches. All four driver artifacts (storage, input, display, keystore)
are byte-identical to v24."""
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
V24 = ROOT / "ci/native-build-manifest.r208-ios12-bringup-v24.json"
V25 = ROOT / "ci/native-build-manifest.r208-ios12-bringup-v25.json"
V25P = ROOT / "ci/native-source-provenance.r208-ios12-bringup-v25.json"
SBX_V1 = "patches/xnu/native-y35a-sandbox-allow-stub-v1.patch"
SBX = "patches/xnu/native-y35a-sandbox-allow-stub-v2.patch"
SBX_SHA = "2b8133c0b6465a594cb25f4824ddd1b77e4470d351d6c99280a42ab78a58183f"
SB_BT_V2 = "patches/xnu/native-y35a-sb-bt-v2.patch"
SB_BT = "patches/xnu/native-y35a-sb-bt-v3.patch"
SB_BT_SHA = "00149f8d8cfb9cc7f7753ea668d91cae60d68027944e1382d8c9155913d80e94"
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


def test_v25_patches_are_v24_plus_sbx_v2_and_sb_bt_v3():
    m, v24 = load(V25), load(V24)
    assert m["m7_bringup"]["patch_count"] == 72 == len(m["patches"])
    assert [p["order"] for p in m["patches"]] == list(range(72))
    assert m["patches"][:70] == v24["patches"]
    e70, e71 = m["patches"][70], m["patches"][71]
    assert e70 == {"order": 70, "path": SBX, "sha256": SBX_SHA, "target_tree": "xnu-source"}
    assert e71 == {"order": 71, "path": SB_BT, "sha256": SB_BT_SHA, "target_tree": "xnu-source"}
    assert h(ROOT / SBX) == SBX_SHA and h(ROOT / SB_BT) == SB_BT_SHA
    assert m["m7_bringup"]["order70_entry"] == e70
    assert m["m7_bringup"]["order71_entry"] == e71
    assert m["m7_bringup"]["order69_entry"] == v24["m7_bringup"]["order69_entry"]
    assert m["patches"][69]["path"] == SB_BT_V2  # v3 layers on top of v2
    assert SBX_V1 in [p["path"] for p in m["patches"][:70]]  # v2 layers on top of v1
    for p in m["patches"]:
        assert h(ROOT / p["path"]) == p["sha256"], p["path"]


def test_sandbox_allow_stub_v2_contract():
    text, added, _ = _added(SBX)
    assert "+++ b/bsd/kern/kern_y35a_sandbox_stub.c" in text
    for name, code in (("SET_PROFILE", "0x00"), ("SET_NAMED", "0x01"),
                       ("EXT_CONSUME", "0x06"), ("EXT_RELEASE", "0x07")):
        assert re.search(rf"#define\s+Y35A_SBX_CALL_{name}\s+{code}\b", added), name
    assert "sandbox_init" in added and "handle_out" in added
    assert "copyin(" in added and "copyout(&handle" in added
    assert 'y35a_sbx: unhandled call=0x%x pid=%d' in added
    assert re.search(r"OSIncrementAtomic\(&y35a_sbx_unhandled_logs\)\s*<\s*32", added)


def test_sb_bt_v3_proc_table_contract():
    text, added, removed = _added(SB_BT)
    assert "+++ b/osfmk/kern/kern_stackshot.c" in text
    assert re.search(r"#define\s+Y35A_SB_BT_NPROC\s+6\b", added)
    assert re.search(r"#define\s+Y35A_SB_BT_NPROC\s+4\b", removed)
    assert re.search(r"#define\s+Y35A_SB_BT_MAX\s+18\b", added)
    assert re.search(r"#define\s+Y35A_SB_BT_MAX\s+12\b", removed)
    assert 'strncmp(y35a_bn, "lsd", 4) == 0' in added
    assert 'strncmp(y35a_bn, "profiled", 9) == 0' in added


def test_v25_manifest_and_provenance():
    m, pv, v24, v16 = load(V25), load(V25P), load(V24), load(V16)
    b = m["m7_bringup"]
    assert b["name"] == "r208-ios12-bringup-v25" and b["base"] == "r208-ios12-bringup-v24"
    assert "v25" in m["kind"]
    assert m["source_provenance"] == "ci/native-source-provenance.r208-ios12-bringup-v25.json"
    assert m["source_provenance_sha256"] == h(V25P)
    assert pv["patches"] == m["patches"] and pv["m7_bringup"] == b
    assert pv["source_provenance_sha256"] == "0" * 64
    old = v24["m7_bringup"]
    for k, v in old.items():
        if k not in ("name", "base", "patch_count"):
            assert b[k] == v, k
    assert set(b) - set(old) == {"order70_entry", "order71_entry"}
    pins = b["driver_pins"]
    assert pins["commit"] == pins["input_commit"] == INPUT_SHA
    assert pins["input_run_id"] == INPUT_RUN
    assert pins["display_commit"] == DISPLAY_SHA and pins["display_run_id"] == 50205612481
    assert pins["keystore_commit"] == V16_DRIVER_COMMIT
    for k in DRIVER_KEYS:
        assert m[k] == v24[k], k
        if k in v24 and k in load(ROOT / "ci/native-source-provenance.r208-ios12-bringup-v24.json"):
            assert pv[k] == m[k], k
    assert m["driver_artifact"] == v16["driver_artifact"]
    assert m["keystore_driver_artifact"] == v16["keystore_driver_artifact"]
    a = m["input_driver_artifact"]
    assert (a["run_id"], a["artifact_id"], a["head_sha"]) == (INPUT_RUN, INPUT_ARTIFACT_ID, INPUT_SHA)
    # everything outside patches / m7_bringup / kind / provenance pointer is identical to v24
    skip = {"patches", "m7_bringup", "kind", "source_provenance", "source_provenance_sha256"}
    assert {k: v for k, v in m.items() if k not in skip} == {k: v for k, v in v24.items() if k not in skip}
    run_native_build.validate_native_provenance(m, ROOT)


def test_v1_to_v24_unmodified():
    files = [f"ci/native-{k}.r208-ios12-bringup-v{i}.json"
             for i in range(1, 25) for k in ("build-manifest", "source-provenance")]
    files = [f for f in files if (ROOT / f).exists()]
    r = subprocess.run(["git", "diff", "--quiet", "HEAD", "--", *files], cwd=ROOT)
    assert r.returncode == 0
