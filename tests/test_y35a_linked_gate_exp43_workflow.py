"""Contract lock for the exp-43 LINKED-GATE formal Actions workflow.

Derived from the exp42 workflow lock (tests/test_y35a_linked_gate_exp42_workflow.py,
12 tests). exp43 deltas locked HERE:
  - candidate/base artifacts are the m43 native build / m42 native runs
    (49407581796 / 49185493956) with their API digests and macho shas
    (API read-back 2026-12-15, both unexpired); the m43 run publishes TWO
    kernel artifacts, so the candidate name must be the exact
    unixnu-native-kernel-candidate-* name, never the sibling
    unixnu-kernel-*; the candidate zip carries the macho at the ROOT
    (measured unzip -l), the baseline nests under kernel/;
  - the pin manifest is the exp43-owned PINS-exp43.json; placement follows
    ruling A: the gate's own work/ directory, three negative xz blobs
    shared from evidence/gates/disasm-pins/, exp31 archive anchor and
    exp43 candidate-stripped live in the gate directory;
  - EXP43_WORKTREE anchors the gate; the baseline macho third argument
    is mandatory (ruling B);
  - the stripped comparison targets the exp43 stripped pin;
  - package crossref carries the exp43 PACKAGE G3 receipt triple
    (run 49466460236, artifact 16845427006, digest 0a4225a9...; receipt
    2026-12-15 13:42 CST); the exp42 package receipt (run 49229907388,
    artifact 16724174363) is exp42 evidence and must NOT be cited as an
    exp43 receipt, nor the exp41 package identities; the exp43 plan-only
    run 49464291983 and validate-only run 49467849542 have zero artifacts
    and must NOT be cited as receipts.
"""
from __future__ import annotations

import json
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
WORKFLOW = ROOT / ".github/workflows/y35a-linked-gate-exp43.yml"

# measured artifact identities (API read-back 2026-12-15, both unexpired)
CAND_RUN = "49407581796"
CAND_ARTIFACT = "unixnu-native-kernel-candidate-49407581796"
CAND_DIGEST = ("sha256:f18e1551239b18f2d62c153b154b8aec2303b2c3eaab552ee4b3da"
               "4210b24a8f")
BASE_RUN = "49185493956"
BASE_ARTIFACT = "unixnu-kernel-49185493956"
BASE_DIGEST = ("sha256:0dbe6efd70548421c534531867f0f2040f5a0025e42d54f4f5"
               "9294f6b3e7b689")
CAND_MACHO_SHA = ("db3d6604aae35aeaa7897b4b62355113a588e5b8127677"
                  "f570172065faeaa5db")
BASE_MACHO_SHA = ("7566d8da7f2f9c0321cc9f48bc2ab801a9871d2f709b3e45c8a67b"
                  "0edd427cf7")

GATE_REL = "evidence/gates/2026-12-14T2341Z-exp43/gen_linked_gate_exp43.py"
PINS_MANIFEST = ROOT / "evidence/gates/2026-12-14T2341Z-exp43/PINS-exp43.json"
STRIPPED_PIN = "exp43-candidate-stripped.disasm.xz"


class LinkedGateExp43WorkflowTest(unittest.TestCase):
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

    def test_candidate_select_never_hits_the_sibling_kernel_artifact(self):
        # the m43 run publishes unixnu-kernel-49407581796 AND
        # unixnu-native-kernel-candidate-49407581796; only the latter is
        # the candidate this gate pins. The exact-name select must use
        # the candidate name, and the sibling name must never appear
        # quoted anywhere in the workflow.
        self.assertIn(
            '.name == "unixnu-native-kernel-candidate-49407581796"',
            self.text)
        self.assertNotIn('"unixnu-kernel-49407581796"', self.text)

    def test_candidate_flat_and_baseline_nested_macho_paths(self):
        # measured zip layout: candidate macho at the artifact ROOT,
        # baseline under kernel/ (exp42 successful-run precedent)
        self.assertIn(
            '"$RUNNER_TEMP/cand-kernel/mach.development.t7001.unstripped"',
            self.text)
        self.assertIn(
            '"$RUNNER_TEMP/base-kernel/kernel/mach.development.t7001.unstripped"',
            self.text)
        self.assertNotIn(
            '"$RUNNER_TEMP/cand-kernel/kernel/mach.development.t7001.unstripped"',
            self.text)

    def test_five_pins_decompressed_and_placed(self):
        # the exp43 manifest is the truth source for WHICH pins exist;
        # the workflow placement step asserts set equality against it
        manifest = json.loads(PINS_MANIFEST.read_text(encoding="utf-8"))
        self.assertEqual(len(manifest), 5)
        for pin in manifest:
            with self.subTest(pin=pin):
                self.assertIn(pin, self.text)
        self.assertIn("PINS-exp43.json", self.text)
        # ruling A placement: the gate's own work/ directory, negatives
        # sourced from the shared 30b pins dir
        self.assertIn('gate_dir / "work"', self.text)
        self.assertIn("evidence/gates/disasm-pins", self.text)
        self.assertIn('meta["blob_dir"]', self.text)
        self.assertIn("exp31-baseline.disasm", self.text)
        self.assertIn('tmp / "exp43-candidate-stripped.disasm"', self.text)

    def test_strip_rule_is_second_line_not_first(self):
        self.assertIn("lines[1]", self.text)
        self.assertIn("file format mach-o arm64", self.text)
        self.assertIn("lines[:1] + lines[2:]", self.text)

    def test_downloads_merge_multiple_matches_flat_layout(self):
        # 30b first-dispatch lesson (48781352388): merge-multiple false
        # nests files under an artifact-name subdirectory
        self.assertEqual(self.text.count("merge-multiple: true"), 2)

    def test_worktree_anchor_and_gate_invocation(self):
        self.assertIn("EXP43_WORKTREE", self.text)
        self.assertIn("gen_linked_gate_exp43.py", self.text)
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
        self.assertIn("exp-43 linked gate formal Actions execution", self.text)

    def test_package_crossref_backfilled_not_plan_or_validate_only(self):
        # post-G3 state (exp42 cbef3ce6 precedent after its G3 backfill):
        # crossref must carry the exp43 PACKAGE receipt triple
        # (run 49466460236 / artifact 16845427006 / digest 0a4225a9...).
        # The exp42 receipt identities (49229907388 / 16724174363 /
        # 910e77cd...) belong to exp42 evidence and must not be cited as
        # an exp43 receipt, nor the exp41 package identities. The exp43
        # plan-only run 49464291983 and validate-only run 49467849542
        # have zero artifacts and must not be cited as receipts.
        self.assertIn('package_crossref: {run_id: "49466460236"', self.text)
        self.assertIn('ramboot_artifact_id: "16845427006"', self.text)
        self.assertIn(
            "ramboot_digest: \"sha256:0a4225a98f5cea3e08014d9091d95e265007"
            "3a406b7c9c5c5bc066782a479888\"", self.text)
        self.assertNotIn('package_crossref: {status: "PENDING"', self.text)
        # bare-id form: the ban covers prose mentions too, so a note that
        # names a zero-artifact run in plain text also fails this lock
        # (audit-line lock-strength finding on cdd687ea, plan A).
        self.assertNotIn("49464291983", self.text)
        self.assertNotIn("49467849542", self.text)
        self.assertNotIn('ramboot_artifact_id: "16724174363"', self.text)
        self.assertNotIn(
            "ramboot_digest: \"sha256:910e77cd56a7990b30f14e9468650594ff4108"
            "6a71c56d015d20926dcc2c3a7a\"", self.text)
        self.assertNotIn('"49089541462"', self.text)
        self.assertNotIn('"16666053101"', self.text)

    def test_failure_sample_artifact_for_dialect_evidence(self):
        self.assertIn("if: failure()", self.text)
        self.assertIn("y35a-linked-gate-exp43-failure-sample", self.text)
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

    # EXP43-CI-001 closure lock (exp42 EXP42-CI-001 precedent): the exp43
    # gate has repository inputs beyond its own directory that it really
    # reads at run time — the exp42 baseline
    # exp42-candidate-stripped.disasm.xz (MOTHER_DIR -> EXP42_BASELINE_XZ,
    # sha-pinned fallback) and the decoder (AST literal extraction). The
    # exp42 mother gate script gen_linked_gate_exp42.py is a sha-pinned
    # copy-source reference (mother bytes stay frozen), locked so a
    # mother-script change cannot silently invalidate the lineage claim.
    # The TWO experiment patches (order-42 pthread-shim-null-guard,
    # order-43 launchd-window-probe) are sha-pinned gate inputs too.
    # A push touching any locked input must re-trigger this workflow, so
    # push.paths must cover them all. Locks the coverage itself, not the
    # spelling of one entry.
    GATE_RUNTIME_INPUTS = (
        "scripts/y35a/decode_y35a_page.py",
        "evidence/gates/2026-12-14T0202Z-exp42/gen_linked_gate_exp42.py",
        "evidence/gates/2026-12-14T0202Z-exp42/exp42-candidate-stripped.disasm.xz",
        "patches/xnu/native-y35a-pthread-shim-null-guard-v1.patch",
        "patches/xnu/native-y35a-launchd-window-probe-v1.patch",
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
                    f"push.paths does not cover {item} read by the exp43 "
                    "gate at run time (EXP43-CI-001)")

    def test_gate_really_reads_the_locked_runtime_inputs(self):
        gate = (ROOT / GATE_REL).read_text(encoding="utf-8")
        self.assertIn("scripts/y35a/decode_y35a_page.py", gate)
        self.assertIn("2026-12-14T0202Z-exp42", gate)
        self.assertIn("exp42-candidate-stripped.disasm.xz", gate)
        self.assertIn("native-y35a-pthread-shim-null-guard-v1.patch", gate)
        self.assertIn("native-y35a-launchd-window-probe-v1.patch", gate)


if __name__ == "__main__":
    unittest.main()