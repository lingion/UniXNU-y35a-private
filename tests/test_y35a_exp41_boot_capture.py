"""Contract locks for the derived exp-41 boot/capture entry scripts.

Derivation base: the CURRENT pinned exp-40 entry scripts (binding
entry_scripts.template_pins: exp40_boot.py sha256 10e7799c... and
exp40_capture.py sha256 620c88c9..., both carrying every lock-hardening
batch plus the dra/NUL/OKAY/AUTH four registered gate hunks), NOT the
exp-30b generation. The exp-30b frozen templates remain locked as the
grandparent objects. The exp40 candidate page 76649042... is the
baseline_allowed freshness whitelist (FINAL single entry; P4 closed
2026-12-13 22:08 CST by the double read-only staging probe: both probe
pages byte-equal to this frozen exp40 page, evidence in EV41 captures/;
never from memory).

The exp41 derivation is a pure reanchor over the mother: Identity three
shas + kernel_prefix + EXP/binding/transcript paths + the single-entry
baseline whitelist. The capture retry block IS byte-equal to the exp40
mother (zero new hunks); the two registered gate hunks (PREFIX_GATE /
OKAY_GATE) are inherited verbatim and their registration is locked here;
the mother block itself stays locked byte-equal to the exp-30b
grandmother block after stripping those two hunks (chain lock).

Structural adaptations kept from the exp40 contract shape:

  1. entry_scripts closed set = set(keys) - {"template_pins"} equals
     exactly {exp41_boot.py, exp41_capture.py}; a THIRD script key backed
     by a real file with its real sha must still refuse from the
     closed-set branch, never from missing-file or sha-mismatch branches.
  2. capture candidate-page prefix judgment: raw[0x10008:0x10010].hex()
     must equal the binding kernel_prefix (468a4f48f01ea4e2, measured
     from package run 49089541462 kernel.macho); a foreign-generation
     page refuses fail-closed BEFORE the success announcement, the
     finally block still releases this generation's lock, and no
     "candidate sha256=" announcement is ever emitted on refusal. The
     exp40 prefix 6e4dc340cd2e8f48 is a forbidden value
     (prefix_derivation.forbidden_values) and must appear in neither
     entry script.

RED-first: before the derived scripts exist in the repository these
locks fail on the missing files. Device protocol constants (G0
expectations, 27 s watchdog, 180 s open retry, 3 attempts, 10 s spacing,
69632 B page, exactly-once boot, boot_sent before send, O_EXCL lock
creation, finally generation-guarded release) and the whole race-window
lock family (S4, five-window, quarantine, selective-residual,
residual-gaps) are reanchored from the mother contract, whose mechanisms
the exp41 derivation keeps byte-identical in behavior.

CI portability: every path is ROOT-relative; physical package positives
(/Volumes/Mobile) are skipif-guarded on object presence; git HEAD-blob
locks require the landed commit (count-pair and probe_gate pins are
green only after the paired landing commit).
"""
import hashlib
import importlib.util
import json
import pathlib
import shutil

import pytest

ROOT = pathlib.Path(__file__).resolve().parents[1]
EV41 = ROOT / "evidence/device-runs/Y35A-EXP-20261213-41"
EV40 = ROOT / "evidence/device-runs/Y35A-EXP-20261212-40"
EV30B = ROOT / "evidence/device-runs/Y35A-EXP-20261210-30B"
BOOT = EV41 / "exp41_boot.py"
CAPTURE = EV41 / "exp41_capture.py"
TOOLS = ROOT / "evidence/tools"

# frozen grandparent template identities (exp-30b, shasum measured)
TEMPLATE_BOOT_SHA = ("36579e88d73ac73bc7d3ceb3454c564377ba33ca"
                     "6d2ea3f5c4109a3a28df4e87")
TEMPLATE_CAPTURE_SHA = ("fcd53c075cd0a7277cd756912198250c2f67862e"
                        "49bffec8184ceaff98ab1f11")
# exp41 derivation base: the CURRENT pinned exp-40 entries (binding
# entry_scripts.template_pins, shasum measured 2026-12-13 21:09 CST)
MOTHER_BOOT_SHA = ("10e7799c46c651a25919e22afa0a088794715028"
                   "b9702676c80e205f9dcbad72")
MOTHER_CAPTURE_SHA = ("620c88c9aa9fca5974590e255e7266d463901511"
                      "94b6c71a24b6d7221bd5663e")
# exp41 verified entry identities (judgment anchors, fresh measured
# 2026-12-13 21:09/21:11 CST from the reanchored drafts; zero new hunks
# over the exp40 mother, all four gate hunks inherited)
DRAFT_BOOT_SHA = ("93b8b114e4ee39a88f5dbcdc303a7d36d9357bc1"
                  "6b88754f6f420e1c2a33dea4")
DRAFT_CAPTURE_SHA = ("9a21c265ea8e0e3bc2df1e8ec63415d7edd1da6c"
                     "32b9d38952ff260791a6892a")
PREFIX41 = "468a4f48f01ea4e2"
FORBIDDEN_PREFIX = "6e4dc340cd2e8f48"  # exp40 value, forbidden-registration use only
FB2_SHA = "f7aa30e969cd32eefbc14e071a46643155134a8cb6928a422e597ff485a0c16d"
USB_WATCH_SHA = ("6200a81b9d74b3347530440e493edf5e469e50c1"
                 "de823a6e585b8c0ffa27fa11")
ARGS_STRING = b"-v serial=3 cpus=1 debug=0x8 rd=md0"


def _load(path, name):
    spec = importlib.util.spec_from_file_location(name, path)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


def _binding():
    return json.loads((EV41 / "exp41-binding.json").read_text(encoding="utf-8"))


def _post_writeback(b):
    """condition-3 batch (58622 READY condition three): capture's admission
    gate asserts the POST-writeback state, not the pre-boot lifted state.
    boot's exactly-once close writes dra=false + boot_consumed atomically,
    so every capture-side positive control must construct that state.
    boot-side controls keep the lifted state (dra=true) unchanged.
    """
    b = dict(b)
    b["bound"] = True
    b["device_run_allowed"] = False
    b["authorization"] = "G8-window-ref"
    b["boot_consumed"] = {
        "run_id": "Y35A-EXP-20261213-41",
        "wall": "2026-12-13T15:00:00Z",
        "boot_sent": True,
        "result": "OKAY",
        # ruling order 4: generation token matches the fixtures' lock
        # started= value (2026-12-12T02:00:00Z in _capture_lock_env)
        "lock_started": "2026-12-12T02:00:00Z",
    }
    return b


# ---------------------------------------------------------------------------
# derivation identity
# ---------------------------------------------------------------------------

def test_grandparent_templates_are_the_frozen_exp30b_objects():
    for path, sha in ((EV30B / "exp30b_boot.py", TEMPLATE_BOOT_SHA),
                      (EV30B / "exp30b_capture.py", TEMPLATE_CAPTURE_SHA)):
        assert hashlib.sha256(path.read_bytes()).hexdigest() == sha, path


def test_mother_templates_are_the_frozen_exp40_objects():
    # exp41's derivation base is the CURRENT exp40 pinned entries (all
    # lock hardening batches + four gate hunks included), never exp-30b:
    # lock the mother bytes
    for path, sha in ((EV40 / "exp40_boot.py", MOTHER_BOOT_SHA),
                      (EV40 / "exp40_capture.py", MOTHER_CAPTURE_SHA)):
        assert hashlib.sha256(path.read_bytes()).hexdigest() == sha, path


def test_binding_template_pins_equal_mother_files():
    # binding entry_scripts.template_pins must record exactly the frozen
    # mother identities and match the in-repo mother bytes (fresh measure)
    pins = _binding()["entry_scripts"]["template_pins"]
    assert pins["exp40_boot.py"] == MOTHER_BOOT_SHA
    assert pins["exp40_capture.py"] == MOTHER_CAPTURE_SHA
    assert hashlib.sha256(
        (EV40 / "exp40_boot.py").read_bytes()).hexdigest() == pins["exp40_boot.py"]
    assert hashlib.sha256(
        (EV40 / "exp40_capture.py").read_bytes()).hexdigest() == pins["exp40_capture.py"]


def test_derived_scripts_exist_and_target_exp41():
    assert BOOT.exists(), "exp41_boot.py not yet derived"
    assert CAPTURE.exists(), "exp41_capture.py not yet derived"
    btext = BOOT.read_text(encoding="utf-8")
    ctext = CAPTURE.read_text(encoding="utf-8")
    assert 'EXP = "Y35A-EXP-20261213-41"' in btext
    assert 'EXP = "Y35A-EXP-20261213-41"' in ctext
    assert "exp41-binding.json" in btext
    # baseline freshness source is the exp-40 page (last real boot on this
    # device line), never an older generation: anchor the BASELINE_SRC
    # assignment line itself (path is built with pathlib joins)
    baseline_line = [ln for ln in btext.splitlines()
                     if ln.startswith("BASELINE_SRC")]
    assert len(baseline_line) == 1
    assert "Y35A-EXP-20261212-40" in baseline_line[0]
    assert "candidate-page.bin" in baseline_line[0]
    assert "Y35A-EXP-20261209-30" not in baseline_line[0]
    assert "Y35A-EXP-20261210-30B" not in baseline_line[0]
    assert "Y35A-EXP-20261210-31" not in baseline_line[0]
    # judgment anchors: the landed bytes must be the verified entry drafts
    assert hashlib.sha256(BOOT.read_bytes()).hexdigest() == DRAFT_BOOT_SHA
    assert hashlib.sha256(CAPTURE.read_bytes()).hexdigest() == DRAFT_CAPTURE_SHA


def test_forbidden_exp40_prefix_absent_from_entries_and_registered():
    # the exp40 kernel prefix is a forbidden exp41 value: it must appear
    # in neither entry script, and the binding must keep it registered
    for path in (BOOT, CAPTURE):
        assert FORBIDDEN_PREFIX not in path.read_text(encoding="utf-8"), path
    b = _binding()
    assert b["kernel_prefix"] == PREFIX41
    assert FORBIDDEN_PREFIX in b["prefix_derivation"]["forbidden_values"]
    assert b["prefix_derivation"]["measured_value"] == PREFIX41
    # derivation procedure: prefix = first 16 hex of the kernel sha256
    assert b["kernel_sha"][:16] == PREFIX41


def test_no_private_tmp_runtime_dependency():
    for path in (BOOT, CAPTURE):
        text = path.read_text(encoding="utf-8")
        assert "/private/tmp/unixnu-offline-audits" not in text, path
        assert "evidence/tools" in text or '"evidence" / "tools"' in text, path


# ---------------------------------------------------------------------------
# gate 1: boot_args closure (null refuse / hash mismatch refuse / positive)
# ---------------------------------------------------------------------------

def test_boot_args_null_keys_refuse(tmp_path):
    mod = _load(BOOT, "exp41_boot_null")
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
    mod = _load(BOOT, "exp41_boot_mismatch")
    blob = b"\x00" * 64 + ARGS_STRING + b"\x00"
    (tmp_path / "boot-args.bin").write_bytes(blob)
    b = dict(_binding())
    b["boot_args_sha256"] = hashlib.sha256(blob + b"x").hexdigest()
    b["boot_args_expected_bytes"] = ARGS_STRING.decode()
    with pytest.raises(SystemExit):
        mod.verify_boot_args(tmp_path, b)


def test_boot_args_expected_string_absent_refuses(tmp_path):
    mod = _load(BOOT, "exp41_boot_absent")
    blob = b"\x00" * 64 + b"-v serial=3 cpus=2 debug=0x8 rd=md0" + b"\x00"
    (tmp_path / "boot-args.bin").write_bytes(blob)
    b = dict(_binding())
    b["boot_args_sha256"] = hashlib.sha256(blob).hexdigest()
    b["boot_args_expected_bytes"] = ARGS_STRING.decode()
    with pytest.raises(SystemExit):
        mod.verify_boot_args(tmp_path, b)


def test_boot_args_matching_hash_and_string_passes(tmp_path):
    mod = _load(BOOT, "exp41_boot_pass")
    blob = b"\x00" * 64 + ARGS_STRING + b"\x00"
    (tmp_path / "boot-args.bin").write_bytes(blob)
    b = dict(_binding())
    b["boot_args_sha256"] = hashlib.sha256(blob).hexdigest()
    b["boot_args_expected_bytes"] = ARGS_STRING.decode()
    mod.verify_boot_args(tmp_path, b)  # must not raise


def test_boot_args_missing_file_refuses(tmp_path):
    mod = _load(BOOT, "exp41_boot_missing")
    b = dict(_binding())
    b["boot_args_sha256"] = "0" * 64
    b["boot_args_expected_bytes"] = ARGS_STRING.decode()
    with pytest.raises(SystemExit, match="missing"):
        mod.verify_boot_args(tmp_path, b)


# ---------------------------------------------------------------------------
# experiment-package backfill locks: every package_* / img_* / boot_args /
# kernel_artifact / build_provenance key must carry the value measured from
# package run 49089541462 (artifact 16666053101, digest download-verified).
# Constants are the measured evidence, not guesses; the physical package
# lives outside the repository, so CI locks the pins and a local-only test
# re-verifies the real files when the volume is present.
# ---------------------------------------------------------------------------

PACKAGE_PINS = {
    "package_run_id": 49089541462,
    "package_head_sha": "02b9340026b6c6559f9f55aac6349f94d3def39b",
    "package_artifact_id": 16666053101,
    "package_artifact_digest":
        "sha256:17265b95b6caa61973fa22b68accf8f3a44995ce5b52a642df76fc66a97073d8",
    "package_manifest_sha256":
        "eb06ce8fc2312fed5abd4ddc27d94c48c4809c8adb0d0c7a23e7c27fc7e7c2ad",
    "package_provenance_sha256":
        "18cfe78f2099c852cca89d83b09375306f5389c865fb082edf0f0ae79b406862",
    "kernel_artifact_sha256":
        "42495de7a4d877a98f60533e0bd98101108add59c908c50e83f504379614515e",
    "build_provenance_sha256":
        "c97630f3bf6edb72ee1a042d86a969152f51e75e8ab0a353f1c05b34b59a1341",
    "img_size": 56670208,
    "img_sha":
        "06a6bf9fcbd98e6b27be873a4b725833d42229830413fcb7282d5add77538b83",
    "boot_args_sha256":
        "c27f36b9c30f52d5b60539bf0e025d6c0d4b2ce2ef6a4fe9623ab621e09751c8",
}
UNPACKED = pathlib.Path(
    "/Volumes/Mobile/UniXNU-build/artifacts/49089541462/ramboot-unpacked")


def test_binding_package_values_pinned():
    b = _binding()
    for key, want in PACKAGE_PINS.items():
        assert b[key] == want, key
    assert b["boot_args_expected_bytes"] == ARGS_STRING.decode()
    assert b["img"] == str(UNPACKED / "boot3.img")
    assert b["kernel"] == str(UNPACKED / "kernel.macho")
    # package source must pair with the native pin head (same-SHA gate)
    assert b["package_head_sha"] == b["native_head_sha"]
    # exp41 kernel/prefix/baseline pins (measured backfill, fresh checked)
    assert b["kernel_sha"] == (
        "468a4f48f01ea4e22e2c87dbf33fea20661640fd6b167b6c7c3d2b151b954d36")
    assert b["kernel_size"] == 13434992
    assert b["kernel_prefix"] == PREFIX41
    # FINAL single-entry whitelist (P4 closed 2026-12-13 22:08 CST by
    # the double read-only staging probe, byte-equal to the frozen page)
    assert b["baseline_allowed"] == [
        "76649042c6a32a36540f1ec28e24bef4c8a483ee6ffa89a8e8670550ed56453c"]
    # BOUND flip contract (mother invariant, both directions): bound must
    # equal the emptiness of bound_blockers. The exp41 draft binding is
    # bound=false with registered blockers; after the READY closure the
    # same invariant keeps a future blocker re-registration honest.
    assert b["bound"] == (len(b["bound_blockers"]) == 0)
    # one-way dra semantics (domain-1 hardening batch, supersedes the
    # four-gap conjunction): device_run_allowed=True implies bound=True;
    # bound=False implies device_run_allowed=False; bound=True places no
    # requirement on dra. Design invariant source: exp41 run-plan :32
    # (dra=false until the G8 window) / :137 (immediately write dra=false
    # back after the exactly-once boot) / :60 (retry rule: none). The G6
    # BOUND flip is a
    # three-key diff (bound/bound_blockers/notes.bound) and never touches
    # dra; dra=true exists only in the G8 window and implies bound=true.
    if b.get("device_run_allowed") is True:
        assert b["bound"] is True, (
            "device_run_allowed=true 仅在 BOUND 态合法(单向蕴含):"
            "dra=true 而 bound=false 违反 run-plan dra 纪律")
    if b["bound"] is False:
        assert b.get("device_run_allowed") is False, (
            "UNBOUND 态 device_run_allowed 必须为 false(run-plan :32 授权前提)")


def test_binding_doc_pins_equal_head_blobs():
    # anti-staleness lock (mother shape, exp40 keys): the decoder pin must
    # track the landed HEAD blob (pin convention: committed blob only,
    # never working tree). exp41 carries a non-null design_doc (DESIGN.md
    # pre-registered criteria); the null-pair branch stays as the mother
    # shape guard, and the non-null design_doc must come with a
    # HEAD-tracking pin, never a stale one.
    import subprocess
    b = _binding()
    pairs = [("decoder_sha256", b["decoder"])]
    if b["design_doc"] is not None:
        pairs.append(("design_doc_sha256", b["design_doc"]))
    else:
        assert b["design_doc_sha256"] is None
    for key, rel in pairs:
        blob = subprocess.run(
            ["git", "-C", str(ROOT), "show", "HEAD:" + rel],
            check=True, capture_output=True).stdout
        assert b[key] == hashlib.sha256(blob).hexdigest(), key


def test_boot_args_real_pin_rejects_synthetic_blob(tmp_path):
    mod = _load(BOOT, "exp41_boot_realpin")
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
    mod = _load(BOOT, "exp41_boot_realobj")
    b = _binding()
    raw = (UNPACKED / "boot-args.bin").read_bytes()
    assert len(raw) == 384
    assert hashlib.sha256(raw).hexdigest() == b["boot_args_sha256"]
    # C string anchored at 0x6c, NUL-terminated (binding boot_args_note)
    assert raw[0x6c:0x6c + len(ARGS_STRING)] == ARGS_STRING
    assert raw[0x6c + len(ARGS_STRING)] == 0
    mod.verify_boot_args(UNPACKED, b)  # must not raise


@pytest.mark.skipif(not (UNPACKED / "boot3.img").exists(),
                    reason="physical experiment package volume not mounted")
def test_real_package_img_kernel_embedded_prefix():
    # selftest green_real_img_kernel_embedded_prefix, mechanized: the
    # physical package objects match the binding pins and the embedded
    # Y35AXNU1@0xa68 + 8-byte prefix@0xa70 equals kernel_prefix
    b = _binding()
    blob = (UNPACKED / "boot3.img").read_bytes()
    assert len(blob) == b["img_size"]
    assert hashlib.sha256(blob).hexdigest() == b["img_sha"]
    ksha = hashlib.sha256(
        (UNPACKED / "kernel.macho").read_bytes()).hexdigest()
    assert ksha == b["kernel_sha"]
    off = blob.find(b"Y35AXNU1")
    assert off == 0xA68
    assert blob[off + 8:off + 16].hex() == b["kernel_prefix"] == PREFIX41


def test_real_baseline_pages_match_binding():
    # exp41 FINAL whitelist (P4 closed 2026-12-13 22:08 CST): the single
    # frozen git-tracked exp-40 page (last real boot on this device line);
    # it must hash into the binding whitelist, and the whitelist must
    # contain nothing else. The double read-only staging probe measured
    # both pages byte-equal to it; any future member change needs a fresh
    # probe measurement, never from memory.
    b = _binding()
    seen = set()
    for ev in (EV40,):
        raw = (ev / "captures/candidate-page.bin").read_bytes()
        assert len(raw) == 69632
        digest = hashlib.sha256(raw).hexdigest()
        assert digest in set(b["baseline_allowed"]), ev
        seen.add(digest)
    assert seen == set(b["baseline_allowed"])


@pytest.mark.skipif(not (UNPACKED / "boot3.img").exists(),
                    reason="physical experiment package volume not mounted")
def test_boot_main_wrong_img_sha_refuses_before_device_access(tmp_path):
    # selftest red_boot_main_wrong_img_sha_sandbox, mechanized with a
    # synthetic wrong-size image (no second physical package needed):
    # the image gate must refuse before any device access
    mod = _load(BOOT, "exp41_boot_main_wrongimg")
    b = dict(_binding())
    b["bound"] = True
    b["device_run_allowed"] = True
    b["authorization"] = "G8-window-ref"
    img_blob = b"\x00" * 128
    img = tmp_path / "boot3.img"
    img.write_bytes(img_blob)
    kernel = tmp_path / "kernel.macho"
    kernel.write_bytes(b"k")
    b["img"] = str(img)
    b["kernel"] = str(kernel)
    # binding pins stay at the real package values: size/sha mismatch
    rec = _sandbox(tmp_path, mod, b)
    with pytest.raises(SystemExit, match="image mismatch"):
        mod.main()
    assert not rec.exists(), "device accessed despite image mismatch"
    assert not (tmp_path / ".device.lock").exists()


# ---------------------------------------------------------------------------
# gate 1 hardening (18778 four-way audit items 3): the expected boot-args
# string must appear as a NUL-delimited C string, never as a loose substring.
# A cpus=1 token followed by cpus=2, or a cpus=12 superstring, must refuse
# even when the file hash matches the pinned value.
# ---------------------------------------------------------------------------

def test_boot_args_trailing_second_assignment_refuses(tmp_path):
    mod = _load(BOOT, "exp41_boot_trailing")
    blob = (b"\x00" * 64 + ARGS_STRING
            + b" cpus=2" + b"\x00")
    (tmp_path / "boot-args.bin").write_bytes(blob)
    b = dict(_binding())
    b["boot_args_sha256"] = hashlib.sha256(blob).hexdigest()
    b["boot_args_expected_bytes"] = ARGS_STRING.decode()
    with pytest.raises(SystemExit):
        mod.verify_boot_args(tmp_path, b)


def test_boot_args_superstring_cpus12_refuses(tmp_path):
    mod = _load(BOOT, "exp41_boot_super")
    bad = ARGS_STRING.replace(b"cpus=1", b"cpus=12")
    blob = b"\x00" * 64 + bad + b"\x00"
    (tmp_path / "boot-args.bin").write_bytes(blob)
    b = dict(_binding())
    b["boot_args_sha256"] = hashlib.sha256(blob).hexdigest()
    b["boot_args_expected_bytes"] = ARGS_STRING.decode()
    with pytest.raises(SystemExit):
        mod.verify_boot_args(tmp_path, b)


def test_boot_args_non_string_expected_refuses(tmp_path):
    mod = _load(BOOT, "exp41_boot_intkey")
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
    mod = _load(BOOT, "exp41_boot_tools_ok")
    mod.verify_external_tools(ROOT, _binding())  # must not raise


def test_external_tools_tamper_refuses(tmp_path):
    mod = _load(BOOT, "exp41_boot_tools_bad")
    tools = tmp_path / "evidence" / "tools"
    tools.mkdir(parents=True)
    for name in ("fb2.py", "usb_watch.py"):
        shutil.copyfile(TOOLS / name, tools / name)
    victim = tools / "fb2.py"
    victim.write_bytes(victim.read_bytes() + b"\n# tampered\n")
    with pytest.raises(SystemExit):
        mod.verify_external_tools(tmp_path, _binding())


def test_capture_verifies_tools_too(tmp_path):
    mod = _load(CAPTURE, "exp41_capture_tools")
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
    mod = _load(BOOT, "exp41_boot_proto")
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
    # lock release stays in the finally block, and only ever removes this
    # generation: quarantine rename + inode identity + guarded removal +
    # generation-checked ledger close (lock hardening batch, semantic
    # contract instead of the old os.remove(lock) literal)
    fin = text[text.index("finally:"):]
    assert "os.replace(" in fin
    assert "os.remove(" in fin
    assert "lock_generation" in fin
    assert "FileNotFoundError" in fin


def test_bound_false_refuses_before_any_device_access():
    mod = _load(BOOT, "exp41_boot_bound")
    b = _binding()
    # refusal control no longer depends on the live binding being unbound:
    # after the BOUND flip the real binding is True, so the negative leg
    # constructs bound=False explicitly (gate semantics, not live state).
    b0 = dict(b)
    b0["bound"] = False
    with pytest.raises(SystemExit):
        mod.verify_bound(b0)
    b2 = dict(b)
    b2["bound"] = True
    b2["device_run_allowed"] = True
    b2["authorization"] = "G8-window-ref"
    mod.verify_bound(b2)  # positive control


# ---------------------------------------------------------------------------
# incident 2026-12-12 01:08 CST (18778 audit items 1+2): capture had no BOUND
# gate and no lock precondition, so a bare invocation touched the real device
# (oem y35a panic + get_staged on the then-current page). capture must carry the
# same verify_bound as boot, and must refuse when .device.lock is absent
# (capture only ever runs after a boot that left the lock behind).
# ---------------------------------------------------------------------------

def test_capture_has_same_bound_gate_as_boot():
    mod = _load(CAPTURE, "exp41_capture_bound")
    b = _binding()
    b0 = dict(b)
    b0["bound"] = False  # explicit refusal control, independent of live state
    with pytest.raises(SystemExit, match="not BOUND"):
        mod.verify_bound(b0)
    # condition-3 batch: capture's positive control is the POST-writeback
    # state (dra=false + this run's boot_consumed), not the lifted state
    mod.verify_bound(_post_writeback(b))  # positive control
    b3 = _post_writeback(b)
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
    # entry-script closure (storage audit item 4): real copies placed at
    # the in-repo relative paths inside the tmp worktree, pins re-pointed
    # at the copies so the entry gate passes unless a test tampers them
    entry_dir = tmp_path / "evidence/device-runs/Y35A-EXP-20261213-41"
    entry_dir.mkdir(parents=True)
    entries = {}
    for name, src in (("exp41_boot.py", BOOT), ("exp41_capture.py", CAPTURE)):
        dst = entry_dir / name
        shutil.copyfile(src, dst)
        entries[name] = {
            "path": "evidence/device-runs/Y35A-EXP-20261213-41/" + name,
            "sha256": hashlib.sha256(dst.read_bytes()).hexdigest(),
        }
    # exp41 single-entry whitelist: boot loads the frozen exp-40 page
    # from a WORKTREE-relative path; place the real git-tracked page
    # inside the tmp worktree so the member-judgment gate sees genuine bytes.
    for ev in (EV40,):
        rel = ev.relative_to(ROOT) / "captures/candidate-page.bin"
        dst = tmp_path / rel
        dst.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(ev / "captures/candidate-page.bin", dst)
    # inherited exp40 shape: the binding's template_pins metadata key travels
    # inside entry_scripts and is admitted by the closed-set gate
    entries["template_pins"] = json.loads(json.dumps(
        binding["entry_scripts"]["template_pins"]))
    binding["entry_scripts"] = entries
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
    mod = _load(BOOT, "exp41_boot_main_bound")
    # explicit unbound control: the exp41 draft binding is bound=false
    # today, but after a future READY closure it flips to true; the
    # refusal contract injects bound=False instead of relying on the
    # live file's state (mother semantics kept, gate not state).
    b0 = dict(_binding())
    b0["bound"] = False
    rec = _sandbox(tmp_path, mod, b0)
    with pytest.raises(SystemExit, match="not BOUND"):
        mod.main()
    assert not rec.exists(), "device accessed despite bound=false"


def test_boot_main_null_image_refuses_before_device_access(tmp_path):
    mod = _load(BOOT, "exp41_boot_main_nullimg")
    b = dict(_binding())
    b["bound"] = True
    b["device_run_allowed"] = True
    b["authorization"] = "G8-window-ref"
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
    mod = _load(BOOT, "exp41_boot_main_argsorder")
    b = dict(_binding())
    b["bound"] = True
    b["device_run_allowed"] = True
    b["authorization"] = "G8-window-ref"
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
    mod = _load(CAPTURE, "exp41_capture_main_bound")
    # explicit unbound control, same reason as the boot-side twin above:
    # gate semantics, never the live binding's current bound state.
    b0 = dict(_binding())
    b0["bound"] = False
    rec = _sandbox(tmp_path, mod, b0)
    # single-shot open so a missing gate fails fast on the sentinel instead
    # of burning the real 180s retry loop (protocol locked byte-equal elsewhere)
    mod.open_with_retry = lambda fb2, timeout_s=180: fb2.open_dev()
    with pytest.raises(SystemExit, match="not BOUND"):
        mod.main()
    assert not rec.exists(), "device accessed despite bound=false"


def test_capture_main_missing_lock_refuses_before_device_access(tmp_path):
    mod = _load(CAPTURE, "exp41_capture_main_nolock")
    b = _post_writeback(_binding())
    rec = _sandbox(tmp_path, mod, b)
    mod.open_with_retry = lambda fb2, timeout_s=180: fb2.open_dev()
    assert not (tmp_path / ".device.lock").exists()
    with pytest.raises(SystemExit, match="lock"):
        mod.main()
    assert not rec.exists(), "device accessed without .device.lock"


def test_capture_main_with_lock_reaches_device_step(tmp_path):
    mod = _load(CAPTURE, "exp41_capture_main_lockok")
    b = _post_writeback(_binding())
    rec = _sandbox(tmp_path, mod, b)
    # real boot lock format + PENDING ledger: the admission gate checks
    # run==EXP and the boot trace, a bare run=test line is not a valid lock
    lock_text = ("run=%s\nstarted=2026-12-12T02:00:00Z\nhost=test\npid=4242\n"
                 % mod.EXP)
    (tmp_path / ".device.lock").write_text(lock_text, encoding="utf-8")
    (mod.EV / "device-lock.txt").write_text(
        lock_text + "ended=PENDING\n", encoding="utf-8")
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
    for path, tag in ((BOOT, "exp41_boot_tools_empty"),
                      (CAPTURE, "exp41_capture_tools_empty")):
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
    for path, tag in ((BOOT, "exp41_boot_tools_path"),
                      (CAPTURE, "exp41_capture_tools_path")):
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
    mod = _load(BOOT, "exp41_boot_relimg")
    b = dict(_binding())
    b["bound"] = True
    b["device_run_allowed"] = True
    b["authorization"] = "G8-window-ref"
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
# audit item 8, exp41 reanchor: the capture retry protocol block is
# byte-equal to the exp40 mother (zero new hunks; the two registered
# gate hunks PREFIX_GATE/OKAY_GATE are inherited verbatim). The locked
# invariant is mechanical: exp41 block == exp40 mother block, and the
# mother block minus the two registered hunks must reproduce the 30b
# grandmother block byte-for-byte (chain lock below). Any drift inside
# the block, including a silently added third hunk, fails here.
# ---------------------------------------------------------------------------

RETRY_START = "for attempt in range(1, 4):"
RETRY_END = 'raise SystemExit("no valid capture after 3 attempts")'
PREFIX_GATE_HUNK = (
    '                # exp40 contract addition over the mother: the\n'
    '                # candidate page generation must equal the binding\n'
    '                # kernel_prefix (decode_command_template\n'
    '                # --expect-kernel-prefix discipline mechanized at\n'
    '                # capture time); a foreign-generation page refuses\n'
    '                # fail-closed before the success announcement\n'
    '                if prefix != b["kernel_prefix"]:\n'
    '                    raise SystemExit(\n'
    '                        "candidate page prefix %s != binding kernel_prefix %s; refusing"\n'
    '                        % (prefix, b["kernel_prefix"]))\n'
)


def _retry_block(text):
    return text[text.index(RETRY_START):text.index(RETRY_END) + len(RETRY_END)]


def test_mother_capture_retry_block_equals_grandmother_plus_hunks():
    # chain lock (inherited exp40 registration): the exp40 mother block
    # minus the two registered gate hunks must reproduce the exp-30b
    # grandmother block byte-for-byte. The exp30b==exp31 link stays
    # locked in the exp40 contract file.
    mblock = _retry_block((EV40 / "exp40_capture.py").read_text(
        encoding="utf-8"))
    gblock = _retry_block((EV30B / "exp30b_capture.py").read_text(
        encoding="utf-8"))
    assert mblock.count(PREFIX_GATE_HUNK) == 1
    assert mblock.count(OKAY_GATE_HUNK) == 1
    stripped = mblock.replace(OKAY_GATE_HUNK, "", 1).replace(
        PREFIX_GATE_HUNK, "", 1)
    assert stripped == gblock, \
        "exp40 mother retry block drifted beyond the two registered hunks"


# four-gap hardening batch: the OKAY gate is the second registered pure
# insertion inside the retry block (a non-OKAY terminal tag on a full-size
# residual page takes the retry path, never the success announcement).
OKAY_GATE_HUNK = (
    '            # exp40 contract addition over the mother (OKAY gate): a\n'
    '            # non-OKAY terminal tag on a full-size residual page must\n'
    '            # take the retry path, never the success announcement\n'
    '            if tag != b"OKAY":\n'
    '                out("capture rejected: tag=%r size=%d, retrying" % (tag, size))\n'
    '                time.sleep(10)\n'
    '                continue\n'
)


def test_capture_retry_block_byte_equal_to_mother():
    # exp41 adds ZERO new hunks: the retry block must equal the exp40
    # mother block byte-for-byte, with both inherited registered gate
    # hunks present exactly once (any drift, including a silently added
    # third hunk, fails the byte equality).
    cblock = _retry_block(CAPTURE.read_text(encoding="utf-8"))
    mblock = _retry_block((EV40 / "exp40_capture.py").read_text(
        encoding="utf-8"))
    assert cblock.count(PREFIX_GATE_HUNK) == 1, \
        "the inherited prefix-gate hunk must appear exactly once"
    assert cblock.count(OKAY_GATE_HUNK) == 1, \
        "the inherited OKAY-gate hunk must appear exactly once"
    assert cblock == mblock, \
        "exp41 retry block must be byte-equal to the exp40 mother"


# ---------------------------------------------------------------------------
# inherited exp40 structural adaptation 2: candidate-page prefix judgment
# (dedicated lock). A foreign-generation page must refuse fail-closed BEFORE the
# success announcement; the finally block must still release THIS
# generation's lock; no "candidate sha256=" line may ever be announced on
# refusal. Three assertions, one contract.
# ---------------------------------------------------------------------------

def _capture_page_env(tmp_path, mod, page_prefix, tag="OKAY", size=69632):
    """BOUND, lock-admitted sandbox whose fb2 file body stages a full
    69632-byte candidate page carrying the given 8-byte prefix at
    0x10008. The fake lives as the evidence/tools/fb2.py FILE ITSELF with
    its sha re-pinned (inherited selftest discipline): the entry scripts pop
    sys.modules["fb2"] and import from TOOLS, so a sys.modules-injected
    fake would be discarded and the real fb2 imported instead.
    """
    rec, lock_text = _capture_lock_env(tmp_path, mod)
    # four-gap batch: tag/size parameterized (defaults = the original
    # OKAY full-size page); a short page carries no prefix slot at all
    prefix_line = ("    raw[0x10008:0x10010] = bytes.fromhex(%r)\n" % page_prefix
                   if size >= 0x10010 else "")
    fake = (
        "import pathlib\n"
        "def open_dev(*a, **k): return object()\n"
        "def cmd(d, payload, timeout=5000): return b'OKAY', b'staged', ''\n"
        "def get_staged(d, path, timeout=0):\n"
        "    raw = bytearray(%d)\n"
        "    raw[0:8] = b'Y35ACIN2'\n" % size
        + prefix_line +
        "    pathlib.Path(path).write_bytes(bytes(raw))\n"
        "    return b'%s', b'', '', %d\n" % (tag, size)
    )
    fake_path = tmp_path / "evidence" / "tools" / "fb2.py"
    fake_path.write_text(fake, encoding="utf-8")
    bpath = tmp_path / "binding.json"
    b = json.loads(bpath.read_text())
    b["external_tools"]["fb2.py"]["sha256"] = hashlib.sha256(
        fake_path.read_bytes()).hexdigest()
    bpath.write_text(json.dumps(b), encoding="utf-8")
    import sys
    sys.modules.pop("fb2", None)
    return rec, lock_text


def test_capture_real_prefix_candidate_passes_and_releases(tmp_path):
    mod = _load(CAPTURE, "exp41_capture_prefix_ok")
    rec, lock_text = _capture_page_env(tmp_path, mod, PREFIX41)
    mod.main()  # must return normally
    cand = mod.OUT / "candidate-page.bin"
    assert cand.exists()
    raw = cand.read_bytes()
    assert len(raw) == 69632
    assert raw[0x10008:0x10010].hex() == PREFIX41
    assert not (tmp_path / ".device.lock").exists()
    ledger = (mod.EV / "device-lock.txt").read_text(encoding="utf-8")
    assert ledger.startswith(lock_text) and "ended=2" in ledger
    tr = (mod.EV / "exp41-capture-transcript.txt").read_text(encoding="utf-8")
    assert "candidate sha256=" in tr


def test_capture_foreign_prefix_refuses_fail_closed(tmp_path):
    mod = _load(CAPTURE, "exp41_capture_prefix_bad")
    rec, lock_text = _capture_page_env(tmp_path, mod, FORBIDDEN_PREFIX)
    with pytest.raises(SystemExit, match="candidate page prefix"):
        mod.main()
    # assertion 1: refusal came from the prefix gate (match above), and
    # assertion 2: finally still released THIS generation's lock
    assert not (tmp_path / ".device.lock").exists(), \
        "finally must release this generation even on prefix refusal"
    # assertion 3: the success announcement was never emitted
    tr = (mod.EV / "exp41-capture-transcript.txt").read_text(encoding="utf-8")
    assert "candidate sha256=" not in tr, \
        "success announcement must be withheld before the prefix refusal"
    ledger = (mod.EV / "device-lock.txt").read_text(encoding="utf-8")
    assert ledger.startswith(lock_text) and "ended=2" in ledger


# ---------------------------------------------------------------------------
# CI wiring: the new contract must run on the runner, and every declared
# input must stay watched (declaration-driven, same rule as GATE_INPUTS)
# ---------------------------------------------------------------------------

BOOT_CAPTURE_INPUTS = (
    "evidence/device-runs/Y35A-EXP-20261213-41/exp41_boot.py",
    "evidence/device-runs/Y35A-EXP-20261213-41/exp41_capture.py",
    "evidence/device-runs/Y35A-EXP-20261213-41/exp41-binding.json",
    "evidence/device-runs/Y35A-EXP-20261212-40/exp40_boot.py",
    "evidence/device-runs/Y35A-EXP-20261212-40/exp40_capture.py",
    "evidence/device-runs/Y35A-EXP-20261212-40/captures/candidate-page.bin",
    "evidence/device-runs/Y35A-EXP-20261210-30B/exp30b_boot.py",
    "evidence/device-runs/Y35A-EXP-20261210-30B/exp30b_capture.py",
    "evidence/tools/fb2.py",
    "evidence/tools/usb_watch.py",
    ".github/workflows/unixnu-validation.yml",
)


def test_new_contract_really_reads_its_declared_inputs():
    text = (ROOT / "tests/test_y35a_exp41_boot_capture.py").read_text(
        encoding="utf-8")
    # inputs reached via EV41/EV40/EV30B/TOOLS joins appear as directory literals
    for token in ("Y35A-EXP-20261213-41", "Y35A-EXP-20261212-40",
                  "Y35A-EXP-20261210-30B",
                  "exp41_boot.py", "exp41_capture.py", "exp41-binding.json",
                  "exp40_boot.py", "exp40_capture.py", "candidate-page.bin",
                  "exp30b_boot.py", "exp30b_capture.py",
                  "evidence/tools", "fb2.py", "usb_watch.py",
                  ".github/workflows/unixnu-validation.yml"):
        assert token in text, token


def test_validation_pytest_manifest_lists_new_contract():
    wf = (ROOT / ".github/workflows/unixnu-validation.yml").read_text(
        encoding="utf-8")
    assert "tests/test_y35a_exp41_boot_capture.py" in wf


def test_binding_manifest_count_matches_workflow_list():
    # pair-consistency contract (2026-12-12 16:41 CST revision): the
    # binding count must equal the workflow focused list in the COMMITTED
    # generation — HEAD workflow blob against HEAD binding blob. Both
    # live sides are shared by concurrent batches (an in-flight batch may
    # add a focused-test entry to the working-tree workflow and bump the
    # live binding count at different moments), so comparing either live
    # side made this contract flap with the other batch's half-landed
    # edits (miniamfi 43→44). The committed pair is what CI enforces; a
    # batch landing only one side of the pair turns THIS test red at its
    # own commit, which is the intended gate. HEAD-blob staleness of the
    # binding's other pins is covered by the doc-pin/package-pin locks.
    import re
    import subprocess
    def _head(rel):
        return subprocess.run(
            ["git", "-C", str(ROOT), "show", "HEAD:" + rel],
            check=True, capture_output=True).stdout
    wf = _head(".github/workflows/unixnu-validation.yml").decode("utf-8")
    step = wf[wf.index("Run focused verifier tests"):]
    files = re.findall(r"tests/test_[A-Za-z0-9_]+\.py", step)
    b = json.loads(_head(
        "evidence/device-runs/Y35A-EXP-20261213-41/exp41-binding.json"))
    assert b["probe_gate"]["validation_pytest_manifest_files"] == len(files), (
        len(files), b["probe_gate"]["validation_pytest_manifest_files"])

# ---------------------------------------------------------------------------
# storage audit P1 batch (2026-12-12 02:10 CST, four items):
#   1. boot_sent must be set BEFORE the boot command is sent: an exception
#      after the request went out must count as post-boot (lock stays, no
#      second-boot entry via aborted=pre-boot);
#   2. lock creation must be atomic (O_CREAT|O_EXCL), not exists()+write;
#   3. capture finally must only remove its own lock generation; boot's
#      pre-boot abort cleanup likewise must not remove a foreign lock;
#   4. both entry scripts' own hashes must be pinned in the binding and
#      verified before any device access (run plan :90 closure).
# ---------------------------------------------------------------------------

def test_boot_sent_flag_precedes_boot_command():
    text = BOOT.read_text(encoding="utf-8")
    flag = text.index("boot_sent = True")
    send = text.index('fb2.cmd(d, b"boot"')
    assert flag < send, "boot_sent must be set before the boot request is sent"


def test_boot_lock_created_with_o_excl():
    text = BOOT.read_text(encoding="utf-8")
    assert "os.O_CREAT | os.O_EXCL" in text, "lock creation must be atomic"


def _boot_device_env(tmp_path, mod, monkeypatch, boot_raises=True):
    """Full valid front-gate environment so main() reaches the device step.

    Real exp-40 baseline page passes the freshness gate; image/kernel/
    boot-args are synthetic tmp objects with re-pinned hashes (this fixture
    tests lock/ordering behavior, not the package pins, which are locked
    against the real package elsewhere). fb2 is a full fake: G0 answers,
    staged baseline upload, download OKAY, then boot either raises after
    the request (post-send failure) or returns OKAY.
    """
    b = dict(_binding())
    b["bound"] = True
    b["device_run_allowed"] = True
    b["authorization"] = "G8-window-ref"
    rec = _sandbox(tmp_path, mod, b)
    b = json.loads((tmp_path / "binding.json").read_text())
    prefix = b["kernel_prefix"]
    img_blob = b"\x00" * 0xA68 + b"Y35AXNU1" + bytes.fromhex(prefix) + b"\x00" * 64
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
    # CI portability (validation 48847756199 red): boot bakes WORKTREE as a
    # machine-local absolute path at import and derives BASELINE_SRC from
    # it; _sandbox repoints mod.WORKTREE at tmp but BASELINE_SRC kept the
    # local path, which does not exist on a runner. Re-derive it from the
    # repo-relative EV40 (the page is git-tracked, present in any checkout).
    monkeypatch.setattr(mod, "BASELINE_SRC", EV40 / "captures/candidate-page.bin")
    baseline = (EV40 / "captures/candidate-page.bin").read_bytes()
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
    ) % (str(EV40 / "captures/candidate-page.bin"),
         "raise RuntimeError('simulated post-send failure')" if boot_raises
         else "return b'OKAY', b'', ''")
    sentinel = tmp_path / "evidence" / "tools" / "fb2.py"
    sentinel.write_text(fake, encoding="utf-8")
    b["external_tools"]["fb2.py"]["sha256"] = hashlib.sha256(
        sentinel.read_bytes()).hexdigest()
    (tmp_path / "binding.json").write_text(json.dumps(b), encoding="utf-8")
    mod.ALT_LOCK = tmp_path / "alt-device.lock"
    import sys
    import types
    monkeypatch.setattr(mod, "subprocess", types.SimpleNamespace(
        Popen=lambda *a, **k: None, DEVNULL=-3))
    sys.modules.pop("fb2", None)
    assert len(baseline) == 69632
    return rec


def test_boot_post_send_failure_keeps_lock(tmp_path, monkeypatch):
    mod = _load(BOOT, "exp41_boot_postsend")
    _boot_device_env(tmp_path, mod, monkeypatch, boot_raises=True)
    with pytest.raises(RuntimeError, match="post-send"):
        mod.main()
    lock = tmp_path / ".device.lock"
    assert lock.exists(), "post-send failure must keep the lock (no second-boot entry)"
    ledger = (mod.EV / "device-lock.txt").read_text(encoding="utf-8")
    assert "aborted=pre-boot" not in ledger
    assert "ended=PENDING" in ledger


def test_boot_pre_boot_abort_keeps_foreign_lock(tmp_path, monkeypatch):
    mod = _load(BOOT, "exp41_boot_foreignlock")
    _boot_device_env(tmp_path, mod, monkeypatch, boot_raises=True)
    real_open = None
    import sys
    # after the lock is created, a foreign generation replaces it before
    # the device open fails: cleanup must not remove a lock it no longer owns
    foreign = "run=OTHER-GENERATION\npid=999999\n"
    orig_main_open = None
    fake_tools = tmp_path / "evidence" / "tools"
    fb2_path = fake_tools / "fb2.py"
    text = fb2_path.read_text(encoding="utf-8")
    text = text.replace(
        "    REC.write_text('open_dev called')\n    return Dev()",
        "    REC.write_text('open_dev called')\n"
        "    pathlib.Path(%r).write_text(%r)\n"
        "    raise SystemExit('sentinel: open failed after foreign lock')"
        % (str(tmp_path / ".device.lock"), foreign))
    fb2_path.write_text(text, encoding="utf-8")
    b = json.loads((tmp_path / "binding.json").read_text())
    b["external_tools"]["fb2.py"]["sha256"] = hashlib.sha256(
        fb2_path.read_bytes()).hexdigest()
    (tmp_path / "binding.json").write_text(json.dumps(b), encoding="utf-8")
    sys.modules.pop("fb2", None)
    with pytest.raises(SystemExit, match="foreign lock"):
        mod.main()
    lock = tmp_path / ".device.lock"
    assert lock.exists(), "foreign-generation lock must survive pre-boot abort cleanup"
    assert lock.read_text(encoding="utf-8") == foreign


def test_capture_foreign_generation_lock_survives(tmp_path):
    mod = _load(CAPTURE, "exp41_capture_foreigngen")
    b = _post_writeback(_binding())
    _sandbox(tmp_path, mod, b)
    lock = tmp_path / ".device.lock"
    lock_text = ("run=%s\nstarted=2026-12-12T02:00:00Z\nhost=test\npid=4242\n"
                 % mod.EXP)
    lock.write_text(lock_text, encoding="utf-8")
    (mod.EV / "device-lock.txt").write_text(
        lock_text + "ended=PENDING\n", encoding="utf-8")
    foreign = ("run=%s\nstarted=2026-12-12T02:05:00Z\nhost=test\npid=9999\n"
               % mod.EXP)

    def steal_then_open(fb2, timeout_s=180):
        lock.write_text(foreign, encoding="utf-8")
        return fb2.open_dev()

    mod.open_with_retry = steal_then_open
    with pytest.raises(SystemExit, match="sentinel"):
        mod.main()
    assert lock.exists(), "capture must not remove a foreign lock generation"
    assert lock.read_text(encoding="utf-8") == foreign


def test_capture_own_generation_lock_removed(tmp_path):
    mod = _load(CAPTURE, "exp41_capture_owngen")
    b = _post_writeback(_binding())
    _sandbox(tmp_path, mod, b)
    lock = tmp_path / ".device.lock"
    lock_text = ("run=%s\nstarted=2026-12-12T02:00:00Z\nhost=test\npid=4242\n"
                 % mod.EXP)
    lock.write_text(lock_text, encoding="utf-8")
    (mod.EV / "device-lock.txt").write_text(
        lock_text + "ended=PENDING\n", encoding="utf-8")
    mod.open_with_retry = lambda fb2, timeout_s=180: fb2.open_dev()
    with pytest.raises(SystemExit, match="sentinel"):
        mod.main()
    assert not lock.exists(), "own-generation lock must still be released in finally"


def test_binding_entry_script_pins_match_files():
    b = _binding()
    entries = b["entry_scripts"]
    # inherited exp40 closed-set shape: exactly the two entry keys plus
    # the template_pins metadata key, nothing else
    assert set(entries) - {"template_pins"} == {"exp41_boot.py", "exp41_capture.py"}
    for name in ("exp41_boot.py", "exp41_capture.py"):
        entry = entries[name]
        assert entry["path"] == (
            "evidence/device-runs/Y35A-EXP-20261213-41/" + name)
        actual = hashlib.sha256((ROOT / entry["path"]).read_bytes()).hexdigest()
        assert entry["sha256"] == actual, name


def test_entry_scripts_closed_set_admits_template_pins(tmp_path):
    # inherited exp40 structural adaptation 1, positive leg: the real binding shape
    # (two entries + template_pins metadata) must pass both verifiers
    for path, tag in ((BOOT, "exp41_boot_entry_pins_ok"),
                      (CAPTURE, "exp41_capture_entry_pins_ok")):
        mod = _load(path, tag)
        b = dict(_binding())
        _sandbox(tmp_path / tag, mod, b)
        b = json.loads((tmp_path / tag / "binding.json").read_text())
        assert "template_pins" in b["entry_scripts"]
        mod.verify_entry_scripts(tmp_path / tag, b)  # must not raise


def test_entry_scripts_missing_key_refuses(tmp_path):
    for path, tag in ((BOOT, "exp41_boot_entry_missing"),
                      (CAPTURE, "exp41_capture_entry_missing")):
        mod = _load(path, tag)
        b = dict(_binding())
        b["entry_scripts"] = {}
        with pytest.raises(SystemExit, match="entry_scripts"):
            mod.verify_entry_scripts(tmp_path, b)


def test_entry_scripts_tamper_refuses_before_device_access(tmp_path):
    mod = _load(BOOT, "exp41_boot_entry_tamper")
    b = dict(_binding())
    b["bound"] = True
    b["device_run_allowed"] = True
    b["authorization"] = "G8-window-ref"
    rec = _sandbox(tmp_path, mod, b)
    # _sandbox copies the real entry scripts with re-pinned hashes; flip
    # one byte of the boot copy and the gate must refuse before device use
    copy = tmp_path / "evidence/device-runs/Y35A-EXP-20261213-41/exp41_boot.py"
    copy.write_bytes(copy.read_bytes() + b"\n# tampered\n")
    with pytest.raises(SystemExit, match="entry script"):
        mod.main()
    assert not rec.exists(), "device accessed despite entry-script drift"


# ---------------------------------------------------------------------------
# lock hardening batch (storage audit residual P1/P2 + 18778 six-gap audit,
# three decidable items): capture lock admission must parse run= and match
# the boot PENDING ledger; lock release must survive a replace race; pin
# verifiers must refuse path aliases, all-zero pins and extra entries.
# ---------------------------------------------------------------------------

def _capture_lock_env(tmp_path, mod, lock_text=None):
    """BOUND sandbox with a real-format lock and matching PENDING ledger.

    The boot lock format is run=EXP + started + host + pid, and boot writes
    EV/device-lock.txt = lock_text + ended=PENDING. This fixture recreates
    that pair so capture's admission gate has a legitimate positive control.
    condition-3 batch: the binding is in the POST-writeback state (boot's
    exactly-once close already ran), which is what capture now requires.
    """
    b = _post_writeback(_binding())
    rec = _sandbox(tmp_path, mod, b)
    if lock_text is None:
        lock_text = ("run=%s\nstarted=2026-12-12T02:00:00Z\nhost=test\npid=4242\n"
                     % mod.EXP)
    (tmp_path / ".device.lock").write_text(lock_text, encoding="utf-8")
    (mod.EV / "device-lock.txt").write_text(
        lock_text + "ended=PENDING\n", encoding="utf-8")
    mod.open_with_retry = lambda fb2, timeout_s=180: fb2.open_dev()
    return rec, lock_text


def test_capture_foreign_experiment_lock_refuses_before_device_access(tmp_path):
    mod = _load(CAPTURE, "exp41_capture_foreignexp")
    foreign = "run=exp-99-foreign\nstarted=2026-12-12T01:00:00Z\nhost=test\npid=1\n"
    rec, _ = _capture_lock_env(tmp_path, mod, lock_text=foreign)
    with pytest.raises(SystemExit, match="run="):
        mod.main()
    assert not rec.exists(), "device accessed despite a foreign-experiment lock"
    assert (tmp_path / ".device.lock").read_text(encoding="utf-8") == foreign


def test_capture_stale_ledger_lock_refuses_before_device_access(tmp_path):
    mod = _load(CAPTURE, "exp41_capture_staleledger")
    rec, lock_text = _capture_lock_env(tmp_path, mod)
    # right experiment, but the boot ledger already closed this generation:
    # a leftover/replayed lock must not admit a capture run
    (mod.EV / "device-lock.txt").write_text(
        lock_text + "ended=2026-12-12T02:10:00Z\n", encoding="utf-8")
    with pytest.raises(SystemExit, match="PENDING"):
        mod.main()
    assert not rec.exists(), "device accessed despite a stale boot ledger"
    assert (tmp_path / ".device.lock").exists(), "stale foreign lock must survive"


def test_capture_ledger_mismatch_lock_refuses_before_device_access(tmp_path):
    mod = _load(CAPTURE, "exp41_capture_ledgermismatch")
    rec, _ = _capture_lock_env(tmp_path, mod)
    # the ledger records a different generation than the lock on disk: the
    # lock was replaced after boot, capture must refuse instead of adopting it
    other = ("run=%s\nstarted=2026-12-12T01:59:59Z\nhost=test\npid=4243\n"
             % mod.EXP)
    (mod.EV / "device-lock.txt").write_text(
        other + "ended=PENDING\n", encoding="utf-8")
    with pytest.raises(SystemExit, match="ledger"):
        mod.main()
    assert not rec.exists(), "device accessed despite lock/ledger mismatch"
    assert (tmp_path / ".device.lock").exists()


def test_capture_release_race_keeps_new_generation_lock(tmp_path, monkeypatch):
    mod = _load(CAPTURE, "exp41_capture_releaserace")
    rec, lock_text = _capture_lock_env(tmp_path, mod)
    lock = tmp_path / ".device.lock"
    new_gen = lock_text.replace("pid=4242", "pid=7777")
    import os as _os

    def create_new_generation():
        # fair race model: boot creates its lock with O_CREAT|O_EXCL, so a
        # concurrent runner's new generation can only land AFTER this
        # generation's unlink succeeds. Inject exactly that interleaving:
        # the destructive op removes our own generation, then the new
        # runner's create lands before the finally block finishes.
        fd = _os.open(str(lock), _os.O_CREAT | _os.O_EXCL | _os.O_WRONLY, 0o644)
        with _os.fdopen(fd, "w") as f:
            f.write(new_gen)

    # shared destructive-op race (fires on os.remove(lock) in the old
    # implementation and on os.replace(lock, quarantine) in the hardened
    # one -- same semantic interleaving for both); module-local os facade
    # keeps pathlib/pytest on the real os module
    wr, wp, fired = _destructive_race(lock, create_new_generation, after=True)
    _os_facade(mod, monkeypatch, remove=wr, replace=wp)
    with pytest.raises(SystemExit, match="sentinel"):
        mod.main()
    assert fired["done"]
    assert lock.exists(), "release race must not unlink a newer lock generation"
    assert lock.read_text(encoding="utf-8") == new_gen
    ledger = (mod.EV / "device-lock.txt").read_text(encoding="utf-8")
    # our own generation DID complete its removal, so closing OUR ledger
    # record is correct; the lock-side contract is that the newer
    # generation's lock survives (asserted above) and the newer
    # generation's ledger is never touched (window-3 test locks that)
    assert ledger.startswith(lock_text) and "ended=2" in ledger


def test_entry_scripts_third_key_refuses(tmp_path):
    for i, (path, tag) in enumerate(((BOOT, "exp41_boot_entry_third"),
                                     (CAPTURE, "exp41_capture_entry_third"))):
        root = tmp_path / ("case%d" % i)
        mod = _load(path, tag)
        b = dict(_binding())
        _sandbox(root, mod, b)
        b = json.loads((root / "binding.json").read_text())
        # a THIRD entry backed by a real file with its real hash: the
        # missing-file and sha-mismatch branches must not be what rejects
        # it (18778 audit: those made an earlier draft pass for the wrong
        # reason); the closed two-key set itself must refuse the extra
        # key. inherited exp40 shape: the symptom sentence is pinned to the
        # closed-set branch ("exactly the two entry scripts"), never the
        # missing-entry/sha branches; template_pins stays admitted.
        extra = root / "evidence/device-runs/Y35A-EXP-20261213-41/exp41_extra.py"
        extra.write_text("# extra entry\n", encoding="utf-8")
        b["entry_scripts"]["exp41_extra.py"] = {
            "path": "evidence/device-runs/Y35A-EXP-20261213-41/exp41_extra.py",
            "sha256": hashlib.sha256(extra.read_bytes()).hexdigest(),
        }
        assert "template_pins" in b["entry_scripts"]
        with pytest.raises(SystemExit, match="exactly the two entry scripts"):
            mod.verify_entry_scripts(root, b)


def test_entry_scripts_all_zero_pin_refuses(tmp_path):
    for i, (path, tag) in enumerate(((BOOT, "exp41_boot_entry_zero"),
                                     (CAPTURE, "exp41_capture_entry_zero"))):
        root = tmp_path / ("case%d" % i)
        mod = _load(path, tag)
        b = dict(_binding())
        _sandbox(root, mod, b)
        b = json.loads((root / "binding.json").read_text())
        # real file present, placeholder pin: refusal must come from the
        # hash-comparison branch (message says sha), not file-missing
        b["entry_scripts"]["exp41_boot.py"]["sha256"] = "0" * 64
        with pytest.raises(SystemExit, match="sha"):
            mod.verify_entry_scripts(root, b)


def test_entry_scripts_path_alias_refuses(tmp_path):
    for path, tag in ((BOOT, "exp41_boot_entry_alias"),
                      (CAPTURE, "exp41_capture_entry_alias")):
        mod = _load(path, tag)
        for alias in ("./evidence/device-runs/Y35A-EXP-20261213-41/exp41_boot.py",
                      "evidence/device-runs/Y35A-EXP-20261213-41//exp41_boot.py",
                      "evidence/device-runs/Y35A-EXP-20261213-41/../Y35A-EXP-20261213-41/exp41_boot.py"):
            b = dict(_binding())
            b["entry_scripts"] = json.loads(json.dumps(b["entry_scripts"]))
            b["entry_scripts"]["exp41_boot.py"]["path"] = alias
            with pytest.raises(SystemExit, match="path"):
                mod.verify_entry_scripts(tmp_path, b)


def test_external_tools_path_alias_refuses(tmp_path):
    for path, tag in ((BOOT, "exp41_boot_tools_alias"),
                      (CAPTURE, "exp41_capture_tools_alias")):
        mod = _load(path, tag)
        for alias in ("./evidence/tools/fb2.py",
                      "evidence/tools//fb2.py",
                      "evidence/tools/../tools/fb2.py"):
            b = dict(_binding())
            b["external_tools"] = json.loads(json.dumps(b["external_tools"]))
            b["external_tools"]["fb2.py"]["path"] = alias
            with pytest.raises(SystemExit, match="path"):
                mod.verify_external_tools(tmp_path, b)


def test_binding_probe_gate_test_sha256_matches_head_blob():
    b = _binding()
    gate = b["probe_gate"]
    import subprocess
    blob = subprocess.run(
        ["git", "-C", str(ROOT), "show", "HEAD:" + gate["test"]],
        capture_output=True, check=True).stdout
    actual = hashlib.sha256(blob).hexdigest()
    assert gate["test_sha256"] == actual, "probe_gate test pin drifted from HEAD blob"


def test_binding_probe_gate_test_sha256_nonzero_format():
    b = _binding()
    pin = b["probe_gate"]["test_sha256"]
    assert len(pin) == 64 and set(pin) <= set("0123456789abcdef")
    assert pin != "0" * 64, "all-zero probe_gate pin is a placeholder, not a measurement"


# ---------------------------------------------------------------------------
# lock release hardening batch v2 (58622 ledger sections 65/67, eight-item
# spec; three-party probes reproduced on db9938a): the committed
# stat-then-remove release leaves decidable windows:
#   (1) a replace-type writer swaps a new inode at the lock path AFTER the
#       identity stat and BEFORE os.remove -> the foreign generation is
#       deleted (out-of-protocol writer, fair in this window);
#   (2) a protocol-internal same-generation deletion lands before the
#       removal -> os.remove raises an unguarded FileNotFoundError that
#       masks the original exception and skips transcript.close;
#   (3) a newer generation completes its FULL cycle (create, close ledger,
#       release) after our unlink -> the unconditional ended write
#       overwrites the newer completed ledger;
#   (6) the lock disappears between finally's exists() and os.open ->
#       unguarded FileNotFoundError crash (58622 sixth window, 3x CRASH).
# Hardened shape (quarantine route + residual-window fix batch): rename
# the canonical path to an O_EXCL-claimed pid+random quarantine name
# FIRST, check inode identity on the quarantined file, remove only our own
# inode, restore a foreign inode with os.link, guard every
# FileNotFoundError, and write the ended ledger only when the on-disk
# ledger still records this generation as ended=PENDING, with the whole
# read-check-to-write section under the sidecar flock. Residual windows
# honestly registered (adjudication, not hidden): a ledger writer that
# ignores the advisory sidecar lock can still race the section; the
# canonical path is briefly empty during quarantine so a concurrent
# O_EXCL create can succeed; a foreign restore loses to a create in that
# gap and leaves the quarantine file. boot's except cleanup carries the
# same shape with the original exception chain preserved.
# ---------------------------------------------------------------------------

def _os_facade(mod, monkeypatch, **overrides):
    """Module-local os facade: only this script module sees the overrides.

    Patching mod.os directly would patch the shared global os module and
    poison pathlib/pytest; the facade keeps the race inside the script.
    """
    import os as _os
    import types
    base = dict(
        open=_os.open, read=_os.read, fstat=_os.fstat, stat=_os.stat,
        close=_os.close, fdopen=_os.fdopen, remove=_os.remove,
        unlink=_os.unlink,
        replace=_os.replace, link=_os.link, getpid=_os.getpid,
        uname=_os.uname, urandom=_os.urandom, O_RDONLY=_os.O_RDONLY,
        O_CREAT=_os.O_CREAT, O_EXCL=_os.O_EXCL, O_WRONLY=_os.O_WRONLY,
        O_RDWR=_os.O_RDWR)
    base.update(overrides)
    monkeypatch.setattr(mod, "os", types.SimpleNamespace(**base))


def _destructive_race(lock, action, after=False):
    """Wrap remove+replace so `action` fires once at the canonical-path op.

    The committed code destructs via os.remove(lock); the hardened code
    via os.replace(lock, quarantine) followed by os.remove(quarantine).
    Same semantic point: after the identity decision, acting on this
    generation's lock. The race fires on whichever canonical-path call
    comes first; quarantine-path removals never fire it.
    """
    import os as _os
    fired = {"done": False}

    def wrap_remove(path, *a, **k):
        # after-mode: a failed removal means our generation was NOT
        # removed, so the newer runner's O_EXCL cycle could not happen;
        # fire only when the removal actually succeeded
        is_canon = not fired["done"] and str(path) == str(lock)
        if is_canon and not after:
            fired["done"] = True
            action()
        result = _os.remove(path, *a, **k)
        if is_canon and after:
            fired["done"] = True
            action()
        return result

    def wrap_replace(src, dst, *a, **k):
        is_canon = not fired["done"] and str(src) == str(lock)
        if is_canon and not after:
            fired["done"] = True
            action()
        result = _os.replace(src, dst, *a, **k)
        if is_canon and after:
            fired["done"] = True
            action()
        return result

    return wrap_remove, wrap_replace, fired


def _new_generation_cycle(lock, ledger_path, new_gen):
    """A newer runner's complete fair cycle: O_EXCL create, PENDING ledger,
    release, completed ledger. Only possible after our generation's
    canonical entry is gone (O_EXCL protocol invariant). Both ledger writes
    take the sidecar advisory lock, same discipline as the entry scripts'
    ledger sections (residual-window fix batch)."""
    import os as _os
    fd = _os.open(str(lock), _os.O_CREAT | _os.O_EXCL | _os.O_WRONLY, 0o644)
    with _os.fdopen(fd, "w") as f:
        f.write(new_gen)
    with _locked_ledger(ledger_path):
        ledger_path.write_text(new_gen + "ended=PENDING\n", encoding="utf-8")
    _os.remove(str(lock))
    with _locked_ledger(ledger_path):
        ledger_path.write_text(
            new_gen + "ended=2026-12-12T03:20:00Z\n", encoding="utf-8")


def _locked_ledger(ledger_path):
    """Sidecar advisory-lock context for a model runner's ledger writes.

    Mirrors the entry scripts' _ledger_section discipline on a stable
    sidecar path (the ledger file itself is replaced by write_text, so a
    lock on its inode would not exclude anyone)."""
    import contextlib
    import fcntl
    import os as _os

    @contextlib.contextmanager
    def _ctx():
        fd = _os.open(str(ledger_path) + ".lock",
                      _os.O_CREAT | _os.O_RDWR, 0o644)
        try:
            fcntl.flock(fd, fcntl.LOCK_EX)
            yield
        finally:
            _os.close(fd)

    return _ctx()


def test_capture_release_replace_race_restores_foreign(tmp_path, monkeypatch):
    mod = _load(CAPTURE, "exp41_capture_window1")
    rec, lock_text = _capture_lock_env(tmp_path, mod)
    lock = tmp_path / ".device.lock"
    foreign = lock_text.replace("pid=4242", "pid=8888")
    foreign_tmp = tmp_path / "foreign-lock.tmp"
    foreign_tmp.write_text(foreign, encoding="utf-8")
    import os as _os

    def swap_in_foreign():
        # window (1): replace-type writer lands after the identity check
        _os.replace(str(foreign_tmp), str(lock))

    wr, wp, fired = _destructive_race(lock, swap_in_foreign)
    _os_facade(mod, monkeypatch, remove=wr, replace=wp)
    with pytest.raises(SystemExit, match="sentinel"):
        mod.main()
    assert fired["done"], "race never fired; test proves nothing"
    assert lock.exists(), "release must not delete a swapped-in foreign generation"
    assert lock.read_text(encoding="utf-8") == foreign
    ledger = (mod.EV / "device-lock.txt").read_text(encoding="utf-8")
    assert ledger == lock_text + "ended=PENDING\n", \
        "foreign generation observed; our ended must not be written"


def test_capture_release_same_generation_deleted_no_crash(tmp_path, monkeypatch):
    mod = _load(CAPTURE, "exp41_capture_window2")
    rec, lock_text = _capture_lock_env(tmp_path, mod)
    lock = tmp_path / ".device.lock"
    import os as _os

    def delete_same_generation():
        # window (2): protocol-internal deletion before our removal
        _os.remove(str(lock))

    wr, wp, fired = _destructive_race(lock, delete_same_generation)
    _os_facade(mod, monkeypatch, remove=wr, replace=wp)
    # the original sentinel exception must survive; an unguarded
    # FileNotFoundError from the release would mask it (committed bug)
    with pytest.raises(SystemExit, match="sentinel"):
        mod.main()
    assert fired["done"]
    assert not lock.exists()
    ledger = (mod.EV / "device-lock.txt").read_text(encoding="utf-8")
    assert ledger == lock_text + "ended=PENDING\n", \
        "our removal never happened; ledger must stay PENDING"


def test_capture_release_completed_new_generation_ledger_survives(tmp_path, monkeypatch):
    mod = _load(CAPTURE, "exp41_capture_window3")
    rec, lock_text = _capture_lock_env(tmp_path, mod)
    lock = tmp_path / ".device.lock"
    new_gen = lock_text.replace("pid=4242", "pid=9999")
    ledger_path = mod.EV / "device-lock.txt"

    def full_cycle():
        _new_generation_cycle(lock, ledger_path, new_gen)

    wr, wp, fired = _destructive_race(lock, full_cycle, after=True)
    _os_facade(mod, monkeypatch, remove=wr, replace=wp)
    with pytest.raises(SystemExit, match="sentinel"):
        mod.main()
    assert fired["done"]
    ledger = ledger_path.read_text(encoding="utf-8")
    assert ledger == new_gen + "ended=2026-12-12T03:20:00Z\n", \
        "older generation overwrote the newer completed ledger"


def test_capture_foreign_replacement_during_capture_left_alone(tmp_path):
    # control for the admission-read-then-replace injection point: the
    # lock AND ledger are replaced by a completed newer generation while
    # capture runs; finally sees foreign text and must touch neither.
    # This control is green on both implementations (behavioral lock).
    mod = _load(CAPTURE, "exp41_capture_window4ctl")
    rec, lock_text = _capture_lock_env(tmp_path, mod)
    lock = tmp_path / ".device.lock"
    new_gen = lock_text.replace("pid=4242", "pid=7777")
    closed = new_gen + "ended=2026-12-12T03:20:00Z\n"

    def replace_then_open(fb2, timeout_s=180):
        lock.write_text(new_gen, encoding="utf-8")
        (mod.EV / "device-lock.txt").write_text(closed, encoding="utf-8")
        return fb2.open_dev()

    mod.open_with_retry = replace_then_open
    with pytest.raises(SystemExit, match="sentinel"):
        mod.main()
    assert lock.read_text(encoding="utf-8") == new_gen
    assert (mod.EV / "device-lock.txt").read_text(encoding="utf-8") == closed


def test_capture_exists_open_window_no_crash(tmp_path, monkeypatch):
    mod = _load(CAPTURE, "exp41_capture_window6")
    rec, lock_text = _capture_lock_env(tmp_path, mod)
    lock = tmp_path / ".device.lock"
    import os as _os
    real_open = _os.open
    fired = {"done": False}

    def racing_open(path, *a, **k):
        # sixth window (58622 section 67.7): the same generation is
        # deleted between finally's exists() and os.open
        if not fired["done"] and str(path) == str(lock):
            fired["done"] = True
            _os.remove(str(lock))
        return real_open(path, *a, **k)

    _os_facade(mod, monkeypatch, open=racing_open)
    with pytest.raises(SystemExit, match="sentinel"):
        mod.main()
    assert fired["done"]
    ledger = (mod.EV / "device-lock.txt").read_text(encoding="utf-8")
    assert ledger == lock_text + "ended=PENDING\n"
    assert (mod.EV / "exp41-capture-transcript.txt").exists()


def _boot_preboot_env(tmp_path, mod, monkeypatch):
    """Valid front gates, then open_dev refuses pre-send: the except-path
    cleanup runs with boot_sent=False and the sentinel must survive.

    Returns (rec, lock_text): lock_text is captured from the fake fb2 at
    open time (the lock exists then; after main() the cleanup removed it).
    """
    rec = _boot_device_env(tmp_path, mod, monkeypatch)
    fake_tools = tmp_path / "evidence" / "tools"
    fb2_path = fake_tools / "fb2.py"
    captured = tmp_path / "captured-lock.txt"
    text = fb2_path.read_text(encoding="utf-8")
    text = text.replace(
        "    REC.write_text('open_dev called')\n    return Dev()",
        "    REC.write_text('open_dev called')\n"
        "    pathlib.Path(%r).write_text(\n"
        "        pathlib.Path(%r).read_text())\n"
        "    raise SystemExit('sentinel: pre-boot open failure')"
        % (str(captured), str(tmp_path / ".device.lock")))
    fb2_path.write_text(text, encoding="utf-8")
    b = json.loads((tmp_path / "binding.json").read_text())
    b["external_tools"]["fb2.py"]["sha256"] = hashlib.sha256(
        fb2_path.read_bytes()).hexdigest()
    (tmp_path / "binding.json").write_text(json.dumps(b), encoding="utf-8")
    import sys
    sys.modules.pop("fb2", None)
    return rec, captured


def test_boot_abort_same_generation_deleted_keeps_original_exception(tmp_path, monkeypatch):
    mod = _load(BOOT, "exp41_boot_abort_window2")
    _boot_preboot_env(tmp_path, mod, monkeypatch)
    lock = tmp_path / ".device.lock"
    import os as _os

    wr, wp, fired = _destructive_race(lock, lambda: _os.remove(str(lock)))
    _os_facade(mod, monkeypatch, remove=wr, replace=wp)
    with pytest.raises(SystemExit, match="sentinel"):
        mod.main()
    assert fired["done"]
    ledger = (mod.EV / "device-lock.txt").read_text(encoding="utf-8")
    assert "aborted=pre-boot" not in ledger, \
        "removal never happened; aborted ledger must not be written"
    assert "ended=PENDING" in ledger


def test_boot_abort_replace_race_restores_foreign(tmp_path, monkeypatch):
    mod = _load(BOOT, "exp41_boot_abort_window1")
    _, captured = _boot_preboot_env(tmp_path, mod, monkeypatch)
    lock = tmp_path / ".device.lock"
    foreign = "run=OTHER-GENERATION\npid=999999\n"
    foreign_tmp = tmp_path / "foreign-lock.tmp"
    foreign_tmp.write_text(foreign, encoding="utf-8")
    import os as _os

    wr, wp, fired = _destructive_race(
        lock, lambda: _os.replace(str(foreign_tmp), str(lock)))
    _os_facade(mod, monkeypatch, remove=wr, replace=wp)
    with pytest.raises(SystemExit, match="sentinel"):
        mod.main()
    assert fired["done"]
    assert lock.exists(), "abort cleanup must not delete a foreign generation"
    assert lock.read_text(encoding="utf-8") == foreign
    ledger = (mod.EV / "device-lock.txt").read_text(encoding="utf-8")
    assert "aborted=pre-boot" not in ledger


def test_boot_abort_completed_new_generation_ledger_survives(tmp_path, monkeypatch):
    mod = _load(BOOT, "exp41_boot_abort_window3")
    _, captured = _boot_preboot_env(tmp_path, mod, monkeypatch)
    lock = tmp_path / ".device.lock"
    ledger_path = mod.EV / "device-lock.txt"

    def full_cycle():
        lock_text = captured.read_text(encoding="utf-8")
        import os as _os
        new_gen = lock_text.replace("pid=%d" % _os.getpid(), "pid=9999")
        _new_generation_cycle(lock, ledger_path, new_gen)

    wr, wp, fired = _destructive_race(lock, full_cycle, after=True)
    _os_facade(mod, monkeypatch, remove=wr, replace=wp)
    with pytest.raises(SystemExit, match="sentinel"):
        mod.main()
    assert fired["done"]
    ledger = ledger_path.read_text(encoding="utf-8")
    assert "pid=9999" in ledger and "ended=2026-12-12T03:20:00Z" in ledger, \
        "abort cleanup overwrote the newer completed ledger"
    assert "aborted=pre-boot" not in ledger


def test_boot_o_excl_refusal_survives_disappearing_foreign_lock(tmp_path, monkeypatch):
    mod = _load(BOOT, "exp41_boot_excl_read_race")
    _boot_device_env(tmp_path, mod, monkeypatch)
    lock = tmp_path / ".device.lock"
    lock.write_text("run=OTHER\npid=1\n", encoding="utf-8")
    import os as _os
    real_open = _os.open

    def racing_open(path, flags, *a, **k):
        # the foreign lock vanishes between the O_EXCL refusal and the
        # refusal message's read_text: the refusal must still be a
        # SystemExit, not a FileNotFoundError crash
        try:
            return real_open(path, flags, *a, **k)
        except FileExistsError:
            if str(path) == str(lock):
                _os.remove(str(lock))
            raise

    _os_facade(mod, monkeypatch, open=racing_open)
    with pytest.raises(SystemExit, match="refusing to run"):
        mod.main()


# ---------------------------------------------------------------------------
# residual-window fix batch (847e5f probe, independently reproduced by the
# main thread 2026-12-12 05:11 CST, round-s4-quarantine-20261212-0511):
#   S4 reversal: the ledger read-check-to-write window IS hittable. A newer
#   generation's complete fair cycle injected after the PENDING read-check
#   returns and before the ended write lands gets its completed ledger
#   silently overwritten by the older generation (three of three iterations
#   on the landed bytes). The earlier "unhittable micro-window" wording is
#   superseded by this batch.
#   quarantine-name evidence destruction: a pre-planted
#   .device.lock.release-<pid> file is silently overwritten by os.replace
#   (POSIX overwrite semantics) and then removed as "our" quarantine file
#   (three of three iterations). Prior evidence at the predictable name is
#   destroyed by a NORMAL release, no race needed.
# RED anchors below fail on the landed bytes and must pass after the fix;
# boot's abort cleanup carries the same shape and gets symmetric anchors.
# GREEN mechanism (design, mirrored in both entry scripts):
#   quarantine name: pid + os.urandom(4).hex() suffix, destination claimed
#   with O_CREAT|O_EXCL before the rename, so a pre-planted file at any
#   candidate name is refused (FileExistsError -> next candidate), never
#   overwritten; a failed release leaves the canonical lock in place.
#   ledger section: read-check-to-write runs inside an exclusive flock on
#   a stable sidecar (device-lock.txt.lock); the newer-runner model in
#   _new_generation_cycle takes the same lock, so the S4 interleaving is
#   excluded for protocol participants. Honest residual: a writer that
#   ignores the advisory lock can still race (registered, not hidden).
# ---------------------------------------------------------------------------

def test_capture_release_planted_quarantine_name_survives(tmp_path):
    mod = _load(CAPTURE, "exp41_capture_planted")
    rec, lock_text = _capture_lock_env(tmp_path, mod)
    import os as _os
    planted = tmp_path / (".device.lock.release-%d" % _os.getpid())
    planted.write_text("PRIOR-EVIDENCE\n", encoding="utf-8")
    with pytest.raises(SystemExit, match="sentinel"):
        mod.main()
    assert planted.exists(), \
        "normal release destroyed a pre-planted file at the predictable quarantine name"
    assert planted.read_text(encoding="utf-8") == "PRIOR-EVIDENCE\n", \
        "pre-planted evidence content must survive the release intact"
    # positive control in the same run: the release itself must still work
    assert not (tmp_path / ".device.lock").exists()
    ledger = (mod.EV / "device-lock.txt").read_text(encoding="utf-8")
    assert ledger.startswith(lock_text) and "ended=2" in ledger


def test_boot_abort_planted_quarantine_name_survives(tmp_path, monkeypatch):
    mod = _load(BOOT, "exp41_boot_planted")
    _boot_preboot_env(tmp_path, mod, monkeypatch)
    import os as _os
    planted = tmp_path / (".device.lock.release-%d" % _os.getpid())
    planted.write_text("PRIOR-EVIDENCE\n", encoding="utf-8")
    with pytest.raises(SystemExit, match="sentinel"):
        mod.main()
    assert planted.exists(), \
        "abort cleanup destroyed a pre-planted file at the predictable quarantine name"
    assert planted.read_text(encoding="utf-8") == "PRIOR-EVIDENCE\n"
    assert not (tmp_path / ".device.lock").exists()
    ledger = (mod.EV / "device-lock.txt").read_text(encoding="utf-8")
    assert "aborted=pre-boot" in ledger


def test_capture_release_ledger_write_window_new_generation_survives(tmp_path, monkeypatch):
    # S4 window: inject a newer generation's complete fair cycle between
    # the PENDING read-check's return and the ended write. The newer
    # runner is a protocol participant (same flock discipline on the
    # ledger), modeled on a worker thread: on the landed bytes it runs
    # free inside the window and its completed ledger is then overwritten
    # (RED); with the flock-held read-check-to-write section it waits for
    # our write to finish and its completed ledger is the final state
    # (GREEN). The join timeout inside the hook keeps RED deterministic
    # (cycle completes before our write) without deadlocking GREEN.
    mod = _load(CAPTURE, "exp41_capture_s4window")
    rec, lock_text = _capture_lock_env(tmp_path, mod)
    lock = tmp_path / ".device.lock"
    new_gen = lock_text.replace("pid=4242", "pid=9999")
    ledger_path = mod.EV / "device-lock.txt"
    import threading
    real_write = pathlib.Path.write_text
    fired = {"done": False}
    worker = {}
    errors = []

    def cycle():
        try:
            _new_generation_cycle(lock, ledger_path, new_gen)
        except BaseException as exc:
            errors.append(exc)

    def raced_write(self, data, *a, **k):
        if (not fired["done"] and self == ledger_path
                and data.startswith(lock_text) and "ended=2" in data):
            fired["done"] = True
            t = threading.Thread(target=cycle, daemon=True)
            worker["t"] = t
            t.start()
            t.join(0.5)
        return real_write(self, data, *a, **k)

    monkeypatch.setattr(pathlib.Path, "write_text", raced_write)
    with pytest.raises(SystemExit, match="sentinel"):
        mod.main()
    assert fired["done"], "injection never fired; test proves nothing"
    worker["t"].join(5)
    assert not worker["t"].is_alive(), "worker cycle never completed"
    assert not errors, "worker cycle faulted: %r" % (errors,)
    ledger = ledger_path.read_text(encoding="utf-8")
    assert ledger == new_gen + "ended=2026-12-12T03:20:00Z\n", \
        "older generation overwrote the newer completed ledger in the read-to-write window"


def test_boot_abort_ledger_write_window_new_generation_survives(tmp_path, monkeypatch):
    # boot-side symmetric S4 anchor: same injection between the abort
    # cleanup's PENDING read-check and its aborted=pre-boot write.
    mod = _load(BOOT, "exp41_boot_s4window")
    _, captured = _boot_preboot_env(tmp_path, mod, monkeypatch)
    lock = tmp_path / ".device.lock"
    ledger_path = mod.EV / "device-lock.txt"
    import os as _os
    import threading
    real_write = pathlib.Path.write_text
    fired = {"done": False}
    worker = {}
    errors = []

    def cycle(ng):
        try:
            _new_generation_cycle(lock, ledger_path, ng)
        except BaseException as exc:
            errors.append(exc)

    def raced_write(self, data, *a, **k):
        if (not fired["done"] and self == ledger_path
                and "aborted=pre-boot" in data):
            fired["done"] = True
            lt = captured.read_text(encoding="utf-8")
            ng = lt.replace("pid=%d" % _os.getpid(), "pid=9999")
            t = threading.Thread(target=cycle, args=(ng,), daemon=True)
            worker["t"] = t
            t.start()
            t.join(0.5)
        return real_write(self, data, *a, **k)

    monkeypatch.setattr(pathlib.Path, "write_text", raced_write)
    with pytest.raises(SystemExit, match="sentinel"):
        mod.main()
    assert fired["done"], "injection never fired; test proves nothing"
    worker["t"].join(5)
    assert not worker["t"].is_alive(), "worker cycle never completed"
    assert not errors, "worker cycle faulted: %r" % (errors,)
    ledger = ledger_path.read_text(encoding="utf-8")
    assert "pid=9999" in ledger and "ended=2026-12-12T03:20:00Z" in ledger, \
        "abort cleanup overwrote the newer completed ledger in the read-to-write window"
    assert "aborted=pre-boot" not in ledger


# ---------------------------------------------------------------------------
# initial-ledger race fix batch (17415 probe-c9d2cba-initial-ledger-race.py,
# sha256 619a7a8e..., independently re-run by the main thread 2026-12-12
# 09:13 CST, 3/3 iterations, round-initial-ledger-20261212-0913):
#   boot's INITIAL PENDING ledger write (real production participant) ran
#   outside the sidecar flock discipline. Interleaving: the old capture
#   removes its own lock and enters its flock-held read-check-to-write
#   section; the new boot creates its lock with O_EXCL (legal: the canonical
#   entry is gone) and writes its PENDING ledger NAKED (no flock); the old
#   capture's ended write then lands and silently destroys the new
#   generation's ledger while the new lock survives. This is a race between
#   two REAL protocol participants, not the registered advisory-ignoring
#   residual.
# GREEN mechanism: boot's lock creation through its initial PENDING ledger
#   write runs inside ONE _locked_ledger flock lifecycle, so the initial
#   write serializes against any release section: either the release closes
#   the old record first and boot then owns the ledger, or boot's PENDING
#   lands first and the release's read-check leaves it alone.
# RED anchors below fail on the landed bytes (c9d2cba) and must pass after
# the fix: a real-boot worker injected into the capture release window, and
# a mechanism lock asserting the initial write holds the sidecar flock.
# ---------------------------------------------------------------------------

def test_capture_release_initial_pending_window_real_boot_survives(tmp_path, monkeypatch):
    # The newer generation is the REAL boot script (not a model): a worker
    # thread runs boot.main() against the same sandbox, fired inside the
    # capture release's read-check-to-write window. On the landed bytes the
    # boot's naked initial PENDING write completes inside the window and
    # the capture's ended write destroys it (RED). With the flock-held
    # creation-to-initial-write section the boot waits for the release to
    # finish, then owns the ledger (GREEN). join(0.5) keeps RED
    # deterministic without deadlocking GREEN.
    cap = _load(CAPTURE, "exp41_capture_initial_window")
    rec, lock_text = _capture_lock_env(tmp_path, cap)
    ledger_path = cap.EV / "device-lock.txt"
    boot = _load(BOOT, "exp41_boot_initial_window")
    # point the real boot script at the SAME sandbox the capture runs in
    boot.BINDING = tmp_path / "binding.json"
    boot.WORKTREE = tmp_path
    boot.TOOLS = tmp_path / "evidence" / "tools"
    boot.EV = cap.EV
    boot.OUT = cap.EV / "captures"
    boot.ALT_LOCK = tmp_path / "alt-device.lock"
    monkeypatch.setattr(boot, "BASELINE_SRC", EV40 / "captures/candidate-page.bin")
    import types
    monkeypatch.setattr(boot, "subprocess", types.SimpleNamespace(
        Popen=lambda *a, **k: None, DEVNULL=-3))
    # boot front-gate objects (same synthetic shapes as _boot_device_env;
    # the sandbox, sentinel fb2 and entry pins are shared with the capture)
    b = json.loads((tmp_path / "binding.json").read_text())
    prefix = b["kernel_prefix"]
    img_blob = b"\x00" * 0xA68 + b"Y35AXNU1" + bytes.fromhex(prefix) + b"\x00" * 64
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
    (tmp_path / "binding.json").write_text(json.dumps(b), encoding="utf-8")

    import os as _os
    import threading
    real_write = pathlib.Path.write_text
    fired = {"done": False}
    worker = {}
    errors = []
    outcomes = []

    def boot_worker():
        try:
            boot.main()
        except SystemExit as exc:
            # expected: the shared sentinel fb2 refuses device access, so
            # the real boot aborts pre-send AFTER creating lock + ledger
            outcomes.append(str(exc))
        except BaseException as exc:
            errors.append(exc)

    def raced_write(self, data, *a, **k):
        if (not fired["done"] and self == ledger_path
                and data.startswith(lock_text) and "ended=2" in data):
            fired["done"] = True
            # condition-3 batch: the shared binding is in the capture
            # POST-writeback state (admission already passed); the new
            # boot generation lifts dra inside this window, before the
            # worker starts, so the real boot passes its own pre-boot gate
            lifted = json.loads((tmp_path / "binding.json").read_text())
            lifted["device_run_allowed"] = True
            lifted.pop("boot_consumed", None)
            real_write(tmp_path / "binding.json", json.dumps(lifted))
            t = threading.Thread(target=boot_worker, daemon=True)
            worker["t"] = t
            t.start()
            t.join(0.5)
        return real_write(self, data, *a, **k)

    monkeypatch.setattr(pathlib.Path, "write_text", raced_write)
    with pytest.raises(SystemExit, match="sentinel"):
        cap.main()
    assert fired["done"], "injection never fired; test proves nothing"
    worker["t"].join(5)
    assert not worker["t"].is_alive(), "real boot worker never completed"
    assert not errors, "real boot worker faulted: %r" % (errors,)
    assert outcomes and "sentinel" in outcomes[0], \
        "real boot must reach the sentinel device step, got %r" % (outcomes,)
    ledger = ledger_path.read_text(encoding="utf-8")
    assert "pid=4242" not in ledger and "pid=%d" % _os.getpid() in ledger, \
        "old capture's ended write destroyed the real new boot's ledger: %r" % ledger
    assert "aborted=pre-boot" in ledger, \
        "the real boot's own abort cleanup must own the final ledger record"


def test_boot_initial_ledger_write_holds_sidecar_flock(tmp_path, monkeypatch):
    # mechanism anchor: while boot writes its INITIAL PENDING ledger record
    # it must already hold the exclusive sidecar flock (the same discipline
    # every release section uses). On the landed bytes the write is naked
    # and a non-blocking flock attempt from another fd succeeds (RED).
    mod = _load(BOOT, "exp41_boot_initial_flock")
    _boot_device_env(tmp_path, mod, monkeypatch)
    ledger_path = mod.EV / "device-lock.txt"
    import fcntl
    import os as _os
    real_write = pathlib.Path.write_text
    probe = {"fired": False, "held": False}

    def checked_write(self, data, *a, **k):
        if (not probe["fired"] and self == ledger_path
                and data.endswith("ended=PENDING\n")):
            probe["fired"] = True
            fd = _os.open(str(ledger_path) + ".lock",
                          _os.O_CREAT | _os.O_RDWR, 0o644)
            try:
                fcntl.flock(fd, fcntl.LOCK_EX | fcntl.LOCK_NB)
            except BlockingIOError:
                probe["held"] = True
            else:
                fcntl.flock(fd, fcntl.LOCK_UN)
            finally:
                _os.close(fd)
        return real_write(self, data, *a, **k)

    monkeypatch.setattr(pathlib.Path, "write_text", checked_write)
    with pytest.raises(RuntimeError, match="post-send"):
        mod.main()
    assert probe["fired"], "initial PENDING write never observed; test proves nothing"
    assert probe["held"], \
        "boot's initial PENDING ledger write ran outside the sidecar flock discipline"


# ---------------------------------------------------------------------------
# five-window fix batch (58622 section 67.19 red baseline items two/three/
# four/six/seven plus family A, 17415 eight-case probe 0173ab2d and 58622
# supplement f87d1005; both independently re-run against the landed a8d6d27
# head 2026-12-12 09:28 CST, round-five-windows-20261212-0928: eight residual
# cases 24 iterations with pid-reuse/canonical-gap already green, six still
# reproducing; supplement two families six iterations both still red).
# GREEN mechanisms (design fixed before implementation):
#   fd-anchored identity: after the quarantine rename, fstat the RENAMED fd
#   (opened on the claimed destination BEFORE the rename), never stat the
#   PATH -- a writer swapping the quarantine path between stat and remove
#   can no longer trick the removal into deleting a replacement inode
#   (item two); the renamed fd's inode IS the decision object.
#   completed-foreign restore policy: an inode that is not ours is restored
#   only when the ledger still records it as ended=PENDING (a live runner);
#   a completed foreign generation's leftover lock is not resurrected --
#   quarantine copy kept, canonical left empty, ledger untouched (item
#   three, measured expectation: no completed generation restored).
#   guarded restore faults: quarantine stat disappearance and link failure
#   keep the original exception chain and leave the foreign copy in the
#   quarantine (registered residual: canonical may stay empty, evidence
#   never destroyed) (item four).
#   cleanup fidelity: every close in the cleanup path is best-effort
#   guarded so an injected close fault can never replace the original
#   exception (item six); a ledger-close write failure on the SUCCESS
#   return path is re-raised instead of swallowed -- a clean-looking
#   return with a permanent PENDING ledger is forbidden (family A).
#   boot initial-write failure cleanup: an exception between lock creation
#   and the initial ledger write removes our own generation under the same
#   flock lifecycle before propagating (family B / item seven).
# ---------------------------------------------------------------------------

def test_capture_release_quarantine_swap_replacement_survives(tmp_path, monkeypatch):
    # item two: a writer swaps the quarantine PATH right after the identity
    # stat returns; the landed path-stat code then removes the replacement
    # inode as "ours" (evidence destruction). The fd-anchored decision must
    # remove only the original inode; the replacement survives at the path.
    mod = _load(CAPTURE, "exp41_capture_qswap")
    rec, lock_text = _capture_lock_env(tmp_path, mod)
    replacement = tmp_path / "quarantine-replacement.tmp"
    replacement.write_text("REPLACED-QUARANTINE-INODE\n", encoding="utf-8")
    import os as _os
    real_stat = _os.stat
    state = {"fired": False}

    def racing_stat(path, *a, **k):
        result = real_stat(path, *a, **k)
        if ".device.lock.release-" in str(path) and not state["fired"]:
            _os.replace(str(replacement), str(path))
            state["fired"] = True
        return result

    _os_facade(mod, monkeypatch, stat=racing_stat)
    with pytest.raises(SystemExit, match="sentinel"):
        mod.main()
    assert state["fired"], "injection never fired; test proves nothing"
    survivors = [p for p in tmp_path.iterdir()
                 if p.name.startswith(".device.lock.release-")
                 and p.read_text(encoding="utf-8") == "REPLACED-QUARANTINE-INODE\n"]
    assert survivors, "release deleted a swapped-in replacement inode at the quarantine path"


def test_boot_abort_quarantine_swap_replacement_survives(tmp_path, monkeypatch):
    # boot-side symmetric anchor for item two.
    mod = _load(BOOT, "exp41_boot_qswap")
    _boot_preboot_env(tmp_path, mod, monkeypatch)
    replacement = tmp_path / "quarantine-replacement.tmp"
    replacement.write_text("REPLACED-QUARANTINE-INODE\n", encoding="utf-8")
    import os as _os
    real_stat = _os.stat
    state = {"fired": False}

    def racing_stat(path, *a, **k):
        result = real_stat(path, *a, **k)
        if ".device.lock.release-" in str(path) and not state["fired"]:
            _os.replace(str(replacement), str(path))
            state["fired"] = True
        return result

    _os_facade(mod, monkeypatch, stat=racing_stat)
    with pytest.raises(SystemExit, match="sentinel"):
        mod.main()
    assert state["fired"], "injection never fired; test proves nothing"
    survivors = [p for p in tmp_path.iterdir()
                 if p.name.startswith(".device.lock.release-")
                 and p.read_text(encoding="utf-8") == "REPLACED-QUARANTINE-INODE\n"]
    assert survivors, "abort cleanup deleted a swapped-in replacement inode at the quarantine path"


def test_capture_release_completed_foreign_not_resurrected(tmp_path, monkeypatch):
    # item three: a replace-type writer swaps in a foreign generation whose
    # ledger is ALREADY completed before the quarantine rename. Restoring
    # it would resurrect a finished runner's lock as a live self-lock. The
    # restore policy must consult the ledger: only an ended=PENDING foreign
    # generation is restored; a completed one stays quarantined (copy kept)
    # and the canonical path stays empty, ledger untouched.
    mod = _load(CAPTURE, "exp41_capture_completed_restore")
    rec, lock_text = _capture_lock_env(tmp_path, mod)
    lock = tmp_path / ".device.lock"
    foreign = lock_text.replace("pid=4242", "pid=8888")
    foreign_tmp = tmp_path / "completed-foreign.tmp"
    foreign_tmp.write_text(foreign, encoding="utf-8")
    closed = foreign + "ended=2026-12-12T03:20:00Z\n"
    import os as _os
    real_replace = _os.replace
    state = {"fired": False}

    def racing_replace(src, dst, *a, **k):
        if str(src) == str(lock) and not state["fired"]:
            real_replace(str(foreign_tmp), str(lock))
            (mod.EV / "device-lock.txt").write_text(closed, encoding="utf-8")
            state["fired"] = True
        return real_replace(src, dst, *a, **k)

    _os_facade(mod, monkeypatch, replace=racing_replace)
    with pytest.raises(SystemExit, match="sentinel"):
        mod.main()
    assert state["fired"], "injection never fired; test proves nothing"
    assert not lock.exists(), \
        "a completed foreign generation's leftover lock was resurrected as a live lock"
    kept = [p for p in tmp_path.iterdir()
            if p.name.startswith(".device.lock.release-")
            and p.read_text(encoding="utf-8") == foreign]
    assert kept, "the completed foreign copy must be preserved in quarantine"
    assert (mod.EV / "device-lock.txt").read_text(encoding="utf-8") == closed, \
        "the completed foreign ledger must stay untouched"


def test_boot_abort_completed_foreign_not_resurrected(tmp_path, monkeypatch):
    # boot-side symmetric anchor for item three.
    mod = _load(BOOT, "exp41_boot_completed_restore")
    _, captured = _boot_preboot_env(tmp_path, mod, monkeypatch)
    lock = tmp_path / ".device.lock"
    import os as _os
    real_replace = _os.replace
    state = {"fired": False}

    def racing_replace(src, dst, *a, **k):
        if str(src) == str(lock) and not state["fired"]:
            lt = captured.read_text(encoding="utf-8")
            foreign = lt.replace("pid=%d" % _os.getpid(), "pid=8888")
            foreign_tmp = tmp_path / "completed-foreign.tmp"
            foreign_tmp.write_text(foreign, encoding="utf-8")
            real_replace(str(foreign_tmp), str(lock))
            (mod.EV / "device-lock.txt").write_text(
                foreign + "ended=2026-12-12T03:20:00Z\n", encoding="utf-8")
            state["fired"] = True
        return real_replace(src, dst, *a, **k)

    _os_facade(mod, monkeypatch, replace=racing_replace)
    with pytest.raises(SystemExit, match="sentinel"):
        mod.main()
    assert state["fired"], "injection never fired; test proves nothing"
    assert not lock.exists(), \
        "abort cleanup resurrected a completed foreign generation's leftover lock"
    kept = [p for p in tmp_path.iterdir()
            if p.name.startswith(".device.lock.release-")
            and "pid=8888" in p.read_text(encoding="utf-8")]
    assert kept, "the completed foreign copy must be preserved in quarantine"
    ledger = (mod.EV / "device-lock.txt").read_text(encoding="utf-8")
    assert "pid=8888" in ledger and "ended=2026-12-12T03:20:00Z" in ledger


def test_capture_release_restore_stat_fault_keeps_original_exception(tmp_path, monkeypatch):
    # item four (stat leg): the quarantined foreign file disappears before
    # the identity stat. The original sentinel must survive and no crash
    # may escape; the ledger stays PENDING (our removal never completed).
    mod = _load(CAPTURE, "exp41_capture_restore_stat")
    rec, lock_text = _capture_lock_env(tmp_path, mod)
    lock = tmp_path / ".device.lock"
    foreign_tmp = tmp_path / "foreign-stat.tmp"
    foreign_tmp.write_text("FOREIGN-RESTORE-FAULT\n", encoding="utf-8")
    import os as _os
    real_replace = _os.replace
    real_stat = _os.stat
    state = {"foreign_ready": False}

    def racing_replace(src, dst, *a, **k):
        if str(src) == str(lock) and not state["foreign_ready"]:
            real_replace(str(foreign_tmp), str(lock))
            state["foreign_ready"] = True
        return real_replace(src, dst, *a, **k)

    def failing_stat(path, *a, **k):
        if state["foreign_ready"] and ".device.lock.release-" in str(path):
            _os.remove(str(path))
            raise FileNotFoundError("injected quarantine stat disappearance")
        return real_stat(path, *a, **k)

    _os_facade(mod, monkeypatch, replace=racing_replace, stat=failing_stat)
    with pytest.raises(SystemExit, match="sentinel"):
        mod.main()
    assert state["foreign_ready"]
    ledger = (mod.EV / "device-lock.txt").read_text(encoding="utf-8")
    assert ledger == lock_text + "ended=PENDING\n", \
        "our removal never completed; the ledger must stay PENDING"


def test_capture_release_restore_link_fault_keeps_foreign_copy(tmp_path, monkeypatch):
    # item four (link leg): the foreign restore link fails. The original
    # sentinel survives, the foreign copy is preserved in quarantine
    # (registered residual: canonical stays empty, evidence never lost).
    mod = _load(CAPTURE, "exp41_capture_restore_link")
    rec, lock_text = _capture_lock_env(tmp_path, mod)
    lock = tmp_path / ".device.lock"
    foreign_tmp = tmp_path / "foreign-link.tmp"
    foreign_tmp.write_text("FOREIGN-RESTORE-FAULT\n", encoding="utf-8")
    import os as _os
    real_replace = _os.replace
    real_link = _os.link
    state = {"foreign_ready": False}

    def racing_replace(src, dst, *a, **k):
        if str(src) == str(lock) and not state["foreign_ready"]:
            real_replace(str(foreign_tmp), str(lock))
            state["foreign_ready"] = True
        return real_replace(src, dst, *a, **k)

    def failing_link(src, dst, *a, **k):
        if state["foreign_ready"] and ".device.lock.release-" in str(src):
            raise OSError("injected link restore failure")
        return real_link(src, dst, *a, **k)

    _os_facade(mod, monkeypatch, replace=racing_replace, link=failing_link)
    with pytest.raises(SystemExit, match="sentinel"):
        mod.main()
    assert state["foreign_ready"]
    kept = [p for p in tmp_path.iterdir()
            if p.name.startswith(".device.lock.release-")
            and p.read_text(encoding="utf-8") == "FOREIGN-RESTORE-FAULT\n"]
    assert kept, "a failed restore must leave the foreign copy in quarantine"
    ledger = (mod.EV / "device-lock.txt").read_text(encoding="utf-8")
    assert ledger == lock_text + "ended=PENDING\n"


def test_capture_release_close_fault_keeps_original_exception(tmp_path, monkeypatch):
    # item six: an injected close failure inside the release cleanup must
    # never replace the original sentinel exception.
    mod = _load(CAPTURE, "exp41_capture_close_fault")
    rec, lock_text = _capture_lock_env(tmp_path, mod)
    import os as _os
    real_close = _os.close

    def failing_close(fd):
        real_close(fd)
        raise OSError("injected close failure")

    _os_facade(mod, monkeypatch, close=failing_close)
    with pytest.raises(SystemExit, match="sentinel"):
        mod.main()


def test_boot_abort_close_fault_keeps_original_exception(tmp_path, monkeypatch):
    # boot-side symmetric anchor for item six.
    mod = _load(BOOT, "exp41_boot_close_fault")
    _boot_preboot_env(tmp_path, mod, monkeypatch)
    import os as _os
    real_close = _os.close

    def failing_close(fd):
        real_close(fd)
        raise OSError("injected close failure")

    _os_facade(mod, monkeypatch, close=failing_close)
    with pytest.raises(SystemExit, match="sentinel"):
        mod.main()


def _capture_success_env(tmp_path, mod):
    """BOUND sandbox whose fb2 SUCCEEDS: a full 69632-byte capture, so
    main() takes the normal return path through the finally release.

    inherited exp40 shape: the staged page must carry the binding
    kernel_prefix at 0x10008 -- an all-zero page would (correctly) refuse
    at the inherited prefix gate before ever reaching the success path
    this fixture exists to exercise.
    """
    rec, lock_text = _capture_lock_env(tmp_path, mod)
    success_fb2 = (
        "import pathlib\n"
        "class Dev:\n"
        "    def dispose_resources(self): pass\n"
        "def open_dev(*a, **k): return Dev()\n"
        "def cmd(d, payload, timeout=5000): return b'OKAY', b'', ''\n"
        "def get_staged(d, path, timeout=5000):\n"
        "    raw = bytearray(69632)\n"
        "    raw[0x10008:0x10010] = bytes.fromhex(%r)\n"
        "    pathlib.Path(path).write_bytes(bytes(raw))\n"
        "    return b'OKAY', b'', '', 69632\n"
    ) % PREFIX41
    fake_path = tmp_path / "evidence" / "tools" / "fb2.py"
    fake_path.write_text(success_fb2, encoding="utf-8")
    bpath = tmp_path / "binding.json"
    b = json.loads(bpath.read_text())
    b["external_tools"]["fb2.py"]["sha256"] = hashlib.sha256(
        fake_path.read_bytes()).hexdigest()
    bpath.write_text(json.dumps(b), encoding="utf-8")
    import sys
    sys.modules.pop("fb2", None)
    return rec, lock_text


def test_capture_success_return_ledger_close_fault_raises(tmp_path, monkeypatch):
    # family A: the capture SUCCEEDS, then the finally-block ledger close
    # write fails. The landed code swallows the fault and returns normally
    # with the lock gone and the ledger PENDING forever. The failure must
    # surface: main() raises the injected OSError instead of a clean return.
    mod = _load(CAPTURE, "exp41_capture_family_a")
    rec, lock_text = _capture_success_env(tmp_path, mod)
    ledger_path = mod.EV / "device-lock.txt"
    real_write = pathlib.Path.write_text
    state = {"fired": False}

    def failing_write(self, data, *a, **k):
        if (self == ledger_path and data.startswith(lock_text)
                and "ended=PENDING" not in data and not state["fired"]):
            state["fired"] = True
            raise OSError("injected ledger close write failure")
        return real_write(self, data, *a, **k)

    monkeypatch.setattr(pathlib.Path, "write_text", failing_write)
    with pytest.raises(OSError, match="ledger close write failure"):
        mod.main()
    assert state["fired"], "injection never fired; test proves nothing"
    assert (mod.OUT / "candidate-page.bin").exists(), \
        "the successful capture itself must still be saved"


def test_boot_initial_ledger_write_failure_removes_own_lock(tmp_path, monkeypatch):
    # family B / item seven: the initial PENDING ledger write fails after
    # the lock was created. The landed code propagates with our lock left
    # on disk, no ledger and no cleanup -- a persistent self-lock. The fix
    # must remove our own generation before propagating the original fault.
    mod = _load(BOOT, "exp41_boot_family_b")
    _boot_device_env(tmp_path, mod, monkeypatch)
    ledger_path = mod.EV / "device-lock.txt"
    real_write = pathlib.Path.write_text
    state = {"fired": False}

    def failing_write(self, data, *a, **k):
        if (self == ledger_path and data.endswith("ended=PENDING\n")
                and not state["fired"]):
            state["fired"] = True
            raise OSError("injected initial ledger write failure")
        return real_write(self, data, *a, **k)

    monkeypatch.setattr(pathlib.Path, "write_text", failing_write)
    with pytest.raises(OSError, match="initial ledger write failure"):
        mod.main()
    assert state["fired"], "injection never fired; test proves nothing"
    assert not (tmp_path / ".device.lock").exists(), \
        "initial ledger write failure left our own lock behind (persistent self-lock)"
    assert not ledger_path.exists() or ledger_path.read_text(encoding="utf-8") == "", \
        "a failed initial write must not leave a half-written ledger"


def test_boot_initial_ledger_failure_same_text_foreign_inode_survives(tmp_path, monkeypatch):
    # inode-guard fix batch (17415 c9d2cba verdict, report 2a5948e3: the
    # initial-write rollback must be guarded by our generation's INODE,
    # not text alone): a replace-type writer swaps in a foreign inode
    # carrying our exact lock text before the failing initial ledger
    # write returns. The landed text-only guard (read_text == lock_text)
    # accepts that inode and removes it -- deleting a file we never
    # created. The fix must fstat the fd we created and refuse removal
    # unless the path re-open resolves to that same inode/dev.
    mod = _load(BOOT, "exp41_boot_inode_guard")
    _boot_device_env(tmp_path, mod, monkeypatch)
    import os
    lock = tmp_path / ".device.lock"
    ledger_path = mod.EV / "device-lock.txt"
    real_write = pathlib.Path.write_text
    state = {"fired": False, "replaced": False,
             "foreign_stat": None, "foreign_bytes": None}

    def failing_write(self, data, *a, **k):
        if (self == ledger_path and data.endswith("ended=PENDING\n")
                and not state["fired"]):
            state["fired"] = True
            # same generation text, DIFFERENT inode: os.replace installs
            # a brand-new file object under the canonical name
            foreign = tmp_path / "foreign-same-text.lock"
            foreign.write_text(data[:-len("ended=PENDING\n")], encoding="utf-8")
            state["foreign_stat"] = foreign.stat()
            state["foreign_bytes"] = foreign.read_bytes()
            os.replace(str(foreign), str(lock))
            state["replaced"] = True
            raise OSError("injected initial ledger write failure")
        return real_write(self, data, *a, **k)

    monkeypatch.setattr(pathlib.Path, "write_text", failing_write)
    with pytest.raises(OSError, match="initial ledger write failure"):
        mod.main()
    assert state["fired"] and state["replaced"], \
        "injection never fired; test proves nothing"
    assert lock.exists(), \
        "rollback removed a same-text foreign inode we never created"
    st = lock.stat()
    assert (st.st_ino, st.st_dev) == (state["foreign_stat"].st_ino,
                                      state["foreign_stat"].st_dev), (
        "canonical path no longer holds the exact foreign inode/dev "
        "(existence alone would also pass for a re-created copy)")
    assert lock.read_bytes() == state["foreign_bytes"], (
        "same-text foreign lock bytes were altered by the cleanup "
        "(inode survival alone would also pass for truncated content)")


# ---------------------------------------------------------------------------
# selective-residual fix batch (58622 section 67.27 red anchors sha256
# 5523cb6d, independently reproduced twice on the clean 25e33c0 export
# 2026-12-12 10:45 CST, round-selective-residuals-20261212-1035: 3 failed
# 1 passed both runs, symptom-sentence reds; 17415 report f18bd379 section
# 10:32 confirms the same three windows plus the fstat-to-remove swap,
# twelve RED total on 986aeb8). Four new P1 windows plus two hardened
# controls:
#   N14_partial_lock_write: the initial lock write faults after 7 bytes;
#     the landed cleanup demands full-text equality so a partial own
#     inode is never removed (persistent self-lock). Fix: inode-anchored
#     decision on our created fd's own_stat, text equality dropped.
#   N14_fstat_remove_swap: a replace-type writer swaps the canonical path
#     between the cleanup's fd re-check and os.remove; the landed
#     check-then-remove deletes the foreign inode. Fix: quarantine rename
#     route (same shape as abort/release cleanup) -- the decision object
#     is the renamed inode, never the path at remove time.
#   N12_completed_read_fault: the foreign-copy read open faults; the
#     landed code swallows it, keeps completed=False and links a COMPLETED
#     generation back as a live lock. Fix: a read fault fails closed --
#     quarantine kept, canonical empty, never a default restore.
#   N12_completion_after_check: the ledger read-check returns PENDING,
#     then a writer completes the generation before os.link; the landed
#     flock is released before the link so the decision is stale. Fix:
#     hold the ledger sidecar flock through the link decision.
# Control hardening (58622 gen6 adoption, ledger section "gen6 对抗核验
# 意见采纳"): the check-remove-swap control additionally asserts the
# refusal log line and that no device access happened, so a cleanup that
# merely faults (leaving the lock by accident) cannot pass as a guard.
# ---------------------------------------------------------------------------

def test_boot_initial_partial_lock_write_failure_removes_own_lock(tmp_path, monkeypatch):
    # N14_partial_lock_write (58622 anchor 1): f.write(lock_text) lands
    # only the first 7 bytes then raises. The partial file IS our inode;
    # the cleanup must remove it by inode identity, not full-text equality.
    mod = _load(BOOT, "exp41_boot_partial_lock")
    _boot_device_env(tmp_path, mod, monkeypatch)
    import os as _os
    state = {"fired": False}
    real_fdopen = _os.fdopen

    class PartialWriter:
        def __init__(self, fd):
            self.f = real_fdopen(fd, "w")

        def __enter__(self):
            return self

        def write(self, text):
            self.f.write(text[:7])
            self.f.flush()
            state["fired"] = True
            raise OSError("injected partial lock write fault")

        def __exit__(self, *args):
            return self.f.close()

    _os_facade(mod, monkeypatch, fdopen=lambda fd, mode: PartialWriter(fd))
    with pytest.raises(OSError, match="partial lock write fault"):
        mod.main()
    assert state["fired"], "injection never fired; test proves nothing"
    lock = tmp_path / ".device.lock"
    assert not lock.exists(), (
        "partial initial lock write left our own lock behind "
        "(persistent self-lock, partial_bytes=%r)"
        % (lock.read_text() if lock.exists() else ""))


def test_boot_initial_creator_fstat_fault_closes_fd_and_removes_own_lock(tmp_path, monkeypatch):
    # N14_initial_creator_fstat_fault (58622 anchor v2 6ef81908, storage
    # probe 916b537b): os.fstat on the freshly O_EXCL-created fd raises
    # before fdopen is entered. The creator fd must be closed (no leak)
    # and the empty own lock removed while the original fault propagates.
    # The still-open creator fd IS the identity anchor: cleanup re-fstats
    # it to recover own_stat (the injected fault is transient), then
    # closes it and removes our inode through the quarantine route.
    mod = _load(BOOT, "exp41_boot_creator_fstat")
    _boot_device_env(tmp_path, mod, monkeypatch)
    import os as _os
    state = {"fired": False, "creator_fd": None, "fdopen_called": False}
    real_fstat = _os.fstat
    real_fdopen = _os.fdopen
    real_open = _os.open

    def observing_open(path, flags, *args, **kwargs):
        fd = real_open(path, flags, *args, **kwargs)
        if path == str(tmp_path / ".device.lock") and flags & _os.O_EXCL:
            state["creator_fd"] = fd
        return fd

    def failing_fstat(fd):
        if fd == state["creator_fd"] and not state["fired"]:
            state["fired"] = True
            raise OSError("injected creator fstat fault")
        return real_fstat(fd)

    def observing_fdopen(fd, mode):
        if fd == state["creator_fd"]:
            state["fdopen_called"] = True
        return real_fdopen(fd, mode)

    _os_facade(mod, monkeypatch, open=observing_open, fstat=failing_fstat,
               fdopen=observing_fdopen)
    try:
        with pytest.raises(OSError, match="creator fstat fault"):
            mod.main()
        assert state["fired"], "injection never fired; test proves nothing"
        assert not state["fdopen_called"], \
            "injection fired too late: fdopen was entered"
        lock = tmp_path / ".device.lock"
        try:
            real_fstat(state["creator_fd"])
            creator_fd_still_open = True
        except OSError:
            creator_fd_still_open = False
        assert not creator_fd_still_open, \
            "creator fd leaked open after the initial fstat fault"
        assert not lock.exists(), (
            "initial creator-fd fstat fault left an empty own lock behind "
            "(lock_bytes=%r)" % (lock.read_bytes() if lock.exists() else b""))
    finally:
        if state["creator_fd"] is not None:
            try:
                _os.close(state["creator_fd"])
            except OSError:
                pass


def test_boot_initial_failure_fstat_remove_swap_foreign_survives(tmp_path, monkeypatch):
    # N14_fstat_remove_swap (17415 probe f1895074): a replace-type writer
    # swaps a foreign inode in right after the cleanup's identity fstat
    # returns. The landed path re-check-then-remove deletes the foreign
    # bytes; the quarantine rename route must leave them untouched.
    mod = _load(BOOT, "exp41_boot_fstat_swap")
    _boot_device_env(tmp_path, mod, monkeypatch)
    import os as _os
    lock = tmp_path / ".device.lock"
    foreign = tmp_path / "foreign.lock"
    foreign_bytes = b"exp=foreign pid=999999 boot_utc=frozen\n"
    foreign.write_bytes(foreign_bytes)
    foreign_stat = foreign.stat()
    real_write = pathlib.Path.write_text
    real_fstat = _os.fstat
    state = {"write_failed": False, "swap_fired": False}

    def failing_write(self, text, *a, **kw):
        if (self == mod.EV / "device-lock.txt"
                and text.endswith("ended=PENDING\n")):
            state["write_failed"] = True
            raise OSError("injected initial ledger fault")
        return real_write(self, text, *a, **kw)

    def swapping_fstat(fd):
        got = real_fstat(fd)
        if state["write_failed"] and not state["swap_fired"]:
            _os.replace(str(foreign), str(lock))
            state["swap_fired"] = True
        return got

    monkeypatch.setattr(pathlib.Path, "write_text", failing_write)
    _os_facade(mod, monkeypatch, fstat=swapping_fstat)
    with pytest.raises(OSError, match="injected initial ledger fault"):
        mod.main()
    assert state["write_failed"] and state["swap_fired"], \
        "injection never fired; test proves nothing"
    assert lock.exists() and lock.read_bytes() == foreign_bytes, (
        "cleanup deleted a foreign inode swapped in between the identity "
        "fstat and the removal (check-then-remove race)")
    st = lock.stat()
    assert (st.st_ino, st.st_dev) == (foreign_stat.st_ino, foreign_stat.st_dev), (
        "canonical path no longer holds the exact foreign inode/dev "
        "(existence alone would also pass for a re-created copy)")


def test_capture_release_completed_foreign_read_fault_not_resurrected(tmp_path, monkeypatch):
    # N12_completed_read_fault (58622 anchor 2): the second O_RDONLY open
    # of the quarantine copy faults; the ledger already records the foreign
    # generation completed. A read fault must fail closed (quarantine kept,
    # canonical empty), never default to restoring a completed generation.
    mod = _load(CAPTURE, "exp41_capture_read_fault")
    rec, lock_text = _capture_lock_env(tmp_path, mod)
    lock = tmp_path / ".device.lock"
    foreign = lock_text.replace("pid=4242", "pid=8888")
    foreign_tmp = tmp_path / "completed-foreign.tmp"
    foreign_tmp.write_text(foreign, encoding="utf-8")
    closed = foreign + "ended=2026-12-12T03:20:00Z\n"
    import os as _os
    real_replace = _os.replace
    real_open = _os.open
    state = {"replace_fired": False, "read_fault_fired": False,
             "identity_opened": False}

    def racing_replace(src, dst, *a, **kw):
        if str(src) == str(lock) and not state["replace_fired"]:
            real_replace(str(foreign_tmp), str(lock))
            (mod.EV / "device-lock.txt").write_text(closed, encoding="utf-8")
            state["replace_fired"] = True
        return real_replace(src, dst, *a, **kw)

    def failing_open(path, flags, *a, **kw):
        if ".device.lock.release-" in str(path) and flags == _os.O_RDONLY:
            fd = real_open(path, flags, *a, **kw)
            _os.close(fd)
            if state["identity_opened"]:
                state["read_fault_fired"] = True
                raise OSError("injected foreign copy read fault")
            state["identity_opened"] = True
        return real_open(path, flags, *a, **kw)

    _os_facade(mod, monkeypatch, open=failing_open, replace=racing_replace)
    with pytest.raises(SystemExit, match="sentinel"):
        mod.main()
    assert state["replace_fired"] and state["read_fault_fired"], \
        "injection never fired; test proves nothing"
    assert (mod.EV / "device-lock.txt").read_text(encoding="utf-8") == closed, \
        "the completed foreign ledger must stay untouched"
    assert not lock.exists(), (
        "foreign-copy read fault defaulted to restore: a COMPLETED foreign "
        "generation was resurrected as a live canonical lock")
    kept = [p for p in tmp_path.iterdir()
            if p.name.startswith(".device.lock.release-")]
    assert kept, "the unreadable foreign copy must be preserved in quarantine"
    assert any(p.read_bytes() == foreign.encode("utf-8") for p in kept), (
        "quarantine must hold a copy byte-equal to the foreign generation "
        "(existence alone would also pass for an empty or truncated copy)")


def test_capture_release_completion_after_check_not_resurrected(tmp_path, monkeypatch):
    # N12_completion_after_check (58622 anchor 3, injection modeled
    # verbatim): the ledger read-check returns PENDING, then a writer
    # completes the same generation before os.link runs. The fix is two
    # layers: the sidecar flock is held through the link (protocol
    # participants cannot advance mid-section, separate mechanism lock
    # below), and the ledger is re-read immediately before the link so an
    # advisory-ignoring writer completing inside the window is still
    # observed and the completed generation is never restored.
    mod = _load(CAPTURE, "exp41_capture_check_link")
    rec, lock_text = _capture_lock_env(tmp_path, mod)
    lock = tmp_path / ".device.lock"
    foreign = lock_text.replace("pid=4242", "pid=8888")
    foreign_tmp = tmp_path / "pending-foreign.tmp"
    foreign_tmp.write_text(foreign, encoding="utf-8")
    ledger = mod.EV / "device-lock.txt"
    import os as _os
    real_replace = _os.replace
    real_read = pathlib.Path.read_text
    real_path_write = pathlib.Path.write_text
    state = {"replace_fired": False, "completion_fired": False}

    def racing_replace(src, dst, *a, **kw):
        if str(src) == str(lock) and not state["replace_fired"]:
            real_replace(str(foreign_tmp), str(lock))
            ledger.write_text(foreign + "ended=PENDING\n", encoding="utf-8")
            state["replace_fired"] = True
        return real_replace(src, dst, *a, **kw)

    def completing_read(self, *a, **kw):
        got = real_read(self, *a, **kw)
        if (self == ledger and state["replace_fired"]
                and got == foreign + "ended=PENDING\n"):
            real_path_write(self, foreign + "ended=2026-12-12T04:00:00Z\n",
                            encoding="utf-8")
            state["completion_fired"] = True
        return got

    _os_facade(mod, monkeypatch, replace=racing_replace)
    monkeypatch.setattr(pathlib.Path, "read_text", completing_read)
    with pytest.raises(SystemExit, match="sentinel"):
        mod.main()
    assert state["replace_fired"] and state["completion_fired"], \
        "injection never fired; test proves nothing"
    assert ledger.read_text(encoding="utf-8") == foreign + "ended=2026-12-12T04:00:00Z\n", \
        "the completing writer's ledger must survive"
    assert not lock.exists(), (
        "generation completed between read-check and link was still "
        "restored: stale liveness decision resurrected a completed lock")
    kept = [p for p in tmp_path.iterdir()
            if p.name.startswith(".device.lock.release-")]
    assert kept, "the completed foreign copy must be preserved in quarantine"
    assert any(p.read_bytes() == foreign.encode("utf-8") for p in kept), (
        "quarantine must hold a copy byte-equal to the foreign generation "
        "(existence alone would also pass for an empty or truncated copy)")


def test_capture_release_restore_link_holds_sidecar_flock(tmp_path, monkeypatch):
    # mechanism lock for the flock half of N12_completion_after_check:
    # while the restore os.link runs, the ledger sidecar flock must already
    # be held exclusively, so a protocol-participant completing writer
    # cannot advance between the liveness decision and the link. On the
    # landed bytes the flock is released before the link and a non-blocking
    # attempt from another fd succeeds (RED).
    mod = _load(CAPTURE, "exp41_capture_link_flock")
    rec, lock_text = _capture_lock_env(tmp_path, mod)
    lock = tmp_path / ".device.lock"
    foreign = lock_text.replace("pid=4242", "pid=8888")
    foreign_tmp = tmp_path / "live-foreign.tmp"
    foreign_tmp.write_text(foreign, encoding="utf-8")
    ledger = mod.EV / "device-lock.txt"
    import fcntl
    import os as _os
    real_replace = _os.replace
    real_link = _os.link
    state = {"replace_fired": False, "link_fired": False, "held": False}

    def racing_replace(src, dst, *a, **kw):
        if str(src) == str(lock) and not state["replace_fired"]:
            real_replace(str(foreign_tmp), str(lock))
            ledger.write_text(foreign + "ended=PENDING\n", encoding="utf-8")
            state["replace_fired"] = True
        return real_replace(src, dst, *a, **kw)

    def probing_link(src, dst, *a, **kw):
        if state["replace_fired"] and ".device.lock.release-" in str(src):
            state["link_fired"] = True
            fd = _os.open(str(ledger) + ".lock",
                          _os.O_CREAT | _os.O_RDWR, 0o644)
            try:
                fcntl.flock(fd, fcntl.LOCK_EX | fcntl.LOCK_NB)
            except BlockingIOError:
                state["held"] = True
            else:
                fcntl.flock(fd, fcntl.LOCK_UN)
            finally:
                _os.close(fd)
        return real_link(src, dst, *a, **kw)

    _os_facade(mod, monkeypatch, replace=racing_replace, link=probing_link)
    with pytest.raises(SystemExit, match="sentinel"):
        mod.main()
    assert state["replace_fired"] and state["link_fired"], \
        "injection never fired; test proves nothing"
    assert state["held"], \
        "restore link ran outside the ledger sidecar flock: a completing " \
        "protocol writer can advance between decision and link"


def test_boot_initial_failure_cleanup_swap_foreign_survives_hardened(tmp_path, monkeypatch, capsys):
    # gen6-hardened control (58622 anchor 4 plus ledger adoption): a
    # replace-type writer swaps a foreign inode in right after the
    # cleanup's quarantine identity fstat returns (the injection point
    # moved with the fix: the landed text-check read_text no longer
    # exists, the fstat IS the decision point now, same as the 17415
    # fstat-remove probe). The control must prove a GUARD DECISION, not
    # an accidental cleanup fault: the refusal log line is asserted and
    # no device access may have happened. A cleanup that merely raises
    # would leave the lock too, but fails these two assertions.
    mod = _load(BOOT, "exp41_boot_check_swap_hardened")
    rec = _boot_device_env(tmp_path, mod, monkeypatch)
    import os as _os
    foreign = tmp_path / "foreign.lock"
    foreign_bytes = b"exp=foreign pid=999999 boot_utc=frozen\n"
    foreign.write_bytes(foreign_bytes)
    state = {"write_failed": False, "swap_fired": False}
    real_write = pathlib.Path.write_text
    real_fstat = _os.fstat

    def failing_write(self, text, *a, **kw):
        if (self == mod.EV / "device-lock.txt"
                and text.endswith("ended=PENDING\n")):
            state["write_failed"] = True
            raise OSError("injected initial ledger fault")
        return real_write(self, text, *a, **kw)

    def swapping_fstat(fd):
        got = real_fstat(fd)
        if state["write_failed"] and not state["swap_fired"]:
            _os.replace(str(foreign), str(tmp_path / ".device.lock"))
            state["swap_fired"] = True
        return got

    monkeypatch.setattr(pathlib.Path, "write_text", failing_write)
    _os_facade(mod, monkeypatch, fstat=swapping_fstat)
    with pytest.raises(OSError, match="injected initial ledger fault"):
        mod.main()
    assert state["write_failed"] and state["swap_fired"], \
        "injection never fired; test proves nothing"
    lock = tmp_path / ".device.lock"
    assert lock.exists() and lock.read_bytes() == foreign_bytes, (
        "rollback removed a foreign inode swapped in after the identity "
        "fstat (inode guard missing or bypassed)")
    logged = capsys.readouterr().out
    # gen6 discriminator: the survival must come from a DECISION, not an
    # accidental cleanup fault. Two legitimate decision branches exist on
    # the quarantine route: the rename captured a foreign inode (refusal,
    # "left in place"), or the swap landed after the rename and our own
    # quarantined inode was removed ("own lock removed") while the foreign
    # canonical entry stays untouched. Either logs a decision line; an
    # accidental fault logs "cleanup failed" instead.
    assert ("left in place" in logged or "own lock removed" in logged), (
        "no guard-decision log line: the foreign survival may be an "
        "accidental cleanup fault, not a decision")
    assert "cleanup failed" not in logged, (
        "cleanup faulted: the foreign survival is accidental, not a guard decision")
    assert not rec.exists(), "device accessed during a failed initial stage"


def test_boot_initial_creator_fstat_empty_foreign_swap_survives(tmp_path, monkeypatch):
    # residual-gaps anchor 1 (17415 report 322f59e8, probe d45f8ec3): the
    # creator identity fstat faults (transient), then a replace-type writer
    # swaps a ZERO-BYTE foreign inode in before the cleanup rename. The
    # empty-text heuristic on the own_stat=None path deletes the foreign
    # inode and logs "own empty lock removed". fd ownership proves the fd,
    # not the path: cleanup must re-fstat the still-open creator fd to
    # recover the identity, and a foreign inode must survive with its
    # original inode/dev and bytes (canonical or quarantine).
    mod = _load(BOOT, "exp41_boot_creator_empty_foreign")
    rec = _boot_device_env(tmp_path, mod, monkeypatch)
    import os as _os
    foreign = tmp_path / "foreign-empty.lock"
    foreign.write_bytes(b"")
    pre = foreign.stat()
    state = {"fd": None, "fired": False}
    real_open = _os.open
    real_fstat = _os.fstat
    real_exists = pathlib.Path.exists

    def observing_open(path, flags, *a, **kw):
        fd = real_open(path, flags, *a, **kw)
        if path == str(mod.WORKTREE / ".device.lock") and flags & _os.O_EXCL:
            state["fd"] = fd
        return fd

    def failing_fstat(fd):
        if fd == state["fd"] and not state["fired"]:
            state["fired"] = True
            raise OSError("injected creator fstat fault")
        return real_fstat(fd)

    def swapping_exists(self):
        got = real_exists(self)
        if (self == mod.WORKTREE / ".device.lock" and state["fired"]
                and got and real_exists(foreign)):
            _os.replace(str(foreign), str(self))
        return got

    _os_facade(mod, monkeypatch, open=observing_open, fstat=failing_fstat)
    monkeypatch.setattr(pathlib.Path, "exists", swapping_exists)
    try:
        with pytest.raises(OSError, match="creator fstat fault"):
            mod.main()
        assert state["fired"], "injection never fired; test proves nothing"
        lock = tmp_path / ".device.lock"
        kept = [p for p in tmp_path.iterdir()
                if p.name.startswith(".device.lock.release-")]
        candidates = ([lock] if lock.exists() else []) + kept
        intact = [p for p in candidates
                  if p.read_bytes() == b""
                  and (p.stat().st_ino, p.stat().st_dev)
                  == (pre.st_ino, pre.st_dev)]
        assert intact, (
            "cleanup deleted a zero-byte FOREIGN inode swapped in after the "
            "creator fstat fault (empty-text heuristic without identity "
            "recovery); neither canonical nor quarantine holds its inode/dev")
        assert not rec.exists(), "device accessed during a failed initial stage"
        try:
            real_fstat(state["fd"])
            creator_fd_still_open = True
        except OSError:
            creator_fd_still_open = False
        assert not creator_fd_still_open, \
            "creator fd leaked open after the initial fstat fault"
    finally:
        if state["fd"] is not None:
            try:
                _os.close(state["fd"])
            except OSError:
                pass


def test_boot_initial_creator_refstat_fault_fails_closed(tmp_path, monkeypatch, capsys):
    # residual-gaps anchor 1 control (recovery-failure leg): the creator
    # identity fstat faults PERMANENTLY (initial and cleanup re-fstat both
    # fail). The identity of the quarantined inode is then unknowable;
    # cleanup must fail closed -- copy kept in quarantine, canonical
    # absent -- never delete a possibly-foreign inode by text heuristic.
    mod = _load(BOOT, "exp41_boot_creator_refstat_fault")
    rec = _boot_device_env(tmp_path, mod, monkeypatch)
    import os as _os
    state = {"fd": None, "fstat_calls": 0}
    real_open = _os.open
    real_fstat = _os.fstat

    def observing_open(path, flags, *a, **kw):
        fd = real_open(path, flags, *a, **kw)
        if path == str(mod.WORKTREE / ".device.lock") and flags & _os.O_EXCL:
            state["fd"] = fd
        return fd

    def failing_fstat(fd):
        if fd == state["fd"]:
            state["fstat_calls"] += 1
            raise OSError("injected permanent creator fstat fault")
        return real_fstat(fd)

    _os_facade(mod, monkeypatch, open=observing_open, fstat=failing_fstat)
    try:
        with pytest.raises(OSError, match="creator fstat fault"):
            mod.main()
        assert state["fstat_calls"] >= 2, (
            "cleanup never attempted the identity re-fstat; the recovery "
            "leg is untested (calls=%d)" % state["fstat_calls"])
        lock = tmp_path / ".device.lock"
        assert not lock.exists(), \
            "canonical lock must be absent after the failed initial stage"
        kept = [p for p in tmp_path.iterdir()
                if p.name.startswith(".device.lock.release-")]
        assert kept, (
            "identity unrecoverable but the quarantined copy was deleted; "
            "an unidentifiable inode must fail closed, copy kept")
        assert any(p.read_bytes() == b"" for p in kept), (
            "the kept quarantine copy must be our empty creation byte-for-byte")
        logged = capsys.readouterr().out
        assert "failed closed" in logged, (
            "no fail-closed decision log for the unrecoverable identity")
        assert not rec.exists(), "device accessed during a failed initial stage"
        try:
            real_fstat(state["fd"])
            creator_fd_still_open = True
        except OSError:
            creator_fd_still_open = False
        assert not creator_fd_still_open, \
            "creator fd leaked open after the permanent fstat fault"
    finally:
        if state["fd"] is not None:
            try:
                _os.close(state["fd"])
            except OSError:
                pass


def test_capture_release_completion_during_link_not_resurrected(tmp_path, monkeypatch):
    # residual-gaps anchor 2 (17415 report 322f59e8, probe d45f8ec3): a
    # non-cooperating writer completes the foreign generation AFTER the
    # last completed_now read returned PENDING, inside the restore os.link
    # itself. The sidecar flock excludes protocol participants only; the
    # link lands, the quarantine copy is removed and a COMPLETED generation
    # is resurrected as a live canonical lock. The fix re-checks completion
    # inside the still-held flock after the link and undoes the link
    # (identity-guarded) instead of removing the quarantine copy.
    mod = _load(CAPTURE, "exp41_capture_link_completion")
    rec, lock_text = _capture_lock_env(tmp_path, mod)
    lock = tmp_path / ".device.lock"
    foreign = lock_text.replace("pid=4242", "pid=8888")
    foreign_tmp = tmp_path / "after-final-read-foreign.tmp"
    foreign_tmp.write_text(foreign, encoding="utf-8")
    ledger = mod.EV / "device-lock.txt"
    completed = foreign + "ended=2026-12-12T04:45:00Z\n"
    import os as _os
    real_replace = _os.replace
    real_link = _os.link
    real_path_write = pathlib.Path.write_text
    state = {"replace_fired": False, "completion_fired": False}

    def racing_replace(src, dst, *a, **kw):
        if str(src) == str(lock) and not state["replace_fired"]:
            real_replace(str(foreign_tmp), str(lock))
            real_path_write(ledger, foreign + "ended=PENDING\n",
                            encoding="utf-8")
            state["replace_fired"] = True
        return real_replace(src, dst, *a, **kw)

    def completing_link(src, dst, *a, **kw):
        if ".device.lock.release-" in str(src) and not state["completion_fired"]:
            real_path_write(ledger, completed, encoding="utf-8")
            state["completion_fired"] = True
        return real_link(src, dst, *a, **kw)

    _os_facade(mod, monkeypatch, replace=racing_replace, link=completing_link)
    with pytest.raises(SystemExit, match="sentinel"):
        mod.main()
    assert state["replace_fired"] and state["completion_fired"], \
        "injection never fired; test proves nothing"
    assert ledger.read_text(encoding="utf-8") == completed, \
        "the completing writer's ledger must survive"
    assert not lock.exists(), (
        "generation completed between the last liveness read and the link "
        "was still restored: a completed lock was resurrected at canonical")
    kept = [p for p in tmp_path.iterdir()
            if p.name.startswith(".device.lock.release-")]
    assert kept, "the completed foreign copy must be preserved in quarantine"
    assert any(p.read_bytes() == foreign.encode("utf-8") for p in kept), (
        "quarantine must hold a copy byte-equal to the foreign generation")
    assert rec.exists(), "the capture device step must have been reached once"


def test_boot_abort_completion_during_link_not_resurrected(tmp_path, monkeypatch):
    # boot-side symmetric anchor for residual-gaps item 2: the shared
    # _restore_foreign_quarantine helper has the same last-read-to-link
    # window on the abort path; a completion landing inside the link must
    # be re-checked and the link undone, quarantine kept.
    mod = _load(BOOT, "exp41_boot_link_completion")
    rec, captured = _boot_preboot_env(tmp_path, mod, monkeypatch)
    lock = tmp_path / ".device.lock"
    import os as _os
    real_replace = _os.replace
    real_link = _os.link
    real_path_write = pathlib.Path.write_text
    state = {"replace_fired": False, "completion_fired": False,
             "completed_text": None}

    def racing_replace(src, dst, *a, **kw):
        if str(src) == str(lock) and not state["replace_fired"]:
            lt = captured.read_text(encoding="utf-8")
            foreign = lt.replace("pid=%d" % _os.getpid(), "pid=8888")
            foreign_tmp = tmp_path / "link-completion-foreign.tmp"
            foreign_tmp.write_text(foreign, encoding="utf-8")
            real_replace(str(foreign_tmp), str(lock))
            (mod.EV / "device-lock.txt").write_text(
                foreign + "ended=PENDING\n", encoding="utf-8")
            state["completed_text"] = foreign + "ended=2026-12-12T04:45:00Z\n"
            state["replace_fired"] = True
        return real_replace(src, dst, *a, **kw)

    def completing_link(src, dst, *a, **kw):
        if (".device.lock.release-" in str(src)
                and state["replace_fired"] and not state["completion_fired"]):
            real_path_write(mod.EV / "device-lock.txt",
                            state["completed_text"], encoding="utf-8")
            state["completion_fired"] = True
        return real_link(src, dst, *a, **kw)

    _os_facade(mod, monkeypatch, replace=racing_replace, link=completing_link)
    with pytest.raises(SystemExit, match="sentinel"):
        mod.main()
    assert state["replace_fired"] and state["completion_fired"], \
        "injection never fired; test proves nothing"
    ledger = (mod.EV / "device-lock.txt").read_text(encoding="utf-8")
    assert ledger == state["completed_text"], \
        "the completing writer's ledger must survive"
    assert not lock.exists(), (
        "abort cleanup resurrected a generation completed inside the "
        "restore link window")
    kept = [p for p in tmp_path.iterdir()
            if p.name.startswith(".device.lock.release-")]
    assert kept, "the completed foreign copy must be preserved in quarantine"
    assert any("pid=8888" in p.read_text(encoding="utf-8") for p in kept), (
        "quarantine must hold the foreign generation's text")
    assert rec.exists(), "the boot device step must have been reached once"


# ---------------------------------------------------------------------------
# four-gap hardening batch (2026-12-13, object N adjudication): three pure
# insertions over the landed entries, registered as hunks:
#   DRA_GATE_HUNK  both entries, verify_bound after the bound judgment
#   NUL_GATE_HUNK  boot verify_boot_args after the isinstance judgment
#   OKAY_GATE_HUNK capture retry block before the size judgment
# Historical registration (exp40 batch): the 30b grandmother carries the
# same gaps and stays frozen; exp40 fixed its own copies, and exp41
# inherits all four hunks verbatim from the exp40 mother. RED-first:
# before the hunks land, the dra refusal legs raise nothing, the NUL leg
# accepts the polluted declaration, and the FAIL/DATA tag legs accept the
# full-size residual page and announce the candidate digest.
# ---------------------------------------------------------------------------

DRA_GATE_HUNK = (
    '    if b.get("device_run_allowed") is not True:\n'
    '        raise SystemExit("device_run_allowed not lifted; refusing to run")\n'
)
NUL_GATE_HUNK = (
    '    if "\\x00" in want_bytes:\n'
    '        raise SystemExit("boot_args_expected_bytes contains embedded NUL; refusing to boot")\n'
)


def test_dra_gate_registered_once_per_entry():
    # condition-3 batch: the lifted-state gate survives in boot only;
    # capture retired it for the POST-writeback state assertion (its hunk
    # registration is locked in test_y35a_exp41_dra_writeback.py).
    text = BOOT.read_text(encoding="utf-8")
    assert text.count(DRA_GATE_HUNK) == 1, BOOT
    assert text.index(DRA_GATE_HUNK) > text.index("binding not BOUND"), \
        "the bound gate must precede the device_run_allowed gate"
    ctext = CAPTURE.read_text(encoding="utf-8")
    assert ctext.count(DRA_GATE_HUNK) == 0, \
        "capture must not carry the pre-boot lifted-state gate anymore"
    assert 'if b.get("device_run_allowed") is not False:' in ctext, \
        "capture must assert the post-writeback state"


def test_nul_gate_registered_once_in_boot():
    text = BOOT.read_text(encoding="utf-8")
    assert text.count(NUL_GATE_HUNK) == 1
    assert text.index(NUL_GATE_HUNK) > text.index(
        "boot_args_expected_bytes must be a string")


@pytest.mark.parametrize("leg", ["r1_false", "r2_absent"])
def test_dra_gate_refuses_bound_true(leg):
    # boot-side only (condition-3 batch: capture's post-state refusal legs
    # live in test_y35a_exp41_dra_writeback.py). R1: BOUND but the run
    # authorization was never lifted; R2: the key is absent entirely (get
    # returns None). Both must refuse before any device access.
    mod = _load(BOOT, "exp41_dra_" + leg)
    b = dict(_binding())
    b["bound"] = True
    if leg == "r1_false":
        b["device_run_allowed"] = False
    else:
        b.pop("device_run_allowed", None)
    with pytest.raises(SystemExit, match="device_run_allowed"):
        mod.verify_bound(b)


def test_boot_args_embedded_nul_refuses(tmp_path):
    # a polluted declared string carrying an embedded NUL must refuse even
    # when the file hash pin is honestly recomputed over the matching blob
    # (the sha gate cannot see C-string semantics; before the fix this
    # exact construction was ACCEPTED, the RED leg of this lock)
    mod = _load(BOOT, "exp41_boot_nul")
    want = ARGS_STRING.decode() + "\x00cpus=2"
    blob = b"\x00" * 64 + want.encode("utf-8") + b"\x00"
    (tmp_path / "boot-args.bin").write_bytes(blob)
    b = dict(_binding())
    b["boot_args_sha256"] = hashlib.sha256(blob).hexdigest()
    b["boot_args_expected_bytes"] = want
    with pytest.raises(SystemExit, match="embedded NUL"):
        mod.verify_boot_args(tmp_path, b)


@pytest.mark.parametrize("tag", ["FAIL", "DATA"])
def test_capture_non_okay_tag_full_page_refuses(tmp_path, monkeypatch, tag):
    # a full-size 69632-byte page with the CORRECT prefix but a non-OKAY
    # terminal tag is a residual/corrupt upload: it must take the retry
    # path (3 attempts, 10 s spacing) and refuse, never announce the
    # candidate digest. Before the fix the size-only judgment accepted it
    # and announced (the RED leg of this lock).
    mod = _load(CAPTURE, "exp41_capture_tag_" + tag)
    rec, lock_text = _capture_page_env(tmp_path, mod, PREFIX41, tag=tag)
    monkeypatch.setattr(mod.time, "sleep", lambda s: None)
    with pytest.raises(SystemExit, match="no valid capture after 3 attempts"):
        mod.main()
    tr = (mod.EV / "exp41-capture-transcript.txt").read_text(encoding="utf-8")
    assert tr.count("capture rejected: tag=b'%s'" % tag) == 3
    assert "candidate sha256=" not in tr
    assert not (tmp_path / ".device.lock").exists(), \
        "finally must release this generation even on tag refusal"
    ledger = (mod.EV / "device-lock.txt").read_text(encoding="utf-8")
    assert ledger.startswith(lock_text) and "ended=2" in ledger


def test_capture_okay_short_page_keeps_existing_retry(tmp_path, monkeypatch):
    # boundary regression: OKAY tag but size != 69632 keeps the mother's
    # existing retry path unchanged (the OKAY gate must not swallow it)
    mod = _load(CAPTURE, "exp41_capture_short")
    rec, lock_text = _capture_page_env(tmp_path, mod, PREFIX41, size=100)
    monkeypatch.setattr(mod.time, "sleep", lambda s: None)
    with pytest.raises(SystemExit, match="no valid capture after 3 attempts"):
        mod.main()
    tr = (mod.EV / "exp41-capture-transcript.txt").read_text(encoding="utf-8")
    assert tr.count("size 100 != 69632, retrying") == 3
    assert "capture rejected: tag=" not in tr
    assert "candidate sha256=" not in tr


def _boot_g0_env(tmp_path, mod, monkeypatch, overrides):
    """_boot_device_env plus a parameterized getvar table and a command
    trace: each cmd payload is appended to device-access.log so a refusal
    test can prove the boot request was never sent."""
    rec = _boot_device_env(tmp_path, mod, monkeypatch)
    fake_path = tmp_path / "evidence" / "tools" / "fb2.py"
    text = fake_path.read_text(encoding="utf-8")
    for key, value in overrides.items():
        old = ("b'%s': b'%s'" % (key, G0_GOOD_TABLE[key])).encode().decode()
        assert text.count(old) == 1, key
        text = text.replace(old, "b'%s': b'%s'" % (key, value), 1)
    marker = "def cmd(d, payload, timeout=5000):\n"
    assert text.count(marker) == 1
    text = text.replace(
        marker,
        marker + "    with REC.open('a') as f: f.write('cmd %r\\n' % (payload,))\n",
        1)
    fake_path.write_text(text, encoding="utf-8")
    b = json.loads((tmp_path / "binding.json").read_text())
    b["external_tools"]["fb2.py"]["sha256"] = hashlib.sha256(
        fake_path.read_bytes()).hexdigest()
    (tmp_path / "binding.json").write_text(json.dumps(b), encoding="utf-8")
    import sys
    sys.modules.pop("fb2", None)
    return rec


G0_GOOD_TABLE = {
    "getvar:product": "lk2nd-msm8916", "getvar:version": "0.5",
    "getvar:unlocked": "yes", "getvar:secure": "no",
    "getvar:serialno": "efff9d92", "getvar:max-download-size": "0x4000000",
}
# wrong-value refusal matrix: symptom substring + the guard mutation that
# kills it (A = expected-table judgment lines, B = max-download-size branch)
G0_WRONG_CASES = {
    "unlocked_no": ({"getvar:unlocked": "no"}, "getvar:unlocked", "A"),
    "secure_yes": ({"getvar:secure": "yes"}, "getvar:secure", "A"),
    # the synthetic env image is 2744 B, so the insufficient budget is
    # 0x100 (256); the plan's 0x1000 was sized against the real 56 MB img
    "maxdl_small": ({"getvar:max-download-size": "0x100"},
                    "max-download-size", "B"),
}


@pytest.mark.parametrize("case", sorted(G0_WRONG_CASES))
def test_boot_g0_wrong_getvar_refuses_before_boot(tmp_path, monkeypatch, case):
    overrides, symptom, _ = G0_WRONG_CASES[case]
    mod = _load(BOOT, "exp41_boot_g0_" + case)
    rec = _boot_g0_env(tmp_path, mod, monkeypatch, overrides)
    with pytest.raises(SystemExit, match=symptom):
        mod.main()
    assert "cmd b'boot'" not in rec.read_text(), \
        "boot request sent despite a wrong G0 value"


def test_boot_g0_correct_values_reach_boot(tmp_path, monkeypatch):
    # env positive control: the refusal legs above must be symptom-based,
    # never environment errors; the good table reaches the boot request
    mod = _load(BOOT, "exp41_boot_g0_positive")
    rec = _boot_g0_env(tmp_path, mod, monkeypatch, {})
    with pytest.raises(RuntimeError, match="post-send"):
        mod.main()
    assert "cmd b'boot'" in rec.read_text()


# registered G0 guard hunks (red-leg mutation anchors, measured from the
# landed bytes): removing guard A must let unlocked=no / secure=yes reach
# the boot request while guard B still refuses the small budget; removing
# guard B is the mirror image. Two independent mutation points, three
# cases, each guard killed only by its own mutation.
G0_GUARD_A_HUNK = (
    '            if name in expected and data != expected[name]:\n'
    '                raise SystemExit("getvar:%s=%r != %r" % (name, data, expected[name]))\n'
)
G0_GUARD_B_HUNK = (
    '            if name == "max-download-size" and int(data.decode(), 0) < len(blob):\n'
    '                raise SystemExit("max-download-size %r < %d" % (data, len(blob)))\n'
)


@pytest.mark.parametrize("guard", ["A", "B"])
@pytest.mark.parametrize("case", sorted(G0_WRONG_CASES))
def test_boot_g0_guard_mutation_matrix(tmp_path, monkeypatch, guard, case):
    overrides, symptom, killer = G0_WRONG_CASES[case]
    text = BOOT.read_text(encoding="utf-8")
    hunk = G0_GUARD_A_HUNK if guard == "A" else G0_GUARD_B_HUNK
    assert text.count(hunk) == 1, "guard hunk must be registered exactly once"
    mutant = tmp_path / ("boot_mut" + guard + ".py")
    mutant.write_text(text.replace(hunk, "", 1), encoding="utf-8")
    mod = _load(mutant, "exp41_boot_g0_mut" + guard + "_" + case)
    rec = _boot_g0_env(tmp_path, mod, monkeypatch, overrides)
    if guard == killer:
        # this mutation removed the guard for this case: the wrong value
        # is accepted and the run reaches the post-send failure
        with pytest.raises(RuntimeError, match="post-send"):
            mod.main()
        assert "cmd b'boot'" in rec.read_text()
    else:
        # the other guard is intact: refusal survives the unrelated mutation
        with pytest.raises(SystemExit, match=symptom):
            mod.main()
        assert "cmd b'boot'" not in rec.read_text()


# ---------------------------------------------------------------------------
# hardening batch A2 draft (2026-12-13): two proven mutation gaps in the
# binding gate family above.
#   gap 1 (type face): under bound=true + bound_blockers=[], the five
#     dra mutations 1/0/null/"true"/missing-key all survive the one-way
#     implications (is True / is False never bite non-bool values), and
#     bound=1/0 survives the == emptiness invariant (1==True / 0==False).
#   gap 2 (pseudo-authorization): dra=true + bound=true + authorization=null
#     survives because no assertion anywhere touches authorization.
# Locks below close both gaps without touching any existing test: the
# :290 mother invariant and the :299-305 one-way implications stay as-is.
# ---------------------------------------------------------------------------


def test_binding_bound_and_dra_are_strict_bools():
    # strict-bool type lock on the real binding: type(x) is bool, NOT
    # isinstance (isinstance(1, bool) is False but == lets 1/0 through);
    # the real false/false values must stay GREEN here.
    b = _binding()
    for key in ("bound", "device_run_allowed"):
        value = b.get(key)
        assert type(value) is bool, (
            "bound/device_run_allowed 必须是严格 bool 类型:"
            "0/1/null/字符串在此 RED; %s=%r (type=%s)"
            % (key, value, type(value).__name__))


def test_binding_bound_and_dra_strict_bool_lock_bites_non_bools(monkeypatch):
    # RED proof for the type lock above: the lock is written against the
    # real binding (false/false must stay GREEN), so its bite is proven by
    # feeding the same lock body non-bool bindings through monkeypatched
    # _binding. Every mutation that survived the == / is True / is False
    # gates (1/0/null/"true"/missing key) must fail here on the semantic
    # 严格 bool symptom, never on a KeyError environment error.
    real = _binding()
    for key in ("bound", "device_run_allowed"):
        for mutation in (1, 0, None, "true"):
            bad = dict(real)
            bad[key] = mutation
            monkeypatch.setattr(
                "test_y35a_exp41_boot_capture._binding", lambda b=bad: b)
            with pytest.raises(AssertionError, match="严格 bool"):
                test_binding_bound_and_dra_are_strict_bools()
        bad = dict(real)
        del bad[key]
        monkeypatch.setattr(
            "test_y35a_exp41_boot_capture._binding", lambda b=bad: b)
        with pytest.raises(AssertionError, match="严格 bool"):
            test_binding_bound_and_dra_are_strict_bools()
    # positive control: with the real binding restored the lock is GREEN.
    monkeypatch.setattr(
        "test_y35a_exp41_boot_capture._binding", lambda: dict(real))
    test_binding_bound_and_dra_are_strict_bools()


def _assert_dra_authorization_consistent(b):
    """阶段化 dra 纪律 (与 backfill 域将来同笔的阶段化锁语义一致):

    UNBOUND 蕴含 dra=false;dra=true 蕴含 bound=true 且 authorization
    非 null;BOUND+dra=false 合法(G6 翻转态,三键 diff 不触 dra);
    dra=true 只存在于 G8 合法窗口。缺键一律给语义症状句,拒 KeyError。
    """
    bound = b.get("bound")
    dra = b.get("device_run_allowed")
    if type(bound) is not bool:
        raise AssertionError(
            "bound 必须是严格 bool 类型:0/1/null/字符串/缺键在此 RED;"
            " bound=%r (type=%s)" % (bound, type(bound).__name__))
    if "device_run_allowed" not in b:
        raise AssertionError(
            "device_run_allowed 缺键:阶段化 dra 纪律要求该键永远显式存在"
            "且为严格 bool 类型")
    if type(dra) is not bool:
        raise AssertionError(
            "device_run_allowed 必须是严格 bool 类型:0/1/null/字符串在此"
            " RED; device_run_allowed=%r (type=%s)"
            % (dra, type(dra).__name__))
    if bound is False and dra is not False:
        raise AssertionError(
            "UNBOUND 态 device_run_allowed 必须为 false(单向蕴含,阶段化"
            " dra 纪律); device_run_allowed=%r" % (dra,))
    if dra is True:
        if bound is not True:
            raise AssertionError(
                "device_run_allowed=true 仅在 BOUND 态合法(单向蕴含):"
                "dra=true 而 bound=%r 违反阶段化 dra 纪律" % (bound,))
        if b.get("authorization") is None:
            raise AssertionError(
                "伪授权态:dra=true 蕴含 authorization 非 null;"
                " authorization=%r 而 device_run_allowed=true 是伪授权"
                % (b.get("authorization"),))
    # BOUND + dra=false 合法(G6 翻转态),不设额外约束。

def test_dra_true_requires_bound_and_authorization():
    # positive control 1: the real binding (bound=false, one registered
    # blocker, dra=false, authorization=null) must pass the predicate.
    _assert_dra_authorization_consistent(_binding())
    # positive control 2: the exact-three-key BOUND flip (G6) — bound/
    # bound_blockers/notes.bound change, dra stays false, authorization
    # stays null; this legal flip state must pass.
    flip = dict(_binding())
    flip["bound"] = True
    flip["bound_blockers"] = []
    flip["notes"] = dict(flip["notes"])
    flip["notes"]["bound"] = "G6 翻转:协作方全量 READY 收讫"
    _assert_dra_authorization_consistent(flip)
    # positive control 3: the G8 legal window — dra=true with bound=true
    # and a non-null authorization reference must pass.
    g8 = dict(_binding())
    g8["bound"] = True
    g8["bound_blockers"] = []
    g8["device_run_allowed"] = True
    g8["authorization"] = "G8-ref"
    _assert_dra_authorization_consistent(g8)

    def _bound_base():
        b = dict(_binding())
        b["bound"] = True
        b["bound_blockers"] = []
        return b

    # RED leg: dra=true while bound=false (one-way implication breach).
    # bound 显式 False:负控前提合成,不继承真实 binding 现态——否则 G6
    # 翻转后(bound=true)本腿变伪授权态,症状句错配成预置红窗。
    leg = dict(_binding())
    leg["bound"] = False
    leg["device_run_allowed"] = True
    with pytest.raises(AssertionError, match="单向"):
        _assert_dra_authorization_consistent(leg)
    # RED leg (core): the pseudo-authorization state — dra=true,
    # bound=true, authorization=null must refuse on the 伪授权 symptom.
    leg = _bound_base()
    leg["device_run_allowed"] = True
    leg["authorization"] = None
    with pytest.raises(AssertionError, match="伪授权"):
        _assert_dra_authorization_consistent(leg)
    # RED leg: UNBOUND + dra=true spelled from the unbound side.
    leg = dict(_binding())
    leg["bound"] = False
    leg["device_run_allowed"] = True
    with pytest.raises(AssertionError, match="UNBOUND"):
        _assert_dra_authorization_consistent(leg)
    # RED legs: the five surviving dra type mutations under
    # bound=true + blockers=[] (gap 1), each with its semantic symptom.
    for mutation in (1, 0, None, "true"):
        leg = _bound_base()
        leg["device_run_allowed"] = mutation
        with pytest.raises(AssertionError, match="严格 bool"):
            _assert_dra_authorization_consistent(leg)
    leg = _bound_base()
    del leg["device_run_allowed"]
    with pytest.raises(AssertionError, match="缺键"):
        _assert_dra_authorization_consistent(leg)
    # RED legs: bound=1/0 — the == emptiness invariant lets these through
    # (1==True / 0==False); the strict-bool type guard must bite.
    for mutation in (1, 0):
        leg = dict(_binding())
        leg["bound"] = mutation
        leg["bound_blockers"] = []
        leg["device_run_allowed"] = False
        with pytest.raises(AssertionError, match="严格 bool"):
            _assert_dra_authorization_consistent(leg)
    # RED leg: bound key missing entirely must give the semantic symptom,
    # never a KeyError environment error.
    leg = dict(_binding())
    del leg["bound"]
    with pytest.raises(AssertionError, match="严格 bool"):
        _assert_dra_authorization_consistent(leg)


# ---------------------------------------------------------------------------
# G8 registration batch (2026-12-13 landing): AUTH_GATE_HUNK, both entries,
# verify_bound after the dra judgment. authorization=null with dra=true is
# the pseudo-authorization state and must refuse before any device access.
# ---------------------------------------------------------------------------

AUTH_GATE_HUNK = (
    '    if b.get("authorization") is None:\n'
    '        raise SystemExit("authorization not registered; refusing to run")\n'
)


def test_auth_gate_registered_once_per_entry():
    # condition-3 batch: boot's ordering anchor stays the lifted-state
    # gate; capture's anchor is its post-writeback state assertion.
    for path, anchor in ((BOOT, "device_run_allowed not lifted"),
                         (CAPTURE, "device_run_allowed not written back to false")):
        text = path.read_text(encoding="utf-8")
        assert text.count(AUTH_GATE_HUNK) == 1, path
        assert text.index(AUTH_GATE_HUNK) > text.index(anchor), \
            "the dra gate must precede the authorization gate"


@pytest.mark.parametrize("path", [BOOT, CAPTURE], ids=["boot", "capture"])
@pytest.mark.parametrize("leg", ["r1_null", "r2_absent"])
def test_auth_gate_refuses_pseudo_authorization(path, leg):
    mod = _load(path, "exp41_auth_" + leg)
    if path == CAPTURE:
        # condition-3 batch: capture reaches the authorization gate only
        # in the post-writeback state
        b = _post_writeback(_binding())
    else:
        b = dict(_binding())
        b["bound"] = True
        b["device_run_allowed"] = True
    if leg == "r1_null":
        b["authorization"] = None
    else:
        b.pop("authorization", None)
    with pytest.raises(SystemExit, match="authorization not registered"):
        mod.verify_bound(b)


@pytest.mark.parametrize("path", [BOOT, CAPTURE], ids=["boot", "capture"])
def test_auth_gate_accepts_registered_window(path):
    mod = _load(path, "exp41_auth_window")
    if path == CAPTURE:
        # condition-3 batch: capture's legal window is the POST-writeback
        # state with the authorization record preserved
        b = _post_writeback(_binding())
    else:
        b = dict(_binding())
        b["bound"] = True
        b["device_run_allowed"] = True
        b["authorization"] = "G8-window-ref"
    mod.verify_bound(b)  # positive control: legal G8 window passes
