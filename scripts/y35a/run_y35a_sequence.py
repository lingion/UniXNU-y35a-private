#!/usr/bin/env python3
"""Fail-closed RAM-only Y35A boot + readback sequence runner for lk2nd-msm8916.

Protocol (mirrors exp42 boot/capture evidence):
  1. getvar product == lk2nd-msm8916, unlocked == yes, serialno == --serial
  2. baseline: `oem y35a panic` (must print 'Staged') + `get_staged` (69632 B)
  3. RAM-only `fastboot boot <boot3.img>` (never flash/erase/format)
  4. bounded wait for re-enumeration into lk2nd fastboot (re-verify product)
  5. candidate: `oem y35a panic` + `get_staged`
  6. decode_y35a_page.py --expect-kernel-prefix <prefix> baseline candidate
  7. evidence dir with SHA256SUMS + run.json

Only the commands in ALLOWED_VERBS can ever reach the transport.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import pathlib
import re
import subprocess
import sys
import time

EXPECTED_PRODUCT = 'lk2nd-msm8916'
STAGED_BYTES = 0x11000
ALLOWED_VERBS = {'getvar', 'oem', 'get_staged', 'boot'}
ALLOWED_OEM = {('y35a', 'panic'), ('y35a', 'layout')}
FORBIDDEN_TOKENS = {'flash', 'erase', 'format', 'flashall', 'update',
                    'set_active', 'flashing', 'wipe', 'writeb', 'writel',
                    'writeq', 'writehw', 'writepmic', 'continue', 'reboot',
                    'reboot-bootloader', 'reboot-edl'}
DECODER = pathlib.Path(__file__).with_name('decode_y35a_page.py')


class SafetyError(RuntimeError):
    pass


def check_command(argv):
    if not argv or argv[0] not in ALLOWED_VERBS:
        raise SafetyError('verb not allowed: %r' % (argv[:1],))
    for tok in argv:
        if tok.lower() in FORBIDDEN_TOKENS:
            raise SafetyError('forbidden token %r in %r' % (tok, argv))
    if argv[0] == 'oem' and tuple(argv[1:]) not in ALLOWED_OEM:
        raise SafetyError('oem subcommand not allowed: %r' % (argv,))
    if argv[0] == 'getvar' and len(argv) != 2:
        raise SafetyError('getvar takes exactly one name')
    if argv[0] in ('boot', 'get_staged') and len(argv) != 2:
        raise SafetyError('%s takes exactly one path' % argv[0])


class FastbootTransport:
    """Real transport: shells out to the fastboot CLI with a hard timeout."""

    def __init__(self, serial, fastboot='fastboot', timeout=60):
        self.serial, self.fastboot, self.timeout = serial, fastboot, timeout

    def run(self, argv, timeout=None):
        check_command(argv)
        try:
            p = subprocess.run([self.fastboot, '-s', self.serial, *argv],
                               capture_output=True, text=True,
                               timeout=timeout or self.timeout)
        except subprocess.TimeoutExpired:
            return 124, 'TIMEOUT'
        return p.returncode, (p.stdout or '') + (p.stderr or '')


class MockTransport:
    """Scripted transport for --dry-run and tests. Records every argv."""

    def __init__(self, product=EXPECTED_PRODUCT, unlocked='yes', serial='efff9d92',
                 baseline=b'B' * STAGED_BYTES, candidate=b'C' * STAGED_BYTES,
                 panic_ok=True, offline_polls=1, boot_rc=0):
        self.vars = {'product': product, 'unlocked': unlocked, 'serialno': serial}
        self.pages = [baseline, candidate]
        self.panic_ok, self.offline_polls, self.boot_rc = panic_ok, offline_polls, boot_rc
        self.booted = False
        self.calls = []

    def run(self, argv, timeout=None):
        check_command(argv)
        self.calls.append(list(argv))
        verb = argv[0]
        if verb == 'getvar':
            if self.booted and self.offline_polls > 0:
                self.offline_polls -= 1
                return 1, '< waiting for any device >'
            v = self.vars.get(argv[1])
            return (0, '%s: %s\nFinished.' % (argv[1], v)) if v is not None else (1, 'FAILED')
        if verb == 'oem':
            return (0, "(bootloader) Staged. Use 'fastboot get_staged <file>' to fetch.\nOKAY") \
                if self.panic_ok else (1, 'FAILED (remote: unknown)')
        if verb == 'get_staged':
            page = self.pages.pop(0) if self.pages else b''
            pathlib.Path(argv[1]).write_bytes(page)
            return 0, 'OKAY'
        if verb == 'boot':
            self.booted = True
            return self.boot_rc, 'Sending\nBooting\nOKAY'
        raise SafetyError('unreachable')


def sha256(path):
    return hashlib.sha256(pathlib.Path(path).read_bytes()).hexdigest()


def getvar(t, name):
    rc, out = t.run(['getvar', name], timeout=15)
    if rc != 0:
        return None
    m = re.search(r'^%s:\s*(\S+)' % re.escape(name), out, re.M)
    return m.group(1) if m else None


def gate(t, serial, log):
    product = getvar(t, 'product')
    log('getvar product -> %r' % product)
    if product != EXPECTED_PRODUCT:
        raise SafetyError('product %r != %s (unexpected MSM8916 mode); refusing' % (product, EXPECTED_PRODUCT))
    unlocked = getvar(t, 'unlocked')
    if unlocked != 'yes':
        raise SafetyError('unlocked=%r; refusing' % unlocked)
    sn = getvar(t, 'serialno')
    if sn != serial:
        raise SafetyError('serialno %r != %r; refusing' % (sn, serial))


def stage_page(t, dest, log, tag):
    rc, out = t.run(['oem', 'y35a', 'panic'], timeout=20)
    log('%s oem y35a panic rc=%d' % (tag, rc))
    if rc != 0 or 'Staged' not in out:
        raise SafetyError('%s: oem y35a panic did not stage (stale page risk)' % tag)
    rc, out = t.run(['get_staged', str(dest)], timeout=30)
    size = dest.stat().st_size if dest.exists() else -1
    log('%s get_staged rc=%d size=%d' % (tag, rc, size))
    if rc != 0 or size != STAGED_BYTES:
        raise SafetyError('%s: get_staged rc=%d size=%d != %d' % (tag, rc, size, STAGED_BYTES))


def verify_image(image, prefix):
    data = pathlib.Path(image).read_bytes()
    if data[:8] != b'ANDROID!':
        raise SafetyError('boot image magic is not ANDROID!')
    if not re.fullmatch(r'[0-9a-f]{16}', prefix):
        raise SafetyError('kernel prefix must be 16 lowercase hex chars')
    off = data.find(b'Y35AXNU1')
    if off < 0 or data[off + 8:off + 16].hex() != prefix:
        raise SafetyError('Y35AXNU1 kernel prefix in image does not match --expect-kernel-prefix')
    return hashlib.sha256(data).hexdigest()


def run_sequence(t, args, evidence, log, sleep=time.sleep, decoder=None):
    evidence.mkdir(parents=True, exist_ok=False)
    rec = {'serial': args.serial, 'image': str(args.image), 'persistent_writes': False}
    rec['image_sha256'] = verify_image(args.image, args.expect_kernel_prefix)
    gate(t, args.serial, log)
    base = evidence / 'baseline.bin'
    stage_page(t, base, log, 'baseline')
    rc, out = t.run(['boot', str(args.image)], timeout=120)
    log('boot rc=%d' % rc)
    if rc != 0:
        raise SafetyError('fastboot boot failed rc=%d' % rc)
    deadline = args.window
    waited = 0
    while True:
        sleep(args.poll)
        waited += args.poll
        if getvar(t, 'product') is not None:
            break
        if waited >= deadline:
            raise SafetyError('device did not return to fastboot within %ss (manual cold readback required)' % deadline)
    log('re-enumerated after ~%ss' % waited)
    gate(t, args.serial, log)
    cand = evidence / 'candidate.bin'
    stage_page(t, cand, log, 'candidate')
    dec = decoder or (lambda b, c: subprocess.run(
        [sys.executable, str(DECODER), '--expect-kernel-prefix', args.expect_kernel_prefix, str(b), str(c)],
        capture_output=True, text=True))
    p = dec(base, cand)
    (evidence / 'decode.txt').write_text((p.stdout or '') + (p.stderr or ''))
    rec.update(decoder_rc=p.returncode, baseline_sha256=sha256(base), candidate_sha256=sha256(cand))
    (evidence / 'run.json').write_text(json.dumps(rec, indent=1) + '\n')
    write_sums(evidence)
    if p.returncode != 0:
        raise SafetyError('decoder rejected candidate page rc=%d' % p.returncode)
    return rec


def write_sums(evidence):
    lines = ['%s  %s' % (sha256(f), f.name) for f in sorted(evidence.iterdir())
             if f.is_file() and f.name != 'SHA256SUMS']
    (evidence / 'SHA256SUMS').write_text('\n'.join(lines) + '\n')


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument('--serial', required=True)
    ap.add_argument('--image', required=True, type=pathlib.Path)
    ap.add_argument('--expect-kernel-prefix', required=True)
    ap.add_argument('--evidence', required=True, type=pathlib.Path)
    ap.add_argument('--window', type=float, default=240.0)
    ap.add_argument('--poll', type=float, default=5.0)
    ap.add_argument('--fastboot', default='fastboot')
    ap.add_argument('--dry-run', action='store_true', help='mock transport; touches no device')
    a = ap.parse_args(argv)
    lines = []
    log = lambda m: (lines.append(m), print(m, flush=True))
    t = MockTransport(serial=a.serial) if a.dry_run else FastbootTransport(a.serial, a.fastboot)
    try:
        run_sequence(t, a, a.evidence, log, sleep=(lambda s: None) if a.dry_run else time.sleep,
                     decoder=(lambda b, c: subprocess.CompletedProcess([], 0, 'dry-run: decoder skipped\n', ''))
                     if a.dry_run else None)
        rc = 0
    except (SafetyError, OSError) as e:
        log('FAIL-CLOSED: %s' % e)
        rc = 2
    if a.evidence.is_dir():
        (a.evidence / 'runner.log').write_text('\n'.join(lines) + '\n')
        write_sums(a.evidence)
    return rc


if __name__ == '__main__':
    raise SystemExit(main())
