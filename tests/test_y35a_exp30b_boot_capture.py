"""Contract locks for the derived exp-30b boot/capture scripts (run plan
Device operations 1 + Rulings 14).

The exp-31 scripts (frozen templates, sha pinned below) are the derivation
base. The 30b derivation must add two refusal gates the exp-31 generation
never had, while keeping the device protocol byte-identical in behavior:

  1. boot_args closure: binding boot_args_sha256/boot_args_expected_bytes
     carry the measured values from experiment package run 48834203118
     (artifact 16550936622); the boot script must still refuse on null keys
     (never guess), refuse when the boot-args.bin next to the verified image
     hashes differently, and refuse when the expected boot-args string bytes
     are absent from the file (cpus=1 / no self-ipi exemption premise
     mechanized);
  2. external dependency closure: fb2.py and usb_watch.py must be imported
     and launched from the in-repo evidence/tools/ copies, and their
     SHA-256 must equal the binding pins BEFORE any device access; a
     one-byte tamper must refuse (the /private/tmp originals may vanish on
     reboot and are never a runtime dependency).

RED-first: before the derived scripts exist these locks fail on the
missing files. Device protocol constants (G0 expectations, 27 s watchdog,
180 s open retry, 3 attempts, 10 s spacing, 69632 B page, finally lock
release) are locked against drift from the frozen templates.
"""
import hashlib
import importlib.util
import json
import pathlib
import shutil

import pytest

ROOT = pathlib.Path(__file__).resolve().parents[1]
EV30B = ROOT / "evidence/device-runs/Y35A-EXP-20261210-30B"
EV31 = ROOT / "evidence/device-runs/Y35A-EXP-20261210-31"
BOOT = EV30B / "exp30b_boot.py"
CAPTURE = EV30B / "exp30b_capture.py"
TOOLS = ROOT / "evidence/tools"

# frozen template identities (run plan Device operations 1, shasum measured)
TEMPLATE_BOOT_SHA = ("48ac73d95e9969bd2f3b89b2a8b98d09373ada2d6531"
                     "d3351f742a77336f1215")
TEMPLATE_CAPTURE_SHA = ("b521e8d53f7803aed645113c05d2c94dc875a679b"
                        "88f5d0756678160813741e7")
FB2_SHA = "f7aa30e969cd32eefbc14e071a46643155134a8cb6928a422e597ff485a0c16d"
USB_WATCH_SHA = ("6200a81b9d74b3347530440e493edf5e469e50c1de823a"
                 "6e585b8c0ffa27fa11")
ARGS_STRING = b"-v serial=3 cpus=1 debug=0x8 rd=md0"


def _load(path, name):
    spec = importlib.util.spec_from_file_location(name, path)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


def _binding():
    return json.loads((EV30B / "exp30b-binding.json").read_text(encoding="utf-8"))


# ---------------------------------------------------------------------------
# derivation identity
# ---------------------------------------------------------------------------

def test_templates_are_the_frozen_exp31_objects():
    for path, sha in ((EV31 / "exp31_boot.py", TEMPLATE_BOOT_SHA),
                      (EV31 / "exp31_capture.py", TEMPLATE_CAPTURE_SHA)):
        assert hashlib.sha256(path.read_bytes()).hexdigest() == sha, path


def test_derived_scripts_exist_and_target_30b():
    assert BOOT.exists(), "exp30b_boot.py not yet derived"
    assert CAPTURE.exists(), "exp30b_capture.py not yet derived"
    btext = BOOT.read_text(encoding="utf-8")
    ctext = CAPTURE.read_text(encoding="utf-8")
    assert 'EXP = "Y35A-EXP-20261210-30B"' in btext
    assert 'EXP = "Y35A-EXP-20261210-30B"' in ctext
    assert "exp30b-binding.json" in btext
    # baseline freshness source is the exp-31 page, never exp-30: anchor the
    # BASELINE_SRC assignment line itself (path is built with pathlib joins)
    baseline_line = [ln for ln in btext.splitlines()
                     if ln.startswith("BASELINE_SRC")]
    assert len(baseline_line) == 1
    assert "Y35A-EXP-20261210-31" in baseline_line[0]
    assert "candidate-page.bin" in baseline_line[0]
    assert "Y35A-EXP-20261209-30" not in baseline_line[0]


def test_no_private_tmp_runtime_dependency():
    for path in (BOOT, CAPTURE):
        text = path.read_text(encoding="utf-8")
        assert "/private/tmp/unixnu-offline-audits" not in text, path
        assert "evidence/tools" in text or '"evidence" / "tools"' in text, path


# ---------------------------------------------------------------------------
# gate 1: boot_args closure (null refuse / hash mismatch refuse / positive)
# ---------------------------------------------------------------------------

def test_boot_args_null_keys_refuse(tmp_path):
    mod = _load(BOOT, "exp30b_boot_null")
    # null-state control stays explicit after the real-value backfill: the
    # gate must still refuse on null keys, never guess
    b = dict(_binding())
    b["boot_args_sha256"] = None
    b["boot_args_expected_bytes"] = None
    # a real boot-args.bin must be present so the refusal is provably the
    # null-key branch, not the missing-file branch (audit item 7)
    blob = b"\x00" * 64 + ARGS_STRING + b"\x00"
    (tmp_path / "boot-args.bin").write_bytes(blob)
    with pytest.raises(SystemExit, match="keys unset"):
        mod.verify_boot_args(tmp_path, b)


def test_boot_args_hash_mismatch_refuses(tmp_path):
    mod = _load(BOOT, "exp30b_boot_mismatch")
    blob = b"\x00" * 64 + ARGS_STRING + b"\x00"
    (tmp_path / "boot-args.bin").write_bytes(blob)
    b = dict(_binding())
    b["boot_args_sha256"] = hashlib.sha256(blob + b"x").hexdigest()
    b["boot_args_expected_bytes"] = ARGS_STRING.decode()
    with pytest.raises(SystemExit):
        mod.verify_boot_args(tmp_path, b)


def test_boot_args_expected_string_absent_refuses(tmp_path):
    mod = _load(BOOT, "exp30b_boot_absent")
    blob = b"\x00" * 64 + b"-v serial=3 cpus=2 debug=0x8 rd=md0" + b"\x00"
    (tmp_path / "boot-args.bin").write_bytes(blob)
    b = dict(_binding())
    b["boot_args_sha256"] = hashlib.sha256(blob).hexdigest()
    b["boot_args_expected_bytes"] = ARGS_STRING.decode()
    with pytest.raises(SystemExit):
        mod.verify_boot_args(tmp_path, b)


def test_boot_args_matching_hash_and_string_passes(tmp_path):
    mod = _load(BOOT, "exp30b_boot_pass")
    blob = b"\x00" * 64 + ARGS_STRING + b"\x00"
    (tmp_path / "boot-args.bin").write_bytes(blob)
    b = dict(_binding())
    b["boot_args_sha256"] = hashlib.sha256(blob).hexdigest()
    b["boot_args_expected_bytes"] = ARGS_STRING.decode()
    mod.verify_boot_args(tmp_path, b)  # must not raise


def test_boot_args_missing_file_refuses(tmp_path):
    mod = _load(BOOT, "exp30b_boot_missing")
    b = dict(_binding())
    b["boot_args_sha256"] = "0" * 64
    b["boot_args_expected_bytes"] = ARGS_STRING.decode()
    with pytest.raises(SystemExit, match="missing"):
        mod.verify_boot_args(tmp_path, b)


# ---------------------------------------------------------------------------
# experiment-package backfill locks: every package_* / img_* / boot_args /
# kernel_artifact / build_provenance key must carry the value measured from
# package run 48834203118 (artifact 16550936622, digest download-verified).
# Constants are the measured evidence, not guesses; the physical package
# lives outside the repository, so CI locks the pins and a local-only test
# re-verifies the real files when the volume is present.
# ---------------------------------------------------------------------------

PACKAGE_PINS = {
    "package_run_id": 48834203118,
    "package_head_sha": "29b5737073866b1f39e900a9b95046b3dff30ab5",
    "package_artifact_id": 16550936622,
    "package_artifact_digest":
        "sha256:f1adc40627f62316ffff2107cff75fe939556150a5821c36ce87474b0ce003e9",
    "package_manifest_sha256":
        "128f7daeffc070940931ff0429d393980132e6a39ec74406c3debda6f92daa0e",
    "package_provenance_sha256":
        "c51003838db181deeb2e0fb0a6b5bda04428b647d603b14510610b464476560b",
    "kernel_artifact_sha256":
        "fbd9f8ac808a636eb078be7650662555638ff8d88ef937981ba7d49508877326",
    "build_provenance_sha256":
        "2298e864f2ba1907cc9af0acde3d36625164f253c1d510679f052b5e04e32209",
    "img_size": 56139776,
    "img_sha":
        "c6c3a7a8f3358c2ec1211ca62561ebb09a7f8082848f72977266f6a0693d2ffa",
    "boot_args_sha256":
        "8f1c6cb706f7a78fcb426106e90bf9e342ef3634bb929783adc8fbdae1ba2d08",
}
UNPACKED = pathlib.Path(
    "/Volumes/Mobile/UniXNU-build/artifacts/48834203118/ramboot-unpacked")


def test_binding_package_values_pinned():
    b = _binding()
    for key, want in PACKAGE_PINS.items():
        assert b[key] == want, key
    assert b["boot_args_expected_bytes"] == ARGS_STRING.decode()
    assert b["img"] == str(UNPACKED / "boot3.img")
    assert b["kernel"] == str(UNPACKED / "kernel.macho")
    # package source must pair with the native pin head (same-SHA gate)
    assert b["package_head_sha"] == b["native_head_sha"]
    # bound stays false until the remaining blockers close
    assert b["bound"] is False
    joined = " ".join(b["bound_blockers"])
    assert "not yet generated" not in joined
    assert "not yet produced" not in joined
    assert "awaits the experiment package" not in joined


def test_binding_doc_pins_equal_head_blobs():
    # anti-staleness lock: the decoder/design pins must track the landed
    # HEAD blobs (pin convention: committed blob only, never working tree).
    # 2026-12-12 offline replay found both pins frozen at pre-N-batch /
    # pre-rev6.12 values while HEAD had moved; this lock turns that class
    # of drift into a test failure instead of a silent stale pin.
    import subprocess
    b = _binding()
    for key, rel in (("decoder_sha256", b["decoder"]),
                     ("design_doc_sha256", b["design_doc"])):
        blob = subprocess.run(
            ["git", "-C", str(ROOT), "show", "HEAD:" + rel],
            check=True, capture_output=True).stdout
        assert b[key] == hashlib.sha256(blob).hexdigest(), key


def test_boot_args_real_pin_rejects_synthetic_blob(tmp_path):
    mod = _load(BOOT, "exp30b_boot_realpin")
    b = _binding()
    # a synthetic file with the right string but not the real 384-byte
    # object must refuse on the real pin (sha mismatch), proving the pin
    # is the measured file hash and not a hash of the expected string
    blob = b"\x00" * 64 + ARGS_STRING + b"\x00"
    (tmp_path / "boot-args.bin").write_bytes(blob)
    with pytest.raises(SystemExit, match="refusing to boot"):
        mod.verify_boot_args(tmp_path, b)


@pytest.mark.skipif(not (UNPACKED / "boot-args.bin").exists(),
                    reason="physical experiment package volume not mounted")
def test_boot_args_real_package_object_passes():
    mod = _load(BOOT, "exp30b_boot_realobj")
    b = _binding()
    raw = (UNPACKED / "boot-args.bin").read_bytes()
    assert len(raw) == 384
    assert hashlib.sha256(raw).hexdigest() == b["boot_args_sha256"]
    mod.verify_boot_args(UNPACKED, b)  # must not raise


# ---------------------------------------------------------------------------
# gate 1 hardening (18778 four-way audit items 3): the expected boot-args
# string must appear as a NUL-delimited C string, never as a loose substring.
# A cpus=1 token followed by cpus=2, or a cpus=12 superstring, must refuse
# even when the file hash matches the pinned value.
# ---------------------------------------------------------------------------

def test_boot_args_trailing_second_assignment_refuses(tmp_path):
    mod = _load(BOOT, "exp30b_boot_trailing")
    blob = (b"\x00" * 64 + ARGS_STRING
            + b" cpus=2" + b"\x00")
    (tmp_path / "boot-args.bin").write_bytes(blob)
    b = dict(_binding())
    b["boot_args_sha256"] = hashlib.sha256(blob).hexdigest()
    b["boot_args_expected_bytes"] = ARGS_STRING.decode()
    with pytest.raises(SystemExit):
        mod.verify_boot_args(tmp_path, b)


def test_boot_args_superstring_cpus12_refuses(tmp_path):
    mod = _load(BOOT, "exp30b_boot_super")
    bad = ARGS_STRING.replace(b"cpus=1", b"cpus=12")
    blob = b"\x00" * 64 + bad + b"\x00"
    (tmp_path / "boot-args.bin").write_bytes(blob)
    b = dict(_binding())
    b["boot_args_sha256"] = hashlib.sha256(blob).hexdigest()
    b["boot_args_expected_bytes"] = ARGS_STRING.decode()
    with pytest.raises(SystemExit):
        mod.verify_boot_args(tmp_path, b)


def test_boot_args_non_string_expected_refuses(tmp_path):
    mod = _load(BOOT, "exp30b_boot_intkey")
    blob = b"\x00" * 64 + ARGS_STRING + b"\x00"
    (tmp_path / "boot-args.bin").write_bytes(blob)
    b = dict(_binding())
    b["boot_args_sha256"] = hashlib.sha256(blob).hexdigest()
    b["boot_args_expected_bytes"] = 8  # bytes(8) zero-fill must never pass
    with pytest.raises(SystemExit):
        mod.verify_boot_args(tmp_path, b)


# ---------------------------------------------------------------------------
# gate 2: external dependency closure (real hashes pass / tamper refuses)
# ---------------------------------------------------------------------------

def test_external_tools_real_copies_match_binding_pins():
    b = _binding()
    for name, sha in (("fb2.py", FB2_SHA), ("usb_watch.py", USB_WATCH_SHA)):
        entry = b["external_tools"][name]
        assert entry["sha256"] == sha
        assert entry["path"] == "evidence/tools/" + name
        actual = hashlib.sha256((ROOT / entry["path"]).read_bytes()).hexdigest()
        assert actual == sha, name


def test_external_tools_verify_passes_on_real_copies():
    mod = _load(BOOT, "exp30b_boot_tools_ok")
    mod.verify_external_tools(ROOT, _binding())  # must not raise


def test_external_tools_tamper_refuses(tmp_path):
    mod = _load(BOOT, "exp30b_boot_tools_bad")
    tools = tmp_path / "evidence" / "tools"
    tools.mkdir(parents=True)
    for name in ("fb2.py", "usb_watch.py"):
        shutil.copyfile(TOOLS / name, tools / name)
    victim = tools / "fb2.py"
    victim.write_bytes(victim.read_bytes() + b"\n# tampered\n")
    with pytest.raises(SystemExit):
        mod.verify_external_tools(tmp_path, _binding())


def test_capture_verifies_tools_too(tmp_path):
    mod = _load(CAPTURE, "exp30b_capture_tools")
    tools = tmp_path / "evidence" / "tools"
    tools.mkdir(parents=True)
    for name in ("fb2.py", "usb_watch.py"):
        shutil.copyfile(TOOLS / name, tools / name)
    victim = tools / "usb_watch.py"
    victim.write_bytes(victim.read_bytes() + b"\n# tampered\n")
    with pytest.raises(SystemExit):
        mod.verify_external_tools(tmp_path, _binding())


# ---------------------------------------------------------------------------
# device protocol constants kept identical to the frozen templates
# ---------------------------------------------------------------------------

def test_boot_protocol_constants_unchanged():
    mod = _load(BOOT, "exp30b_boot_proto")
    assert mod.BOOT_WATCHDOG_S == 27
    text = BOOT.read_text(encoding="utf-8")
    for token in (b"lk2nd-msm8916", b"efff9d92", b"max-download-size",
                  b"oem y35a panic", b"Y35AXNU1"):
        assert token.decode() in text, token
    # exactly one boot command, no retry loop around it
    assert text.count('fb2.cmd(d, b"boot"') == 1
    assert "69632" in text


def test_capture_protocol_constants_unchanged():
    text = CAPTURE.read_text(encoding="utf-8")
    assert "timeout_s=180" in text
    assert "range(1, 4)" in text
    assert "time.sleep(10)" in text
    assert "69632" in text
    # lock release stays in the finally block
    fin = text[text.index("finally:"):]
    assert "os.remove(lock)" in fin


def test_bound_false_refuses_before_any_device_access():
    mod = _load(BOOT, "exp30b_boot_bound")
    b = _binding()
    assert b["bound"] is False
    with pytest.raises(SystemExit):
        mod.verify_bound(b)
    b2 = dict(b)
    b2["bound"] = True
    mod.verify_bound(b2)  # positive control


# ---------------------------------------------------------------------------
# incident 2026-12-12 01:08 CST (18778 audit items 1+2): capture had no BOUND
# gate and no lock precondition, so a bare invocation touched the real device
# (oem y35a panic + get_staged on the exp-31 page). capture must carry the
# same verify_bound as boot, and must refuse when .device.lock is absent
# (capture only ever runs after a boot that left the lock behind).
# ---------------------------------------------------------------------------

def test_capture_has_same_bound_gate_as_boot():
    mod = _load(CAPTURE, "exp30b_capture_bound")
    b = _binding()
    with pytest.raises(SystemExit, match="not BOUND"):
        mod.verify_bound(b)
    b2 = dict(b)
    b2["bound"] = True
    mod.verify_bound(b2)  # positive control
    b3 = dict(b)
    b3["bound"] = True
    b3["experiment_id"] = "Y35A-EXP-OTHER"
    with pytest.raises(SystemExit, match="experiment_id"):
        mod.verify_bound(b3)


FAKE_FB2 = (
    "import pathlib\n"
    "REC = pathlib.Path(__file__).parent / 'device-access.log'\n"
    "def open_dev(*a, **k):\n"
    "    REC.write_text('open_dev called')\n"
    "    raise SystemExit('sentinel: device access attempted')\n"
)


def _sandbox(tmp_path, mod, binding):
    """Point a loaded script module at a tmp worktree with a sentinel fb2.

    The sentinel records any open_dev call to device-access.log and aborts,
    so a test can prove refusal happened BEFORE any device access. Real tool
    copies are placed so verify_external_tools passes on genuine hashes;
    the binding's fb2 pin is re-pointed at the sentinel (hash updated) so the
    tool gate passes and the sentinel still fires on any device access.
    """
    import sys
    tools = tmp_path / "evidence" / "tools"
    tools.mkdir(parents=True)
    shutil.copyfile(TOOLS / "usb_watch.py", tools / "usb_watch.py")
    sentinel = tools / "fb2.py"
    sentinel.write_text(FAKE_FB2, encoding="utf-8")
    binding = json.loads(json.dumps(binding))
    binding["external_tools"]["fb2.py"]["sha256"] = hashlib.sha256(
        sentinel.read_bytes()).hexdigest()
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


def test_boot_main_bound_false_refuses_before_device_access(tmp_path):
    mod = _load(BOOT, "exp30b_boot_main_bound")
    rec = _sandbox(tmp_path, mod, _binding())
    with pytest.raises(SystemExit, match="not BOUND"):
        mod.main()
    assert not rec.exists(), "device accessed despite bound=false"


def test_boot_main_null_image_refuses_before_device_access(tmp_path):
    mod = _load(BOOT, "exp30b_boot_main_nullimg")
    b = dict(_binding())
    b["bound"] = True
    # explicit null control after the real-value backfill (real pins locked
    # by test_binding_package_values_pinned): the gate must refuse null img
    b["img"] = None
    b["img_size"] = None
    b["img_sha"] = None
    b["kernel"] = None
    rec = _sandbox(tmp_path, mod, b)
    with pytest.raises(SystemExit, match="img/kernel"):
        mod.main()
    assert not rec.exists(), "device accessed despite null img"


def test_boot_main_boot_args_gate_runs_before_device_access(tmp_path):
    mod = _load(BOOT, "exp30b_boot_main_argsorder")
    b = dict(_binding())
    b["bound"] = True
    img_blob = b"\x00" * 128
    img = tmp_path / "boot3.img"
    img.write_bytes(img_blob)
    kernel = tmp_path / "kernel.macho"
    kernel.write_bytes(b"k")
    b["img"] = str(img)
    b["img_size"] = len(img_blob)
    b["img_sha"] = hashlib.sha256(img_blob).hexdigest()
    b["kernel"] = str(kernel)
    b["kernel_sha"] = hashlib.sha256(b"k").hexdigest()
    # explicit null control after backfill: the refusal must come from
    # verify_boot_args, never from a guessed default
    b["boot_args_sha256"] = None
    b["boot_args_expected_bytes"] = None
    rec = _sandbox(tmp_path, mod, b)
    with pytest.raises(SystemExit, match="keys unset"):
        mod.main()
    assert not rec.exists(), "device accessed despite unset boot_args keys"


def test_capture_main_bound_false_refuses_before_device_access(tmp_path):
    mod = _load(CAPTURE, "exp30b_capture_main_bound")
    rec = _sandbox(tmp_path, mod, _binding())
    # single-shot open so a missing gate fails fast on the sentinel instead
    # of burning the real 180s retry loop (protocol locked byte-equal elsewhere)
    mod.open_with_retry = lambda fb2, timeout_s=180: fb2.open_dev()
    with pytest.raises(SystemExit, match="not BOUND"):
        mod.main()
    assert not rec.exists(), "device accessed despite bound=false"


def test_capture_main_missing_lock_refuses_before_device_access(tmp_path):
    mod = _load(CAPTURE, "exp30b_capture_main_nolock")
    b = dict(_binding())
    b["bound"] = True
    rec = _sandbox(tmp_path, mod, b)
    mod.open_with_retry = lambda fb2, timeout_s=180: fb2.open_dev()
    assert not (tmp_path / ".device.lock").exists()
    with pytest.raises(SystemExit, match="lock"):
        mod.main()
    assert not rec.exists(), "device accessed without .device.lock"


def test_capture_main_with_lock_reaches_device_step(tmp_path):
    mod = _load(CAPTURE, "exp30b_capture_main_lockok")
    b = dict(_binding())
    b["bound"] = True
    rec = _sandbox(tmp_path, mod, b)
    (tmp_path / ".device.lock").write_text("run=test\n", encoding="utf-8")
    # single-shot open: the sentinel's SystemExit would otherwise be caught
    # by the real 180s retry loop (BaseException). The retry protocol itself
    # is locked byte-equal to the template elsewhere; this control only
    # proves the front gates let a locked, BOUND run reach the device step.
    mod.open_with_retry = lambda fb2, timeout_s=180: fb2.open_dev()
    with pytest.raises(SystemExit, match="sentinel"):
        mod.main()
    assert rec.exists(), "positive control: front gates must let a locked run through"


# ---------------------------------------------------------------------------
# audit item 4: external_tools verification surface must equal usage surface
# ---------------------------------------------------------------------------

def test_external_tools_empty_or_missing_key_refuses(tmp_path):
    for path, tag in ((BOOT, "exp30b_boot_tools_empty"),
                      (CAPTURE, "exp30b_capture_tools_empty")):
        mod = _load(path, tag)
        b = dict(_binding())
        b["external_tools"] = {}
        with pytest.raises(SystemExit):
            mod.verify_external_tools(tmp_path, b)
        b2 = dict(_binding())
        b2["external_tools"] = {"fb2.py": b2["external_tools"]["fb2.py"]}
        with pytest.raises(SystemExit):
            mod.verify_external_tools(tmp_path, b2)


def test_external_tools_path_deviation_refuses(tmp_path):
    for path, tag in ((BOOT, "exp30b_boot_tools_path"),
                      (CAPTURE, "exp30b_capture_tools_path")):
        mod = _load(path, tag)
        b = dict(_binding())
        b["external_tools"] = json.loads(json.dumps(b["external_tools"]))
        b["external_tools"]["fb2.py"]["path"] = "/tmp/evil/fb2.py"
        with pytest.raises(SystemExit):
            mod.verify_external_tools(tmp_path, b)


def test_fresh_fb2_import_and_sys_executable():
    for path in (BOOT, CAPTURE):
        text = path.read_text(encoding="utf-8")
        assert 'sys.modules.pop("fb2"' in text, path
    btext = BOOT.read_text(encoding="utf-8")
    assert "sys.executable" in btext


# ---------------------------------------------------------------------------
# audit items 5+6: image keys absolute, comparison expressions locked
# ---------------------------------------------------------------------------

def test_boot_relative_image_path_refuses(tmp_path):
    mod = _load(BOOT, "exp30b_boot_relimg")
    b = dict(_binding())
    b["bound"] = True
    b["img"] = "relative/boot3.img"
    b["kernel"] = "relative/kernel.macho"
    rec = _sandbox(tmp_path, mod, b)
    with pytest.raises(SystemExit, match="absolute"):
        mod.main()
    assert not rec.exists()


def test_page_size_comparisons_are_locked():
    btext = BOOT.read_text(encoding="utf-8")
    ctext = CAPTURE.read_text(encoding="utf-8")
    assert "size != 69632" in btext
    assert "size == 69632" in ctext


# ---------------------------------------------------------------------------
# audit item 8: the capture retry protocol block is mechanically byte-equal
# to the frozen exp-31 template (not just token presence)
# ---------------------------------------------------------------------------

def test_capture_retry_block_byte_equal_to_template():
    ctext = CAPTURE.read_text(encoding="utf-8")
    ttext = (EV31 / "exp31_capture.py").read_text(encoding="utf-8")
    start = "for attempt in range(1, 4):"
    end = 'raise SystemExit("no valid capture after 3 attempts")'
    cblock = ctext[ctext.index(start):ctext.index(end) + len(end)]
    tblock = ttext[ttext.index(start):ttext.index(end) + len(end)]
    assert cblock == tblock


# ---------------------------------------------------------------------------
# CI wiring: the new contract must run on the runner, and every declared
# input must stay watched (declaration-driven, same rule as GATE_INPUTS)
# ---------------------------------------------------------------------------

BOOT_CAPTURE_INPUTS = (
    "evidence/device-runs/Y35A-EXP-20261210-30B/exp30b_boot.py",
    "evidence/device-runs/Y35A-EXP-20261210-30B/exp30b_capture.py",
    "evidence/device-runs/Y35A-EXP-20261210-30B/exp30b-binding.json",
    "evidence/device-runs/Y35A-EXP-20261210-31/exp31_boot.py",
    "evidence/device-runs/Y35A-EXP-20261210-31/exp31_capture.py",
    "evidence/tools/fb2.py",
    "evidence/tools/usb_watch.py",
)


def test_new_contract_really_reads_its_declared_inputs():
    text = (ROOT / "tests/test_y35a_exp30b_boot_capture.py").read_text(
        encoding="utf-8")
    # inputs reached via EV30B/EV31/TOOLS joins appear as directory literals
    for token in ("Y35A-EXP-20261210-30B", "Y35A-EXP-20261210-31",
                  "exp30b_boot.py", "exp30b_capture.py", "exp30b-binding.json",
                  "exp31_boot.py", "exp31_capture.py", "evidence/tools",
                  "fb2.py", "usb_watch.py"):
        assert token in text, token


def test_validation_pytest_manifest_lists_new_contract():
    wf = (ROOT / ".github/workflows/unixnu-validation.yml").read_text(
        encoding="utf-8")
    assert "tests/test_y35a_exp30b_boot_capture.py" in wf


def test_binding_manifest_count_matches_workflow_list():
    import re
    wf = (ROOT / ".github/workflows/unixnu-validation.yml").read_text(
        encoding="utf-8")
    step = wf[wf.index("Run focused verifier tests"):]
    files = re.findall(r"tests/test_[A-Za-z0-9_]+\.py", step)
    b = _binding()
    assert b["probe_gate"]["validation_pytest_manifest_files"] == len(files), (
        len(files), b["probe_gate"]["validation_pytest_manifest_files"])