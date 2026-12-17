"""M7 v17: v16 patches (0..66) unchanged; input + display driver artifacts refreshed (runs 50139985062 / 50139984544);
storage + keystore driver artifacts == v16."""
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
V16P = ROOT / "ci/native-source-provenance.r208-ios12-bringup-v16.json"
V17 = ROOT / "ci/native-build-manifest.r208-ios12-bringup-v17.json"
V17P = ROOT / "ci/native-source-provenance.r208-ios12-bringup-v17.json"
INPUT_BUNDLES = Path("/tmp/w34b-ci/input")
DISPLAY_BUNDLES = Path("/tmp/w34b-ci/display")
HEAD_SHA = "d4f589cc296882dffcc7986fca929d0de43156f3"
V16_DRIVER_COMMIT = "abdd613fc19e9ec0d8b1ded9abd3024201f1037c"
# kind -> (run_id, artifact_id, size, zip digest, archive, archive size, archive sha256,
#          bundle manifest sha256, created_at)
ARTIFACTS = {
    "input": (50139985062, 17154534712, 34661,
              "sha256:bda9efef51c58a7e96f3323ceef7b9475d29844b853d4c74acd334d8e624f39e",
              "libQcomInput.a", 92456,
              "f6778aa446fe2930237366956e911c047ea60c496982d242ee6e134117a5b110",
              "75af05daf609f649b7a8a9415a2b77b0d10c09a50d7233103ae39ffe3ed61a58",
              "2026-12-17T19:37:59Z"),
    "display": (50139984544, 17156996309, 40770,
                "sha256:a32c7229612b2fdaace1f1b199e551e107b6d351afd77406bfbe68d640c1ee6d",
                "libQcomDisplay.a", 110456,
                "6a279c203ed1e84b170ea00a9bfec4ae1c0459652ccc17bd4e760f7109792acc",
                "47a2493ec9d17decdc92a5df7acaccdf935932966fb0b7266ee62214116aa944",
                "2026-12-17T19:38:55Z"),
}


def h(p):
    return hashlib.sha256(Path(p).read_bytes()).hexdigest()


def load(p):
    return json.loads(Path(p).read_text())


def _bundle_dir(kind, run_id):
    root = INPUT_BUNDLES if kind == "input" else DISPLAY_BUNDLES
    return root / f"r208-{kind}-bundle-{run_id}"


def test_v17_patches_are_v16_unchanged():
    m, v16 = load(V17), load(V16)
    assert m["m7_bringup"]["patch_count"] == 67 == len(m["patches"])
    assert [p["order"] for p in m["patches"]] == list(range(67))
    assert m["patches"] == v16["patches"]
    for p in m["patches"]:
        assert h(ROOT / p["path"]) == p["sha256"], p["path"]


def test_v17_manifest_and_provenance():
    m, pv, v16 = load(V17), load(V17P), load(V16)
    b = m["m7_bringup"]
    assert b["name"] == "r208-ios12-bringup-v17" and b["base"] == "r208-ios12-bringup-v16"
    assert "v17" in m["kind"]
    assert m["source_provenance"] == "ci/native-source-provenance.r208-ios12-bringup-v17.json"
    assert m["source_provenance_sha256"] == h(V17P)
    assert pv["patches"] == m["patches"] and pv["m7_bringup"] == b
    assert pv["source_provenance_sha256"] == "0" * 64
    assert b["order66_entry"] == v16["m7_bringup"]["order66_entry"]
    assert b["adds"] == v16["m7_bringup"]["adds"]
    assert b["replaces"] == v16["m7_bringup"]["replaces"]
    for k in ("driver_personalities", "tmarks", "tmark_roles", "crypto_emul"):
        assert b[k] == v16["m7_bringup"][k], k
    pins, old = b["driver_pins"], v16["m7_bringup"]["driver_pins"]
    assert pins["commit"] == pins["input_commit"] == pins["display_commit"] == HEAD_SHA
    assert pins["keystore_commit"] == old["keystore_commit"] == V16_DRIVER_COMMIT
    assert pins["storage_commit"] == old["storage_commit"]
    assert pins["storage_run_id"] == old["storage_run_id"] == 49955293567
    assert pins["keystore_run_id"] == old["keystore_run_id"] == 50061077032
    assert (pins["input_run_id"], pins["display_run_id"]) == (50139985062, 50139984544)
    assert pins["tmarks"] == old["tmarks"]
    # storage + keystore artifacts are byte-identical to v16
    assert m["driver_artifact"] == v16["driver_artifact"]
    assert m["keystore_driver_artifact"] == v16["keystore_driver_artifact"]
    assert m["driver_artifact"]["run_id"] == 49955293567
    assert m["keystore_driver_artifact"]["run_id"] == 50061077032
    # input + display artifacts really moved
    assert m["input_driver_artifact"] != v16["input_driver_artifact"]
    assert m["display_driver_artifact"] != v16["display_driver_artifact"]
    run_native_build.validate_native_provenance(m, ROOT)


@pytest.mark.parametrize("kind", sorted(ARTIFACTS))
def test_v17_driver_bundle_pins(kind):
    run_id, aid, size, digest, lib, lib_size, lib_sha, bm_sha, created = ARTIFACTS[kind]
    a = load(V17)[f"{kind}_driver_artifact"]
    assert a["name"] == a["artifact_name"] == f"r208-{kind}-bundle-{run_id}"
    assert (a["run_id"], a["artifact_id"], a["artifact_zip_digest"]) == (run_id, aid, digest)
    assert a["artifact_size_bytes"] == size and a["created_at"] == created
    assert a["head_sha"] == HEAD_SHA and a["head_branch"] == "codex/unixnu-ci-package-v2"
    assert a["archive"]["name"] == lib and a["archive"]["sha256"] == lib_sha
    assert a["archive"]["size"] == lib_size
    assert a["bundle_manifest"]["sha256"] == bm_sha
    d = _bundle_dir(kind, run_id)
    if not d.is_dir():
        pytest.skip("downloaded v17 bundles not available")
    bundle = load(d / "driver-bundle.json")
    assert h(d / "driver-bundle.json") == bm_sha and h(d / lib) == lib_sha
    assert bundle["archive"]["sha256"] == lib_sha
    assert bundle["archive"]["size"] == a["archive"]["size"] == (d / lib).stat().st_size
    assert a["components"] == bundle["components"] if "components" in a else True
    for record in bundle["source_files"]:
        assert h(ROOT / record["path"]) == record["sha256"], record["path"]


def test_v1_to_v16_unmodified():
    files = [f"ci/native-{k}.r208-ios12-bringup-v{i}.json"
             for i in range(1, 17) for k in ("build-manifest", "source-provenance")]
    files = [f for f in files if (ROOT / f).exists()]
    r = subprocess.run(["git", "diff", "--quiet", "HEAD", "--", *files], cwd=ROOT)
    assert r.returncode == 0
