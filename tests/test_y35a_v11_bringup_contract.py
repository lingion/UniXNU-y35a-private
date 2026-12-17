"""M7 v11: v10 + Patch 62 exec trace, Patch 63 miniamfi priv grant, Patch 64 QUP touch re-enable."""
import hashlib
import json
import subprocess
import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts" / "ci"))
import run_native_build  # noqa: E402

V10 = ROOT / "ci/native-build-manifest.r208-ios12-bringup-v10.json"
V11 = ROOT / "ci/native-build-manifest.r208-ios12-bringup-v11.json"
V11P = ROOT / "ci/native-source-provenance.r208-ios12-bringup-v11.json"
BUNDLES = Path("/Users/lingion_k/unixnu-offline-scratch/m7-v11-bundles")
COMMIT = "d61bfdae665828456e32703739ac21791901b312"
NEW = {
    62: ("patches/xnu/native-y35a-exec-trace-v1.patch",
         "18aeb462f7d91c372c543949cc76a51ce138fb77a24244e2578ccb267d90b7f0"),
    63: ("patches/xnu/native-y35a-miniamfi-priv-grant-v1.patch",
         "4be8d4764d4b3a148a3fcf2e7d176915db5b063d8a8297017838c1b594f771d9"),
    64: ("patches/xnu/native-y35a-reenable-qup-touch-gated-v1.patch",
         "58d9e5baf63f20f73f6b379d6537ed6646c008eaf5cab89bae49d2566dde32dc"),
}
ARTIFACTS = {
    "display": (50009528699, 17095013391,
                "sha256:d0eeca52ab18545732346e8c817b094d8a10e2659757a611a46de280916a013e",
                "libQcomDisplay.a", "ef9c6702aebae8700cb8ef9f6054e63b52abfcbef9ae3e219cf51ccf40b1511d",
                "472eaed5d52597769914e4845ccc23b626ce1f84fc31b822486192a4e041e0d3"),
    "keystore": (50009536246, 17094814308,
                 "sha256:5bbd63323f66d3a822be7797d389ca21b80f749477ba583a33d3182a42d4fd20",
                 "libQcomKeyStore.a", "be092636b2b731b6149d08a39e450aa14aadbfac3db7c678bf501b3a160c4f08",
                 "d3086e5546f0b3777e3184df1e84acc0e266475cf7dc29d8a13638a87fb394ae"),
    "input": (50009543928, 17095920180,
              "sha256:4138688ee44e5b7038997abc3af63861e69a316eefadfe0add06c400d88aab80",
              "libQcomInput.a", "732c593420337033594c0387b844c9469a4e5f8bfff62a75ec118ddd29efec82",
              "9db1b4abca4beb0f58839749ef35c3a8e7fe1ce7849e7c13883246be9c920626"),
}


def h(p):
    return hashlib.sha256(Path(p).read_bytes()).hexdigest()


def load(p):
    return json.loads(Path(p).read_text())


def test_v11_patches_extend_v10_in_order():
    m, v10 = load(V11), load(V10)
    assert m["m7_bringup"]["patch_count"] == 65 == len(m["patches"])
    assert [p["order"] for p in m["patches"]] == list(range(65))
    assert m["patches"][:62] == v10["patches"]
    for order, (path, sha) in NEW.items():
        e = {"order": order, "path": path, "sha256": sha, "target_tree": "xnu-source"}
        assert m["patches"][order] == e == m["m7_bringup"][f"order{order}_entry"]
        assert h(ROOT / path) == sha, path
    for p in m["patches"]:
        assert h(ROOT / p["path"]) == p["sha256"], p["path"]


def test_v11_manifest_and_provenance():
    m, pv = load(V11), load(V11P)
    b = m["m7_bringup"]
    assert b["name"] == "r208-ios12-bringup-v11" and b["base"] == "r208-ios12-bringup-v10"
    assert b["adds"] == [NEW[o][0] for o in (62, 63, 64)]
    assert m["source_provenance"] == "ci/native-source-provenance.r208-ios12-bringup-v11.json"
    assert m["source_provenance_sha256"] == h(V11P)
    assert pv["patches"] == m["patches"] and pv["m7_bringup"] == b
    dp = b["driver_personalities"]
    for k in ("NativeQupI2c", "NativeHidDigitizer"):
        assert dp[k]["enabled"] is True and dp[k]["enabled_by"] == NEW[64][0]
        assert "disabled_by" not in dp[k] and dp[k]["guard"] == "XNU_NATIVE_TOUCH"
    for k in ("NativeDisplay", "QcomIOSurfaceRoot", "AppleKeyStore"):
        assert dp[k]["enabled"] is True
    pins = b["driver_pins"]
    assert pins["commit"] == COMMIT and pins["storage_run_id"] == 49955293567
    assert (pins["display_run_id"], pins["keystore_run_id"], pins["input_run_id"]) == (
        50009528699, 50009536246, 50009543928)
    assert m["driver_artifact"] == load(V10)["driver_artifact"]
    run_native_build.validate_native_provenance(m, ROOT)


@pytest.mark.parametrize("kind", sorted(ARTIFACTS))
def test_v11_driver_bundle_pins(kind):
    run_id, aid, digest, lib, lib_sha, bm_sha = ARTIFACTS[kind]
    a = load(V11)[f"{kind}_driver_artifact"]
    assert a["name"] == f"r208-{kind}-bundle-{run_id}"
    assert (a["run_id"], a["artifact_id"], a["artifact_zip_digest"]) == (run_id, aid, digest)
    assert a["head_sha"] == COMMIT and a["head_branch"] == "codex/unixnu-ci-package-v2"
    assert a["archive"]["name"] == lib and a["archive"]["sha256"] == lib_sha
    assert a["bundle_manifest"]["sha256"] == bm_sha
    d = BUNDLES / f"{kind}-{run_id}"
    if not d.is_dir():
        pytest.skip("downloaded v11 bundles not available")
    bundle = load(d / "driver-bundle.json")
    assert h(d / "driver-bundle.json") == bm_sha and h(d / lib) == lib_sha
    assert bundle["archive"]["sha256"] == lib_sha
    assert bundle["archive"]["size"] == a["archive"]["size"] == (d / lib).stat().st_size
    if "components" in a:
        assert a["components"] == bundle["components"]


def test_v1_to_v10_unmodified():
    files = [f"ci/native-{k}.r208-ios12-bringup-v{i}.json"
             for i in range(1, 11) for k in ("build-manifest", "source-provenance")]
    files = [f for f in files if (ROOT / f).exists()]
    r = subprocess.run(["git", "diff", "--quiet", "HEAD", "--", *files], cwd=ROOT)
    assert r.returncode == 0
