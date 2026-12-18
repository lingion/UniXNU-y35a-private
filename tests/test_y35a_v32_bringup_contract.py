"""M7 v32: v31 patches (0..80, including native-y35a-exc-bt-v1.patch) unchanged;
Display driver artifact moves to DisplayBundle run 50329109876 (E-31a: QcomIOSurface
kSelHandshake _ioSurfaceLimits populated for 16G102 IOSurfaceGetPropertyMaximum);
Input, storage, and KeyStore driver artifacts are inherited unchanged from M7 v31."""
import hashlib
import json
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts" / "ci"))
import run_native_build  # noqa: E402

V31 = ROOT / "ci/native-build-manifest.r208-ios12-bringup-v31.json"
V31P = ROOT / "ci/native-source-provenance.r208-ios12-bringup-v31.json"
V32 = ROOT / "ci/native-build-manifest.r208-ios12-bringup-v32.json"
V32P = ROOT / "ci/native-source-provenance.r208-ios12-bringup-v32.json"
DISPLAY_SHA = "3d1c8e614e3e4da3f686413fb6234c9ac59c3528"
DISPLAY_RUN = 50329109876
DISPLAY_ARTIFACT_ID = 17241189385
DISPLAY_ARCHIVE_SHA = "8c3231957d649a65066fab925b16e0ff4f6492a2909a9918659f867bb4393247"
DISPLAY_BUNDLE_SHA = "6519427756cb05f7e3b793c6ab448fadd06d038c79a5ef5831b5181b378102e6"
DRIVER_KEYS = ("driver_artifact", "input_driver_artifact", "display_driver_artifact", "keystore_driver_artifact")


def h(p):
    return hashlib.sha256(Path(p).read_bytes()).hexdigest()


def load(p):
    return json.loads(Path(p).read_text())


def test_v32_patches_identical_to_v31():
    m, v31 = load(V32), load(V31)
    assert m["m7_bringup"]["patch_count"] == 81 == len(m["patches"])
    assert [p["order"] for p in m["patches"]] == list(range(81))
    assert m["patches"] == v31["patches"]
    for p in m["patches"]:
        assert h(ROOT / p["path"]) == p["sha256"], p["path"]


def test_v32_manifest_and_provenance():
    m, pv, v31, v31p = load(V32), load(V32P), load(V31), load(V31P)
    b = m["m7_bringup"]
    assert b["name"] == "r208-ios12-bringup-v32" and b["base"] == "r208-ios12-bringup-v31"
    assert b["patch_count"] == 81
    assert b["adds"] == []
    assert b["replaces"] == []
    assert "v32" in m["kind"] and "81 patches" in m["kind"]
    assert str(DISPLAY_RUN) in m["kind"]
    assert m["source_provenance"] == "ci/native-source-provenance.r208-ios12-bringup-v32.json"
    assert m["source_provenance_sha256"] == h(V32P)
    assert pv["patches"] == m["patches"] and pv["m7_bringup"] == b
    assert pv["source_provenance_sha256"] == "0" * 64
    old = v31["m7_bringup"]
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
        assert m[k] == v31[k], k
        if k in v31p:
            assert pv[k] == m[k], k
    d = m["display_driver_artifact"]
    assert pv["display_driver_artifact"] == d
    assert d["name"] == d["artifact_name"] == f"r208-display-bundle-{DISPLAY_RUN}"
    assert (d["run_id"], d["artifact_id"]) == (DISPLAY_RUN, DISPLAY_ARTIFACT_ID)
    assert d["artifact_size_bytes"] == 47844
    assert d["artifact_zip_digest"] == "sha256:fc4cc053d1fbb98d24a8dca8ca1ece149a1c5ea41da72af25d30ff71f7d37359"
    assert d["head_branch"] == "codex/unixnu-ci-package-v2" and d["head_sha"] == DISPLAY_SHA
    assert d["workflow_name"] == "R208 display validation"
    assert d["created_at"] == "2026-12-18T15:43:58Z"
    assert d["archive"] == {
        "name": "libQcomDisplay.a",
        "path": "libQcomDisplay.a",
        "sha256": DISPLAY_ARCHIVE_SHA,
        "size": 125640,
    }
    assert d["bundle_manifest"] == {"path": "driver-bundle.json", "sha256": DISPLAY_BUNDLE_SHA}
    assert d["components"] == ["QcomDisplay", "QcomIOSurface"]
    assert list(d) == list(v31["display_driver_artifact"])
    skip = {"m7_bringup", "kind", "source_provenance", "source_provenance_sha256", "display_driver_artifact"}
    assert {k: v for k, v in m.items() if k not in skip} == {k: v for k, v in v31.items() if k not in skip}
    pskip = {"m7_bringup", "source_provenance_sha256", "display_driver_artifact"}
    assert {k: v for k, v in pv.items() if k not in pskip} == {k: v for k, v in v31p.items() if k not in pskip}
    run_native_build.validate_native_provenance(m, ROOT)


def test_v1_to_v31_unmodified():
    files = [
        f"ci/native-{k}.r208-ios12-bringup-v{i}.json"
        for i in range(1, 32)
        for k in ("build-manifest", "source-provenance")
    ]
    files = [f for f in files if (ROOT / f).exists()]
    r = subprocess.run(["git", "diff", "--quiet", "HEAD", "--", *files], cwd=ROOT)
    assert r.returncode == 0
