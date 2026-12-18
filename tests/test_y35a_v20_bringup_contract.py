"""M7 v20: v19 patches (0..66) unchanged; input + display driver artifacts refreshed to the Wave 37 runs
(50192734320 / 50192759148, head a75fa8b); storage + keystore driver artifacts == v19 == v18 == v17 == v16.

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
V19 = ROOT / "ci/native-build-manifest.r208-ios12-bringup-v19.json"
V20 = ROOT / "ci/native-build-manifest.r208-ios12-bringup-v20.json"
V20P = ROOT / "ci/native-source-provenance.r208-ios12-bringup-v20.json"
INPUT_BUNDLES = Path("/tmp/w37c-ci/input")
DISPLAY_BUNDLES = Path("/tmp/w37c-ci/display")
HEAD_SHA = "a75fa8b1603580d107e6a39c50bcb775dc45294e"
V16_DRIVER_COMMIT = "abdd613fc19e9ec0d8b1ded9abd3024201f1037c"
BRANCH = "codex/unixnu-ci-package-v2"
# kind -> (run_id, artifact_id, size, zip digest, archive, archive size, archive sha256,
#          bundle manifest sha256, created_at, workflow)
ARTIFACTS = {
    "input": (50192734320, 17180418791, 41589,
              "sha256:bd118371f826460d7aff35730a9be2d079a1114a4c0ea5920bd4cf8277666852",
              "libQcomInput.a", 104496,
              "0abdcf1ea702c93ca7a85dcb27b90eba3fef229302b95cb4dfe9ebf1d9b6bace",
              "c7c7a2e27ba4334d397ca631913e19fd613a31ccfe91b5ec41a55e9ec39e29b7",
              "2026-12-18T00:32:22Z", "R208 input validation"),
    "display": (50192759148, 17181195864, 45534,
                "sha256:b2c9ba57956ea0d3f3ca9a2ced9e24117a250df8c941fcc806b1b0b9817766b6",
                "libQcomDisplay.a", 119856,
                "e130f95bd304a0a9f937ece82953f9f538f2cc6c32947fa4bcb473568da6836a",
                "2d040b63a7d98ad2022481655b85bb1aac8e372d25ca0a93487e093852954e13",
                "2026-12-18T00:32:01Z", "R208 display validation"),
}
# Strings that must exist in the pinned-commit driver sources (E-19a SMEM ladder / rpmDump / BlitBox diagnostics).
SOURCE_MARKERS = {
    "drivers/QcomQupI2c/RpmSmdCore.h": ["kHostAny"],
    "drivers/QcomQupI2c/NativeQupI2c.cpp": ["rpmDump"],
    "drivers/QcomDisplay/DisplayCore.h": ["scanBox"],
    "drivers/QcomDisplay/NativeDisplay.cpp": ["BlitBox"],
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


def test_v20_patches_are_v19_unchanged():
    m, v19 = load(V20), load(V19)
    assert m["m7_bringup"]["patch_count"] == 67 == len(m["patches"])
    assert [p["order"] for p in m["patches"]] == list(range(67))
    assert m["patches"] == v19["patches"]
    for p in m["patches"]:
        assert h(ROOT / p["path"]) == p["sha256"], p["path"]


def test_v20_manifest_and_provenance():
    m, pv, v19, v16 = load(V20), load(V20P), load(V19), load(V16)
    b = m["m7_bringup"]
    assert b["name"] == "r208-ios12-bringup-v20" and b["base"] == "r208-ios12-bringup-v19"
    assert "v20" in m["kind"]
    assert m["source_provenance"] == "ci/native-source-provenance.r208-ios12-bringup-v20.json"
    assert m["source_provenance_sha256"] == h(V20P)
    assert pv["patches"] == m["patches"] and pv["m7_bringup"] == b
    assert pv["source_provenance_sha256"] == "0" * 64
    for k in ("adds", "replaces", "order51_entry", "order52_entry", "order53_entry", "order54_entry",
              "driver_personalities", "tmarks", "tmark_roles", "crypto_emul"):
        if k in v19["m7_bringup"]:
            assert b[k] == v19["m7_bringup"][k], k
    pins, old = b["driver_pins"], v19["m7_bringup"]["driver_pins"]
    assert pins["commit"] == pins["input_commit"] == pins["display_commit"] == HEAD_SHA
    assert pins["keystore_commit"] == old["keystore_commit"] == V16_DRIVER_COMMIT
    assert pins["storage_commit"] == old["storage_commit"]
    assert pins["storage_run_id"] == old["storage_run_id"] == 49955293567
    assert pins["keystore_run_id"] == old["keystore_run_id"] == 50061077032
    assert (pins["input_run_id"], pins["display_run_id"]) == (50192734320, 50192759148)
    assert pins["tmarks"] == old["tmarks"]
    # storage + keystore artifacts are byte-identical to v19 (and v16)
    assert m["driver_artifact"] == v19["driver_artifact"] == v16["driver_artifact"]
    assert m["keystore_driver_artifact"] == v19["keystore_driver_artifact"] == v16["keystore_driver_artifact"]
    assert m["driver_artifact"]["run_id"] == 49955293567
    assert m["driver_artifact"]["artifact_id"] == 17070364185
    assert m["driver_artifact"]["ci_provenance"]["artifact_name"] == "r208-native-storage-drivers-49955293567"
    assert m["keystore_driver_artifact"]["run_id"] == 50061077032
    assert m["keystore_driver_artifact"]["artifact_id"] == 17119418698
    assert m["keystore_driver_artifact"]["name"] == "r208-keystore-bundle-50061077032"
    # input + display artifacts really moved
    assert m["input_driver_artifact"] != v19["input_driver_artifact"]
    assert m["display_driver_artifact"] != v19["display_driver_artifact"]
    run_native_build.validate_native_provenance(m, ROOT)


@pytest.mark.parametrize("kind", sorted(ARTIFACTS))
def test_v20_driver_artifact_pins(kind):
    run_id, aid, size, digest, lib, lib_size, lib_sha, bm_sha, created, workflow = ARTIFACTS[kind]
    a = load(V20)[f"{kind}_driver_artifact"]
    assert a["name"] == a["artifact_name"] == f"r208-{kind}-bundle-{run_id}"
    assert (a["run_id"], a["artifact_id"], a["artifact_zip_digest"]) == (run_id, aid, digest)
    assert a["artifact_size_bytes"] == size and a["created_at"] == created
    assert a["head_sha"] == HEAD_SHA and a["head_branch"] == BRANCH
    assert a["workflow_name"] == workflow
    assert a["archive"]["name"] == lib and a["archive"]["sha256"] == lib_sha
    assert a["archive"]["size"] == lib_size
    assert a["bundle_manifest"]["sha256"] == bm_sha
    assert load(V20P)["m7_bringup"]["driver_pins"][f"{kind}_run_id"] == run_id


@pytest.mark.parametrize("kind", sorted(ARTIFACTS))
def test_v20_downloaded_bundle_matches_pins(kind):
    run_id, aid, size, digest, lib, lib_size, lib_sha, bm_sha, created, workflow = ARTIFACTS[kind]
    a = load(V20)[f"{kind}_driver_artifact"]
    d = _bundle_dir(kind, run_id)
    if not d.is_dir():
        pytest.skip("downloaded v20 bundles not available")
    bundle = load(d / "driver-bundle.json")
    assert h(d / "driver-bundle.json") == bm_sha and h(d / lib) == lib_sha
    assert bundle["archive"]["sha256"] == lib_sha
    assert bundle["archive"]["size"] == a["archive"]["size"] == (d / lib).stat().st_size
    assert a["components"] == bundle["components"]
    # Source hashes are the bundle's build inputs: compare to the pinned commit's blobs only, so a
    # driver edit after a75fa8b can never invalidate this contract.
    if not _pinned_commit_available():
        pytest.skip("pinned commit a75fa8b not reachable in this checkout")
    for record in bundle["source_files"]:
        blob = _pinned_blob(record["path"])
        assert blob is not None, record["path"]
        assert hashlib.sha256(blob).hexdigest() == record["sha256"], record["path"]
        assert len(blob) == record["size"], record["path"]


def test_v20_pinned_sources_carry_e19a_markers():
    """E-19a: RPM-SMD host-any (kHostAny), QupI2c rpmDump, Display scanBox/BlitBox diagnostics."""
    if not _pinned_commit_available():
        pytest.skip("pinned commit a75fa8b not reachable in this checkout")
    for path, needles in SOURCE_MARKERS.items():
        blob = _pinned_blob(path)
        assert blob is not None, path
        text = blob.decode("utf-8", "replace")
        for needle in needles:
            assert needle in text, f"{path}: missing {needle!r}"


def test_v1_to_v19_unmodified():
    files = [f"ci/native-{k}.r208-ios12-bringup-v{i}.json"
             for i in range(1, 20) for k in ("build-manifest", "source-provenance")]
    files = [f for f in files if (ROOT / f).exists()]
    r = subprocess.run(["git", "diff", "--quiet", "HEAD", "--", *files], cwd=ROOT)
    assert r.returncode == 0
