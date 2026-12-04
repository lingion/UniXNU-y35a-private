from __future__ import annotations

import hashlib
import importlib.util
import json
from pathlib import Path
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[1]
SPEC = importlib.util.spec_from_file_location(
    "verify_y35a_probe_contract",
    ROOT / "scripts/ci/verify_y35a_probe_contract.py",
)
MODULE = importlib.util.module_from_spec(SPEC)
assert SPEC.loader is not None
SPEC.loader.exec_module(MODULE)


SOURCE_SHA = "a" * 40
BRANCH = "codex/unixnu-ci-package-v2"
PACKAGE_DIGEST = "sha256:" + "1" * 64
PROBE_DIGEST = "sha256:" + "2" * 64


def digest(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def write_json(path: Path, value: dict) -> Path:
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(value, sort_keys=True) + "\n", encoding="utf-8")
    return path


def write_sums(root: Path) -> None:
    entries = []
    for path in sorted(root.rglob("*")):
        if path.is_file() and path.name != "SHA256SUMS":
            entries.append(f"{digest(path)}  {path.relative_to(root).as_posix()}\n")
    (root / "SHA256SUMS").write_text("".join(entries), encoding="utf-8")


def artifact(artifact_id: str, name: str, artifact_digest: str, run_id: str) -> dict:
    return {
        "id": int(artifact_id),
        "name": name,
        "digest": artifact_digest,
        "expired": False,
        "workflow_run": {
            "id": int(run_id),
            "head_sha": SOURCE_SHA,
            "head_branch": BRANCH,
        },
    }


def run(run_id: str, workflow: str, job: str) -> dict:
    return {
        "databaseId": int(run_id),
        "workflowName": workflow,
        "status": "completed",
        "conclusion": "success",
        "headBranch": BRANCH,
        "headSha": SOURCE_SHA,
        "jobs": [{"name": job, "status": "completed", "conclusion": "success"}],
    }


def make_contract(kernel_sha: str, package_sha: str) -> dict:
    return {
        "source": {"commit": SOURCE_SHA},
        "artifact_bindings": {
            "package": {
                "run_id": "100",
                "artifact_id": "200",
                "name": "package",
                "digest": PACKAGE_DIGEST,
            },
        },
        "probe": {
            name: {"path": f"{name}.raw", "bytes": 0, "sha256": ""}
            for name in ("regular", "clear", "baseline", "candidate", "final")
        }
        | {
            "kernel_sha256": kernel_sha,
            "package_sha256": package_sha,
            "record_map": {
                "marker": {
                    "carrier": "diagnostic-memory",
                    "slot": 4,
                    "offset": "0x100",
                    "width": 8,
                }
            },
        },
        "controls": {
            "positive": {
                "status": "CONFIRMED",
                "path": "controls/positive.raw",
                "bytes": 0,
                "sha256": "",
            },
            "negative": {
                "status": "CONFIRMED",
                "path": "controls/negative.raw",
                "bytes": 0,
                "sha256": "",
            },
        },
        "run": {
            "device_run_allowed": False,
            "retry_same_inputs": False,
            "runs": 1,
        },
        "verdict": {"status": "offline-only"},
    }


def bind_controls(contract: dict, probe: Path) -> None:
    controls = probe / "controls"
    controls.mkdir()
    for name, content in (("positive", b"positive-control"), ("negative", b"negative-control")):
        path = controls / f"{name}.raw"
        path.write_bytes(content)
        contract["controls"][name].update({
            "bytes": path.stat().st_size,
            "sha256": digest(path),
        })


class ProbeContractTest(unittest.TestCase):
    def _fixture(self, root: Path) -> dict[str, Path | dict]:
        package = root / "package"
        probe = root / "probe"
        kernel = package / "tf-boot3-package/kernel-packed.macho"
        image = package / "tf-boot3-package/boot3.img"
        kernel.parent.mkdir(parents=True)
        kernel.write_bytes(b"kernel")
        image.write_bytes(b"image")
        entry = kernel.parent / "entry.bin"
        entry.write_bytes(b"entry")
        manifest = write_json(
            package / "tf-boot3-package/manifest.json",
            {
                "kernel_sha256": digest(kernel),
                "boot_image_sha256": digest(image),
                "root_selection": {"runtime_selection_status": "unverified"},
                "package_components": {
                    "entry.bin": {
                        "path": "entry.bin",
                        "bytes": entry.stat().st_size,
                        "sha256": digest(entry),
                    },
                },
            },
        )
        write_json(
            package / "bundle-provenance.json",
            {
                "schema_version": 1,
                "status": "offline-prelinked-external-root-diagnostic-bundle-built",
                "native": {"head_sha": SOURCE_SHA},
                "files": {
                    "tf-boot3-package/entry.bin": {
                        "bytes": entry.stat().st_size,
                        "sha256": digest(entry),
                    },
                    "tf-boot3-package/kernel-packed.macho": {
                        "bytes": kernel.stat().st_size,
                        "sha256": digest(kernel),
                    },
                    "tf-boot3-package/boot3.img": {
                        "bytes": image.stat().st_size,
                        "sha256": digest(image),
                    },
                    "tf-boot3-package/manifest.json": {
                        "bytes": manifest.stat().st_size,
                        "sha256": digest(manifest),
                    },
                },
                "qualification": {
                    "bootable": False,
                    "device_ready": False,
                    "device_run_allowed": False,
                    "runtime_qualified": False,
                    "springboard_included": False,
                    "touch_runtime_validated": False,
                },
            },
        )
        write_sums(package)
        probe.mkdir()
        evidence = {}
        for name in ("regular", "clear", "baseline", "candidate", "final"):
            path = probe / f"{name}.raw"
            path.write_bytes(name.encode("ascii"))
            evidence[name] = {"path": path.name, "sha256": digest(path)}
        write_sums(probe)
        contract = make_contract(digest(kernel), digest(image))
        for name, entry in evidence.items():
            contract["probe"][name].update({
                "bytes": (probe / entry["path"]).stat().st_size,
                "sha256": entry["sha256"],
            })
        bind_controls(contract, probe)
        contract_path = write_json(probe / "experiment.json", contract)
        write_sums(probe)
        return {
            "package": package,
            "probe": probe,
            "contract": contract_path,
            "package_artifact": write_json(
                root / "package-artifact.json",
                artifact("200", "package", PACKAGE_DIGEST, "100"),
            ),
            "package_run": write_json(
                root / "package-run.json",
                run("100", MODULE.PACKAGE_WORKFLOW, MODULE.PACKAGE_JOB),
            ),
            "probe_artifact": write_json(
                root / "probe-artifact.json",
                artifact("201", "probe", PROBE_DIGEST, "101"),
            ),
            "probe_run": write_json(
                root / "probe-run.json",
                run("101", MODULE.PROBE_WORKFLOW, MODULE.PROBE_JOB),
            ),
        }

    def _ram_fixture(self, root: Path) -> dict[str, Path | dict]:
        package = root / "package"
        probe = root / "probe"
        package.mkdir()
        kernel = package / "kernel.macho"
        image = package / "boot3.img"
        kernel.write_bytes(b"ram-kernel")
        image.write_bytes(b"ram-image")
        entry = package / "entry.bin"
        entry.write_bytes(b"entry")
        write_json(
            package / "package-manifest.json",
            {
                "status": "offline-built experimental image; not device-boot validated",
                "kernel_sha256": digest(kernel),
                "boot_image_sha256": digest(image),
                "root_selection": {"runtime_selection_status": "unverified"},
                "package_components": {
                    "entry.bin": {
                        "path": "entry.bin",
                        "bytes": entry.stat().st_size,
                        "sha256": digest(entry),
                    },
                },
            },
        )
        write_json(
            package / "package-provenance.json",
            {
                "schema_version": 1,
                "status": "offline-package-complete",
                "candidate_kind": "launchd-diagnostic-ramboot",
                "native_build_status": "complete",
                "package_source": {"commit": SOURCE_SHA},
                "files": {
                    "entry.bin": {"bytes": entry.stat().st_size, "sha256": digest(entry)},
                    "kernel.macho": {"bytes": kernel.stat().st_size, "sha256": digest(kernel)},
                    "boot3.img": {"bytes": image.stat().st_size, "sha256": digest(image)},
                    "package-manifest.json": {
                        "bytes": (package / "package-manifest.json").stat().st_size,
                        "sha256": digest(package / "package-manifest.json"),
                    },
                },
                "trust_cache": {"combined": {"coverage": {
                    "coverage": "complete", "staged_macho_count": 58,
                }}},
                "qualification": {
                    "device_run_allowed": False,
                    "runtime_qualified": False,
                    "springboard_included": False,
                    "touch_runtime_validated": False,
                },
            },
        )
        write_sums(package)
        probe.mkdir()
        evidence = {}
        for name in ("regular", "clear", "baseline", "candidate", "final"):
            path = probe / f"{name}.raw"
            path.write_bytes(name.encode("ascii"))
            evidence[name] = {"path": path.name, "sha256": digest(path)}
        contract = make_contract(digest(kernel), digest(image))
        for name, entry in evidence.items():
            contract["probe"][name].update({
                "bytes": (probe / entry["path"]).stat().st_size,
                "sha256": entry["sha256"],
            })
        bind_controls(contract, probe)
        contract_path = write_json(probe / "experiment.json", contract)
        write_sums(probe)
        return {
            "package": package,
            "probe": probe,
            "contract": contract_path,
            "package_artifact": write_json(
                root / "package-artifact.json",
                artifact("200", "package", PACKAGE_DIGEST, "100"),
            ),
            "package_run": write_json(
                root / "package-run.json",
                run("100", MODULE.PACKAGE_WORKFLOW, MODULE.PACKAGE_JOB),
            ),
            "probe_artifact": write_json(
                root / "probe-artifact.json",
                artifact("201", "probe", PROBE_DIGEST, "101"),
            ),
            "probe_run": write_json(
                root / "probe-run.json",
                run("101", MODULE.PROBE_WORKFLOW, MODULE.PROBE_JOB),
            ),
        }

    @staticmethod
    def validate_fixture(fixture: dict[str, Path | dict]) -> list[str]:
        return MODULE.validate(
            contract_path=fixture["contract"],
            package_root=fixture["package"],
            package_artifact_path=fixture["package_artifact"],
            package_run_path=fixture["package_run"],
            probe_root=fixture["probe"],
            probe_artifact_path=fixture["probe_artifact"],
            probe_run_path=fixture["probe_run"],
            expected_source_sha=SOURCE_SHA,
            expected_branch=BRANCH,
            package_run_id="100",
            package_artifact_id="200",
            package_artifact_name="package",
            package_artifact_digest=PACKAGE_DIGEST,
            probe_run_id="101",
            probe_artifact_id="201",
            probe_artifact_name="probe",
            probe_artifact_digest=PROBE_DIGEST,
        )

    def test_valid_contract_and_content_bindings_pass(self):
        with tempfile.TemporaryDirectory() as directory:
            self.assertEqual(self.validate_fixture(self._fixture(Path(directory))), [])

    def test_valid_ram_package_and_content_bindings_pass(self):
        with tempfile.TemporaryDirectory() as directory:
            self.assertEqual(self.validate_fixture(self._ram_fixture(Path(directory))), [])

    def test_package_component_hash_mismatch_fails_closed(self):
        with tempfile.TemporaryDirectory() as directory:
            fixture = self._ram_fixture(Path(directory))
            manifest_path = Path(fixture["package"]) / "package-manifest.json"
            manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
            manifest["package_components"]["entry.bin"]["sha256"] = "0" * 64
            write_json(manifest_path, manifest)
            write_sums(Path(fixture["package"]))
            self.assertTrue(
                any("package_components.entry.bin: sha256 mismatch" in failure
                    for failure in self.validate_fixture(fixture))
            )

    def test_package_manifest_kernel_sha_mismatch_fails_closed(self):
        with tempfile.TemporaryDirectory() as directory:
            fixture = self._fixture(Path(directory))
            package = Path(fixture["package"])
            manifest_path = package / "tf-boot3-package/manifest.json"
            manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
            manifest["kernel_sha256"] = "0" * 64
            write_json(manifest_path, manifest)
            provenance_path = package / "bundle-provenance.json"
            provenance = json.loads(provenance_path.read_text(encoding="utf-8"))
            binding = provenance["files"]["tf-boot3-package/manifest.json"]
            binding.update({"bytes": manifest_path.stat().st_size, "sha256": digest(manifest_path)})
            write_json(provenance_path, provenance)
            write_sums(package)

            failures = self.validate_fixture(fixture)

            self.assertIn(
                "package.manifest.kernel_sha256 does not match kernel-packed.macho",
                failures,
            )

    def test_package_manifest_boot_image_sha_mismatch_fails_closed(self):
        with tempfile.TemporaryDirectory() as directory:
            fixture = self._fixture(Path(directory))
            package = Path(fixture["package"])
            manifest_path = package / "tf-boot3-package/manifest.json"
            manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
            manifest["boot_image_sha256"] = "0" * 64
            write_json(manifest_path, manifest)
            provenance_path = package / "bundle-provenance.json"
            provenance = json.loads(provenance_path.read_text(encoding="utf-8"))
            binding = provenance["files"]["tf-boot3-package/manifest.json"]
            binding.update({"bytes": manifest_path.stat().st_size, "sha256": digest(manifest_path)})
            write_json(provenance_path, provenance)
            write_sums(package)

            failures = self.validate_fixture(fixture)

            self.assertIn(
                "package.manifest.boot_image_sha256 does not match boot3.img",
                failures,
            )

    def test_mismatched_head_sha_and_digest_fail_closed(self):
        with tempfile.TemporaryDirectory() as directory:
            fixture = self._fixture(Path(directory))
            package = json.loads(Path(fixture["package_artifact"]).read_text())
            package["workflow_run"]["head_sha"] = "b" * 40
            package["digest"] = "sha256:" + "3" * 64
            Path(fixture["package_artifact"]).write_text(json.dumps(package))
            failures = self.validate_fixture(fixture)
            self.assertTrue(any("head_sha" in failure for failure in failures))
            self.assertTrue(any("digest" in failure for failure in failures))

    def test_package_qualification_cannot_be_promoted(self):
        with tempfile.TemporaryDirectory() as directory:
            fixture = self._fixture(Path(directory))
            provenance_path = Path(fixture["package"]) / "bundle-provenance.json"
            provenance = json.loads(provenance_path.read_text())
            provenance["qualification"]["device_run_allowed"] = True
            provenance_path.write_text(json.dumps(provenance))
            failures = self.validate_fixture(fixture)
            self.assertIn("package.qualification.device_run_allowed: expected False, got True", failures)

    def test_path_escape_and_unbound_capture_fail_closed(self):
        with tempfile.TemporaryDirectory() as directory:
            fixture = self._fixture(Path(directory))
            contract = json.loads(Path(fixture["contract"]).read_text())
            contract["probe"]["final"]["path"] = "../outside.raw"
            Path(fixture["contract"]).write_text(json.dumps(contract))
            failures = self.validate_fixture(fixture)
            self.assertTrue(any("escapes bundle root" in failure for failure in failures))

    def test_control_evidence_requires_bound_files(self):
        with tempfile.TemporaryDirectory() as directory:
            fixture = self._fixture(Path(directory))
            contract_path = Path(fixture["contract"])
            contract = json.loads(contract_path.read_text())
            contract["controls"]["positive"]["path"] = "missing-positive.raw"
            contract_path.write_text(json.dumps(contract))
            failures = self.validate_fixture(fixture)
            self.assertTrue(any("controls.positive" in failure for failure in failures))

    def test_control_evidence_hash_and_size_are_verified(self):
        with tempfile.TemporaryDirectory() as directory:
            fixture = self._fixture(Path(directory))
            contract_path = Path(fixture["contract"])
            contract = json.loads(contract_path.read_text())
            contract["controls"]["negative"]["bytes"] += 1
            contract["controls"]["negative"]["sha256"] = "0" * 64
            contract_path.write_text(json.dumps(contract))
            failures = self.validate_fixture(fixture)
            self.assertTrue(any("controls.negative: byte count mismatch" in failure
                                for failure in failures))
            self.assertTrue(any("controls.negative: sha256 mismatch" in failure
                                for failure in failures))

    def test_control_evidence_must_be_bound_in_sha256sums(self):
        with tempfile.TemporaryDirectory() as directory:
            fixture = self._fixture(Path(directory))
            probe = Path(fixture["probe"])
            sums_path = probe / "SHA256SUMS"
            lines = [
                line for line in sums_path.read_text().splitlines()
                if "controls/positive.raw" not in line
            ]
            sums_path.write_text("\n".join(lines) + "\n")
            failures = self.validate_fixture(fixture)
            self.assertTrue(any("controls.positive: SHA256SUMS does not bind" in failure
                                for failure in failures))

    def test_probe_identity_is_bound_by_api_not_self_referential_contract(self):
        with tempfile.TemporaryDirectory() as directory:
            fixture = self._fixture(Path(directory))
            contract_path = Path(fixture["contract"])
            contract = json.loads(contract_path.read_text())
            contract["artifact_bindings"]["probe"] = {
                "run_id": "101",
                "artifact_id": "201",
                "name": "probe",
                "digest": PROBE_DIGEST,
            }
            contract_path.write_text(json.dumps(contract), encoding="utf-8")
            failures = self.validate_fixture(fixture)
            self.assertTrue(any("artifact_bindings.probe must be omitted" in failure
                                for failure in failures))

    def test_empty_probe_capture_fails_closed(self):
        with tempfile.TemporaryDirectory() as directory:
            fixture = self._fixture(Path(directory))
            probe = Path(fixture["probe"])
            contract_path = Path(fixture["contract"])
            contract = json.loads(contract_path.read_text())
            empty = probe / "empty.raw"
            empty.write_bytes(b"")
            contract["probe"]["regular"] = {
                "path": empty.name,
                "bytes": 0,
                "sha256": digest(empty),
            }
            write_sums(probe)
            contract_path.write_text(json.dumps(contract), encoding="utf-8")
            write_sums(probe)
            failures = self.validate_fixture(fixture)
            self.assertTrue(any("probe.regular: evidence file must not be empty" in failure
                                for failure in failures))

    def test_unbound_probe_bundle_file_fails_closed(self):
        with tempfile.TemporaryDirectory() as directory:
            fixture = self._fixture(Path(directory))
            probe = Path(fixture["probe"])
            (probe / "smuggled.bin").write_bytes(b"not declared")
            write_sums(probe)
            failures = self.validate_fixture(fixture)
            self.assertTrue(any("unbound file smuggled.bin" in failure
                                for failure in failures))

    def test_probe_capture_hash_and_size_are_verified(self):
        with tempfile.TemporaryDirectory() as directory:
            fixture = self._fixture(Path(directory))
            contract_path = Path(fixture["contract"])
            contract = json.loads(contract_path.read_text())
            contract["probe"]["regular"]["bytes"] += 1
            contract["probe"]["regular"]["sha256"] = "0" * 64
            contract_path.write_text(json.dumps(contract), encoding="utf-8")
            write_sums(Path(fixture["probe"]))
            failures = self.validate_fixture(fixture)
            self.assertTrue(any("probe.regular: byte count mismatch" in failure
                                for failure in failures))
            self.assertTrue(any("probe.regular: sha256 mismatch" in failure
                                for failure in failures))

    def test_duplicate_capture_paths_fail_closed(self):
        with tempfile.TemporaryDirectory() as directory:
            fixture = self._fixture(Path(directory))
            contract_path = Path(fixture["contract"])
            contract = json.loads(contract_path.read_text())
            regular = contract["probe"]["regular"]
            contract["probe"]["final"] = dict(regular)
            contract_path.write_text(json.dumps(contract), encoding="utf-8")
            write_sums(Path(fixture["probe"]))
            failures = self.validate_fixture(fixture)
            self.assertTrue(any("probe.final: capture path must be unique" in failure
                                for failure in failures))

    def test_missing_capture_file_fails_closed(self):
        with tempfile.TemporaryDirectory() as directory:
            fixture = self._fixture(Path(directory))
            contract_path = Path(fixture["contract"])
            contract = json.loads(contract_path.read_text())
            contract["probe"]["candidate"] = {
                "path": "missing.raw",
                "bytes": 0,
                "sha256": "0" * 64,
            }
            contract_path.write_text(json.dumps(contract), encoding="utf-8")
            write_sums(Path(fixture["probe"]))
            failures = self.validate_fixture(fixture)
            self.assertTrue(any("probe.candidate.path: file must exist" in failure
                                for failure in failures))

    def test_symlink_capture_fails_closed(self):
        with tempfile.TemporaryDirectory() as directory:
            fixture = self._fixture(Path(directory))
            probe = Path(fixture["probe"])
            contract_path = Path(fixture["contract"])
            contract = json.loads(contract_path.read_text())
            target = probe / "candidate.raw"
            link = probe / "linked-candidate.raw"
            link.symlink_to(target)
            contract["probe"]["candidate"] = {
                "path": link.name,
                "bytes": target.stat().st_size,
                "sha256": digest(target),
            }
            contract_path.write_text(json.dumps(contract), encoding="utf-8")
            write_sums(probe)
            failures = self.validate_fixture(fixture)
            self.assertTrue(any("probe.candidate.path: file must not be a symlink" in failure
                                for failure in failures))

    def test_record_map_alignment_is_verified(self):
        with tempfile.TemporaryDirectory() as directory:
            fixture = self._fixture(Path(directory))
            contract_path = Path(fixture["contract"])
            contract = json.loads(contract_path.read_text())
            contract["probe"]["record_map"]["marker"]["offset"] = "0x101"
            contract_path.write_text(json.dumps(contract), encoding="utf-8")
            write_sums(Path(fixture["probe"]))
            failures = self.validate_fixture(fixture)
            self.assertTrue(any("probe.record_map.marker has invalid slot/offset/width alignment" in failure
                                for failure in failures))

    def test_contract_content_must_match_probe_sha256sums(self):
        with tempfile.TemporaryDirectory() as directory:
            fixture = self._fixture(Path(directory))
            contract_path = Path(fixture["contract"])
            contract = json.loads(contract_path.read_text())
            contract["verdict"]["status"] = "UNVERIFIED"
            contract_path.write_text(json.dumps(contract), encoding="utf-8")
            failures = self.validate_fixture(fixture)
            self.assertTrue(any("probe contract SHA256SUMS entry does not match content" in failure
                                for failure in failures))

    def test_run_must_remain_offline_single_attempt(self):
        with tempfile.TemporaryDirectory() as directory:
            fixture = self._fixture(Path(directory))
            contract_path = Path(fixture["contract"])
            contract = json.loads(contract_path.read_text())
            contract["run"].update({
                "device_run_allowed": True,
                "retry_same_inputs": True,
                "runs": 2,
            })
            contract_path.write_text(json.dumps(contract), encoding="utf-8")
            write_sums(Path(fixture["probe"]))
            failures = self.validate_fixture(fixture)
            self.assertIn("run.device_run_allowed must remain false", failures)
            self.assertIn("run.retry_same_inputs must be false", failures)
            self.assertIn("run.runs must equal 1", failures)

    def test_verdict_cannot_claim_runtime_success(self):
        with tempfile.TemporaryDirectory() as directory:
            fixture = self._fixture(Path(directory))
            contract_path = Path(fixture["contract"])
            contract = json.loads(contract_path.read_text())
            contract["verdict"]["status"] = "CONFIRMED"
            contract_path.write_text(json.dumps(contract), encoding="utf-8")
            write_sums(Path(fixture["probe"]))
            failures = self.validate_fixture(fixture)
            self.assertIn("verdict.status must remain offline-only, UNVERIFIED, or INCONCLUSIVE",
                          failures)

    def test_expired_probe_artifact_is_rejected(self):
        with tempfile.TemporaryDirectory() as directory:
            fixture = self._fixture(Path(directory))
            artifact_path = Path(fixture["probe_artifact"])
            probe_artifact = json.loads(artifact_path.read_text())
            probe_artifact["expired"] = True
            artifact_path.write_text(json.dumps(probe_artifact), encoding="utf-8")
            failures = self.validate_fixture(fixture)
            self.assertIn("probe.artifact.expired must be false", failures)

    def test_failed_package_producer_job_fails_closed(self):
        with tempfile.TemporaryDirectory() as directory:
            fixture = self._fixture(Path(directory))
            run_path = Path(fixture["package_run"])
            package_run = json.loads(run_path.read_text())
            package_run["status"] = "failed"
            package_run["conclusion"] = "failure"
            package_run["jobs"][0]["status"] = "failed"
            package_run["jobs"][0]["conclusion"] = "failure"
            run_path.write_text(json.dumps(package_run), encoding="utf-8")
            failures = self.validate_fixture(fixture)
            self.assertIn("package.run.status must be completed", failures)
            self.assertIn("package.run.conclusion must be success", failures)
            self.assertIn("package.producer job status must be completed", failures)
            self.assertIn("package.producer job conclusion must be success", failures)

    def test_wrong_probe_workflow_and_job_fail_closed(self):
        with tempfile.TemporaryDirectory() as directory:
            fixture = self._fixture(Path(directory))
            run_path = Path(fixture["probe_run"])
            probe_run = json.loads(run_path.read_text())
            probe_run["workflowName"] = "Wrong probe producer"
            probe_run["jobs"][0]["name"] = "wrong-job"
            run_path.write_text(json.dumps(probe_run), encoding="utf-8")
            failures = self.validate_fixture(fixture)
            self.assertIn(f"probe.run.workflow_name: expected {MODULE.PROBE_WORKFLOW!r}, "
                          "got 'Wrong probe producer'", failures)
            self.assertIn("probe.run.jobs must contain exactly one 'probe' job", failures)

    def test_malformed_sha256sums_entry_fails_closed(self):
        with tempfile.TemporaryDirectory() as directory:
            fixture = self._fixture(Path(directory))
            sums_path = Path(fixture["probe"]) / "SHA256SUMS"
            sums_path.write_text("not-a-hash  bogus.raw\n", encoding="utf-8")
            failures = self.validate_fixture(fixture)
            self.assertTrue(any("malformed SHA256SUMS entry" in failure
                                for failure in failures))

    def test_probe_workflow_is_dispatch_only_and_downloads_both_bundles(self):
        workflow = (ROOT / ".github/workflows/y35a-probe.yml").read_text(encoding="utf-8")
        self.assertIn("workflow_dispatch:", workflow)
        self.assertIn("source_branch:", workflow)
        self.assertIn("Download package artifact", workflow)
        self.assertIn("Download probe artifact", workflow)
        self.assertIn("merge-multiple: true", workflow)
        self.assertNotIn("push:", workflow)
        self.assertNotIn("pull_request:", workflow)
        self.assertNotIn("self-hosted", workflow)
        self.assertNotIn("fastboot", workflow)
        self.assertNotIn("adb ", workflow)
        self.assertNotIn("verify_experiment_contract.py", workflow)


if __name__ == "__main__":
    unittest.main()
