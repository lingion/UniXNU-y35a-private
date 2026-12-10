#!/usr/bin/env python3
"""Y35A exp-31: post-reset capture in a fresh process, then release the device lock.

Derived from evidence/device-runs/Y35A-EXP-20261209-30/exp30_capture.py.
Only the experiment id and transcript file name differ; retry protocol
(180s open, up to 3 attempts, 10s spacing, 69632-byte requirement) and the
finally-block lock release are kept identical to exp-30.
"""
import hashlib
import os
import pathlib
import sys
import time

sys.path.insert(0, "/private/tmp/unixnu-offline-audits/tools")
import fb2

WORKTREE = pathlib.Path("/Users/lingion_k/unixnu-ci-package-worktree")
EXP = "Y35A-EXP-20261210-31"
EV = WORKTREE / "evidence/device-runs" / EXP
OUT = EV / "captures"
T0 = time.time()


def log(msg):
    print("%8.2fs %s" % (time.time() - T0, msg), flush=True)


def open_with_retry(timeout_s=180):
    deadline = time.time() + timeout_s
    while time.time() < deadline:
        try:
            d = fb2.open_dev()
            log("device opened")
            return d
        except BaseException as exc:
            log("open failed: %r" % (exc,))
            time.sleep(2)
    raise SystemExit("no fastboot device within %ds" % timeout_s)


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    transcript = (EV / "exp31-capture-transcript.txt").open("w")

    def out(msg):
        log(msg)
        transcript.write("%8.2fs %s\n" % (time.time() - T0, msg))
        transcript.flush()

    try:
        d = open_with_retry()
        for attempt in range(1, 4):
            tag, data, infos = fb2.cmd(d, b"oem y35a panic", 30000)
            out("attempt %d panic -> %s %r %s" % (attempt, tag.decode(), data[:80], infos))
            cand_path = OUT / "candidate-page.bin"
            tag, data, infos, size = fb2.get_staged(d, str(cand_path), 180000)
            out("attempt %d upload -> %s %r size=%d" % (attempt, tag.decode(), infos, size))
            if size == 69632:
                raw = cand_path.read_bytes()
                digest = hashlib.sha256(raw).hexdigest()
                prefix = raw[0x10008:0x10010].hex()
                out("candidate sha256=%s prefix=%s" % (digest, prefix))
                return
            out("size %d != 69632, retrying" % size)
            time.sleep(10)
        raise SystemExit("no valid capture after 3 attempts")
    finally:
        lock = WORKTREE / ".device.lock"
        if lock.exists():
            text = lock.read_text()
            os.remove(lock)
            out("lock removed")
            (EV / "device-lock.txt").write_text(
                text + "ended=%s\n" % time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()))
        transcript.close()


if __name__ == "__main__":
    main()