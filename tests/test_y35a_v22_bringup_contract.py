"""M7 v22: v21 patches (0..66) unchanged + order 67 native-y35a-sb-diag-v1.patch (68 patches); input + display
driver artifacts refreshed to the Wave 39B runs (50205605864 / 50205612481, head a482bf4 = E-21a: QcomQupI2c
post-L16 reset ordering + pre-clear NACK + scanBus/qupTouchBringUp; QcomDisplay sel=55 SetMatrix);
storage + keystore driver artifacts == v21 == v20 == ... == v16.

Source-file hashes in the downloaded driver-bundle.json files are compared against the *pinned commit's*
blobs (git show <sha>:<path>), never the working tree, so later driver edits cannot break this contract."""
import hashlib
import json
import struct
import subprocess
import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts" / "ci"))
sys.path.insert(0, str(ROOT / "scripts" / "y35a"))
import run_native_build  # noqa: E402
import make_adt  # noqa: E402

V16 = ROOT / "ci/native-build-manifest.r208-ios12-bringup-v16.json"
V21 = ROOT / "ci/native-build-manifest.r208-ios12-bringup-v21.json"
V22 = ROOT / "ci/native-build-manifest.r208-ios12-bringup-v22.json"
V22P = ROOT / "ci/native-source-provenance.r208-ios12-bringup-v22.json"
SB_DIAG = "patches/xnu/native-y35a-sb-diag-v1.patch"
INPUT_BUNDLES = Path("/tmp/w39b-ci/input")
DISPLAY_BUNDLES = Path("/tmp/w39b-ci/display")
HEAD_SHA = "a482bf4f60fc3bf69a51833d295cd28badec4c3b"
V16_DRIVER_COMMIT = "abdd613fc19e9ec0d8b1ded9abd3024201f1037c"
BRANCH = "codex/unixnu-ci-package-v2"
# kind -> (run_id, artifact_id, size, zip digest, archive, archive size, archive sha256,
#          bundle manifest sha256, created_at, workflow)
ARTIFACTS = {
    "input": (50205605864, 17184819810, 43598,
              "sha256:b4f629fef9197a9bd2f2db0e3ef85b1e1400b6a47e9373e129bfd4931274d30a",
              "libQcomInput.a", 108256,
              "7becd768fe8f9ea3f04d5cbafcfa3a9470e6325a4ad1833274cb986a53440e2c",
              "0dc549e16bab51cda4b62e233d5c13070d61bf270f0c4cbc4d796e713702a208",
              "2026-12-18T02:02:05Z", "R208 input validation"),
    "display": (50205612481, 17186277079, 46743,
                "sha256:710aa8a0489cbe2ef16a3d68345384d8d0aa83bd5439d367b530eed820762980",
                "libQcomDisplay.a", 123184,
                "710e9a98547f78f1a98e000ebe0f75d66e83c21832d04557c2617ca71b8b3d74",
                "4ba8ca6b679c4b538cd796ad421e1d29f5e205d1386fd64db7cef0bafc5539f6",
                "2026-12-18T02:01:36Z", "R208 display validation"),
}
# Strings that must exist in the pinned-commit driver sources
# (E-21a: QcomQupI2c post-L16 reset ordering / scanBus / qupTouchBringUp; QcomDisplay sel=55 SetMatrix).
SOURCE_MARKERS = {
    "drivers/QcomQupI2c/I2cCore.h": ["qupTouchBringUp", "scanBus"],
    "drivers/QcomQupI2c/NativeQupI2c.cpp": ["qupTouchBringUp", "scanBus"],
    "drivers/QcomDisplay/DisplayCore.h": ["kSelSetMatrix"],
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


def _pinned_blob(path):
    """Bytes of <path> at the pinned commit, or None when that commit is unavailable."""
    r = _git("show", f"{HEAD_SHA}:{path}")
    return r.stdout if r.returncode == 0 else None


def _pinned_commit_available():
    return _git("cat-file", "-e", f"{HEAD_SHA}^{{commit}}").returncode == 0


def _chosen(tree):
    """Property name -> value bytes of /chosen, via a flat scan of the ADT blob."""
    import re
    props = {}
    for name in (b"chip-id", b"debug-enabled", b"display-scale"):
        idx = tree.find(name.ljust(32, b"\0"))
        if idx != -1:
            length = struct.unpack_from("<I", tree, idx + 32)[0] & 0x7FFFFFFF
            props[name.decode()] = tree[idx + 36: idx + 36 + length]
    return props


def test_v22_patches_are_v21_plus_sb_diag():
    m, v21 = load(V22), load(V21)
    assert m["m7_bringup"]["patch_count"] == 68 == len(m["patches"])
    assert [p["order"] for p in m["patches"]] == list(range(68))
    assert m["patches"][:67] == v21["patches"]
    last = m["patches"][67]
    assert last["path"] == SB_DIAG and last["order"] == 67 and last["target_tree"] == "xnu-source"
    assert last["sha256"] == h(ROOT / SB_DIAG)
    assert m["m7_bringup"]["order67_entry"] == last
    for p in m["patches"]:
        assert h(ROOT / p["path"]) == p["sha256"], p["path"]


def test_sb_diag_patch_is_hardened():
    """kdp_stackshot_record_task must validate the proc-name pointer itself (not only the proc) before strncmp."""
    text = (ROOT / SB_DIAG).read_text()
    assert "ml_validate_nofault((vm_offset_t)y35a_cm, 16)" in text
    assert text.index("proc_name_address(task->bsd_info)") < text.index("ml_validate_nofault((vm_offset_t)y35a_cm, 16)") \
        < text.index("strncmp(y35a_cm")
    assert "y35a_cm != NULL" in text or "(y35a_cm != NULL)" in text


def test_v22_manifest_and_provenance():
    m, pv, v21, v16 = load(V22), load(V22P), load(V21), load(V16)
    b = m["m7_bringup"]
    assert b["name"] == "r208-ios12-bringup-v22" and b["base"] == "r208-ios12-bringup-v21"
    assert "v22" in m["kind"]
    assert m["source_provenance"] == "ci/native-source-provenance.r208-ios12-bringup-v22.json"
    assert m["source_provenance_sha256"] == h(V22P)
    assert pv["patches"] == m["patches"] and pv["m7_bringup"] == b
    assert pv["source_provenance_sha256"] == "0" * 64
    for k in ("adds", "replaces", "order51_entry", "order52_entry", "order53_entry", "order54_entry",
              "driver_personalities", "tmarks", "tmark_roles", "crypto_emul"):
        if k in v21["m7_bringup"]:
            assert b[k] == v21["m7_bringup"][k], k
    pins, old = b["driver_pins"], v21["m7_bringup"]["driver_pins"]
    assert pins["commit"] == pins["input_commit"] == pins["display_commit"] == HEAD_SHA
    assert pins["keystore_commit"] == old["keystore_commit"] == V16_DRIVER_COMMIT
    assert pins["storage_commit"] == old["storage_commit"]
    assert pins["storage_run_id"] == old["storage_run_id"] == 49955293567
    assert pins["keystore_run_id"] == old["keystore_run_id"] == 50061077032
    assert (pins["input_run_id"], pins["display_run_id"]) == (50205605864, 50205612481)
    assert pins["tmarks"] == old["tmarks"]
    # storage + keystore artifacts are byte-identical to v21 (and v16)
    assert m["driver_artifact"] == v21["driver_artifact"] == v16["driver_artifact"]
    assert m["keystore_driver_artifact"] == v21["keystore_driver_artifact"] == v16["keystore_driver_artifact"]
    assert m["driver_artifact"]["run_id"] == 49955293567
    assert m["driver_artifact"]["artifact_id"] == 17070364185
    assert m["driver_artifact"]["ci_provenance"]["artifact_name"] == "r208-native-storage-drivers-49955293567"
    assert m["keystore_driver_artifact"]["run_id"] == 50061077032
    assert m["keystore_driver_artifact"]["artifact_id"] == 17119418698
    assert m["keystore_driver_artifact"]["name"] == "r208-keystore-bundle-50061077032"
    # input + display artifacts really moved
    assert m["input_driver_artifact"] != v21["input_driver_artifact"]
    assert m["display_driver_artifact"] != v21["display_driver_artifact"]
    run_native_build.validate_native_provenance(m, ROOT)


@pytest.mark.parametrize("kind", sorted(ARTIFACTS))
def test_v22_driver_artifact_pins(kind):
    run_id, aid, size, digest, lib, lib_size, lib_sha, bm_sha, created, workflow = ARTIFACTS[kind]
    a = load(V22)[f"{kind}_driver_artifact"]
    assert a["name"] == a["artifact_name"] == f"r208-{kind}-bundle-{run_id}"
    assert (a["run_id"], a["artifact_id"], a["artifact_zip_digest"]) == (run_id, aid, digest)
    assert a["artifact_size_bytes"] == size and a["created_at"] == created
    assert a["head_sha"] == HEAD_SHA and a["head_branch"] == BRANCH
    assert a["workflow_name"] == workflow
    assert a["archive"]["name"] == lib and a["archive"]["sha256"] == lib_sha
    assert a["archive"]["size"] == lib_size
    assert a["bundle_manifest"]["sha256"] == bm_sha
    assert load(V22P)["m7_bringup"]["driver_pins"][f"{kind}_run_id"] == run_id


@pytest.mark.parametrize("kind", sorted(ARTIFACTS))
def test_v22_downloaded_bundle_matches_pins(kind):
    run_id, aid, size, digest, lib, lib_size, lib_sha, bm_sha, created, workflow = ARTIFACTS[kind]
    a = load(V22)[f"{kind}_driver_artifact"]
    d = _bundle_dir(kind, run_id)
    if not d.is_dir():
        pytest.skip("downloaded v22 bundles not available")
    bundle = load(d / "driver-bundle.json")
    assert h(d / "driver-bundle.json") == bm_sha and h(d / lib) == lib_sha
    assert bundle["archive"]["sha256"] == lib_sha
    assert bundle["archive"]["size"] == a["archive"]["size"] == (d / lib).stat().st_size
    assert a["components"] == bundle["components"]
    # Source hashes are the bundle's build inputs: compare to the pinned commit's blobs only
    # (git show a482bf4:<path>), never the mutable working tree.
    if not _pinned_commit_available():
        pytest.skip("pinned commit a482bf4 not reachable in this checkout")
    for record in bundle["source_files"]:
        blob = _pinned_blob(record["path"])
        assert blob is not None, record["path"]
        assert hashlib.sha256(blob).hexdigest() == record["sha256"], record["path"]
        assert len(blob) == record["size"], record["path"]


def test_v22_pinned_sources_carry_e21a_markers():
    """E-21a: QcomQupI2c qupTouchBringUp/scanBus (post-L16 reset ordering + pre-clear NACK + scan);
    QcomDisplay kSelSetMatrix (sel=55 SetMatrix)."""
    if not _pinned_commit_available():
        pytest.skip("pinned commit a482bf4 not reachable in this checkout")
    for path, needles in SOURCE_MARKERS.items():
        blob = _pinned_blob(path)
        assert blob is not None, path
        text = blob.decode("utf-8", "replace")
        for needle in needles:
            assert needle in text, f"{path}: missing {needle!r}"


def test_make_adt_chip_id_is_opt_in():
    seed = bytes(range(64))
    default = make_adt.make_tree(random_seed=seed)
    explicit_none = make_adt.make_tree(random_seed=seed, chip_id=None)
    assert default == explicit_none
    assert b"chip-id" not in default
    with_chip = make_adt.make_tree(random_seed=seed, chip_id=0x7001)
    assert b"chip-id" in with_chip
    assert _chosen(with_chip)["chip-id"] == struct.pack("<I", 0x7001) == b"\x01\x70\x00\x00"
    # opt-in changes nothing but the added property (same tree minus chip-id must still parse/size-grow only)
    assert len(with_chip) > len(default)


def test_v1_to_v21_unmodified():
    files = [f"ci/native-{k}.r208-ios12-bringup-v{i}.json"
             for i in range(1, 22) for k in ("build-manifest", "source-provenance")]
    files = [f for f in files if (ROOT / f).exists()]
    r = subprocess.run(["git", "diff", "--quiet", "HEAD", "--", *files], cwd=ROOT)
    assert r.returncode == 0
