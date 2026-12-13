"""Contract locks for the exp-41 condition-3 atomic fail-safe dra writeback.

Design truth source: cond3-dra-writeback-design.md (offline derivation,
2026-12-13 23:02 CST), implementing READY-58622-exp41-g6 condition three
(RUN-front hard gate, 9D-002) and the exp41 run-plan :137 clause: boot's
exactly-once close must write device_run_allowed=false back into the
binding atomically (authorization record preserved), on BOTH post-boot
paths (normal close and post-boot exception), and a writeback fault must
fail closed (nonzero exit + writeback-failure.txt evidence, old binding
intact). capture's admission gate flips in the SAME batch from the
pre-boot lifted-state check (dra is True) to a POST-writeback state
assertion: bound true + dra false + this run's boot_consumed record.

Three executable path locks (real main() runs against a controlled fb2
double in a tmp sandbox, zero device access):
  1. normal close: boot OKAY + watchdog close -> binding dra=false +
     boot_consumed registered + authorization preserved + every other
     JSON leaf byte-equal (leaf-level diff, exactly two changed keys);
  2. post-boot exception: fb2.cmd(b"boot") raises AFTER boot_sent was
     set -> writeback still lands, the original exception propagates
     (context chain asserted), the lock stays (post-boot never releases);
  3. writeback self-failure: os.replace onto the binding raises OSError
     -> nonzero SystemExit + writeback-failure.txt evidence + old binding
     byte-intact (dra keeps its original value, no half-written state).
Control: pre-boot abort (boot_sent=False) never writes back.
Capture admission: four states (post-writeback accept / dra=true reject
/ boot_consumed absent reject / bound=false reject), plus full-main
positive and negative controls proving the gate sits before device use.

Five-correction ruling (58622 67.180) alignment, same sandbox batch:
  order 2: boot_consumed key shape = run_id/wall/boot_sent(always true)/
    result tri-state OKAY|FAIL|UNKNOWN (+ lock_started, order 4); result
    is recorded honestly, never a capture admission precondition;
  order 4: boot_consumed.lock_started must equal the CURRENT lock
    generation's started= token (same-source lock_text identity); a
    stale same-experiment record from an earlier generation refuses;
  order 1: post-boot exception path writeback fault = log + evidence
    file, then the caller bare re-raises the ORIGINAL exception (type
    preserved); SystemExit from exc survives only on the success path;
  NEW_COUNT collision: the count lock derives the expected count from
    the committed focused list dynamically (three-binding equality),
    no hardcoded count left to collide with the normalize batch.

Structural pins: whole-file sha256 of both hardened entries (judgment
anchors, fresh measured after the batch surgery), the atomic writeback
hunk (temp file + fsync + os.replace, no naked write_text on the
binding), both call sites keyed on boot_sent/writeback_attempted, the
fail-closed raise chained from the fault, and the capture post-state
gate hunk. HEAD-tracking locks are green only after the paired landing
commit (committed-blob convention, same as the sibling contracts).

RED-first: against the unhardened entries (boot 7e9cc2e1 / capture
209d5ec4) every new-behavior lock fails; the pre-boot control and the
bound=false capture leg are green on both generations by design.

Declared inputs (GATE_INPUTS anchor, full repo-relative literals; the
package workflow must watch every one of them in both events):
  evidence/device-runs/Y35A-EXP-20261213-41/exp41_boot.py
  evidence/device-runs/Y35A-EXP-20261213-41/exp41_capture.py
  evidence/device-runs/Y35A-EXP-20261213-41/exp41-binding.json
  evidence/device-runs/Y35A-EXP-20261213-41/SHA256SUMS
  evidence/device-runs/Y35A-EXP-20261212-40/exp40-binding.json
  evidence/device-runs/Y35A-EXP-20261212-40/captures/candidate-page.bin
  evidence/device-runs/Y35A-EXP-20261210-30B/exp30b-binding.json
  evidence/tools/fb2.py
  evidence/tools/usb_watch.py
  .github/workflows/unixnu-validation.yml
"""
import hashlib
import importlib.util
import json
import pathlib
import shutil
import sys
import types

import pytest

ROOT = pathlib.Path(__file__).resolve().parents[1]
EV41 = ROOT / "evidence/device-runs/Y35A-EXP-20261213-41"
EV40 = ROOT / "evidence/device-runs/Y35A-EXP-20261212-40"
BOOT = EV41 / "exp41_boot.py"
CAPTURE = EV41 / "exp41_capture.py"
BINDING = EV41 / "exp41-binding.json"
TOOLS = ROOT / "evidence/tools"
EXP = "Y35A-EXP-20261213-41"

# pre-hardening entry identities (the RED baseline, shasum measured)
PRE_BOOT_SHA = ("7e9cc2e1f8281f2786effe40e031f4163d75409f"
                "751373f643f07a0f38401cfc")
PRE_CAPTURE_SHA = ("209d5ec4257299522b2ff537806296531c0baacb"
                   "4931163f0432142ade49d65b")
# hardened entry identities (judgment anchors; repinned in the SAME batch
# from fresh shasum measurement after the surgery, paired-repin discipline)
HARDENED_BOOT_SHA = ("93b8b114e4ee39a88f5dbcdc303a7d36d9357bc1"
                     "6b88754f6f420e1c2a33dea4")
HARDENED_CAPTURE_SHA = ("9a21c265ea8e0e3bc2df1e8ec63415d7edd1da6c"
                        "32b9d38952ff260791a6892a")

PREFIX41 = "468a4f48f01ea4e2"
ARGS_STRING = b"-v serial=3 cpus=1 debug=0x8 rd=md0"
BASELINE_PAGE = EV40 / "captures/candidate-page.bin"

# ---------------------------------------------------------------------------
# structural pin literals (byte-exact; the batch surgery splices these
# same literals into the entries, so registration and behavior cannot
# drift apart)
# ---------------------------------------------------------------------------

WRITEBACK_HELPER_SIG = (
    "def _writeback_dra_false(binding_path, run_id, emit, result,\n"
    "                         lock_started, fail_closed=True):")

# atomic writeback core: read full json, change exactly two keys, write a
# same-directory temp file, fsync, os.replace. No naked write_text on the
# binding anywhere in this hunk.
ATOMIC_WRITEBACK_HUNK = (
    '        data = json.loads(path.read_text(encoding="utf-8"))\n'
    '        data["device_run_allowed"] = False\n'
    '        data["boot_consumed"] = {\n'
    '            "run_id": run_id,\n'
    '            "wall": time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()),\n'
    '            "boot_sent": True,\n'
    '            "result": result,\n'
    '            "lock_started": lock_started,\n'
    '        }\n'
    '        tmp = path.with_name(path.name + ".writeback-%d-%s.tmp" % (\n'
    '            os.getpid(), os.urandom(4).hex()))\n'
    '        try:\n'
    '            with open(str(tmp), "w", encoding="utf-8") as f:\n'
    '                json.dump(data, f, ensure_ascii=False, indent=2)\n'
    '                f.write("\\n")\n'
    '                f.flush()\n'
    '                os.fsync(f.fileno())\n'
    '            os.replace(str(tmp), str(path))\n'
    '        finally:\n'
    '            try:\n'
    '                os.remove(str(tmp))\n'
    '            except FileNotFoundError:\n'
    '                pass\n'
    '            except Exception as cleanup_exc:\n'
    '                log("writeback temp cleanup failed: %r" % (cleanup_exc,))\n'
)

# single-reference pin for the negative control: only
# test_writeback_fail_closed_structure reads this constant.
FAIL_CLOSED_RAISE_PIN = (
    '        raise SystemExit(\n'
    '            "dra writeback failed; fail-closed, see '
    'writeback-failure.txt") from exc')

INIT_FLAG_PIN = (
    "    boot_sent = False\n"
    "    writeback_attempted = False\n"
    '    boot_result = "UNKNOWN"\n')

SUCCESS_CALL_HUNK = (
    '        # condition-3 batch (58622 READY condition three, run-plan\n'
    '        # :137): the exactly-once boot contract is consumed at send\n'
    '        # time; close the window immediately -- write\n'
    '        # device_run_allowed=false back atomically (authorization\n'
    '        # record preserved) BEFORE the finished announcement. A\n'
    '        # writeback fault fails closed (nonzero exit +\n'
    '        # writeback-failure.txt), never a silent dra=true leftover.\n'
    '        writeback_attempted = True\n'
    '        _writeback_dra_false(BINDING, EXP, out, "OKAY", lock_started)\n'
    '        out("boot step finished; capture must run as a separate process")\n'
)

EXCEPT_CALL_HUNK = (
    '        if boot_sent and not writeback_attempted:\n'
    '            # condition-3 batch (ruling order 1): post-boot exception\n'
    '            # path -- the boot request already went out (boot_sent set\n'
    '            # before send), so the exactly-once contract is consumed\n'
    '            # either way. Write dra=false back BEFORE re-raising; the\n'
    '            # lock stays (post-boot never releases). A writeback fault\n'
    '            # logs + lands writeback-failure.txt, then the ORIGINAL\n'
    '            # exception is bare re-raised below (type preserved, the\n'
    '            # writeback must never mask or replace it).\n'
    '            writeback_attempted = True\n'
    '            _writeback_dra_false(BINDING, EXP, out, boot_result,\n'
    '                                 lock_started, fail_closed=False)\n'
)

CAPTURE_POST_STATE_HUNK = (
    '    # condition-3 batch (58622 READY condition three): boot\'s\n'
    '    # exactly-once close writes device_run_allowed=false back\n'
    '    # atomically; capture must assert the POST-writeback state, never\n'
    '    # the pre-boot lifted state. Accept: bound true + dra false +\n'
    '    # this run\'s boot_consumed record (ruling order 2 key shape:\n'
    '    # run_id/wall/boot_sent/result; result is recorded honestly, NOT\n'
    '    # an admission precondition). Reject: dra still true (writeback\n'
    '    # missing, double-boot window) or no boot_consumed record\n'
    '    # (capture before boot).\n'
    '    if b.get("device_run_allowed") is not False:\n'
    '        raise SystemExit(\n'
    '            "device_run_allowed not written back to false (writeback missing "\n'
    '            "or double-boot window); refusing to run")\n'
    '    consumed = b.get("boot_consumed")\n'
    '    if not isinstance(consumed, dict) or consumed.get("run_id") != EXP:\n'
    '        raise SystemExit(\n'
    '            "boot_consumed record absent or foreign (boot must precede "\n'
    '            "capture in this run); refusing to run")\n'
)

# ruling order 4: capture main generation gate (after the PENDING ledger
# gate, before any device access). lock_started is the same-source
# started= token boot parsed from its own lock_text.
CAPTURE_GENERATION_HUNK = (
    '    consumed = b.get("boot_consumed") or {}\n'
    '    if consumed.get("lock_started") != fields.get("started"):\n'
    '        raise SystemExit(\n'
    '            "boot_consumed generation does not match this lock generation "\n'
    '            "(stale or foreign boot record); refusing to run")\n'
)

# ruling order 2: the boot command result is a tri-state, set around the
# send; an exception from the send itself leaves UNKNOWN.
RESULT_TRISTATE_HUNK = (
    '        try:\n'
    '            bt, bdata, bi = fb2.cmd(d, b"boot", 30000)\n'
    '        except BaseException:\n'
    '            # ruling order 2: send went out, command result unknown\n'
    '            boot_result = "UNKNOWN"\n'
    '            raise\n'
)

# the pre-boot lifted-state gate hunk (four-gap batch registration): boot
# keeps it; capture retires it in this batch (post-state gate above).
DRA_GATE_HUNK = (
    '    if b.get("device_run_allowed") is not True:\n'
    '        raise SystemExit("device_run_allowed not lifted; refusing to run")\n'
)


def _load(path, name):
    spec = importlib.util.spec_from_file_location(name, path)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


def _binding():
    return json.loads(BINDING.read_text(encoding="utf-8"))


def _sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def _g8_window_binding():
    b = _binding()
    b["bound"] = True
    b["bound_blockers"] = []
    b["device_run_allowed"] = True
    b["authorization"] = "G8-window-ref"
    # 前提合成显式(照 backfill 域 _g6_flip_binding 先例):G8 窗口态=恰一次
    # 合同未消费。RUN 收口后真实 binding 携带 boot_consumed 记录,继承会使
    # 「窗口态无消费记录」前提失真(收口批显式重钉,非实现缺陷)。
    b.pop("boot_consumed", None)
    return b


def _post_writeback_binding():
    b = _g8_window_binding()
    b["device_run_allowed"] = False
    b["boot_consumed"] = {
        "run_id": EXP,
        "wall": "2026-12-13T15:00:00Z",
        "boot_sent": True,
        "result": "OKAY",
        "lock_started": "2026-12-13T15:00:00Z",
    }
    return b


def _sandbox(tmp_path, mod, binding):
    """tmp worktree with real tool/entry copies and re-pinned hashes.

    Same discipline as the sibling boot_capture contract: the sentinel
    fb2 lives as the evidence/tools/fb2.py FILE (the entries pop
    sys.modules["fb2"] and import from TOOLS), its sha re-pinned so the
    tool gate passes while any device access is recorded and aborted.
    """
    tools = tmp_path / "evidence" / "tools"
    tools.mkdir(parents=True)
    shutil.copyfile(TOOLS / "usb_watch.py", tools / "usb_watch.py")
    sentinel = tools / "fb2.py"
    sentinel.write_text(
        "import pathlib\n"
        "REC = pathlib.Path(__file__).parent / 'device-access.log'\n"
        "def open_dev(*a, **k):\n"
        "    REC.write_text('open_dev called')\n"
        "    raise SystemExit('sentinel: device access attempted')\n",
        encoding="utf-8")
    binding = json.loads(json.dumps(binding))
    binding["external_tools"]["fb2.py"]["sha256"] = _sha(sentinel)
    entry_dir = tmp_path / "evidence/device-runs" / EXP
    entry_dir.mkdir(parents=True)
    entries = {}
    for name, src in (("exp41_boot.py", BOOT), ("exp41_capture.py", CAPTURE)):
        dst = entry_dir / name
        shutil.copyfile(src, dst)
        entries[name] = {
            "path": "evidence/device-runs/" + EXP + "/" + name,
            "sha256": _sha(dst),
        }
    entries["template_pins"] = json.loads(json.dumps(
        binding["entry_scripts"]["template_pins"]))
    binding["entry_scripts"] = entries
    rel = BASELINE_PAGE.relative_to(ROOT)
    dst = tmp_path / rel
    dst.parent.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(BASELINE_PAGE, dst)
    ev = tmp_path / "ev"
    ev.mkdir()
    bpath = tmp_path / "binding.json"
    bpath.write_text(json.dumps(binding), encoding="utf-8")
    mod.BINDING = bpath
    mod.WORKTREE = tmp_path
    mod.TOOLS = tools
    mod.EV = ev
    mod.OUT = ev / "captures"
    sys.modules.pop("fb2", None)
    return sentinel.parent / "device-access.log"


def _boot_device_env(tmp_path, mod, monkeypatch, boot_raises=False):
    """Full valid front-gate environment so boot main() reaches the device
    step with a full fake fb2: G0 answers, staged baseline upload, download
    OKAY, boot either OKAY (success close) or raising after the send.
    Synthetic image/kernel/boot-args with re-pinned hashes; the real
    frozen exp40 page passes the freshness whitelist. Zero device access.
    """
    b = _g8_window_binding()
    rec = _sandbox(tmp_path, mod, b)
    b = json.loads((tmp_path / "binding.json").read_text())
    img_blob = (b"\x00" * 0xA68 + b"Y35AXNU1"
                + bytes.fromhex(PREFIX41) + b"\x00" * 64)
    img = tmp_path / "boot3.img"
    img.write_bytes(img_blob)
    kernel = tmp_path / "kernel.macho"
    kernel.write_bytes(b"k")
    args_blob = b"\x00" * 64 + ARGS_STRING + b"\x00"
    (tmp_path / "boot-args.bin").write_bytes(args_blob)
    b["img"] = str(img)
    b["img_size"] = len(img_blob)
    b["img_sha"] = hashlib.sha256(img_blob).hexdigest()
    b["kernel"] = str(kernel)
    b["kernel_sha"] = hashlib.sha256(b"k").hexdigest()
    b["boot_args_sha256"] = hashlib.sha256(args_blob).hexdigest()
    b["boot_args_expected_bytes"] = ARGS_STRING.decode()
    monkeypatch.setattr(mod, "BASELINE_SRC", BASELINE_PAGE)
    fake = (
        "import pathlib\n"
        "REC = pathlib.Path(__file__).parent / 'device-access.log'\n"
        "BASELINE = pathlib.Path(%r)\n"
        "class Dev:\n"
        "    def dispose_resources(self): pass\n"
        "def open_dev(*a, **k):\n"
        "    REC.write_text('open_dev called')\n"
        "    return Dev()\n"
        "def cmd(d, payload, timeout=5000):\n"
        "    if payload == b'boot':\n"
        "        %s\n"
        "    table = {b'getvar:product': b'lk2nd-msm8916',\n"
        "             b'getvar:version': b'0.5', b'getvar:unlocked': b'yes',\n"
        "             b'getvar:secure': b'no', b'getvar:serialno': b'efff9d92',\n"
        "             b'getvar:max-download-size': b'0x4000000'}\n"
        "    return b'OKAY', table.get(payload, b''), ''\n"
        "def get_staged(d, path, timeout=0):\n"
        "    data = BASELINE.read_bytes()\n"
        "    pathlib.Path(path).write_bytes(data)\n"
        "    return b'OKAY', b'', '', len(data)\n"
        "def download(d, blob, timeout=0):\n"
        "    return b'OKAY', b'', ''\n"
    ) % (str(BASELINE_PAGE),
         "raise RuntimeError('simulated post-send failure')" if boot_raises
         else "return b'OKAY', b'', ''")
    sentinel = tmp_path / "evidence" / "tools" / "fb2.py"
    sentinel.write_text(fake, encoding="utf-8")
    b["external_tools"]["fb2.py"]["sha256"] = _sha(sentinel)
    (tmp_path / "binding.json").write_text(json.dumps(b), encoding="utf-8")
    mod.ALT_LOCK = tmp_path / "alt-device.lock"
    import time as _time
    monkeypatch.setattr(mod, "subprocess", types.SimpleNamespace(
        Popen=lambda *a, **k: None, DEVNULL=-3))
    monkeypatch.setattr(mod, "time", types.SimpleNamespace(
        time=_time.time, sleep=lambda s: None,
        strftime=_time.strftime, gmtime=_time.gmtime))
    sys.modules.pop("fb2", None)
    return rec


def _os_facade(mod, monkeypatch, **overrides):
    """Module-local os facade (sibling contract discipline): only the
    script module sees the overrides; pathlib/pytest keep the real os."""
    import os as _os
    base = dict(
        open=_os.open, read=_os.read, fstat=_os.fstat, stat=_os.stat,
        close=_os.close, fdopen=_os.fdopen, remove=_os.remove,
        unlink=_os.unlink, replace=_os.replace, link=_os.link,
        getpid=_os.getpid, uname=_os.uname, urandom=_os.urandom,
        fsync=_os.fsync,
        O_RDONLY=_os.O_RDONLY, O_CREAT=_os.O_CREAT, O_EXCL=_os.O_EXCL,
        O_WRONLY=_os.O_WRONLY, O_RDWR=_os.O_RDWR)
    base.update(overrides)
    monkeypatch.setattr(mod, "os", types.SimpleNamespace(**base))


def _leaf_diff(a, b, path="$"):
    """JSON leaf-level diff: returns the set of changed/added/removed
    leaf paths. Used to prove the writeback touches exactly two keys."""
    out = set()
    if isinstance(a, dict) and isinstance(b, dict):
        for k in sorted(set(a) | set(b)):
            if k not in a or k not in b:
                out.add(path + "." + k)
            else:
                out |= _leaf_diff(a[k], b[k], path + "." + k)
    elif isinstance(a, list) and isinstance(b, list):
        if len(a) != len(b):
            out.add(path)
        else:
            for i, (x, y) in enumerate(zip(a, b)):
                out |= _leaf_diff(x, y, path + "[%d]" % i)
    elif a != b or type(a) is not type(b):
        out.add(path)
    return out


# ---------------------------------------------------------------------------
# whole-file identity pins (paired repin: binding entry_scripts sha keys,
# EV41 SHA256SUMS lines and the sibling boot_capture DRAFT pins move in the
# SAME batch; see the derivation report's paired-repin surface list)
# ---------------------------------------------------------------------------

def test_hardened_entry_whole_file_sha_pinned():
    assert _sha(BOOT) == HARDENED_BOOT_SHA, "boot entry drifted from the hardened pin"
    assert _sha(CAPTURE) == HARDENED_CAPTURE_SHA, "capture entry drifted from the hardened pin"
    assert HARDENED_BOOT_SHA != PRE_BOOT_SHA
    assert HARDENED_CAPTURE_SHA != PRE_CAPTURE_SHA


def test_binding_entry_pins_equal_hardened_files():
    entries = _binding()["entry_scripts"]
    assert entries["exp41_boot.py"]["sha256"] == HARDENED_BOOT_SHA == _sha(BOOT)
    assert entries["exp41_capture.py"]["sha256"] == HARDENED_CAPTURE_SHA == _sha(CAPTURE)


def test_ev41_sums_lines_track_hardened_files():
    sums = (EV41 / "SHA256SUMS").read_text(encoding="utf-8")
    for name, want in (("exp41_boot.py", HARDENED_BOOT_SHA),
                       ("exp41_capture.py", HARDENED_CAPTURE_SHA),
                       ("exp41-binding.json", _sha(BINDING))):
        line = [ln for ln in sums.splitlines()
                if ln.split()[-1] == name]
        assert len(line) == 1, name
        assert line[0].split()[0] == want, name


# ---------------------------------------------------------------------------
# structural registration locks
# ---------------------------------------------------------------------------

def test_writeback_helper_atomic_structure():
    text = BOOT.read_text(encoding="utf-8")
    assert text.count(WRITEBACK_HELPER_SIG) == 1
    assert text.count(ATOMIC_WRITEBACK_HUNK) == 1, \
        "atomic writeback core (temp file + fsync + os.replace) missing or drifted"
    # no naked binding write anywhere: every write_text target in boot is
    # a lock/ledger object, never the binding path
    for ln in text.splitlines():
        if "write_text" in ln:
            assert "BINDING" not in ln and "binding_path" not in ln, ln
    assert "writeback-failure.txt" in text


def test_writeback_fail_closed_structure():
    # negative-control pin: FAIL_CLOSED_RAISE_PIN is referenced ONLY here
    text = BOOT.read_text(encoding="utf-8")
    assert text.count(FAIL_CLOSED_RAISE_PIN) == 1, \
        "fail-closed SystemExit chained from the writeback fault missing or drifted"
    assert text.count('"dra writeback failed; fail-closed') == 1
    # ruling order 1: the SystemExit-from-exc construction exists ONLY on
    # the success-close path; the post-boot path returns a failure flag.
    # Scope the return-False count to the writeback helper body (other
    # helpers in boot legitimately return False elsewhere).
    helper = text[text.index(WRITEBACK_HELPER_SIG):text.index("\ndef main():")]
    code_lines = [ln for ln in helper.splitlines()
                  if ln.strip() and not ln.strip().startswith("#")]
    assert sum(1 for ln in code_lines if ln.strip() == "return False") == 1
    assert helper.count("if not fail_closed:") == 1
    assert text.count("fail_closed=False)") == 1


def test_boot_result_tristate_registered():
    # ruling order 2: OKAY / FAIL / UNKNOWN, set around the send
    text = BOOT.read_text(encoding="utf-8")
    assert text.count(RESULT_TRISTATE_HUNK) == 1
    assert text.count('boot_result = "OKAY" if bt == b"OKAY" else "FAIL"') == 1
    assert text.count('boot_result = "UNKNOWN"') == 2  # init + send-fault
    # the result flag is set AFTER the send flag (send precedes result)
    assert text.index("boot_sent = True") < text.index("bt, bdata, bi = fb2.cmd")


def test_capture_generation_gate_registered():
    # ruling order 4: same-source lock generation identity, in main,
    # after the PENDING ledger gate and before any device access
    text = CAPTURE.read_text(encoding="utf-8")
    assert text.count(CAPTURE_GENERATION_HUNK) == 1
    assert text.index("as ended=PENDING") < text.index(CAPTURE_GENERATION_HUNK)
    assert text.index(CAPTURE_GENERATION_HUNK) < text.index("import fb2")
    # boot side: lock_started parsed from the same lock_text it writes
    btext = BOOT.read_text(encoding="utf-8")
    assert btext.count('lock_started = dict(line.split("=", 1)') == 1


def test_boot_call_sites_registered_once_each():
    text = BOOT.read_text(encoding="utf-8")
    assert text.count(INIT_FLAG_PIN) == 1
    assert text.count(SUCCESS_CALL_HUNK) == 1
    assert text.count(EXCEPT_CALL_HUNK) == 1
    # success call sits before the finished announcement, except call
    # sits before the pre-boot cleanup branch and the bare re-raise
    assert text.index(SUCCESS_CALL_HUNK) < text.index(
        'out("boot step finished; capture must run as a separate process")') + 200
    assert text.index(EXCEPT_CALL_HUNK) < text.index("if not boot_sent and lock.exists():")
    assert text.count("_writeback_dra_false(BINDING, EXP, out") == 2
    # boot_sent still set BEFORE the boot request (exactly-once contract)
    assert text.index("boot_sent = True") < text.index('fb2.cmd(d, b"boot"')


def test_boot_keeps_preboot_lifted_gate():
    text = BOOT.read_text(encoding="utf-8")
    assert text.count(DRA_GATE_HUNK) == 1, \
        "boot verify_bound must keep the lifted-state gate (G8 window entry)"


def test_capture_gate_flips_to_post_writeback_state():
    text = CAPTURE.read_text(encoding="utf-8")
    assert text.count(CAPTURE_POST_STATE_HUNK) == 1, \
        "capture post-writeback admission hunk missing or drifted"
    assert text.count(DRA_GATE_HUNK) == 0, \
        "capture must retire the pre-boot lifted-state gate in this batch"
    assert text.index("binding not BOUND") < text.index(
        "device_run_allowed not written back"), \
        "the bound gate must precede the post-writeback dra gate"
    assert text.count('raise SystemExit("authorization not registered') == 1


def test_writeback_helper_absent_from_pre_hardening_baseline():
    # the RED anchor definition: the pre-hardening generation carries no
    # writeback machinery at all (locks above fail on those bytes)
    import subprocess
    for rel, sha in (
            ("evidence/device-runs/Y35A-EXP-20261213-41/exp41_boot.py",
             PRE_BOOT_SHA),
            ("evidence/device-runs/Y35A-EXP-20261213-41/exp41_capture.py",
             PRE_CAPTURE_SHA)):
        blob = subprocess.run(
            ["git", "-C", str(ROOT), "show",
             "cond3-baseline:" + rel],
            capture_output=True).stdout
        if not blob:
            pytest.skip("baseline ref not present (non-git export)")
        assert hashlib.sha256(blob).hexdigest() == sha, rel
        text = blob.decode("utf-8")
        assert "_writeback_dra_false" not in text, rel
        assert "boot_consumed" not in text, rel


# ---------------------------------------------------------------------------
# path 1: normal close writes dra=false + boot_consumed, leaves everything
# else byte-equal (JSON leaf-level diff)
# ---------------------------------------------------------------------------

def test_boot_success_close_writes_back_dra_false(tmp_path, monkeypatch):
    mod = _load(BOOT, "exp41_wb_success")
    rec = _boot_device_env(tmp_path, mod, monkeypatch, boot_raises=False)
    bpath = tmp_path / "binding.json"
    before = json.loads(bpath.read_text())
    mod.main()  # must return normally
    after = json.loads(bpath.read_text())
    assert after["device_run_allowed"] is False
    consumed = after["boot_consumed"]
    assert consumed["run_id"] == EXP
    assert consumed["boot_sent"] is True
    assert consumed["result"] == "OKAY"
    assert consumed["wall"].endswith("Z") and "T" in consumed["wall"]
    # ruling order 4: generation token equals the lock's started= value
    lock_text = (tmp_path / ".device.lock").read_text(encoding="utf-8") if (tmp_path / ".device.lock").exists() else (mod.EV / "device-lock.txt").read_text(encoding="utf-8")
    started = dict(ln.split("=", 1) for ln in lock_text.splitlines()
                   if "=" in ln)["started"]
    assert consumed["lock_started"] == started
    assert after["authorization"] == before["authorization"] == "G8-window-ref"
    assert after["bound"] is True
    changed = _leaf_diff(before, after)
    assert changed == {"$.device_run_allowed", "$.boot_consumed"}, (
        "writeback touched keys beyond dra/boot_consumed: %r" % sorted(changed))
    tr = (mod.EV / "exp41-run-transcript.txt").read_text(encoding="utf-8")
    assert "boot step finished" in tr
    assert rec.exists(), "positive control: the device step must have been reached"
    assert not (mod.EV / "writeback-failure.txt").exists()


# ---------------------------------------------------------------------------
# path 2: post-boot exception still writes back, original exception
# propagates, lock stays (post-boot never releases)
# ---------------------------------------------------------------------------

def test_boot_post_boot_exception_writes_back_and_propagates(tmp_path, monkeypatch):
    mod = _load(BOOT, "exp41_wb_postboot_exc")
    _boot_device_env(tmp_path, mod, monkeypatch, boot_raises=True)
    bpath = tmp_path / "binding.json"
    with pytest.raises(RuntimeError, match="post-send") as excinfo:
        mod.main()
    after = json.loads(bpath.read_text())
    assert after["device_run_allowed"] is False
    consumed = after["boot_consumed"]
    assert consumed["run_id"] == EXP
    assert consumed["boot_sent"] is True
    # the fake fb2 RAISES from the boot send: result unknown, not FAIL
    assert consumed["result"] == "UNKNOWN"
    assert after["authorization"] == "G8-window-ref"
    assert (tmp_path / ".device.lock").exists(), \
        "post-boot exception must keep the lock (no second-boot entry)"
    ledger = (mod.EV / "device-lock.txt").read_text(encoding="utf-8")
    assert "aborted=pre-boot" not in ledger
    assert "ended=PENDING" in ledger
    assert not (mod.EV / "writeback-failure.txt").exists()


def test_boot_non_okay_boot_tag_records_fail(tmp_path, monkeypatch):
    # ruling order 2: bt != OKAY takes the SystemExit path; the record
    # must say FAIL (command answered, negatively), not UNKNOWN.
    mod = _load(BOOT, "exp41_wb_boot_fail")
    _boot_device_env(tmp_path, mod, monkeypatch, boot_raises=False)
    fake_path = tmp_path / "evidence" / "tools" / "fb2.py"
    text = fake_path.read_text(encoding="utf-8")
    text = text.replace("        return b'OKAY', b'', ''",
                        "        return b'FAIL', b'', ''")
    fake_path.write_text(text, encoding="utf-8")
    bpath = tmp_path / "binding.json"
    b = json.loads(bpath.read_text())
    b["external_tools"]["fb2.py"]["sha256"] = _sha(fake_path)
    bpath.write_text(json.dumps(b), encoding="utf-8")
    sys.modules.pop("fb2", None)
    with pytest.raises(SystemExit, match="boot command failed"):
        mod.main()
    after = json.loads(bpath.read_text())
    assert after["device_run_allowed"] is False
    consumed = after["boot_consumed"]
    assert consumed["run_id"] == EXP
    assert consumed["boot_sent"] is True
    assert consumed["result"] == "FAIL"
    assert (tmp_path / ".device.lock").exists()
    assert not (mod.EV / "writeback-failure.txt").exists()


# ---------------------------------------------------------------------------
# path 3: writeback self-failure fails closed -- nonzero exit, evidence
# file, old binding byte-intact
# ---------------------------------------------------------------------------

def test_boot_writeback_replace_fault_fails_closed(tmp_path, monkeypatch):
    mod = _load(BOOT, "exp41_wb_replace_fault")
    _boot_device_env(tmp_path, mod, monkeypatch, boot_raises=False)
    bpath = tmp_path / "binding.json"
    old_bytes = bpath.read_bytes()
    import os as _os
    real_replace = _os.replace
    state = {"fired": False}

    def failing_replace(src, dst, *a, **k):
        if str(dst) == str(bpath):
            state["fired"] = True
            raise OSError("injected writeback replace failure")
        return real_replace(src, dst, *a, **k)

    _os_facade(mod, monkeypatch, replace=failing_replace)
    with pytest.raises(SystemExit, match="fail-closed") as excinfo:
        mod.main()
    assert state["fired"], "injection never fired; test proves nothing"
    assert excinfo.value.code not in (None, 0), "fail-closed must exit nonzero"
    assert isinstance(excinfo.value.__cause__, OSError), \
        "fail-closed exit must chain from the writeback fault"
    ev_file = mod.EV / "writeback-failure.txt"
    assert ev_file.exists(), "writeback-failure.txt evidence missing"
    content = ev_file.read_text(encoding="utf-8")
    assert "injected writeback replace failure" in content
    assert EXP in content
    assert bpath.read_bytes() == old_bytes, \
        "old binding must stay byte-intact (atomicity broken)"
    assert json.loads(old_bytes)["device_run_allowed"] is True
    leftovers = [p for p in tmp_path.iterdir()
                 if p.name.startswith("binding.json.writeback-")]
    assert not leftovers, "temp writeback file left behind: %r" % leftovers


def test_boot_post_boot_exception_writeback_fault_reraises_original(tmp_path, monkeypatch):
    # path 2 x path 3 intersection, ruling order 1: the post-boot
    # exception path's writeback ALSO fails -> log + writeback-failure.txt
    # evidence, then the ORIGINAL exception is bare re-raised (type
    # preserved: RuntimeError, NOT SystemExit). The writeback fault must
    # never mask or replace the original fault.
    mod = _load(BOOT, "exp41_wb_exc_fault")
    _boot_device_env(tmp_path, mod, monkeypatch, boot_raises=True)
    bpath = tmp_path / "binding.json"
    old_bytes = bpath.read_bytes()
    import os as _os
    real_replace = _os.replace
    state = {"fired": False}

    def failing_replace(src, dst, *a, **k):
        if str(dst) == str(bpath):
            state["fired"] = True
            raise OSError("injected writeback replace failure")
        return real_replace(src, dst, *a, **k)

    _os_facade(mod, monkeypatch, replace=failing_replace)
    with pytest.raises(RuntimeError, match="post-send") as excinfo:
        mod.main()
    assert state["fired"], "injection never fired; test proves nothing"
    assert type(excinfo.value) is RuntimeError, \
        "original exception type must be preserved (bare re-raise)"
    assert bpath.read_bytes() == old_bytes
    ev_file = mod.EV / "writeback-failure.txt"
    assert ev_file.exists(), "evidence file must land even on the re-raise path"
    assert "injected writeback replace failure" in ev_file.read_text(encoding="utf-8")
    assert (tmp_path / ".device.lock").exists()


# ---------------------------------------------------------------------------
# control: pre-boot abort (boot_sent=False) never writes back
# ---------------------------------------------------------------------------

def test_boot_pre_boot_abort_no_writeback(tmp_path, monkeypatch):
    mod = _load(BOOT, "exp41_wb_preboot_ctl")
    rec = _boot_device_env(tmp_path, mod, monkeypatch, boot_raises=False)
    # open_dev refuses BEFORE the boot request: boot_sent stays False
    fake_path = tmp_path / "evidence" / "tools" / "fb2.py"
    text = fake_path.read_text(encoding="utf-8")
    text = text.replace(
        "    REC.write_text('open_dev called')\n    return Dev()",
        "    REC.write_text('open_dev called')\n"
        "    raise SystemExit('sentinel: pre-boot open failure')")
    fake_path.write_text(text, encoding="utf-8")
    bpath = tmp_path / "binding.json"
    b = json.loads(bpath.read_text())
    b["external_tools"]["fb2.py"]["sha256"] = _sha(fake_path)
    bpath.write_text(json.dumps(b), encoding="utf-8")
    old_bytes = bpath.read_bytes()
    sys.modules.pop("fb2", None)
    with pytest.raises(SystemExit, match="pre-boot open failure"):
        mod.main()
    assert bpath.read_bytes() == old_bytes, \
        "pre-boot abort must not write back (contract not consumed)"
    after = json.loads(old_bytes)
    assert after["device_run_allowed"] is True
    assert "boot_consumed" not in after
    assert not (mod.EV / "writeback-failure.txt").exists()


# ---------------------------------------------------------------------------
# capture admission: four states + full-main controls
# ---------------------------------------------------------------------------

def test_capture_verify_bound_accepts_post_writeback_state():
    mod = _load(CAPTURE, "exp41_wb_cap_accept")
    mod.verify_bound(_post_writeback_binding())  # must not raise


@pytest.mark.parametrize("leg", ["dra_true", "consumed_absent", "bound_false",
                                 "consumed_foreign", "consumed_nondict"])
def test_capture_verify_bound_rejects_non_post_states(leg):
    mod = _load(CAPTURE, "exp41_wb_cap_" + leg)
    b = _post_writeback_binding()
    if leg == "dra_true":
        b["device_run_allowed"] = True
        symptom = "device_run_allowed"
    elif leg == "consumed_absent":
        del b["boot_consumed"]
        symptom = "boot_consumed"
    elif leg == "bound_false":
        b["bound"] = False
        symptom = "not BOUND"
    elif leg == "consumed_foreign":
        b["boot_consumed"] = dict(b["boot_consumed"], run_id="OTHER-RUN")
        symptom = "boot_consumed"
    else:
        b["boot_consumed"] = True
        symptom = "boot_consumed"
    with pytest.raises(SystemExit, match=symptom):
        mod.verify_bound(b)


def _capture_admission_env(tmp_path, mod, binding, with_lock=True):
    rec = _sandbox(tmp_path, mod, binding)
    if with_lock:
        lock_text = ("run=%s\nstarted=2026-12-13T15:00:00Z\nhost=test\npid=4242\n"
                     % EXP)
        (tmp_path / ".device.lock").write_text(lock_text, encoding="utf-8")
        (mod.EV / "device-lock.txt").write_text(
            lock_text + "ended=PENDING\n", encoding="utf-8")
    mod.open_with_retry = lambda fb2, timeout_s=180: fb2.open_dev()
    return rec


def test_capture_main_post_writeback_reaches_device_step(tmp_path):
    mod = _load(CAPTURE, "exp41_wb_cap_main_ok")
    rec = _capture_admission_env(tmp_path, mod, _post_writeback_binding())
    with pytest.raises(SystemExit, match="sentinel"):
        mod.main()
    assert rec.exists(), \
        "post-writeback state must pass admission and reach the device step"


@pytest.mark.parametrize("leg", ["dra_true", "consumed_absent",
                                 "consumed_stale_generation",
                                 "consumed_generation_absent"])
def test_capture_main_non_post_states_refuse_before_device(tmp_path, leg):
    mod = _load(CAPTURE, "exp41_wb_cap_main_" + leg)
    b = _post_writeback_binding()
    if leg == "dra_true":
        b["device_run_allowed"] = True
        symptom = "device_run_allowed"
    elif leg == "consumed_absent":
        del b["boot_consumed"]
        symptom = "boot_consumed"
    elif leg == "consumed_stale_generation":
        # ruling order 4 negative leg: same EXP, but the record's
        # generation token belongs to an EARLIER boot generation than
        # the current lock (stale same-experiment record must refuse)
        b["boot_consumed"] = dict(b["boot_consumed"],
                                  lock_started="2026-12-13T14:00:00Z")
        symptom = "generation"
    else:
        b["boot_consumed"] = {k: v for k, v in b["boot_consumed"].items()
                              if k != "lock_started"}
        symptom = "generation"
    rec = _capture_admission_env(tmp_path, mod, b)
    with pytest.raises(SystemExit, match=symptom):
        mod.main()
    assert not rec.exists(), "device accessed despite non-post-writeback state"


def test_capture_main_result_not_admission_precondition(tmp_path):
    # ruling order 2: result is recorded honestly into ADJUDICATION; a
    # FAIL or UNKNOWN result must NOT block capture admission (the page
    # capture is exactly how the failure gets adjudicated).
    for result in ("FAIL", "UNKNOWN"):
        mod = _load(CAPTURE, "exp41_wb_cap_result_" + result)
        b = _post_writeback_binding()
        b["boot_consumed"] = dict(b["boot_consumed"], result=result)
        rec = _capture_admission_env(tmp_path / result, mod, b)
        with pytest.raises(SystemExit, match="sentinel"):
            mod.main()
        assert rec.exists(), (
            "result=%s must reach the device step (not an admission gate)"
            % result)


# ---------------------------------------------------------------------------
# wiring locks (committed-blob convention, green after the paired landing
# commit): focused list registration + count pair + declared-input coverage
#
# Ruling order 5 pre-registered runtime-state doctrine (three sentences):
# 1. After a real RUN, the WORKING-TREE binding necessarily deviates from
#    HEAD (boot's writeback flips dra to false and lands boot_consumed) --
#    that deviation is the EXPECTED runtime state, not contract drift.
# 2. CI runs on a fresh checkout, so these contracts never see the
#    post-RUN working-tree binding; CI is unaffected by the runtime write.
# 3. The frozen truth source for every pin here is the HEAD blob (the
#    committed generation); after a RUN, both faces are reconciled --
#    HEAD blob against the pins, working-tree binding against the
#    writeback contract's runtime assertions.
# ---------------------------------------------------------------------------

FOCUSED_NAME = "tests/test_y35a_exp41_dra_writeback.py"
# five-correction ruling (collision coordination): the expected count is
# DERIVED from the committed focused list, never hardcoded here -- the
# normalize batch and this batch both add lines, and a hardcoded count
# would collide again on every landing order. The three bindings must
# equal the derived count in the same committed generation.


def _head_blob(rel):
    import subprocess
    r = subprocess.run(["git", "-C", str(ROOT), "show", "HEAD:" + rel],
                       capture_output=True)
    return r.stdout if r.returncode == 0 else None


def test_validation_manifest_lists_this_contract():
    wf = (ROOT / ".github/workflows/unixnu-validation.yml").read_text(
        encoding="utf-8")
    step = wf[wf.index("Run focused verifier tests"):]
    assert FOCUSED_NAME in step


def test_committed_count_pair_matches_focused_list():
    import re
    wf = _head_blob(".github/workflows/unixnu-validation.yml")
    if wf is None:
        pytest.skip("non-git export")
    wf = wf.decode("utf-8")
    step = wf[wf.index("Run focused verifier tests"):]
    files = re.findall(r"tests/test_[A-Za-z0-9_]+\.py", step)
    assert FOCUSED_NAME in files
    assert len(files) == len(set(files)), "duplicate focused-list entry"
    for rel in ("evidence/device-runs/Y35A-EXP-20261213-41/exp41-binding.json",
                "evidence/device-runs/Y35A-EXP-20261212-40/exp40-binding.json",
                "evidence/device-runs/Y35A-EXP-20261210-30B/exp30b-binding.json"):
        blob = _head_blob(rel)
        assert blob is not None, rel
        b = json.loads(blob)
        assert b["probe_gate"]["validation_pytest_manifest_files"] == len(files), (
            rel, len(files), b["probe_gate"]["validation_pytest_manifest_files"])


def test_new_contract_really_reads_its_declared_inputs():
    text = (ROOT / FOCUSED_NAME).read_text(encoding="utf-8")
    for token in ("Y35A-EXP-20261213-41", "Y35A-EXP-20261212-40",
                  "exp41_boot.py", "exp41_capture.py", "exp41-binding.json",
                  "candidate-page.bin", "SHA256SUMS",
                  "evidence/tools", "fb2.py", "usb_watch.py",
                  ".github/workflows/unixnu-validation.yml",
                  "exp30b-binding.json", "exp40-binding.json"):
        assert token in text, token