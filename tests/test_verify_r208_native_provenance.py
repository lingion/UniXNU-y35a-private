"""Native verifier provenance parameterization (exp-30b design rev6.9 §2,
run plan Rulings 2 item 4).

verify_r208_native_kernel.py used to read a fixed
ci/native-source-provenance.r208-fallback-v3.json and compare the staged
inputs/source-provenance.json copy against those fixed main-chain bytes.
run_native_build.py forwards the *selected* manifest's source_provenance to
the builder, which records it as inputs.source_provenance {path, sha256};
the exp-30b experiment chain carries its own provenance variant, so the
fixed fallback-v3 comparison is a deterministic ValueError for that build.

Contract locked here:
  - the expected in-repo provenance is resolved from this build's recorded
    inputs.source_provenance.path (the manifest.source_provenance forwarded
    by run_native_build.py), never from a hardcoded fallback-v3 filename;
  - containment is preserved: the recorded path (repo-relative as declared
    in the manifest, or absolute as resolved by the builder) must stay
    inside REPO_ROOT;
  - the staged-copy sha closure is preserved: staged copy == recorded input
    sha == resolved in-repo file bytes;
  - the content contracts (Phase-A bounded HACK scope, APFS pre-root v2,
    data mount v2) are preserved unchanged.

All fixtures are synthesized in tmp directories (minimal manifest /
provenance / staged tree); no dependency on unlanded ci/ variant files.
"""
from __future__ import annotations

import hashlib
import importlib.util
import json
from pathlib import Path
import tempfile
import unittest
from unittest import mock


ROOT = Path(__file__).resolve().parents[1]
SPEC = importlib.util.spec_from_file_location(
    "verify_r208_native_kernel_provenance", ROOT / "scripts/ci/verify_r208_native_kernel.py")
MODULE = importlib.util.module_from_spec(SPEC)
assert SPEC.loader is not None
SPEC.loader.exec_module(MODULE)

XNU_COMMIT = "494ffe1c29d37ca720c37328feb83069c9641b67"
VARIANT_PROVENANCE_REL = "ci/native-source-provenance.r208-exp30b-v1.json"
VARIANT_MANIFEST_REL = "ci/native-build-manifest.r208-exp30b-v1.json"
PIN_FLAGS = ["--y35a-a53", "--phase-a-amfi", "--y35a-storage-fallback"]


def fixture_sha(label: str) -> str:
    return hashlib.sha256(label.encode("utf-8")).hexdigest()


PHASE_PATCH = "patches/xnu/native-y35a-phase-a-amfi-pid1.patch"
APFS_PATCH = "patches/xnu/native-y35a-apfs-preroot-provider-v2.patch"
DATA_PATCH = "patches/xnu/native-y35a-data-mount-v2.patch"
FALLBACK_PATCH = "patches/xnu/native-y35a-tf-emmc-root-fallback-v3.patch"
OBS_PATCH = "patches/xnu/native-y35a-exp30b-instrumentation-v1.patch"

PHASE_CONTRACT = {
    "version": 1,
    "status": "phase-a-hack-source-bound",
    "patch": PHASE_PATCH,
    "patch_sha256": fixture_sha("phase-a-patch"),
    "policy_name": "AMFI",
    "allowed_request": 90,
    "allowed_pid": 1,
    "output_flags": 255,
    "other_requests": "ENOPOLICY",
    "vnode_signature_bypass": False,
    "trustcache_or_ppl_implementation": False,
    "original_amfi_kext_selected_for_prelink": False,
    "device_run_allowed": False,
}
APFS_CONTRACT = {
    "version": 2,
    "status": "source-bound-fail-closed-native-candidate",
    "patch": APFS_PATCH,
    "patch_sha256": fixture_sha("apfs-preroot-patch"),
    "required_boot_argument": "y35a-apfs-root=1",
    "failure_policy": "panic-before-root-selection",
    "required_symbols": [
        "_native_apfs_preroot_load_status",
        "_native_apfs_preroot_match_count",
        "_native_apfs_preroot_root_capable",
        "_native_apfs_preroot_required",
    ],
}
DATA_CONTRACT = {
    "version": 2,
    "status": "source-bound-native-candidate",
    "patch": DATA_PATCH,
    "patch_sha256": fixture_sha("data-mount-patch"),
    "resolver_symbol": "_native_y35a_resolve_apfs_volume",
    "mount_symbol": "_native_y35a_mount_data_before_launchd",
    "mountpoint": "/private/var",
    "failure_policy": "panic-before-launchd",
}
LINK_SYMBOLS = {
    "_native_sdcard_started", "_native_sdcard_ready",
    "_y35a_phase_a_amfi_init", "_y35a_phase_a_amfi_syscall", "_mac_policy_register",
    "_native_y35a_resolve_apfs_volume", "_native_y35a_mount_data_before_launchd",
    *APFS_CONTRACT["required_symbols"],
}

POLICY_SOURCE = """\
#define Y35A_PHASE_A_AMFI_DYLD_POLICY 0x5a
if (proc_pid(p) != 1) { return ENOPOLICY; }
if (call != Y35A_PHASE_A_AMFI_DYLD_POLICY) { return ENOPOLICY; }
uint64_t output = 0xff;
static struct mac_policy_conf y35a_phase_a_amfi_conf = { .mpc_name = "AMFI" };
mac_policy_register(&y35a_phase_a_amfi_conf, &handle, NULL);
"""
STARTUP_SOURCE = """\
mac_policy_initmach();
y35a_phase_a_amfi_init();
"""


class ProvenanceFixture:
    """Minimal self-consistent exp-30b-style build in a tmp directory.

    repo/'s ci/ holds ONLY the experiment manifest + provenance variant:
    the fixed fallback-v3 file deliberately does not exist, so any code
    path still reading it fails loudly instead of silently passing.
    """

    def __init__(self, root: Path):
        self.repo_root = root / "repo"
        (self.repo_root / "ci").mkdir(parents=True)
        self.run_root = root / "run"
        self.staged = self.run_root / "src"
        for rel, text in (
            ("iokit/KernelConfigTables.cpp", "NativeSdcard NativeSdcc\n"),
            ("bsd/kern/kern_phase_a_amfi.c", POLICY_SOURCE),
            ("osfmk/kern/startup.c", STARTUP_SOURCE),
            ("osfmk/kern/locks.c", "/* staged locks fixture */\n"),
        ):
            path = self.staged / rel
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(text)
        self.kernel = root / "kernel.macho"
        self.kernel.write_bytes(b"linked exp30b candidate fixture")
        diff = self.run_root / "inputs/staged-source-compatibility.diff"
        diff.parent.mkdir(parents=True, exist_ok=True)
        diff.write_bytes(b"exp30b compat diff fixture")

        patch_records = [
            {"order": order, "target_tree": "xnu-source", "path": rel,
             "sha256": fixture_sha(label)}
            for order, rel, label in (
                (4, FALLBACK_PATCH, "fallback-patch"),
                (6, PHASE_PATCH, "phase-a-patch"),
                (7, APFS_PATCH, "apfs-preroot-patch"),
                (8, DATA_PATCH, "data-mount-patch"),
                (36, OBS_PATCH, "exp30b-observation-patch"),
            )
        ]
        self.variant_provenance = {
            "source": {"commit": XNU_COMMIT},
            "patches": patch_records,
            "phase_a_amfi": dict(PHASE_CONTRACT),
            "apfs_preroot_provider": json.loads(json.dumps(APFS_CONTRACT)),
            "data_mount": dict(DATA_CONTRACT),
        }
        self.variant_provenance_path = self.repo_root / VARIANT_PROVENANCE_REL
        self.write_variant_provenance(self.variant_provenance)
        variant_manifest = {
            "source_ref": XNU_COMMIT,
            "source_provenance": VARIANT_PROVENANCE_REL,
            "source_provenance_sha256": self.variant_provenance_sha,
            "patches": patch_records,
            "build": {"flags": list(PIN_FLAGS)},
        }
        (self.repo_root / VARIANT_MANIFEST_REL).write_text(json.dumps(variant_manifest))
        self.snapshot = self.run_root / "inputs/source-provenance.json"
        self.snapshot.write_bytes(self.variant_provenance_path.read_bytes())

        self.driver_manifest = root / "driver-manifest.json"
        self.driver_manifest.write_text(json.dumps({"archive": {"sha256": "a" * 64}}))
        self.build_provenance = self.run_root / "build-provenance.json"
        self.build_provenance.write_text(json.dumps({
            "run_root": str(self.run_root),
            "status": "complete",
            "source_identity": {"commit": XNU_COMMIT},
            "build_profile": {
                "y35a_a53": True, "phase_a_amfi": True, "y35a_storage_fallback": True,
                "other_cflags": ["-DXNU_Y35A_A53=1", "-DXNU_Y35A_PHASE_A_AMFI=1",
                                 "-DXNU_Y35A_STORAGE_FALLBACK=1",
                                 "-DXNU_NATIVE_SDCC=1", "-DXNU_NATIVE_SDCARD=1"],
            },
            "staged_inputs": {
                "source_tree_after_compatibility_sha256": MODULE.tree_sha256(self.staged),
                "source_compatibility_diff": {
                    "sha256": hashlib.sha256(diff.read_bytes()).hexdigest(),
                    "bytes": diff.stat().st_size,
                },
            },
            "steps": [{"name": name, "status": "passed", "exit_code": 0}
                      for name in ("installhdrs", "build")],
            "kernel_artifact": {
                "sha256": hashlib.sha256(self.kernel.read_bytes()).hexdigest(),
                "bytes": self.kernel.stat().st_size,
            },
            "driver_integration": {
                "status": "passed", "role": "tf-storage", "force_load": True,
                "required_symbols": ["_native_sdcard_started", "_native_sdcard_ready"],
                "missing_symbols": [],
            },
            "inputs": {
                "source_diff": [{"path": "/repo/" + item["path"], "sha256": item["sha256"]}
                                for item in patch_records],
                "source_provenance": {
                    "path": str(self.variant_provenance_path),
                    "sha256": self.variant_provenance_sha,
                },
                "driver_archives": [{"sha256": "a" * 64}],
                "driver_manifest": {
                    "sha256": hashlib.sha256(self.driver_manifest.read_bytes()).hexdigest()},
            },
            "staging": {"applied_patches": [
                {"path": str(self.run_root / "inputs"
                             / (f"{item['order']:02d}-" + item["path"].rsplit("/", 1)[-1])),
                 "sha256": item["sha256"]}
                for item in patch_records
            ]},
        }))

    def write_variant_provenance(self, data: dict) -> None:
        self.variant_provenance_path.write_text(json.dumps(data, indent=1) + "\n")
        self.variant_provenance_sha = hashlib.sha256(
            self.variant_provenance_path.read_bytes()).hexdigest()

    def rewrite_build_provenance(self, mutate) -> None:
        data = json.loads(self.build_provenance.read_text())
        mutate(data)
        self.build_provenance.write_text(json.dumps(data))

    def verify(self):
        with mock.patch.object(MODULE, "REPO_ROOT", self.repo_root), \
             mock.patch.object(MODULE, "parse_macho", return_value={
                 "base": 0xfffffff007004000, "entry": 0xfffffff007004100}):
            return MODULE.verify(self.kernel, self.build_provenance,
                                 self.driver_manifest, self.staged,
                                 nm_symbols=set(LINK_SYMBOLS))


class NativeProvenanceParameterizationTests(unittest.TestCase):
    def test_experiment_provenance_self_consistent_variant_passes(self):
        """Positive: variant manifest + variant provenance, fully self-consistent,
        must verify even though no fallback-v3 provenance exists in the repo."""
        with tempfile.TemporaryDirectory() as temp:
            fixture = ProvenanceFixture(Path(temp))
            result = fixture.verify()
            self.assertTrue(result["ok"])
            self.assertEqual(result["phase_a_amfi"]["patch_sha256"],
                             PHASE_CONTRACT["patch_sha256"])
            self.assertEqual(result["apfs_preroot_provider"]["patch_sha256"],
                             APFS_CONTRACT["patch_sha256"])
            self.assertEqual(result["data_mount"]["patch_sha256"],
                             DATA_CONTRACT["patch_sha256"])

    def test_tampered_staged_provenance_snapshot_is_rejected(self):
        """Negative: staged copy bytes diverge from the recorded input sha."""
        with tempfile.TemporaryDirectory() as temp:
            fixture = ProvenanceFixture(Path(temp))
            tampered = json.loads(fixture.snapshot.read_text())
            tampered["phase_a_amfi"]["allowed_pid"] = 2
            fixture.snapshot.write_text(json.dumps(tampered))
            with self.assertRaisesRegex(ValueError, "does not match its pinned bytes"):
                fixture.verify()

    def test_fixed_fallback_v3_bytes_no_longer_gate_experiment_provenance(self):
        """A decoy fallback-v3 provenance with different contract bytes must
        have no influence: the expected file comes from the recorded input,
        not from the fixed main-chain filename."""
        with tempfile.TemporaryDirectory() as temp:
            fixture = ProvenanceFixture(Path(temp))
            decoy = json.loads(fixture.variant_provenance_path.read_text())
            decoy["phase_a_amfi"]["allowed_pid"] = 2
            (fixture.repo_root / "ci/native-source-provenance.r208-fallback-v3.json"
             ).write_text(json.dumps(decoy))
            result = fixture.verify()
            self.assertTrue(result["ok"])

    def test_absolute_recorded_provenance_path_outside_repo_is_rejected(self):
        """Builder records resolve(strict=True) absolute paths; an absolute
        path pointing outside the repository must be refused (containment)."""
        with tempfile.TemporaryDirectory() as temp:
            fixture = ProvenanceFixture(Path(temp))
            outside = Path(temp) / "outside-provenance.json"
            outside.write_bytes(fixture.variant_provenance_path.read_bytes())
            fixture.rewrite_build_provenance(
                lambda data: data["inputs"]["source_provenance"].update(
                    path=str(outside)))
            with self.assertRaisesRegex(ValueError, "escapes repository root"):
                fixture.verify()

    def test_escaping_recorded_provenance_path_is_rejected(self):
        with tempfile.TemporaryDirectory() as temp:
            fixture = ProvenanceFixture(Path(temp))
            fixture.rewrite_build_provenance(
                lambda data: data["inputs"]["source_provenance"].update(
                    path="../../outside/native-source-provenance.json"))
            with self.assertRaisesRegex(ValueError, "escapes repository root"):
                fixture.verify()

    def test_repo_relative_recorded_provenance_path_is_accepted(self):
        """run_native_build.py forwards manifest.source_provenance verbatim
        (repo-relative); the verifier must resolve it against REPO_ROOT."""
        with tempfile.TemporaryDirectory() as temp:
            fixture = ProvenanceFixture(Path(temp))
            fixture.rewrite_build_provenance(
                lambda data: data["inputs"]["source_provenance"].update(
                    path=VARIANT_PROVENANCE_REL))
            result = fixture.verify()
            self.assertTrue(result["ok"])

    def test_legacy_build_without_recorded_input_keeps_fixed_main_chain_pin(self):
        """Historical/legacy provenance records without inputs.source_provenance
        keep the fixed fallback-v3 pin (existing gate fixtures stay green)."""
        with tempfile.TemporaryDirectory() as temp:
            fixture = ProvenanceFixture(Path(temp))
            (fixture.repo_root / "ci/native-source-provenance.r208-fallback-v3.json"
             ).write_bytes(fixture.variant_provenance_path.read_bytes())
            def to_legacy_record(data):
                # Legacy shape mirrors the existing gate fixtures: phase-A
                # disabled, no inputs.source_provenance record; fallback-v3
                # patch and macro stay consistently bound.
                data["inputs"].pop("source_provenance")
                data["build_profile"]["phase_a_amfi"] = False
                data["build_profile"]["other_cflags"].remove("-DXNU_Y35A_PHASE_A_AMFI=1")
            fixture.rewrite_build_provenance(to_legacy_record)
            result = fixture.verify()
            self.assertTrue(result["ok"])

    def test_missing_recorded_provenance_file_is_rejected(self):
        with tempfile.TemporaryDirectory() as temp:
            fixture = ProvenanceFixture(Path(temp))
            fixture.variant_provenance_path.unlink()
            with self.assertRaisesRegex(ValueError, "missing from the repository"):
                fixture.verify()

    def test_content_contract_still_enforced_after_parameterization(self):
        """Even a fully sha-consistent rewrite (repo file + staged copy +
        recorded sha all agree) must fail the bounded Phase-A HACK scope."""
        with tempfile.TemporaryDirectory() as temp:
            fixture = ProvenanceFixture(Path(temp))
            widened = json.loads(fixture.variant_provenance_path.read_text())
            widened["phase_a_amfi"]["allowed_pid"] = 2
            fixture.write_variant_provenance(widened)
            fixture.snapshot.write_bytes(fixture.variant_provenance_path.read_bytes())
            fixture.rewrite_build_provenance(
                lambda data: data["inputs"]["source_provenance"].update(
                    sha256=fixture.variant_provenance_sha))
            with self.assertRaisesRegex(ValueError, "bounded HACK scope"):
                fixture.verify()


if __name__ == "__main__":
    unittest.main()