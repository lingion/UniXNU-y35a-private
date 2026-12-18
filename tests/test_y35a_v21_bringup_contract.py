"""M7 v21: v20 patches (0..66) unchanged; input + display driver artifacts refreshed to the Wave 38 runs
(50198658566 / 50198666280, head 7b5cf93 = E-20a: QcomQupI2c SMEM Region 1 aux-mem1 0x60000 RPM Message RAM
support; QcomDisplay 60Hz TimingElements/ColorElements/DisplayAttributes + sel=72 VSync ABI);
storage + keystore driver artifacts == v20 == v19 == ... == v16.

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
V20 = ROOT / "ci/native-build-manifest.r208-ios12-bringup-v20.json"
V21 = ROOT / "ci/native-build-manifest.r208-ios12-bringup-v21.json"
V21P = ROOT / "ci/native-source-provenance.r208-ios12-bringup-v21.json"
INPUT_BUNDLES = Path("/tmp/w38b-ci/input")
DISPLAY_BUNDLES = Path("/tmp/w38b-ci/display")
HEAD_SHA = "7b5cf936c69ffa5a9fb985bc5256996be9e7c913"
V16_DRIVER_COMMIT = "abdd613fc19e9ec0d8b1ded9abd3024201f1037c"
BRANCH = "codex/unixnu-ci-package-v2"
# kind -> (run_id, artifact_id, size, zip digest, archive, archive size, archive sha256,
#          bundle manifest sha256, created_at, workflow)
ARTIFACTS = {
    "input": (50198658566, 17183107751, 42319,
              "sha256:3bc11e49232c105f8d277b719875aca1aab05605a4d2238bb07c797c3f6256ae",
              "libQcomInput.a", 105864,
              "b47d374383c6d6df628a9200168af2d782715435387538d0b65f914f36e1d092",
              "9956b9044e85a6b68fa964384eed29fadbbff7a4be97898c2ce7fd5d7ac8ca25",
              "2026-12-18T01:12:07Z", "R208 input validation"),
    "display": (50198666280, 17182719897, 46734,
                "sha256:a600313b7601b4a4767fc27db87c82ab0d151005b6201c7f15351a5f6b0a61cf",
                "libQcomDisplay.a", 123168,
                "f152290fd3b26c22980ff80136ee4db4a01adb1d088e8519583921ec193e7829",
                "62be9c245d4d2753bba5f3e9e40c8e1f49986128cdf8281809b09fe387dee690",
                "2026-12-18T01:11:16Z", "R208 display validation"),
}
# Strings that must exist in the pinned-commit driver sources
# (E-20a SMEM aux-mem1 RPM Message RAM + Display 60Hz timing/colour elements + VSync ABI).
SOURCE_MARKERS = {
    "drivers/QcomQupI2c/RpmSmdCore.h": ["AUX_MEM1_BASE", "0x60000"],
    "drivers/QcomQupI2c/NativeQupI2c.cpp": ["AUX_MEM1_BASE", "0x60000"],
    "drivers/QcomDisplay/DisplayCore.h": ["TimingElements", "ColorElements"],
    "drivers/QcomDisplay/NativeDisplay.cpp": ["publishDisplayModes", "TimingElements",
                                              "ColorElements", "DisplayAttributes"],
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


def test_v21_patches_are_v20_unchanged():
    m, v20 = load(V21), load(V20)
    assert m["m7_bringup"]["patch_count"] == 67 == len(m["patches"])
    assert [p["order"] for p in m["patches"]] == list(range(67))
    assert m["patches"] == v20["patches"]
    for p in m["patches"]:
        assert h(ROOT / p["path"]) == p["sha256"], p["path"]


def test_v21_manifest_and_provenance():
    m, pv, v20, v16 = load(V21), load(V21P), load(V20), load(V16)
    b = m["m7_bringup"]
    assert b["name"] == "r208-ios12-bringup-v21" and b["base"] == "r208-ios12-bringup-v20"
    assert "v21" in m["kind"]
    assert m["source_provenance"] == "ci/native-source-provenance.r208-ios12-bringup-v21.json"
    assert m["source_provenance_sha256"] == h(V21P)
    assert pv["patches"] == m["patches"] and pv["m7_bringup"] == b
    assert pv["source_provenance_sha256"] == "0" * 64
    for k in ("adds", "replaces", "order51_entry", "order52_entry", "order53_entry", "order54_entry",
              "driver_personalities", "tmarks", "tmark_roles", "crypto_emul"):
        if k in v20["m7_bringup"]:
            assert b[k] == v20["m7_bringup"][k], k
    pins, old = b["driver_pins"], v20["m7_bringup"]["driver_pins"]
    assert pins["commit"] == pins["input_commit"] == pins["display_commit"] == HEAD_SHA
    assert pins["keystore_commit"] == old["keystore_commit"] == V16_DRIVER_COMMIT
    assert pins["storage_commit"] == old["storage_commit"]
    assert pins["storage_run_id"] == old["storage_run_id"] == 49955293567
    assert pins["keystore_run_id"] == old["keystore_run_id"] == 50061077032
    assert (pins["input_run_id"], pins["display_run_id"]) == (50198658566, 50198666280)
    assert pins["tmarks"] == old["tmarks"]
    # storage + keystore artifacts are byte-identical to v20 (and v16)
    assert m["driver_artifact"] == v20["driver_artifact"] == v16["driver_artifact"]
    assert m["keystore_driver_artifact"] == v20["keystore_driver_artifact"] == v16["keystore_driver_artifact"]
    assert m["driver_artifact"]["run_id"] == 49955293567
    assert m["driver_artifact"]["artifact_id"] == 17070364185
    assert m["driver_artifact"]["ci_provenance"]["artifact_name"] == "r208-native-storage-drivers-49955293567"
    assert m["keystore_driver_artifact"]["run_id"] == 50061077032
    assert m["keystore_driver_artifact"]["artifact_id"] == 17119418698
    assert m["keystore_driver_artifact"]["name"] == "r208-keystore-bundle-50061077032"
    # input + display artifacts really moved
    assert m["input_driver_artifact"] != v20["input_driver_artifact"]
    assert m["display_driver_artifact"] != v20["display_driver_artifact"]
    run_native_build.validate_native_provenance(m, ROOT)


@pytest.mark.parametrize("kind", sorted(ARTIFACTS))
def test_v21_driver_artifact_pins(kind):
    run_id, aid, size, digest, lib, lib_size, lib_sha, bm_sha, created, workflow = ARTIFACTS[kind]
    a = load(V21)[f"{kind}_driver_artifact"]
    assert a["name"] == a["artifact_name"] == f"r208-{kind}-bundle-{run_id}"
    assert (a["run_id"], a["artifact_id"], a["artifact_zip_digest"]) == (run_id, aid, digest)
    assert a["artifact_size_bytes"] == size and a["created_at"] == created
    assert a["head_sha"] == HEAD_SHA and a["head_branch"] == BRANCH
    assert a["workflow_name"] == workflow
    assert a["archive"]["name"] == lib and a["archive"]["sha256"] == lib_sha
    assert a["archive"]["size"] == lib_size
    assert a["bundle_manifest"]["sha256"] == bm_sha
    assert load(V21P)["m7_bringup"]["driver_pins"][f"{kind}_run_id"] == run_id


@pytest.mark.parametrize("kind", sorted(ARTIFACTS))
def test_v21_downloaded_bundle_matches_pins(kind):
    run_id, aid, size, digest, lib, lib_size, lib_sha, bm_sha, created, workflow = ARTIFACTS[kind]
    a = load(V21)[f"{kind}_driver_artifact"]
    d = _bundle_dir(kind, run_id)
    if not d.is_dir():
        pytest.skip("downloaded v21 bundles not available")
    bundle = load(d / "driver-bundle.json")
    assert h(d / "driver-bundle.json") == bm_sha and h(d / lib) == lib_sha
    assert bundle["archive"]["sha256"] == lib_sha
    assert bundle["archive"]["size"] == a["archive"]["size"] == (d / lib).stat().st_size
    assert a["components"] == bundle["components"]
    # Source hashes are the bundle's build inputs: compare to the pinned commit's blobs only, so a
    # driver edit after 7b5cf93 can never invalidate this contract.
    if not _pinned_commit_available():
        pytest.skip("pinned commit 7b5cf93 not reachable in this checkout")
    for record in bundle["source_files"]:
        blob = _pinned_blob(record["path"])
        assert blob is not None, record["path"]
        assert hashlib.sha256(blob).hexdigest() == record["sha256"], record["path"]
        assert len(blob) == record["size"], record["path"]


def test_v21_pinned_sources_carry_e20a_markers():
    """E-20a: SMEM aux-mem1 (AUX_MEM1_BASE 0x60000) RPM Message RAM; Display 60Hz
    TimingElements/ColorElements/DisplayAttributes published by publishDisplayModes."""
    if not _pinned_commit_available():
        pytest.skip("pinned commit 7b5cf93 not reachable in this checkout")
    for path, needles in SOURCE_MARKERS.items():
        blob = _pinned_blob(path)
        assert blob is not None, path
        text = blob.decode("utf-8", "replace")
        for needle in needles:
            assert needle in text, f"{path}: missing {needle!r}"


def test_v1_to_v20_unmodified():
    files = [f"ci/native-{k}.r208-ios12-bringup-v{i}.json"
             for i in range(1, 21) for k in ("build-manifest", "source-provenance")]
    files = [f for f in files if (ROOT / f).exists()]
    r = subprocess.run(["git", "diff", "--quiet", "HEAD", "--", *files], cwd=ROOT)
    assert r.returncode == 0
