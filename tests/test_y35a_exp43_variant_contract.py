#!/usr/bin/env python3
"""exp43 experiment variant contract (order-42 pthread shim NULL guard +
order-43 launchd-window two-cursor observation probe).

Locks the landed exp43 manifest/provenance variant pair and the two frozen
patches against the exp42 chain: orders 0..41 must equal the exp42 landed
chain byte-for-byte (itself pinned to blob 892f22cf...), order 42 must be
exactly the frozen NULL guard (single behaviour variable: TMARK 0xC2/0xC9 +
return when pthread_functions==NULL), order 43 must be exactly the frozen
pure-store window probe (cursors 0xD2/0xD3 + rtclock snapshots
0xD4/0xD5/0xD6/0xD7, zero behaviour change).

Provenance closure reds whenever the pair drifts apart (the exp42
build-49170641775 defect class). The exp43 kernel prefix does not exist
yet: it is backfilled from the CI native run in a later paired batch; any
older candidate prefix copied into this variant reds.

Two tiers, same shape as tests/test_y35a_exp42_variant_contract.py:
  - small tests: parse checked-in files only; chain identity, patch shapes
    read from patch bytes, provenance closure, PENDING discipline
    (device_run_allowed false everywhere), and the workflow/allowlist
    wiring that admits the variant into CI.
  - composition tests (pinned XNU tree required, XNU_PINNED_SOURCE):
    apply orders 0..41 and compare the seven watched files against the
    exp40 frozen applied sha table, then apply orders 42/43 and check the
    six untouched files survive, the guards wrap both shim calls, and the
    window cursors sit in the invariant order A < bsd_utaskbootstrap call
    < cloneproc < B < proc_find(1).

Red controls: a mutated order-42/43 sha, a provenance pair pointing back
at exp42, a deleted guard condition, a deleted-line (non-additive) patch,
an older kernel prefix copied into this variant, or a missing wiring
entry must each turn the corresponding assertion red.
"""
import hashlib
import json
import os
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
MANIFEST = ROOT / "ci/native-build-manifest.r208-exp43-v1.json"
PROVENANCE = ROOT / "ci/native-source-provenance.r208-exp43-v1.json"
GUARD = ROOT / "patches/xnu/native-y35a-pthread-shim-null-guard-v1.patch"
WINDOW = ROOT / "patches/xnu/native-y35a-launchd-window-probe-v1.patch"
DESIGN = ROOT / "evidence/device-runs/Y35A-EXP-20261215-43/DESIGN.md"
BASELINE_PAGE = ROOT / "evidence/device-runs/Y35A-EXP-20261214-42/captures/probe1-page.bin"
EXP42_MANIFEST = ROOT / "ci/native-build-manifest.r208-exp42-v1.json"

MANIFEST_REL = "ci/native-build-manifest.r208-exp43-v1.json"
PROVENANCE_REL = "ci/native-source-provenance.r208-exp43-v1.json"
GUARD_REL = "patches/xnu/native-y35a-pthread-shim-null-guard-v1.patch"
WINDOW_REL = "patches/xnu/native-y35a-launchd-window-probe-v1.patch"

BASE_MANIFEST_BLOB_SHA = "892f22cf1cde3be23acbc37c058b1e83853d140ee336ce724d9342e4926077d0"
GUARD_SHA = "5523bd57f8d5a92b1c597e8dd370f99e4e7d3ef1749d16ae4daa6d93ad7fc4ad"
WINDOW_SHA = "e4c64bfb573327111d300af1d51f97a1dad33d2299fa0f6f0e7859de77fb5334"
BASELINE_SHA = "55c11b52d0854e505270d9b7519629b36c5e8a08ced82726b7c931b5f1ede218"
XNU_COMMIT = "494ffe1c29d37ca720c37328feb83069c9641b67"
FORBIDDEN_PREFIXES = (
    "9d63edf8680cdc46",   # 30B
    "6e4dc340cd2e8f48",   # exp40
    "468a4f48f01ea4e2",   # exp41
    "7566d8da7f2f9c03",   # exp42 live
    "f32de9dbc3a9f201",   # exp42 retired
)

# Frozen seven-file applied-sha table (exp40 contract second column,
# carried through exp41/exp42): orders 42/43 touch bsd/pthread/
# pthread_shims.c and bsd/kern/bsd_init.c only, so six of the seven must
# survive the full 44-chain; bsd_init.c gains the window cursors.
SEVEN_FILE_APPLIED_SHAS = {
    "bsd/dev/memdev.c":
        "f07608a2e660d9bd470c7f094b870857be94939c84b71369fd0320c6b0378ce2",
    "bsd/hfs/hfs_vfsops.c":
        "fdfc1a4b55452de33f8c56eb37d3f56e0cfad46297eeb99ea9f650b3c2a2bd04",
    "bsd/hfs/y35a_hfs_glue.c":
        "06e165b5c65449d2d3b49dc38bfee9d1183c1725542fe223ca051cd3218ea07b",
    "bsd/kern/bsd_init.c":
        "f661b940cddd2c46509c7196162ea2342b80b720b43b66380a49b7cba929d653",
    "bsd/miscfs/specfs/spec_vnops.c":
        "3a61faf25386db1ad2bde27998acc0874c9bba37d771e7759c0e0bcd069fe627",
    "bsd/vfs/vfs_bio.c":
        "6cb44cf1c3941f1a6c1928fba3b4bde85ff78fef2020212b771fcf96d03264f8",
    "bsd/vfs/vfs_subr.c":
        "c1c8d99e73362fe7d2d9034d9d160004d56e0dfaee9b5c1fb54a3d30a747926c",
}
# 42-chain applied state of the shim file (order-21 probe included);
# order-43 must not touch it.
SHIMS_42CHAIN_SHA = "fd692f27e8aa2a385e20f6615818a65b21592a48739423015392336107b860b9"


def fsha(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def git_head_blob(rel):
    r = subprocess.run(["git", "-C", str(ROOT), "show", "HEAD:" + rel],
                       capture_output=True)
    return r.stdout if r.returncode == 0 else None


MAN = json.loads(MANIFEST.read_text())
PROV = json.loads(PROVENANCE.read_text())
MAN42 = json.loads(EXP42_MANIFEST.read_text())


class VariantIdentityContract(unittest.TestCase):
    def test_chain_orders_contiguous_0_43(self):
        """44 entries, orders 0..43; deleting or reordering any entry reds."""
        self.assertEqual([e["order"] for e in MAN["patches"]], list(range(44)))

    def test_base_chain_equals_landed_exp42_chain(self):
        """Orders 0..41 must equal the exp42 landed chain byte-for-byte."""
        self.assertEqual(MAN["patches"][:42], MAN42["patches"])

    def test_base_chain_patch_files_match_pins(self):
        for e in MAN["patches"][:42]:
            self.assertEqual(fsha(ROOT / e["path"]), e["sha256"],
                             "base chain drift at order %d: %s"
                             % (e["order"], e["path"]))

    def test_order42_is_frozen_guard(self):
        e = MAN["patches"][42]
        self.assertEqual(e["path"], GUARD_REL)
        self.assertEqual(e["sha256"], GUARD_SHA)
        self.assertEqual(fsha(GUARD), GUARD_SHA)
        self.assertEqual(PROV["exp43_experiment"]["order42_entry"], e)
        self.assertEqual(MAN["exp43_experiment"]["order42_entry"], e)

    def test_order43_is_frozen_window_probe(self):
        e = MAN["patches"][43]
        self.assertEqual(e["path"], WINDOW_REL)
        self.assertEqual(e["sha256"], WINDOW_SHA)
        self.assertEqual(fsha(WINDOW), WINDOW_SHA)
        self.assertEqual(PROV["exp43_experiment"]["order43_entry"], e)
        self.assertEqual(MAN["exp43_experiment"]["order43_entry"], e)

    def test_no_miniamfi_swap_in_chain(self):
        paths = [e["path"] for e in MAN["patches"]]
        self.assertFalse(any("miniamfi" in p or "hakios" in p for p in paths))
        self.assertEqual(MAN["patches"][6]["path"],
                         "patches/xnu/native-y35a-phase-a-amfi-pid1.patch")

    def test_provenance_closure(self):
        """Inheriting the exp42 source_provenance pair reds (42-entry
        chain vs 44-entry manifest, run_native_build fail-closed)."""
        self.assertEqual(MAN["source_provenance"], PROVENANCE_REL)
        self.assertEqual(MAN["source_provenance_sha256"], fsha(PROVENANCE))
        self.assertEqual(PROV["source_provenance_sha256"], "0" * 64)

    def test_manifest_prov_patch_tables_equal(self):
        self.assertEqual(MAN["patches"], PROV["patches"])

    def test_provenance_base_pin_is_exp42_landed_blob(self):
        e = PROV["exp43_experiment"]
        self.assertEqual(e["base_manifest_path"],
                         "ci/native-build-manifest.r208-exp42-v1.json")
        self.assertEqual(e["base_manifest_blob_sha256"], BASE_MANIFEST_BLOB_SHA)
        head = git_head_blob("ci/native-build-manifest.r208-exp42-v1.json")
        if head is None:
            self.skipTest("git HEAD blob unavailable")
        self.assertEqual(hashlib.sha256(head).hexdigest(),
                         BASE_MANIFEST_BLOB_SHA)

    def test_static_verifier_pin_is_head_blob(self):
        head = git_head_blob("scripts/ci/verify_r208_native_kernel.py")
        if head is None:
            self.skipTest("git HEAD blob unavailable")
        want = hashlib.sha256(head).hexdigest()
        self.assertEqual(MAN["static_verification"]["sha256"], want)
        self.assertEqual(PROV["static_verification"]["sha256"], want)

    def test_source_ref_pin(self):
        self.assertEqual(MAN["source_ref"], XNU_COMMIT)
        self.assertEqual(PROV["source"]["commit"], XNU_COMMIT)

    def test_device_run_allowed_false_everywhere(self):
        self.assertFalse(MAN["exp43_experiment"]["device_run_allowed"])
        self.assertFalse(PROV["exp43_experiment"]["device_run_allowed"])
        self.assertFalse(PROV["build_policy"]["device_run_allowed"])
        self.assertFalse(MAN["phase_a_amfi"]["device_run_allowed"])

    def test_no_forbidden_kernel_prefix_anywhere(self):
        """exp43 builds a new kernel; its prefix is backfilled from CI in
        a later paired batch. Any older prefix copied here reds."""
        for path in (MANIFEST, PROVENANCE):
            text = path.read_text()
            for bad in FORBIDDEN_PREFIXES:
                self.assertNotIn(bad, text)

    def test_baseline_page_is_exp42_measured_single_entry(self):
        self.assertEqual(fsha(BASELINE_PAGE), BASELINE_SHA)
        self.assertEqual(BASELINE_PAGE.stat().st_size, 69632)
        self.assertEqual(MAN["exp43_experiment"]["baseline_allowed_measured"],
                         BASELINE_SHA)
        self.assertEqual(PROV["exp43_experiment"]["baseline_allowed_measured"],
                         BASELINE_SHA)

    def test_landed_variant_not_draft(self):
        self.assertNotIn("exp43_draft", MAN)
        self.assertNotIn("exp43_draft", PROV)
        self.assertNotIn("exp42_experiment", MAN)
        self.assertNotIn("exp42_experiment", PROV)
        self.assertEqual(PROV["exp43_experiment"]["status"],
                         "landed-experiment-variant")
        self.assertNotIn("draft", MAN["kind"])

    def test_single_variable_and_hack_registry_carried(self):
        for key in ("single_variable", "hack_registry", "design_doc"):
            self.assertIn(key, MAN["exp43_experiment"])
        self.assertEqual(PROV["exp43_experiment"]["single_variable"],
                         MAN["exp43_experiment"]["single_variable"])
        self.assertEqual(PROV["exp43_experiment"]["hack_registry"],
                         MAN["exp43_experiment"]["hack_registry"])
        self.assertTrue(any("Y35A-PTH-GUARD" in h
                            for h in MAN["exp43_experiment"]["hack_registry"]))

    def test_design_reference_lands(self):
        self.assertEqual(MAN["exp43_experiment"]["design_doc"],
                         "evidence/device-runs/Y35A-EXP-20261215-43/DESIGN.md")
        self.assertEqual(PROV["exp43_experiment"]["design_path"],
                         "evidence/device-runs/Y35A-EXP-20261215-43/DESIGN.md")
        self.assertTrue(DESIGN.is_file())
        self.assertIn("预注册", DESIGN.read_text())


class PatchShapeContract(unittest.TestCase):
    def test_guard_shape(self):
        """1369 bytes / 1 diff hunk / 1 file; drift reds."""
        raw = GUARD.read_bytes()
        self.assertEqual(len(raw), 1369)
        self.assertEqual(sum(1 for l in raw.splitlines()
                             if l.startswith(b"@@")), 1)
        files = [l for l in raw.splitlines() if l.startswith(b"+++ b/")]
        self.assertEqual(files, [b"+++ b/bsd/pthread/pthread_shims.c"])

    def test_window_shape(self):
        """2402 bytes / 2 hunks / 1 file; drift reds."""
        raw = WINDOW.read_bytes()
        self.assertEqual(len(raw), 2402)
        self.assertEqual(sum(1 for l in raw.splitlines()
                             if l.startswith(b"@@")), 2)
        files = [l for l in raw.splitlines() if l.startswith(b"+++ b/")]
        self.assertEqual(files, [b"+++ b/bsd/kern/bsd_init.c"])

    def test_both_patches_additive_only(self):
        """Zero removed lines in either patch: the guard skips via early
        return, the probe is pure stores; no existing line may change."""
        for p in (GUARD, WINDOW):
            removed = [l for l in p.read_text().splitlines()
                       if l.startswith("-") and not l.startswith("---")]
            self.assertEqual(removed, [], p.name)

    def test_guard_wraps_both_calls(self):
        text = GUARD.read_text()
        for mark in ("0xC2", "0xC9"):
            self.assertIn("Y35A_TMARK(%s);" % mark, text)
        self.assertEqual(text.count("if (!pthread_functions) {"), 2)
        self.assertEqual(text.count("\t\treturn;"), 2)
        # each guard precedes its guarded indirect call in the diff
        gi = text.index("Y35A_TMARK(0xC2);")
        gc = text.index("pthread_functions->pth_proc_hashinit(p);")
        di = text.index("Y35A_TMARK(0xC9);")
        dc = text.index("pthread_functions->pth_proc_hashdelete(p);")
        self.assertLess(gi, gc)
        self.assertLess(di, dc)

    def test_window_cursor_and_snapshot_order(self):
        text = WINDOW.read_text()
        a = text.index("Y35A_BMARK(0xD2);")
        a86 = text.index("Y35A_BSTORE(0xD4, y35a_win_a[0x86]);")
        a8e = text.index("Y35A_BSTORE(0xD5, y35a_win_a[0x8E]);")
        b = text.index("Y35A_BMARK(0xD3);")
        b86 = text.index("Y35A_BSTORE(0xD6, y35a_win_b[0x86]);")
        b8e = text.index("Y35A_BSTORE(0xD7, y35a_win_b[0x8E]);")
        self.assertLess(a, a86)
        self.assertLess(a86, a8e)
        self.assertLess(a8e, b)
        self.assertLess(b, b86)
        self.assertLess(b86, b8e)
        self.assertEqual(text.count(
            "#if defined(XNU_Y35A_A53) && XNU_Y35A_A53"
            " && !defined(__ARM_16K_PG__)"), 2)
        self.assertEqual(text.count("if (gPanicBase != 0) {"), 2)

    def test_hack_comments_present(self):
        self.assertIn("HACK(Y35A-PTH-GUARD)", GUARD.read_text())
        self.assertIn("HACK(Y35A-PHASE-A)", WINDOW.read_text())


class WiringContract(unittest.TestCase):
    def test_validation_pytest_list_includes_this_gate(self):
        wf = (ROOT / ".github/workflows/unixnu-validation.yml").read_text()
        self.assertIn("tests/test_y35a_exp43_variant_contract.py", wf)

    def test_r208_workflow_paths_cover_variant(self):
        wf = (ROOT / ".github/workflows/r208-tf-validation.yml").read_text()
        for rel in (MANIFEST_REL, PROVENANCE_REL, GUARD_REL, WINDOW_REL):
            self.assertEqual(wf.count("'%s'" % rel), 2,
                             "push+pull_request paths must both list %s" % rel)

    def test_package_workflow_paths_cover_variant(self):
        wf = (ROOT / ".github/workflows/y35a-ci-package.yml").read_text()
        for rel in (MANIFEST_REL, PROVENANCE_REL, GUARD_REL, WINDOW_REL,
                    "tests/test_y35a_exp43_variant_contract.py"):
            self.assertGreaterEqual(wf.count("'%s'" % rel), 2,
                                    "push+pull_request paths must list %s" % rel)

    def test_package_workflow_case_arm_admits_variant(self):
        wf = (ROOT / ".github/workflows/y35a-ci-package.yml").read_text()
        start = wf.index("Resolve native manifest selection")
        block = wf[start:wf.index("Resolve successful native run", start)]
        self.assertIn("%s)\n" % MANIFEST_REL, block)
        self.assertIn("NATIVE_MANIFEST=%s ;;" % MANIFEST_REL, block)
        self.assertIn("exit 1 ;;", block)

    def test_python_allowlist_admits_variant(self):
        import importlib.util
        spec = importlib.util.spec_from_file_location(
            "build_y35a_ci_package", ROOT / "scripts/ci/build_y35a_ci_package.py")
        mod = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(mod)
        self.assertIn(MANIFEST_REL, mod.ALLOWED_NATIVE_MANIFESTS)
        for rel in (MANIFEST_REL, PROVENANCE_REL, GUARD_REL, WINDOW_REL):
            self.assertIn(rel, mod.PACKAGE_SOURCE_FILES)

    def test_gate_inputs_registration(self):
        text = (ROOT / "tests/test_y35a_workflow_path_coverage.py").read_text()
        self.assertIn('"tests/test_y35a_exp43_variant_contract.py": (', text)


class CompositionContract(unittest.TestCase):
    """Apply the exp43 chain onto the pinned XNU tree (local accel tier)."""

    @classmethod
    def setUpClass(cls):
        cls.xnu = Path(os.environ.get(
            "XNU_PINNED_SOURCE", "/Users/lingion_k/exp25-scratch/xnu"))
        probe = subprocess.run(
            ["git", "-C", str(cls.xnu), "cat-file", "-e",
             XNU_COMMIT + ":bsd/kern/bsd_init.c"], capture_output=True)
        if probe.returncode:
            raise unittest.SkipTest("pinned XNU tree unavailable (CI clones it)")

    def _compose(self, tmp, upto_order):
        tree = Path(tmp) / "xnu"
        tree.mkdir(parents=True, exist_ok=True)
        subprocess.run(["git", "init", "-q", str(tree)], check=True)
        entries = [e for e in MAN["patches"] if e["order"] <= upto_order]
        needed, created = set(), set()
        for e in entries:
            lines = (ROOT / e["path"]).read_text(
                encoding="latin-1").split("\n")
            prev = None
            for i, line in enumerate(lines):
                if line.startswith("--- "):
                    prev = line
                elif line.startswith("+++ b/") and prev is not None:
                    rel = line[6:].split("\t")[0]
                    hunk = lines[i + 1] if i + 1 < len(lines) else ""
                    if prev == "--- /dev/null" or hunk.startswith("@@ -0,0 "):
                        created.add(rel)
                    else:
                        needed.add(prev[6:].split("\t")[0])
                    prev = None
        needed -= created
        for rel in list(SEVEN_FILE_APPLIED_SHAS) + ["bsd/pthread/pthread_shims.c"]:
            if rel in created:
                continue
            probe = subprocess.run(
                ["git", "-C", str(self.xnu), "cat-file", "-e",
                 XNU_COMMIT + ":" + rel], capture_output=True)
            if probe.returncode == 0:
                needed.add(rel)
        for rel in sorted(needed):
            r = subprocess.run(
                ["git", "-C", str(self.xnu), "show", XNU_COMMIT + ":" + rel],
                capture_output=True)
            if r.returncode:
                raise AssertionError("pinned XNU missing %s" % rel)
            dst = tree / rel
            dst.parent.mkdir(parents=True, exist_ok=True)
            dst.write_bytes(r.stdout)
        for e in entries:
            data = (ROOT / e["path"]).read_bytes()
            self.assertEqual(hashlib.sha256(data).hexdigest(), e["sha256"],
                             "patch drift order %d" % e["order"])
            r = subprocess.run(
                ["git", "-C", str(tree), "apply", str(ROOT / e["path"])],
                capture_output=True, text=True)
            if r.returncode:
                raise AssertionError("chain apply failed at order %d: %s"
                                     % (e["order"], r.stderr))
        return tree

    def test_exp40_applied_state_survives_base_chain(self):
        with tempfile.TemporaryDirectory() as tmp:
            tree = self._compose(tmp, 41)
            for rel, applied in SEVEN_FILE_APPLIED_SHAS.items():
                self.assertEqual(fsha(tree / rel), applied, rel)
            self.assertEqual(fsha(tree / "bsd/pthread/pthread_shims.c"),
                             SHIMS_42CHAIN_SHA)

    def test_full_chain_six_files_survive_and_guards_land(self):
        with tempfile.TemporaryDirectory() as tmp:
            tree = self._compose(tmp, 43)
            for rel, applied in SEVEN_FILE_APPLIED_SHAS.items():
                if rel == "bsd/kern/bsd_init.c":
                    continue  # order-43 adds the window cursors here
                self.assertEqual(fsha(tree / rel), applied, rel)
            shims = (tree / "bsd/pthread/pthread_shims.c").read_text()
            self.assertEqual(shims.count("if (!pthread_functions) {"), 3)
            self.assertIn("Y35A_TMARK(0xC2);", shims)
            self.assertIn("Y35A_TMARK(0xC9);", shims)
            self.assertIn("Y35A_TMARK(0x52)", shims)  # order-21 probe survives

    def test_window_cursor_invariant_order_in_composed_file(self):
        with tempfile.TemporaryDirectory() as tmp:
            tree = self._compose(tmp, 43)
            text = (tree / "bsd/kern/bsd_init.c").read_text()
            a = text.index("Y35A_BMARK(0xD2);")
            call = text.index("\tbsd_utaskbootstrap();")
            clone = text.index("thread = cloneproc(TASK_NULL, COALITION_NULL,"
                               " kernproc, FALSE, TRUE);")
            b = text.index("Y35A_BMARK(0xD3);")
            find = text.index("initproc = proc_find(1);")
            self.assertLess(a, call)
            self.assertLess(call, clone)
            self.assertLess(clone, b)
            self.assertLess(b, find)


if __name__ == "__main__":
    unittest.main(verbosity=2)