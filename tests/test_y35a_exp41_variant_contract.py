#!/usr/bin/env python3
"""exp41 experiment variant contract (order-40 sysctl-register probe).

Locks the landed exp41 manifest/provenance variant pair and the frozen
order-40 observation patch against the exp40 chain: orders 0..39 must
equal the exp40 landed chain byte-for-byte (itself pinned to the 29b5737
base blob 8c9411fa... for orders 0..38), and order 40 must be exactly the
frozen sysctl-register probe. Single variable: stores only, no control
flow, no new global symbols, no existing macro bytes touched.

Two tiers, same shape as tests/test_y35a_exp40_variant_contract.py:
  - small tests: parse checked-in files only; chain identity, probe shape
    and slot-write ordering read from patch bytes, provenance closure,
    PENDING discipline (device_run_allowed false everywhere), and the
    workflow/allowlist wiring that admits the variant into CI.
  - composition tests (pinned XNU tree required, XNU_PINNED_SOURCE):
    apply orders 0..39 and compare the seven watched files against the
    exp40 frozen applied sha table (order 40 touches neither of them),
    then apply order 40 and check the two probe host files carry the
    Y35A_SR_SLOT stores while the seven watched files stay unchanged.

Red controls: a mutated order-40 sha, a reordering of the 0xD0 stage
stores, a miniamfi swap mixed into the chain, an exp40 kernel prefix
copied into this variant, or a missing wiring entry must each turn the
corresponding assertion red.
"""
import hashlib
import json
import os
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
MANIFEST = ROOT / "ci/native-build-manifest.r208-exp41-v1.json"
PROVENANCE = ROOT / "ci/native-source-provenance.r208-exp41-v1.json"
PROBE = ROOT / "patches/xnu/native-y35a-sysctl-register-probe-v1.patch"
DESIGN = ROOT / "evidence/device-runs/Y35A-EXP-20261213-41/DESIGN.md"
BASELINE_PAGE = ROOT / "evidence/device-runs/Y35A-EXP-20261210-31/captures/candidate-page.bin"

MANIFEST_REL = "ci/native-build-manifest.r208-exp41-v1.json"
PROVENANCE_REL = "ci/native-source-provenance.r208-exp41-v1.json"
PROBE_REL = "patches/xnu/native-y35a-sysctl-register-probe-v1.patch"

PIN_HEAD = "29b5737073866b1f39e900a9b95046b3dff30ab5"
BASE_MANIFEST_BLOB_SHA = "8c9411face6119e7e78bc25e1c062e33a9d5929f640e679c65d77a3c6c7449a5"
ORDER39_SHA = "e3c142d3eb0c83f6fa55273171b1962a9c7c1300d53c898c7116b14a5dc03413"
PROBE_SHA = "6b49ec7b1fd9eb3b3cc0abb9b30d85c4866f9b5c269c4bf556a5ecdb47e30939"
BASELINE_SHA = "526471c47decd36e2a81750f10d0b5c8f64083411e800273580afdb33c98fcbf"
XNU_COMMIT = "494ffe1c29d37ca720c37328feb83069c9641b67"
FORBIDDEN_30B_PREFIX = "9d63edf8680cdc46"
FORBIDDEN_EXP40_PREFIX = "6e4dc340cd2e8f48"

# Frozen (order, path, sha256) tuples of the 29b5737 base manifest blob,
# identical to tests/test_y35a_exp40_variant_contract.py FROZEN_BASE_CHAIN.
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
ORDER39_ENTRY = (39, "patches/xnu/native-y35a-mountroot-path-probe-v2.patch",
                 ORDER39_SHA)

# Frozen seven-file applied-sha table (second column of the exp40 contract
# SEVEN_FILE_SHAS): order 40 touches bsd/hfs/hfs_vfsutils.c and
# bsd/kern/kern_newsysctl.c only, so the exp40 applied state must survive.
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


class VariantIdentityContract(unittest.TestCase):
    def test_chain_orders_contiguous_0_40(self):
        """41 entries, orders 0..40; deleting or reordering any entry reds."""
        self.assertEqual([e["order"] for e in MAN["patches"]], list(range(41)))

    def test_base_chain_equals_frozen_exp40_chain(self):
        """Orders 0..39 must equal the exp40 landed chain byte-for-byte:
        orders 0..38 the frozen 29b5737 tuples, order 39 the v2 probe."""
        got = tuple((e["order"], e["path"], e["sha256"])
                    for e in MAN["patches"][:40])
        self.assertEqual(got, FROZEN_BASE_CHAIN + (ORDER39_ENTRY,))

    def test_base_chain_patch_files_match_pins(self):
        """Every base-chain patch file on disk must hash to its pinned sha."""
        for order, rel, want in FROZEN_BASE_CHAIN + (ORDER39_ENTRY,):
            self.assertEqual(fsha(ROOT / rel), want,
                             "base chain drift at order %d: %s" % (order, rel))

    def test_order40_is_frozen_probe(self):
        """Order 40 path/sha must be the frozen sysctl-register probe."""
        e = MAN["patches"][40]
        self.assertEqual(e["path"], PROBE_REL)
        self.assertEqual(e["sha256"], PROBE_SHA)
        self.assertEqual(fsha(PROBE), PROBE_SHA)
        self.assertEqual(MAN["exp41_experiment"]["order40_entry"]["sha256"],
                         PROBE_SHA)

    def test_no_miniamfi_swap_in_chain(self):
        """The exp41 chain must not carry the order-39 miniamfi swap files."""
        paths = [e["path"] for e in MAN["patches"]]
        self.assertFalse(any("miniamfi" in p or "hakios" in p for p in paths))
        self.assertEqual(MAN["patches"][6]["path"],
                         "patches/xnu/native-y35a-phase-a-amfi-pid1.patch")

    def test_provenance_closure(self):
        """manifest.source_provenance_sha256 == landed provenance file sha;
        provenance self-reference stays the zero sentinel."""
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
        self.assertFalse(MAN["exp41_experiment"]["device_run_allowed"])
        self.assertFalse(PROV["build_policy"]["device_run_allowed"])
        self.assertFalse(MAN["phase_a_amfi"]["device_run_allowed"])

    def test_no_forbidden_kernel_prefix_anywhere(self):
        """Copying the 30B or exp40 kernel prefix into this variant reds:
        exp41 builds a new kernel, its prefix must be backfilled from CI."""
        for path in (MANIFEST, PROVENANCE):
            text = path.read_text()
            self.assertNotIn(FORBIDDEN_30B_PREFIX, text)
            self.assertNotIn(FORBIDDEN_EXP40_PREFIX, text)

    def test_baseline_page_is_exp31_single_entry(self):
        self.assertEqual(fsha(BASELINE_PAGE), BASELINE_SHA)
        self.assertEqual(BASELINE_PAGE.stat().st_size, 69632)

    def test_landed_variant_not_draft(self):
        self.assertNotIn("exp41_draft", MAN)
        self.assertNotIn("exp41_draft", PROV)
        self.assertNotIn("exp40_experiment", MAN)
        self.assertEqual(MAN["exp41_experiment"]["status"],
                         "landed-experiment-variant")
        self.assertEqual(PROV["exp41_experiment"], MAN["exp41_experiment"])
        self.assertNotIn("draft", MAN["kind"])

    def test_design_reference_lands(self):
        """The variant must point at the landed pre-registered DESIGN."""
        self.assertEqual(MAN["exp41_experiment"]["design_path"],
                         "evidence/device-runs/Y35A-EXP-20261213-41/DESIGN.md")
        self.assertTrue(DESIGN.is_file())
        self.assertIn("预注册判读表", DESIGN.read_text())


class ProbeShapeContract(unittest.TestCase):
    def test_probe_shape(self):
        """3611 bytes / 114 lines / 6 hunks / 2 files; drift reds."""
        raw = PROBE.read_bytes()
        self.assertEqual(len(raw), 3611)
        self.assertEqual(raw.count(b"\n"), 114)
        self.assertEqual(sum(1 for l in raw.splitlines()
                             if l.startswith(b"@@")), 6)
        files = [l for l in raw.splitlines() if l.startswith(b"+++ b/")]
        self.assertEqual(files, [b"+++ b/bsd/hfs/hfs_vfsutils.c",
                                 b"+++ b/bsd/kern/kern_newsysctl.c"])

    def test_sr_macro_independent_and_guarded(self):
        """Two independent Y35A_SR_SLOT definitions (one per host file),
        gPanicBase==0 zero-access guard, A53-and-not-16K compile guard,
        dsb sy after the store; no existing macro byte touched."""
        text = PROBE.read_text()
        self.assertEqual(text.count("#define Y35A_SR_SLOT(v, value) do { \\"), 2)
        self.assertEqual(text.count("if (gPanicBase != 0) { \\"), 2)
        self.assertEqual(
            text.count("#if defined(XNU_Y35A_A53) && XNU_Y35A_A53 "
                       "&& !defined(__ARM_16K_PG__)"), 2)
        self.assertEqual(text.count('__asm__ volatile("dsb sy" ::: "memory")'), 2)
        # The HACK comment names the order-39 macro as the store-form
        # reference; what must stay untouched is any MR_SLOT call site.
        mr_calls = [l for l in text.splitlines()
                    if (l.startswith("+") or l.startswith("-"))
                    and "Y35A_MR_SLOT(" in l]
        self.assertEqual(mr_calls, [], "no existing macro call may change")
        removed = [l for l in text.splitlines()
                   if l.startswith("-") and not l.startswith("---")]
        self.assertEqual(removed, [], "stores-only patch must delete no line")

    def test_ce_walk_cursor_and_return_mark_order(self):
        """0xCE index store before the register call, high-bit return mark
        after it; 0xCF oid pointer between them (S9 semantics)."""
        lines = PROBE.read_text().splitlines()
        idx = next(i for i, l in enumerate(lines)
                   if l.startswith("+") and "Y35A_SR_SLOT(0xCE, y35a_sr_i)" in l)
        ptr = next(i for i, l in enumerate(lines)
                   if l.startswith("+") and "Y35A_SR_SLOT(0xCF," in l)
        call = next(i for i, l in enumerate(lines)
                    if "sysctl_register_oid(e->oid);" in l and i > idx)
        ret = next(i for i, l in enumerate(lines)
                   if l.startswith("+")
                   and "Y35A_SR_SLOT(0xCE, 0x8000000000000000ULL | y35a_sr_i)" in l)
        self.assertLess(idx, ptr)
        self.assertLess(ptr, call)
        self.assertLess(call, ret)

    def test_d0_five_stage_cursor_ascending(self):
        """0xD0 stores 1..5 in ascending source order: entry, lock, numbering,
        insert, unlock; any reordering reds (stage granularity is the
        adjudication axis, DESIGN pre-registered table)."""
        added = [l for l in PROBE.read_text().splitlines()
                 if l.startswith("+") and "Y35A_SR_SLOT(0xD0," in l]
        stages = [int(l.split("Y35A_SR_SLOT(0xD0,")[1].split(")")[0].strip())
                  for l in added]
        self.assertEqual(stages, [1, 2, 3, 4, 5])

    def test_d1_two_writes_entry_and_resolved(self):
        """0xD1 written twice: new_oidp at entry, resolved oidp after unlock."""
        lines = PROBE.read_text().splitlines()
        writes = [i for i, l in enumerate(lines)
                  if l.startswith("+") and "Y35A_SR_SLOT(0xD1," in l]
        self.assertEqual(len(writes), 2)
        self.assertIn("new_oidp", lines[writes[0]])
        self.assertIn("(uint64_t)(uintptr_t)oidp", lines[writes[1]])
        unlock = next(i for i, l in enumerate(lines)
                      if "lck_rw_unlock_exclusive(sysctl_geometry_lock);" in l)
        self.assertLess(writes[0], unlock)
        self.assertLess(unlock, writes[1])


class WiringContract(unittest.TestCase):
    def test_validation_pytest_list_includes_this_gate(self):
        wf = (ROOT / ".github/workflows/unixnu-validation.yml").read_text()
        self.assertIn("tests/test_y35a_exp41_variant_contract.py", wf)

    def test_r208_workflow_paths_cover_variant(self):
        wf = (ROOT / ".github/workflows/r208-tf-validation.yml").read_text()
        for rel in (MANIFEST_REL, PROVENANCE_REL, PROBE_REL):
            self.assertEqual(wf.count("'%s'" % rel), 2,
                             "push+pull_request paths must both list %s" % rel)

    def test_package_workflow_paths_cover_variant(self):
        wf = (ROOT / ".github/workflows/y35a-ci-package.yml").read_text()
        for rel in (MANIFEST_REL, PROVENANCE_REL, PROBE_REL,
                    "tests/test_y35a_exp41_variant_contract.py"):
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
        self.assertIn('"tests/test_y35a_exp41_variant_contract.py": (', text)


class CompositionContract(unittest.TestCase):
    """Apply the exp41 chain onto the pinned XNU tree (local accel tier)."""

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

    def test_exp40_applied_state_survives_order40(self):
        with tempfile.TemporaryDirectory() as tmp:
            tree = self._compose(tmp, 40)
            for rel, applied in SEVEN_FILE_APPLIED_SHAS.items():
                self.assertEqual(fsha(tree / rel), applied, rel)

    def test_order40_hosts_carry_sr_stores(self):
        with tempfile.TemporaryDirectory() as tmp:
            tree = self._compose(tmp, 40)
            vfs = (tree / "bsd/hfs/hfs_vfsutils.c").read_text()
            kern = (tree / "bsd/kern/kern_newsysctl.c").read_text()
            self.assertIn("Y35A_SR_SLOT(0xCE, y35a_sr_i)", vfs)
            self.assertIn("Y35A_SR_SLOT(0xCF,", vfs)
            for stage in (1, 2, 3, 4, 5):
                self.assertIn("Y35A_SR_SLOT(0xD0, %d)" % stage, kern)
            self.assertEqual(kern.count("Y35A_SR_SLOT(0xD1,"), 2)


if __name__ == "__main__":
    unittest.main(verbosity=2)