"""Contract lock for the exp-30b LINKED-GATE formal Actions workflow.

The linked gate's formal execution (GOAL: all formal gates run on GitHub
Actions only) needs a workflow that reproduces the local dry-run inputs
byte-exactly on the runner. This test pins the wiring facts measured
2026-12-11 so a silent drift turns red:

  1. the workflow exists, is dispatchable, and runs on the same runner
     family and Xcode as the package workflow (objdump dialect parity);
  2. both macho artifacts are fetched by EXACT run id + artifact name and
     their API digests are compared against pinned values before use;
  3. all five xz pins are decompressed and placed at the paths the gate
     reads (three negatives at their /private/tmp hard-coded paths, the
     exp-30 baseline at EXP30_DISASM under the checkout root);
  4. the freshly disassembled candidate is compared against the fifth
     pin with the measured strip rule: line 0 empty, line 1 the macho
     path header — remove line 1 only, never "the first line";
  5. EXP30B_WORKTREE anchors the gate at the checkout root;
  6. the binding artifact declares device_run_allowed false and an
     offline-only verdict ceiling (this workflow produces gate evidence,
     never device evidence).
"""
from __future__ import annotations

import json
import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
WORKFLOW = ROOT / ".github/workflows/y35a-linked-gate.yml"

# measured artifact identities (API read-back 2026-12-11, run pages)
CAND_RUN = "48529967159"
CAND_ARTIFACT = "unixnu-kernel-48529967159"
CAND_DIGEST = ("sha256:8902416440da73c231378f3beee0d114be11f41257cdc68f"
               "0a006b217ad8034a")
BASE_RUN = "48345783934"
BASE_ARTIFACT = "unixnu-kernel-48345783934"
BASE_DIGEST = ("sha256:97c08ec560c1da618423e1731eaba30c42fd565d9e399fe868"
               "121dcfbebef692")

NEGATIVE_PATHS = (
    "/private/tmp/exp29-27132c2-kernel.disasm",
    "/private/tmp/exp28-ac3bd64-kernel.disasm",
    "/private/tmp/exp27-c77051a-kernel.disasm",
)
BASELINE_REL = "evidence/gates/2026-12-10T0015Z-exp30/linked-gate-candidate.disasm"
FIFTH_PIN = "exp30b-candidate-stripped.disasm.xz"
PINS_MANIFEST = ROOT / "evidence/gates/disasm-pins/PINS.json"


class LinkedGateWorkflowTest(unittest.TestCase):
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
        # digest comparison must happen BEFORE the gate runs: anchor on
        # the gate INVOCATION (the python3 -I "$GATE" run line), not the
        # first textual mention — push-path filters legitimately name
        # the gate file earlier in the document
        gate_pos = self.text.find('python3 -I "$GATE"')
        digest_pos = self.text.find(CAND_DIGEST)
        self.assertGreater(gate_pos, 0)
        self.assertGreater(digest_pos, 0)
        self.assertLess(digest_pos, gate_pos)

    def test_five_pins_decompressed_and_placed(self):
        # the manifest is the truth source for WHICH pins exist: the
        # workflow lays out exactly the manifest key set (its placement
        # step asserts set equality), so a sixth pin added to PINS.json
        # without workflow wiring must turn this lock red
        manifest = json.loads(PINS_MANIFEST.read_text(encoding="utf-8"))
        self.assertEqual(len(manifest), 5)
        for pin in manifest:
            with self.subTest(pin=pin):
                self.assertIn(pin, self.text)
        for pin in ("linked-gate-candidate.disasm.xz",
                    "exp29-27132c2-kernel.disasm.xz",
                    "exp28-ac3bd64-kernel.disasm.xz",
                    "exp27-c77051a-kernel.disasm.xz",
                    FIFTH_PIN):
            with self.subTest(pin=pin):
                self.assertIn(pin, manifest)
                self.assertIn(pin, self.text)
        for path in NEGATIVE_PATHS:
            with self.subTest(negative=path):
                self.assertIn(path, self.text)
        self.assertIn(BASELINE_REL, self.text)

    def test_strip_rule_is_second_line_not_first(self):
        # measured format: line 0 empty, line 1 path header. The strip
        # must remove index 1 only; a "drop the first line" rule would
        # silently keep the machine-specific path and fail every runner.
        self.assertIn("lines[1]", self.text)
        self.assertIn("file format mach-o arm64", self.text)
        self.assertIn("lines[:1] + lines[2:]", self.text)

    def test_downloads_merge_multiple_matches_flat_layout(self):
        # first dispatch 2026-12-11 (run 48781352388) failed at the macho
        # sha step: download-artifact@v4 defaults merge-multiple false,
        # which nests files under an artifact-name subdirectory, while
        # every consumer path here is the flat <path>/kernel/... layout.
        # Both downloads must declare merge-multiple: true.
        self.assertEqual(self.text.count("merge-multiple: true"), 2)

    def test_worktree_anchor_and_gate_invocation(self):
        self.assertIn("EXP30B_WORKTREE", self.text)
        self.assertIn("gen_linked_gate_30b.py", self.text)
        self.assertIn("--selftest", self.text)

    def test_binding_is_offline_only(self):
        self.assertIn("device_run_allowed: false", self.text)
        self.assertIn("offline-only", self.text)
        self.assertIn("upload-artifact@v4", self.text)

    def test_failure_sample_artifact_for_dialect_evidence(self):
        # dispatch 48782584904 failed INSIDE the gate step (parse_rich
        # zero instructions on the Xcode 16.4 re-disassembly) and the
        # success-path upload never ran, so the runner-generated disasm
        # sample was lost. An if: failure() upload keeps the sample for
        # ADJUDICATION: the dialect fix must be authored from measured
        # bytes, never guessed. if-no-files-found stays warn because an
        # earlier failure legitimately leaves no sample on disk.
        self.assertIn("if: failure()", self.text)
        self.assertIn("y35a-linked-gate-failure-sample", self.text)
        self.assertIn("if-no-files-found: warn", self.text)

    def test_runner_symtab_sampled_and_kept_on_failure(self):
        # dispatch 48813926632: the stripped comparison failed on 1926
        # adrp annotations carrying ".hidden " — the 17 objdump -t prints
        # ELF visibility as a name prefix. The runner -t itself was NOT
        # in the failure sample, so the fix's sample row had to be
        # reconstructed from the annotation. The workflow must run
        # objdump -t on the candidate BEFORE the gate (independent of
        # gate success) and keep the file in BOTH artifact uploads.
        self.assertIn("linked-gate-candidate-symtab.txt", self.text)
        self.assertIn("xcrun objdump -t", self.text)
        # the -t capture must precede the gate invocation
        self.assertLess(self.text.index("linked-gate-candidate-symtab.txt"),
                        self.text.index("Run linked gate selftest"))
        # failure sample AND success bundle both carry it
        fs = self.text.index("Upload failure sample")
        ok = self.text.index("Upload linked gate evidence artifact")
        self.assertIn("linked-gate-candidate-symtab.txt",
                      self.text[fs:ok])
        self.assertIn("linked-gate-candidate-symtab.txt", self.text[ok:])

    def test_gate_run_log_captures_stderr(self):
        # dispatch 48789260949: run.log was 0 B because the gate died on
        # an assertion whose traceback goes to stderr, which tee never
        # saw. The gate invocation must merge stderr into the tee.
        gate_step = self.text[self.text.index("Run linked gate selftest"):
                              self.text.index("Compare re-disassembled")]
        self.assertIn("2>&1", gate_step)


if __name__ == "__main__":
    unittest.main()