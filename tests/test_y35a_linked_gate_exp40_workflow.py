"""Contract lock for the exp-40 LINKED-GATE formal Actions workflow.

Derived from the frozen 30b workflow lock (tests/test_y35a_linked_gate_workflow.py,
10 tests, byte-frozen). exp40 deltas locked HERE:
  - candidate/base artifacts are the exp40/exp31 package runs
    (48967280079 / 48378178888) with their API digests and macho shas;
  - the pin manifest is the exp40-owned PINS-exp40.json (ruling C2);
    placement follows ruling A: the gate's own work/ directory, with the
    three negative xz blobs shared from evidence/gates/disasm-pins/;
  - EXP40_WORKTREE anchors the gate; the baseline macho third argument
    is mandatory (ruling B: the gate has no default path);
  - the stripped comparison targets the exp40 stripped pin.
"""
from __future__ import annotations

import json
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
WORKFLOW = ROOT / ".github/workflows/y35a-linked-gate-exp40.yml"

# measured artifact identities (API read-back 2026-12-13, both unexpired)
CAND_RUN = "48967280079"
CAND_ARTIFACT = "unixnu-kernel-48967280079"
CAND_DIGEST = ("sha256:b18074dbf9e8194e4b82bbd1bd63cf9af1f812ed5bbf2d6d50"
               "d6bab42dba9a48")
BASE_RUN = "48378178888"
BASE_ARTIFACT = "unixnu-kernel-48378178888"
BASE_DIGEST = ("sha256:24455324e198ec04f80c7f06fa7e0a0d14cbaa82adcf71d4ff"
               "a675178b530ea4")
CAND_MACHO_SHA = ("6e4dc340cd2e8f48386b2aa9402de063f7fc46b5f4433acc191d"
                  "f271fc5a0639")
BASE_MACHO_SHA = ("787732273eaf8d99a3becd1163d489f30f3ffbfa966861c66f29c"
                  "ec1db97ad96")

GATE_REL = "evidence/gates/2026-12-13T0125Z-exp40/gen_linked_gate_exp40.py"
PINS_MANIFEST = ROOT / "evidence/gates/2026-12-13T0125Z-exp40/PINS-exp40.json"
STRIPPED_PIN = "exp40-candidate-stripped.disasm.xz"


class LinkedGateExp40WorkflowTest(unittest.TestCase):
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
        # the exp40 manifest is the truth source for WHICH pins exist;
        # the workflow placement step asserts set equality against it
        manifest = json.loads(PINS_MANIFEST.read_text(encoding="utf-8"))
        self.assertEqual(len(manifest), 5)
        for pin in manifest:
            with self.subTest(pin=pin):
                self.assertIn(pin, self.text)
        self.assertIn("PINS-exp40.json", self.text)
        # ruling A placement: the gate's own work/ directory, negatives
        # sourced from the shared 30b pins dir
        self.assertIn('gate_dir / "work"', self.text)
        self.assertIn("evidence/gates/disasm-pins", self.text)
        self.assertIn('meta["blob_dir"]', self.text)
        self.assertIn("exp31-baseline.disasm", self.text)
        self.assertIn('tmp / "exp40-candidate-stripped.disasm"', self.text)

    def test_strip_rule_is_second_line_not_first(self):
        self.assertIn("lines[1]", self.text)
        self.assertIn("file format mach-o arm64", self.text)
        self.assertIn("lines[:1] + lines[2:]", self.text)

    def test_downloads_merge_multiple_matches_flat_layout(self):
        # 30b first-dispatch lesson (48781352388): merge-multiple false
        # nests files under an artifact-name subdirectory
        self.assertEqual(self.text.count("merge-multiple: true"), 2)

    def test_worktree_anchor_and_gate_invocation(self):
        self.assertIn("EXP40_WORKTREE", self.text)
        self.assertIn("gen_linked_gate_exp40.py", self.text)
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
        self.assertIn("exp-40 linked gate formal Actions execution", self.text)

    def test_failure_sample_artifact_for_dialect_evidence(self):
        self.assertIn("if: failure()", self.text)
        self.assertIn("y35a-linked-gate-exp40-failure-sample", self.text)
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


if __name__ == "__main__":
    unittest.main()