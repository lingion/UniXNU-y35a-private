#!/usr/bin/env python3
"""Y35A exp-25: fresh-process page capture, then release the device lock."""
import hashlib
import os
import pathlib
import sys
import time

sys.path.insert(0, "/private/tmp/unixnu-offline-audits/tools")
import fb2

WORKTREE = pathlib.Path("/Users/lingion_k/unixnu-ci-package-worktree")
EXP = "Y35A-EXP-20261208-25"
ROOT = WORKTREE / "evidence/device-runs" / EXP
CAPTURES = ROOT / "captures"
T0 = time.time()


def log(message):
    print("%8.2fs %s" % (time.time() - T0, message), flush=True)


def open_with_retry(timeout_s=180):
    deadline = time.time() + timeout_s
    while time.time() < deadline:
        try:
            device = fb2.open_dev()
            log("device opened")
            return device
        except BaseException as exc:
            log("open failed: %r" % exc)
            time.sleep(2)
    raise SystemExit("no fastboot device within %ds" % timeout_s)


def main():
    CAPTURES.mkdir(parents=True, exist_ok=True)
    transcript = (ROOT / "exp25-capture-transcript.txt").open("w")

    def record(message):
        text = "%8.2fs %s\n" % (time.time() - T0, message)
        log(message)
        transcript.write(text)
        transcript.flush()

    try:
        device = open_with_retry()
        for attempt in range(1, 4):
            tag, data, infos = fb2.cmd(device, b"oem y35a panic", 30000)
            record("attempt %d panic -> %s %r %s" % (attempt, tag.decode(), data[:100], infos))
            if tag != b"OKAY":
                time.sleep(10)
                continue
            tag, data, infos, size = fb2.get_staged(
                device, str(CAPTURES / "candidate-page.bin"), 180000
            )
            record("attempt %d upload -> %s %r size=%d" % (attempt, tag.decode(), infos, size))
            candidate = (CAPTURES / "candidate-page.bin").read_bytes()
            if size == 69632 and len(candidate) == 69632:
                digest = hashlib.sha256(candidate).hexdigest()
                record("candidate sha256=%s" % digest)
                return
            time.sleep(10)
        raise SystemExit("no valid candidate capture after three attempts")
    finally:
        lock = WORKTREE / ".device.lock"
        if lock.exists():
            text = lock.read_text()
            os.remove(lock)
            record("lock removed")
            (ROOT / "device-lock.txt").write_text(
                text + "ended=%s\n" % time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime())
            )
        transcript.close()


if __name__ == "__main__":
    main()
