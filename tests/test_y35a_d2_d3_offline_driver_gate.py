"""Offline CI gate for the D2/D3 driver evidence matrix.

Contract: docs/design/d2-d3-offline-driver-matrix-20261202.md

This is a CI-only, offline gate. It never runs a build, apply-check or device
command and never invents runtime evidence. It asserts the matrix stays
fail-closed:

- the matrix document keeps `device_run_allowed=false` and D1/D2/D3 NOT_MET;
- no tracked manifest or CI contract claims `device_run_allowed=true`;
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
import re
import subprocess
import unittest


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


class D2D3NoFalseRunClaimTest(unittest.TestCase):
    def test_no_tracked_manifest_claims_device_run_allowed_true(self):
        offenders: list[str] = []
        for relative in tracked_json_files():
            text = (ROOT / relative).read_text(encoding="utf-8")
            if DEVICE_RUN_ALLOWED_TRUE.search(text):
                offenders.append(relative)
        self.assertEqual(offenders, [])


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
