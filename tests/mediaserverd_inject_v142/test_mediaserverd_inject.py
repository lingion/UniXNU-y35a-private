#!/usr/bin/env python3
"""Host contract tests for the v141 mediaserverd DYLD injection patch.

Green tests exercise the real generated text: ms_block.inc is the exact block
the kernel diff adds, callsite.inc is the exact call site, and harness_bin is
compiled from both.  Red tests are mutations of the same sources: each one
must make a contract test fail, otherwise the contract is not really checked.
"""
from __future__ import annotations

import os
import pathlib
import shutil
import subprocess
import sys
import tempfile
import unittest

HERE = pathlib.Path(__file__).resolve().parent
ROOT = HERE.parents[1]
WORK = pathlib.Path(tempfile.mkdtemp(prefix="y35a-ms-v142-"))
HARNESS_SRC = HERE / "harness.c"
HARNESS_BIN = WORK / "harness_bin"
INC = WORK / "ms_block.inc"
CALLSITE = WORK / "callsite.inc"
PATCH = ROOT / "patches/xnu/native-y35a-mediaserverd-inject-v142.patch"


def patch_hunks(path):
    hunks = []
    for line in path.read_text().splitlines(keepends=True):
        if line.startswith("@@"):
            hunks.append([])
        elif hunks and line[:1] in (" ", "+", "-"):
            hunks[-1].append(line)
    return hunks


def setUpModule():
    # Compile the actual patch bytes, including the unchanged v83 block.
    bb = patch_hunks(ROOT / "patches/xnu/native-y35a-bb-overlay-v83.patch")[0]
    original = "".join(line[1:] for line in bb if line.startswith("+"))
    body, call = patch_hunks(PATCH)
    old = "".join(line[1:] for line in body if line[:1] in (" ", "-"))
    new = "".join(line[1:] for line in body if line[:1] in (" ", "+"))
    assert original.count(old) == 1
    updated = original.replace(old, new, 1)
    marker = "/*\n * v141 (order 130)"
    assert updated[:updated.index(marker)] == original
    INC.write_text(updated)
    CALLSITE.write_text("".join(line[1:] for line in call if line.startswith("+"))
                        .replace("goto bad;", "return error;"))

MS_TARGET = "/usr/sbin/mediaserverd"
BB_TARGET = "/usr/libexec/backboardd"
OTHER_TARGET = "/usr/libexec/springboardd"
MS_ENV = "DYLD_INSERT_LIBRARIES=/private/var/y35a_ms_hdr_guard.dylib"
BB_ENV = "DYLD_INSERT_LIBRARIES=/private/var/y35a_bb_overlay.dylib"


def run_harness(binary: pathlib.Path, target: str, ms_mode: int, bb_mode: int,
                env=()) -> tuple[int, list[str]]:
    proc = subprocess.run(
        [str(binary), target, str(ms_mode), str(bb_mode), *env],
        capture_output=True, text=True,
    )
    lines = [line for line in proc.stdout.splitlines() if line.strip()]
    return proc.returncode, lines


def injector_lines(lines: list[str]) -> list[str]:
    """Drop the printf progress line the harness prints to stdout."""
    return [line for line in lines if not line.startswith("y35a_")]


def compile_variant(workdir: pathlib.Path, inc_text: str, callsite_text: str) -> pathlib.Path:
    """Build a harness variant from substituted sources, in a scratch dir."""
    (workdir / "ms_block.inc").write_text(inc_text)
    (workdir / "callsite.inc").write_text(callsite_text)
    shutil.copy(HARNESS_SRC, workdir / "harness.c")
    binary = workdir / "harness_variant"
    subprocess.run(
        ["cc", "-Wall", "-Wextra", "-O1", "-I", str(workdir),
         "-o", str(binary), str(workdir / "harness.c")],
        check=True, capture_output=True, text=True,
    )
    return binary


class ContractTest(unittest.TestCase):
    """The three contracts the task names, plus the backboardd parity ones."""

    @classmethod
    def setUpClass(cls):
        if not HARNESS_BIN.exists():
            subprocess.run(
                ["cc", "-Wall", "-Wextra", "-Werror", "-O1", "-o", str(HARNESS_BIN),
                 "-I", str(WORK),
                 str(HARNESS_SRC)],
                check=True, capture_output=True, text=True,
            )

    def test_default_off_never_injects_mediaserverd(self):
        rc, lines = run_harness(HARNESS_BIN, MS_TARGET, 0, 0)
        self.assertEqual(rc, 0)
        self.assertEqual(injector_lines(lines), [])
        self.assertNotIn(MS_ENV, lines)

    def test_ms_gate_off_with_bb_on_still_never_injects_mediaserverd(self):
        rc, lines = run_harness(HARNESS_BIN, MS_TARGET, 0, 1)
        self.assertEqual(rc, 0)
        self.assertEqual(injector_lines(lines), [])
        self.assertNotIn(MS_ENV, lines)

    def test_ms_gate_on_injects_only_mediaserverd(self):
        rc, lines = run_harness(HARNESS_BIN, MS_TARGET, 1, 0)
        self.assertEqual(rc, 0)
        self.assertEqual(injector_lines(lines), [MS_ENV])

    def test_ms_gate_on_does_not_touch_backboardd(self):
        rc, lines = run_harness(HARNESS_BIN, BB_TARGET, 1, 0)
        self.assertEqual(rc, 0)
        self.assertEqual(injector_lines(lines), [])
        self.assertNotIn(MS_ENV, lines)

    def test_ms_gate_on_does_not_touch_other_processes(self):
        for target in (OTHER_TARGET, "/usr/libexec/foo", "/usr/sbin/bar"):
            rc, lines = run_harness(HARNESS_BIN, target, 1, 1)
            self.assertEqual(rc, 0)
            self.assertEqual(injector_lines(lines), [], target)

    def test_backboardd_injection_is_unchanged(self):
        rc, lines = run_harness(HARNESS_BIN, BB_TARGET, 0, 1)
        self.assertEqual(rc, 0)
        self.assertEqual(injector_lines(lines), [BB_ENV])

    def test_backboardd_mode2_is_unchanged(self):
        rc, lines = run_harness(HARNESS_BIN, BB_TARGET, 0, 2)
        self.assertEqual(rc, 0)
        self.assertEqual(injector_lines(lines), [BB_ENV, "Y35A_BB_NIL_DISMISS=1"])

    def test_both_gates_on_inject_only_their_own_target(self):
        rc, lines = run_harness(HARNESS_BIN, MS_TARGET, 1, 1)
        self.assertEqual(rc, 0)
        self.assertEqual(injector_lines(lines), [MS_ENV])
        rc, lines = run_harness(HARNESS_BIN, BB_TARGET, 1, 1)
        self.assertEqual(rc, 0)
        self.assertEqual(injector_lines(lines), [BB_ENV])

    def test_existing_environment_is_preserved(self):
        rc, lines = run_harness(HARNESS_BIN, MS_TARGET, 1, 0, env=("A=1", "B=2"))
        self.assertEqual(rc, 0)
        self.assertEqual(injector_lines(lines), ["A=1", "B=2", MS_ENV])

    def test_invalid_ms_mode_is_ignored(self):
        for mode in (2, 3, 255, -1):
            rc, lines = run_harness(HARNESS_BIN, MS_TARGET, mode, 0)
            self.assertEqual(rc, 0, mode)
            self.assertEqual(injector_lines(lines), [], mode)


class SourceContractTest(unittest.TestCase):
    """Checks on the exact text the kernel diff adds, not on a hand copy."""

    def setUp(self):
        self.inc = INC.read_text()
        self.callsite = CALLSITE.read_text()
        self.patch = PATCH.read_text()

    def test_block_defines_the_gate_and_target(self):
        self.assertIn('PE_parse_boot_argn("y35a_ms"', self.inc)
        self.assertIn('#define Y35A_MS_TARGET "/usr/sbin/mediaserverd"', self.inc)
        self.assertIn('#define Y35A_MS_PATH "/private/var/y35a_ms_hdr_guard.dylib"', self.inc)

    def test_block_keeps_the_backboardd_code_intact(self):
        for needle in (
            'PE_parse_boot_argn("y35a_bb"',
            '#define Y35A_BB_TARGET "/usr/libexec/backboardd"',
            '#define Y35A_BB_PATH "/private/var/y35a_bb_overlay.dylib"',
            'snprintf(buf, sizeof(buf), Y35A_BB_INSERT "%s", Y35A_BB_PATH);',
        ):
            self.assertIn(needle, self.inc, needle)

    @staticmethod
    def _code_lines(text: str) -> list[str]:
        """Drop comment lines so prose mentioning a literal is not counted."""
        out = []
        for line in text.splitlines():
            stripped = line.strip()
            if stripped.startswith("/*") or stripped.startswith("*") or stripped.startswith("//"):
                continue
            out.append(line)
        return out

    def test_no_second_dyld_format_literal_is_added(self):
        code = "\n".join(self._code_lines(self.inc))
        self.assertEqual(code.count("DYLD_INSERT_LIBRARIES=%s"), 0)
        self.assertIn('"%s%s", Y35A_BB_INSERT, Y35A_MS_PATH', code)

    def test_call_site_runs_ms_after_bb(self):
        harness = (HERE / "harness.c").read_text()
        bb = harness.index("y35a_bb_inject_env(imgp, y35a_bb_mode_get()")
        ms = harness.index("#include \"callsite.inc\"")
        self.assertLess(bb, ms)
        self.assertIn("y35a_ms_inject_env", self.callsite)

    def test_patch_adds_no_second_format_literal(self):
        added = [line[1:] for line in self.patch.splitlines() if line.startswith("+")]
        for line in added:
            self.assertNotIn('Y35A_BB_INSERT "%s"', line)
        self.assertTrue(any('"%s%s", Y35A_BB_INSERT, Y35A_MS_PATH' in line for line in added))


class MutationTest(unittest.TestCase):
    """Each mutation must turn a green contract red."""

    def setUp(self):
        self.work = pathlib.Path(tempfile.mkdtemp(prefix="mutation-", dir=WORK))

    def _variant(self, inc_mutator=None, callsite_mutator=None):
        inc = INC.read_text()
        callsite = CALLSITE.read_text()
        if inc_mutator:
            inc = inc_mutator(inc)
        if callsite_mutator:
            callsite = callsite_mutator(callsite)
        return compile_variant(self.work, inc, callsite)

    def test_mutation_removing_the_ms_call_is_red(self):
        binary = self._variant(
            callsite_mutator=lambda text: text.replace(
                "error = y35a_ms_inject_env(imgp, y35a_ms_mode_get(), new_ptr_size);",
                "(void)y35a_ms_inject_env; error = 0;"),
        )
        rc, lines = run_harness(binary, MS_TARGET, 1, 0)
        self.assertEqual(rc, 0)
        self.assertNotIn(MS_ENV, lines)

    def test_mutation_changing_the_ms_target_is_red(self):
        binary = self._variant(
            inc_mutator=lambda text: text.replace(
                '#define Y35A_MS_TARGET "/usr/sbin/mediaserverd"',
                '#define Y35A_MS_TARGET "/usr/sbin/mediaserverd-typo"'),
        )
        rc, lines = run_harness(binary, MS_TARGET, 1, 0)
        self.assertEqual(rc, 0)
        self.assertNotIn(MS_ENV, lines)

    def test_mutation_dropping_the_gate_is_red(self):
        binary = self._variant(
            inc_mutator=lambda text: text.replace("if (mode != 1)", "if (mode < 0)"),
        )
        rc, lines = run_harness(binary, MS_TARGET, 0, 0)
        self.assertEqual(rc, 0)
        self.assertIn(MS_ENV, lines)

    def test_mutation_pointing_the_target_at_backboardd_is_red(self):
        binary = self._variant(
            inc_mutator=lambda text: text.replace(
                '#define Y35A_MS_TARGET "/usr/sbin/mediaserverd"',
                '#define Y35A_MS_TARGET "/usr/libexec/backboardd"'),
        )
        rc, lines = run_harness(binary, BB_TARGET, 1, 0)
        self.assertEqual(rc, 0)
        self.assertIn(MS_ENV, lines)

    def test_mutation_making_the_gate_always_on_is_red(self):
        binary = self._variant(
            inc_mutator=lambda text: text.replace("if (mode != 1)", "if (mode < -100)"),
        )
        rc, lines = run_harness(binary, MS_TARGET, 0, 0)
        self.assertEqual(rc, 0)
        self.assertIn(MS_ENV, lines)


if __name__ == "__main__":
    unittest.main(verbosity=2)
