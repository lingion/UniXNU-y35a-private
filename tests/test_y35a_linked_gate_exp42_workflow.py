"""Contract lock for the exp-42 LINKED-GATE formal Actions workflow.

Derived from the exp41 workflow lock (tests/test_y35a_linked_gate_exp41_workflow.py,
10 tests). exp42 deltas locked HERE:
  - candidate/base artifacts are the m42 native build / exp41 native runs
    (49185493956 / 49086810539) with their API digests and macho shas
    (API read-back 2026-12-14, both unexpired);
  - the pin manifest is the exp42-owned PINS-exp42.json; placement follows
    ruling A: the gate's own work/ directory, three negative xz blobs
    shared from evidence/gates/disasm-pins/, exp31 archive anchor and
    exp42 candidate-stripped live in the gate directory;
  - EXP42_WORKTREE anchors the gate; the baseline macho third argument
    is mandatory (ruling B);
  - the stripped comparison targets the exp42 stripped pin;
  - package crossref backfilled after the PACKAGE G3 receipt (2026-12-14
    15:31 CST): run 49229907388 / ramboot artifact 16724174363 / digest
    sha256:910e77cd...; plan-only run 49190472498 (zero artifacts) must
    NOT be cited as a receipt.
"""
from __future__ import annotations

import json
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
WORKFLOW = ROOT / ".github/workflows/y35a-linked-gate-exp42.yml"

# measured artifact identities (API read-back 2026-12-14, both unexpired)
CAND_RUN = "49185493956"
CAND_ARTIFACT = "unixnu-kernel-49185493956"
CAND_DIGEST = ("sha256:0dbe6efd70548421c534531867f0f2040f5a0025e42d54f4f5"
               "9294f6b3e7b689")
BASE_RUN = "49086810539"
BASE_ARTIFACT = "unixnu-kernel-49086810539"
BASE_DIGEST = ("sha256:fce5aeeaab89e71dc5e7bf24e9eb87e46721b3e9c86a7911b90"
               "252583374b03d")
CAND_MACHO_SHA = ("7566d8da7f2f9c0321cc9f48bc2ab801a9871d2f709b3e45c8a67b"
                  "0edd427cf7")
BASE_MACHO_SHA = ("468a4f48f01ea4e22e2c87dbf33fea20661640fd6b167b6c7c3d"
                  "2b151b954d36")

GATE_REL = "evidence/gates/2026-12-14T0202Z-exp42/gen_linked_gate_exp42.py"
PINS_MANIFEST = ROOT / "evidence/gates/2026-12-14T0202Z-exp42/PINS-exp42.json"
STRIPPED_PIN = "exp42-candidate-stripped.disasm.xz"


class LinkedGateExp42WorkflowTest(unittest.TestCase):
    def setUp(self):
        self.text = WORKFLOW.read_text(encoding="utf-8")

    def test_dispatchable_on_pinned_runner_and_xcode(self):
        self.assertIn("workflow_dispatch:", self.text)
        self.assertIn("runs-on: macos-15-intel", self.text)
        self.assertIn(
            "/Applications/Xcode_16.4.app/Contents/Developer", self.text)

    def test_both_machos_bound_by_run_name_and_digest(self):
        for run, name, digest in ((CAND_RUN, CAND_ARTIFACT, CAND_DIGEST),
                                  (BASE_RUN, BASE_ARTIFACT, BASE_DIGEST)):
            with self.subTest(artifact=name):
                self.assertIn(run, self.text)
                self.assertIn(name, self.text)
                self.assertIn(digest, self.text)
        for sha in (CAND_MACHO_SHA, BASE_MACHO_SHA):
            self.assertIn(sha, self.text)
        # digest comparison must happen BEFORE the gate runs: anchor on
        # the gate INVOCATION, not the first textual mention (push-path
        # filters legitimately name the gate file earlier)
        gate_pos = self.text.find('python3 -I "$GATE"')
        digest_pos = self.text.find(CAND_DIGEST)
        self.assertGreater(gate_pos, 0)
        self.assertGreater(digest_pos, 0)
        self.assertLess(digest_pos, gate_pos)

    def test_five_pins_decompressed_and_placed(self):
        # the exp42 manifest is the truth source for WHICH pins exist;
        # the workflow placement step asserts set equality against it
        manifest = json.loads(PINS_MANIFEST.read_text(encoding="utf-8"))
        self.assertEqual(len(manifest), 5)
        for pin in manifest:
            with self.subTest(pin=pin):
                self.assertIn(pin, self.text)
        self.assertIn("PINS-exp42.json", self.text)
        # ruling A placement: the gate's own work/ directory, negatives
        # sourced from the shared 30b pins dir
        self.assertIn('gate_dir / "work"', self.text)
        self.assertIn("evidence/gates/disasm-pins", self.text)
        self.assertIn('meta["blob_dir"]', self.text)
        self.assertIn("exp31-baseline.disasm", self.text)
        self.assertIn('tmp / "exp42-candidate-stripped.disasm"', self.text)

    def test_strip_rule_is_second_line_not_first(self):
        self.assertIn("lines[1]", self.text)
        self.assertIn("file format mach-o arm64", self.text)
        self.assertIn("lines[:1] + lines[2:]", self.text)

    def test_downloads_merge_multiple_matches_flat_layout(self):
        # 30b first-dispatch lesson (48781352388): merge-multiple false
        # nests files under an artifact-name subdirectory
        self.assertEqual(self.text.count("merge-multiple: true"), 2)

    def test_worktree_anchor_and_gate_invocation(self):
        self.assertIn("EXP42_WORKTREE", self.text)
        self.assertIn("gen_linked_gate_exp42.py", self.text)
        self.assertIn("--selftest", self.text)
        # ruling B: the baseline macho third argument must be passed
        gate_step = self.text[self.text.index("Run linked gate selftest"):
                              self.text.index("Compare re-disassembled")]
        self.assertIn(
            '"$RUNNER_TEMP/base-kernel/kernel/mach.development.t7001.unstripped"',
            gate_step)

    def test_binding_is_offline_only(self):
        self.assertIn("device_run_allowed: false", self.text)
        self.assertIn("offline-only", self.text)
        self.assertIn("upload-artifact@v4", self.text)
        self.assertIn("exp-42 linked gate formal Actions execution", self.text)

    def test_package_crossref_backfilled_not_plan_only_run(self):
        # G3 receipt landed 2026-12-14 15:31 CST (run 49229907388 success,
        # ramboot artifact 16724174363, zip sha == API digest, in-package
        # SUMS 29/29, kernel byte-equal to the native candidate macho):
        # the crossref must carry the measured triple, must NOT stay
        # PENDING, and must NOT cite the plan-only run 49190472498 (zero
        # artifacts) or the exp41 package identities as a receipt.
        self.assertIn('package_crossref: {run_id: "49229907388"', self.text)
        self.assertIn('ramboot_artifact_id: "16724174363"', self.text)
        self.assertIn(
            "ramboot_digest: \"sha256:910e77cd56a7990b30f14e9468650594ff4108"
            "6a71c56d015d20926dcc2c3a7a\"", self.text)
        self.assertNotIn('package_crossref: {status: "PENDING"', self.text)
        self.assertNotIn('"49190472498"', self.text)
        self.assertNotIn('"49089541462"', self.text)
        self.assertNotIn('"16666053101"', self.text)

    def test_failure_sample_artifact_for_dialect_evidence(self):
        self.assertIn("if: failure()", self.text)
        self.assertIn("y35a-linked-gate-exp42-failure-sample", self.text)
        self.assertIn("if-no-files-found: warn", self.text)

    def test_runner_symtab_sampled_and_kept_on_failure(self):
        self.assertIn("linked-gate-candidate-symtab.txt", self.text)
        self.assertIn("xcrun objdump -t", self.text)
        self.assertLess(self.text.index("linked-gate-candidate-symtab.txt"),
                        self.text.index("Run linked gate selftest"))
        fs = self.text.index("Upload failure sample")
        ok = self.text.index("Upload linked gate evidence artifact")
        self.assertIn("linked-gate-candidate-symtab.txt",
                      self.text[fs:ok])
        self.assertIn("linked-gate-candidate-symtab.txt", self.text[ok:])

    def test_gate_run_log_captures_stderr(self):
        gate_step = self.text[self.text.index("Run linked gate selftest"):
                              self.text.index("Compare re-disassembled")]
        self.assertIn("2>&1", gate_step)

    # EXP42-CI-001 closure lock (guardian adjudication 2026-12-14 1433):
    # the exp42 gate has two repository inputs beyond its own directory
    # that it really reads at run time — the exp41 baseline
    # exp41-candidate-stripped.disasm.xz (MOTHER_DIR gate :117 ->
    # EXP41_BASELINE_XZ gate :307, sha-pinned fallback) and the decoder
    # (AST literal extraction, gate :2263). The third locked input, the
    # exp41 mother gate script gen_linked_gate_exp41.py, is a sha-pinned
    # copy-source reference in the exp42 gate docstring (:6-8, mother
    # bytes stay frozen), not a run-time read; it stays locked so a
    # mother-script change cannot silently invalidate the lineage claim.
    # A push touching any locked input must re-trigger this workflow, so
    # push.paths must cover all three. Locks the coverage itself, not the
    # spelling of one entry.
    GATE_RUNTIME_INPUTS = (
        "scripts/y35a/decode_y35a_page.py",
        "evidence/gates/2026-12-13T0902Z-exp41/gen_linked_gate_exp41.py",
        "evidence/gates/2026-12-13T0902Z-exp41/exp41-candidate-stripped.disasm.xz",
    )

    def test_push_paths_cover_gate_runtime_inputs(self):
        import re
        m = re.search(
            r"^  push:\n(?:(?!^  \w+:).*\n)*?^    paths:\n"
            r"((?:      (?:- .*|#.*)\n)+)",
            self.text, re.MULTILINE)
        self.assertIsNotNone(m, "no push.paths block found")
        entries = re.findall(r"^      -\s+'?([^'\n]+)'?\s*$",
                             m.group(1), re.MULTILINE)
        for item in self.GATE_RUNTIME_INPUTS:
            with self.subTest(input=item):
                ok = any(e == item or
                         (e.endswith("/**") and item.startswith(e[:-2]))
                         for e in entries)
                self.assertTrue(
                    ok,
                    f"push.paths does not cover {item} read by the exp42 "
                    "gate at run time (EXP42-CI-001)")

    def test_gate_really_reads_the_locked_runtime_inputs(self):
        gate = (ROOT / GATE_REL).read_text(encoding="utf-8")
        self.assertIn("scripts/y35a/decode_y35a_page.py", gate)
        self.assertIn("2026-12-13T0902Z-exp41", gate)
        self.assertIn("exp41-candidate-stripped.disasm.xz", gate)


if __name__ == "__main__":
    unittest.main()