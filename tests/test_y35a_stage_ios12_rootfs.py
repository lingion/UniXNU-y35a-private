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
