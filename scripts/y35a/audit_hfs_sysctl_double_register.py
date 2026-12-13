#!/usr/bin/env python3
"""Offline audit: hfs_sysctl_register double registration on xnu-4903.

Reproduces the exp40 M1-REGISTER-HANG root cause without touching the
device: parses the frozen CI kernel Mach-O, replays sysctl_register_set
("__sysctl_set") in binary order, then replays the hfs_sysctl_register
constructor-chain walk (reverse __mod_init_func order) with the exact
4903 sysctl_register_oid SLIST pointer semantics (no duplicate check,
OID_AUTO renumber, SLIST_INSERT_AFTER on an already-linked oid).

Usage:
  python3 scripts/y35a/audit_hfs_sysctl_double_register.py --kernel PATH

Exit 0 = audit ran; three-way verdict: ROOT-CAUSE-CONFIRMED when the
walk creates a self-loop and a later scan spins on it; NO-ISSUE when
no double-linked hfs oid exists in the image; SELF-LOOPS-PRESENT when
self-loops exist but no scan hit them before walk end. The exp41 4903
image lands on ROOT-CAUSE-CONFIRMED once the static sysctl_list tail
is included in the walk (erratum 2026-12-14: the ctor-only enumeration
missed walk#9 allocated and mis-landed on SELF-LOOPS-PRESENT). The
kernel image is only read; nm(1) is used for symbol names.
"""
import argparse
import bisect
import struct
import subprocess
import sys


def load(path):
    data = open(path, "rb").read()
    magic = struct.unpack_from("<I", data, 0)[0]
    if magic != 0xFEEDFACF:
        raise SystemExit("not a 64-bit Mach-O: %s" % path)
    ncmds = struct.unpack_from("<I", data, 16)[0]
    off = 32
    sects, segs = [], []
    for _ in range(ncmds):
        cmd, cmdsize = struct.unpack_from("<2I", data, off)
        if cmd == 0x19:  # LC_SEGMENT_64
            vmaddr, vmsize, fileoff, _ = struct.unpack_from("<4Q", data, off + 24)
            segs.append((vmaddr, vmsize, fileoff))
            nsects = struct.unpack_from("<I", data, off + 64)[0]
            so = off + 72
            for _i in range(nsects):
                sn = data[so:so + 16].split(b"\0")[0].decode()
                sg = data[so + 16:so + 32].split(b"\0")[0].decode()
                addr, size = struct.unpack_from("<2Q", data, so + 32)
                offset = struct.unpack_from("<I", data, so + 48)[0]
                sects.append((sg, sn, addr, size, offset))
                so += 80
        off += cmdsize
    return data, sects, segs


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--kernel", required=True)
    args = ap.parse_args()
    data, sects, segs = load(args.kernel)

    out = subprocess.run(["nm", "-n", args.kernel],
                         capture_output=True, text=True, check=True).stdout
    syms = []
    for line in out.splitlines():
        p = line.split()
        if len(p) == 3:
            try:
                a = int(p[0], 16)
            except ValueError:
                continue
            syms.append((a, p[2]))
    syms.sort()
    addrs = [a for a, _ in syms]
    symaddr = dict((n, a) for a, n in syms)

    def name_of(pt):
        i = bisect.bisect_right(addrs, pt) - 1
        if i >= 0 and pt - addrs[i] < 16:
            return syms[i][1]
        return hex(pt)

    def va2off(va):
        for vm, vs, fo in segs:
            if vm <= va < vm + vs:
                return fo + (va - vm)
        raise SystemExit("va not mapped: %x" % va)

    oidcache = {}

    def info(nm):
        if nm not in oidcache:
            o = va2off(symaddr[nm])
            parent, _link, number, kind = struct.unpack_from("<QQii", data, o)
            oidcache[nm] = dict(parent=name_of(parent), number=number, kind=kind)
        return oidcache[nm]

    early = []
    ctors = []
    for sg, sn, addr, size, offset in sects:
        if sn == "__sysctl_set":
            early = [name_of(p) for p in
                     struct.unpack_from("<%dQ" % (size // 8), data, offset)]
        if sn == "__mod_init_func" and sg == "__DATA_CONST":
            ctors = [name_of(c) for c in
                     struct.unpack_from("<%dQ" % (size // 8), data, offset)]
    walk = [c.replace("_hfs_sysctl_register", "_sysctl")
            for c in reversed(ctors) if "hfs_sysctl_register" in c]
    # Erratum 2026-12-14 (58622 signoff 2d92f10f, exp42 pre-condition-1):
    # the walk enumeration missed the static base of sysctl_list. The
    # file-image initializer of _sysctl_list points at a chain node that
    # is linked at build time (allocated: no ctor emitted), and ctor
    # head-inserts prepend to it, so the runtime walk visits the static
    # tail AFTER the reversed ctor order. Follow the static initializer
    # here: node oid pointer @0, next @8 (matches the disassembled
    # ldr x19,[x19,#8] walk step), cycle-guarded, replay semantics of
    # reg() untouched. Compile-face chain on the exp41 image = 8 ctors
    # + 1 static tail = 9 (EV41 ADJUDICATION.md section 2).
    sl_va = symaddr["_sysctl_list"]
    p = struct.unpack_from("<Q", data, va2off(sl_va))[0]
    revaddr = dict((a, n) for n, a in symaddr.items())
    static_tail = []
    seen_chains = set()
    while p and p not in seen_chains:
        seen_chains.add(p)
        oidp, nxtp = struct.unpack_from("<2Q", data, va2off(p))
        nm = revaddr.get(oidp, hex(oidp))
        static_tail.append(nm)
        p = nxtp
    if static_tail:
        print("static sysctl_list tail (file-image initializer): %s" % static_tail)
    walk = walk + static_tail
    hfs_early = [e for e in early if e in walk or "generic_hfs" in e]
    print("__sysctl_set entries: %d (hfs-related: %d)" % (len(early), len(hfs_early)))
    print("hfs_sysctl_register walk order (reverse ctor order):")
    for i, nm in enumerate(walk):
        print("  walk#%d %s" % (i + 1, nm))

    # CTLFLAG_NOAUTO per pinned xnu-4903 bsd/sys/sysctl.h:163 = 0x02000000.
    # Erratum 2026-12-13: first version used 0x00200000 (hit 0 of 1470),
    # so early phase over-registered the 13 NOAUTO oids; fixed below.
    NOAUTO = 0x02000000
    head, nxt = {}, {}
    selfloops = []
    hang = None

    def reg(nm, phase, seq):
        nonlocal hang
        d = info(nm)
        par = d["parent"]
        if d["number"] == -1:  # OID_AUTO: max-scan then assign
            mx, p, seen = 100, head.get(par), set()
            while p:
                if p in seen:
                    hang = (phase, seq, nm, "OID_AUTO max-scan", p)
                    return False
                seen.add(p)
                if info(p)["number"] > mx:
                    mx = info(p)["number"]
                p = nxt.get(p)
            d["number"] = mx + 1
        q, p, seen = None, head.get(par), set()
        while p:
            if p in seen:
                hang = (phase, seq, nm, "insertion scan", p)
                return False
            seen.add(p)
            if d["number"] < info(p)["number"]:
                break
            q, p = p, nxt.get(p)
        if q:
            nxt[nm] = nxt.get(q)
            nxt[q] = nm
        else:
            nxt[nm] = head.get(par)
            head[par] = nm
        if nxt.get(nm) == nm:
            selfloops.append((phase, seq, nm))
            print("SELF-LOOP created: %s %s #%d (SLIST_INSERT_AFTER q==oid)"
                  % (phase, nm, seq))
        return True

    early_registered = 0
    for i, nm in enumerate(early):
        if info(nm)["kind"] & NOAUTO:
            continue
        if not reg(nm, "early", i):
            break
        early_registered += 1
    if hang is None:
        # Erratum 2026-12-13: print the real registered count, not
        # len(early) (set size includes the NOAUTO-skipped entries).
        print("early phase: %d oids registered" % early_registered)
        for i, nm in enumerate(walk):
            if not reg(nm, "walk", i + 1):
                break
            print("walk#%d %s num=%d ok" % (i + 1, nm, info(nm)["number"]))

    if hang:
        phase, seq, nm, stage, loopat = hang
        print("HANG: %s #%d registering %s spins in %s on self-looped oid %s"
              % (phase, seq, nm, stage, loopat))
    if selfloops and hang:
        print("ROOT-CAUSE-CONFIRMED: hfs oids are registered twice "
              "(linker set __sysctl_set at sysctl_early_init + "
              "hfs_sysctl_register constructor-chain walk); 4903 "
              "sysctl_register_oid has no duplicate check and "
              "SLIST_INSERT_AFTER on an already-linked oid creates a "
              "self-loop; a later scan on the same parent list spins "
              "forever inside hfs_sysctl_register.")
    elif not selfloops:
        print("NO-ISSUE: no double-linked hfs oid found in this image")
    else:
        print("SELF-LOOPS-PRESENT but no scan hit them before walk end")
    return 0


if __name__ == "__main__":
    sys.exit(main())