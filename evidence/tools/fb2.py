#!/usr/bin/env python3
"""Robust fastboot client: drain-then-write, INFO-aware, DATA/OKAY/FAIL."""
import time, usb.core

VID, PID = 0x18d1, 0xd00d
EP_IN, EP_OUT = 0x81, 0x01

def open_dev():
    d = usb.core.find(idVendor=VID, idProduct=PID)
    if d is None:
        raise SystemExit("no fastboot device")
    d.set_configuration()
    drain(d)
    return d

def drain(d, quiet_ms=250):
    n = 0
    idle = 0
    while idle < 2:
        try:
            n += len(d.read(EP_IN, 4096, timeout=quiet_ms))
            idle = 0
        except Exception:
            idle += 1
    return n

def read_resp(d, timeout_ms=8000):
    infos = []
    t0 = time.time()
    while True:
        left = timeout_ms - int((time.time() - t0) * 1000)
        if left <= 0:
            raise TimeoutError("timeout waiting for OKAY/FAIL/DATA")
        pkt = bytes(d.read(EP_IN, 4096, timeout=left))
        if len(pkt) < 4:
            continue
        tag = pkt[:4]
        if tag == b"INFO":
            msg = pkt[4:]
            i = msg.find(b"\x00")
            if i >= 0:
                msg = msg[:i]
            infos.append(msg.decode("latin-1"))
            continue
        if tag in (b"OKAY", b"FAIL", b"DATA"):
            return tag, pkt[4:], infos
        raise RuntimeError(f"bad response {pkt[:60]!r}")

def cmd(d, payload, timeout_ms=8000):
    d.write(EP_OUT, payload, timeout=timeout_ms)
    return read_resp(d, timeout_ms)

def download(d, blob, timeout_ms=120000):
    """lk2nd: one DATA<len> response, then exactly len raw bytes, then OKAY."""
    tag, data, infos = cmd(d, b"download:%08x" % len(blob), timeout_ms)
    if tag != b"DATA":
        return tag, data, infos
    d.write(EP_OUT, blob, timeout=timeout_ms)
    t2, d2, i2 = read_resp(d, timeout_ms)
    return t2, d2, infos + i2

def get_staged(d, path, timeout_ms=180000, chunk=0x10000):
    tag, data, infos = cmd(d, b"upload", timeout_ms)
    if tag != b"DATA":
        return tag, data, infos, 0
    size = int(data[:8], 16)
    got = 0
    with open(path, "wb") as f:
        while got < size:
            want = min(chunk, size - got)
            b = bytes(d.read(EP_IN, want, timeout=timeout_ms))
            f.write(b)
            got += len(b)
    t2, d2, i2 = read_resp(d, timeout_ms)
    return t2, d2, infos + i2, size
