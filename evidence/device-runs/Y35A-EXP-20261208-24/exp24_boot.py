#!/usr/bin/env python3
"""Y35A exp-24: one G0-checked RAM-only boot with usb-watch. Leaves .device.lock for capture."""
import hashlib
import json
import os
import pathlib
import subprocess
import sys
import time

sys.path.insert(0, "/private/tmp/unixnu-offline-audits/tools")
import fb2

BINDING = pathlib.Path("/private/tmp/exp24-binding.json")
WORKTREE = pathlib.Path("/Users/lingion_k/unixnu-ci-package-worktree")
EXP = "Y35A-EXP-20261207-24"
T0 = time.time()


def log(msg):
    print("%8.2fs %s" % (time.time() - T0, msg), flush=True)


def main():
    b = json.loads(BINDING.read_text())
    img = pathlib.Path(b["img"])
    img_sha = b["img_sha"]
    allowed = set(b["baseline_allowed"])
    ev = WORKTREE / "evidence/device-runs" / EXP
    caps = ev / "captures"
    caps.mkdir(parents=True, exist_ok=True)
    transcript = (ev / "exp24-run-transcript.txt").open("w")

    def out(msg):
        log(msg)
        transcript.write("%8.2fs %s\n" % (time.time() - T0, msg))
        transcript.flush()

    blob = img.read_bytes()
    digest = hashlib.sha256(blob).hexdigest()
    out("image %s size=%d sha256=%s" % (img, len(blob), digest))
    if digest != img_sha:
        raise SystemExit("image sha256 %s != bound %s" % (digest, img_sha))
    if len(blob) != b["img_size"]:
        raise SystemExit("image size %d != bound %d" % (len(blob), b["img_size"]))

    lock = WORKTREE / ".device.lock"
    if lock.exists():
        raise SystemExit(".device.lock exists, refusing to run: %s" % lock.read_text())
    lock.write_text("run=%s\nstarted=%s\nhost=%s\npid=%d\n" % (
        EXP, time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()),
        os.uname().nodename, os.getpid()))
    out("lock created %s" % lock)
    (ev / "device-lock.txt").write_text(lock.read_text() + "ended=PENDING\n")

    watch = subprocess.Popen(
        [sys.executable, "/private/tmp/unixnu-offline-audits/tools/usb_watch.py",
         str(ev / "usb-watch.log"), "240"],
        stdout=(ev / "usb-watch-stderr.log").open("w"), stderr=subprocess.STDOUT)
    out("usb-watch started pid=%d" % watch.pid)
    time.sleep(2)

    d = fb2.open_dev()
    out("device opened (pre-boot)")
    for name in ("product", "version", "unlocked", "secure", "max-download-size", "serialno"):
        tag, data, infos = fb2.cmd(d, ("getvar:%s" % name).encode())
        out("getvar:%s -> %s %r %s" % (name, tag.decode(), data[:80], infos))
    for payload in (b"oem y35a layout", b"oem help"):
        tag, data, infos = fb2.cmd(d, payload)
        out("%s -> %s %r %s" % (payload.decode(), tag.decode(), data[:160], infos))

    tag, data, infos = fb2.cmd(d, b"oem y35a panic", 30000)
    out("baseline oem y35a panic -> %s %r %s" % (tag.decode(), data[:80], infos))
    tag, data, infos, size = fb2.get_staged(d, str(caps / "baseline-page.bin"), 180000)
    out("baseline get_staged -> %s %r size=%d" % (tag.decode(), infos, size))
    if size != 69632:
        raise SystemExit("baseline size %d != 69632" % size)
    bd = hashlib.sha256((caps / "baseline-page.bin").read_bytes()).hexdigest()
    out("baseline page sha256=%s" % bd)
    if bd not in allowed:
        raise SystemExit("baseline %s not permitted" % bd)
    out("baseline accepted")

    t0 = time.time()
    tag, data, infos = fb2.download(d, blob, 300000)
    out("download -> %s %r elapsed_s=%.1f" % (tag.decode(), data[:80], time.time() - t0))
    for i in infos[-5:]:
        out("INFO %s" % i)
    if tag != b"OKAY":
        raise SystemExit("download failed")
    t1 = time.time()
    bt, bdata, bi = fb2.cmd(d, b"boot", 30000)
    out("boot -> %s %r wall=%s" % (bt.decode(), bdata[:80],
        time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime())))
    if bt != b"OKAY":
        raise SystemExit("boot command failed")
    # The device detaches as soon as boot starts, so there is nothing to
    # release here. exp-23 called a non-existent fb2 helper and logged a
    # spurious AttributeError; that call is intentionally gone.
    out("boot accepted; device expected to detach and re-enumerate")
    try:
        watch.wait(timeout=300)
        out("usb-watch exited rc=%s" % watch.returncode)
    except BaseException as exc:
        out("usb-watch wait note: %r" % (exc,))
    out("boot step finished; capture must run as a separate process")
    transcript.close()


if __name__ == "__main__":
    main()
