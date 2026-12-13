"""Offline CI gate for the D2/D3 driver evidence matrix.

Contract: docs/design/d2-d3-offline-driver-matrix-20261202.md

This is a CI-only, offline gate. It never runs a build, apply-check or device
command and never invents runtime evidence. It asserts the matrix stays
fail-closed:

- the matrix document keeps `device_run_allowed=false` and D1/D2/D3 NOT_MET;
- no tracked manifest or CI contract claims `device_run_allowed=true`,
  except a mechanically verified registered device window (matrix rule 7
  G-RUN-ALLOWED): the exp40/exp41 bindings only, with bound=true, empty blockers,
  non-null authorization, a run_plan_status sha equal to the landed
  run-plan's fresh sha, and that run-plan carrying the G8 registration and
  the G0 checklist. Any other true claim, or a missing proof, stays red;
- no `y35a` device/component registration or `native-y35a-*` /
  `native-touch-personality` patch-series entry exists that could be read as a
  runtime D2/D3 claim while the gate is closed.

Every assertion is fail-closed: when an input cannot be read or enumerated the
test errors out instead of passing vacuously.

When a claim is legitimately promoted (a `y35a` entry, a verified driver
component, a series entry), the matching assertion here must be updated in the
same change that carries the promotion, so the gate never silently passes.
"""

from __future__ import annotations

from pathlib import Path
import json
import re
import subprocess
import tempfile
import unittest
from unittest import mock


ROOT = Path(__file__).resolve().parents[1]
MATRIX_RELATIVE = "docs/design/d2-d3-offline-driver-matrix-20261202.md"
MATRIX = ROOT / MATRIX_RELATIVE
DEVICES = ROOT / "devices.toml"
COMPONENTS = ROOT / "components.toml"
SERIES = ROOT / "profiles/arch/arm64/patches/xnu/series"

# `y35a` as a whole token (case-insensitive). The boundary is `[\w.-]` so that
# `y35a`, `y35a-v2`, `Y35A` and `vivo-y35a` all match, while an unrelated
# identifier such as `y35abc` does not.
Y35A_TOKEN = re.compile(r"(?i)(?<![\w.-])y35a(?![\w.-])")

# `device_run_allowed` bound to a true value. Covers JSON (`"k": true`),
# Python (`'k': True`), YAML/TOML (`k = true`) and bare-key forms
# (`device_run_allowed: true`). A quoted "true" is matched too, because a
# manifest that writes the string would still read as a claim downstream.
DEVICE_RUN_ALLOWED_TRUE = re.compile(
    r"device_run_allowed['\"]?\s*[:=]\s*(?:true\b|\"true\"|'true')",
    re.IGNORECASE,
)


def read(relative: str) -> str:
    return (ROOT / relative).read_text(encoding="utf-8")


def tracked_json_files() -> list[str]:
    """Return every git-tracked ``*.json`` path, relative to ROOT.

    The tracked set is the only authoritative input: an untracked or ignored
    file (build output, ``node_modules``) must neither turn the gate red nor
    be silently relied upon. Enumeration failure is an error, not a pass.
    """
    completed = subprocess.run(
        ["git", "ls-files", "-z", "--", "*.json"],
        cwd=ROOT,
        capture_output=True,
        check=False,
    )
    if completed.returncode != 0:
        raise AssertionError(
            "git ls-files failed; cannot enumerate tracked JSON files: "
            f"{completed.stderr.decode('utf-8', 'replace').strip()}"
        )
    paths = [p.decode("utf-8") for p in completed.stdout.split(b"\0") if p]
    if not paths:
        raise AssertionError(
            "git ls-files returned no tracked *.json files; refusing to pass vacuously"
        )
    missing = [p for p in paths if not (ROOT / p).is_file()]
    if missing:
        raise AssertionError(f"tracked JSON files missing from checkout: {missing}")
    return paths


def toml_device_blocks(text: str) -> list[tuple[int, str]]:
    """Split devices.toml into ``(1-based header line, block body)`` pairs.

    A block starts at a ``[[device]]`` header and runs until the next table
    header of any kind (``[[device]]``, ``[[device.x]]`` or ``[x]``).
    """
    blocks: list[tuple[int, str]] = []
    header_re = re.compile(r"^\s*\[\[\s*device\s*\]\]")
    any_table_re = re.compile(r"^\s*\[")
    current_start: int | None = None
    current: list[str] = []
    for number, line in enumerate(text.splitlines(), start=1):
        if any_table_re.match(line):
            if current_start is not None:
                blocks.append((current_start, "\n".join(current)))
            current = []
            current_start = number if header_re.match(line) else None
            continue
        if current_start is not None:
            current.append(line)
    if current_start is not None:
        blocks.append((current_start, "\n".join(current)))
    return blocks


def strip_toml_comment(line: str) -> str:
    """Strip an unquoted TOML comment while preserving # inside strings."""
    quote: str | None = None
    escaped = False
    for index, character in enumerate(line):
        if quote == '"':
            if escaped:
                escaped = False
            elif character == "\\":
                escaped = True
            elif character == '"':
                quote = None
        elif quote == "'":
            if character == "'":
                quote = None
        elif character in ('"', "'"):
            quote = character
        elif character == "#":
            return line[:index]
    return line


def toml_assignments(text: str) -> list[tuple[int, str, str]]:
    """Return ``(line, key, raw value)`` for every ``key = value`` line.

    Only the text before a ``#`` is considered, so a commented-out
    ``name = "y35a"`` is not an assignment. The value is the remainder of
    the line and is not parsed further.
    """
    results: list[tuple[int, str, str]] = []
    key_re = re.compile(r"^\s*(?:\"([^\"\n]+)\"|'([^'\n]+)'|([A-Za-z0-9_.-]+))\s*=")
    for number, line in enumerate(text.splitlines(), start=1):
        if line.strip().startswith("#"):
            continue
        code = strip_toml_comment(line)
        match = key_re.match(code)
        if not match:
            continue
        key = next(g for g in match.groups() if g is not None)
        results.append((number, key, code[match.end():]))
    return results


def toml_array_values(text: str, key: str) -> list[tuple[int, str]]:
    """Return ``(line, raw value)`` for every ``key = [...]`` assignment.

    Multi-line arrays (``verified_devices = [\\n "a",\\n "b"\\n]``) are
    joined into one value that starts at the assignment line. A value that
    opens a bracket but never closes it is returned as-is so the caller
    still scans the text that exists.
    """
    results: list[tuple[int, str]] = []
    key_re = re.compile(rf"(?m)^\s*(?:\"{key}\"|'{key}'|{key})\s*=\s*")
    for match in key_re.finditer(text):
        rest = text[match.end():]
        value_lines: list[str] = []
        depth = 0
        opened = False
        for line in rest.splitlines():
            code = strip_toml_comment(line)
            value_lines.append(code)
            for char in code:
                if char in "[{":
                    depth += 1
                    opened = True
                elif char in "]}":
                    depth -= 1
            if not opened or depth <= 0:
                break
        line_number = text.count("\n", 0, match.start()) + 1
        results.append((line_number, "\n".join(value_lines)))
    return results


def matrix_table_rows(text: str) -> list[tuple[int, str]]:
    """Return every markdown table row as ``(line, row text)``.

    A row is any line whose first non-space character is ``|``. Wrapped
    cell text on a following non-blank line is appended to the row it
    belongs to, so a verdict that spills off the leading-``|`` line is still
    judged. A blank line, heading or new ``|`` line ends the row.
    """
    rows: list[tuple[int, str]] = []
    open_row: int | None = None
    for number, line in enumerate(text.splitlines(), start=1):
        stripped = line.strip()
        if line.lstrip().startswith("|"):
            rows.append((number, line))
            open_row = len(rows) - 1
            continue
        if open_row is None:
            continue
        if not stripped or stripped.startswith("#"):
            open_row = None
            continue
        line_number, body = rows[open_row]
        rows[open_row] = (line_number, body + "\n" + line)
    return rows


class D2D3MatrixFailClosedTest(unittest.TestCase):
    def test_matrix_document_is_committed_at_expected_path(self):
        self.assertTrue(MATRIX.is_file(), f"missing {MATRIX_RELATIVE}")

    def test_matrix_declares_device_run_allowed_false(self):
        text = read(MATRIX_RELATIVE)
        self.assertIn("`device_run_allowed=false`", text)

    def test_matrix_declares_d1_d2_d3_not_met(self):
        text = read(MATRIX_RELATIVE)
        self.assertIn("D1、D2、D3 全部 `NOT_MET`", text)

    def test_matrix_disclaims_runtime_evidence(self):
        text = read(MATRIX_RELATIVE)
        self.assertIn("不构成任何 runtime 证据", text)
        self.assertIn("不把任何静态结论升级为功能性", text)

    def test_matrix_does_not_claim_runtime_confirmed_for_any_row(self):
        """No judged row may read as a functional Y35A runtime CONFIRMED.

        Scope is every table row, including a wrapped cell that continues on
        the following non-blank line. The single exemption is the line that
        *defines* the verdict vocabulary: it must quote ``RUNTIME_CONFIRMED``
        as a defined term and state that no such verdict exists today. It is
        exempt only while it keeps that statement.
        """
        text = read(MATRIX_RELATIVE)
        definition_re = re.compile(r"`RUNTIME_CONFIRMED`\s*=.*目前一律无")
        offenders: list[str] = []
        for number, row in matrix_table_rows(text):
            if "RUNTIME_CONFIRMED" not in row:
                continue
            if definition_re.search(row):
                continue
            offenders.append(f"{MATRIX_RELATIVE}:{number}: {row.strip()[:120]}")
        self.assertTrue(matrix_table_rows(text), "matrix document has no table rows to scan")
        self.assertEqual(
            offenders,
            [],
            "table row reads as a Y35A runtime CONFIRMED while the gate is closed",
        )


# Registered device window (matrix rule 7 G-RUN-ALLOWED): a tracked manifest
# may claim device_run_allowed=true only when it IS one of the two registered
# experiment bindings and the full proof chain verifies against landed bytes
# bytes. The exemption is fail-closed: unreadable inputs, a drifted plan sha,
# a missing G8 registration or G0 checklist, or any non-bool gate key all
# keep the claim an offender. The window closes when the binding writes
# device_run_allowed=false back after the exactly-once boot; the gate then
# returns to the blanket prohibition without any edit here.
REGISTERED_BINDINGS = {
    # exp40: landed G8 window (POSTBOOT writeback closed it, dra=false);
    # checklist tokens use the exp40 bracketed notation.
    "evidence/device-runs/Y35A-EXP-20261212-40/exp40-binding.json":
        ("[G0-a]", "[G0-b]", "[G0-c]", "[G0-d]", "[G0-e]"),
    # exp41: G8 registration batch d6d6959 (two-write, entries untouched);
    # checklist tokens use the exp41 "- G0-x" notation incl. G0-f.
    "evidence/device-runs/Y35A-EXP-20261213-41/exp41-binding.json":
        ("- G0-a", "- G0-b", "- G0-c", "- G0-d", "- G0-e", "- G0-f"),
}
# The plan path is read from the binding's run_plan_status at scan time; the
# landed objects today are evidence/run-plans/Y35A-EXP-20261212-40-run-plan.md
# and evidence/run-plans/Y35A-EXP-20261213-41-run-plan.md (literals kept here
# for the declaration-driven workflow coverage contract).
EXP41_BINDING_RELATIVE = "evidence/device-runs/Y35A-EXP-20261213-41/exp41-binding.json"
RUN_PLAN_STATUS_SHA = re.compile(
    r"^LANDED-BOUND (evidence/run-plans/[A-Za-z0-9.-]+\.md)\(sha256=([0-9a-f]{64});")


def registered_window_proven(relative: str, text: str) -> bool:
    """True only for a registered binding with every G-RUN-ALLOWED proof."""
    if relative not in REGISTERED_BINDINGS:
        return False
    try:
        binding = json.loads(text)
    except ValueError:
        return False
    if not isinstance(binding, dict):
        return False
    if binding.get("bound") is not True:
        return False
    if binding.get("bound_blockers") != []:
        return False
    authorization = binding.get("authorization")
    if not isinstance(authorization, str) or not authorization.strip():
        return False
    status = binding.get("run_plan_status")
    if not isinstance(status, str):
        return False
    match = RUN_PLAN_STATUS_SHA.match(status)
    if match is None:
        return False
    plan_relative, plan_sha = match.groups()
    if binding.get("run_plan") != plan_relative:
        return False
    try:
        plan_bytes = (ROOT / plan_relative).read_bytes()
    except OSError:
        return False
    import hashlib
    if hashlib.sha256(plan_bytes).hexdigest() != plan_sha:
        return False
    plan_text = plan_bytes.decode("utf-8")
    # EXP41-GATE-001 (58622 signoff 2d92f10f): prove the ACTIVE state, not
    # full-text token presence. The active segment is the first 「状态:」
    # line cut at the first 「历史原文:」 marker; historical prose after
    # that marker never proves anything.
    active = None
    for line in plan_text.split("\n"):
        if line.startswith("状态:"):
            active = line.split("历史原文:", 1)[0]
            break
    if active is None:
        return False
    if "BOUND/G8-REGISTERED" not in active:
        return False
    if any(word in active for word in ("REVOKED", "PENDING", "DRAFT")):
        return False
    # The G0 checklist tokens stay a structural requirement on the plan
    # (pre-registered checklist section, not a PASS record).
    for token in REGISTERED_BINDINGS[relative]:
        if token not in plan_text:
            return False
    consumed = binding.get("boot_consumed")
    notes = binding.get("notes")
    postboot_note = notes.get("postboot_writeback") if isinstance(notes, dict) else None
    if binding.get("device_run_allowed") is True:
        # dra=true is exempt ONLY in the registered-two-write/pre-boot
        # window: no POSTBOOT in the active segment, boot unconsumed,
        # no postboot writeback note. G0 activity itself is proven at
        # the device entry (fresh checklist + atomic lock), not here.
        if "POSTBOOT" in active:
            return False
        if consumed:
            return False
        if isinstance(postboot_note, str) and postboot_note.strip():
            return False
        return True
    # Window closed (dra=false writeback landed). CI offline cannot
    # physically inspect .device.lock; the contract declaration is the
    # landed lock ledger: it must exist, and when boot_consumed carries
    # lock_started the generation must equal the ledger's started value.
    lock_path = ROOT / Path(relative).parent / "device-lock.txt"
    try:
        lock_text = lock_path.read_text(encoding="utf-8")
    except OSError:
        return False
    if isinstance(consumed, dict):
        started = re.search(r"^started=(\S+)$", lock_text, re.M)
        if started is None or consumed.get("lock_started") != started.group(1):
            return False
    else:
        # exp40 historical key shape: no boot_consumed key; the postboot
        # writeback note plus the landed lock ledger is the declaration.
        if not isinstance(postboot_note, str) or not postboot_note.strip():
            return False
    return True


class D2D3NoFalseRunClaimTest(unittest.TestCase):
    def test_no_tracked_manifest_claims_device_run_allowed_true(self):
        offenders: list[str] = []
        for relative in tracked_json_files():
            text = (ROOT / relative).read_text(encoding="utf-8")
            if DEVICE_RUN_ALLOWED_TRUE.search(text):
                if registered_window_proven(relative, text):
                    continue
                offenders.append(relative)
        self.assertEqual(offenders, [])


class D2D3RegisteredWindowTest(unittest.TestCase):
    """Positive and negative controls for the G-RUN-ALLOWED exemption.

    The exemption must accept exactly the landed registered window and
    refuse every weakened proof: wrong file, unbound, blockers present,
    null/blank authorization, drifted plan sha, missing G8 registration,
    missing G0 checklist, malformed status. Each refusal keeps the true
    claim an offender (fail-closed), never a vacuous pass.
    """

    def _landed(self):
        text = (ROOT / EXP41_BINDING_RELATIVE).read_text(encoding="utf-8")
        return json.loads(text)

    def _text(self, binding):
        return json.dumps(binding, ensure_ascii=False)

    def test_landed_window_is_proven(self):
        binding = self._landed()
        if binding.get("device_run_allowed") is True:
            self.assertTrue(registered_window_proven(
                EXP41_BINDING_RELATIVE, self._text(binding)))
        else:
            # window closed (dra=false writeback landed): the blanket
            # prohibition applies again; the helper's verdict is then
            # irrelevant to the scan, only the proof chain is asserted.
            self.assertTrue(registered_window_proven(
                EXP41_BINDING_RELATIVE, self._text(binding)))

    def test_other_path_never_exempt(self):
        binding = self._landed()
        self.assertFalse(registered_window_proven(
            "evidence/device-runs/Y35A-EXP-20261210-30B/exp30b-binding.json",
            self._text(binding)))
        # cross-experiment leg: the exp41 proof bytes presented under the
        # exp40 path must fail (exp40 plan uses bracketed G0 tokens).
        self.assertFalse(registered_window_proven(
            "evidence/device-runs/Y35A-EXP-20261212-40/exp40-binding.json",
            self._text(binding)))

    def test_exp40_landed_window_still_proven(self):
        # historical exp40 window (dra=false after POSTBOOT writeback):
        # its own proof chain must still verify under its own tokens.
        rel = "evidence/device-runs/Y35A-EXP-20261212-40/exp40-binding.json"
        text = (ROOT / rel).read_text(encoding="utf-8")
        self.assertTrue(registered_window_proven(rel, text))

    def test_unbound_refused(self):
        binding = self._landed()
        binding["bound"] = False
        self.assertFalse(registered_window_proven(
            EXP41_BINDING_RELATIVE, self._text(binding)))

    def test_blockers_refused(self):
        binding = self._landed()
        binding["bound_blockers"] = ["forged blocker"]
        self.assertFalse(registered_window_proven(
            EXP41_BINDING_RELATIVE, self._text(binding)))

    def test_null_or_blank_authorization_refused(self):
        for forged in (None, "", "   ", 7, True):
            binding = self._landed()
            binding["authorization"] = forged
            self.assertFalse(registered_window_proven(
                EXP41_BINDING_RELATIVE, self._text(binding)), repr(forged))

    def test_drifted_plan_sha_refused(self):
        binding = self._landed()
        binding["run_plan_status"] = binding["run_plan_status"].replace(
            "sha256=", "sha256=0", 1)
        self.assertFalse(registered_window_proven(
            EXP41_BINDING_RELATIVE, self._text(binding)))

    def test_missing_plan_file_refused(self):
        binding = self._landed()
        binding["run_plan"] = "evidence/run-plans/NO-SUCH-PLAN.md"
        binding["run_plan_status"] = (
            "LANDED-BOUND evidence/run-plans/NO-SUCH-PLAN.md(sha256="
            + "0" * 64 + ";rest)")
        self.assertFalse(registered_window_proven(
            EXP41_BINDING_RELATIVE, self._text(binding)))

    def test_malformed_status_refused(self):
        for forged in (None, "", "LANDED-DRAFT x(sha256=" + "0" * 64 + ";)",
                       "LANDED-BOUND /abs/path.md(sha256=" + "0" * 64 + ";)"):
            binding = self._landed()
            binding["run_plan_status"] = forged
            self.assertFalse(registered_window_proven(
                EXP41_BINDING_RELATIVE, self._text(binding)), repr(forged))

    def test_non_dict_or_broken_json_refused(self):
        self.assertFalse(registered_window_proven(
            EXP41_BINDING_RELATIVE, "[1,2,3]"))
        self.assertFalse(registered_window_proven(
            EXP41_BINDING_RELATIVE, "{broken"))

    def test_scan_exempts_only_the_registered_binding(self):
        # whole-scan control: with the landed tree, the offender list is
        # empty; injecting a true claim into ANY other tracked json shape
        # must still be caught by the regex+exemption composition.
        offenders = []
        for relative in tracked_json_files():
            text = (ROOT / relative).read_text(encoding="utf-8")
            if DEVICE_RUN_ALLOWED_TRUE.search(text):
                if registered_window_proven(relative, text):
                    continue
                offenders.append(relative)
        self.assertEqual(offenders, [])
        forged = '{"device_run_allowed": true}'
        self.assertTrue(DEVICE_RUN_ALLOWED_TRUE.search(forged))
        self.assertFalse(registered_window_proven("ci/forged.json", forged))


class D2D3RegisteredWindowActiveStateTest(unittest.TestCase):
    """EXP41-GATE-001 (58622 signoff 2d92f10f, P1): the exemption must
    prove the ACTIVE registration state, not full-text token presence.

    The landed run-plans keep historical status prose after the first
    「历史原文:」 marker; a token-only scan accepts a REVOKED/PENDING or
    pre-upgrade active line as long as the historical tail still carries
    G8-REGISTERED and the G0 checklist tokens. These controls forge the
    run-plan in a temporary tree (landed bytes untouched) and require:

    - active status segment (first 「状态:」 line, cut at the first
      「历史原文:」) carries BOUND/G8-REGISTERED and no REVOKED/PENDING/DRAFT;
    - dra=true is exempt only in the registered-two-write/pre-boot window
      (active segment without POSTBOOT, boot_consumed unconsumed, no
      postboot writeback note);
    - a consumed boot proves the lock contract by declaration: CI offline
      cannot physically inspect .device.lock, so boot_consumed.lock_started
      must equal the landed device-lock.txt started value (generation
      equality); a missing lock ledger or a mismatched generation refuses.
    """

    REL = EXP41_BINDING_RELATIVE
    PLAN_REL = "evidence/run-plans/Y35A-EXP-20261213-41-run-plan.md"

    def _binding(self):
        return json.loads((ROOT / self.REL).read_text(encoding="utf-8"))

    def _plan(self, active, historical=""):
        checklist = "G0 检查单:\n" + "\n".join(
            "- G0-%s item" % c for c in "abcdef")
        return "# control plan\n\n%s\n\n%s\n\n%s\n" % (
            active, historical, checklist)

    def _prove(self, tmp, plan_text, binding, copy_lock=True,
               lock_started=None):
        plan = Path(tmp) / self.PLAN_REL
        plan.parent.mkdir(parents=True, exist_ok=True)
        plan.write_text(plan_text, encoding="utf-8")
        if copy_lock:
            lock_dir = Path(tmp) / Path(self.REL).parent
            lock_dir.mkdir(parents=True, exist_ok=True)
            src = (ROOT / Path(self.REL).parent / "device-lock.txt")
            text = src.read_text(encoding="utf-8")
            if lock_started is not None:
                text = re.sub(r"^started=.*$", "started=" + lock_started,
                              text, count=1, flags=re.M)
            (lock_dir / "device-lock.txt").write_text(text, encoding="utf-8")
        import hashlib
        sha = hashlib.sha256(plan.read_bytes()).hexdigest()
        binding["run_plan"] = self.PLAN_REL
        binding["run_plan_status"] = (
            "LANDED-BOUND %s(sha256=%s;forged-control)" % (self.PLAN_REL, sha))
        with mock.patch(__name__ + ".ROOT", Path(tmp)):
            return registered_window_proven(
                self.REL, json.dumps(binding, ensure_ascii=False))

    def test_revoked_active_status_refused(self):
        with tempfile.TemporaryDirectory() as tmp:
            plan = self._plan(
                "状态:BOUND/G8-REGISTERED+REVOKED(授权已撤销)",
                "历史原文:状态:BOUND/G8-REGISTERED(G8 注册批)")
            self.assertFalse(self._prove(tmp, plan, self._binding()))

    def test_pending_active_status_refused(self):
        with tempfile.TemporaryDirectory() as tmp:
            plan = self._plan(
                "状态:BOUND/G8-REGISTERED+PENDING(占位区未填)",
                "历史原文:状态:BOUND/G8-REGISTERED(G8 注册批)")
            self.assertFalse(self._prove(tmp, plan, self._binding()))

    def test_historical_token_only_refused(self):
        # the exact landed defect shape: active line is a pre-upgrade
        # state, every token lives only in the historical tail.
        with tempfile.TemporaryDirectory() as tmp:
            plan = self._plan(
                "状态:BOUND(升级前旧态)",
                "历史原文:状态:BOUND/G8-REGISTERED(G8 注册批)"
                "历史原文:状态:DRAFT/UNBOUND(离线备产)")
            self.assertFalse(self._prove(tmp, plan, self._binding()))

    def test_lock_ledger_missing_refused(self):
        with tempfile.TemporaryDirectory() as tmp:
            plan = (ROOT / self.PLAN_REL).read_text(encoding="utf-8")
            self.assertFalse(self._prove(tmp, plan, self._binding(),
                                         copy_lock=False))

    def test_lock_generation_mismatch_refused(self):
        with tempfile.TemporaryDirectory() as tmp:
            plan = (ROOT / self.PLAN_REL).read_text(encoding="utf-8")
            self.assertFalse(self._prove(
                tmp, plan, self._binding(),
                lock_started="1999-01-01T00:00:00Z"))

    def test_window_open_two_write_preboot_proven(self):
        # positive control: registered two-write window, boot not yet
        # consumed — dra=true is legitimate here.
        binding = self._binding()
        binding["device_run_allowed"] = True
        binding["boot_consumed"] = None
        binding["notes"].pop("postboot_writeback", None)
        with tempfile.TemporaryDirectory() as tmp:
            plan = self._plan(
                "状态:BOUND/G8-REGISTERED(注册两写后 boot 前,G0 fresh 待执行)")
            self.assertTrue(self._prove(tmp, plan, binding))

    def test_dra_true_after_postboot_refused(self):
        binding = self._binding()
        binding["device_run_allowed"] = True
        with tempfile.TemporaryDirectory() as tmp:
            plan = (ROOT / self.PLAN_REL).read_text(encoding="utf-8")
            self.assertFalse(self._prove(tmp, plan, binding))

    def test_dra_true_with_consumed_boot_refused(self):
        binding = self._binding()
        binding["device_run_allowed"] = True
        with tempfile.TemporaryDirectory() as tmp:
            plan = self._plan(
                "状态:BOUND/G8-REGISTERED(注册两写后 boot 前)")
            self.assertFalse(self._prove(tmp, plan, binding))


class D2D3RegistrationGateTest(unittest.TestCase):
    def test_devices_toml_has_no_y35a_entry(self):
        """No ``[[device]]`` block may identify itself as y35a.

        Scans every key assignment inside each device block (``name``,
        ``board`` and any other key), so a ``name = "y35a"`` on the field
        line after the header is caught, not only the header line itself.
        """
        text = DEVICES.read_text(encoding="utf-8")
        blocks = toml_device_blocks(text)
        self.assertTrue(blocks, "devices.toml contains no [[device]] blocks to scan")
        offenders: list[str] = []
        for header_line, body in blocks:
            for offset, key, value in toml_assignments(body):
                if Y35A_TOKEN.search(value):
                    offenders.append(
                        f"devices.toml:{header_line + offset}: {key} ={value.strip()[:100]}"
                    )
        self.assertEqual(offenders, [])

    def test_components_toml_has_no_y35a_registration(self):
        """No component may list y35a in ``verified_devices``.

        The value is parsed as a whole, so a multi-line array containing
        ``"y35a"`` is caught. Other keys (``hardware``, ``board_dependencies``)
        may legitimately mention Y35A hardware and are not registration.
        """
        text = COMPONENTS.read_text(encoding="utf-8")
        assignments = toml_array_values(text, "verified_devices")
        self.assertTrue(
            assignments, "components.toml contains no verified_devices assignments to scan"
        )
        offenders: list[str] = []
        for number, raw in assignments:
            if Y35A_TOKEN.search(raw):
                offenders.append(f"components.toml:{number}: {raw.strip()[:120]}")
        self.assertEqual(offenders, [])

    def test_patch_series_has_no_native_y35a_or_touch_personality_entry(self):
        """No active series entry may be a ``native-y35a-*`` or touch-personality patch.

        Full-line comments are skipped. An inline trailing comment
        (``patch # native-y35a-x``) is stripped before the entry is judged, so
        the comment cannot trip the gate and the entry itself is still
        checked. Only whitespace-then-``#`` starts a comment; a ``#`` glued
        to a path character is part of the path and stays in the entry.
        """
        text = SERIES.read_text(encoding="utf-8")
        offenders: list[str] = []
        entries_seen = 0
        for number, line in enumerate(text.splitlines(), start=1):
            stripped = line.strip()
            if not stripped or stripped.startswith("#"):
                continue
            entry = re.split(r"\s+#", stripped, maxsplit=1)[0].strip()
            if not entry:
                continue
            entries_seen += 1
            lowered = entry.lower()
            if "native-y35a-" in lowered or "native-touch-personality" in lowered:
                offenders.append(f"series:{number}: {entry}")
        self.assertTrue(entries_seen, "series contains no active entries to scan")
        self.assertEqual(offenders, [])


if __name__ == "__main__":
    unittest.main()
