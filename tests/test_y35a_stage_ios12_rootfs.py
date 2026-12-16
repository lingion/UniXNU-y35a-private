"""Tests for stage_ios12_rootfs.py (synthetic inventory; real inventory if present)."""
import importlib.util, json, os, plistlib, sys
from pathlib import Path

import pytest

HERE = Path(__file__).resolve().parent
SCRIPT = HERE.parent / "scripts" / "y35a" / "stage_ios12_rootfs.py"
spec = importlib.util.spec_from_file_location("stage_ios12_rootfs", SCRIPT)
S = importlib.util.module_from_spec(spec); sys.modules["stage_ios12_rootfs"] = S; spec.loader.exec_module(S)
REAL_INV = Path("/Users/lingion_k/unixnu-offline-scratch/ios12-16g102-staging/rootfs-inventory.json")

JOBS = {
    "com.apple.notifyd.plist": {"Label": "com.apple.notifyd", "Program": "/usr/sbin/notifyd"},
    "com.apple.syslogd.plist": {"Label": "com.apple.syslogd", "Program": "/usr/sbin/syslogd"},
    "com.apple.backboardd.plist": {"Label": "com.apple.backboardd", "Program": "/usr/libexec/backboardd"},
    "com.apple.SpringBoard.plist": {"Label": "com.apple.SpringBoard", "Program": "/x/SpringBoard"},
    "com.apple.CommCenter.plist": {"Label": "com.apple.CommCenter", "Program": "/x/CommCenter"},
    "com.apple.mobileactivationd.plist": {"Label": "com.apple.mobileactivationd", "Program": "/usr/libexec/mobileactivationd"},
    "com.apple.biometrickitd.mesa.plist": {"Label": "com.apple.biometrickitd", "Program": "/usr/libexec/biometrickitd"},
    "com.apple.SepUpdateTimer.plist": {"Label": "com.apple.SepUpdateTimer", "Program": "/usr/libexec/seputil"},
    "com.apple.misc.plist": {"Label": "com.apple.misc", "Program": "/usr/libexec/misc"},
}
FILES = [[p, "f", 1, "0o755"] for p in ("sbin/launchd", "usr/lib/dyld", S.DSC, "usr/libexec/backboardd",
                                        "System/Library/CoreServices/SpringBoard.app/SpringBoard")]
INV = {"launchdaemons": JOBS, "files": FILES, "top": {"var": {"link": "private/var"}, "tmp": {"link": "private/var/tmp"}}}


def test_classes():
    c = S.plan(INV, "stage-b-springboard", True, "t")["classes"]
    assert c["com.apple.notifyd.plist"] == "essential"
    assert c["com.apple.SpringBoard.plist"] == "ui"
    assert c["com.apple.CommCenter.plist"] == "blocked:baseband"
    assert c["com.apple.mobileactivationd.plist"] == "blocked:activation_fairplay"
    assert c["com.apple.biometrickitd.mesa.plist"] == "blocked:biometric"
    assert c["com.apple.SepUpdateTimer.plist"] == "blocked:sep"
    assert c["com.apple.misc.plist"] == "other"


def test_stage_a_only_essential():
    m = S.plan(INV, "stage-a-beacon", True, "t")
    assert m["enabled"] == ["com.apple.notifyd.plist", "com.apple.syslogd.plist"]
    assert "com.apple.SpringBoard.plist" in m["quarantined"]
    assert any(x["path"] == "bin/cat" for x in m["adds"]) and m["missing_stock"] == []


def test_stage_b_blocks_hardware_keeps_ui():
    m = S.plan(INV, "stage-b-springboard", True, "t")
    assert {"com.apple.backboardd.plist", "com.apple.SpringBoard.plist", "com.apple.misc.plist"} <= set(m["enabled"])
    assert not any(m["classes"][n].startswith("blocked") for n in m["enabled"])
    m2 = S.plan(INV, "stage-b-springboard", False, "t")
    assert "com.apple.misc.plist" in m2["quarantined"]


def test_missing_stock_detected():
    inv = dict(INV, files=FILES[:1])
    assert S.DSC in S.plan(inv, "stage-a-beacon", True, "t")["missing_stock"]


def test_build_overlay_nondestructive(tmp_path):
    inv = tmp_path / "inv.json"; inv.write_text(json.dumps(INV))
    tc = tmp_path / "tc.bin"; tc.write_bytes(b"\x01\x00\x00\x00")
    rt = tmp_path / "rt"; (rt / "bin").mkdir(parents=True); (rt / "bin/cat").write_bytes(b"\xcf\xfa\xed\xfe")
    before = sorted(p.name for p in rt.rglob("*"))
    out = tmp_path / "out"
    assert S.main(["--profile", "stage-a-beacon", "--inventory", str(inv), "--trustcache", str(tc),
                   "--beacon-root-tree", str(rt), "--out-dir", str(out), "--tag", "T"]) == 0
    ov = out / "overlay"
    pl = plistlib.load(open(ov / S.BEACON_PLIST, "rb"))
    assert pl["ProgramArguments"][0] == "/bin/cat" and pl["StandardOutPath"] == "/dev/console"
    assert (ov / S.BEACON_MARK).read_text() == "Y35A-BEACON launchd-alive T\n"
    assert (ov / S.TC_REL).read_bytes() == tc.read_bytes()
    assert oct((ov / "private/var/tmp").stat().st_mode & 0o7777) == "0o1777"
    assert not (ov / S.DSC).exists()  # shared cache referenced, never copied
    wh = json.load(open(out / "whiteouts.json"))
    assert f"{S.LD}/com.apple.CommCenter.plist" in wh["remove_from_stock"]
    assert sorted(p.name for p in rt.rglob("*")) == before
    with pytest.raises(SystemExit):
        S.main(["--profile", "stage-a-beacon", "--inventory", str(inv), "--trustcache", str(tc),
                "--beacon-root-tree", str(rt), "--out-dir", str(out)])


def test_dry_run_writes_nothing(tmp_path):
    inv = tmp_path / "inv.json"; inv.write_text(json.dumps(INV))
    assert S.main(["--profile", "stage-b-springboard", "--inventory", str(inv), "--dry-run"]) == 0
    assert sorted(os.listdir(tmp_path)) == ["inv.json"]


@pytest.mark.skipif(not REAL_INV.exists(), reason="real 16G102 inventory absent")
def test_real_inventory():
    inv = json.load(open(REAL_INV))
    a = S.plan(inv, "stage-a-beacon", True, "t"); b = S.plan(inv, "stage-b-springboard", True, "t")
    assert a["launchdaemons_total"] == 322 and a["missing_stock"] == [] and b["missing_stock"] == []
    for must in ("com.apple.backboardd.plist", "com.apple.SpringBoard.plist", "com.apple.assertiond.plist"):
        assert must in b["enabled"]
    assert "com.apple.CommCenter.plist" in b["quarantined"]
    assert len(a["enabled"]) < len(b["enabled"])


# --- W6-4: --fstab-root-dev / --jetsam-profile ---

def _add(m, path):
    hits = [x for x in m["adds"] if x["path"] == path]
    assert len(hits) == 1, hits
    return hits[0]


def test_fstab_root_dev_plan_apfs_ro_root_only():
    m = S.plan(INV, "stage-b-springboard", True, "t", root_dev="/dev/md0")
    a = _add(m, S.FSTAB_REL)
    assert a["source"] == "generated"
    assert a["content"] == "/dev/md0 / apfs ro 0 1\n" == S.Y35A_FSTAB
    lines = a["content"].splitlines()
    assert len(lines) == 1
    assert "/private/var" not in a["content"] and "hfs" not in a["content"]
    assert not any(x["path"] == S.FSTAB_REL for x in S.plan(INV, "stage-b-springboard", True, "t")["adds"])


@pytest.mark.parametrize("bad", ["md0", "disk0s1", "/dev/", "/dev/md0 / hfs", "/dev/md0\n/dev/disk0s2",
                                 "/dev/../etc", "/dev/disk0s1;rm", "/private/var", ""])
def test_fstab_root_dev_rejects_bad(bad):
    if bad == "":
        m = S.plan(INV, "stage-a-beacon", True, "t", root_dev=bad)
        assert not any(x["path"] == S.FSTAB_REL for x in m["adds"])
        return
    with pytest.raises(ValueError):
        S.plan(INV, "stage-a-beacon", True, "t", root_dev=bad)


def test_jetsam_profile_plan_limits():
    m = S.plan(INV, "stage-b-springboard", True, "t", jetsam_profile="y35a-256mb")
    j = _add(m, S.JETSAM_REL)["jetsam"]
    assert j["com.apple.SpringBoard"] == 96
    assert j["com.apple.backboardd"] == 48
    assert j["com.apple.notifyd"] == 8
    assert all(0 < v <= 256 for v in j.values())
    assert not any(x["path"] == S.JETSAM_REL for x in S.plan(INV, "stage-b-springboard", True, "t")["adds"])


@pytest.mark.parametrize("bad", ["y35a-512mb", "256mb", "Y35A-256MB"])
def test_jetsam_profile_rejects_bad(bad):
    with pytest.raises(ValueError):
        S.plan(INV, "stage-b-springboard", True, "t", jetsam_profile=bad)


def test_jetsam_profile_cli_rejects_bad(tmp_path):
    inv = tmp_path / "inv.json"; inv.write_text(json.dumps(INV))
    with pytest.raises(SystemExit) as e:
        S.main(["--profile", "stage-b-springboard", "--inventory", str(inv), "--dry-run",
                "--jetsam-profile", "y35a-1gb"])
    assert e.value.code != 0


def test_build_writes_fstab_and_jetsam(tmp_path):
    inv = tmp_path / "inv.json"; inv.write_text(json.dumps(INV))
    tc = tmp_path / "tc.bin"; tc.write_bytes(b"\x01\x00\x00\x00")
    out = tmp_path / "out"
    assert S.main(["--profile", "stage-b-springboard", "--inventory", str(inv), "--trustcache", str(tc),
                   "--out-dir", str(out), "--fstab-root-dev", "/dev/md0", "--jetsam-profile", "y35a-256mb"]) == 0
    ov = out / "overlay"
    fst = (ov / S.FSTAB_REL).read_text()
    assert fst == "/dev/md0 / apfs ro 0 1\n" and "/private/var" not in fst
    pl = plistlib.load(open(ov / S.JETSAM_REL, "rb"))
    o = pl["Daemon"]["Override"]
    for k, v in (("com.apple.SpringBoard", 96), ("com.apple.backboardd", 48), ("com.apple.notifyd", 8)):
        assert o[k] == {"ActiveSoftMemoryLimit": v, "InactiveHardMemoryLimit": v}
    man = json.load(open(out / "manifest.json"))
    assert S.FSTAB_REL in man["overlay_sha256"] and S.JETSAM_REL in man["overlay_sha256"]
