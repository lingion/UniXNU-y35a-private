#!/usr/bin/env python3
"""Y35A exp-25: one G0-checked RAM-only boot. Leaves .device.lock for capture."""
import hashlib
import json
import os
import pathlib
import subprocess
import sys
import time

sys.path.insert(0, "/private/tmp/unixnu-offline-audits/tools")
import fb2

HERE = pathlib.Path(__file__).resolve().parent
WORKTREE = pathlib.Path("/Users/lingion_k/unixnu-ci-package-worktree")
EXP = "Y35A-EXP-20261208-25"
T0 = time.time()
BOOT_WATCHDOG_S = 27


def log(message):
    print("%8.2fs %s" % (time.time() - T0, message), flush=True)


def main():
    binding = json.loads((HERE / "exp25-binding.json").read_text())
    image = pathlib.Path(binding["img"])
    event_root = WORKTREE / "evidence/device-runs" / EXP
    captures = event_root / "captures"
    captures.mkdir(parents=True, exist_ok=True)
    transcript_path = event_root / "exp25-run-transcript.txt"

    blob = image.read_bytes()
    digest = hashlib.sha256(blob).hexdigest()
    if digest != binding["img_sha"] or len(blob) != binding["img_size"]:
        raise SystemExit("image binding mismatch: %s %d" % (digest, len(blob)))

    lock = WORKTREE / ".device.lock"
    if lock.exists():
        raise SystemExit(".device.lock already exists: %s" % lock.read_text())
    event_root.mkdir(parents=True, exist_ok=True)
    transcript = transcript_path.open("w")

    def record(message):
        text = "%8.2fs %s\n" % (time.time() - T0, message)
        log(message)
        transcript.write(text)
        transcript.flush()

    lock.write_text(
        "run=%s\nstarted=%s\nhost=%s\npid=%d\n"
        % (
            EXP,
            time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()),
            os.uname().nodename,
            os.getpid(),
        )
    )
    record("lock created %s" % lock)
    (event_root / "device-lock.txt").write_text(lock.read_text() + "ended=PENDING\n")

    usb_log = event_root / "usb-watch.log"
    usb_stderr = event_root / "usb-watch-stderr.log"
    watcher = subprocess.Popen(
        [
            sys.executable,
            "/private/tmp/unixnu-offline-audits/tools/usb_watch.py",
            str(usb_log),
            "240",
        ],
        stdout=usb_stderr.open("w"),
        stderr=subprocess.STDOUT,
    )
    record("usb-watch started pid=%d" % watcher.pid)
    time.sleep(2)

    device = fb2.open_dev()
    record("device opened")
    for name in ("product", "version", "unlocked", "secure", "max-download-size", "serialno"):
        tag, data, infos = fb2.cmd(device, ("getvar:%s" % name).encode())
        record("getvar:%s -> %s %r %s" % (name, tag.decode(), data[:120], infos))
    if tag != b"OKAY":
        raise SystemExit("G0 getvar failed")

    expected = {
        "product": b"lk2nd-msm8916",
        "version": b"0.5",
        "unlocked": b"yes",
        "secure": b"no",
        "serialno": b"efff9d92",
    }
    for name in ("product", "version", "unlocked", "secure", "serialno"):
        tag, data, _ = fb2.cmd(device, ("getvar:%s" % name).encode())
        if tag != b"OKAY" or data != expected[name]:
            raise SystemExit("G0 mismatch %s=%r" % (name, data))

    tag, data, infos = fb2.cmd(device, ("getvar:max-download-size").encode())
    max_size = int(data.strip(), 16)
    record("max-download-size parsed=%d" % max_size)
    if max_size < len(blob):
        raise SystemExit("max download size too small")

    for payload in (b"oem y35a layout", b"oem help"):
        tag, data, infos = fb2.cmd(device, payload)
        record("%s -> %s %r %s" % (payload.decode(), tag.decode(), data[:180], infos))
        if tag != b"OKAY":
            raise SystemExit("G0 OEM command failed: %s" % payload)

    tag, data, infos = fb2.cmd(device, b"oem y35a panic", 30000)
    record("baseline panic -> %s %r %s" % (tag.decode(), data[:100], infos))
    if tag != b"OKAY":
        raise SystemExit("baseline panic failed")
    _, _, _, size = fb2.get_staged(device, str(captures / "baseline-page.bin"), 180000)
    baseline_blob = (captures / "baseline-page.bin").read_bytes()
    baseline_digest = hashlib.sha256(baseline_blob).hexdigest()
    record("baseline size=%d sha256=%s" % (size, baseline_digest))
    if size != 69632 or len(baseline_blob) != 69632 or baseline_digest not in binding["baseline_allowed"]:
        raise SystemExit("baseline page rejected")

    started = time.time()
    tag, data, infos = fb2.download(device, blob, 300000)
    record("download -> %s %r elapsed_s=%.1f" % (tag.decode(), data[:100], time.time() - started))
    for info in infos[-5:]:
        record("INFO %s" % info)
    if tag != b"OKAY":
        raise SystemExit("download failed")

    tag, data, infos = fb2.cmd(device, b"boot", 30000)
    record(
        "boot -> %s %r wall=%s"
        % (tag.decode(), data[:100], time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()))
    )
    if tag != b"OKAY":
        raise SystemExit("boot command failed")
    record("boot accepted; watchdog starts")
    try:
        watcher.wait(timeout=BOOT_WATCHDOG_S)
        record("usb-watch exited rc=%s" % watcher.returncode)
    except subprocess.TimeoutExpired:
        record("27s boot watchdog fired; continuing to independent capture")
    except BaseException as exc:
        record("watchdog note %r" % exc)
    finally:
        if watcher.poll() is None:
            watcher.terminate()
            try:
                watcher.wait(timeout=3)
            except subprocess.TimeoutExpired:
                watcher.kill()
                watcher.wait()
            record("usb-watch terminated early")
    record("boot process finished; lock remains for exp25_capture.py")
    transcript.close()


if __name__ == "__main__":
    main()
