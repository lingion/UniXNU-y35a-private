#!/usr/bin/env python3
"""exp40 experiment variant contract (order-40 mountroot path probe).

Locks the landed exp40 manifest/provenance variant pair and the frozen
probe patch against the 29b5737 base chain (blob sha 8c9411fa..., NOT a
commit id). The base chain tuples are embedded below because CI checkouts
are shallow; the pin discipline stays "git blob at 29b5737", frozen once
from `git show 29b5737:ci/native-build-manifest.r208-fallback-v3.json`.

Two tiers, same shape as tests/test_y35a_exp30b_instrumentation.py:
  - small tests: parse checked-in files only; chain identity, probe shape
    and slot-write ordering read from patch bytes, provenance closure,
    PENDING discipline (device_run_allowed false everywhere), and the
    workflow/allowlist wiring that admits the variant into CI.
  - composition tests (pinned XNU tree required, XNU_PINNED_SOURCE):
    apply orders 0..38 and compare the seven touched files against the
    frozen base sha table, then apply order 39 and compare against the
    frozen applied sha table (v2 package hashes.json, mainline-replayed).

Red controls: a mutated chain sha, a miniamfi swap mixed into the chain,
a 30B prefix copied into this variant, or a missing wiring entry must
each turn the corresponding assertion red.
"""
import hashlib
import json
import os
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
MANIFEST = ROOT / "ci/native-build-manifest.r208-exp40-v1.json"
PROVENANCE = ROOT / "ci/native-source-provenance.r208-exp40-v1.json"
PROBE = ROOT / "patches/xnu/native-y35a-mountroot-path-probe-v2.patch"
BASELINE_PAGE = ROOT / "evidence/device-runs/Y35A-EXP-20261210-31/captures/candidate-page.bin"

MANIFEST_REL = "ci/native-build-manifest.r208-exp40-v1.json"
PROVENANCE_REL = "ci/native-source-provenance.r208-exp40-v1.json"
PROBE_REL = "patches/xnu/native-y35a-mountroot-path-probe-v2.patch"

PIN_HEAD = "29b5737073866b1f39e900a9b95046b3dff30ab5"
BASE_MANIFEST_BLOB_SHA = "8c9411face6119e7e78bc25e1c062e33a9d5929f640e679c65d77a3c6c7449a5"
PROBE_SHA = "e3c142d3eb0c83f6fa55273171b1962a9c7c1300d53c898c7116b14a5dc03413"
BASELINE_SHA = "526471c47decd36e2a81750f10d0b5c8f64083411e800273580afdb33c98fcbf"
XNU_COMMIT = "494ffe1c29d37ca720c37328feb83069c9641b67"
FORBIDDEN_30B_PREFIX = "9d63edf8680cdc46"

# Frozen (order, path, sha256) tuples of the 29b5737 base manifest blob.
FROZEN_BASE_CHAIN = (
    (0, "patches/arm-driver-4903/0003-kernel-personalities.patch",
     "5f89b26aa1c39c79306fa0fcb5e26109b963016487e76d494ffcfdca82ade033"),
    (1, "patches/arm-driver-4903/0005-qcom-sdcc-personality.patch",
     "9fac5ea8e9d090a73f974643201cb23d66ba646b2958db4726716a6409d1a8db"),
    (2, "patches/arm-driver-4903/0006-qcom-sdcard-personality.patch",
     "51a61655b607b10bb913da3b7d969a3e933fffeaad1ff0146cdfb0d2cc33e93d"),
    (3, "patches/xnu/local-availability.patch",
     "dd873642eaebf3df84bdff857a13c52764abbf01476bbba61cd6fb3b224a9ab0"),
    (4, "patches/xnu/native-y35a-tf-emmc-root-fallback-v3.patch",
     "01c105678d3c959a868bafb774cbded77bde3e5b01b31fd4f34db845e7a5cf25"),
    (5, "patches/xnu/native-y35a-prelink-abi-v1.patch",
     "558deb072e71a66501354e7d1bbfe1321e662ca081a12a0c0fe62cdc1eb69c41"),
    (6, "patches/xnu/native-y35a-phase-a-amfi-pid1.patch",
     "ca9856c120096d64fb100865961239d06f088e29231a93561b7faf264681c49b"),
    (7, "patches/xnu/native-y35a-apfs-preroot-provider-v2.patch",
     "10b945d63c650eb4051a9b128637c5307c8b8f146a0826ac9ce63bfc492b45d7"),
    (8, "patches/xnu/native-y35a-data-mount-v2.patch",
     "c77c0f66733a507c8f569f9a411919952aaa3a1292685344847ea30379bedfc8"),
    (9, "patches/xnu/native-y35a-nonapple-coldboot-v1.patch",
     "70c290657f41dc82a34fd9a7ee4f7f84b20fe801f67f4e2cb07c4013de8f5096"),
    (10, "patches/xnu/native-y35a-mmuon-witness-v1.patch",
     "1b0a9b11938f91870cb4764694c212edc534e4a7d7f3f6140957c2a875458f3b"),
    (11, "patches/xnu/native-y35a-arminit-ladder-v1.patch",
     "73fd7dfeeaeb3776067938e78aef96dcc65fdf7475b2b26215c1b9551c814b5b"),
    (12, "patches/xnu/native-y35a-console-tail-v1.patch",
     "86f9a744558e5105d8b921b4ff91851537a707a6a4354a5ab2938c0ceca331a7"),
    (13, "patches/xnu/native-y35a-el3-guard-v1.patch",
     "13b4bfdfc405260cdf233ab2633f25dc2186a0ba809f0a0d35d177769b0c683e"),
    (14, "patches/xnu/native-y35a-s2r-guard-v1.patch",
     "2139b5fdd17e1623686218b4e7a47d62578a8207f64e9b96ea7b283986bf973e"),
    (15, "patches/xnu/native-y35a-devsw-order-v1.patch",
     "c271efab9f72d933425fd9f5bee671fb40204685fa5ff07e387b89a30573eb5d"),
    (16, "patches/xnu/native-y35a-armdt-platform-builtin-v1.patch",
     "178f704211787ef0f57584d21bf4bf8e547cc34be5945aa2fd92fe3ac8b7b7d6"),
    (17, "patches/xnu/native-y35a-prng-fallback-v1.patch",
     "c98e5f5473b5cf10783dbd9bf627a40becb9c057ea1963f8d07b5a1742110cd9"),
    (18, "patches/xnu/native-y35a-post16-trace-v1.patch",
     "7cd2624e64a57d8b633f3553ee3e5234c74383885139c6759c8bc01bb34df197"),
    (19, "patches/xnu/native-y35a-commpage-trace-v1.patch",
     "5b4201ae769d9141a9931dd7e2e9d9991e6d853c5b34f0cc648e70e506fd4fd6"),
    (20, "patches/xnu/native-y35a-commpage-max-cpus-v2.patch",
     "68915f957c26da3368652c39d59ecdb99a0d4b2579e5fc1e7230a53cc24bb639"),
    (21, "patches/xnu/native-y35a-pthread-kpi-probe-v1.patch",
     "5f56789f09dda7f8e7460abdaec5e43a3bef07a94fd9443e87a6e7d4e9a70936"),
    (22, "patches/xnu/native-y35a-tfo-crypto-guard-v1.patch",
     "3af5d914932387caa12b46d6a9a68f1570ff737b9e83e248e6ae0629bf153647"),
    (23, "patches/xnu/native-y35a-bsd-milestone-probe-v1.patch",
     "5ebbb37e9c958d795b846de11963e41efe902611872e95ac3af435bc1de02277"),
    (24, "patches/xnu/native-y35a-root-mount-probe-v1.patch",
     "74e1f15ef65d575ef146f604adcb7dd25647ff02325020628ff4da3b44ba4469"),
    (25, "patches/xnu/native-y35a-giobsd-wait-bound-v1.patch",
     "907f5c0c679358f443a9397db7a87c3a5aed8808f3eb534b9dfc2d377788536f"),
    (26, "patches/xnu/native-y35a-giobsd-return-probe-v1.patch",
     "d1b9394d1f23a9de888ec9d44e5a7cc92a5182f3f92d8d475934fa3f7af3e09b"),
    (27, "patches/xnu/native-y35a-giobsd-wait-inner-probe-v1.patch",
     "66d5105d50e47c4c49194add64e00e79a2f661309649e47a9e4cbcf9098e3398"),
    (28, "patches/xnu/native-y35a-iolock-sleep-return-probe-v1.patch",
     "0fa886ca928474561d0a6e5154e86fd2c3ceaf701c16b238adead1cb822851f0"),
    (29, "patches/xnu/native-y35a-timer-wait-probe-v1.patch",
     "2fab0d4aa4cfe248e6d20ad39ab1171681085236be63846c3dc49a0f0f2d7372"),
    (30, "patches/xnu/native-y35a-armcpu-gic-v1.patch",
     "65be074ef72c650c0ff62755b7314249df64ea26ec8c3337f8bf7ce74db0a69b"),
    (31, "patches/xnu/native-y35a-armcpu-init-probe-v1.patch",
     "18a4270ade9db53c755555834b288b044e93ca31992d72b7e0f701bed6c6f918"),
    (32, "patches/xnu/native-y35a-armcpu-exp27-irq-probe-v1.patch",
     "01d94f6e4fb05bd710bb127de17510bd4e2e1f56ba0b7e95494671f716f33e7a"),
    (33, "patches/xnu/native-y35a-armcpu-gicv2-phys-timer-v1.patch",
     "823d39cbea6735a3901b78d48566e6c0a22b058325f9681da8be8c1e91f20a43"),
    (34, "patches/xnu/native-y35a-corecrypto-digest-fallback-v1.patch",
     "4ee48876d3e24e968edcd318bb725585530e90f9ba3c2218b23cffc6f052a1d9"),
    (35, "patches/xnu/native-y35a-exp30-instrumentation-v1.patch",
     "2ca1e726d9fd42abed79ec21ae7a396d79f3ab4dbc5dba5bc330549d734cad41"),
    (36, "patches/xnu/native-y35a-minicrypto-v1.patch",
     "85804045fa59a73d42c3a93ffaa63c5dd77318a50b8ef5f4512bd770894eab01"),
    (37, "patches/xnu/native-y35a-hfs-root-v1.patch",
     "bdff16f95f20924adf0877320e6742871d6220a7f9a6da27dccd113525aa5822"),
    (38, "patches/xnu/native-y35a-exp30b-instrumentation-v1.patch",
     "6f2757a7e8810e00ed31fa253629cb1565d08334cca0f70cc6b25124b3ee1d4b"),
)

# Frozen seven-file double-sha table from the v2 package hashes.json
# (round-mountroot-order40-s7-20261212-1725, mainline-replayed 18:19).
SEVEN_FILE_SHAS = {
    "bsd/dev/memdev.c": (
        "c885f67529952e321f346158d7e0c95336c780b7d7e3101cc288b13d5fd067b5",
        "f07608a2e660d9bd470c7f094b870857be94939c84b71369fd0320c6b0378ce2"),
    "bsd/hfs/hfs_vfsops.c": (
        "1349e5a9bb6b4a00f409506dafd0b07570233e4d6430b6bf710605a68e92bc2b",
        "fdfc1a4b55452de33f8c56eb37d3f56e0cfad46297eeb99ea9f650b3c2a2bd04"),
    "bsd/hfs/y35a_hfs_glue.c": (
        "f63be2560dd4b542f19d1c4c6c0306091f35a4769af926ae0f56c84ca392328a",
        "06e165b5c65449d2d3b49dc38bfee9d1183c1725542fe223ca051cd3218ea07b"),
    "bsd/kern/bsd_init.c": (
        "f661b940cddd2c46509c7196162ea2342b80b720b43b66380a49b7cba929d653",
        "f661b940cddd2c46509c7196162ea2342b80b720b43b66380a49b7cba929d653"),
    "bsd/miscfs/specfs/spec_vnops.c": (
        "8f47f0a6aa742f1d0d69e3061449e7eff03b5fffeb3a5b2fedc48e028d62f55d",
        "3a61faf25386db1ad2bde27998acc0874c9bba37d771e7759c0e0bcd069fe627"),
    "bsd/vfs/vfs_bio.c": (
        "3244aab1f83cb97759ce3154b96ccfd2405872ffc3b8ea9bec61d245634afc4c",
        "6cb44cf1c3941f1a6c1928fba3b4bde85ff78fef2020212b771fcf96d03264f8"),
    "bsd/vfs/vfs_subr.c": (
        "fa30f6a9cc3c83da886e10a90d830b12c9d344ff72dc18c42b62726d3ca53a0e",
        "c1c8d99e73362fe7d2d9034d9d160004d56e0dfaee9b5c1fb54a3d30a747926c"),
}


def fsha(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def git_head_blob(rel):
    r = subprocess.run(["git", "-C", str(ROOT), "show", "HEAD:" + rel],
                       capture_output=True)
    return r.stdout if r.returncode == 0 else None


MAN = json.loads(MANIFEST.read_text())
PROV = json.loads(PROVENANCE.read_text())


class VariantIdentityContract(unittest.TestCase):
    def test_chain_orders_contiguous_0_39(self):
        """40 entries, orders 0..39; deleting or reordering any entry reds."""
        self.assertEqual([e["order"] for e in MAN["patches"]], list(range(40)))

    def test_base_chain_equals_frozen_29b5737_tuples(self):
        """Orders 0..38 must equal the frozen base blob tuples byte-for-byte."""
        got = tuple((e["order"], e["path"], e["sha256"])
                    for e in MAN["patches"][:39])
        self.assertEqual(got, FROZEN_BASE_CHAIN)

    def test_base_chain_patch_files_match_pins(self):
        """Every base-chain patch file on disk must hash to its pinned sha."""
        for order, rel, want in FROZEN_BASE_CHAIN:
            self.assertEqual(fsha(ROOT / rel), want,
                             "base chain drift at order %d: %s" % (order, rel))

    def test_order39_is_frozen_probe(self):
        """Order 39 path/sha must be the frozen v2 probe; a miniamfi swap reds."""
        e = MAN["patches"][39]
        self.assertEqual(e["path"], PROBE_REL)
        self.assertEqual(e["sha256"], PROBE_SHA)
        self.assertEqual(fsha(PROBE), PROBE_SHA)

    def test_no_miniamfi_swap_in_chain(self):
        """The exp40 chain must not carry the order-39 miniamfi swap files."""
        paths = [e["path"] for e in MAN["patches"]]
        self.assertFalse(any("miniamfi" in p or "hakios" in p for p in paths))
        self.assertEqual(MAN["patches"][6]["path"],
                         "patches/xnu/native-y35a-phase-a-amfi-pid1.patch")

    def test_provenance_closure(self):
        """manifest.source_provenance_sha256 == landed provenance file sha;
        provenance self-reference stays the zero sentinel (exp30b precedent)."""
        self.assertEqual(MAN["source_provenance"], PROVENANCE_REL)
        self.assertEqual(MAN["source_provenance_sha256"], fsha(PROVENANCE))
        self.assertEqual(PROV["source_provenance_sha256"], "0" * 64)

    def test_manifest_prov_patch_tables_equal(self):
        self.assertEqual(MAN["patches"], PROV["patches"])

    def test_static_verifier_pin_is_head_blob(self):
        """Pin must equal the HEAD blob of the verifier, not a stale pin."""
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
        self.assertFalse(MAN["exp40_experiment"]["device_run_allowed"])
        self.assertFalse(PROV["build_policy"]["device_run_allowed"])
        self.assertFalse(MAN["phase_a_amfi"]["device_run_allowed"])

    def test_no_30b_prefix_anywhere(self):
        """Copying the 30B kernel prefix into this variant must red."""
        for path in (MANIFEST, PROVENANCE):
            self.assertNotIn(FORBIDDEN_30B_PREFIX, path.read_text())

    def test_baseline_page_is_exp31_single_entry(self):
        self.assertEqual(fsha(BASELINE_PAGE), BASELINE_SHA)
        self.assertEqual(BASELINE_PAGE.stat().st_size, 69632)

    def test_landed_variant_not_draft(self):
        self.assertNotIn("exp40_draft", MAN)
        self.assertNotIn("exp40_draft", PROV)
        self.assertEqual(MAN["exp40_experiment"]["status"],
                         "landed-experiment-variant")
        self.assertEqual(PROV["exp40_experiment"], MAN["exp40_experiment"])
        self.assertNotIn("draft", MAN["kind"])


class ProbeShapeContract(unittest.TestCase):
    def test_probe_shape(self):
        """450 lines / 16313 bytes / 29 hunks; regeneration drift reds."""
        raw = PROBE.read_bytes()
        self.assertEqual(len(raw), 16313)
        self.assertEqual(raw.count(b"\n"), 450)
        self.assertEqual(sum(1 for l in raw.splitlines()
                             if l.startswith(b"@@")), 29)

    def test_cc_ladder_ordering_in_patch_bytes(self):
        """0xCC stores 1,2,3 with store 2 before the HFS_FVH_WAIT flush call
        and store 3 after it (A1 adjudication); any reordering reds."""
        lines = PROBE.read_text(encoding="latin-1").splitlines()
        i1 = next(i for i, l in enumerate(lines) if "Y35A_MR_SLOT(0xCC, 1)" in l)
        i2 = next(i for i, l in enumerate(lines) if "Y35A_MR_SLOT(0xCC, 2)" in l)
        ifl = next(i for i, l in enumerate(lines)
                   if "hfs_flushvolumeheader(hfsmp, HFS_FVH_WAIT)" in l and i > i1)
        i3 = next(i for i, l in enumerate(lines) if "Y35A_MR_SLOT(0xCC, 3)" in l)
        self.assertLess(i1, i2)
        self.assertLess(i2, ifl)
        self.assertLess(ifl, i3)
        self.assertEqual(sum(1 for l in lines if "Y35A_MR_SLOT(0xCC," in l
                             and l.startswith("+")), 3)

    def test_ca_three_exits_same_form(self):
        """0xCA high-32 RMW added at three exits, identical modulo indent
        (A3 adjudication); the v1 single-exit form reds."""
        added = [l[1:].strip() for l in PROBE.read_text().splitlines()
                 if l.startswith("+") and "Y35A_MR_SLOT(0xCA," in l
                 and "0x100000000ULL" in l]
        self.assertEqual(len(added), 3)
        self.assertEqual(len(set(added)), 1)


class WiringContract(unittest.TestCase):
    def test_validation_pytest_list_includes_this_gate(self):
        wf = (ROOT / ".github/workflows/unixnu-validation.yml").read_text()
        self.assertIn("tests/test_y35a_exp40_variant_contract.py", wf)

    def test_r208_workflow_paths_cover_variant(self):
        wf = (ROOT / ".github/workflows/r208-tf-validation.yml").read_text()
        for rel in (MANIFEST_REL, PROVENANCE_REL, PROBE_REL):
            self.assertEqual(wf.count("'%s'" % rel), 2,
                             "push+pull_request paths must both list %s" % rel)

    def test_package_workflow_paths_cover_variant(self):
        wf = (ROOT / ".github/workflows/y35a-ci-package.yml").read_text()
        for rel in (MANIFEST_REL, PROVENANCE_REL, PROBE_REL,
                    "tests/test_y35a_exp40_variant_contract.py"):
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
        for rel in (MANIFEST_REL, PROVENANCE_REL, PROBE_REL):
            self.assertIn(rel, mod.PACKAGE_SOURCE_FILES)

    def test_gate_inputs_registration(self):
        text = (ROOT / "tests/test_y35a_workflow_path_coverage.py").read_text()
        self.assertIn('"tests/test_y35a_exp40_variant_contract.py": (', text)


class CompositionContract(unittest.TestCase):
    """Apply the exp40 chain onto the pinned XNU tree (local accel tier)."""

    @classmethod
    def setUpClass(cls):
        cls.xnu = Path(os.environ.get(
            "XNU_PINNED_SOURCE", "/Users/lingion_k/exp25-scratch/xnu"))
        # bsd/hfs is CREATED by the hfs-root patch (order 37), so the pin
        # probe must use a file that exists in the pristine pinned tree.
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
        # The seven watched files must be staged even when no earlier
        # patch touches them (memdev.c is first modified by order 39);
        # files the chain creates are absent from the pristine tree.
        for rel in SEVEN_FILE_SHAS:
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

    def test_base_chain_derives_seven_file_base_state(self):
        with tempfile.TemporaryDirectory() as tmp:
            tree = self._compose(tmp, 38)
            for rel, (base, _applied) in SEVEN_FILE_SHAS.items():
                self.assertEqual(fsha(tree / rel), base, rel)

    def test_full_chain_derives_seven_file_applied_state(self):
        with tempfile.TemporaryDirectory() as tmp:
            tree = self._compose(tmp, 39)
            for rel, (_base, applied) in SEVEN_FILE_SHAS.items():
                self.assertEqual(fsha(tree / rel), applied, rel)


if __name__ == "__main__":
    unittest.main(verbosity=2)