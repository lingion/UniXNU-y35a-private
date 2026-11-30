#!/usr/bin/env python3
"""Run the pinned XnuPrelink emitter against an exact CI native kernel.

This is an offline diagnostic stage.  It never marks a candidate bootable or
runtime qualified; a successful run only proves that the prelink tool could
construct a provenance-bound candidate from the selected kernelcache.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import os
from pathlib import Path
import plistlib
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


def run(args: argparse.Namespace) -> int:
    output = args.output.resolve()
    output.mkdir(parents=True, exist_ok=False)
    log_path = output / "prelink.log"
    report_path = output / "prelink-report.json"
    roots = args.root or [
        "com.apple.driver.AppleARMPlatform",
        "com.apple.driver.AppleMobileFileIntegrity",
        "com.apple.filesystems.apfs",
    ]
    report = {
        "schema": 1,
        "status": "running",
        "candidate_kind": "offline-prelink-diagnostic",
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
    try:
        with tempfile.TemporaryDirectory(prefix="y35a-prelink-", dir=output.parent) as temp:
            work = Path(temp)
            cache, cache_report = extract_kernelcache(args.ipsw.resolve(strict=True), args.config, work)
            tool_root = args.xnu_prelink.resolve(strict=True)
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
                "native_kernel": {
                    "path": args.kernel.name,
                    "bytes": args.kernel.stat().st_size,
                    "sha256": sha256(args.kernel),
                },
                "kernelcache": cache_report,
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
