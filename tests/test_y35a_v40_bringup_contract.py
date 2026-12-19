"""M7 v40: driver-only observability. The 89 XNU patches (orders 0..88) of
v39 are unchanged, byte for byte and in the same order; the manifest, the
provenance and the m7_bringup block carry no new, removed or replaced patch.
Only the display driver artifact moves, to the first DisplayBundle run on top
of the v40 QcomIOSurface (111099d) and QcomDisplay (a20317a) commits.
No display or IOSurface behavior changes: the v40 driver commits only add
the page-surface pixel probe, thread ids on the pid 36 lock lines, the
one-shot SwapEndNZ word dump and the bounded bbok selector lines.

Stage 2 is "UniXNU native build" run 50551308637; the downloaded kernel is
pinned by run id and sha256, and must carry the v40 log formats."""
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

V39 = ROOT / "ci/native-build-manifest.r208-ios12-bringup-v39.json"
V39P = ROOT / "ci/native-source-provenance.r208-ios12-bringup-v39.json"
V40 = ROOT / "ci/native-build-manifest.r208-ios12-bringup-v40.json"
V40P = ROOT / "ci/native-source-provenance.r208-ios12-bringup-v40.json"
DISPLAY_SHA = "a20317a143a0d14c483a9d96d4c9b34bdb72717d"
DISPLAY_RUN = 50550466935
DISPLAY_ARTIFACT_ID = 17335140962
DISPLAY_CREATED = "2026-12-19T22:57:10Z"
DISPLAY_SIZE = 54422
DISPLAY_ZIP_SHA = "0b7dfa85f4373e8cfeda0d7a9ca4f2c32fc71e6c07c79bf8a52b89aa1eed897f"
DISPLAY_ARCHIVE_SHA = "7e4bbced1536bdde64367bcd0fe92a112eccb4688123a562b374a514fcefb907"
DISPLAY_ARCHIVE_SIZE = 142496
DISPLAY_BUNDLE_SHA = "b71e6d1b81474d70cd6f0e0a176edde631654b94f2752dcb2c7a9edd3ef9cea8"
V39_ARCHIVE_SHA = "248f4949fccf536b717bddc6479a3a530dfe2d2ef1dc78caac4a8546e9a5a844"
# Stage 2 "UniXNU native build" run 50551308637 on 7a2a383 (the manifest commit), downloaded to
# /Volumes/Mobile/unixnu-builds/m7-v40-50551308637.
KERNEL_RUN = 50551308637
KERNEL_SHA = "7da6883ae96c8f33bdc7e542d3a5a3e5c80eaaa6574f02520767d602684be473"
V39_KERNEL_SHA = "73cbf68630b1c980ab11e5e63b4b9c2a6656f8d953431f57253fc5959672d9c2"
IOSURFACE_CPP = ROOT / "drivers/QcomIOSurface/NativeIOSurfaceRoot.cpp"
DISPLAY_CPP = ROOT / "drivers/QcomDisplay/NativeDisplay.cpp"


def h(p):
    return hashlib.sha256(Path(p).read_bytes()).hexdigest()


def load(p):
    return json.loads(Path(p).read_text())


def test_v40_patches_are_v39_unchanged():
    m, v39 = load(V40), load(V39)
    b = m["m7_bringup"]
    assert b["patch_count"] == 89 == len(m["patches"])
    assert [p["order"] for p in m["patches"]] == list(range(89))
    # the exact v39 chain, entry for entry and in order.
    assert m["patches"] == v39["patches"]
    assert b["adds"] == [] and b["replaces"] == []
    # no order block is added, removed or redefined.
    assert set(b) == set(v39["m7_bringup"])
    for k, v in v39["m7_bringup"].items():
        if k not in ("name", "base", "adds", "patch_count", "driver_pins"):
            assert b[k] == v, k
    for p in m["patches"]:
        assert h(ROOT / p["path"]) == p["sha256"], p["path"]


def test_v40_manifest_and_provenance():
    m, pv, v39, v39p = load(V40), load(V40P), load(V39), load(V39P)
    b = m["m7_bringup"]
    assert b["name"] == "r208-ios12-bringup-v40" and b["base"] == "r208-ios12-bringup-v39"
    assert "v40" in m["kind"] and "89 patches" in m["kind"] and "unchanged" in m["kind"]
    assert str(DISPLAY_RUN) in m["kind"]
    assert m["source_provenance"] == "ci/native-source-provenance.r208-ios12-bringup-v40.json"
    assert m["source_provenance_sha256"] == h(V40P)
    assert m["source_ref"] == "494ffe1c29d37ca720c37328feb83069c9641b67"
    assert pv["patches"] == m["patches"] and pv["m7_bringup"] == b
    assert pv["source_provenance_sha256"] == "0" * 64
    # only the display pins move, to the v40 driver commits.
    pins, old_pins = b["driver_pins"], v39["m7_bringup"]["driver_pins"]
    changed = {k for k in pins if pins[k] != old_pins.get(k)}
    assert changed == {"display_commit", "display_run_id"}
    assert pins["display_commit"] == DISPLAY_SHA and pins["display_run_id"] == DISPLAY_RUN
    assert pv["m7_bringup"]["driver_pins"] == pins
    # every other driver artifact is the v39 one.
    # the provenance only mirrors input_driver_artifact; the others are manifest-only
    # (same split as v39, which the whole-file comparison below re-checks).
    for k in ("driver_artifact", "input_driver_artifact", "keystore_driver_artifact"):
        assert m[k] == v39[k], k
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
    assert list(d) == list(v39["display_driver_artifact"])
    # the pinned archive is a new build, not the v39 one.
    assert DISPLAY_ARCHIVE_SHA != V39_ARCHIVE_SHA
    skip = {"patches", "m7_bringup", "kind", "source_provenance", "source_provenance_sha256",
            "display_driver_artifact"}
    assert {k: v for k, v in m.items() if k not in skip} == {k: v for k, v in v39.items() if k not in skip}
    pskip = {"patches", "m7_bringup", "source_provenance_sha256", "display_driver_artifact"}
    assert {k: v for k, v in pv.items() if k not in pskip} == {k: v for k, v in v39p.items() if k not in pskip}
    run_native_build.validate_native_provenance(m, ROOT)


def test_v39_files_unmodified():
    files = [f"ci/native-{k}.r208-ios12-bringup-v39.json" for k in ("build-manifest", "source-provenance")]
    r = subprocess.run(["git", "diff", "--quiet", "HEAD", "--", *files], cwd=ROOT)
    assert r.returncode == 0


def test_v40_kernel_pins_are_a_new_build():
    assert KERNEL_SHA != V39_KERNEL_SHA and KERNEL_RUN != DISPLAY_RUN


def test_v40_log_formats_are_present():
    iso, disp = IOSURFACE_CPP.read_text(), DISPLAY_CPP.read_text()
    assert "Y35A-IOSURF: PxProbe id=%u seed=%u fullNz=%u sum=%08x first=%u,%u:%06x pxQ1=%06x " in iso
    assert "Y35A-DISP: SwapEndNZ id=%u n=%u shown=%u" in disp
    assert 'IOLog("Y35A-DISP: SwapEndNZ id=%u %s\\n"' in disp
    assert "Y35A-DISP: bbok sel=%u in=%llu,%llu rc=0x%x pid=%d" in disp


def _downloaded_v40_kernels():
    """Every m7-v40-* kernel download whose kernel-artifact.json identifies it
    as the pinned Stage 2 build (KERNEL_RUN) carrying the pinned display bundle."""
    base = Path("/Volumes/Mobile/unixnu-builds")
    if not base.is_dir():
        return []
    found = []
    for k in sorted(base.glob("m7-v40-*/kernel/mach.development.t7001.unstripped")):
        art = k.parent.parent / "kernel-artifact.json"
        if not art.is_file():
            continue
        a = load(art)
        if a.get("run_id") == KERNEL_RUN and a.get("kernel_sha256") == KERNEL_SHA:
            found.append(k)
    return found


def test_downloaded_v40_kernel_is_present_and_identified():
    """The strings check below is parametrized over the downloads it can identify.
    With no identified kernel it would silently skip, so this test makes a wrong
    KERNEL_RUN or KERNEL_SHA pin (or a discovery filter that matches anything)
    fail instead."""
    kernels = _downloaded_v40_kernels()
    if not Path("/Volumes/Mobile/unixnu-builds").is_dir():
        pytest.skip("unixnu-builds volume not mounted")
    assert kernels, f"no m7-v40 download identified as run {KERNEL_RUN} with sha {KERNEL_SHA}"
    assert len(kernels) == 1, kernels
    art = load(kernels[0].parent.parent / "kernel-artifact.json")
    assert art["run_id"] == KERNEL_RUN
    assert art["kernel_sha256"] == KERNEL_SHA


@pytest.mark.parametrize("kernel", _downloaded_v40_kernels())
def test_downloaded_v40_kernel_carries_the_v40_strings(kernel):
    assert h(kernel) == KERNEL_SHA
    bp = load(kernel.parent.parent / "build-provenance.json")
    assert bp["display_driver_integration"]["archive_sha256"] == DISPLAY_ARCHIVE_SHA
    assert bp["display_driver_integration"]["status"] == "passed"
    assert bp["display_driver_integration"]["missing_symbols"] == []
    strings = shutil.which("strings")
    if not strings:
        pytest.skip("strings unavailable")
    out = subprocess.run([strings, str(kernel)], capture_output=True, text=True, check=True).stdout
    assert "Y35A-IOSURF: PxProbe id=" in out
    assert "Y35A-IOSURF: %s id=%u opt=0x%x seed=%u locks=%u pid=%d total=%u prot=0x%llx tid=0x%llx" in out
    assert "Y35A-DISP: SwapEndNZ id=" in out
    assert "Y35A-DISP: bbok sel=" in out
