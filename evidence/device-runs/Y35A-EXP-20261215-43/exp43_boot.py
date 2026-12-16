#!/usr/bin/env python3
# STAGE2 DRAFT exp43_boot.py: derived from exp42_boot.py sha 968d5345d3523eb32c3022c1131e1087a134ed18ab2f92ad2763287ac682e984 (copy-and-reanchor; EXP/binding/transcript/prefix/baseline only). device_run_allowed must stay false; baseline PENDING_PROBE guarded.
"""Y35A exp-42: one G0-checked RAM-only boot. Leaves .device.lock for capture.

Derived (copy-and-reanchor) from
evidence/device-runs/Y35A-EXP-20261213-41/exp41_boot.py
(frozen mother template sha256
93b8b114e4ee39a88f5dbcdc303a7d36d9357bc16b88754f6f420e1c2a33dea4,
shasum measured 2026-12-14 14:54 CST). Mother-line references in comments
cite that frozen object; structural precedent = exp41 run-plan Device
operations 1 + Rulings (the exp42 run-plan is LANDED-DRAFT/UNBOUND; this
script is an offline draft and refuses to run until the binding is BOUND
and device_run_allowed is lifted by the orchestrator).
Reanchored to exp42 truth (exp43-binding.json, package run 49229907388
via ci-pin/exp42-9de27909, G3 backfill pending; all package pins are
explicit PENDING placeholders in the binding until the G3 receipt
procedure lands measured values, and this script refuses on unset keys):
  - binding: evidence/device-runs/Y35A-EXP-20261215-43/exp43-binding.json;
  - kernel_prefix measured value db3d6604aae35aea (native run 49185493956
    head 9de27909 kernel sha 7566d8da..., m42 rebind; Y35AXNU1 magic
    @0xa68, binary 8-byte prefix @0xa70, packer little-endian form; the
    boot3.img/kernel/boot-args package-member shas are PENDING until G3);
  - boot args C string "-v serial=3 cpus=1 debug=0x8 rd=md0" frozen from
    the exp40/exp41 line (NUL-delimited anchoring unchanged; the exp42
    boot-args.bin page sha is a G3 backfill pin);
  - baseline freshness source: baseline_allowed whitelist single entry =
    exp41 candidate page 55c11b52... (pre-condition-4 double read-only
    staging probe measured byte_equal, captures/baseline-decision.json;
    the last real boot on this device line was exp41 2026-12-14 03:58 CST.
    Any page outside the whitelist still refuses, foreign-boot protection
    unchanged).
All value-bearing pins are read from the binding at run time; the values
above are the measured backfill record, never hardcoded fallbacks. The
pre-rebind exp42 prefix (retired 49174127143 generation) is a forbidden
value here (binding prefix_derivation.forbidden_values); it appears
nowhere in this script.
Inherited unchanged from the mother (all lock-hardening batches included):
G0 identity checks, single download+boot (boot_sent set BEFORE the boot
request goes out), 27s watchdog, O_CREAT|O_EXCL atomic lock creation,
sidecar-flock ledger protocol, quarantine-route cleanup with inode
identity guards, generation-guarded abort release, RAM-only boot with
zero persistent device writes, condition-3 atomic dra writeback on both
paths (five-correction ruling 67.180 orders 1/2/4).
Forbidden (exp40 run-plan clause, inherited verbatim in force): flash,
erase, GPT writes, RPMB, eFuse, relock, adb data writes, a second boot,
automatic boot retry, `oem debug readq >= 0xa0000000`, modifying or
deleting backups/LKG/ledgers.
"""
import fcntl
import hashlib
import re
import json
import os
import pathlib
import subprocess
import sys
import time

WORKTREE = pathlib.Path("/Users/lingion_k/unixnu-ci-package-worktree")
TOOLS = WORKTREE / "evidence/tools"
ALT_LOCK = pathlib.Path("/Volumes/Mobile/unixnu-research/UniXNU-y35a/.device.lock")
EXP = "Y35A-EXP-20261215-43"
EV = WORKTREE / "evidence/device-runs" / EXP
BINDING = EV / "exp43-binding.json"
BASELINE_SRC = WORKTREE / "evidence/device-runs/Y35A-EXP-20261214-42/captures/candidate-page.bin"
BOOT_WATCHDOG_S = 27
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
    if b.get("device_run_allowed") is not True:
        raise SystemExit("device_run_allowed not lifted; refusing to run")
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
    # storage audit item 4: the entry scripts' own bytes are part of the
    # closure (mother exp40_boot.py:97-125); both scripts verify both
    # pins before any device access, refusing on drift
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


def verify_boot_args(unpacked_dir, b):
    want_sha = b.get("boot_args_sha256")
    want_bytes = b.get("boot_args_expected_bytes")
    if not want_sha or not want_bytes:
        raise SystemExit("binding boot_args keys unset (experiment package missing); refusing to run")
    path = pathlib.Path(unpacked_dir) / "boot-args.bin"
    if not path.exists():
        raise SystemExit("boot-args.bin missing: %s" % path)
    raw = path.read_bytes()
    actual = hashlib.sha256(raw).hexdigest()
    if actual != want_sha:
        raise SystemExit("boot-args.bin sha %s != %s; refusing to boot" % (actual, want_sha))
    if not isinstance(want_bytes, str):
        raise SystemExit("boot_args_expected_bytes must be a string; refusing to boot")
    if "\x00" in want_bytes:
        raise SystemExit("boot_args_expected_bytes contains embedded NUL; refusing to boot")
    # NUL-delimited C-string anchoring: a loose substring would accept a
    # cpus=12 superstring or a trailing second cpus=2 assignment (audit 3)
    expected = b"\x00" + want_bytes.encode("utf-8") + b"\x00"
    if expected not in raw:
        raise SystemExit("expected boot-args bytes absent from boot-args.bin (cpus=1/no self-ipi premise broken)")


def _claim_quarantine(lock):
    # residual-window fix batch (847e5f claim 2, same shape as capture):
    # the pid-only quarantine name let os.replace silently overwrite a
    # pre-planted file. Claim the destination with O_CREAT|O_EXCL under a
    # pid+random name first: an occupied candidate is refused, never
    # overwritten; exhaustion leaves the lock in place.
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
    # residual-window fix batch (847e5f claim 1, S4 reversal, same shape
    # as capture): hold an exclusive advisory flock on a STABLE sidecar
    # (the ledger itself is replaced by write_text, so a lock on its inode
    # excludes nobody) across the whole read-check-to-write section.
    # Honest residual: a writer that ignores the advisory lock can still
    # race; protocol participants take the same sidecar lock.
    fd = os.open(str(ledger_path) + ".lock",
                 os.O_CREAT | os.O_RDWR, 0o644)
    fcntl.flock(fd, fcntl.LOCK_EX)
    return fd


def _safe_close(fd):
    # five-window fix batch (item six, same shape as capture): a close
    # fault inside cleanup must never replace the original exception chain.
    try:
        os.close(fd)
    except Exception as exc:
        log("cleanup close failed: %r" % (exc,))


def _restore_foreign_quarantine(lock, quarantine, ledger, where, emit,
                                held_lfd=None):
    # selective-residual fix batch (N12 windows, symmetric with capture):
    # restore a quarantined FOREIGN inode only when its ledger record is
    # still live. A read fault fails closed -- copy kept in quarantine,
    # canonical left empty, never a default restore of a possibly
    # completed generation. The sidecar flock is held from the liveness
    # read THROUGH the link, and the ledger is re-read immediately before
    # the link so a completion landing inside the window is still observed
    # (the advisory-ignoring writer residual shrinks to the read-to-link
    # instruction gap; protocol participants are excluded by the flock).
    # held_lfd: the initial-stage cleanup already holds the sidecar flock
    # on its own fd; flock on a SECOND fd would block even in this same
    # process, so the caller's fd is reused and left open for its finally.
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
    lfd = _locked_ledger(ledger) if held_lfd is None else held_lfd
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
            # d45f8ec3): a non-cooperating writer can complete the
            # generation AFTER the last completed_now returned PENDING,
            # inside the link instruction itself (the sidecar flock
            # excludes protocol participants only). Re-check completion
            # inside the STILL-HELD flock after the link; a completed
            # generation is undone (identity-guarded: only the inode we
            # just linked is removed) and the copy stays in quarantine.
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
        if held_lfd is None:
            _safe_close(lfd)


def _writeback_dra_false(binding_path, run_id, emit, result,
                         lock_started, fail_closed=True):
    # condition-3 batch (58622 READY condition three, run-plan :137;
    # five-correction ruling 67.180 orders 1/2/4): atomic fail-safe dra
    # writeback. Read the full binding json, change exactly two keys
    # (device_run_allowed=false + boot_consumed record; authorization
    # and every other key stay untouched), land the new bytes through a
    # same-directory temp file + fsync + os.replace so the old binding
    # is never half-written. boot_consumed key shape per ruling order 2:
    # run_id/wall/boot_sent(always true, the record only lands after the
    # send)/result tri-state OKAY|FAIL|UNKNOWN, plus lock_started (order
    # 4 generation token, same-source started= value from lock_text).
    # A fault anywhere in read/write/replace: writeback-failure.txt
    # evidence (exception repr + wall + run) and a fail-closed log line
    # on BOTH paths; on the success-close path (fail_closed=True) a
    # nonzero SystemExit chained from the fault; on the post-boot
    # exception path (fail_closed=False, order 1) return False so the
    # caller bare re-raises the ORIGINAL exception (type preserved).
    # The old binding stays byte-intact by replace atomicity. Temp
    # cleanup failure only logs, never changes the outcome.
    path = pathlib.Path(binding_path)
    tmp = None
    try:
        data = json.loads(path.read_text(encoding="utf-8"))
        data["device_run_allowed"] = False
        data["boot_consumed"] = {
            "run_id": run_id,
            "wall": time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()),
            "boot_sent": True,
            "result": result,
            "lock_started": lock_started,
        }
        tmp = path.with_name(path.name + ".writeback-%d-%s.tmp" % (
            os.getpid(), os.urandom(4).hex()))
        try:
            with open(str(tmp), "w", encoding="utf-8") as f:
                json.dump(data, f, ensure_ascii=False, indent=2)
                f.write("\n")
                f.flush()
                os.fsync(f.fileno())
            os.replace(str(tmp), str(path))
        finally:
            try:
                os.remove(str(tmp))
            except FileNotFoundError:
                pass
            except Exception as cleanup_exc:
                log("writeback temp cleanup failed: %r" % (cleanup_exc,))
        emit("dra writeback landed: device_run_allowed=false, "
             "boot_consumed run_id=%s result=%s" % (run_id, result))
        return True
    except Exception as exc:
        wall = time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime())
        evidence = EV / "writeback-failure.txt"
        try:
            evidence.write_text(
                "run=%s\nwall=%s\nresult=%r\nerror=%r\n"
                % (run_id, wall, result, exc), encoding="utf-8")
        except Exception as ev_exc:
            log("writeback-failure.txt evidence write failed: %r" % (ev_exc,))
        emit("dra writeback FAILED (%r); fail-closed: "
             "old binding left intact, evidence at %s" % (exc, evidence))
        if not fail_closed:
            # ruling order 1: post-boot exception path -- evidence and
            # log landed; the caller bare re-raises the original fault
            return False
        raise SystemExit(
            "dra writeback failed; fail-closed, see writeback-failure.txt") from exc


def main():
    b = json.loads(BINDING.read_text())
    verify_bound(b)
    verify_external_tools(WORKTREE, b)
    verify_entry_scripts(WORKTREE, b)
    sys.path.insert(0, str(TOOLS))
    sys.modules.pop("fb2", None)
    import fb2

    if not b.get("img") or not b.get("kernel"):
        raise SystemExit("binding img/kernel keys unset (experiment package missing); refusing to run")
    img = pathlib.Path(b["img"])
    kernel = pathlib.Path(b["kernel"])
    if not img.is_absolute() or not kernel.is_absolute():
        raise SystemExit("binding img/kernel paths must be absolute; refusing to run")
    allowed = set(b["baseline_allowed"])
    caps = EV / "captures"
    caps.mkdir(parents=True, exist_ok=True)
    transcript = (EV / "exp43-run-transcript.txt").open("w")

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
    # the package is now hash-verified; only then is boot-args.bin (a member
    # of that verified package) admitted for its own pin check (audit 5:
    # boot args must never be hashed against an unverified image directory)
    verify_boot_args(img.parent, b)
    off = blob.find(b"Y35AXNU1")
    if off < 0:
        raise SystemExit("Y35AXNU1 magic missing in boot3.img")
    prefix = blob[off + 8 : off + 16].hex()
    if prefix != b["kernel_prefix"]:
        raise SystemExit("embedded kernel prefix %s != %s" % (prefix, b["kernel_prefix"]))
    out("kernel_prefix=%s verified in boot3.img@0x%x" % (prefix, off))

    # exp42 baseline FINAL (pre-condition-4 closed): the whitelist entries
    # are frozen in-repo pages, loaded and verified up front; the device
    # page must equal one of them (member judgment, never a single-entry
    # equality). Single entry = exp41 candidate page 55c11b52..., measured
    # by the double read-only staging probe (captures/baseline-decision.json
    # byte_equal=true, last real boot exp41 2026-12-14 03:58 CST).
    baselines = {}
    for rel, want in (
        ("evidence/device-runs/Y35A-EXP-20261214-42/captures/candidate-page.bin",
         "PENDING_PROBE"),
    ):
        raw = (WORKTREE / rel).read_bytes()
        got = hashlib.sha256(raw).hexdigest()
        if len(raw) != 69632 or got != want or got not in allowed:
            raise SystemExit("stored baseline invalid: %s size=%d sha=%s" % (
                rel, len(raw), got))
        baselines[got] = raw
    (caps / "baseline-page.bin").write_bytes(
        baselines["PENDING_PROBE"])
    out("baselines loaded: %s" % ", ".join(sorted(baselines)))

    if ALT_LOCK.exists():
        raise SystemExit("external lock exists: %s" % ALT_LOCK)
    lock = WORKTREE / ".device.lock"
    lock_text = "run=%s\nstarted=%s\nhost=%s\npid=%d\n" % (
        EXP, time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()),
        os.uname().nodename, os.getpid(),
    )
    # ruling order 4: generation token for boot_consumed, parsed from
    # the same lock_text the lock file carries (same-source identity)
    lock_started = dict(line.split("=", 1)
                        for line in lock_text.splitlines()
                        if "=" in line)["started"]
    # atomic creation (storage audit P1-2): exists()+write_text left a race
    # window where two runners could both pass the check; O_CREAT|O_EXCL
    # makes the check-and-create one syscall.
    # initial-ledger race fix batch (17415 probe, independently reproduced
    # 2026-12-12 09:13 CST): lock creation THROUGH the initial PENDING
    # ledger write runs inside ONE sidecar flock lifecycle. The initial
    # write is a real production participant: left naked, it lands inside
    # a concurrent release's flock-held read-check-to-write section and
    # the release's ended write then destroys the new generation's ledger
    # while its lock survives. Holding the same flock here serializes the
    # two sections either way round.
    ledger = EV / "device-lock.txt"
    lfd = _locked_ledger(ledger)
    created = False
    own_stat = None
    try:
        try:
            fd = os.open(str(lock), os.O_CREAT | os.O_EXCL | os.O_WRONLY, 0o644)
        except FileExistsError:
            # the foreign lock can vanish between the refusal and the message
            # read (exists-then-read window, spec item 8 boot side); the
            # refusal itself must survive as a SystemExit either way
            try:
                shown = lock.read_text()
            except FileNotFoundError:
                shown = "<lock vanished after refusal>"
            raise SystemExit(".device.lock exists, refusing to run: %s" % shown)
        created = True
        # inode-guard fix batch (17415 c9d2cba verdict, report 2a5948e3):
        # remember the identity of the inode WE created; text equality
        # alone accepts a replace-type writer's same-text foreign inode.
        # creator-fstat fix batch (58622 anchor v2 6ef81908, storage probe
        # 916b537b): if the identity fstat itself faults, the creator fd is
        # still open and owns the inode. It is closed AFTER the cleanup
        # below, never here: an early close lets cleanup's own opens reuse
        # the fd number, and an observer fstat-ing the recorded number
        # would then see a live (foreign) fd. own_stat stays None; the
        # cleanup RE-FSTATS the still-open creator fd to recover the
        # identity (residual-gaps batch: text heuristics deleted swapped-in
        # zero-byte foreign inodes; an unrecoverable identity fails closed).
        own_stat = os.fstat(fd)
        with os.fdopen(fd, "w") as f:
            f.write(lock_text)
        ledger.write_text(lock_text + "ended=PENDING\n")
    except BaseException:
        # selective-residual fix batch (N14 windows): a fault between lock
        # creation and the initial ledger write must not leave our own
        # generation behind as a persistent self-lock. The decision object
        # is the INODE we created (own_stat), never the path text: a
        # partial write (N14_partial_lock_write) is still our inode and is
        # removed; the canonical entry is renamed to an O_EXCL-claimed
        # quarantine FIRST (same shape as abort/release cleanup), so a
        # writer swapping the path between any check and the removal
        # (N14_fstat_remove_swap) can no longer trick the removal into
        # deleting a foreign inode -- the renamed inode IS the decision
        # object. A foreign inode found at the canonical path is left to
        # its owner; a foreign inode captured by the rename is restored
        # only while its ledger record is live (_restore_foreign_quarantine,
        # read faults fail closed, flock held through the link). The
        # ORIGINAL fault propagates either way.
        if created:
            # residual-gaps batch: set BEFORE the cleanup try so every exit
            # route (vanish/quarantine fault included) reaches the fd-close
            # decision with a defined flag; a successful re-fstat below
            # recovers own_stat but the fd still belongs to this path.
            creator_fault_path = own_stat is None
            try:
                if lock.exists():
                    quarantine = _claim_quarantine(lock)
                    try:
                        os.replace(str(lock), str(quarantine))
                    except FileNotFoundError:
                        log("lock vanished before initial-stage quarantine; "
                            "nothing removed")
                    else:
                        qfd = os.open(str(quarantine), os.O_RDONLY)
                        try:
                            st_q = os.fstat(qfd)
                        finally:
                            _safe_close(qfd)
                        if creator_fault_path:
                            # residual-gaps fix batch (17415 report 322f59e8,
                            # probe d45f8ec3): fd ownership proves the fd,
                            # not the path -- a replace-type writer can swap
                            # a ZERO-BYTE foreign inode in between the
                            # creator fstat fault and this rename, and the
                            # old empty-text heuristic deleted it. Re-fstat
                            # the STILL-OPEN creator fd to recover our
                            # identity before any removal decision; if that
                            # also faults, the identity is unrecoverable and
                            # the quarantined copy fails closed (kept).
                            try:
                                own_stat = os.fstat(fd)
                            except Exception as refstat_exc:
                                log("initial-stage cleanup: creator identity "
                                    "re-fstat failed (%r); failed closed, copy "
                                    "kept at %s" % (refstat_exc, quarantine))
                        if own_stat is None:
                            # identity unrecoverable: fail-closed log already
                            # emitted above; the copy stays in quarantine.
                            pass
                        elif (st_q.st_ino == own_stat.st_ino
                                and st_q.st_dev == own_stat.st_dev):
                            try:
                                os.remove(str(quarantine))
                            except FileNotFoundError:
                                log("quarantined own lock already gone; "
                                    "nothing removed")
                            else:
                                if creator_fault_path:
                                    log("initial creator-fstat fault; own empty "
                                        "lock removed")
                                else:
                                    log("initial ledger stage failed; own lock removed")
                        else:
                            # a foreign inode was captured by the rename:
                            # restore it to canonical while its ledger
                            # record is live (read faults fail closed,
                            # copy kept in quarantine). The refusal log
                            # records the guard decision: we never delete
                            # an inode we did not create.
                            log("initial-stage cleanup: lock path holds a foreign "
                                "inode with our text; left in place")
                            _restore_foreign_quarantine(
                                lock, quarantine, EV / "device-lock.txt",
                                "initial-stage cleanup", log, held_lfd=lfd)
            except Exception as cleanup_exc:
                log("initial-stage cleanup failed: %r" % (cleanup_exc,))
            if creator_fault_path:
                # creator-fstat fault path: close the creator fd only now,
                # after every cleanup open AND the identity re-fstat, so its
                # number is not reused while an observer may still fstat it
                # (no-leak guarantee). residual-gaps fix batch: keyed on the
                # fault path, not on own_stat -- a SUCCESSFUL re-fstat
                # recovers own_stat and must not leak the still-open fd.
                _safe_close(fd)
        raise
    finally:
        _safe_close(lfd)
    out("lock created %s" % lock)

    boot_sent = False
    writeback_attempted = False
    boot_result = "UNKNOWN"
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
        if bd not in baselines:
            raise SystemExit("device page %s not in baseline_allowed whitelist %s" % (
                bd, sorted(baselines)))
        out("baseline accepted (device page matches frozen whitelist entry %s)" % bd)

        watch_err = (EV / "usb-watch-stderr.log").open("w")
        subprocess.Popen(
            [sys.executable, str(TOOLS / "usb_watch.py"),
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

        # storage audit P1-3 (exactly-once): the flag must be set BEFORE the
        # request goes out; an exception after the send must count as
        # post-boot (lock stays) so aborted=pre-boot can never reopen a
        # second-boot entry for a boot that may already have happened
        boot_sent = True
        t1 = time.time()
        try:
            bt, bdata, bi = fb2.cmd(d, b"boot", 30000)
        except BaseException:
            # ruling order 2: send went out, command result unknown
            boot_result = "UNKNOWN"
            raise
        out("boot -> %s %r elapsed_s=%.1f wall=%s" % (
            bt.decode(), bdata[:80], time.time() - t1,
            time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime())))
        boot_result = "OKAY" if bt == b"OKAY" else "FAIL"
        if bt != b"OKAY":
            raise SystemExit("boot command failed")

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

        # condition-3 batch (58622 READY condition three, run-plan
        # :137): the exactly-once boot contract is consumed at send
        # time; close the window immediately -- write
        # device_run_allowed=false back atomically (authorization
        # record preserved) BEFORE the finished announcement. A
        # writeback fault fails closed (nonzero exit +
        # writeback-failure.txt), never a silent dra=true leftover.
        writeback_attempted = True
        _writeback_dra_false(BINDING, EXP, out, "OKAY", lock_started)
        out("boot step finished; capture must run as a separate process")
    except BaseException:
        if boot_sent and not writeback_attempted:
            # condition-3 batch (ruling order 1): post-boot exception
            # path -- the boot request already went out (boot_sent set
            # before send), so the exactly-once contract is consumed
            # either way. Write dra=false back BEFORE re-raising; the
            # lock stays (post-boot never releases). A writeback fault
            # logs + lands writeback-failure.txt, then the ORIGINAL
            # exception is bare re-raised below (type preserved, the
            # writeback must never mask or replace it).
            writeback_attempted = True
            _writeback_dra_false(BINDING, EXP, out, boot_result,
                                 lock_started, fail_closed=False)
        # generation guard (storage audit P1-2 companion) + release
        # hardening v2 (quarantine route, same shape as capture finally)
        # + residual-window fix batch (847e5f two claims): only remove the
        # lock this run created; rename to an O_EXCL-claimed pid+random
        # quarantine name first, inode identity on the quarantined file,
        # foreign inode restored with os.link, every FileNotFoundError
        # guarded so the ORIGINAL exception chain survives (cleanup
        # failures never mask it), and the aborted ledger is written only
        # when the on-disk ledger still records this generation as
        # ended=PENDING, with the whole read-check-to-write section under
        # the sidecar flock (_locked_ledger). Same honest residuals as
        # capture (advisory-lock-ignoring ledger writer, brief empty
        # canonical path, restore-vs-create gap).
        if not boot_sent and lock.exists():
            fd = None
            try:
                fd = os.open(str(lock), os.O_RDONLY)
            except FileNotFoundError:
                out("lock vanished before abort cleanup; left to its owner")
            if fd is not None:
                try:
                    st_fd = os.fstat(fd)
                    text = os.read(fd, 65536).decode("utf-8")
                    if text != lock_text:
                        out("lock generation changed; foreign lock left in place")
                    else:
                        quarantine = _claim_quarantine(lock)
                        try:
                            os.replace(str(lock), str(quarantine))
                        except FileNotFoundError:
                            out("lock vanished before quarantine; nothing removed")
                        else:
                            st_q = os.stat(str(quarantine))
                            # five-window fix batch (item two, same shape as
                            # capture): re-open the quarantine path and fstat
                            # the fd; refuse the removal on any mismatch so a
                            # swapped-in replacement inode is never deleted.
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
                                    ledger = EV / "device-lock.txt"
                                    lfd = _locked_ledger(ledger)
                                    try:
                                        current = (ledger.read_text(encoding="utf-8")
                                                   if ledger.exists() else "")
                                        if current == lock_text + "ended=PENDING\n":
                                            ledger.write_text(
                                                lock_text + "ended=%s\naborted=pre-boot\n" % time.strftime(
                                                    "%Y-%m-%dT%H:%M:%SZ", time.gmtime()))
                                            out("aborted before boot; lock removed")
                                        else:
                                            out("ledger no longer records this generation "
                                                "as PENDING; left in place")
                                    finally:
                                        _safe_close(lfd)
                            else:
                                # selective-residual fix batch (N12 windows,
                                # shared helper with capture and the initial
                                # stage): restore only a LIVE foreign
                                # generation; read faults fail closed; the
                                # sidecar flock is held through the link and
                                # the ledger re-read immediately before it.
                                _restore_foreign_quarantine(
                                    lock, quarantine, EV / "device-lock.txt",
                                    "abort cleanup", out)
                except Exception as cleanup_exc:
                    # original exception chain must survive any cleanup fault
                    out("abort cleanup failed: %r" % (cleanup_exc,))
                finally:
                    _safe_close(fd)
        raise
    finally:
        transcript.close()


if __name__ == "__main__":
    main()