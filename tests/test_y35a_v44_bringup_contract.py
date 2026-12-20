"""M7 v44: the 92 XNU patches (orders 0..91) of v43 are unchanged, byte for
byte and in the same order, and order 92 adds patches/xnu/native-y35a-cur-bt-v4.patch,
extending the bounded read-only y35a_lyr CA::Render::Layer tree dump to
SpringBoard (ci=1) depths 4..6 with layer bitfields (+0x24), unslid contents
vtable (+0x00), and LayerHost context id (+0x0c/+0x10) on the first swp2
(why=2) swap. Nothing else moves: no driver pin changes and the display driver
artifact stays on Stage 1 DisplayBundle run 50571724021 with the same
libQcomDisplay.a.

Stage 2 is "UniXNU native build"; the downloaded kernel is pinned by run id
and sha256 once CI finishes, and must carry the v44 y35a_lyr: log format."""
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

V43 = ROOT / "ci/native-build-manifest.r208-ios12-bringup-v43.json"
V43P = ROOT / "ci/native-source-provenance.r208-ios12-bringup-v43.json"
V44 = ROOT / "ci/native-build-manifest.r208-ios12-bringup-v44.json"
V44P = ROOT / "ci/native-source-provenance.r208-ios12-bringup-v44.json"
DISPLAY_SHA = "3b63534ee966dedfcd52cd31ab0739286aa32011"
DISPLAY_RUN = 50571724021
DISPLAY_ARTIFACT_ID = 17343717607
DISPLAY_ARCHIVE_SHA = "6f13853bdb977d3036e8078f5dfdef22f7ecbef43b97011a93ce7a981e322ab7"
DISPLAY_ARCHIVE_SIZE = 145048
PATCH92 = {"order": 92, "path": "patches/xnu/native-y35a-cur-bt-v4.patch",
           "sha256": "941efd4841d30e9bd9f692164d7991a3e6b1439fb636dffd8df5755a8df441a5",
           "target_tree": "xnu-source"}
PATCH92_FILE = ROOT / PATCH92["path"]
KERNEL_RUN = 50606467738
KERNEL_SHA = "323c15bf2f721432da83b5e17a3b8ced6a8fd5932cfca81dc8ec63ea10a99ea6"
V43_KERNEL_SHA = "d5b28be72af4d225b798eba4ee3cb0d1a33cf314596aa03d397af408a86b34b1"


def h(p):
    return hashlib.sha256(Path(p).read_bytes()).hexdigest()


def load(p):
    return json.loads(Path(p).read_text())


def test_v44_patches_are_v43_plus_order_92():
    m, v43 = load(V44), load(V43)
    b = m["m7_bringup"]
    assert b["patch_count"] == 93 == len(m["patches"])
    assert [p["order"] for p in m["patches"]] == list(range(93))
    assert m["patches"][:92] == v43["patches"]
    assert m["patches"][92] == PATCH92
    assert b["adds"] == [PATCH92] and b["replaces"] == []
    assert b["order92_entry"] == PATCH92
    old = v43["m7_bringup"]
    assert set(b) == set(old) | {"order92_entry"}
    for k, v in old.items():
        if k not in ("name", "base", "adds", "patch_count"):
            assert b[k] == v, k
    for p in m["patches"]:
        assert h(ROOT / p["path"]) == p["sha256"], p["path"]
    files = {ln.split()[1][2:] for ln in PATCH92_FILE.read_text().splitlines()
             if ln.startswith("--- a/")}
    assert files == {"osfmk/kern/kern_stackshot.c"}


def test_v44_manifest_and_provenance():
    m, pv, v43, v43p = load(V44), load(V44P), load(V43), load(V43P)
    b = m["m7_bringup"]
    assert b["name"] == "r208-ios12-bringup-v44" and b["base"] == "r208-ios12-bringup-v43"
    assert "v44" in m["kind"] and "93 patches" in m["kind"] and PATCH92["path"] in m["kind"]
    assert "y35a_lyr" in m["kind"] and str(DISPLAY_RUN) in m["kind"]
    assert m["source_provenance"] == "ci/native-source-provenance.r208-ios12-bringup-v44.json"
    assert m["source_provenance_sha256"] == h(V44P)
    assert m["source_ref"] == "494ffe1c29d37ca720c37328feb83069c9641b67"
    assert pv["patches"] == m["patches"] and pv["m7_bringup"] == b
    assert pv["source_provenance_sha256"] == "0" * 64
    assert b["driver_pins"] == v43["m7_bringup"]["driver_pins"]
    assert b["driver_pins"]["display_commit"] == DISPLAY_SHA
    assert b["driver_pins"]["display_run_id"] == DISPLAY_RUN
    assert m["display_driver_artifact"] == v43["display_driver_artifact"]
    assert pv["display_driver_artifact"] == m["display_driver_artifact"]
    d = m["display_driver_artifact"]
    assert (d["run_id"], d["artifact_id"]) == (DISPLAY_RUN, DISPLAY_ARTIFACT_ID)
    assert d["archive"] == {"name": "libQcomDisplay.a", "sha256": DISPLAY_ARCHIVE_SHA,
                            "size": DISPLAY_ARCHIVE_SIZE}
    skip = {"patches", "m7_bringup", "kind", "source_provenance", "source_provenance_sha256"}
    assert {k: v for k, v in m.items() if k not in skip} == {k: v for k, v in v43.items() if k not in skip}
    pskip = {"patches", "m7_bringup", "source_provenance_sha256"}
    assert {k: v for k, v in pv.items() if k not in pskip} == {k: v for k, v in v43p.items() if k not in pskip}
    run_native_build.validate_native_provenance(m, ROOT)


def test_v43_files_unmodified():
    files = [f"ci/native-{k}.r208-ios12-bringup-v43.json" for k in ("build-manifest", "source-provenance")]
    r = subprocess.run(["git", "diff", "--quiet", "HEAD", "--", *files], cwd=ROOT)
    assert r.returncode == 0


def test_v44_kernel_pins_are_a_new_build():
    if KERNEL_RUN == 0 or not KERNEL_SHA:
        pytest.skip("v44 Stage 2 kernel not yet built and pinned")
    assert KERNEL_RUN not in (0, DISPLAY_RUN)
    assert KERNEL_SHA and KERNEL_SHA != V43_KERNEL_SHA


def test_order_92_extends_layer_dump_to_d4_d6():
    added = "\n".join(ln for ln in PATCH92_FILE.read_text().splitlines()
                      if ln.startswith("+") and not ln.startswith("+++"))
    for needle in (
        "static uint8_t",
        "y35a_cbt_log_layer(",
        "y35a_lyr: ci=%u d=%u p=%u j=%u ptr=0x%llx fl=0x%x lb=0x%llx op=%u ",
        "bg=%x,%x,%x,%x cnt=0x%llx cvt=0x%llx cid=0x%x/%x sub=%u anim=0x%llx ",
        "y35a_lyr + 0x24ULL",
        "y35a_cnt + 0x00ULL",
        "y35a_cnt + 0x0cULL",
        "y35a_cnt + 0x10ULL",
        "uint32_t y35a_lrem = 96;",
        "y35a_ci == 1",
        "y35a_j4 < 16",
    ):
        assert needle in added, needle


def _downloaded_v44_kernels():
    if KERNEL_RUN == 0 or not KERNEL_SHA:
        return []
    base = Path("/Volumes/Mobile/unixnu-builds")
    if not base.is_dir():
        return []
    found = []
    for k in sorted(base.glob("m7-v44-*/kernel/mach.development.t7001.unstripped")):
        art = k.parent.parent / "kernel-artifact.json"
        if not art.is_file():
            continue
        a = load(art)
        if a.get("run_id") == KERNEL_RUN and a.get("kernel_sha256") == KERNEL_SHA:
            found.append(k)
    return found


def test_downloaded_v44_kernel_is_present_and_identified():
    if KERNEL_RUN == 0 or not KERNEL_SHA:
        pytest.skip("v44 Stage 2 kernel not yet built and pinned")
    kernels = _downloaded_v44_kernels()
    if not Path("/Volumes/Mobile/unixnu-builds").is_dir():
        pytest.skip("unixnu-builds volume not mounted")
    assert kernels, f"no m7-v44 download identified as run {KERNEL_RUN} with sha {KERNEL_SHA}"
    assert len(kernels) == 1, kernels


@pytest.mark.parametrize("kernel", _downloaded_v44_kernels())
def test_downloaded_v44_kernel_carries_the_v44_strings(kernel):
    assert h(kernel) == KERNEL_SHA
    bp = load(kernel.parent.parent / "build-provenance.json")
    assert bp["display_driver_integration"]["archive_sha256"] == DISPLAY_ARCHIVE_SHA
    assert bp["display_driver_integration"]["status"] == "passed"
    assert bp["display_driver_integration"]["missing_symbols"] == []
    strings = shutil.which("strings")
    if not strings:
        pytest.skip("strings unavailable")
    out = subprocess.run([strings, str(kernel)], capture_output=True, text=True, check=True).stdout
    assert "y35a_lyr: ci=%u d=%u p=%u j=%u ptr=0x%llx fl=0x%x lb=0x%llx op=%u bg=%x,%x,%x,%x cnt=0x%llx cvt=0x%llx cid=0x%x/%x sub=%u anim=0x%llx w=0x%llx h=0x%llx" in out
    assert "y35a_ctx:" in out
    assert "y35a_swpx:" in out
