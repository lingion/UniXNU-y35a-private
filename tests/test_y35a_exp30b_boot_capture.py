"""Contract locks for the derived exp-30b boot/capture scripts (run plan
Device operations 1 + Rulings 14).

The exp-31 scripts (frozen templates, sha pinned below) are the derivation
base. The 30b derivation must add two refusal gates the exp-31 generation
never had, while keeping the device protocol byte-identical in behavior:

  1. boot_args closure: binding boot_args_sha256/boot_args_expected_bytes
     are null until the 30B experiment package exists; the boot script must
     refuse on null keys (never guess), refuse when the boot-args.bin next
     to the verified image hashes differently, and refuse when the expected
     boot-args string bytes are absent from the file (cpus=1 / no self-ipi
     exemption premise mechanized);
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
    b = _binding()
    assert b["boot_args_sha256"] is None and b["boot_args_expected_bytes"] is None
    with pytest.raises(SystemExit):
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