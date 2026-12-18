"""M7 v24: v23 patches (0..68) unchanged + order 69 native-y35a-sb-bt-v2.patch (70 patches); input driver
artifact refreshed to run 50224730257 (head f2c78c3 = E-23a: HidShim4903 publishes the 16G102 IOCFPlugInTypes
0516B563-B15B-11DA-96EB-0014519758EF -> IOHIDFamily.kext/PlugIns/IOHIDLib.plugin, HIDServiceSupport, and
newUserClient / bounded HIDSHIM_UC_LOG diagnostics); display driver artifact kept at run 50205612481
(head a482bf4); storage + keystore driver artifacts == v23 == v22 == ... == v16.

Source-file hashes in the downloaded driver-bundle.json are compared against the *pinned commit's*
blobs (git show <sha>:<path>), never the working tree, so later driver edits cannot break this contract."""
import hashlib
import json
import re
import subprocess
import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts" / "ci"))
import run_native_build  # noqa: E402

V16 = ROOT / "ci/native-build-manifest.r208-ios12-bringup-v16.json"
V23 = ROOT / "ci/native-build-manifest.r208-ios12-bringup-v23.json"
V24 = ROOT / "ci/native-build-manifest.r208-ios12-bringup-v24.json"
V24P = ROOT / "ci/native-source-provenance.r208-ios12-bringup-v24.json"
SB_BT_V1 = "patches/xnu/native-y35a-sb-bt-v1.patch"
SB_BT = "patches/xnu/native-y35a-sb-bt-v2.patch"
SB_BT_SHA = "c2e9354340921b54a7293fc1a8a4af8598ca76bc3ed5c4ceb0f414d115762c5a"
INPUT_BUNDLES = Path("/tmp/w43-input-bundle")
INPUT_SHA = "f2c78c303f0cee5bdca8a3e14c892ee201a83b77"   # E-23a
DISPLAY_SHA = "a482bf4f60fc3bf69a51833d295cd28badec4c3b"  # E-21a (unchanged from v22/v23)
V16_DRIVER_COMMIT = "abdd613fc19e9ec0d8b1ded9abd3024201f1037c"
BRANCH = "codex/unixnu-ci-package-v2"
INPUT_RUN = 50224730257
INPUT_ARTIFACT_ID = 17195156737
INPUT_ZIP_SIZE = 44943
INPUT_ZIP_DIGEST = "sha256:b1efdfccc3e933903440fa27dbf5ab76542f3c40e0de70705977911525b9abf2"
INPUT_LIB_SHA = "ba9282e54cf875d2c01eca722df89eabda4c2b9c7d6e353e6abd9926a0881513"
INPUT_LIB_SIZE = 111792
INPUT_BM_SHA = "d573404346d893ec1fd3ddc734cf396dc3c876a244329dfa10e2474a48b59098"
INPUT_CREATED = "2026-12-18T04:29:01Z"
PLUGIN_UUID = "0516B563-B15B-11DA-96EB-0014519758EF"
# E-23a markers that must exist in the pinned input commit's HidShim4903 sources.
SOURCE_MARKERS = {
    "drivers/HidShim4903/HidEventWire12.h": [PLUGIN_UUID, "IOHIDFamily.kext/PlugIns/IOHIDLib.plugin",
                                             "HIDServiceSupport"],
    "drivers/HidShim4903/HidShimEventService.cpp": ["HIDServiceSupport", "newUserClient", "HIDSHIM_UC_LOG"],
    "drivers/HidShim4903/HidShimEventService.h": ["HIDServiceSupport", "newUserClient"],
}


def h(p):
    return hashlib.sha256(Path(p).read_bytes()).hexdigest()


def load(p):
    return json.loads(Path(p).read_text())


def _git(*args):
    return subprocess.run(["git", *args], cwd=ROOT, capture_output=True)


def _pinned_blob(sha, path):
    r = _git("show", f"{sha}:{path}")
    return r.stdout if r.returncode == 0 else None


def _commit_available(sha):
    return _git("cat-file", "-e", f"{sha}^{{commit}}").returncode == 0


def test_v24_patches_are_v23_plus_sb_bt_v2():
    m, v23 = load(V24), load(V23)
    assert m["m7_bringup"]["patch_count"] == 70 == len(m["patches"])
    assert [p["order"] for p in m["patches"]] == list(range(70))
    assert m["patches"][:69] == v23["patches"]
    last = m["patches"][69]
    assert last == {"order": 69, "path": SB_BT, "sha256": SB_BT_SHA, "target_tree": "xnu-source"}
    assert h(ROOT / SB_BT) == SB_BT_SHA
    assert m["m7_bringup"]["order69_entry"] == last
    assert m["m7_bringup"]["order68_entry"] == v23["m7_bringup"]["order68_entry"]
    assert m["patches"][68]["path"] == SB_BT_V1  # v2 layers on top of v1
    for p in m["patches"]:
        assert h(ROOT / p["path"]) == p["sha256"], p["path"]


def test_sb_bt_v2_frame_and_per_proc_cap_contract():
    text = (ROOT / SB_BT).read_text()
    added = "\n".join(l[1:] for l in text.splitlines() if l.startswith("+") and not l.startswith("+++"))
    removed = "\n".join(l[1:] for l in text.splitlines() if l.startswith("-") and not l.startswith("---"))
    assert re.search(r"#define\s+Y35A_SB_BT_NF\s+24\b", added)
    assert re.search(r"#define\s+Y35A_SB_BT_MAX\s+12\b", added)
    assert re.search(r"#define\s+Y35A_SB_BT_MAX\s+8\b", removed)
    assert re.search(r"#define\s+Y35A_SB_BT_NPROC\s+4\b", added)
    assert re.search(r"#define\s+Y35A_SB_BT_PER_PROC\s+3\b", added)
    assert "y35a_sb_bt_pn[Y35A_SB_BT_NPROC]" in added
    assert "< Y35A_SB_BT_PER_PROC" in added
    for needle in ("y35a_sb_bt", "struct y35a_sb_bt_ent", "y35a_sb_armed"):
        assert needle in text, needle


def test_v24_manifest_and_provenance():
    m, pv, v23, v16 = load(V24), load(V24P), load(V23), load(V16)
    b = m["m7_bringup"]
    assert b["name"] == "r208-ios12-bringup-v24" and b["base"] == "r208-ios12-bringup-v23"
    assert "v24" in m["kind"]
    assert m["source_provenance"] == "ci/native-source-provenance.r208-ios12-bringup-v24.json"
    assert m["source_provenance_sha256"] == h(V24P)
    assert pv["patches"] == m["patches"] and pv["m7_bringup"] == b
    assert pv["source_provenance_sha256"] == "0" * 64
    for k in ("adds", "replaces", "order51_entry", "order52_entry", "order53_entry", "order54_entry",
              "driver_personalities", "tmarks", "tmark_roles", "crypto_emul"):
        if k in v23["m7_bringup"]:
            assert b[k] == v23["m7_bringup"][k], k
    pins, old = b["driver_pins"], v23["m7_bringup"]["driver_pins"]
    assert pins["commit"] == pins["input_commit"] == INPUT_SHA
    assert pins["display_commit"] == old["display_commit"] == DISPLAY_SHA
    assert pins["display_run_id"] == old["display_run_id"] == 50205612481
    assert pins["input_run_id"] == INPUT_RUN
    assert pins["keystore_commit"] == old["keystore_commit"] == V16_DRIVER_COMMIT
    assert pins["storage_commit"] == old["storage_commit"]
    assert pins["storage_run_id"] == old["storage_run_id"] == 49955293567
    assert pins["keystore_run_id"] == old["keystore_run_id"] == 50061077032
    assert pins["tmarks"] == old["tmarks"]
    assert m["driver_artifact"] == v23["driver_artifact"] == v16["driver_artifact"]
    assert m["keystore_driver_artifact"] == v23["keystore_driver_artifact"] == v16["keystore_driver_artifact"]
    assert m["display_driver_artifact"] == v23["display_driver_artifact"]
    assert pv["display_driver_artifact"] == v23["display_driver_artifact"]
    assert m["input_driver_artifact"] != v23["input_driver_artifact"]
    assert pv["input_driver_artifact"] == m["input_driver_artifact"]
    run_native_build.validate_native_provenance(m, ROOT)


def test_v24_input_driver_artifact_pins():
    a = load(V24)["input_driver_artifact"]
    assert a["name"] == a["artifact_name"] == f"r208-input-bundle-{INPUT_RUN}"
    assert (a["run_id"], a["artifact_id"], a["artifact_zip_digest"]) == (INPUT_RUN, INPUT_ARTIFACT_ID,
                                                                         INPUT_ZIP_DIGEST)
    assert a["artifact_size_bytes"] == INPUT_ZIP_SIZE and a["created_at"] == INPUT_CREATED
    assert a["head_sha"] == INPUT_SHA and a["head_branch"] == BRANCH
    assert a["workflow_name"] == "R208 input validation"
    assert a["archive"] == {"name": "libQcomInput.a", "path": "libQcomInput.a",
                            "sha256": INPUT_LIB_SHA, "size": INPUT_LIB_SIZE}
    assert a["bundle_manifest"]["sha256"] == INPUT_BM_SHA
    assert a["components"] == ["QcomQupI2c", "QcomTouch", "HidShim4903"]


def test_v24_downloaded_api_metadata_matches_pins():
    p = INPUT_BUNDLES / "artifacts.json"
    if not p.is_file():
        pytest.skip("artifact API metadata not available")
    (art,) = [x for x in load(p)["artifacts"] if x["id"] == INPUT_ARTIFACT_ID]
    assert art["name"] == f"r208-input-bundle-{INPUT_RUN}"
    assert art["size_in_bytes"] == INPUT_ZIP_SIZE and art["digest"] == INPUT_ZIP_DIGEST
    assert art["created_at"] == INPUT_CREATED
    assert art["workflow_run"]["id"] == INPUT_RUN and art["workflow_run"]["head_sha"] == INPUT_SHA


def test_v24_downloaded_bundle_matches_pins():
    d = INPUT_BUNDLES / "unpacked"
    if not d.is_dir():
        pytest.skip("downloaded input bundle not available")
    bundle = load(d / "driver-bundle.json")
    assert h(d / "driver-bundle.json") == INPUT_BM_SHA and h(d / "libQcomInput.a") == INPUT_LIB_SHA
    assert bundle["archive"]["sha256"] == INPUT_LIB_SHA
    assert bundle["archive"]["size"] == INPUT_LIB_SIZE == (d / "libQcomInput.a").stat().st_size
    assert load(V24)["input_driver_artifact"]["components"] == bundle["components"]
    if not _commit_available(INPUT_SHA):
        pytest.skip("pinned commit f2c78c3 not reachable in this checkout")
    for record in bundle["source_files"]:
        blob = _pinned_blob(INPUT_SHA, record["path"])
        assert blob is not None, record["path"]
        assert hashlib.sha256(blob).hexdigest() == record["sha256"], record["path"]
        assert len(blob) == record["size"], record["path"]


def test_v24_pinned_sources_carry_e23a_markers():
    if not _commit_available(INPUT_SHA):
        pytest.skip("pinned commit f2c78c3 not reachable in this checkout")
    for path, needles in SOURCE_MARKERS.items():
        blob = _pinned_blob(INPUT_SHA, path)
        assert blob is not None, path
        text = blob.decode("utf-8", "replace")
        for needle in needles:
            assert needle in text, f"{path}: missing {needle!r}"


def test_v1_to_v23_unmodified():
    files = [f"ci/native-{k}.r208-ios12-bringup-v{i}.json"
             for i in range(1, 24) for k in ("build-manifest", "source-provenance")]
    files = [f for f in files if (ROOT / f).exists()]
    r = subprocess.run(["git", "diff", "--quiet", "HEAD", "--", *files], cwd=ROOT)
    assert r.returncode == 0
