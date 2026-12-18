"""M7 v23: v22 patches (0..67) unchanged + order 68 native-y35a-sb-bt-v1.patch (69 patches); input driver
artifact refreshed to run 50213337639 (head 44f37ad = E-22a: QcomTouch RMI4 F11 function 0x11 fix, PDT/F01
telemetry, y35a_touch_any_prod opt-in); display driver artifact kept at v22 run 50205612481 (head a482bf4);
storage + keystore driver artifacts == v22 == v21 == ... == v16.

Source-file hashes in the downloaded driver-bundle.json files are compared against the *pinned commit's*
blobs (git show <sha>:<path>), never the working tree, so later driver edits cannot break this contract."""
import hashlib
import json
import subprocess
import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts" / "ci"))
import run_native_build  # noqa: E402

V16 = ROOT / "ci/native-build-manifest.r208-ios12-bringup-v16.json"
V22 = ROOT / "ci/native-build-manifest.r208-ios12-bringup-v22.json"
V23 = ROOT / "ci/native-build-manifest.r208-ios12-bringup-v23.json"
V23P = ROOT / "ci/native-source-provenance.r208-ios12-bringup-v23.json"
SB_BT = "patches/xnu/native-y35a-sb-bt-v1.patch"
SB_BT_SHA = "3e96a5bfd29c2dc4e8ea121599ed64e281fe31805f00e2810a2331f523d1e929"
INPUT_BUNDLES = Path("/tmp/w41b-ci/input")
DISPLAY_BUNDLES = Path("/tmp/w39b-ci/display")
INPUT_SHA = "44f37ada5636f4a26c0db0c697c88148cee00975"   # E-22a
DISPLAY_SHA = "a482bf4f60fc3bf69a51833d295cd28badec4c3b"  # E-21a (unchanged from v22)
V16_DRIVER_COMMIT = "abdd613fc19e9ec0d8b1ded9abd3024201f1037c"
BRANCH = "codex/unixnu-ci-package-v2"
# kind -> (run_id, artifact_id, size, zip digest, archive, archive size, archive sha256,
#          bundle manifest sha256, created_at, workflow, head_sha)
ARTIFACTS = {
    "input": (50213337639, 17190715280, 44238,
              "sha256:79440f0074fa9d555dfd76d28f6ed28364232b151e6954beec3b752b1528080b",
              "libQcomInput.a", 109728,
              "0729adc03dbb969f85832949c3d0408fa2ba29936eff280110136ffbc36b19c2",
              "48076220a36b6dad5319a11d0a48422eecea9d31950641366e3efda128657415",
              "2026-12-18T02:59:43Z", "R208 input validation", INPUT_SHA),
    "display": (50205612481, 17186277079, 46743,
                "sha256:710aa8a0489cbe2ef16a3d68345384d8d0aa83bd5439d367b530eed820762980",
                "libQcomDisplay.a", 123184,
                "710e9a98547f78f1a98e000ebe0f75d66e83c21832d04557c2617ca71b8b3d74",
                "4ba8ca6b679c4b538cd796ad421e1d29f5e205d1386fd64db7cef0bafc5539f6",
                "2026-12-18T02:01:36Z", "R208 display validation", DISPLAY_SHA),
}
# E-22a markers that must exist in the pinned input commit's QcomTouch sources.
SOURCE_MARKERS = {
    "drivers/QcomTouch/RmiCore.h": ["FN_F11", "0x11"],
    "drivers/QcomTouch/DigitizerBoot.h": ["FN_F11", "0x11", "y35a_touch_any_prod"],
}


def h(p):
    return hashlib.sha256(Path(p).read_bytes()).hexdigest()


def load(p):
    return json.loads(Path(p).read_text())


def _bundle_dir(kind, run_id):
    root = INPUT_BUNDLES if kind == "input" else DISPLAY_BUNDLES
    return root / f"r208-{kind}-bundle-{run_id}"


def _git(*args):
    return subprocess.run(["git", *args], cwd=ROOT, capture_output=True)


def _pinned_blob(sha, path):
    r = _git("show", f"{sha}:{path}")
    return r.stdout if r.returncode == 0 else None


def _commit_available(sha):
    return _git("cat-file", "-e", f"{sha}^{{commit}}").returncode == 0


def test_v23_patches_are_v22_plus_sb_bt():
    m, v22 = load(V23), load(V22)
    assert m["m7_bringup"]["patch_count"] == 69 == len(m["patches"])
    assert [p["order"] for p in m["patches"]] == list(range(69))
    assert m["patches"][:68] == v22["patches"]
    last = m["patches"][68]
    assert last == {"order": 68, "path": SB_BT, "sha256": SB_BT_SHA, "target_tree": "xnu-source"}
    assert h(ROOT / SB_BT) == SB_BT_SHA
    assert m["m7_bringup"]["order68_entry"] == last
    assert m["m7_bringup"]["order67_entry"] == v22["m7_bringup"]["order67_entry"]
    for p in m["patches"]:
        assert h(ROOT / p["path"]) == p["sha256"], p["path"]


def test_sb_bt_patch_markers():
    text = (ROOT / SB_BT).read_text()
    for needle in ("y35a_sb_bt", "Y35A_SB_BT_MAX", "struct y35a_sb_bt_ent", "y35a_sb_armed"):
        assert needle in text, needle


def test_v23_manifest_and_provenance():
    m, pv, v22, v16 = load(V23), load(V23P), load(V22), load(V16)
    b = m["m7_bringup"]
    assert b["name"] == "r208-ios12-bringup-v23" and b["base"] == "r208-ios12-bringup-v22"
    assert "v23" in m["kind"]
    assert m["source_provenance"] == "ci/native-source-provenance.r208-ios12-bringup-v23.json"
    assert m["source_provenance_sha256"] == h(V23P)
    assert pv["patches"] == m["patches"] and pv["m7_bringup"] == b
    assert pv["source_provenance_sha256"] == "0" * 64
    for k in ("adds", "replaces", "order51_entry", "order52_entry", "order53_entry", "order54_entry",
              "driver_personalities", "tmarks", "tmark_roles", "crypto_emul"):
        if k in v22["m7_bringup"]:
            assert b[k] == v22["m7_bringup"][k], k
    pins, old = b["driver_pins"], v22["m7_bringup"]["driver_pins"]
    assert pins["commit"] == pins["input_commit"] == INPUT_SHA
    assert pins["display_commit"] == old["display_commit"] == DISPLAY_SHA
    assert pins["display_run_id"] == old["display_run_id"] == 50205612481
    assert pins["input_run_id"] == 50213337639
    assert pins["keystore_commit"] == old["keystore_commit"] == V16_DRIVER_COMMIT
    assert pins["storage_commit"] == old["storage_commit"]
    assert pins["storage_run_id"] == old["storage_run_id"] == 49955293567
    assert pins["keystore_run_id"] == old["keystore_run_id"] == 50061077032
    assert pins["tmarks"] == old["tmarks"]
    assert m["driver_artifact"] == v22["driver_artifact"] == v16["driver_artifact"]
    assert m["keystore_driver_artifact"] == v22["keystore_driver_artifact"] == v16["keystore_driver_artifact"]
    assert m["driver_artifact"]["artifact_id"] == 17070364185
    assert m["keystore_driver_artifact"]["artifact_id"] == 17119418698
    assert m["display_driver_artifact"] == v22["display_driver_artifact"]
    assert pv["display_driver_artifact"] == v22["display_driver_artifact"]
    assert m["input_driver_artifact"] != v22["input_driver_artifact"]
    assert pv["input_driver_artifact"] == m["input_driver_artifact"]
    run_native_build.validate_native_provenance(m, ROOT)


@pytest.mark.parametrize("kind", sorted(ARTIFACTS))
def test_v23_driver_artifact_pins(kind):
    run_id, aid, size, digest, lib, lib_size, lib_sha, bm_sha, created, workflow, sha = ARTIFACTS[kind]
    a = load(V23)[f"{kind}_driver_artifact"]
    assert a["name"] == a["artifact_name"] == f"r208-{kind}-bundle-{run_id}"
    assert (a["run_id"], a["artifact_id"], a["artifact_zip_digest"]) == (run_id, aid, digest)
    assert a["artifact_size_bytes"] == size and a["created_at"] == created
    assert a["head_sha"] == sha and a["head_branch"] == BRANCH
    assert a["workflow_name"] == workflow
    assert a["archive"]["name"] == lib and a["archive"]["sha256"] == lib_sha
    assert a["archive"]["size"] == lib_size
    assert a["bundle_manifest"]["sha256"] == bm_sha
    assert load(V23P)["m7_bringup"]["driver_pins"][f"{kind}_run_id"] == run_id


@pytest.mark.parametrize("kind", sorted(ARTIFACTS))
def test_v23_downloaded_bundle_matches_pins(kind):
    run_id, aid, size, digest, lib, lib_size, lib_sha, bm_sha, created, workflow, sha = ARTIFACTS[kind]
    a = load(V23)[f"{kind}_driver_artifact"]
    d = _bundle_dir(kind, run_id)
    if not d.is_dir():
        pytest.skip(f"downloaded {kind} bundle not available")
    bundle = load(d / "driver-bundle.json")
    assert h(d / "driver-bundle.json") == bm_sha and h(d / lib) == lib_sha
    assert bundle["archive"]["sha256"] == lib_sha
    assert bundle["archive"]["size"] == a["archive"]["size"] == (d / lib).stat().st_size
    assert a["components"] == bundle["components"]
    if not _commit_available(sha):
        pytest.skip(f"pinned commit {sha[:7]} not reachable in this checkout")
    for record in bundle["source_files"]:
        blob = _pinned_blob(sha, record["path"])
        assert blob is not None, record["path"]
        assert hashlib.sha256(blob).hexdigest() == record["sha256"], record["path"]
        assert len(blob) == record["size"], record["path"]


def test_v23_pinned_sources_carry_e22a_markers():
    if not _commit_available(INPUT_SHA):
        pytest.skip("pinned commit 44f37ad not reachable in this checkout")
    for path, needles in SOURCE_MARKERS.items():
        blob = _pinned_blob(INPUT_SHA, path)
        assert blob is not None, path
        text = blob.decode("utf-8", "replace")
        for needle in needles:
            assert needle in text, f"{path}: missing {needle!r}"


def test_v1_to_v22_unmodified():
    files = [f"ci/native-{k}.r208-ios12-bringup-v{i}.json"
             for i in range(1, 23) for k in ("build-manifest", "source-provenance")]
    files = [f for f in files if (ROOT / f).exists()]
    r = subprocess.run(["git", "diff", "--quiet", "HEAD", "--", *files], cwd=ROOT)
    assert r.returncode == 0
