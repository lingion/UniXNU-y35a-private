#!/usr/bin/env python3
"""Y35A exp-31: one G0-checked RAM-only boot. Leaves .device.lock for the capture step.

Derived from evidence/device-runs/Y35A-EXP-20261209-30/exp30_boot.py.
Contract notes (exp-31, standing user approval 2026-12-10):
  - binding is exp31-binding.json; refuses to run unless binding["bound"] is true
    (flipped only after CI evidence fills the binding and the run plan is BOUND).
  - baseline reuses the exp-30 candidate page from disk (captured 2026-12-10T02:03:31Z)
    (sha-checked against baseline_allowed); the pre-boot device read must match
    that page byte-for-byte, proving no foreign boot happened in between.
  - everything else (G0, single download+boot, 27s watchdog, lock protocol)
    is kept identical to exp-30.
"""
import hashlib
import json
import os
import pathlib
import subprocess
import sys
import time

sys.path.insert(0, "/private/tmp/unixnu-offline-audits/tools")
import fb2

WORKTREE = pathlib.Path("/Users/lingion_k/unixnu-ci-package-worktree")
ALT_LOCK = pathlib.Path("/Volumes/Mobile/unixnu-research/UniXNU-y35a/.device.lock")
EXP = "Y35A-EXP-20261210-31"
EV = WORKTREE / "evidence/device-runs" / EXP
BINDING = EV / "exp31-binding.json"
BASELINE_SRC = WORKTREE / "evidence/device-runs/Y35A-EXP-20261209-30/captures/candidate-page.bin"
BOOT_WATCHDOG_S = 27
T0 = time.time()


def log(msg):
    print("%8.2fs %s" % (time.time() - T0, msg), flush=True)


def main():
    b = json.loads(BINDING.read_text())
    if b["experiment_id"] != EXP:
        raise SystemExit("binding experiment_id %r != %r" % (b["experiment_id"], EXP))
    if b.get("bound") is not True:
        raise SystemExit("binding not BOUND (CI evidence missing); refusing to run")
    img = pathlib.Path(b["img"])
    kernel = pathlib.Path(b["kernel"])
    allowed = set(b["baseline_allowed"])
    caps = EV / "captures"
    caps.mkdir(parents=True, exist_ok=True)
    transcript = (EV / "exp31-run-transcript.txt").open("w")

    def out(msg):
        log(msg)
        transcript.write("%8.2fs %s\n" % (time.time() - T0, msg))
        transcript.flush()

    blob = img.read_bytes()
    digest = hashlib.sha256(blob).hexdigest()
    out("image %s size=%d sha256=%s" % (img, len(blob), digest))
    if len(blob) != b["img_size"] or digest != b["img_sha"]:
        raise SystemExit("image mismatch: size=%d sha=%s" % (len(blob), digest))

    km_sha = hashlib.sha256(kernel.read_bytes()).hexdigest()
    if km_sha != b["kernel_sha"]:
        raise SystemExit("kernel.macho sha %s != %s" % (km_sha, b["kernel_sha"]))
    off = blob.find(b"Y35AXNU1")
    if off < 0:
        raise SystemExit("Y35AXNU1 magic missing in boot3.img")
    prefix = blob[off + 8 : off + 16].hex()
    if prefix != b["kernel_prefix"]:
        raise SystemExit("embedded kernel prefix %s != %s" % (prefix, b["kernel_prefix"]))
    out("kernel_prefix=%s verified in boot3.img@0x%x" % (prefix, off))

    baseline_bytes = BASELINE_SRC.read_bytes()
    baseline_sha = hashlib.sha256(baseline_bytes).hexdigest()
    if len(baseline_bytes) != 69632 or baseline_sha not in allowed:
        raise SystemExit("stored exp-30 baseline invalid: size=%d sha=%s" % (
            len(baseline_bytes), baseline_sha))
    (caps / "baseline-page.bin").write_bytes(baseline_bytes)
    out("baseline reused from exp-30 candidate page sha256=%s" % baseline_sha)

    if ALT_LOCK.exists():
        raise SystemExit("external lock exists: %s" % ALT_LOCK)
    lock = WORKTREE / ".device.lock"
    if lock.exists():
        raise SystemExit(".device.lock exists, refusing to run: %s" % lock.read_text())

    lock_text = "run=%s\nstarted=%s\nhost=%s\npid=%d\n" % (
        EXP, time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()),
        os.uname().nodename, os.getpid(),
    )
    lock.write_text(lock_text)
    (EV / "device-lock.txt").write_text(lock_text + "ended=PENDING\n")
    out("lock created %s" % lock)

    boot_sent = False
    try:
        d = fb2.open_dev()
        out("device opened (pre-boot)")
        expected = {
            "product": b"lk2nd-msm8916",
            "version": b"0.5",
            "unlocked": b"yes",
            "secure": b"no",
            "serialno": b"efff9d92",
        }
        for name in ("product", "version", "unlocked", "secure", "max-download-size", "serialno"):
            tag, data, infos = fb2.cmd(d, ("getvar:%s" % name).encode())
            out("getvar:%s -> %s %r %s" % (name, tag.decode(), data[:80], infos))
            if tag != b"OKAY":
                raise SystemExit("getvar:%s failed" % name)
            if name in expected and data != expected[name]:
                raise SystemExit("getvar:%s=%r != %r" % (name, data, expected[name]))
            if name == "max-download-size" and int(data.decode(), 0) < len(blob):
                raise SystemExit("max-download-size %r < %d" % (data, len(blob)))

        for payload in (b"oem y35a layout", b"oem help"):
            tag, data, infos = fb2.cmd(d, payload)
            out("%s -> %s %r %s" % (payload.decode(), tag.decode(), data[:160], infos))

        tag, data, infos = fb2.cmd(d, b"oem y35a panic", 30000)
        out("baseline oem y35a panic -> %s %r %s" % (tag.decode(), data[:80], infos))
        check_path = caps / "pre-boot-page-check.bin"
        tag, data, infos, size = fb2.get_staged(d, str(check_path), 180000)
        out("baseline get_staged -> %s %r size=%d" % (tag.decode(), infos, size))
        if tag != b"OKAY" or size != 69632:
            raise SystemExit("baseline invalid: tag=%r size=%d" % (tag, size))
        bd = hashlib.sha256(check_path.read_bytes()).hexdigest()
        out("pre-boot device page sha256=%s" % bd)
        if bd != baseline_sha:
            raise SystemExit("device page %s != stored exp-30 baseline %s" % (bd, baseline_sha))
        out("baseline accepted (device matches exp-30 candidate page)")

        watch_err = (EV / "usb-watch-stderr.log").open("w")
        subprocess.Popen(
            ["python3", "/private/tmp/unixnu-offline-audits/tools/usb_watch.py",
             str(EV / "usb-watch.log"), "240"],
            stdout=subprocess.DEVNULL,
            stderr=watch_err,
            start_new_session=True,
        )
        out("usb_watch started (240s)")

        t0 = time.time()
        tag, data, infos = fb2.download(d, blob, 300000)
        out("download -> %s %r elapsed_s=%.1f" % (tag.decode(), data[:80], time.time() - t0))
        if tag != b"OKAY":
            raise SystemExit("download failed")

        t1 = time.time()
        bt, bdata, bi = fb2.cmd(d, b"boot", 30000)
        out("boot -> %s %r elapsed_s=%.1f wall=%s" % (
            bt.decode(), bdata[:80], time.time() - t1,
            time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime())))
        if bt != b"OKAY":
            raise SystemExit("boot command failed")
        boot_sent = True

        try:
            d.dispose_resources()
        except Exception:
            pass

        time.sleep(2)
        deadline = t1 + BOOT_WATCHDOG_S
        while time.time() < deadline:
            try:
                d2 = fb2.open_dev()
                d2.dispose_resources()
                out("device re-enumerated within %ds watchdog; boot step done" % BOOT_WATCHDOG_S)
                break
            except SystemExit:
                time.sleep(1)
        else:
            out("watchdog %ds reached without re-enumeration (capture will wait separately)" % BOOT_WATCHDOG_S)

        out("boot step finished; capture must run as a separate process")
    except BaseException:
        if not boot_sent and lock.exists():
            os.remove(lock)
            (EV / "device-lock.txt").write_text(
                lock_text + "ended=%s\naborted=pre-boot\n" % time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()))
            out("aborted before boot; lock removed")
        raise
    finally:
        transcript.close()


if __name__ == "__main__":
    main()