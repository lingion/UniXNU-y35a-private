#!/usr/bin/env python3
# STAGE2 DRAFT exp43_capture.py: derived from exp42_capture.py sha bc093772c612d98f266c53a253a09334bb07622c9efa607ff4cd61595751b249 (copy-and-reanchor; EXP/binding/transcript/prefix/baseline only). device_run_allowed must stay false; baseline PENDING_PROBE guarded.
"""Y35A exp-42: post-reset capture in a fresh process, then release the lock.

Derived (copy-and-reanchor) from
evidence/device-runs/Y35A-EXP-20261213-41/exp41_capture.py
(frozen mother template sha256
9a21c265ea8e0e3bc2df1e8ec63415d7edd1da6c32b9d38952ff260791a6892a,
shasum measured 2026-12-14 14:54 CST). Mother-line references in comments
cite that frozen object; structural precedent = exp41 run-plan Device
operations 3 (the exp42 run-plan is LANDED-DRAFT/UNBOUND; this script is
an offline draft and refuses to run until the binding is BOUND).
Reanchored to exp42 truth: binding path
evidence/device-runs/Y35A-EXP-20261215-43/exp43-binding.json, experiment
id Y35A-EXP-20261215-43, output/transcript paths under the exp42 EV dir.
Candidate-page generation judgment (inherited from the exp40/exp41
mothers, retry block byte-equal including both registered gate hunks):
the candidate page prefix (binary 8 bytes at 0x10008, packer
little-endian form) must equal the binding kernel_prefix db3d6604aae35aea
(measured from native run 49185493956 kernel.macho, m42 rebind; package
run 49229907388 G3 receipt pending); a foreign-generation page refuses
fail-closed BEFORE the success announcement, mirroring the
decode_command_template --expect-kernel-prefix discipline at capture
time. The pre-rebind exp42 prefix (retired 49174127143 generation) is a
forbidden value (binding prefix_derivation.forbidden_values) and appears
nowhere in this script.
Retry protocol (180s open, up to 3 attempts, 10s spacing, 69632-byte
page requirement), entry-time lock admission (run==EXP + ledger records
this generation as ended=PENDING + boot_consumed lock_started generation
gate), the condition-3 POST-writeback admission (bound true + dra false +
this run's boot_consumed record) and the finally-block generation-guarded
lock release are kept identical to the mother template.
"""
import fcntl
import hashlib
import re
import json
import os
import pathlib
import sys
import time

WORKTREE = pathlib.Path("/Users/lingion_k/unixnu-ci-package-worktree")
TOOLS = WORKTREE / "evidence/tools"
EXP = "Y35A-EXP-20261215-43"
EV = WORKTREE / "evidence/device-runs" / EXP
BINDING = EV / "exp43-binding.json"
OUT = EV / "captures"
T0 = time.time()



# exp43 DRAFT GUARD (stage2 S1-exp43-land): baseline whitelist is PENDING_PROBE.
# The exp42 candidate page has not been frozen in-repo by a double read-only
# staging probe; until binding.baseline_status != "PENDING_PROBE" and
# baseline_allowed is a non-empty list of 64-hex shas, this script refuses.
BASELINE_STATUS_PENDING = "PENDING_PROBE"


def verify_baseline_not_pending(b):
    if b.get("baseline_status") == BASELINE_STATUS_PENDING:
        raise SystemExit("baseline PENDING_PROBE; refusing to run")
    allowed = b.get("baseline_allowed")
    if not isinstance(allowed, list) or not allowed or not all(
            isinstance(x, str) and re.fullmatch(r"[0-9a-f]{64}", x) for x in allowed):
        raise SystemExit("baseline_allowed not a frozen sha list; refusing to run")

def log(msg):
    print("%8.2fs %s" % (time.time() - T0, msg), flush=True)


def verify_bound(b):
    verify_baseline_not_pending(b)
    if b["experiment_id"] != EXP:
        raise SystemExit("binding experiment_id %r != %r" % (b["experiment_id"], EXP))
    if b.get("bound") is not True:
        raise SystemExit("binding not BOUND (CI evidence missing); refusing to run")
    # condition-3 batch (58622 READY condition three): boot's
    # exactly-once close writes device_run_allowed=false back
    # atomically; capture must assert the POST-writeback state, never
    # the pre-boot lifted state. Accept: bound true + dra false +
    # this run's boot_consumed record (ruling order 2 key shape:
    # run_id/wall/boot_sent/result; result is recorded honestly, NOT
    # an admission precondition). Reject: dra still true (writeback
    # missing, double-boot window) or no boot_consumed record
    # (capture before boot).
    if b.get("device_run_allowed") is not False:
        raise SystemExit(
            "device_run_allowed not written back to false (writeback missing "
            "or double-boot window); refusing to run")
    consumed = b.get("boot_consumed")
    if not isinstance(consumed, dict) or consumed.get("run_id") != EXP:
        raise SystemExit(
            "boot_consumed record absent or foreign (boot must precede "
            "capture in this run); refusing to run")
    if b.get("authorization") is None:
        raise SystemExit("authorization not registered; refusing to run")


def verify_external_tools(root, b):
    tools = b.get("external_tools") or {}
    for required in ("fb2.py", "usb_watch.py"):
        if required not in tools:
            raise SystemExit("external_tools missing required entry: %s; refusing" % required)
    for name, entry in sorted(tools.items()):
        if entry["path"] != "evidence/tools/" + name:
            raise SystemExit("external tool %s path %r deviates from the in-repo copy; refusing" % (
                name, entry["path"]))
        path = pathlib.Path(root) / entry["path"]
        if not path.exists():
            raise SystemExit("external tool missing: %s" % path)
        actual = hashlib.sha256(path.read_bytes()).hexdigest()
        if actual != entry["sha256"]:
            raise SystemExit("external tool %s sha %s != pin %s; dependency changed, refusing" % (
                name, actual, entry["sha256"]))


def verify_entry_scripts(root, b):
    # storage audit item 4: shared contract with exp43_boot.py, both entry
    # scripts' own bytes pinned in the binding, verified before device use
    entries = b.get("entry_scripts") or {}
    for required in ("exp43_boot.py", "exp43_capture.py"):
        if required not in entries:
            raise SystemExit("entry_scripts missing required entry: %s; refusing" % required)
    # closed set (lock hardening batch): exactly the two entry scripts, an
    # extra key even with a real file and a matching hash is refused.
    # exp41 reanchor: the exp41 binding carries a template_pins
    # metadata key inside entry_scripts (mother binding shape had
    # only the two flat entries); it is excluded from the closed
    # set, any other extra key still refuses.
    if set(entries) - {"template_pins"} != {"exp43_boot.py", "exp43_capture.py"}:
        raise SystemExit("entry_scripts must contain exactly the two entry scripts; refusing")
    for name, entry in sorted(entries.items()):
        if name == "template_pins":
            continue
        if entry["path"] != "evidence/device-runs/" + EXP + "/" + name:
            raise SystemExit("entry script %s path %r deviates from the in-repo copy; refusing" % (
                name, entry["path"]))
        path = pathlib.Path(root) / entry["path"]
        if not path.exists():
            raise SystemExit("entry script missing: %s" % path)
        actual = hashlib.sha256(path.read_bytes()).hexdigest()
        if actual != entry["sha256"]:
            raise SystemExit("entry script %s sha %s != pin %s; refusing" % (
                name, actual, entry["sha256"]))


def _claim_quarantine(lock):
    # residual-window fix batch (847e5f claim 2): the pid-only quarantine
    # name let os.replace silently overwrite a pre-planted file (evidence
    # destruction on a NORMAL release). Claim the destination with
    # O_CREAT|O_EXCL under a pid+random name first: an occupied candidate
    # is refused, never overwritten; exhaustion leaves the lock in place.
    for _ in range(16):
        candidate = lock.with_name(".device.lock.release-%d-%s" % (
            os.getpid(), os.urandom(4).hex()))
        try:
            fd = os.open(str(candidate),
                         os.O_CREAT | os.O_EXCL | os.O_WRONLY, 0o644)
        except FileExistsError:
            continue
        os.close(fd)
        return candidate
    raise SystemExit("no free quarantine name after 16 attempts; lock left in place")


def _locked_ledger(ledger_path):
    # residual-window fix batch (847e5f claim 1, S4 reversal): the ledger
    # read-check-to-write window is hittable. Hold an exclusive advisory
    # flock on a STABLE sidecar (the ledger itself is replaced by
    # write_text, so a lock on its inode excludes nobody) across the whole
    # section. Honest residual: a writer that ignores the advisory lock
    # can still race; protocol participants take the same sidecar lock.
    fd = os.open(str(ledger_path) + ".lock",
                 os.O_CREAT | os.O_RDWR, 0o644)
    fcntl.flock(fd, fcntl.LOCK_EX)
    return fd


def _safe_close(fd):
    # five-window fix batch (item six): a close fault inside cleanup must
    # never replace the original exception chain; the fd is already closed
    # by the failing call in the injected shape, and a genuine close error
    # here is logged, never raised.
    try:
        os.close(fd)
    except Exception as exc:
        log("cleanup close failed: %r" % (exc,))


def _restore_foreign_quarantine(lock, quarantine, ledger, where, emit):
    # selective-residual fix batch (N12 windows, symmetric with boot):
    # restore a quarantined FOREIGN inode only when its ledger record is
    # still live. A read fault fails closed -- copy kept in quarantine,
    # canonical left empty, never a default restore of a possibly
    # completed generation. The sidecar flock is held from the liveness
    # read THROUGH the link, and the ledger is re-read immediately before
    # the link so a completion landing inside the window is still observed
    # (the advisory-ignoring writer residual shrinks to the read-to-link
    # instruction gap; protocol participants are excluded by the flock).
    foreign_text = None
    try:
        rfd = os.open(str(quarantine), os.O_RDONLY)
        try:
            foreign_text = os.read(rfd, 65536).decode("utf-8")
        finally:
            _safe_close(rfd)
    except Exception as read_exc:
        emit("foreign copy read failed (%r); failed closed, copy kept at %s"
             % (read_exc, quarantine))
        return
    if not foreign_text:
        emit("foreign copy empty; failed closed, copy kept at %s" % quarantine)
        return
    lfd = _locked_ledger(ledger)
    try:
        def completed_now():
            cur = (ledger.read_text(encoding="utf-8")
                   if ledger.exists() else "")
            if cur.startswith(foreign_text):
                tail = cur[len(foreign_text):]
                return (tail.startswith("ended=")
                        and not tail.startswith("ended=PENDING"))
            return False

        completed = completed_now()
        if not completed:
            # re-read immediately before the link: a writer completing
            # between the first read and here must still be observed
            completed = completed_now()
        if completed:
            emit("foreign generation already completed; leftover "
                 "lock kept in quarantine at %s" % quarantine)
            return
        try:
            os.link(str(quarantine), str(lock))
        except FileExistsError:
            emit("lock replaced during %s; newer generation "
                 "left in place (foreign copy kept at %s)" % (where, quarantine))
        else:
            # residual-gaps fix batch (17415 report 322f59e8, probe
            # d45f8ec3, symmetric with boot): a non-cooperating writer can
            # complete the generation AFTER the last completed_now returned
            # PENDING, inside the link instruction itself (the sidecar
            # flock excludes protocol participants only). Re-check
            # completion inside the STILL-HELD flock after the link; a
            # completed generation is undone (identity-guarded: only the
            # inode we just linked is removed) and the copy stays in
            # quarantine.
            if completed_now():
                try:
                    st_c = os.stat(str(lock))
                    st_q = os.stat(str(quarantine))
                    if (st_c.st_ino == st_q.st_ino
                            and st_c.st_dev == st_q.st_dev):
                        os.remove(str(lock))
                        emit("foreign generation completed inside the %s "
                             "restore link window; link undone, copy kept "
                             "in quarantine at %s" % (where, quarantine))
                    else:
                        emit("foreign generation completed inside the %s "
                             "restore link window but canonical holds a "
                             "different inode; failed closed, both kept "
                             "(copy at %s)" % (where, quarantine))
                except Exception as undo_exc:
                    emit("restore link undo failed (%r); failed closed, "
                         "copy kept at %s" % (undo_exc, quarantine))
                return
            try:
                os.remove(str(quarantine))
            except FileNotFoundError:
                pass
            emit("lock replaced during %s; newer generation left in place" % where)
    finally:
        _safe_close(lfd)


def open_with_retry(fb2, timeout_s=180):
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
    b = json.loads(BINDING.read_text())
    verify_bound(b)
    verify_external_tools(WORKTREE, b)
    verify_entry_scripts(WORKTREE, b)
    # capture only ever runs after a boot that left .device.lock behind;
    # without the lock this process would steal a concurrent runner's lock
    # in its finally block (incident 2026-12-12 01:08 CST, audit item 1)
    lock_path = WORKTREE / ".device.lock"
    if not lock_path.exists():
        raise SystemExit(".device.lock absent: capture must follow a boot in this worktree; refusing")
    # generation token (storage audit P1-2): remember the lock text observed
    # at entry; the finally block may only remove this same generation, so a
    # lock replaced by another runner mid-capture survives
    lock_generation = lock_path.read_text()
    # lock hardening P1 (storage audit residual): existence alone is not
    # admission. Parse run= and require this experiment, then require the
    # boot ledger to record exactly this generation as ended=PENDING; a
    # foreign-experiment, stale or replaced lock refuses before device use
    fields = dict(line.split("=", 1)
                  for line in lock_generation.splitlines() if "=" in line)
    if fields.get("run") != EXP:
        raise SystemExit(".device.lock run=%r != %r; foreign lock, refusing" % (
            fields.get("run"), EXP))
    ledger_path = EV / "device-lock.txt"
    if not ledger_path.exists():
        raise SystemExit("boot ledger device-lock.txt absent; refusing")
    if ledger_path.read_text() != lock_generation + "ended=PENDING\n":
        raise SystemExit(
            "boot ledger does not record this lock generation as ended=PENDING "
            "(stale or replaced lock); refusing")
    # ruling order 4 (five-correction 67.180): the boot_consumed record
    # must belong to THIS lock generation, not merely this experiment.
    # lock_started is the same-source started= token boot parsed from
    # its own lock_text; a stale same-EXP record from an earlier boot
    # generation refuses here before any device access.
    consumed = b.get("boot_consumed") or {}
    if consumed.get("lock_started") != fields.get("started"):
        raise SystemExit(
            "boot_consumed generation does not match this lock generation "
            "(stale or foreign boot record); refusing to run")
    sys.path.insert(0, str(TOOLS))
    sys.modules.pop("fb2", None)
    import fb2

    OUT.mkdir(parents=True, exist_ok=True)
    transcript = (EV / "exp43-capture-transcript.txt").open("w")

    normal_return = False

    def out(msg):
        nonlocal normal_return
        # five-window fix batch (family A): the success path announces the
        # candidate digest immediately before its return; flag it here so
        # the finally cleanup can re-raise a ledger-close fault on a normal
        # return. The retry block itself stays byte-equal to the frozen
        # exp30b mother template (contract test), so the flag lives in out().
        if msg.startswith("candidate sha256="):
            normal_return = True
        log(msg)
        transcript.write("%8.2fs %s\n" % (time.time() - T0, msg))
        transcript.flush()

    try:
        d = open_with_retry(fb2)
        for attempt in range(1, 4):
            tag, data, infos = fb2.cmd(d, b"oem y35a panic", 30000)
            out("attempt %d panic -> %s %r %s" % (attempt, tag.decode(), data[:80], infos))
            cand_path = OUT / "candidate-page.bin"
            tag, data, infos, size = fb2.get_staged(d, str(cand_path), 180000)
            out("attempt %d upload -> %s %r size=%d" % (attempt, tag.decode(), infos, size))
            # exp40 contract addition over the mother (OKAY gate): a
            # non-OKAY terminal tag on a full-size residual page must
            # take the retry path, never the success announcement
            if tag != b"OKAY":
                out("capture rejected: tag=%r size=%d, retrying" % (tag, size))
                time.sleep(10)
                continue
            if size == 69632:
                raw = cand_path.read_bytes()
                digest = hashlib.sha256(raw).hexdigest()
                prefix = raw[0x10008:0x10010].hex()
                # exp40 contract addition over the mother: the
                # candidate page generation must equal the binding
                # kernel_prefix (decode_command_template
                # --expect-kernel-prefix discipline mechanized at
                # capture time); a foreign-generation page refuses
                # fail-closed before the success announcement
                if prefix != b["kernel_prefix"]:
                    raise SystemExit(
                        "candidate page prefix %s != binding kernel_prefix %s; refusing"
                        % (prefix, b["kernel_prefix"]))
                out("candidate sha256=%s prefix=%s" % (digest, prefix))
                return
            out("size %d != 69632, retrying" % size)
            time.sleep(10)
        raise SystemExit("no valid capture after 3 attempts")
    finally:
        lock = WORKTREE / ".device.lock"
        if lock.exists():
            # release hardening v2 (58622 eight-item spec, quarantine route)
            # + residual-window fix batch (847e5f two claims, independently
            # reproduced 2026-12-12 05:11 CST): rename the canonical entry
            # to an O_EXCL-claimed pid+random quarantine name FIRST, then
            # decide identity on the quarantined inode. Only our own
            # generation is removed; a swapped-in foreign inode is restored
            # with os.link. Every disappearance is guarded so the original
            # exception chain survives. The ended ledger is written only
            # when the on-disk ledger still records this generation as
            # ended=PENDING, with the whole read-check-to-write section
            # under the sidecar flock (_locked_ledger). Honest residuals
            # (registered, not hidden): a ledger writer ignoring the
            # advisory lock can still race the section; the canonical path
            # is briefly empty during quarantine (a concurrent O_EXCL
            # create can succeed there); a foreign restore losing to such
            # a create leaves the quarantine file behind.
            fd = None
            try:
                fd = os.open(str(lock), os.O_RDONLY)
            except FileNotFoundError:
                out("lock vanished before release open; left to its owner")
            if fd is not None:
                try:
                    st_fd = os.fstat(fd)
                    text = os.read(fd, 65536).decode("utf-8")
                    if text != lock_generation:
                        out("lock generation changed; foreign lock left in place")
                    else:
                        quarantine = _claim_quarantine(lock)
                        try:
                            os.replace(str(lock), str(quarantine))
                        except FileNotFoundError:
                            out("lock vanished before quarantine; nothing removed")
                        else:
                            st_q = os.stat(str(quarantine))
                            # five-window fix batch (item two): a path stat
                            # is stale the instant it returns; re-open the
                            # path and fstat the fd, refuse the removal on
                            # any mismatch so a swapped-in replacement inode
                            # is never deleted as "ours". Honest residual:
                            # a writer swapping the path between this fd
                            # re-check and the removal can still race.
                            qfd = os.open(str(quarantine), os.O_RDONLY)
                            try:
                                st_open = os.fstat(qfd)
                            finally:
                                _safe_close(qfd)
                            if (st_open.st_ino != st_q.st_ino
                                    or st_open.st_dev != st_q.st_dev):
                                out("quarantine path swapped after identity stat; "
                                    "removal refused, copy kept at %s" % quarantine)
                            elif (st_q.st_ino == st_fd.st_ino
                                    and st_q.st_dev == st_fd.st_dev):
                                try:
                                    os.remove(str(quarantine))
                                except FileNotFoundError:
                                    out("quarantined lock already gone; nothing removed")
                                else:
                                    out("lock removed")
                                    ledger = EV / "device-lock.txt"
                                    lfd = _locked_ledger(ledger)
                                    try:
                                        current = (ledger.read_text(encoding="utf-8")
                                                   if ledger.exists() else "")
                                        if current == text + "ended=PENDING\n":
                                            ledger.write_text(
                                                text + "ended=%s\n" % time.strftime(
                                                    "%Y-%m-%dT%H:%M:%SZ", time.gmtime()))
                                        else:
                                            out("ledger no longer records this generation "
                                                "as PENDING; left in place")
                                    finally:
                                        _safe_close(lfd)
                            else:
                                # a replace-type writer swapped a foreign
                                # inode in before the quarantine. Selective-
                                # residual fix batch (N12 windows, shared
                                # helper with boot): restore only a LIVE
                                # generation; a foreign-copy read fault fails
                                # closed instead of defaulting to restore;
                                # the sidecar flock is held through the link
                                # and the ledger re-read immediately before
                                # it, so a completion landing inside the
                                # window is still observed.
                                _restore_foreign_quarantine(
                                    lock, quarantine, EV / "device-lock.txt",
                                    "release", out)
                except Exception as cleanup_exc:
                    # the original exception chain must survive any cleanup
                    # fault (same guard shape as boot's abort cleanup)
                    out("release cleanup failed: %r" % (cleanup_exc,))
                    if normal_return:
                        # five-window fix batch (family A): on the SUCCESS
                        # return path a cleanup fault must surface, never a
                        # clean-looking return with a permanent PENDING
                        # ledger. sys.exc_info() is already cleared inside
                        # finally during a return, so the explicit flag is
                        # the only reliable discriminator.
                        raise
                finally:
                    _safe_close(fd)
        transcript.close()


if __name__ == "__main__":
    main()