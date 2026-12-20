"""M7 v41: the 89 XNU patches (orders 0..88) of v40 are unchanged, byte for
byte and in the same order, and order 89 adds patches/xnu/native-y35a-cur-bt-v1.patch,
the y35a_log_cur_bt user backtrace with the Server and Update x-ray. The
manifest, the provenance and the m7_bringup block carry exactly that one added
patch; the display driver artifact moves to the first DisplayBundle run on top
of the v41 driver commits.
No display or IOSurface behavior changes: the v41 driver commits only add
bounded user backtraces on the existing gates, the pid 36 lock backtraces, the
SpringBoard byte probe and the swap 0 and swap 2 SwapEnd backtraces.

Stage 2 is "UniXNU native build"; the downloaded kernel is pinned by run id
and sha256, and must carry the v41 log formats."""
import hashlib
import json
import shutil
import subprocess
import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts" / "ci"))
import run_native_build  # noqa: E402

V40 = ROOT / "ci/native-build-manifest.r208-ios12-bringup-v40.json"
V40P = ROOT / "ci/native-source-provenance.r208-ios12-bringup-v40.json"
V41 = ROOT / "ci/native-build-manifest.r208-ios12-bringup-v41.json"
V41P = ROOT / "ci/native-source-provenance.r208-ios12-bringup-v41.json"
DISPLAY_SHA = "3b63534ee966dedfcd52cd31ab0739286aa32011"
DISPLAY_RUN = 50571724021
DISPLAY_ARTIFACT_ID = 17343717607
DISPLAY_CREATED = "2026-12-20T02:44:54Z"
DISPLAY_SIZE = 55437
DISPLAY_ZIP_SHA = "de2edcce058316544662e1b513950be6ee3ad0810c3491e16e9b945d895da8e6"
DISPLAY_ARCHIVE_SHA = "6f13853bdb977d3036e8078f5dfdef22f7ecbef43b97011a93ce7a981e322ab7"
DISPLAY_ARCHIVE_SIZE = 145048
DISPLAY_BUNDLE_SHA = "97be4d3abd50bc2589f333435864fc2a39bcf992da80c9daf3039412aa3eacd8"
V40_ARCHIVE_SHA = "7e4bbced1536bdde64367bcd0fe92a112eccb4688123a562b374a514fcefb907"
PATCH89 = {"order": 89, "path": "patches/xnu/native-y35a-cur-bt-v1.patch",
           "sha256": "15729a48d3afc85df2b2659a1986e0138fe4a7f09e1bb2f82d69c2f60e446d04",
           "target_tree": "xnu-source"}
# Stage 2 "UniXNU native build" run on the manifest commit, downloaded to
# /Volumes/Mobile/unixnu-builds/m7-v41-<run>.
KERNEL_RUN = 50579362058
KERNEL_SHA = "98df87eba7179174b421729a30ba80fab53051582a3c13a1367530a6fa764998"
V40_KERNEL_SHA = "7da6883ae96c8f33bdc7e542d3a5a3e5c80eaaa6574f02520767d602684be473"
IOSURFACE_CPP = ROOT / "drivers/QcomIOSurface/NativeIOSurfaceRoot.cpp"
DISPLAY_CPP = ROOT / "drivers/QcomDisplay/NativeDisplay.cpp"


def h(p):
    return hashlib.sha256(Path(p).read_bytes()).hexdigest()


def load(p):
    return json.loads(Path(p).read_text())


def test_v41_patches_are_v40_plus_order_89():
    m, v40 = load(V41), load(V40)
    b = m["m7_bringup"]
    assert b["patch_count"] == 90 == len(m["patches"])
    assert [p["order"] for p in m["patches"]] == list(range(90))
    # the exact v40 chain, entry for entry and in order, then the new patch.
    assert m["patches"][:89] == v40["patches"]
    assert m["patches"][89] == PATCH89
    assert b["adds"] == [PATCH89] and b["replaces"] == []
    assert b["order89_entry"] == PATCH89
    # no other order block is added, removed or redefined.
    old = v40["m7_bringup"]
    assert set(b) == set(old) | {"order89_entry"}
    for k, v in old.items():
        if k not in ("name", "base", "adds", "patch_count", "driver_pins"):
            assert b[k] == v, k
    for p in m["patches"]:
        assert h(ROOT / p["path"]) == p["sha256"], p["path"]


def test_v41_manifest_and_provenance():
    m, pv, v40, v40p = load(V41), load(V41P), load(V40), load(V40P)
    b = m["m7_bringup"]
    assert b["name"] == "r208-ios12-bringup-v41" and b["base"] == "r208-ios12-bringup-v40"
    assert "v41" in m["kind"] and "90 patches" in m["kind"] and PATCH89["path"] in m["kind"]
    assert str(DISPLAY_RUN) in m["kind"]
    assert m["source_provenance"] == "ci/native-source-provenance.r208-ios12-bringup-v41.json"
    assert m["source_provenance_sha256"] == h(V41P)
    assert m["source_ref"] == "494ffe1c29d37ca720c37328feb83069c9641b67"
    assert pv["patches"] == m["patches"] and pv["m7_bringup"] == b
    assert pv["source_provenance_sha256"] == "0" * 64
    # only the display pins move, to the v41 driver commits.
    pins, old_pins = b["driver_pins"], v40["m7_bringup"]["driver_pins"]
    changed = {k for k in pins if pins[k] != old_pins.get(k)}
    assert changed == {"display_commit", "display_run_id"}
    assert pins["display_commit"] == DISPLAY_SHA and pins["display_run_id"] == DISPLAY_RUN
    assert pv["m7_bringup"]["driver_pins"] == pins
    # every other driver artifact is the v40 one.
    for k in ("driver_artifact", "input_driver_artifact", "keystore_driver_artifact"):
        assert m[k] == v40[k], k
        if k in pv:
            assert pv[k] == m[k], k
    assert [k for k in pv if "artifact" in k] == ["input_driver_artifact", "display_driver_artifact"]
    d = m["display_driver_artifact"]
    assert pv["display_driver_artifact"] == d
    assert d["name"] == d["artifact_name"] == f"r208-display-bundle-{DISPLAY_RUN}"
    assert (d["run_id"], d["artifact_id"]) == (DISPLAY_RUN, DISPLAY_ARTIFACT_ID)
    assert d["head_branch"] == "codex/unixnu-ci-package-v2" and d["head_sha"] == DISPLAY_SHA
    assert d["workflow_name"] == "R208 display validation"
    assert d["created_at"] == DISPLAY_CREATED
    assert d["artifact_size_bytes"] == DISPLAY_SIZE
    assert d["artifact_zip_digest"] == "sha256:" + DISPLAY_ZIP_SHA
    assert d["archive"] == {"name": "libQcomDisplay.a", "sha256": DISPLAY_ARCHIVE_SHA,
                            "size": DISPLAY_ARCHIVE_SIZE}
    assert d["bundle_manifest"] == {"path": "driver-bundle.json", "sha256": DISPLAY_BUNDLE_SHA}
    assert d["components"] == ["QcomDisplay", "QcomIOSurface"]
    assert list(d) == list(v40["display_driver_artifact"])
    # the pinned archive is a new build, not the v40 one.
    assert DISPLAY_ARCHIVE_SHA != V40_ARCHIVE_SHA
    skip = {"patches", "m7_bringup", "kind", "source_provenance", "source_provenance_sha256",
            "display_driver_artifact"}
    assert {k: v for k, v in m.items() if k not in skip} == {k: v for k, v in v40.items() if k not in skip}
    pskip = {"patches", "m7_bringup", "source_provenance_sha256", "display_driver_artifact"}
    assert {k: v for k, v in pv.items() if k not in pskip} == {k: v for k, v in v40p.items() if k not in pskip}
    run_native_build.validate_native_provenance(m, ROOT)


def test_v40_files_unmodified():
    files = [f"ci/native-{k}.r208-ios12-bringup-v40.json" for k in ("build-manifest", "source-provenance")]
    r = subprocess.run(["git", "diff", "--quiet", "HEAD", "--", *files], cwd=ROOT)
    assert r.returncode == 0


def test_v41_kernel_pins_are_a_new_build():
    assert KERNEL_RUN != DISPLAY_RUN
    assert KERNEL_SHA and KERNEL_SHA != V40_KERNEL_SHA


def test_v41_log_formats_are_present():
    iso, disp = IOSURFACE_CPP.read_text(), DISPLAY_CPP.read_text()
    assert "Y35A-IOSURF: SbPxProbe id=%u fourcc=0x%08x bytes=%u nzBytes=%u first=%u:%02x" in iso
    assert 'y35a_log_cur_bt("lck0", bid, bopts);' in iso
    assert 'y35a_log_cur_bt("lck1", bid, bopts);' in iso
    assert 'y35a_log_cur_bt("swp0", swaps, why);' in disp
    assert 'y35a_log_cur_bt("swp2", swaps, why);' in disp
    assert 'IOLog("Y35A-DISP: SwapEndRaw ' in disp


def _downloaded_v41_kernels():
    """Every m7-v41-* kernel download whose kernel-artifact.json identifies it
    as the pinned Stage 2 build (KERNEL_RUN) carrying the pinned display bundle."""
    base = Path("/Volumes/Mobile/unixnu-builds")
    if not base.is_dir():
        return []
    found = []
    for k in sorted(base.glob("m7-v41-*/kernel/mach.development.t7001.unstripped")):
        art = k.parent.parent / "kernel-artifact.json"
        if not art.is_file():
            continue
        a = load(art)
        if a.get("run_id") == KERNEL_RUN and a.get("kernel_sha256") == KERNEL_SHA:
            found.append(k)
    return found


def test_downloaded_v41_kernel_is_present_and_identified():
    """The strings check below is parametrized over the downloads it can identify.
    With no identified kernel it would silently skip, so this test makes a wrong
    KERNEL_RUN or KERNEL_SHA pin (or a discovery filter that matches anything)
    fail instead."""
    kernels = _downloaded_v41_kernels()
    if not Path("/Volumes/Mobile/unixnu-builds").is_dir():
        pytest.skip("unixnu-builds volume not mounted")
    assert kernels, f"no m7-v41 download identified as run {KERNEL_RUN} with sha {KERNEL_SHA}"
    assert len(kernels) == 1, kernels
    art = load(kernels[0].parent.parent / "kernel-artifact.json")
    assert art["run_id"] == KERNEL_RUN
    assert art["kernel_sha256"] == KERNEL_SHA


@pytest.mark.parametrize("kernel", _downloaded_v41_kernels())
def test_downloaded_v41_kernel_carries_the_v41_strings(kernel):
    assert h(kernel) == KERNEL_SHA
    bp = load(kernel.parent.parent / "build-provenance.json")
    assert bp["display_driver_integration"]["archive_sha256"] == DISPLAY_ARCHIVE_SHA
    assert bp["display_driver_integration"]["status"] == "passed"
    assert bp["display_driver_integration"]["missing_symbols"] == []
    strings = shutil.which("strings")
    if not strings:
        pytest.skip("strings unavailable")
    out = subprocess.run([strings, str(kernel)], capture_output=True, text=True, check=True).stdout
    assert "y35a_cbt:" in out
    assert "y35a_swpx:" in out
    assert "Y35A-IOSURF: SbPxProbe id=" in out
