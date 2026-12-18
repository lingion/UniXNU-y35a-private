"""M7 v33: v32 patches (0..80, including native-y35a-exc-bt-v1.patch) unchanged;
Display driver artifact moves to DisplayBundle run 50340890021 (E-32a: QcomIOSurface
values ABI, shared_info layout, bulk attachments, and descriptor I/O);
Input, storage, and KeyStore driver artifacts are inherited unchanged from M7 v32."""
import hashlib
import json
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts" / "ci"))
import run_native_build  # noqa: E402

V32 = ROOT / "ci/native-build-manifest.r208-ios12-bringup-v32.json"
V32P = ROOT / "ci/native-source-provenance.r208-ios12-bringup-v32.json"
V33 = ROOT / "ci/native-build-manifest.r208-ios12-bringup-v33.json"
V33P = ROOT / "ci/native-source-provenance.r208-ios12-bringup-v33.json"
DISPLAY_SHA = "8c7f0fafe63a978466a684e93dfe8092cad86ef7"
DISPLAY_RUN = 50340890021
DISPLAY_ARTIFACT_ID = 17245179042
DISPLAY_ARCHIVE_SHA = "d40b050ed04764c8331125a041cf78510c5b5da21f90758e22deaf19360d544d"
DISPLAY_BUNDLE_SHA = "27bce017b6e59cadc7c0d7800cfa685828e2dfadc62d9e3c71f4b266adf7839a"
DRIVER_KEYS = ("driver_artifact", "input_driver_artifact", "display_driver_artifact", "keystore_driver_artifact")


def h(p):
    return hashlib.sha256(Path(p).read_bytes()).hexdigest()


def load(p):
    return json.loads(Path(p).read_text())


def test_v33_patches_identical_to_v32():
    m, v32 = load(V33), load(V32)
    assert m["m7_bringup"]["patch_count"] == 81 == len(m["patches"])
    assert [p["order"] for p in m["patches"]] == list(range(81))
    assert m["patches"] == v32["patches"]
    for p in m["patches"]:
        assert h(ROOT / p["path"]) == p["sha256"], p["path"]


def test_v33_manifest_and_provenance():
    m, pv, v32, v32p = load(V33), load(V33P), load(V32), load(V32P)
    b = m["m7_bringup"]
    assert b["name"] == "r208-ios12-bringup-v33" and b["base"] == "r208-ios12-bringup-v32"
    assert b["patch_count"] == 81
    assert b["adds"] == []
    assert b["replaces"] == []
    assert "v33" in m["kind"] and "81 patches" in m["kind"]
    assert str(DISPLAY_RUN) in m["kind"]
    assert m["source_provenance"] == "ci/native-source-provenance.r208-ios12-bringup-v33.json"
    assert m["source_provenance_sha256"] == h(V33P)
    assert pv["patches"] == m["patches"] and pv["m7_bringup"] == b
    assert pv["source_provenance_sha256"] == "0" * 64
    old = v32["m7_bringup"]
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
        assert m[k] == v32[k], k
        if k in v32p:
            assert pv[k] == m[k], k
    d = m["display_driver_artifact"]
    assert pv["display_driver_artifact"] == d
    assert d["name"] == d["artifact_name"] == f"r208-display-bundle-{DISPLAY_RUN}"
    assert (d["run_id"], d["artifact_id"]) == (DISPLAY_RUN, DISPLAY_ARTIFACT_ID)
    assert d["artifact_size_bytes"] == 49189
    assert d["artifact_zip_digest"] == "sha256:0246635fbf39275f96885c6d41d49608d7c3f8eaedcd72d8b4957988587dfcf1"
    assert d["head_branch"] == "codex/unixnu-ci-package-v2" and d["head_sha"] == DISPLAY_SHA
    assert d["workflow_name"] == "R208 display validation"
    assert d["created_at"] == "2026-12-18T16:44:31Z"
    assert d["archive"] == {
        "name": "libQcomDisplay.a",
        "path": "libQcomDisplay.a",
        "sha256": DISPLAY_ARCHIVE_SHA,
        "size": 128568,
    }
    assert d["bundle_manifest"] == {"path": "driver-bundle.json", "sha256": DISPLAY_BUNDLE_SHA}
    assert d["components"] == ["QcomDisplay", "QcomIOSurface"]
    assert list(d) == list(v32["display_driver_artifact"])
    skip = {"m7_bringup", "kind", "source_provenance", "source_provenance_sha256", "display_driver_artifact"}
    assert {k: v for k, v in m.items() if k not in skip} == {k: v for k, v in v32.items() if k not in skip}
    pskip = {"m7_bringup", "source_provenance_sha256", "display_driver_artifact"}
    assert {k: v for k, v in pv.items() if k not in pskip} == {k: v for k, v in v32p.items() if k not in pskip}
    run_native_build.validate_native_provenance(m, ROOT)


def test_v1_to_v32_unmodified():
    files = [
        f"ci/native-{k}.r208-ios12-bringup-v{i}.json"
        for i in range(1, 33)
        for k in ("build-manifest", "source-provenance")
    ]
    files = [f for f in files if (ROOT / f).exists()]
    r = subprocess.run(["git", "diff", "--quiet", "HEAD", "--", *files], cwd=ROOT)
    assert r.returncode == 0
