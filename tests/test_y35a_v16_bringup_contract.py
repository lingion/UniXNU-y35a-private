"""M7 v16: v15 patches (0..65) unchanged + order 66 crash-tap body v3 (replaces v2); all 4 driver artifacts == v15."""
import hashlib
import json
import subprocess
import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts" / "ci"))
import run_native_build  # noqa: E402

V15 = ROOT / "ci/native-build-manifest.r208-ios12-bringup-v15.json"
V16 = ROOT / "ci/native-build-manifest.r208-ios12-bringup-v16.json"
V16P = ROOT / "ci/native-source-provenance.r208-ios12-bringup-v16.json"
BUNDLES = Path("/Users/lingion_k/unixnu-offline-scratch/m7-v15-build")
DRIVER_COMMIT = "abdd613fc19e9ec0d8b1ded9abd3024201f1037c"
INPUT_COMMIT = "16ea844a7674b1e6d8d4a8b37d350a5e0113f569"
OLD_PATCH = "patches/xnu/native-y35a-crash-tap-body-v2.patch"
NEW_PATCH = {
    "order": 66,
    "path": "patches/xnu/native-y35a-crash-tap-body-v3.patch",
    "sha256": "10aeab5085244fd866fe3a0f02374605c4946c944d71d12f7df07845c611df62",
    "target_tree": "xnu-source",
}
# kind -> (run_id, artifact_id, size, zip digest, archive, archive sha256, bundle manifest sha256, head_sha)
ARTIFACTS = {
    "display": (50061056574, 17119926788, 39935,
                "sha256:0205c7dbfb0586046954881025d411254fa7c5cb1408f5a21d33bef209cd7ae5",
                "libQcomDisplay.a", "a247e8bf5fcb8c66b6fb5cb1d9ba29a74fd55f630dd03869c1128bc5e2e06235",
                "a200c82a621f31e2564ca9633ffe30a2655054783137adf7a7dd29984db3c254",
                DRIVER_COMMIT),
    "keystore": (50061077032, 17119418698, 11223,
                 "sha256:1ae0fdb6d80440a63e4d5168302d83bec7a373f33ea98c6b2ecd7e901850ae03",
                 "libQcomKeyStore.a", "ce2207cbc9ade9b507784112bb926d4f8b5bf0dfc86709cafc68b944f8546313",
                 "ce8f81917eaa58132c03e60173be3e50aa45aa4ac3582ed6f7da1e5234583d4a",
                 DRIVER_COMMIT),
    "input": (50095561214, 17136806125, 33515,
              "sha256:2d4392f596555a84c000ae0e0dfd9a689d780cd97d7f6257e32979f099418a6f",
              "libQcomInput.a", "818d4aadc7f911bf829b1c94b40ec17a6e4e8d11492e0ed62a1787823e74bb50",
              "a86e751041c0b4718297791f4abd54660b5dc36301921ddb2b604ce6c9991871",
              INPUT_COMMIT),
}
# display/keystore bundles were not rebuilt for v15/v16: they stay in the v13 download dir.
V13_BUNDLES = Path("/Users/lingion_k/unixnu-offline-scratch/m7-v13-bundles")


def h(p):
    return hashlib.sha256(Path(p).read_bytes()).hexdigest()


def load(p):
    return json.loads(Path(p).read_text())


def _bundle_dir(kind, run_id):
    root = BUNDLES if kind == "input" else V13_BUNDLES
    return root / f"{kind}-{run_id}" / f"r208-{kind}-bundle-{run_id}"


def test_v16_patches_are_v15_with_crash_tap_body_v3():
    m, v14 = load(V16), load(V15)
    assert m["m7_bringup"]["patch_count"] == 67 == len(m["patches"])
    assert [p["order"] for p in m["patches"]] == list(range(67))
    assert m["patches"][:66] == v14["patches"][:66]
    assert m["patches"][66] == NEW_PATCH
    assert v14["patches"][66]["path"] == OLD_PATCH
    assert m["patches"][66]["path"] == "patches/xnu/native-y35a-crash-tap-body-v3.patch"
    assert all(p["path"] != OLD_PATCH for p in m["patches"])
    for p in m["patches"]:
        assert h(ROOT / p["path"]) == p["sha256"], p["path"]


def test_v16_manifest_and_provenance():
    m, pv, v14 = load(V16), load(V16P), load(V15)
    b = m["m7_bringup"]
    assert b["name"] == "r208-ios12-bringup-v16" and b["base"] == "r208-ios12-bringup-v15"
    assert b["adds"] == [NEW_PATCH["path"]]
    assert b["replaces"] == [OLD_PATCH]
    assert b["order66_entry"] == NEW_PATCH
    assert m["source_provenance"] == "ci/native-source-provenance.r208-ios12-bringup-v16.json"
    assert m["source_provenance_sha256"] == h(V16P)
    assert pv["patches"] == m["patches"] and pv["m7_bringup"] == b
    pins = b["driver_pins"]
    assert pins["commit"] == INPUT_COMMIT
    assert pins["input_commit"] == INPUT_COMMIT
    assert pins["display_commit"] == DRIVER_COMMIT
    assert pins["keystore_commit"] == DRIVER_COMMIT
    assert pins["storage_run_id"] == 49955293567
    assert (pins["display_run_id"], pins["keystore_run_id"], pins["input_run_id"]) == (
        50061056574, 50061077032, 50095561214)
    assert pins["storage_commit"] == v14["m7_bringup"]["driver_pins"]["storage_commit"]
    assert pins["tmarks"] == v14["m7_bringup"]["driver_pins"]["tmarks"]
    assert b["driver_personalities"] == v14["m7_bringup"]["driver_personalities"]
    for k in ("driver_artifact", "display_driver_artifact", "keystore_driver_artifact", "input_driver_artifact"):
        assert m[k] == v14[k], k
    assert pins == v14["m7_bringup"]["driver_pins"]
    assert m["driver_artifact"]["run_id"] == 49955293567
    assert m["display_driver_artifact"]["run_id"] == 50061056574
    assert m["keystore_driver_artifact"]["run_id"] == 50061077032
    assert m["input_driver_artifact"]["run_id"] == 50095561214
    assert pv["source_provenance_sha256"] == "0" * 64
    run_native_build.validate_native_provenance(m, ROOT)


@pytest.mark.parametrize("kind", sorted(ARTIFACTS))
def test_v16_driver_bundle_pins(kind):
    run_id, aid, size, digest, lib, lib_sha, bm_sha, head_sha = ARTIFACTS[kind]
    a = load(V16)[f"{kind}_driver_artifact"]
    assert a["name"] == f"r208-{kind}-bundle-{run_id}"
    assert (a["run_id"], a["artifact_id"], a["artifact_zip_digest"]) == (run_id, aid, digest)
    assert a["artifact_size_bytes"] == size
    assert a["head_sha"] == head_sha and a["head_branch"] == "codex/unixnu-ci-package-v2"
    assert a["archive"]["name"] == lib and a["archive"]["sha256"] == lib_sha
    assert a["bundle_manifest"]["sha256"] == bm_sha
    d = _bundle_dir(kind, run_id)
    if not d.is_dir():
        pytest.skip("downloaded v15/v16 bundles not available")
    bundle = load(d / "driver-bundle.json")
    assert h(d / "driver-bundle.json") == bm_sha and h(d / lib) == lib_sha
    assert bundle["archive"]["sha256"] == lib_sha
    assert bundle["archive"]["size"] == a["archive"]["size"] == (d / lib).stat().st_size
    if "components" in a:
        assert a["components"] == bundle["components"]


def test_v1_to_v15_unmodified():
    files = [f"ci/native-{k}.r208-ios12-bringup-v{i}.json"
             for i in range(1, 16) for k in ("build-manifest", "source-provenance")]
    files = [f for f in files if (ROOT / f).exists()]
    r = subprocess.run(["git", "diff", "--quiet", "HEAD", "--", *files], cwd=ROOT)
    assert r.returncode == 0
