#!/usr/bin/env python3
"""exp42 experiment variant contract (order-41 sysctl idempotence guard).

Locks the landed exp42 manifest/provenance variant pair and the frozen
order-41 behaviour patch against the exp41 chain: orders 0..40 must equal
the exp41 landed chain byte-for-byte (itself pinned to the 29b5737 base
blob 8c9411fa... for orders 0..38), and order 41 must be exactly the
frozen idempotence guard. Single variable: the walk's register call gains
an oid_number==OID_AUTO guard; zero new stores, exp41 S9/S10 cursor bytes
untouched.

Provenance closure is the defect this contract was written for: build
49170641775 failed plan-only because the exp42 manifest inherited the
exp41 source_provenance pair (41-entry chain vs 42-entry manifest,
run_native_build.py fail-closed). test_provenance_closure reds whenever
the pair drifts apart again.

Two tiers, same shape as tests/test_y35a_exp41_variant_contract.py:
  - small tests: parse checked-in files only; chain identity, guard shape
    read from patch bytes, provenance closure, PENDING discipline
    (device_run_allowed false everywhere), and the workflow/allowlist
    wiring that admits the variant into CI.
  - composition tests (pinned XNU tree required, XNU_PINNED_SOURCE):
    apply orders 0..40 and compare the seven watched files against the
    exp40 frozen applied sha table (orders 40/41 touch neither of them),
    then apply order 41 and check the guard wraps the register call in
    bsd/hfs/hfs_vfsutils.c while the exp41 SR stores stay present.

Red controls: a mutated order-41 sha, a provenance pair pointing back at
exp41, a deleted guard condition, an exp41 kernel prefix copied into this
variant, or a missing wiring entry must each turn the corresponding
assertion red.
"""
import hashlib
import json
import os
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
MANIFEST = ROOT / "ci/native-build-manifest.r208-exp42-v1.json"
PROVENANCE = ROOT / "ci/native-source-provenance.r208-exp42-v1.json"
GUARD = ROOT / "patches/xnu/native-y35a-sysctl-idempotent-v1.patch"
DESIGN = ROOT / "evidence/device-runs/Y35A-EXP-20261214-42/DESIGN.md"
BASELINE_PAGE = ROOT / "evidence/device-runs/Y35A-EXP-20261214-42/captures/probe1-page.bin"
EXP41_MANIFEST = ROOT / "ci/native-build-manifest.r208-exp41-v1.json"

MANIFEST_REL = "ci/native-build-manifest.r208-exp42-v1.json"
PROVENANCE_REL = "ci/native-source-provenance.r208-exp42-v1.json"
GUARD_REL = "patches/xnu/native-y35a-sysctl-idempotent-v1.patch"

BASE_MANIFEST_BLOB_SHA = "2396245d8c38971e3ebf972ffeecc1c5c4458a91812bac0d2f7c2e32744f1162"
ORDER40_SHA = "6b49ec7b1fd9eb3b3cc0abb9b30d85c4866f9b5c269c4bf556a5ecdb47e30939"
GUARD_SHA = "8bbba3e647421acb33e39a938c63f1f656e467f2f517246d9b7963352b612d1c"
BASELINE_SHA = "55c11b52d0854e505270d9b7519629b36c5e8a08ced82726b7c931b5f1ede218"
XNU_COMMIT = "494ffe1c29d37ca720c37328feb83069c9641b67"
FORBIDDEN_30B_PREFIX = "9d63edf8680cdc46"
FORBIDDEN_EXP40_PREFIX = "6e4dc340cd2e8f48"
FORBIDDEN_EXP41_PREFIX = "468a4f48f01ea4e2"

# Frozen seven-file applied-sha table (exp40 contract second column):
# orders 40/41 touch bsd/hfs/hfs_vfsutils.c and bsd/kern/kern_newsysctl.c
# only, so the exp40 applied state must survive.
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


def fsha(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def git_head_blob(rel):
    r = subprocess.run(["git", "-C", str(ROOT), "show", "HEAD:" + rel],
                       capture_output=True)
    return r.stdout if r.returncode == 0 else None


MAN = json.loads(MANIFEST.read_text())
PROV = json.loads(PROVENANCE.read_text())
MAN41 = json.loads(EXP41_MANIFEST.read_text())


class VariantIdentityContract(unittest.TestCase):
    def test_chain_orders_contiguous_0_41(self):
        """42 entries, orders 0..41; deleting or reordering any entry reds."""
        self.assertEqual([e["order"] for e in MAN["patches"]], list(range(42)))

    def test_base_chain_equals_landed_exp41_chain(self):
        """Orders 0..40 must equal the exp41 landed chain byte-for-byte."""
        self.assertEqual(MAN["patches"][:41], MAN41["patches"])

    def test_base_chain_patch_files_match_pins(self):
        """Every base-chain patch file on disk must hash to its pinned sha."""
        for e in MAN["patches"][:41]:
            self.assertEqual(fsha(ROOT / e["path"]), e["sha256"],
                             "base chain drift at order %d: %s"
                             % (e["order"], e["path"]))

    def test_order41_is_frozen_guard(self):
        """Order 41 path/sha must be the frozen idempotence guard."""
        e = MAN["patches"][41]
        self.assertEqual(e["path"], GUARD_REL)
        self.assertEqual(e["sha256"], GUARD_SHA)
        self.assertEqual(fsha(GUARD), GUARD_SHA)
        self.assertEqual(PROV["exp42_experiment"]["order41_entry"], e)

    def test_no_miniamfi_swap_in_chain(self):
        paths = [e["path"] for e in MAN["patches"]]
        self.assertFalse(any("miniamfi" in p or "hakios" in p for p in paths))
        self.assertEqual(MAN["patches"][6]["path"],
                         "patches/xnu/native-y35a-phase-a-amfi-pid1.patch")

    def test_provenance_closure(self):
        """manifest.source_provenance pair must point at the landed exp42
        provenance whose sha matches; inheriting the exp41 pair reds (the
        build-49170641775 defect). Self-reference stays the zero sentinel."""
        self.assertEqual(MAN["source_provenance"], PROVENANCE_REL)
        self.assertEqual(MAN["source_provenance_sha256"], fsha(PROVENANCE))
        self.assertEqual(PROV["source_provenance_sha256"], "0" * 64)

    def test_manifest_prov_patch_tables_equal(self):
        self.assertEqual(MAN["patches"], PROV["patches"])

    def test_provenance_base_pin_is_exp41_landed_blob(self):
        e = PROV["exp42_experiment"]
        self.assertEqual(e["base_manifest_path"],
                         "ci/native-build-manifest.r208-exp41-v1.json")
        self.assertEqual(e["base_manifest_blob_sha256"], BASE_MANIFEST_BLOB_SHA)
        head = git_head_blob("ci/native-build-manifest.r208-exp41-v1.json")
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
        self.assertFalse(MAN["exp42_experiment"]["device_run_allowed"])
        self.assertFalse(PROV["exp42_experiment"]["device_run_allowed"])
        self.assertFalse(PROV["build_policy"]["device_run_allowed"])
        self.assertFalse(MAN["phase_a_amfi"]["device_run_allowed"])

    def test_no_forbidden_kernel_prefix_anywhere(self):
        """Copying the 30B/exp40/exp41 kernel prefix into this variant reds:
        exp42 builds a new kernel, its prefix must be backfilled from CI."""
        for path in (MANIFEST, PROVENANCE):
            text = path.read_text()
            self.assertNotIn(FORBIDDEN_30B_PREFIX, text)
            self.assertNotIn(FORBIDDEN_EXP40_PREFIX, text)
            self.assertNotIn(FORBIDDEN_EXP41_PREFIX, text)

    def test_baseline_page_is_exp42_measured_single_entry(self):
        """baseline_allowed must be the pre-4 measured staging page."""
        self.assertEqual(fsha(BASELINE_PAGE), BASELINE_SHA)
        self.assertEqual(BASELINE_PAGE.stat().st_size, 69632)
        self.assertEqual(MAN["exp42_experiment"]["baseline_allowed_measured"],
                         BASELINE_SHA)
        self.assertEqual(PROV["exp42_experiment"]["baseline_allowed_measured"],
                         BASELINE_SHA)

    def test_landed_variant_not_draft(self):
        self.assertNotIn("exp42_draft", MAN)
        self.assertNotIn("exp42_draft", PROV)
        self.assertNotIn("exp41_experiment", MAN)
        self.assertNotIn("exp41_experiment", PROV)
        self.assertEqual(PROV["exp42_experiment"]["status"],
                         "landed-experiment-variant")
        self.assertNotIn("draft", MAN["kind"])

    def test_single_variable_and_hack_registry_carried(self):
        for key in ("single_variable", "hack_registry", "design_doc"):
            self.assertIn(key, MAN["exp42_experiment"])
        self.assertEqual(PROV["exp42_experiment"]["single_variable"],
                         MAN["exp42_experiment"]["single_variable"])
        self.assertEqual(PROV["exp42_experiment"]["hack_registry"],
                         MAN["exp42_experiment"]["hack_registry"])
        self.assertTrue(any("Y35A-SR-IDEM" in h
                            for h in MAN["exp42_experiment"]["hack_registry"]))

    def test_design_reference_lands(self):
        self.assertEqual(MAN["exp42_experiment"]["design_doc"],
                         "evidence/device-runs/Y35A-EXP-20261214-42/DESIGN.md")
        self.assertEqual(PROV["exp42_experiment"]["design_path"],
                         "evidence/device-runs/Y35A-EXP-20261214-42/DESIGN.md")
        self.assertTrue(DESIGN.is_file())
        self.assertIn("预注册", DESIGN.read_text())


class GuardShapeContract(unittest.TestCase):
    def test_guard_shape(self):
        """1069 bytes / 1 hunk / 1 file; drift reds."""
        raw = GUARD.read_bytes()
        self.assertEqual(len(raw), 1069)
        self.assertEqual(sum(1 for l in raw.splitlines()
                             if l.startswith(b"@@")), 1)
        files = [l for l in raw.splitlines() if l.startswith(b"+++ b/")]
        self.assertEqual(files, [b"+++ b/bsd/hfs/hfs_vfsutils.c"])

    def test_guard_wraps_register_call_only(self):
        """The single removed line is the bare register call; the added
        code re-issues it inside an oid_number==OID_AUTO guard."""
        lines = GUARD.read_text().splitlines()
        removed = [l for l in lines
                   if l.startswith("-") and not l.startswith("---")]
        self.assertEqual(removed, ["-\t\tsysctl_register_oid(e->oid);"])
        added = [l for l in lines
                 if l.startswith("+") and not l.startswith("+++")]
        self.assertIn("+\t\tif (e->oid->oid_number == OID_AUTO) {", added)
        self.assertIn("+\t\t\tsysctl_register_oid(e->oid);", added)
        self.assertIn("+\t\t}", added)
        gi = next(i for i, l in enumerate(lines)
                  if l == "+\t\tif (e->oid->oid_number == OID_AUTO) {")
        ci = next(i for i, l in enumerate(lines)
                  if l == "+\t\t\tsysctl_register_oid(e->oid);")
        bi = next(i for i, l in enumerate(lines) if l == "+\t\t}")
        self.assertLess(gi, ci)
        self.assertLess(ci, bi)

    def test_no_instrument_bytes_touched(self):
        """Zero added/removed lines may carry Y35A_SR_SLOT or Y35A_MR_SLOT:
        exp41 S9/S10 cursors stay byte-identical (single-variable rule)."""
        changed = [l for l in GUARD.read_text().splitlines()
                   if (l.startswith("+") or l.startswith("-"))
                   and not l.startswith(("+++", "---"))]
        self.assertFalse(any("Y35A_SR_SLOT(" in l or "Y35A_MR_SLOT(" in l
                             for l in changed))

    def test_hack_comment_present(self):
        self.assertIn("Y35A-SR-IDEM (exp42, order 41)", GUARD.read_text())


class WiringContract(unittest.TestCase):
    def test_validation_pytest_list_includes_this_gate(self):
        wf = (ROOT / ".github/workflows/unixnu-validation.yml").read_text()
        self.assertIn("tests/test_y35a_exp42_variant_contract.py", wf)

    def test_r208_workflow_paths_cover_variant(self):
        wf = (ROOT / ".github/workflows/r208-tf-validation.yml").read_text()
        for rel in (MANIFEST_REL, PROVENANCE_REL, GUARD_REL):
            self.assertEqual(wf.count("'%s'" % rel), 2,
                             "push+pull_request paths must both list %s" % rel)

    def test_package_workflow_paths_cover_variant(self):
        wf = (ROOT / ".github/workflows/y35a-ci-package.yml").read_text()
        for rel in (MANIFEST_REL, PROVENANCE_REL, GUARD_REL,
                    "tests/test_y35a_exp42_variant_contract.py"):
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
        for rel in (MANIFEST_REL, PROVENANCE_REL, GUARD_REL):
            self.assertIn(rel, mod.PACKAGE_SOURCE_FILES)

    def test_gate_inputs_registration(self):
        text = (ROOT / "tests/test_y35a_workflow_path_coverage.py").read_text()
        self.assertIn('"tests/test_y35a_exp42_variant_contract.py": (', text)


class CompositionContract(unittest.TestCase):
    """Apply the exp42 chain onto the pinned XNU tree (local accel tier)."""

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
        for rel in SEVEN_FILE_APPLIED_SHAS:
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

    def test_exp40_applied_state_survives_order41(self):
        with tempfile.TemporaryDirectory() as tmp:
            tree = self._compose(tmp, 41)
            for rel, applied in SEVEN_FILE_APPLIED_SHAS.items():
                self.assertEqual(fsha(tree / rel), applied, rel)

    def test_order41_guard_present_and_sr_stores_survive(self):
        with tempfile.TemporaryDirectory() as tmp:
            tree = self._compose(tmp, 41)
            vfs = (tree / "bsd/hfs/hfs_vfsutils.c").read_text()
            kern = (tree / "bsd/kern/kern_newsysctl.c").read_text()
            self.assertIn("if (e->oid->oid_number == OID_AUTO) {", vfs)
            self.assertIn("Y35A_SR_SLOT(0xCE, y35a_sr_i)", vfs)
            self.assertIn("Y35A_SR_SLOT(0xCF,", vfs)
            for stage in (1, 2, 3, 4, 5):
                self.assertIn("Y35A_SR_SLOT(0xD0, %d)" % stage, kern)
            self.assertEqual(kern.count("Y35A_SR_SLOT(0xD1,"), 2)


if __name__ == "__main__":
    unittest.main(verbosity=2)