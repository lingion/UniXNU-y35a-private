"""M7 v18: v17 patches (0..66) unchanged; input + display driver artifacts refreshed to the Wave 35B runs
(50166458716 / 50166458707, head 1d3e713); storage + keystore driver artifacts == v17 == v16.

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
V17 = ROOT / "ci/native-build-manifest.r208-ios12-bringup-v17.json"
V18 = ROOT / "ci/native-build-manifest.r208-ios12-bringup-v18.json"
V18P = ROOT / "ci/native-source-provenance.r208-ios12-bringup-v18.json"
INPUT_BUNDLES = Path("/tmp/w35b-ci/input")
DISPLAY_BUNDLES = Path("/tmp/w35b-ci/display")
HEAD_SHA = "1d3e71334905e4525dd71d52923da763d4681b66"
V16_DRIVER_COMMIT = "abdd613fc19e9ec0d8b1ded9abd3024201f1037c"
BRANCH = "codex/unixnu-ci-package-v2"
# kind -> (run_id, artifact_id, size, zip digest, archive, archive size, archive sha256,
#          bundle manifest sha256, created_at, workflow)
ARTIFACTS = {
    "input": (50166458716, 17167937454, 34952,
              "sha256:c0582f438a52cf52d27038692cb3eff683c2323c84bfac61f8f3047853bd6b18",
              "libQcomInput.a", 92960,
              "f6725d1cff0622c7fb5c759ea5f551772d04215a4f3b51edd41b003f1db4ce4f",
              "79a4155ac585cd2110402f80db06fbb5d34b786ab12bc4482caedee1749b50af",
              "2026-12-17T21:55:09Z", "R208 input validation"),
    "display": (50166458707, 17166703639, 41737,
                "sha256:13f94112acdbbe1a24fcc79896e1f380f698ca1bc44165df4118813eb12cb59f",
                "libQcomDisplay.a", 111912,
                "539780cc64d10cd9219bb7d5999a7660c0df7e583aa97d1f43cd07818be96c0a",
                "fc457c7a77102bd7cbec64ec237c5b9164f53a0112397e59b7336c19fe805707",
                "2026-12-17T21:54:41Z", "R208 display validation"),
}
# Strings that must exist in the pinned-commit driver sources (E-17a telemetry/probes).
SOURCE_MARKERS = {
    "drivers/QcomDisplay/NativeDisplay.cpp": ["BlitStat"],
    "drivers/QcomDisplay/DisplayCore.h": ["BlitStat"],
    "drivers/QcomIOSurface/NativeIOSurfaceRoot.cpp": ["markKernelOwned", "isKernelOwned", "pid=%d"],
    "drivers/QcomQupI2c/NativeQupI2c.cpp": ["y35a_spmi_probe", "spmi owner", "probeOwner"],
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


def test_v18_patches_are_v17_unchanged():
    m, v17 = load(V18), load(V17)
    assert m["m7_bringup"]["patch_count"] == 67 == len(m["patches"])
    assert [p["order"] for p in m["patches"]] == list(range(67))
    assert m["patches"] == v17["patches"]
    for p in m["patches"]:
        assert h(ROOT / p["path"]) == p["sha256"], p["path"]


def test_v18_manifest_and_provenance():
    m, pv, v17, v16 = load(V18), load(V18P), load(V17), load(V16)
    b = m["m7_bringup"]
    assert b["name"] == "r208-ios12-bringup-v18" and b["base"] == "r208-ios12-bringup-v17"
    assert "v18" in m["kind"]
    assert m["source_provenance"] == "ci/native-source-provenance.r208-ios12-bringup-v18.json"
    assert m["source_provenance_sha256"] == h(V18P)
    assert pv["patches"] == m["patches"] and pv["m7_bringup"] == b
    assert pv["source_provenance_sha256"] == "0" * 64
    for k in ("adds", "replaces", "order51_entry", "order52_entry", "order53_entry", "order54_entry",
              "driver_personalities", "tmarks", "tmark_roles", "crypto_emul"):
        if k in v17["m7_bringup"]:
            assert b[k] == v17["m7_bringup"][k], k
    pins, old = b["driver_pins"], v17["m7_bringup"]["driver_pins"]
    assert pins["commit"] == pins["input_commit"] == pins["display_commit"] == HEAD_SHA
    assert pins["keystore_commit"] == old["keystore_commit"] == V16_DRIVER_COMMIT
    assert pins["storage_commit"] == old["storage_commit"]
    assert pins["storage_run_id"] == old["storage_run_id"] == 49955293567
    assert pins["keystore_run_id"] == old["keystore_run_id"] == 50061077032
    assert (pins["input_run_id"], pins["display_run_id"]) == (50166458716, 50166458707)
    assert pins["tmarks"] == old["tmarks"]
    # storage + keystore artifacts are byte-identical to v17 (and v16)
    assert m["driver_artifact"] == v17["driver_artifact"] == v16["driver_artifact"]
    assert m["keystore_driver_artifact"] == v17["keystore_driver_artifact"] == v16["keystore_driver_artifact"]
    assert m["driver_artifact"]["run_id"] == 49955293567
    assert m["driver_artifact"]["artifact_id"] == 17070364185
    assert m["driver_artifact"]["ci_provenance"]["artifact_name"] == "r208-native-storage-drivers-49955293567"
    assert m["keystore_driver_artifact"]["run_id"] == 50061077032
    assert m["keystore_driver_artifact"]["artifact_id"] == 17119418698
    assert m["keystore_driver_artifact"]["name"] == "r208-keystore-bundle-50061077032"
    # input + display artifacts really moved
    assert m["input_driver_artifact"] != v17["input_driver_artifact"]
    assert m["display_driver_artifact"] != v17["display_driver_artifact"]
    run_native_build.validate_native_provenance(m, ROOT)


@pytest.mark.parametrize("kind", sorted(ARTIFACTS))
def test_v18_driver_artifact_pins(kind):
    run_id, aid, size, digest, lib, lib_size, lib_sha, bm_sha, created, workflow = ARTIFACTS[kind]
    a = load(V18)[f"{kind}_driver_artifact"]
    assert a["name"] == a["artifact_name"] == f"r208-{kind}-bundle-{run_id}"
    assert (a["run_id"], a["artifact_id"], a["artifact_zip_digest"]) == (run_id, aid, digest)
    assert a["artifact_size_bytes"] == size and a["created_at"] == created
    assert a["head_sha"] == HEAD_SHA and a["head_branch"] == BRANCH
    assert a["workflow_name"] == workflow
    assert a["archive"]["name"] == lib and a["archive"]["sha256"] == lib_sha
    assert a["archive"]["size"] == lib_size
    assert a["bundle_manifest"]["sha256"] == bm_sha
    assert load(V18P)["m7_bringup"]["driver_pins"][f"{kind}_run_id"] == run_id


@pytest.mark.parametrize("kind", sorted(ARTIFACTS))
def test_v18_downloaded_bundle_matches_pins(kind):
    run_id, aid, size, digest, lib, lib_size, lib_sha, bm_sha, created, workflow = ARTIFACTS[kind]
    a = load(V18)[f"{kind}_driver_artifact"]
    d = _bundle_dir(kind, run_id)
    if not d.is_dir():
        pytest.skip("downloaded v18 bundles not available")
    bundle = load(d / "driver-bundle.json")
    assert h(d / "driver-bundle.json") == bm_sha and h(d / lib) == lib_sha
    assert bundle["archive"]["sha256"] == lib_sha
    assert bundle["archive"]["size"] == a["archive"]["size"] == (d / lib).stat().st_size
    assert a["components"] == bundle["components"]
    # Source hashes are the bundle's build inputs: compare to the pinned commit's blobs only, so a
    # driver edit after 1d3e713 can never invalidate this contract.
    if not _pinned_commit_available():
        pytest.skip("pinned commit 1d3e713 not reachable in this checkout")
    for record in bundle["source_files"]:
        blob = _pinned_blob(record["path"])
        assert blob is not None, record["path"]
        assert hashlib.sha256(blob).hexdigest() == record["sha256"], record["path"]
        assert len(blob) == record["size"], record["path"]


def test_v18_pinned_sources_carry_e17a_markers():
    """BlitStat telemetry, kernel-owned IOSurface (sel=0x21 path + pid log), SPMI owner probe."""
    if not _pinned_commit_available():
        pytest.skip("pinned commit 1d3e713 not reachable in this checkout")
    for path, needles in SOURCE_MARKERS.items():
        blob = _pinned_blob(path)
        assert blob is not None, path
        text = blob.decode("utf-8", "replace")
        for needle in needles:
            assert needle in text, f"{path}: missing {needle!r}"
    io = _pinned_blob("drivers/QcomIOSurface/NativeIOSurfaceRoot.cpp").decode("utf-8", "replace")
    assert "sel=0x%x" in io  # selector is logged in hex, so sel=0x21 appears at runtime


def test_v1_to_v17_unmodified():
    files = [f"ci/native-{k}.r208-ios12-bringup-v{i}.json"
             for i in range(1, 18) for k in ("build-manifest", "source-provenance")]
    files = [f for f in files if (ROOT / f).exists()]
    r = subprocess.run(["git", "diff", "--quiet", "HEAD", "--", *files], cwd=ROOT)
    assert r.returncode == 0
