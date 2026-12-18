"""M7 v35: v34 patches (0..81, 82 patches) unchanged;
Display driver artifact moves to DisplayBundle run 50367749768 (E-33a: QcomIOSurface
real kernel Mach port rights via IOUserClient::copyPortNameForObjectInTask /
copyObjectForPortNameInTask and kMaxSurfaces 64 -> 128);
Input, storage, and KeyStore driver artifacts are inherited unchanged from M7 v34."""
import hashlib
import json
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts" / "ci"))
import run_native_build  # noqa: E402

V34 = ROOT / "ci/native-build-manifest.r208-ios12-bringup-v34.json"
V34P = ROOT / "ci/native-source-provenance.r208-ios12-bringup-v34.json"
V35 = ROOT / "ci/native-build-manifest.r208-ios12-bringup-v35.json"
V35P = ROOT / "ci/native-source-provenance.r208-ios12-bringup-v35.json"
DISPLAY_SHA = "23725f84da51e60b9f61d23851a089bc73a0e1ca"
DISPLAY_RUN = 50367749768
DISPLAY_ARTIFACT_ID = 17257932776
DISPLAY_ARCHIVE_SHA = "2b7e23512438acc06e5f379a63dbafbcda39ecd6476931fda63560b98578441a"
DISPLAY_BUNDLE_SHA = "bbcbd4048e4d9846d215af46ce91116fdfccdbed62737e499e6555d811e03c54"


def h(p):
    return hashlib.sha256(Path(p).read_bytes()).hexdigest()


def load(p):
    return json.loads(Path(p).read_text())


def test_v35_patches_identical_to_v34():
    m, v34 = load(V35), load(V34)
    assert m["m7_bringup"]["patch_count"] == 82 == len(m["patches"])
    assert [p["order"] for p in m["patches"]] == list(range(82))
    assert m["patches"] == v34["patches"]
    for p in m["patches"]:
        assert h(ROOT / p["path"]) == p["sha256"], p["path"]


def test_v35_manifest_and_provenance():
    m, pv, v34, v34p = load(V35), load(V35P), load(V34), load(V34P)
    b = m["m7_bringup"]
    assert b["name"] == "r208-ios12-bringup-v35" and b["base"] == "r208-ios12-bringup-v34"
    assert b["patch_count"] == 82
    assert b["adds"] == []
    assert b["replaces"] == []
    assert "v35" in m["kind"] and "82 patches" in m["kind"]
    assert str(DISPLAY_RUN) in m["kind"]
    assert m["source_provenance"] == "ci/native-source-provenance.r208-ios12-bringup-v35.json"
    assert m["source_provenance_sha256"] == h(V35P)
    assert pv["patches"] == m["patches"] and pv["m7_bringup"] == b
    assert pv["source_provenance_sha256"] == "0" * 64
    old = v34["m7_bringup"]
    for k, v in old.items():
        if k not in ("name", "base", "adds", "replaces", "patch_count", "driver_pins"):
            assert b[k] == v, k
    assert set(b) == set(old)
    pins, old_pins = b["driver_pins"], old["driver_pins"]
    changed = {k for k in pins if pins[k] != old_pins.get(k)}
    assert changed == {"display_commit", "display_run_id"}
    assert pins["display_commit"] == DISPLAY_SHA and pins["display_run_id"] == DISPLAY_RUN
    assert pv["m7_bringup"]["driver_pins"] == pins
    for k in ("driver_artifact", "input_driver_artifact", "keystore_driver_artifact"):
        assert m[k] == v34[k], k
        if k in v34p:
            assert pv[k] == m[k], k
    d = m["display_driver_artifact"]
    assert pv["display_driver_artifact"] == d
    assert d["name"] == d["artifact_name"] == f"r208-display-bundle-{DISPLAY_RUN}"
    assert (d["run_id"], d["artifact_id"]) == (DISPLAY_RUN, DISPLAY_ARTIFACT_ID)
    assert d["artifact_size_bytes"] == 50537
    assert d["artifact_zip_digest"] == "sha256:6faa5b28ce01ad95eb335cc2002d40c4a7d8ea9404989a496c5799ae4ab7c92e"
    assert d["head_branch"] == "codex/unixnu-ci-package-v2" and d["head_sha"] == DISPLAY_SHA
    assert d["workflow_name"] == "R208 display validation"
    assert d["created_at"] == "2026-12-18T19:09:28Z"
    assert d["archive"] == {
        "name": "libQcomDisplay.a",
        "path": "libQcomDisplay.a",
        "sha256": DISPLAY_ARCHIVE_SHA,
        "size": 134376,
    }
    assert d["bundle_manifest"] == {"path": "driver-bundle.json", "sha256": DISPLAY_BUNDLE_SHA}
    assert d["components"] == ["QcomDisplay", "QcomIOSurface"]
    assert list(d) == list(v34["display_driver_artifact"])
    skip = {"m7_bringup", "kind", "source_provenance", "source_provenance_sha256", "display_driver_artifact"}
    assert {k: v for k, v in m.items() if k not in skip} == {k: v for k, v in v34.items() if k not in skip}
    pskip = {"m7_bringup", "source_provenance_sha256", "display_driver_artifact"}
    assert {k: v for k, v in pv.items() if k not in pskip} == {k: v for k, v in v34p.items() if k not in pskip}
    run_native_build.validate_native_provenance(m, ROOT)


def test_v1_to_v34_unmodified():
    files = [
        f"ci/native-{k}.r208-ios12-bringup-v{i}.json"
        for i in range(1, 35)
        for k in ("build-manifest", "source-provenance")
    ]
    files = [f for f in files if (ROOT / f).exists()]
    r = subprocess.run(["git", "diff", "--quiet", "HEAD", "--", *files], cwd=ROOT)
    assert r.returncode == 0
