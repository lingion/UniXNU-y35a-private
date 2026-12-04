#!/usr/bin/env python3
"""Validate a hash-bound Y35A package/probe evidence bundle offline."""

from __future__ import annotations

import argparse
import hashlib
import json
import re
import sys
from pathlib import Path
from typing import Any


SHA256_RE = re.compile(r"^[0-9a-f]{64}$")
COMMIT_RE = re.compile(r"^[0-9a-f]{40}$")
ARTIFACT_DIGEST_RE = re.compile(r"^sha256:[0-9a-f]{64}$")
ID_RE = re.compile(r"^[0-9]+$")
REQUIRED_EVIDENCE = ("regular", "clear", "baseline", "candidate", "final")
PACKAGE_WORKFLOW = "Y35A CI RAM-boot package"
PACKAGE_JOB = "package"
PROBE_WORKFLOW = "Y35A probe evidence producer"
PROBE_JOB = "probe"
TF_PACKAGE_FILES = (
    "bundle-provenance.json",
    "tf-boot3-package/manifest.json",
    "tf-boot3-package/boot3.img",
    "tf-boot3-package/kernel-packed.macho",
)
RAM_PACKAGE_FILES = (
    "package-provenance.json",
    "package-manifest.json",
    "boot3.img",
    "kernel.macho",
)


def read_json(path: Path) -> dict[str, Any]:
    value = json.loads(path.read_text(encoding="utf-8"))
    if not isinstance(value, dict):
        raise ValueError(f"{path}: expected a JSON object")
    return value


def sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def _same(actual: Any, expected: Any, label: str, failures: list[str]) -> None:
    if actual != expected:
        failures.append(f"{label}: expected {expected!r}, got {actual!r}")


def _sha256_field(value: Any, label: str, failures: list[str]) -> None:
    if not isinstance(value, str) or not SHA256_RE.fullmatch(value):
        failures.append(f"{label}: expected a lowercase SHA-256 digest")


def _artifact_digest(value: Any, label: str, failures: list[str]) -> None:
    if not isinstance(value, str) or not ARTIFACT_DIGEST_RE.fullmatch(value):
        failures.append(f"{label}: expected sha256:<64 lowercase hex>")


def _safe_relative(root: Path, value: Any, label: str, failures: list[str]) -> Path | None:
    if not isinstance(value, str) or not value or Path(value).is_absolute():
        failures.append(f"{label}: expected a non-empty relative path")
        return None
    raw_candidate = root / value
    if raw_candidate.is_symlink():
        failures.append(f"{label}: file must not be a symlink")
        return None
    candidate = raw_candidate.resolve()
    root_resolved = root.resolve()
    try:
        candidate.relative_to(root_resolved)
    except ValueError:
        failures.append(f"{label}: path escapes bundle root")
        return None
    if candidate == root_resolved or not candidate.is_file():
        failures.append(f"{label}: file must exist and must not be a symlink")
        return None
    return candidate


def _parse_sums(path: Path, root: Path, failures: list[str]) -> dict[str, str]:
    entries: dict[str, str] = {}
    try:
        lines = path.read_text(encoding="utf-8").splitlines()
    except OSError as exc:
        failures.append(f"{path}: cannot read SHA256SUMS: {exc}")
        return entries
    for index, line in enumerate(lines, start=1):
        parts = line.split("  ", 1)
        if len(parts) != 2 or not SHA256_RE.fullmatch(parts[0]) or not parts[1]:
            failures.append(f"{path}:{index}: malformed SHA256SUMS entry")
            continue
        name = parts[1]
        relative = _safe_relative(root, name, f"{path}:{index}", failures)
        if relative is None:
            continue
        key = relative.relative_to(root.resolve()).as_posix()
        if key in entries:
            failures.append(f"{path}:{index}: duplicate SHA256SUMS path {key}")
            continue
        entries[key] = parts[0]
        if sha256(relative) != parts[0]:
            failures.append(f"{path}:{index}: SHA256SUMS hash mismatch for {key}")
    return entries


def _check_bound_file(
    root: Path,
    sums: dict[str, str],
    value: Any,
    label: str,
    failures: list[str],
) -> tuple[Path | None, str | None]:
    if not isinstance(value, dict):
        failures.append(f"{label}: expected an object")
        return None, None
    path = _safe_relative(root, value.get("path"), f"{label}.path", failures)
    expected = value.get("sha256")
    _sha256_field(expected, f"{label}.sha256", failures)
    if path is None or not isinstance(expected, str) or not SHA256_RE.fullmatch(expected):
        return path, None
    relative = path.relative_to(root.resolve()).as_posix()
    actual = sha256(path)
    if actual != expected:
        failures.append(f"{label}: sha256 mismatch")
    if sums.get(relative) != expected:
        failures.append(f"{label}: SHA256SUMS does not bind {relative}")
    return path, expected


def _check_control_file(
    root: Path,
    sums: dict[str, str],
    value: Any,
    label: str,
    failures: list[str],
) -> Path | None:
    path, _ = _check_bound_file(root, sums, value, label, failures)
    if not isinstance(value, dict):
        return path
    expected_size = value.get("bytes")
    if not isinstance(expected_size, int) or expected_size < 0:
        failures.append(f"{label}.bytes must be a non-negative integer")
    if path is not None and isinstance(expected_size, int) and path.stat().st_size != expected_size:
        failures.append(f"{label}: byte count mismatch")
    return path


def _check_nonempty_file(
    root: Path,
    sums: dict[str, str],
    value: Any,
    label: str,
    failures: list[str],
) -> Path | None:
    path = _check_control_file(root, sums, value, label, failures)
    if path is not None and path.stat().st_size == 0:
        failures.append(f"{label}: evidence file must not be empty")
    return path


def _check_package_components(
    root: Path,
    manifest: dict[str, Any],
    sums: dict[str, str],
    *,
    component_root: Path,
    failures: list[str],
) -> None:
    components = manifest.get("package_components")
    if not isinstance(components, dict) or not components:
        failures.append("package.manifest.package_components must be a non-empty object")
        return
    seen: set[str] = set()
    for name, binding in components.items():
        if not isinstance(name, str) or not name:
            failures.append("package.manifest.package_components has an invalid component name")
            continue
        if not isinstance(binding, dict):
            failures.append(f"package.manifest.package_components.{name} must be an object")
            continue
        if binding.get("path") != name:
            failures.append(f"package.manifest.package_components.{name}.path must equal its name")
        value = name if binding.get("path") is None else binding.get("path")
        path = _safe_relative(
            component_root,
            value,
            f"package.manifest.package_components.{name}.path",
            failures,
        )
        expected_size = binding.get("bytes")
        expected_sha = binding.get("sha256")
        if not isinstance(expected_size, int) or expected_size < 0:
            failures.append(
                f"package.manifest.package_components.{name}.bytes must be a non-negative integer"
            )
        _sha256_field(
            expected_sha,
            f"package.manifest.package_components.{name}.sha256",
            failures,
        )
        if path is None:
            continue
        relative = path.relative_to(root.resolve()).as_posix()
        if relative in seen:
            failures.append(f"package.manifest.package_components duplicates {relative}")
        seen.add(relative)
        if isinstance(expected_size, int) and path.stat().st_size != expected_size:
            failures.append(f"package.manifest.package_components.{name}: byte count mismatch")
        if isinstance(expected_sha, str) and SHA256_RE.fullmatch(expected_sha):
            actual = sha256(path)
            if actual != expected_sha:
                failures.append(f"package.manifest.package_components.{name}: sha256 mismatch")
            if sums.get(relative) != expected_sha:
                failures.append(
                    f"package.manifest.package_components.{name}: SHA256SUMS does not bind {relative}"
                )


def _check_provenance_files(
    root: Path,
    provenance: dict[str, Any],
    sums: dict[str, str],
    failures: list[str],
) -> None:
    files = provenance.get("files")
    if not isinstance(files, dict) or not files:
        failures.append("package.provenance.files must be a non-empty object")
        return
    for name, binding in files.items():
        if not isinstance(name, str) or not name:
            failures.append("package.provenance.files has an invalid path")
            continue
        if not isinstance(binding, dict):
            failures.append(f"package.provenance.files.{name} must be an object")
            continue
        path = _safe_relative(root, name, f"package.provenance.files.{name}.path", failures)
        expected_size = binding.get("bytes")
        expected_sha = binding.get("sha256")
        if not isinstance(expected_size, int) or expected_size < 0:
            failures.append(f"package.provenance.files.{name}.bytes must be a non-negative integer")
        _sha256_field(expected_sha, f"package.provenance.files.{name}.sha256", failures)
        if path is None:
            continue
        relative = path.relative_to(root.resolve()).as_posix()
        if isinstance(expected_size, int) and path.stat().st_size != expected_size:
            failures.append(f"package.provenance.files.{name}: byte count mismatch")
        if isinstance(expected_sha, str) and SHA256_RE.fullmatch(expected_sha):
            actual = sha256(path)
            if actual != expected_sha:
                failures.append(f"package.provenance.files.{name}: sha256 mismatch")
            if sums.get(relative) != expected_sha:
                failures.append(
                    f"package.provenance.files.{name}: SHA256SUMS does not bind {relative}"
                )


def _check_job(run: dict[str, Any], expected_job: str, role: str, failures: list[str]) -> None:
    jobs = run.get("jobs")
    if not isinstance(jobs, list):
        failures.append(f"{role}.run.jobs must be a list")
        return
    matches = [job for job in jobs if isinstance(job, dict) and job.get("name") == expected_job]
    if len(matches) != 1:
        failures.append(f"{role}.run.jobs must contain exactly one {expected_job!r} job")
        return
    job = matches[0]
    if job.get("status") != "completed":
        failures.append(f"{role}.producer job status must be completed")
    if job.get("conclusion") != "success":
        failures.append(f"{role}.producer job conclusion must be success")


def validate_artifact_binding(
    artifact: dict[str, Any],
    run: dict[str, Any],
    *,
    role: str,
    expected_run_id: str,
    expected_artifact_id: str,
    expected_name: str,
    expected_digest: str,
    expected_source_sha: str,
    expected_branch: str,
    expected_workflow: str,
    expected_job: str,
) -> list[str]:
    failures: list[str] = []
    for value, label in (
        (expected_run_id, f"{role}.expected_run_id"),
        (expected_artifact_id, f"{role}.expected_artifact_id"),
    ):
        if not ID_RE.fullmatch(value):
            failures.append(f"{label}: expected decimal ID")
    _artifact_digest(expected_digest, f"{role}.expected_digest", failures)
    _same(str(artifact.get("id")), expected_artifact_id, f"{role}.artifact.id", failures)
    _same(artifact.get("name"), expected_name, f"{role}.artifact.name", failures)
    _same(artifact.get("digest"), expected_digest, f"{role}.artifact.digest", failures)
    if artifact.get("expired") is not False:
        failures.append(f"{role}.artifact.expired must be false")
    workflow_run = artifact.get("workflow_run")
    if not isinstance(workflow_run, dict):
        failures.append(f"{role}.artifact.workflow_run is required")
        workflow_run = {}
    _same(str(workflow_run.get("id")), expected_run_id, f"{role}.artifact.workflow_run.id", failures)
    _same(workflow_run.get("head_sha"), expected_source_sha,
          f"{role}.artifact.workflow_run.head_sha", failures)
    _same(workflow_run.get("head_branch"), expected_branch,
          f"{role}.artifact.workflow_run.head_branch", failures)
    run_id = run.get("id", run.get("databaseId"))
    run_sha = run.get("head_sha", run.get("headSha"))
    _same(str(run_id), expected_run_id, f"{role}.run.id", failures)
    _same(run_sha, expected_source_sha, f"{role}.run.head_sha", failures)
    run_branch = run.get("head_branch", run.get("headBranch"))
    workflow_name = run.get("workflow_name", run.get("workflowName", run.get("name")))
    _same(run_branch, expected_branch, f"{role}.run.head_branch", failures)
    _same(workflow_name, expected_workflow, f"{role}.run.workflow_name", failures)
    if run.get("status") != "completed":
        failures.append(f"{role}.run.status must be completed")
    if run.get("conclusion") != "success":
        failures.append(f"{role}.run.conclusion must be success")
    _check_job(run, expected_job, role, failures)
    return failures


def _validate_package(
    root: Path,
    expected_source_sha: str,
    failures: list[str],
) -> tuple[str | None, str | None]:
    sums = _parse_sums(root / "SHA256SUMS", root, failures)
    tf_provenance_path = root / "bundle-provenance.json"
    ram_provenance_path = root / "package-provenance.json"
    if tf_provenance_path.is_file() and ram_provenance_path.is_file():
        failures.append("package: bundle must not contain both RAM and TF provenance")
        return None, None
    if tf_provenance_path.is_file():
        package_kind = "tf"
        required_files = TF_PACKAGE_FILES
        provenance_path = tf_provenance_path
        manifest_path = root / "tf-boot3-package/manifest.json"
        kernel_path = root / "tf-boot3-package/kernel-packed.macho"
        image_path = root / "tf-boot3-package/boot3.img"
    elif ram_provenance_path.is_file():
        package_kind = "ram"
        required_files = RAM_PACKAGE_FILES
        provenance_path = ram_provenance_path
        manifest_path = root / "package-manifest.json"
        kernel_path = root / "kernel.macho"
        image_path = root / "boot3.img"
    else:
        failures.append("package: missing package-provenance.json or bundle-provenance.json")
        return None, None
    for required in required_files:
        if required not in sums:
            failures.append(f"package: SHA256SUMS must bind {required}")
    if not provenance_path.is_file():
        failures.append(f"package: missing {provenance_path.name}")
        return None, None
    if not manifest_path.is_file():
        failures.append(f"package: missing {manifest_path.relative_to(root).as_posix()}")
        return None, None
    provenance = read_json(provenance_path)
    manifest = read_json(manifest_path)
    _check_provenance_files(root, provenance, sums, failures)
    manifest_root = manifest_path.parent
    _check_package_components(
        root,
        manifest,
        sums,
        component_root=manifest_root,
        failures=failures,
    )
    _same(provenance.get("schema_version"), 1, "package.schema_version", failures)
    if package_kind == "tf":
        if provenance.get("status") not in {
            "offline-external-root-diagnostic-bundle-built",
            "offline-prelinked-external-root-diagnostic-bundle-built",
        }:
            failures.append("package.status must identify an offline external-root diagnostic bundle")
    elif provenance.get("status") != "offline-package-complete":
        failures.append("package.status must identify a complete offline RAM package")
    qualification = provenance.get("qualification")
    if not isinstance(qualification, dict):
        failures.append("package.qualification must be an object")
        qualification = {}
    required_false_fields = (
        ("bootable", "device_ready", "device_run_allowed", "runtime_qualified",
         "springboard_included", "touch_runtime_validated")
        if package_kind == "tf"
        else ("device_run_allowed", "runtime_qualified", "springboard_included",
              "touch_runtime_validated")
    )
    for field in required_false_fields:
        _same(qualification.get(field), False, f"package.qualification.{field}", failures)
    if package_kind == "tf":
        native = provenance.get("native")
        if not isinstance(native, dict):
            failures.append("package.native must be an object")
        else:
            _same(native.get("head_sha"), expected_source_sha,
                  "package.native.head_sha", failures)
        _same(manifest.get("root_selection", {}).get("runtime_selection_status"), "unverified",
              "package.manifest.root_selection.runtime_selection_status", failures)
    else:
        _same(provenance.get("candidate_kind"), "launchd-diagnostic-ramboot",
              "package.candidate_kind", failures)
        _same(provenance.get("native_build_status"), "complete",
              "package.native_build_status", failures)
        _same(provenance.get("package_source", {}).get("commit"), expected_source_sha,
              "package.package_source.commit", failures)
        _same(manifest.get("status"),
              "offline-built experimental image; not device-boot validated",
              "package.manifest.status", failures)
        _same(manifest.get("root_selection", {}).get("runtime_selection_status"),
              "unverified", "package.manifest.root_selection.runtime_selection_status",
              failures)
        coverage = provenance.get("trust_cache", {}).get("combined", {}).get("coverage", {})
        _same(coverage.get("coverage"), "complete",
              "package.trust_cache.combined.coverage.coverage", failures)
        _same(coverage.get("staged_macho_count"), 58,
              "package.trust_cache.combined.coverage.staged_macho_count", failures)
    kernel_sha = manifest.get("kernel_sha256")
    image_sha = manifest.get("boot_image_sha256")
    _sha256_field(kernel_sha, "package.manifest.kernel_sha256", failures)
    _sha256_field(image_sha, "package.manifest.boot_image_sha256", failures)
    if not kernel_path.is_file():
        failures.append(f"package: missing {kernel_path.relative_to(root).as_posix()}")
    if not image_path.is_file():
        failures.append(f"package: missing {image_path.relative_to(root).as_posix()}")
    actual_kernel = sha256(kernel_path) if kernel_path.is_file() else None
    actual_image = sha256(image_path) if image_path.is_file() else None
    if isinstance(kernel_sha, str) and actual_kernel != kernel_sha:
        failures.append("package.manifest.kernel_sha256 does not match kernel-packed.macho")
    if isinstance(image_sha, str) and actual_image != image_sha:
        failures.append("package.manifest.boot_image_sha256 does not match boot3.img")
    return actual_kernel, actual_image


def validate_contract(
    contract: dict[str, Any],
    *,
    contract_path: Path,
    package_root: Path,
    probe_root: Path,
    expected_source_sha: str,
    package_metadata: dict[str, str],
    probe_metadata: dict[str, str],
    expected_branch: str,
) -> list[str]:
    failures: list[str] = []
    probe_sums = _parse_sums(probe_root / "SHA256SUMS", probe_root, failures)
    contract_relative: str | None = None
    try:
        contract_relative = contract_path.resolve().relative_to(probe_root.resolve()).as_posix()
    except ValueError:
        failures.append("contract path must stay inside probe bundle root")
    else:
        contract_digest = sha256(contract_path) if contract_path.is_file() else None
        if contract_relative not in probe_sums:
            failures.append("probe contract is not bound by SHA256SUMS")
        elif contract_digest != probe_sums[contract_relative]:
            failures.append("probe contract SHA256SUMS entry does not match content")
    source = contract.get("source")
    if not isinstance(source, dict):
        failures.append("source must be an object")
    else:
        _same(source.get("commit"), expected_source_sha, "source.commit", failures)
    bindings = contract.get("artifact_bindings")
    if not isinstance(bindings, dict):
        failures.append("artifact_bindings must be an object")
        bindings = {}
    package_binding = bindings.get("package")
    if not isinstance(package_binding, dict):
        failures.append("artifact_bindings.package must be an object")
    else:
        for field in ("run_id", "artifact_id", "name", "digest"):
            _same(
                package_binding.get(field),
                package_metadata[field],
                f"artifact_bindings.package.{field}",
                failures,
            )
    if "probe" in bindings:
        failures.append(
            "artifact_bindings.probe must be omitted; probe identity is bound by the Actions API"
        )

    package_kernel, package_image = _validate_package(package_root, expected_source_sha, failures)
    probe = contract.get("probe")
    if not isinstance(probe, dict):
        failures.append("probe must be an object")
        probe = {}
    paths: set[str] = set()
    for name in REQUIRED_EVIDENCE:
        path = _check_nonempty_file(
            probe_root,
            probe_sums,
            probe.get(name),
            f"probe.{name}",
            failures,
        )
        if path is not None:
            relative = path.relative_to(probe_root.resolve()).as_posix()
            if relative in paths:
                failures.append(f"probe.{name}: capture path must be unique")
            paths.add(relative)
    record_map = probe.get("record_map")
    if not isinstance(record_map, dict) or not record_map:
        failures.append("probe.record_map must be a non-empty object")
    else:
        for name, item in record_map.items():
            if not isinstance(item, dict):
                failures.append(f"probe.record_map.{name} must be an object")
                continue
            for field in ("carrier", "slot", "offset", "width"):
                if field not in item:
                    failures.append(f"probe.record_map.{name}.{field} is required")
            try:
                offset = int(item.get("offset"), 0) if isinstance(item.get("offset"), str) else int(item.get("offset"))
                width = int(item.get("width"), 0) if isinstance(item.get("width"), str) else int(item.get("width"))
                slot = int(item.get("slot"), 0) if isinstance(item.get("slot"), str) else int(item.get("slot"))
                if slot < 0 or offset < 0 or width <= 0 or width not in {1, 2, 4, 8} or offset % width:
                    raise ValueError
            except (TypeError, ValueError):
                failures.append(f"probe.record_map.{name} has invalid slot/offset/width alignment")
    kernel_sha = probe.get("kernel_sha256")
    package_sha = probe.get("package_sha256")
    _sha256_field(kernel_sha, "probe.kernel_sha256", failures)
    _sha256_field(package_sha, "probe.package_sha256", failures)
    if package_kernel and kernel_sha != package_kernel:
        failures.append("probe.kernel_sha256 does not match package kernel")
    if package_image and package_sha != package_image:
        failures.append("probe.package_sha256 does not match package image")

    controls = contract.get("controls")
    if not isinstance(controls, dict):
        failures.append("controls must be an object")
        controls = {}
    for name in ("positive", "negative"):
        control = controls.get(name)
        if not isinstance(control, dict) or control.get("status") != "CONFIRMED":
            failures.append(f"controls.{name}.status must be CONFIRMED")
            continue
        path = _check_control_file(
            probe_root,
            probe_sums,
            control,
            f"controls.{name}",
            failures,
        )
        if path is not None:
            relative = path.relative_to(probe_root.resolve()).as_posix()
            if relative in paths:
                failures.append(f"controls.{name}: evidence path must be unique")
            paths.add(relative)
    if contract_relative is not None and contract_relative in probe_sums:
        paths.add(contract_relative)
    undeclared = sorted(set(probe_sums) - paths)
    for relative in undeclared:
        failures.append(f"probe bundle contains unbound file {relative}")
    run = contract.get("run")
    if not isinstance(run, dict):
        failures.append("run must be an object")
        run = {}
    if run.get("device_run_allowed") is not False:
        failures.append("run.device_run_allowed must remain false")
    if run.get("retry_same_inputs") is not False:
        failures.append("run.retry_same_inputs must be false")
    if run.get("runs") != 1:
        failures.append("run.runs must equal 1")
    verdict = contract.get("verdict")
    if not isinstance(verdict, dict) or verdict.get("status") not in {"offline-only", "UNVERIFIED", "INCONCLUSIVE"}:
        failures.append("verdict.status must remain offline-only, UNVERIFIED, or INCONCLUSIVE")
    return failures


def validate(
    *,
    contract_path: Path,
    package_root: Path,
    package_artifact_path: Path,
    package_run_path: Path,
    probe_root: Path,
    probe_artifact_path: Path,
    probe_run_path: Path,
    expected_source_sha: str,
    expected_branch: str,
    package_run_id: str,
    package_artifact_id: str,
    package_artifact_name: str,
    package_artifact_digest: str,
    probe_run_id: str,
    probe_artifact_id: str,
    probe_artifact_name: str,
    probe_artifact_digest: str,
) -> list[str]:
    failures: list[str] = []
    if not COMMIT_RE.fullmatch(expected_source_sha):
        failures.append("expected_source_sha must be a full lowercase commit SHA")
    if not expected_branch:
        failures.append("expected_branch must be non-empty")
    package_artifact = read_json(package_artifact_path)
    package_run = read_json(package_run_path)
    probe_artifact = read_json(probe_artifact_path)
    probe_run = read_json(probe_run_path)
    failures.extend(validate_artifact_binding(
        package_artifact, package_run, role="package",
        expected_run_id=package_run_id, expected_artifact_id=package_artifact_id,
        expected_name=package_artifact_name, expected_digest=package_artifact_digest,
        expected_source_sha=expected_source_sha, expected_branch=expected_branch,
        expected_workflow=PACKAGE_WORKFLOW, expected_job=PACKAGE_JOB,
    ))
    failures.extend(validate_artifact_binding(
        probe_artifact, probe_run, role="probe",
        expected_run_id=probe_run_id, expected_artifact_id=probe_artifact_id,
        expected_name=probe_artifact_name, expected_digest=probe_artifact_digest,
        expected_source_sha=expected_source_sha, expected_branch=expected_branch,
        expected_workflow=PROBE_WORKFLOW, expected_job=PROBE_JOB,
    ))
    failures.extend(validate_contract(
        read_json(contract_path),
        contract_path=contract_path,
        package_root=package_root, probe_root=probe_root,
        expected_source_sha=expected_source_sha, expected_branch=expected_branch,
        package_metadata={"run_id": package_run_id, "artifact_id": package_artifact_id,
                          "name": package_artifact_name, "digest": package_artifact_digest},
        probe_metadata={"run_id": probe_run_id, "artifact_id": probe_artifact_id,
                        "name": probe_artifact_name, "digest": probe_artifact_digest},
    ))
    return failures


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("package-artifact", "package-run", "probe-artifact", "probe-run", "contract",
                 "package-root", "probe-root"):
        parser.add_argument(f"--{name}", type=Path, required=True)
    parser.add_argument("--expected-source-sha", required=True)
    parser.add_argument("--expected-branch", required=True)
    for name in (
        "package-run-id", "package-artifact-id", "package-artifact-name", "package-artifact-digest",
        "probe-run-id", "probe-artifact-id", "probe-artifact-name", "probe-artifact-digest",
    ):
        parser.add_argument(f"--{name}", required=True)
    args = parser.parse_args()
    try:
        failures = validate(
            contract_path=args.contract, package_root=args.package_root,
            package_artifact_path=args.package_artifact, package_run_path=args.package_run,
            probe_root=args.probe_root, probe_artifact_path=args.probe_artifact,
            probe_run_path=args.probe_run,
            expected_source_sha=args.expected_source_sha,
            expected_branch=args.expected_branch, package_run_id=args.package_run_id,
            package_artifact_id=args.package_artifact_id, package_artifact_name=args.package_artifact_name,
            package_artifact_digest=args.package_artifact_digest, probe_run_id=args.probe_run_id,
            probe_artifact_id=args.probe_artifact_id, probe_artifact_name=args.probe_artifact_name,
            probe_artifact_digest=args.probe_artifact_digest,
        )
    except (OSError, ValueError, json.JSONDecodeError) as exc:
        failures = [f"cannot read probe contract inputs: {exc}"]
    result = {"ok": not failures, "device_run_allowed": False, "failures": failures}
    print(json.dumps(result, ensure_ascii=False, indent=2))
    return 0 if not failures else 1


if __name__ == "__main__":
    sys.exit(main())
