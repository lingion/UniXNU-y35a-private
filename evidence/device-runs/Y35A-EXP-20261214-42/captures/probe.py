#!/usr/bin/env python3
"""exp42 pre-condition-4 read-only staging probe: oem y35a panic + upload x2.
Derived from exp41 P4 probe (protocol identical); whitelist re-adjudication
for exp42 baseline_allowed. Measured values only, no pre-filled expectation.
No download, no boot, no flash, no oem debug readq. Evidence to scratch dir.
Protocol sequence copied from exp40_boot.py pre-boot section (lines 501-536).
"""
import sys, time, hashlib, json
from pathlib import Path
sys.path.insert(0, "/Users/lingion_k/unixnu-ci-package-worktree/evidence/tools")
import fb2

OUT = Path("/Users/lingion_k/unixnu-offline-scratch/exp42-pre4-probe")
log = []
def out(m):
    line = "%s %s" % (time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()), m)
    log.append(line)
    print(line, flush=True)

EXPECTED = {
    "product": b"lk2nd-msm8916",
    "version": b"0.5",
    "unlocked": b"yes",
    "secure": b"no",
    "serialno": b"efff9d92",
}

def probe(d, idx):
    tag, data, infos = fb2.cmd(d, b"oem y35a panic", 30000)
    out("probe%d oem y35a panic -> %s %r %s" % (idx, tag.decode(), data[:80], infos))
    if tag != b"OKAY":
        raise SystemExit("probe%d panic cmd FAIL: %r" % (idx, data[:80]))
    panic_tag = tag.decode()
    p = OUT / ("probe%d-page.bin" % idx)
    tag, data, infos, size = fb2.get_staged(d, str(p), 180000)
    out("probe%d get_staged -> %s %r size=%d" % (idx, tag.decode(), infos, size))
    if tag != b"OKAY" or size != 69632:
        raise SystemExit("probe%d invalid: tag=%r size=%d" % (idx, tag, size))
    b = p.read_bytes()
    sha = hashlib.sha256(b).hexdigest()
    out("probe%d page sha256=%s header=%r" % (idx, sha, b[:8]))
    return sha, b, panic_tag

d = fb2.open_dev()
out("device opened (read-only probe)")
try:
    for name in ("product", "version", "unlocked", "secure", "serialno"):
        tag, data, infos = fb2.cmd(d, ("getvar:%s" % name).encode())
        out("getvar:%s -> %s %r" % (name, tag.decode(), data[:80]))
        if tag != b"OKAY" or data != EXPECTED[name]:
            raise SystemExit("getvar:%s=%r != %r" % (name, data, EXPECTED[name]))
    s1, b1, t1 = probe(d, 1)
    time.sleep(2)
    s2, b2, t2 = probe(d, 2)
    verdict = {
        "probe1_sha256": s1,
        "probe2_sha256": s2,
        "byte_equal": b1 == b2,
        "probe1_panic_tag": t1,
        "probe2_panic_tag": t2,
        "page_size": len(b1),
    }
    out("verdict " + json.dumps(verdict))
    (OUT / "verdict.json").write_text(json.dumps(verdict, indent=2) + "\n")
finally:
    try:
        d.reset()
    except Exception:
        pass
    (OUT / "probe-transcript.txt").write_text("\n".join(log) + "\n")
