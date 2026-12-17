"""M7 v13: v12 patches (0..64) unchanged + order 65 exit-reason trace; Display/KeyStore/Input rebuilt."""
import hashlib
import json
import subprocess
import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts" / "ci"))
import run_native_build  # noqa: E402

V12 = ROOT / "ci/native-build-manifest.r208-ios12-bringup-v12.json"
V13 = ROOT / "ci/native-build-manifest.r208-ios12-bringup-v13.json"
V13P = ROOT / "ci/native-source-provenance.r208-ios12-bringup-v13.json"
BUNDLES = Path("/Users/lingion_k/unixnu-offline-scratch/m7-v13-bundles")
DRIVER_COMMIT = "abdd613fc19e9ec0d8b1ded9abd3024201f1037c"
NEW_PATCH = {
    "order": 65,
    "path": "patches/xnu/native-y35a-exit-reason-trace-v1.patch",
    "sha256": "08e133ac485f962b89b04ddcebc2b3e2dea2365cb309fd0bf18ff3d303056ac3",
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
    "input": (50061086111, 17119359388, 32682,
              "sha256:77afc10664d0da9190034fb5c971e36b29b9204437fe0ba0dd6cc825a1162b8c",
              "libQcomInput.a", "c1f5e3e40829d67a3d8cc13545f289c99e30130afe0f9d29a2cccbf2d4114ebd",
              "a38224c8ce6124b394350832d76be02241d43431d82f5ce2140b74abae6d2593",
              DRIVER_COMMIT),
}


def h(p):
    return hashlib.sha256(Path(p).read_bytes()).hexdigest()


def load(p):
    return json.loads(Path(p).read_text())


def test_v13_patches_are_v12_plus_exit_reason_trace():
    m, v12 = load(V13), load(V12)
    assert m["m7_bringup"]["patch_count"] == 66 == len(m["patches"])
    assert [p["order"] for p in m["patches"]] == list(range(66))
    assert m["patches"][:65] == v12["patches"]
    assert m["patches"][65] == NEW_PATCH
    for p in m["patches"]:
        assert h(ROOT / p["path"]) == p["sha256"], p["path"]


def test_v13_manifest_and_provenance():
    m, pv, v12 = load(V13), load(V13P), load(V12)
    b = m["m7_bringup"]
    assert b["name"] == "r208-ios12-bringup-v13" and b["base"] == "r208-ios12-bringup-v12"
    assert b["adds"] == [NEW_PATCH["path"]]
    assert b["order65_entry"] == NEW_PATCH
    assert m["source_provenance"] == "ci/native-source-provenance.r208-ios12-bringup-v13.json"
    assert m["source_provenance_sha256"] == h(V13P)
    assert pv["patches"] == m["patches"] and pv["m7_bringup"] == b
    pins = b["driver_pins"]
    assert pins["commit"] == DRIVER_COMMIT
    assert pins["display_commit"] == DRIVER_COMMIT
    assert pins["keystore_commit"] == DRIVER_COMMIT
    assert pins["input_commit"] == DRIVER_COMMIT
    assert pins["storage_run_id"] == 49955293567
    assert (pins["display_run_id"], pins["keystore_run_id"], pins["input_run_id"]) == (
        50061056574, 50061077032, 50061086111)
    assert pins["storage_commit"] == v12["m7_bringup"]["driver_pins"]["storage_commit"]
    assert pins["tmarks"] == v12["m7_bringup"]["driver_pins"]["tmarks"]
    assert b["driver_personalities"] == v12["m7_bringup"]["driver_personalities"]
    assert m["driver_artifact"] == v12["driver_artifact"]
    run_native_build.validate_native_provenance(m, ROOT)


@pytest.mark.parametrize("kind", sorted(ARTIFACTS))
def test_v13_driver_bundle_pins(kind):
    run_id, aid, size, digest, lib, lib_sha, bm_sha, head_sha = ARTIFACTS[kind]
    a = load(V13)[f"{kind}_driver_artifact"]
    assert a["name"] == f"r208-{kind}-bundle-{run_id}"
    assert (a["run_id"], a["artifact_id"], a["artifact_zip_digest"]) == (run_id, aid, digest)
    assert a["artifact_size_bytes"] == size
    assert a["head_sha"] == head_sha and a["head_branch"] == "codex/unixnu-ci-package-v2"
    assert a["archive"]["name"] == lib and a["archive"]["sha256"] == lib_sha
    assert a["bundle_manifest"]["sha256"] == bm_sha
    d = BUNDLES / f"{kind}-{run_id}" / f"r208-{kind}-bundle-{run_id}"
    if not d.is_dir():
        pytest.skip("downloaded v13 bundles not available")
    bundle = load(d / "driver-bundle.json")
    assert h(d / "driver-bundle.json") == bm_sha and h(d / lib) == lib_sha
    assert bundle["archive"]["sha256"] == lib_sha
    assert bundle["archive"]["size"] == a["archive"]["size"] == (d / lib).stat().st_size
    if "components" in a:
        assert a["components"] == bundle["components"]


def test_v1_to_v12_unmodified():
    files = [f"ci/native-{k}.r208-ios12-bringup-v{i}.json"
             for i in range(1, 13) for k in ("build-manifest", "source-provenance")]
    files = [f for f in files if (ROOT / f).exists()]
    r = subprocess.run(["git", "diff", "--quiet", "HEAD", "--", *files], cwd=ROOT)
    assert r.returncode == 0
