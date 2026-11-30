#!/usr/bin/env python3
"""Run the pinned XnuPrelink emitter against an exact CI native kernel.

This is an offline diagnostic stage.  It never marks a candidate bootable or
runtime qualified; a successful run only proves that the prelink tool could
construct a provenance-bound candidate from the selected kernelcache.
"""

from __future__ import annotations

import argparse
import hashlib
import importlib.util
import json
import os
from pathlib import Path
import plistlib
import shutil
import struct
import subprocess
import sys
import tempfile
import zipfile


ROOT = Path(__file__).resolve().parents[2]
ARM64_CPU_TYPE = 0x0100000C
MACHO64_LE_MAGIC = b"\xcf\xfa\xed\xfe"
FAT_MAGIC = b"\xca\xfe\xba\xbe"
sys.path.insert(0, str(ROOT / "scripts/ci"))
sys.path.insert(0, str(ROOT / "scripts"))
from extract_ios12_package_inputs import file_hashes, select_identity  # noqa: E402
from unixnu.complzss import decode_complzss  # noqa: E402
from unixnu.ipsw import im4p_payload  # noqa: E402


def sha256(path: Path) -> str:
    return file_hashes(path)["sha256"]


def select_arm64_macho(data: bytes) -> bytes:
    """Select one bounded ARM64 Mach-O 64-bit slice from a thin or fat image."""
    if data.startswith(FAT_MAGIC):
        if len(data) < 8:
            raise ValueError("fat Mach-O is shorter than its header")
        count = struct.unpack_from(">I", data, 4)[0]
        table_end = 8 + 20 * count
        if count < 1 or table_end > len(data):
            raise ValueError(f"fat Mach-O architecture table is truncated: count={count}")
        entries = []
        for index in range(count):
            cpu_type, _, offset, size, _ = struct.unpack_from(">5I", data, 8 + 20 * index)
            end = offset + size
            if size < 32 or offset < table_end or end > len(data):
                raise ValueError(
                    f"fat Mach-O slice {index} has an invalid range: offset={offset}, size={size}"
                )
            entries.append((offset, end))
        for left, right in zip(sorted(entries), sorted(entries)[1:]):
            if left[1] > right[0]:
                raise ValueError("fat Mach-O slices overlap")
        arm64_entries = []
        for index in range(count):
            cpu_type, _, offset, size, _ = struct.unpack_from(">5I", data, 8 + 20 * index)
            if cpu_type == ARM64_CPU_TYPE:
                arm64_entries.append(data[offset:offset + size])
        if len(arm64_entries) != 1:
            raise ValueError(f"expected one fat ARM64 slice, found {len(arm64_entries)}")
        selected = arm64_entries[0]
    else:
        selected = data

    if len(selected) < 32 or selected[:4] != MACHO64_LE_MAGIC:
        raise ValueError(
            f"decompressed kernelcache is not a complete little-endian Mach-O 64-bit image: "
            f"bytes={len(selected)}, magic={selected[:8].hex()}"
        )
    cpu_type = struct.unpack_from("<I", selected, 4)[0]
    if cpu_type != ARM64_CPU_TYPE:
        raise ValueError(f"decompressed Mach-O CPU type is not ARM64: 0x{cpu_type:08x}")
    return selected


def validate_arm64_kernelcache(data: bytes, *, expected_bytes: int, expected_sha256: str) -> tuple[bytes, dict]:
    selected = select_arm64_macho(data)
    actual_sha256 = hashlib.sha256(selected).hexdigest()
    if len(selected) != expected_bytes or actual_sha256 != expected_sha256:
        raise ValueError(
            "decompressed 16G102 ARM64 kernelcache identity mismatch: "
            f"expected={expected_bytes}/{expected_sha256}, "
            f"actual={len(selected)}/{actual_sha256}"
        )
    return selected, {
        "bytes": len(selected),
        "sha256": actual_sha256,
        "cpu_type": f"0x{ARM64_CPU_TYPE:08x}",
    }


def arm64_kernelcache(
    payload: bytes,
    work: Path,
    *,
    expected_bytes: int,
    expected_sha256: str,
) -> tuple[Path, dict]:
    payload_sha = hashlib.sha256(payload).hexdigest()
    if payload.startswith(b"complzss"):
        try:
            data, decoder_report = decode_complzss(payload)
            decoder_report["decoder_source"] = "scripts/unixnu/complzss.py"
            decoder_report["decoder_source_sha256"] = sha256(ROOT / "scripts/unixnu/complzss.py")
            decoder_report["decoder_requirements_sha256"] = sha256(ROOT / "ci/requirements-prelink.txt")
            decoder_report["decoder_build_requirements_sha256"] = sha256(
                ROOT / "ci/requirements-prelink-build.txt")
        except Exception as error:
            raise RuntimeError(
                f"legacy complzss kernelcache decode failed: bytes={len(payload)} "
                f"sha256={payload_sha} magic={payload[:8].hex()}: {error}"
            ) from error
    elif payload[:4] in (b"bvx1", b"bvx2", b"bvxn"):
        packed = work / "kernelcache.lzfse"
        fat = work / "kernelcache.fat"
        packed.write_bytes(payload)
        result = subprocess.run(
            ["/usr/bin/compression_tool", "-decode", "-a", "lzfse", "-i", str(packed), "-o", str(fat)],
            capture_output=True,
            text=True,
            check=False,
        )
        if result.returncode:
            raise RuntimeError(
                f"compression_tool LZFSE decode failed with exit {result.returncode}; "
                f"payload_bytes={len(payload)} payload_sha256={payload_sha} "
                f"magic={payload[:8].hex()}\nstdout:\n{result.stdout}\nstderr:\n{result.stderr}"
            )
        data = fat.read_bytes()
        decoder_report = {
            "format": "lzfse",
            "input_bytes": len(payload),
            "input_sha256": payload_sha,
            "magic_hex": payload[:8].hex(),
            "decoder": "/usr/bin/compression_tool",
            "output_bytes": len(data),
            "output_sha256": hashlib.sha256(data).hexdigest(),
        }
    else:
        raise ValueError(
            f"unsupported 16G102 KernelCache payload format: bytes={len(payload)} "
            f"sha256={payload_sha} magic={payload[:8].hex()}"
        )
    data, macho_report = validate_arm64_kernelcache(
        data, expected_bytes=expected_bytes, expected_sha256=expected_sha256,
    )
    decoder_report["arm64_macho"] = macho_report
    output = work / "kernelcache.decompressed"
    output.write_bytes(data)
    return output, decoder_report


def extract_kernelcache(ipsw: Path, config_path: Path, work: Path) -> tuple[Path, dict]:
    config = json.loads(config_path.read_text())
    firmware = config["firmware"]
    archive_hashes = file_hashes(ipsw)
    if archive_hashes["size"] != firmware["size"] or archive_hashes["sha256"] != firmware["sha256"]:
        raise ValueError("IPSW does not match the pinned 16G102 size/SHA-256")
    with zipfile.ZipFile(ipsw) as archive:
        manifest = plistlib.loads(archive.read("BuildManifest.plist"))
        identity = select_identity(manifest, firmware)
        member = identity["Manifest"]["KernelCache"]["Info"]["Path"]
        packed_im4p = archive.read(member)
    kernelcache_contract = firmware["kernelcache"]
    cache, decoder_report = arm64_kernelcache(
        im4p_payload(packed_im4p),
        work,
        expected_bytes=kernelcache_contract["decompressed_arm64_bytes"],
        expected_sha256=kernelcache_contract["decompressed_arm64_sha256"],
    )
    return cache, {
        "member": member,
        "bytes": cache.stat().st_size,
        "sha256": sha256(cache),
        "decoder": decoder_report,
        "ipsw": archive_hashes,
        "identity": {
            "product": firmware["product"],
            "device_class": firmware["device_class"],
            "version": firmware["version"],
            "build": firmware["build"],
        },
    }


def audit_kernel_binding_closure(xnu_prelink: Path, kernel: Path, kernelcache: Path,
                                 roots: list[str], slide: int = 0) -> dict:
    """Inventory every unresolved/ambiguous kernel import before emitter stops at the first."""
    module_path = xnu_prelink.resolve(strict=True) / "native_prelink.py"
    spec = importlib.util.spec_from_file_location("y35a_pinned_native_prelink", module_path)
    if spec is None or spec.loader is None:
        raise RuntimeError(f"cannot load pinned prelink planner: {module_path}")
    planner = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(planner)
    native_data = kernel.resolve(strict=True).read_bytes()
    original_data = kernelcache.resolve(strict=True).read_bytes()
    native_image = planner.macho(native_data)
    native_text = next((segment for segment in native_image["segments"]
                        if segment["name"] == "__TEXT" and segment["size"] > 0), None)
    if native_text is None:
        raise RuntimeError("native kernel has no mapped __TEXT fallback segment for closure inventory")
    unresolved: dict[tuple[int, tuple[str, ...], tuple[int, ...]], dict] = {}
    original_unique = planner.unique_kernel_binding

    def collect_binding(address, original_exports, native_by_name):
        names = tuple(original_exports.get(address, []))
        choices = tuple(sorted({candidate for name in names
                                for candidate in native_by_name.get(name, set())}))
        if len(choices) == 1:
            return original_unique(address, original_exports, native_by_name)
        key = (address, names, choices)
        entry = unresolved.setdefault(key, {
            "target_address": hex(address),
            "original_symbols": list(names),
            "native_candidates": [hex(candidate) for candidate in choices],
            "resolution": "missing" if not choices else "ambiguous",
            "occurrences": 0,
        })
        entry["occurrences"] += 1
        # The placeholder only lets the read-only planner finish its inventory. It is
        # never emitted or consumed; any unresolved entry rejects before the emitter.
        return native_text["va"]

    planner.unique_kernel_binding = collect_binding
    planner_error = None
    try:
        planned = planner.plan(native_data, original_data, roots, slide)
    except Exception as error:
        planned = None
        planner_error = f"{type(error).__name__}: {error}"
    finally:
        planner.unique_kernel_binding = original_unique
    entries = sorted(unresolved.values(), key=lambda item: (item["target_address"], item["original_symbols"]))
    selected_components = set()
    if planned is not None:
        selected_components.update(planned["components"])
        selected_components.update(planned.get("codeless_components", []))
    return {
        "planner_revision": "f876e3ee62e18fc06653dd75ed7dafcfb3950ac0",
        "roots": list(roots),
        "slide": slide,
        "inventory_complete": planned is not None,
        "planner_error": planner_error,
        "selected_components": planned["components"] if planned is not None else [],
        "original_amfi_component_selected": (
            "com.apple.driver.AppleMobileFileIntegrity" in selected_components
            if planned is not None else None),
        "kernel_interfaces": planned["kernel_interfaces"] if planned is not None else [],
        "pointer_counts_with_unresolved_placeholders": (
            planned["pointer_counts"] if planned is not None else None),
        "unresolved_count": sum(item["resolution"] == "missing" for item in entries),
        "ambiguous_count": sum(item["resolution"] == "ambiguous" for item in entries),
        "unresolved_reference_count": sum(
            item["occurrences"] for item in entries if item["resolution"] == "missing"),
        "ambiguous_reference_count": sum(
            item["occurrences"] for item in entries if item["resolution"] == "ambiguous"),
        "unresolved_bindings": entries,
        "placeholder_bindings_emitted": False,
        "loadable": False,
        "runtime_qualified": False,
    }


def run(args: argparse.Namespace) -> int:
    output = args.output.resolve()
    output.mkdir(parents=True, exist_ok=False)
    log_path = output / "prelink.log"
    report_path = output / "prelink-report.json"
    roots = args.root or [
        "com.apple.driver.AppleARMPlatform",
        "com.apple.filesystems.apfs",
    ]
    report = {
        "schema": 1,
        "status": "running",
        "candidate_kind": "offline-prelink-diagnostic",
        "phase_a_amfi": {
            "kind": "bounded-kernel-policy-hack",
            "policy_name": "AMFI",
            "allowed_pid": 1,
            "allowed_request": 0x5A,
            "original_amfi_kext_selected": False,
            "vnode_signature_bypass": False,
            "runtime_qualified": False,
        },
        "qualification": {
            "bootable": False,
            "device_ready": False,
            "runtime_qualified": False,
            "device_run_allowed": False,
            "root_selection_status": "unverified",
            "root_mount_bound": False,
            "card_binding": {"status": "pending"},
            "emmc_fallback_bound": False,
        },
        "native_artifact": {
            "run_id": int(args.native_run_id),
            "head_branch": args.native_head_branch,
            "head_sha": args.native_head_sha,
            "artifact_id": int(args.native_artifact_id),
            "artifact_digest": args.native_artifact_digest,
        },
        "xnu_prelink": {
            "revision": args.xnu_prelink_revision,
            "tool": "emit_prelink.py",
            "roots": roots,
            "early_security_init": args.early_security_init,
        },
        "log": log_path.name,
    }
    report_path.write_text(json.dumps(report, indent=2, sort_keys=True) + "\n")
    work_dir: Path | None = None
    try:
        work_dir = Path(tempfile.mkdtemp(prefix="y35a-prelink-", dir=output.parent))
        cache, cache_report = extract_kernelcache(args.ipsw.resolve(strict=True), args.config, work_dir)
        tool_root = args.xnu_prelink.resolve(strict=True)
        binding_closure = audit_kernel_binding_closure(
            tool_root, args.kernel, cache, roots, slide=args.slide,
        )
        report.update({
            "native_kernel": {
                "path": args.kernel.name,
                "bytes": args.kernel.stat().st_size,
                "sha256": sha256(args.kernel),
            },
            "kernelcache": cache_report,
            "binding_closure": binding_closure,
        })
        report["phase_a_amfi"]["original_amfi_kext_selected"] = (
            binding_closure["original_amfi_component_selected"])
        report_path.write_text(json.dumps(report, indent=2, sort_keys=True) + "\n")
        if not binding_closure["inventory_complete"]:
            raise RuntimeError(
                "prelink planner did not complete its dependency inventory; see prelink-report.json")
        if binding_closure["original_amfi_component_selected"]:
            raise RuntimeError(
                "original AppleMobileFileIntegrity KEXT remains in the selected prelink closure")
        if binding_closure["unresolved_count"] or binding_closure["ambiguous_count"]:
            log_path.write_text(
                "PRELINK BINDING CLOSURE AUDIT\n"
                + json.dumps(binding_closure, indent=2, sort_keys=True)
                + "\n"
            )
            raise RuntimeError(
                "prelink binding closure is incomplete; all unresolved targets are in "
                "prelink-report.json"
            )
        emit = tool_root / "emit_prelink.py"
        if not emit.is_file():
            raise FileNotFoundError(f"pinned XnuPrelink emitter is missing: {emit}")
        command = [
            sys.executable,
            str(emit),
            "--kernel", str(args.kernel.resolve(strict=True)),
            "--prelinked", str(cache),
            "--slide", str(args.slide),
            "--output", str(output / "y35a-prelinked-candidate.macho"),
        ]
        for root in roots:
            command.extend(["--root", root])
        for initializer in args.early_security_init:
            command.extend(["--early-security-init", initializer])
        env = dict(os.environ)
        env["PYTHONPATH"] = str(tool_root)
        result = subprocess.run(command, capture_output=True, text=True, check=False, env=env)
        log_path.write_text(
            "COMMAND\n" + " ".join(command) + "\n\nSTDOUT\n" + result.stdout
            + "\nSTDERR\n" + result.stderr
        )
        report.update({
            "command": command,
            "exit_code": result.returncode,
        })
        report_path.write_text(json.dumps(report, indent=2, sort_keys=True) + "\n")
        if result.returncode:
            raise RuntimeError("XnuPrelink emitter failed; see prelink.log")
        candidate = output / "y35a-prelinked-candidate.macho"
        candidate_report_path = candidate.with_suffix(".json")
        if not candidate.is_file() or not candidate_report_path.is_file():
            raise FileNotFoundError("XnuPrelink emitter did not produce the candidate and its JSON report")
        candidate_report = json.loads(candidate_report_path.read_text())
        candidate_sha = sha256(candidate)
        if (candidate_report.get("candidate_sha256") != candidate_sha
                or candidate_report.get("candidate_bytes") != candidate.stat().st_size
                or candidate_report.get("loadable") is not False
                or candidate_report.get("runtime_qualified") is not False):
            raise ValueError("XnuPrelink candidate report does not bind the offline-only output")
        report["prelink_candidate"] = {
            "path": candidate.name,
            "bytes": candidate.stat().st_size,
            "sha256": candidate_sha,
            "report_path": candidate_report_path.name,
            "report_sha256": sha256(candidate_report_path),
            "loadable": False,
            "runtime_qualified": False,
        }
        report["candidate"] = {
            "path": candidate.name,
            "bytes": candidate.stat().st_size,
            "sha256": candidate_sha,
        }
        report["status"] = "passed"
        report_path.write_text(json.dumps(report, indent=2, sort_keys=True) + "\n")
    except Exception as error:
        report["status"] = "failed"
        report["error"] = str(error)
        if not log_path.exists():
            log_path.write_text(f"Prelink diagnostic failed before tool completion: {error}\n")
        report_path.write_text(json.dumps(report, indent=2, sort_keys=True) + "\n")
        raise
    finally:
        if work_dir is not None:
            shutil.rmtree(work_dir, ignore_errors=True)
    print(json.dumps(json.loads(report_path.read_text()), indent=2, sort_keys=True))
    return 0


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--ipsw", type=Path, required=True)
    parser.add_argument("--kernel", type=Path, required=True)
    parser.add_argument("--xnu-prelink", type=Path, required=True)
    parser.add_argument("--xnu-prelink-revision", required=True)
    parser.add_argument("--native-run-id", required=True)
    parser.add_argument("--native-head-branch", required=True)
    parser.add_argument("--native-head-sha", required=True)
    parser.add_argument("--native-artifact-id", required=True)
    parser.add_argument("--native-artifact-digest", required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--config", type=Path, default=ROOT / "ci/y35a-ci-package-manifest.json")
    parser.add_argument("--slide", type=lambda value: int(value, 0), default=0)
    parser.add_argument("--root", action="append")
    parser.add_argument("--early-security-init", action="append", default=[])
    return run(parser.parse_args())


if __name__ == "__main__":
    raise SystemExit(main())
