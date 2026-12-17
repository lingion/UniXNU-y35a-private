"""M7 v14: v13 patches (0..65) unchanged + order 66 crash-tap body; Input rebuilt at ba0c0af9."""
import hashlib
import json
import subprocess
import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts" / "ci"))
import run_native_build  # noqa: E402

V13 = ROOT / "ci/native-build-manifest.r208-ios12-bringup-v13.json"
V14 = ROOT / "ci/native-build-manifest.r208-ios12-bringup-v14.json"
V14P = ROOT / "ci/native-source-provenance.r208-ios12-bringup-v14.json"
BUNDLES = Path("/Users/lingion_k/unixnu-offline-scratch/m7-v14-bundles")
DRIVER_COMMIT = "abdd613fc19e9ec0d8b1ded9abd3024201f1037c"
INPUT_COMMIT = "ba0c0af9a3fdd92151b5bf359c03ea0d39c8a033"
NEW_PATCH = {
    "order": 66,
    "path": "patches/xnu/native-y35a-crash-tap-body-v1.patch",
    "sha256": "edb0e5063d7e207f22a0a6f69e5d64c2957712635298ea6dcfc882d02bfaf5b1",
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
    "input": (50076034452, 17126887405, 33334,
              "sha256:d7d8e0e01b3216e64d30a3748638822878055a10e7fda027350d36a20103807a",
              "libQcomInput.a", "af087b98079b8897f8e2f0b2f591ef8446e95d39ed63f6455c4ba6fab655d31d",
              "7c156190d0b62b3055225b772a07c2a9e730ebafe4b5ae96392ecb6eeb9cd03f",
              INPUT_COMMIT),
}
# display/keystore bundles were not rebuilt for v14: they stay in the v13 download dir.
V13_BUNDLES = Path("/Users/lingion_k/unixnu-offline-scratch/m7-v13-bundles")


def h(p):
    return hashlib.sha256(Path(p).read_bytes()).hexdigest()


def load(p):
    return json.loads(Path(p).read_text())


def _bundle_dir(kind, run_id):
    root = BUNDLES if kind == "input" else V13_BUNDLES
    return root / f"{kind}-{run_id}" / f"r208-{kind}-bundle-{run_id}"


def test_v14_patches_are_v13_plus_crash_tap_body():
    m, v13 = load(V14), load(V13)
    assert m["m7_bringup"]["patch_count"] == 67 == len(m["patches"])
    assert [p["order"] for p in m["patches"]] == list(range(67))
    assert m["patches"][:66] == v13["patches"]
    assert m["patches"][66] == NEW_PATCH
    for p in m["patches"]:
        assert h(ROOT / p["path"]) == p["sha256"], p["path"]


def test_v14_manifest_and_provenance():
    m, pv, v13 = load(V14), load(V14P), load(V13)
    b = m["m7_bringup"]
    assert b["name"] == "r208-ios12-bringup-v14" and b["base"] == "r208-ios12-bringup-v13"
    assert b["adds"] == [NEW_PATCH["path"]]
    assert b["order66_entry"] == NEW_PATCH
    assert m["source_provenance"] == "ci/native-source-provenance.r208-ios12-bringup-v14.json"
    assert m["source_provenance_sha256"] == h(V14P)
    assert pv["patches"] == m["patches"] and pv["m7_bringup"] == b
    pins = b["driver_pins"]
    assert pins["commit"] == INPUT_COMMIT
    assert pins["input_commit"] == INPUT_COMMIT
    assert pins["display_commit"] == DRIVER_COMMIT
    assert pins["keystore_commit"] == DRIVER_COMMIT
    assert pins["storage_run_id"] == 49955293567
    assert (pins["display_run_id"], pins["keystore_run_id"], pins["input_run_id"]) == (
        50061056574, 50061077032, 50076034452)
    assert pins["storage_commit"] == v13["m7_bringup"]["driver_pins"]["storage_commit"]
    assert pins["tmarks"] == v13["m7_bringup"]["driver_pins"]["tmarks"]
    assert b["driver_personalities"] == v13["m7_bringup"]["driver_personalities"]
    assert m["driver_artifact"] == v13["driver_artifact"]
    assert m["display_driver_artifact"] == v13["display_driver_artifact"]
    assert m["keystore_driver_artifact"] == v13["keystore_driver_artifact"]
    run_native_build.validate_native_provenance(m, ROOT)


@pytest.mark.parametrize("kind", sorted(ARTIFACTS))
def test_v14_driver_bundle_pins(kind):
    run_id, aid, size, digest, lib, lib_sha, bm_sha, head_sha = ARTIFACTS[kind]
    a = load(V14)[f"{kind}_driver_artifact"]
    assert a["name"] == f"r208-{kind}-bundle-{run_id}"
    assert (a["run_id"], a["artifact_id"], a["artifact_zip_digest"]) == (run_id, aid, digest)
    assert a["artifact_size_bytes"] == size
    assert a["head_sha"] == head_sha and a["head_branch"] == "codex/unixnu-ci-package-v2"
    assert a["archive"]["name"] == lib and a["archive"]["sha256"] == lib_sha
    assert a["bundle_manifest"]["sha256"] == bm_sha
    d = _bundle_dir(kind, run_id)
    if not d.is_dir():
        pytest.skip("downloaded v14 bundles not available")
    bundle = load(d / "driver-bundle.json")
    assert h(d / "driver-bundle.json") == bm_sha and h(d / lib) == lib_sha
    assert bundle["archive"]["sha256"] == lib_sha
    assert bundle["archive"]["size"] == a["archive"]["size"] == (d / lib).stat().st_size
    if "components" in a:
        assert a["components"] == bundle["components"]


def test_v1_to_v13_unmodified():
    files = [f"ci/native-{k}.r208-ios12-bringup-v{i}.json"
             for i in range(1, 14) for k in ("build-manifest", "source-provenance")]
    files = [f for f in files if (ROOT / f).exists()]
    r = subprocess.run(["git", "diff", "--quiet", "HEAD", "--", *files], cwd=ROOT)
    assert r.returncode == 0
