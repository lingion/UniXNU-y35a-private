"""M7 v42: the 90 XNU patches (orders 0..89) of v41 are unchanged, byte for
byte and in the same order, and order 90 adds patches/xnu/native-y35a-cur-bt-v2.patch,
which replaces y35a_cbt_get by y35a_cbt_read so the y35a_swpx loop passes user
addresses by value instead of doing kernel-stack pointer arithmetic, and adds the
y35a_ctx context-list dump. The manifest, the provenance and the m7_bringup block
carry exactly that one added patch; nothing else moves: no driver pin changes and
the display driver artifact stays on the Stage 1 DisplayBundle run 50571724021
with the same libQcomDisplay.a.
No display or IOSurface behavior changes and no driver file changes.

Stage 2 is "UniXNU native build"; the downloaded kernel is pinned by run id
and sha256, and must carry the y35a_swpx: and y35a_ctx: log formats."""
import hashlib
import json
import re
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
V42 = ROOT / "ci/native-build-manifest.r208-ios12-bringup-v42.json"
V42P = ROOT / "ci/native-source-provenance.r208-ios12-bringup-v42.json"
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
PATCH90 = {"order": 90, "path": "patches/xnu/native-y35a-cur-bt-v2.patch",
           "sha256": "83256696413519b5693a4901a738e094fa7a0627bc8b884510e0adb686964b27",
           "target_tree": "xnu-source"}
PATCH90_FILE = ROOT / PATCH90["path"]
PATCH89 = {"order": 89, "path": "patches/xnu/native-y35a-cur-bt-v1.patch",
           "sha256": "15729a48d3afc85df2b2659a1986e0138fe4a7f09e1bb2f82d69c2f60e446d04",
           "target_tree": "xnu-source"}
# Stage 2 "UniXNU native build" run on the v42 commits, downloaded to
# /Volumes/Mobile/unixnu-builds/m7-v42-<run>.
KERNEL_RUN = 50594965996
KERNEL_SHA = "91faf2c16fcc5d8335b7697e3117c87dcdc3766f395032a7271cd6e468673ae0"
V41_KERNEL_SHA = "98df87eba7179174b421729a30ba80fab53051582a3c13a1367530a6fa764998"
V40_KERNEL_SHA = "7da6883ae96c8f33bdc7e542d3a5a3e5c80eaaa6574f02520767d602684be473"


def h(p):
    return hashlib.sha256(Path(p).read_bytes()).hexdigest()


def load(p):
    return json.loads(Path(p).read_text())


def test_v42_patches_are_v41_plus_order_90():
    m, v41 = load(V42), load(V41)
    b = m["m7_bringup"]
    assert b["patch_count"] == 91 == len(m["patches"])
    assert [p["order"] for p in m["patches"]] == list(range(91))
    # the exact v41 chain, entry for entry and in order, then the new patch.
    assert m["patches"][:90] == v41["patches"]
    assert m["patches"][90] == PATCH90
    assert b["adds"] == [PATCH90] and b["replaces"] == []
    assert b["order90_entry"] == PATCH90
    # no other order block is added, removed or redefined.
    old = v41["m7_bringup"]
    assert set(b) == set(old) | {"order90_entry"}
    for k, v in old.items():
        if k not in ("name", "base", "adds", "patch_count"):
            assert b[k] == v, k
    for p in m["patches"]:
        assert h(ROOT / p["path"]) == p["sha256"], p["path"]
    # the new patch only touches the stackshot file order 89 introduced it in.
    files = {ln.split()[1][2:] for ln in PATCH90_FILE.read_text().splitlines()
             if ln.startswith("--- a/")}
    assert files == {"osfmk/kern/kern_stackshot.c"}


def test_v42_manifest_and_provenance():
    m, pv, v41, v41p = load(V42), load(V42P), load(V41), load(V41P)
    b = m["m7_bringup"]
    assert b["name"] == "r208-ios12-bringup-v42" and b["base"] == "r208-ios12-bringup-v41"
    assert "v42" in m["kind"] and "91 patches" in m["kind"] and PATCH90["path"] in m["kind"]
    assert "y35a_cbt_read" in m["kind"] and "y35a_ctx" in m["kind"]
    assert str(DISPLAY_RUN) in m["kind"]
    assert m["source_provenance"] == "ci/native-source-provenance.r208-ios12-bringup-v42.json"
    assert m["source_provenance_sha256"] == h(V42P)
    assert m["source_ref"] == "494ffe1c29d37ca720c37328feb83069c9641b67"
    assert pv["patches"] == m["patches"] and pv["m7_bringup"] == b
    assert pv["source_provenance_sha256"] == "0" * 64
    # no driver pin moves: the display bundle is the one Stage 1 already built for v41.
    assert b["driver_pins"] == v41["m7_bringup"]["driver_pins"]
    assert b["driver_pins"]["display_commit"] == DISPLAY_SHA
    assert b["driver_pins"]["display_run_id"] == DISPLAY_RUN
    assert pv["m7_bringup"]["driver_pins"] == b["driver_pins"]
    assert m["display_driver_artifact"] == v41["display_driver_artifact"]
    assert pv["display_driver_artifact"] == m["display_driver_artifact"]
    d = m["display_driver_artifact"]
    assert d["name"] == d["artifact_name"] == f"r208-display-bundle-{DISPLAY_RUN}"
    assert (d["run_id"], d["artifact_id"]) == (DISPLAY_RUN, DISPLAY_ARTIFACT_ID)
    assert d["head_branch"] == "codex/unixnu-ci-package-v2" and d["head_sha"] == DISPLAY_SHA
    assert d["workflow_name"] == "R208 display validation"
    assert d["archive"] == {"name": "libQcomDisplay.a", "sha256": DISPLAY_ARCHIVE_SHA,
                            "size": DISPLAY_ARCHIVE_SIZE}
    assert [k for k in pv if "artifact" in k] == ["input_driver_artifact", "display_driver_artifact"]
    skip = {"patches", "m7_bringup", "kind", "source_provenance", "source_provenance_sha256"}
    assert {k: v for k, v in m.items() if k not in skip} == {k: v for k, v in v41.items() if k not in skip}
    pskip = {"patches", "m7_bringup", "source_provenance_sha256"}
    assert {k: v for k, v in pv.items() if k not in pskip} == {k: v for k, v in v41p.items() if k not in pskip}
    run_native_build.validate_native_provenance(m, ROOT)


def test_v41_files_unmodified():
    files = [f"ci/native-{k}.r208-ios12-bringup-v41.json" for k in ("build-manifest", "source-provenance")]
    r = subprocess.run(["git", "diff", "--quiet", "HEAD", "--", *files], cwd=ROOT)
    assert r.returncode == 0


def test_v42_kernel_pins_are_a_new_build():
    assert KERNEL_RUN not in (0, DISPLAY_RUN)
    assert KERNEL_SHA and KERNEL_SHA not in (V41_KERNEL_SHA, V40_KERNEL_SHA)


def test_order_90_reads_user_addresses_by_value_and_dumps_the_context_list():
    p = PATCH90_FILE.read_text()
    added = "\n".join(ln for ln in p.splitlines() if ln.startswith("+") and not ln.startswith("+++"))
    # the pointer-arithmetic helper is gone, the by-value reader takes its place.
    assert "-y35a_cbt_get(const uint64_t * y35a_u, void * y35a_dst, size_t y35a_len)" in p
    assert "+y35a_cbt_read(uint64_t y35a_uaddr, void * y35a_dst, size_t y35a_len)" in added
    assert "+\tif (y35a_uaddr == 0 || copyin((user_addr_t)y35a_uaddr, y35a_dst, y35a_len) != 0) {" in added
    # nothing added does pointer arithmetic on a kernel-stack copy of a user address.
    for gone in ("y35a_cbt_get", "y35a_up", "y35a_u"):
        assert not re.search(rf"\b{gone}\b", added), gone
    assert "y35a_have_r19 = y35a_cbt_read(y35a_fu - Y35A_SWP_UPD_OFF, &y35a_r19, sizeof(y35a_r19));" in added
    assert "(void)y35a_cbt_read(y35a_fu - Y35A_SWP_SRV_OFF, &y35a_r26, sizeof(y35a_r26));" in added
    reads = [("y35a_r26 + 0x108ULL", "y35a_srv108"), ("y35a_r26 + 0xb0ULL", "y35a_srvb0"),
             ("y35a_r26 + 0x68ULL", "y35a_ctxs"), ("y35a_r26 + 0x78ULL", "y35a_ctxn"),
             ("y35a_r26 + 0x58ULL", "y35a_disp"),
             ("y35a_r19 + 0x1b8ULL", "y35a_updb8"), ("y35a_r19 + 0x1c0ULL", "y35a_updc0"),
             ("y35a_r19 + 0x110ULL", "y35a_upd10"), ("y35a_r19 + 0x120ULL", "y35a_upd20"),
             ("y35a_r19 + 0x310ULL", "y35a_upd210"), ("y35a_r19 + 0x318ULL", "y35a_upd218"),
             ("y35a_disp + 0x1b0ULL", "y35a_disp1b0"), ("y35a_disp + 0x1c0ULL", "y35a_d1c0"),
             ("y35a_disp + 0x254ULL", "y35a_d254"), ("y35a_disp + 0x450ULL", "y35a_d450"),
             ("y35a_ctxs + (uint64_t)y35a_ci * 16ULL", "y35a_cp"),
             ("y35a_cp + 0x08ULL", "y35a_cfl"), ("y35a_cp + 0x90ULL", "y35a_cpid"),
             ("y35a_cp + 0xacULL", "y35a_cpid2"), ("y35a_cp + 0xc0ULL", "y35a_croot"),
             ("y35a_cp + 0xc8ULL", "y35a_crooth"), ("y35a_cp + 0xd0ULL", "y35a_clvl"),
             ("y35a_cp + 0xdcULL", "y35a_csec"), ("y35a_cp + 0x128ULL", "y35a_clh")]
    for addr, dst in reads:
        assert f"(void)y35a_cbt_read({addr}, &{dst}, sizeof({dst}));" in added, (addr, dst)
    # every y35a_cbt_read call site in the patch is one of the reads listed above.
    calls = [ln[1:].strip() for ln in added.splitlines()
              if "y35a_cbt_read(" in ln and not ln.startswith("+y35a_cbt_read(uint64_t")]
    expected = {"y35a_have_r19 = y35a_cbt_read(y35a_fu - Y35A_SWP_UPD_OFF, &y35a_r19, sizeof(y35a_r19));",
                "(void)y35a_cbt_read(y35a_fu - Y35A_SWP_SRV_OFF, &y35a_r26, sizeof(y35a_r26));"}
    expected |= {f"(void)y35a_cbt_read({addr}, &{dst}, sizeof({dst}));" for addr, dst in reads}
    assert set(calls) == expected and len(calls) == len(expected)
    assert "if (y35a_ctxs != 0 && y35a_ctxn > 0) {" in added
    assert "for (y35a_ci = 0; y35a_ci < 8 && (uint64_t)y35a_ci < y35a_ctxn; y35a_ci++) {" in added
    assert "\t\t\t\tif (y35a_cp == 0) {\n+\t\t\t\t\tcontinue;\n+\t\t\t\t}" in added
    swpx = "y35a_swpx: swap=%u why=%u srv108=0x%x srvb0=0x%x ctxn=%llu updb8=0x%x updc0=0x%x "
    swpx2 = r"upd10=0x%llx upd20=0x%llx upd210=0x%x upd218=0x%x disp1b0=0x%llx d1c0=0x%x d254=%u d450=0x%x\n"
    ctx = "y35a_ctx: swap=%u i=%u/%llu ptr=0x%llx pid=%u/%u fl=0x%x "
    ctx2 = r"rootid=%llu rooth=0x%llx lvl=0x%x sec=%u lh=0x%llx\n"
    for s in (swpx, swpx2, ctx, ctx2):
        assert s in added


def _downloaded_v42_kernels():
    """Every m7-v42-* kernel download whose kernel-artifact.json identifies it
    as the pinned Stage 2 build (KERNEL_RUN) carrying the pinned display bundle."""
    base = Path("/Volumes/Mobile/unixnu-builds")
    if not base.is_dir():
        return []
    found = []
    for k in sorted(base.glob("m7-v42-*/kernel/mach.development.t7001.unstripped")):
        art = k.parent.parent / "kernel-artifact.json"
        if not art.is_file():
            continue
        a = load(art)
        if a.get("run_id") == KERNEL_RUN and a.get("kernel_sha256") == KERNEL_SHA:
            found.append(k)
    return found


def test_downloaded_v42_kernel_is_present_and_identified():
    """The strings check below is parametrized over the downloads it can identify.
    With no identified kernel it would silently skip, so this test makes a wrong
    KERNEL_RUN or KERNEL_SHA pin (or a discovery filter that matches anything)
    fail instead."""
    kernels = _downloaded_v42_kernels()
    if not Path("/Volumes/Mobile/unixnu-builds").is_dir():
        pytest.skip("unixnu-builds volume not mounted")
    assert kernels, f"no m7-v42 download identified as run {KERNEL_RUN} with sha {KERNEL_SHA}"
    assert len(kernels) == 1, kernels
    art = load(kernels[0].parent.parent / "kernel-artifact.json")
    assert art["run_id"] == KERNEL_RUN
    assert art["kernel_sha256"] == KERNEL_SHA


@pytest.mark.parametrize("kernel", _downloaded_v42_kernels())
def test_downloaded_v42_kernel_carries_the_v42_strings(kernel):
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
    assert "y35a_swpx: swap=%u why=%u srv108=0x%x srvb0=0x%x ctxn=%llu updb8=0x%x updc0=0x%x upd10=0x%llx upd20=0x%llx upd210=0x%x upd218=0x%x disp1b0=0x%llx d1c0=0x%x d254=%u d450=0x%x" in out
    assert "y35a_ctx: swap=%u i=%u/%llu ptr=0x%llx pid=%u/%u fl=0x%x rootid=%llu rooth=0x%llx lvl=0x%x sec=%u lh=0x%llx" in out
    assert "Y35A-IOSURF: SbPxProbe id=" in out
