"""M7 v12: v11 patches (0..64) unchanged; Display/KeyStore/Input driver bundles rebuilt."""
import hashlib
import json
import subprocess
import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts" / "ci"))
import run_native_build  # noqa: E402

V11 = ROOT / "ci/native-build-manifest.r208-ios12-bringup-v11.json"
V12 = ROOT / "ci/native-build-manifest.r208-ios12-bringup-v12.json"
V12P = ROOT / "ci/native-source-provenance.r208-ios12-bringup-v12.json"
BUNDLES = Path("/Users/lingion_k/unixnu-offline-scratch/m7-v12-bundles")
DISPLAY_COMMIT = "ce72fe5dea51d468e1315d52b25f1fb91b89ba91"
KEYSTORE_INPUT_COMMIT = "4191cd6fc4ac797f72fe1f9fb70b89973bd952b8"
# kind -> (run_id, artifact_id, zip digest, archive, archive sha256, bundle manifest sha256, head_sha)
ARTIFACTS = {
    "display": (50036944634, 17107762695,
                "sha256:29153de5054c672f5c21f4839cee9ed23a6cdcba01aef1c6aeb95d5bff3c9cdd",
                "libQcomDisplay.a", "ee3f01c21c8fc5675db9425c57a251e278e13ce5d97243717da559359bca7935",
                "afd3f400d71f604e3cf50939a446333d4feaa282d7139548e92b010587afc781",
                DISPLAY_COMMIT),
    "keystore": (50035944871, 17106572015,
                 "sha256:7421c2755af38cc1ec060b27583385fa31270598e13515ea821b3127c5e36054",
                 "libQcomKeyStore.a", "e8e435f49bd1348652baf86a524630a9049369243172cffbdf4f23c8ab37169c",
                 "77811413d9f7a35b7f44a8adde7a4351f8fdcfe36c7c06c8eaf3118d8dd14598",
                 KEYSTORE_INPUT_COMMIT),
    "input": (50035951753, 17107462738,
              "sha256:dbc8dbcd321ca09b4089156102b8e6c7f9caf4657d1246d3590dd0e6b250b481",
              "libQcomInput.a", "66ffcd1e19e279ed65c3af5ce64cf82366ad7f44de36df088b3542902af434d6",
              "97a6bf0052087a2246971e9968050b3aaa26080e33c7af644f15c7c35ded7abc",
              KEYSTORE_INPUT_COMMIT),
}


def h(p):
    return hashlib.sha256(Path(p).read_bytes()).hexdigest()


def load(p):
    return json.loads(Path(p).read_text())


def test_v12_patches_identical_to_v11():
    m, v11 = load(V12), load(V11)
    assert m["m7_bringup"]["patch_count"] == 65 == len(m["patches"])
    assert [p["order"] for p in m["patches"]] == list(range(65))
    assert m["patches"] == v11["patches"]
    for p in m["patches"]:
        assert h(ROOT / p["path"]) == p["sha256"], p["path"]


def test_v12_manifest_and_provenance():
    m, pv, v11 = load(V12), load(V12P), load(V11)
    b = m["m7_bringup"]
    assert b["name"] == "r208-ios12-bringup-v12" and b["base"] == "r208-ios12-bringup-v11"
    assert b["adds"] == []
    assert m["source_provenance"] == "ci/native-source-provenance.r208-ios12-bringup-v12.json"
    assert m["source_provenance_sha256"] == h(V12P)
    assert pv["patches"] == m["patches"] and pv["m7_bringup"] == b
    pins = b["driver_pins"]
    assert pins["commit"] == DISPLAY_COMMIT
    assert pins["display_commit"] == DISPLAY_COMMIT
    assert pins["keystore_commit"] == KEYSTORE_INPUT_COMMIT
    assert pins["input_commit"] == KEYSTORE_INPUT_COMMIT
    assert pins["storage_run_id"] == 49955293567
    assert (pins["display_run_id"], pins["keystore_run_id"], pins["input_run_id"]) == (
        50036944634, 50035944871, 50035951753)
    assert pins["storage_commit"] == v11["m7_bringup"]["driver_pins"]["storage_commit"]
    assert b["driver_personalities"] == v11["m7_bringup"]["driver_personalities"]
    assert m["driver_artifact"] == v11["driver_artifact"]
    run_native_build.validate_native_provenance(m, ROOT)


@pytest.mark.parametrize("kind", sorted(ARTIFACTS))
def test_v12_driver_bundle_pins(kind):
    run_id, aid, digest, lib, lib_sha, bm_sha, head_sha = ARTIFACTS[kind]
    a = load(V12)[f"{kind}_driver_artifact"]
    assert a["name"] == f"r208-{kind}-bundle-{run_id}"
    assert (a["run_id"], a["artifact_id"], a["artifact_zip_digest"]) == (run_id, aid, digest)
    assert a["head_sha"] == head_sha and a["head_branch"] == "codex/unixnu-ci-package-v2"
    assert a["archive"]["name"] == lib and a["archive"]["sha256"] == lib_sha
    assert a["bundle_manifest"]["sha256"] == bm_sha
    d = BUNDLES / f"{kind}-{run_id}"
    if not d.is_dir():
        pytest.skip("downloaded v12 bundles not available")
    bundle = load(d / "driver-bundle.json")
    assert h(d / "driver-bundle.json") == bm_sha and h(d / lib) == lib_sha
    assert bundle["archive"]["sha256"] == lib_sha
    assert bundle["archive"]["size"] == a["archive"]["size"] == (d / lib).stat().st_size
    if "components" in a:
        assert a["components"] == bundle["components"]


def test_v1_to_v11_unmodified():
    files = [f"ci/native-{k}.r208-ios12-bringup-v{i}.json"
             for i in range(1, 12) for k in ("build-manifest", "source-provenance")]
    files = [f for f in files if (ROOT / f).exists()]
    r = subprocess.run(["git", "diff", "--quiet", "HEAD", "--", *files], cwd=ROOT)
    assert r.returncode == 0
