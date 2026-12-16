#!/usr/bin/env python3
"""diagnostic_launchd_beacon: opt-in exp45+ wrapper for the Y35A diagnostic RAMDisk.

Copies an unpacked root-tree to a NEW output dir (source is never touched) and adds:
  /etc/y35a-launchd-beacon.txt                           marker text
  /System/Library/LaunchDaemons/com.unixnu.y35a.beacon.plist
      RunAtLoad /bin/cat <marker>  -> StandardOutPath /dev/console

Zero-risk properties:
  * only already-trustcached binary used (/bin/cat), no new Mach-O, trustcache unchanged
  * no file of the input tree modified or removed (contract-tested)
  * default off: exp43/exp44 frozen packages do not call this
Serial evidence: "Y35A-BEACON launchd-alive <tag>" on console => launchd parsed
LaunchDaemons and spawned a job; absence after kernel "BSD root" line => launchd/dyld stall.
"""
import argparse, hashlib, json, os, plistlib, shutil, sys

PLIST_REL = "System/Library/LaunchDaemons/com.unixnu.y35a.beacon.plist"
MARK_REL = "etc/y35a-launchd-beacon.txt"
CAT = "/bin/cat"


def build(src, dst, tag):
    if os.path.exists(dst):
        raise SystemExit(f"refuse: output exists: {dst}")
    if not os.path.isfile(os.path.join(src, CAT.lstrip("/"))):
        raise SystemExit(f"refuse: {CAT} missing in source tree")
    shutil.copytree(src, dst, symlinks=True)
    for rel in (PLIST_REL, MARK_REL):
        if os.path.lexists(os.path.join(dst, rel)):
            raise SystemExit(f"refuse: would overwrite {rel}")
    os.makedirs(os.path.join(dst, os.path.dirname(PLIST_REL)), exist_ok=True)
    marker = f"Y35A-BEACON launchd-alive {tag}\n"
    with open(os.path.join(dst, MARK_REL), "w") as f:
        f.write(marker)
    plist = {
        "Label": "com.unixnu.y35a.beacon",
        "ProgramArguments": [CAT, "/" + MARK_REL],
        "RunAtLoad": True,
        "LaunchOnlyOnce": True,
        "StandardOutPath": "/dev/console",
        "StandardErrorPath": "/dev/console",
        "UserName": "root",
    }
    with open(os.path.join(dst, PLIST_REL), "wb") as f:
        plistlib.dump(plist, f, fmt=plistlib.FMT_BINARY)
    return {"tag": tag, "added": [PLIST_REL, MARK_REL], "marker": marker.strip(),
            "plist_sha256": hashlib.sha256(open(os.path.join(dst, PLIST_REL), "rb").read()).hexdigest()}


def main(argv=None):
    ap = argparse.ArgumentParser()
    ap.add_argument("--root-tree", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--tag", default="exp45")
    a = ap.parse_args(argv)
    print(json.dumps(build(a.root_tree, a.out, a.tag), indent=1))
    return 0


if __name__ == "__main__":
    sys.exit(main())
