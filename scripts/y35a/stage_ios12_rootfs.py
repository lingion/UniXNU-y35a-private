#!/usr/bin/env python3
"""stage_ios12_rootfs: plan/build Stage-A (launchd beacon) and Stage-B (SpringBoard) iOS 12 16G102 rootfs overlays.

Non-destructive by construction:
  * works from a read-only inventory JSON (inventory of the stock root DMG); the DMG is never written
  * output is an OVERLAY dir (added files + private/var layout + whiteouts.json) plus manifest.json;
    stock files (incl. 1.2GB dyld_shared_cache_arm64) are referenced, never copied
  * --out-dir must not exist; --dry-run writes only the manifest to stdout / --manifest
Profiles:
  stage-a-beacon      essential bring-up daemons only + /bin/cat beacon -> /dev/console + merged TrustCache
  stage-b-springboard essential + UI set; hardware-blocked (SEP/baseband/FairPlay/OTA/biometric/radio) quarantined
"""
from __future__ import annotations

import argparse, hashlib, json, os, plistlib, re, shutil, sys

LD = "System/Library/LaunchDaemons"
QUAR = "System/Library/LaunchDaemons.y35a-quarantine"
BEACON_PLIST = LD + "/com.unixnu.y35a.beacon.plist"
BEACON_MARK = "etc/y35a-launchd-beacon.txt"
TC_REL = "usr/standalone/y35a/merged-16g102-serialized.bin"
DSC = "System/Library/Caches/com.apple.dyld/dyld_shared_cache_arm64"
FSTAB_REL = "private/etc/fstab"
JETSAM_REL = LD + "/com.apple.jetsamproperties.J81.plist"
JETSAM_BOARDS = {"J81": JETSAM_REL, "N61": LD + "/com.apple.jetsamproperties.N61.plist"}
EN0_PLIST = LD + "/com.unixnu.y35a.en0.plist"
EN0_BIN = "/private/var/y35a/y35a_en0_static_ip"
EN0_CTL_DAEMON = "/private/var/y35a/y35a_ctl_daemon_v6_ios"
EN0_STATIC_IP = "192.0.2.2/24"
EN0_WAIT_SECS = "60"
# W6-4: stock 16G102 fstab names /dev/disk0s1 hfs + /dev/disk0s2 hfs; launchd boot task "fstab"
# (mount -vat nonfs, RequireSuccess) shuts down on failure. Y35A root is APFS and /private/var is
# pre-mounted by the kernel (y35a-data-mount), so the staged fstab lists only the root update.
Y35A_FSTAB = "/dev/md0 / apfs ro 0 1\n"
# W6-4: conservative per-daemon limits (MB) for a 256 MB RAM window. -1 = unlimited kept for launchd-critical UI.
JETSAM_256 = {"com.apple.SpringBoard": 96, "com.apple.backboardd": 48, "com.apple.notifyd": 8, "Global": 16}

# Stage-A: minimum for launchd to parse jobs and log to console.
ESSENTIAL = {
    "com.apple.notifyd", "com.apple.syslogd", "com.apple.xpc.smd", "com.apple.cfprefsd.xpc.daemon",
    "com.apple.logd", "com.apple.diagnosticd", "com.apple.distnoted.xpc.daemon",
    "com.apple.mobile.keybagd", "com.apple.MobileFileIntegrity", "com.apple.configd",
}
# Stage-B additions: UI / SpringBoard bring-up.
UI = {
    "com.apple.backboardd", "com.apple.SpringBoard", "com.apple.assertiond", "com.apple.mobile.assertion_agent",
    "com.apple.runningboardd", "com.apple.containermanagerd", "com.apple.lsd", "com.apple.iconservices.iconservicesagent",
    "com.apple.fontservicesd", "com.apple.TextInput.kbd", "com.apple.mediaserverd", "com.apple.UserEventAgent-System",
    "com.apple.thermalmonitord", "com.apple.powerd", "com.apple.mobile.installd", "com.apple.frontboard.systemappservices",
    "com.apple.securityd", "com.apple.trustd", "com.apple.tccd", "com.apple.mobilegestalt.xpc",
}
# Hardware/Apple-service blocked: (class, regex on plist name or program path). Order = precedence.
BLOCKED = [
    ("sep", r"sep|AppleSEP|keystore|AppleCredentialManager|coreauthd|CoreAuthentication|ctkd|seserviced|sepUpdate"),
    ("biometric", r"biometric|mesa|pearl|faceid"),
    ("baseband", r"CommCenter|baseband|DMHelper|wirelessradio|WirelessRadioManager|ptpd|aonsense|cellular|ResetCounter|abm"),
    ("activation_fairplay", r"mobileactivationd|fairplay|lockdownd|adid|akd|PurpleReverseProxy|mobile\.obliteration|absd"),
    ("ota_update", r"OTA|softwareupdate|mobileassetd|MobileAccessoryUpdater|fud|SepUpdateTimer|nsurlsessiond_privileged"),
    ("radio", r"bluetooth|BTServer|BlueTool|wifi|WiFi|nfcd|locationd|nearbyd|sharingd|airtunesd|wirelessproxd|misd|BTLE|rapportd|wcd|companion"),
    ("crash_telemetry", r"ReportCrash|CrashHousekeeping|DumpPanic|DumpBasebandCrash|awdd|aggregated|analyticsd|OTACrashCopier|crash_mover|corecaptured"),
]
RUNTIME_DIRS = [  # (path, mode) created in overlay for writable /private/var tmpfs/HFS layout
    ("private/var/tmp", 0o1777), ("private/var/run", 0o755), ("private/var/log", 0o755), ("private/var/logs", 0o755),
    ("private/var/db", 0o755), ("private/var/mobile", 0o751), ("private/var/mobile/Library", 0o751),
    ("private/var/mobile/Library/Preferences", 0o755), ("private/var/root", 0o750), ("private/var/containers", 0o755),
    ("private/var/preferences", 0o755), ("private/var/folders", 0o755), ("private/var/vm", 0o755),
]


def classify(name: str, job: dict) -> str:
    label = job.get("Label") or name[:-6]
    if label in ESSENTIAL:
        return "essential"
    if label in UI:
        return "ui"
    hay = f"{name} {job.get('Program') or ''}"
    for cls, rx in BLOCKED:
        if re.search(rx, hay, re.I):
            return "blocked:" + cls
    return "other"


def plan(inv: dict, profile: str, keep_other: bool, beacon_tag: str, root_dev: str | None = None,
         jetsam_profile: str | None = None, jetsam_board: str = "J81",
         en0_static_ip_plist: bool = False, en0_plist_exec: str | None = None) -> dict:
    if profile not in ("stage-a-beacon", "stage-b-springboard"):
        raise ValueError(profile)
    jobs = inv["launchdaemons"]
    enabled, quarantined, classes = [], [], {}
    for n in sorted(jobs):
        c = classify(n, jobs[n]); classes[n] = c
        if profile == "stage-a-beacon":
            keep = c == "essential"
        else:
            keep = c in ("essential", "ui") or (c == "other" and keep_other)
        (enabled if keep else quarantined).append(n)
    files = {f[0]: f for f in inv.get("files", [])}
    required = ["sbin/launchd", "usr/lib/dyld", DSC]
    if profile == "stage-b-springboard":
        required += ["usr/libexec/backboardd", "System/Library/CoreServices/SpringBoard.app/SpringBoard"]
    missing = [r for r in required if r not in files] if files else []
    adds = [{"path": TC_REL, "source": "trustcache"}]
    if profile == "stage-a-beacon":
        adds += [{"path": "bin/cat", "source": "beacon-root-tree"},
                 {"path": BEACON_MARK, "source": "generated"}, {"path": BEACON_PLIST, "source": "generated"}]
    if root_dev:
        if not re.fullmatch(r"/dev/[A-Za-z0-9s]+", root_dev):
            raise ValueError(root_dev)
        adds.append({"path": FSTAB_REL, "source": "generated", "content": f"{root_dev} / apfs ro 0 1\n"})
    if jetsam_profile not in (None, "y35a-256mb"):
        raise ValueError(jetsam_profile)
    if jetsam_profile:
        adds.append({"path": JETSAM_BOARDS[jetsam_board], "source": "generated", "kind": "jetsam", "jetsam": dict(JETSAM_256),
                     "note": "overlay replaces stock plist; must be covered by merged TrustCache/ad-hoc policy only if signed path checks it (plists are data, not code)"})
    if en0_static_ip_plist:
        adds.append({"path": EN0_PLIST, "source": "generated", "kind": "en0-plist",
                     "en0_exec_after": en0_plist_exec or EN0_CTL_DAEMON})
    summary = {}
    for c in classes.values():
        summary[c] = summary.get(c, 0) + 1
    return {"schema": 1, "profile": profile, "beacon_tag": beacon_tag if profile == "stage-a-beacon" else None,
            "launchdaemons_total": len(jobs), "class_summary": dict(sorted(summary.items())),
            "classes": classes, "enabled": enabled, "quarantined": quarantined,
            "quarantine_dir": QUAR, "required_stock": required, "missing_stock": missing,
            "referenced_not_copied": [DSC], "runtime_dirs": [[p, oct(m)] for p, m in RUNTIME_DIRS],
            "runtime_symlinks_expected": {k: v for k, v in inv.get("top", {}).items() if isinstance(v, dict) and "link" in v},
            "adds": adds, "stock_dmg_modified": False}


def _sha(p):
    return hashlib.sha256(open(p, "rb").read()).hexdigest()


def build(man: dict, out: str, trustcache: str, beacon_root: str | None) -> dict:
    if os.path.lexists(out):
        raise SystemExit(f"refuse: output exists: {out}")
    ov = os.path.join(out, "overlay")
    os.makedirs(ov)
    for p, m in RUNTIME_DIRS:
        os.makedirs(os.path.join(ov, p), exist_ok=True); os.chmod(os.path.join(ov, p), m)
    hashes = {}
    for a in man["adds"]:
        dst = os.path.join(ov, a["path"]); os.makedirs(os.path.dirname(dst), exist_ok=True)
        if a["source"] == "trustcache":
            shutil.copyfile(trustcache, dst)
        elif a["source"] == "beacon-root-tree":
            src = os.path.join(beacon_root or "", a["path"])
            if not beacon_root or not os.path.isfile(src):
                raise SystemExit(f"refuse: beacon binary missing: {src}")
            shutil.copy2(src, dst)
        elif a["path"] == FSTAB_REL:
            open(dst, "w").write(a["content"])
        elif a.get("kind") == "jetsam":
            ov_d = {k: {"ActiveSoftMemoryLimit": v, "InactiveHardMemoryLimit": v} for k, v in a["jetsam"].items()}
            plistlib.dump({"Version": 4, "Daemon": {"Default": {"Global": {"ExecuteAllowed": 1}}, "Override": ov_d}},
                          open(dst, "wb"), fmt=plistlib.FMT_BINARY)
        elif a.get("kind") == "en0-plist":
            plistlib.dump({"Label": "com.unixnu.y35a.en0",
                           "ProgramArguments": [EN0_BIN, "--iface", "en0", "--ip", EN0_STATIC_IP.split("/")[0],
                                                "--mask", "255.255.255.0", "--wait-secs", EN0_WAIT_SECS,
                                                "--exec", a["en0_exec_after"]],
                           "RunAtLoad": True, "LaunchOnlyOnce": True, "StandardOutPath": "/dev/console",
                           "StandardErrorPath": "/dev/console", "UserName": "root"},
                          open(dst, "wb"), fmt=plistlib.FMT_XML)
        elif a["path"] == BEACON_MARK:
            open(dst, "w").write(f"Y35A-BEACON launchd-alive {man['beacon_tag']}\n")
        elif a["path"] == BEACON_PLIST:
            plistlib.dump({"Label": "com.unixnu.y35a.beacon", "ProgramArguments": ["/bin/cat", "/" + BEACON_MARK],
                           "RunAtLoad": True, "LaunchOnlyOnce": True, "StandardOutPath": "/dev/console",
                           "StandardErrorPath": "/dev/console", "UserName": "root"},
                          open(dst, "wb"), fmt=plistlib.FMT_BINARY)
        hashes[a["path"]] = _sha(dst)
    wh = {"remove_from_stock": [f"{LD}/{n}" for n in man["quarantined"]],
          "relocate_to": QUAR, "note": "apply by moving, never deleting; stock DMG untouched"}
    json.dump(wh, open(os.path.join(out, "whiteouts.json"), "w"), indent=1)
    man = dict(man, overlay_sha256=hashes)
    json.dump(man, open(os.path.join(out, "manifest.json"), "w"), indent=1, sort_keys=True)
    return man


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--profile", required=True, choices=["stage-a-beacon", "stage-b-springboard"])
    ap.add_argument("--inventory", required=True, help="rootfs inventory JSON of the stock root DMG")
    ap.add_argument("--trustcache", help="merged serialized trustcache")
    ap.add_argument("--beacon-root-tree", help="tree providing trustcached /bin/cat (stage-a)")
    ap.add_argument("--out-dir")
    ap.add_argument("--manifest", help="dry-run: write manifest here (refuses overwrite)")
    ap.add_argument("--dry-run", action="store_true")
    ap.add_argument("--quarantine-other", action="store_true", help="stage-b: also quarantine unclassified daemons")
    ap.add_argument("--tag", default="w5-4")
    ap.add_argument("--fstab-root-dev", help="W6-4: stage APFS fstab with this root device (no /private/var line)")
    ap.add_argument("--jetsam-profile", choices=["y35a-256mb"], help="W6-4: conservative 256MB jetsam overrides")
    ap.add_argument("--jetsam-board", choices=["J81", "N61"], default="J81",
                     help="goal1: jetsamproperties plist board id; default J81 is byte-identical to legacy, N61 selects com.apple.jetsamproperties.N61.plist")
    ap.add_argument("--en0-static-ip-plist", action="store_true",
                     help="opt-in: stage com.unixnu.y35a.en0.plist LaunchDaemon for en0 static-IP bring-up "
                          "(default off, byte-identical overlay output)")
    ap.add_argument("--en0-plist-exec", help="override the --exec-after target invoked by the en0 "
                                              "static-IP LaunchDaemon (default: y35a_ctl_daemon_v6_ios)")
    a = ap.parse_args(argv)
    inv = json.load(open(a.inventory))
    man = plan(inv, a.profile, not a.quarantine_other, a.tag, a.fstab_root_dev, a.jetsam_profile, a.jetsam_board,
               a.en0_static_ip_plist, a.en0_plist_exec)
    if man["missing_stock"]:
        print(json.dumps(man["missing_stock"]), file=sys.stderr); return 4
    if a.dry_run:
        txt = json.dumps(man, indent=1, sort_keys=True)
        if a.manifest:
            if os.path.lexists(a.manifest):
                raise SystemExit(f"refuse: output exists: {a.manifest}")
            open(a.manifest, "w").write(txt + "\n")
        print(json.dumps({k: man[k] for k in ("profile", "class_summary")}, indent=1))
        return 0
    if not a.out_dir or not a.trustcache:
        ap.error("--out-dir and --trustcache required unless --dry-run")
    m = build(man, a.out_dir, a.trustcache, a.beacon_root_tree)
    print(json.dumps({"profile": m["profile"], "enabled": len(m["enabled"]), "quarantined": len(m["quarantined"]),
                      "overlay_sha256": m["overlay_sha256"]}, indent=1))
    return 0


if __name__ == "__main__":
    sys.exit(main())
