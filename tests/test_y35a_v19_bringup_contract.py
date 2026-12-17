"""M7 v19: v18 patches (0..66) unchanged; input + display driver artifacts refreshed to the Wave 36 runs
(50183047572 / 50183055593, head 06df5fa); storage + keystore driver artifacts == v18 == v17 == v16.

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
V19 = ROOT / "ci/native-build-manifest.r208-ios12-bringup-v19.json"
V19P = ROOT / "ci/native-source-provenance.r208-ios12-bringup-v19.json"
INPUT_BUNDLES = Path("/tmp/w36c-ci/input")
DISPLAY_BUNDLES = Path("/tmp/w36c-ci/display")
HEAD_SHA = "06df5fab1d6e9fee7d7fafafafff5643998253a5"
V16_DRIVER_COMMIT = "abdd613fc19e9ec0d8b1ded9abd3024201f1037c"
BRANCH = "codex/unixnu-ci-package-v2"
# kind -> (run_id, artifact_id, size, zip digest, archive, archive size, archive sha256,
#          bundle manifest sha256, created_at, workflow)
ARTIFACTS = {
    "input": (50183047572, 17176795844, 39630,
              "sha256:a2c34cb723377e4fba49a1d2f80c2a5215dc423a40bbe6fef606f0724c3c35ef",
              "libQcomInput.a", 101192,
              "d7c8269fc468179aeb18ea5a9e35fda5c2ff8405568f99f8b2d579bd03e667e2",
              "9d97c8017b14dae862e54fcde0aae7d98c36c68eb80f9eb9af3faf05362dce71",
              "2026-12-17T23:28:50Z", "R208 input validation"),
    "display": (50183055593, 17177040285, 44925,
                "sha256:d7b222a29368b98c93ac7d72fe3880ecf3ab669e0818e2d664d632ecf81a2508",
                "libQcomDisplay.a", 118976,
                "b77d8bc4aba97d4e16623feb39be5ce60bf8658d670e1a25d64a46b10c21cd5b",
                "27fd0f5d8a8e6c2064b3974699f502d6a235f9c12db60143fe89214b2472ee14",
                "2026-12-17T23:29:01Z", "R208 display validation"),
}
# Strings that must exist in the pinned-commit driver sources (E-18a RPM ldoa16 / FBTEST / IOSurface diagnostics).
SOURCE_MARKERS = {
    "drivers/QcomQupI2c/RpmSmdCore.h": ["Y35A_RPM_SMD_CORE_H", "RPM-over-SMD"],
    "drivers/QcomQupI2c/NativeQupI2c.cpp": ["RpmSmdCore.h", "y35a_l16_rpm"],
    "drivers/QcomDisplay/NativeDisplay.cpp": ["FBTEST", "BlitFull"],
    "drivers/QcomIOSurface/NativeIOSurfaceRoot.cpp": [
        "Y35A-IOSURF: create", "Y35A-IOSURF: lock", "Y35A-IOSURF: resolve"],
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


def test_v19_patches_are_v18_unchanged():
    m, v17 = load(V19), load(V18)
    assert m["m7_bringup"]["patch_count"] == 67 == len(m["patches"])
    assert [p["order"] for p in m["patches"]] == list(range(67))
    assert m["patches"] == v17["patches"]
    for p in m["patches"]:
        assert h(ROOT / p["path"]) == p["sha256"], p["path"]


def test_v19_manifest_and_provenance():
    m, pv, v17, v16 = load(V19), load(V19P), load(V18), load(V16)
    b = m["m7_bringup"]
    assert b["name"] == "r208-ios12-bringup-v19" and b["base"] == "r208-ios12-bringup-v18"
    assert "v19" in m["kind"]
    assert m["source_provenance"] == "ci/native-source-provenance.r208-ios12-bringup-v19.json"
    assert m["source_provenance_sha256"] == h(V19P)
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
    assert (pins["input_run_id"], pins["display_run_id"]) == (50183047572, 50183055593)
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
def test_v19_driver_artifact_pins(kind):
    run_id, aid, size, digest, lib, lib_size, lib_sha, bm_sha, created, workflow = ARTIFACTS[kind]
    a = load(V19)[f"{kind}_driver_artifact"]
    assert a["name"] == a["artifact_name"] == f"r208-{kind}-bundle-{run_id}"
    assert (a["run_id"], a["artifact_id"], a["artifact_zip_digest"]) == (run_id, aid, digest)
    assert a["artifact_size_bytes"] == size and a["created_at"] == created
    assert a["head_sha"] == HEAD_SHA and a["head_branch"] == BRANCH
    assert a["workflow_name"] == workflow
    assert a["archive"]["name"] == lib and a["archive"]["sha256"] == lib_sha
    assert a["archive"]["size"] == lib_size
    assert a["bundle_manifest"]["sha256"] == bm_sha
    assert load(V19P)["m7_bringup"]["driver_pins"][f"{kind}_run_id"] == run_id


@pytest.mark.parametrize("kind", sorted(ARTIFACTS))
def test_v19_downloaded_bundle_matches_pins(kind):
    run_id, aid, size, digest, lib, lib_size, lib_sha, bm_sha, created, workflow = ARTIFACTS[kind]
    a = load(V19)[f"{kind}_driver_artifact"]
    d = _bundle_dir(kind, run_id)
    if not d.is_dir():
        pytest.skip("downloaded v19 bundles not available")
    bundle = load(d / "driver-bundle.json")
    assert h(d / "driver-bundle.json") == bm_sha and h(d / lib) == lib_sha
    assert bundle["archive"]["sha256"] == lib_sha
    assert bundle["archive"]["size"] == a["archive"]["size"] == (d / lib).stat().st_size
    assert a["components"] == bundle["components"]
    # Source hashes are the bundle's build inputs: compare to the pinned commit's blobs only, so a
    # driver edit after 06df5fa can never invalidate this contract.
    if not _pinned_commit_available():
        pytest.skip("pinned commit 06df5fa not reachable in this checkout")
    for record in bundle["source_files"]:
        blob = _pinned_blob(record["path"])
        assert blob is not None, record["path"]
        assert hashlib.sha256(blob).hexdigest() == record["sha256"], record["path"]
        assert len(blob) == record["size"], record["path"]


def test_v19_pinned_sources_carry_e18a_markers():
    """RPM-SMD ldoa16 probe (y35a_l16_rpm), FBTEST/BlitFull display telemetry, IOSurface create/lock/resolve logs."""
    if not _pinned_commit_available():
        pytest.skip("pinned commit 06df5fa not reachable in this checkout")
    for path, needles in SOURCE_MARKERS.items():
        blob = _pinned_blob(path)
        assert blob is not None, path
        text = blob.decode("utf-8", "replace")
        for needle in needles:
            assert needle in text, f"{path}: missing {needle!r}"


def test_v1_to_v18_unmodified():
    files = [f"ci/native-{k}.r208-ios12-bringup-v{i}.json"
             for i in range(1, 19) for k in ("build-manifest", "source-provenance")]
    files = [f for f in files if (ROOT / f).exists()]
    r = subprocess.run(["git", "diff", "--quiet", "HEAD", "--", *files], cwd=ROOT)
    assert r.returncode == 0
