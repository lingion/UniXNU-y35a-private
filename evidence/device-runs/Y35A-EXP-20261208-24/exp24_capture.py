#!/usr/bin/env python3
"""Y35A exp-24: post-reset capture in a fresh process, then release the device lock."""
import hashlib
import os
import pathlib
import sys
import time

sys.path.insert(0, "/private/tmp/unixnu-offline-audits/tools")
import fb2

WORKTREE = pathlib.Path("/Users/lingion_k/unixnu-ci-package-worktree")
EXP = "Y35A-EXP-20261207-24"
OUT = WORKTREE / "evidence/device-runs" / EXP / "captures"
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
    transcript = (WORKTREE / "evidence/device-runs" / EXP / "exp24-capture-transcript.txt").open("w")

    def out(msg):
        log(msg)
        transcript.write("%8.2fs %s\n" % (time.time() - T0, msg))
        transcript.flush()

    try:
        d = open_with_retry()
        for attempt in range(1, 4):
            tag, data, infos = fb2.cmd(d, b"oem y35a panic", 30000)
            out("attempt %d oem y35a panic -> %s %r %s" % (attempt, tag.decode(), data[:80], infos))
            tag, data, infos, size = fb2.get_staged(d, str(OUT / "candidate-page.bin"), 180000)
            out("attempt %d get_staged -> %s %r size=%d" % (attempt, tag.decode(), infos, size))
            if size == 69632:
                digest = hashlib.sha256((OUT / "candidate-page.bin").read_bytes()).hexdigest()
                out("candidate page size=%d sha256=%s" % (size, digest))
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
            (WORKTREE / "evidence/device-runs" / EXP / "device-lock.txt").write_text(
                text + "ended=%s\n" % time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()))
        transcript.close()


if __name__ == "__main__":
    main()
