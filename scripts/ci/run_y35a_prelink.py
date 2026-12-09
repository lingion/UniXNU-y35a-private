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
COALESCED_PRELINK_SEGMENTS = (
    "__PRELINK_TEXT",
    "__PLK_TEXT_EXEC",
    "__PLK_DATA_CONST",
    "__PRELINK_DATA",
)
COMPONENT_SEGMENT_TO_COALESCED = {
    "__TEXT": ("__PRELINK_TEXT", "__PRELINK_TEXT"),
    "__TEXT_EXEC": ("__PLK_TEXT_EXEC", "__PLK_TEXT_EXEC"),
    "__DATA_CONST": ("__PLK_DATA_CONST", "__PLK_DATA_CONST"),
    "__DATA": ("__PRELINK_DATA", "__PRELINK_DATA"),
}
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


def load_prelink_planner(xnu_prelink: Path):
    module_path = xnu_prelink.resolve(strict=True) / "native_prelink.py"
    spec = importlib.util.spec_from_file_location("y35a_pinned_native_prelink", module_path)
    if spec is None or spec.loader is None:
        raise RuntimeError(f"cannot load pinned prelink planner: {module_path}")
    planner = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(planner)
    return planner


def derive_prelink_layout(
    native_data: bytes,
    original_data: bytes,
    xnu_prelink: Path | None = None,
    *,
    macho_parser=None,
) -> dict:
    """Place the original prelink ranges at the native kernel's reserved base.

    XNU 4903 links an empty ``__PRELINK_TEXT`` placeholder at the address passed
    to ``-segaddr,__PRELINK_TEXT``.  The original 16G102 cache has the same
    coalesced layout at a different base.  A single slide derived from those
    two actual segment commands preserves every inter-segment offset; a
    user-selected slide or a zero-slide default can put KEXTs over native code.
    """

    if macho_parser is None:
        if xnu_prelink is None:
            raise ValueError("pinned XnuPrelink path or Mach-O parser is required")
        macho_parser = load_prelink_planner(xnu_prelink).macho
    native = macho_parser(native_data)
    original = macho_parser(original_data)

    def one(segments: list[dict], name: str, image: str) -> dict:
        matches = [segment for segment in segments if segment["name"] == name]
        if len(matches) != 1:
            raise ValueError(f"{image} must contain exactly one {name} segment; found {len(matches)}")
        return matches[0]

    native_anchor = one(native["segments"], "__PRELINK_TEXT", "native kernel")
    original_anchor = one(original["segments"], "__PRELINK_TEXT", "original kernelcache")
    if native_anchor["size"] != 0:
        raise ValueError("native __PRELINK_TEXT is not an empty reservation")
    if original_anchor["size"] == 0:
        raise ValueError("original __PRELINK_TEXT has no mapped range")

    slide = native_anchor["va"] - original_anchor["va"]
    if slide % 4096:
        raise ValueError(f"placeholder-derived prelink slide is not 4K aligned: {slide:#x}")

    placements = []
    for name in COALESCED_PRELINK_SEGMENTS:
        source = one(original["segments"], name, "original kernelcache")
        reservation = one(native["segments"], name, "native kernel")
        if source["size"] == 0:
            raise ValueError(f"original {name} range is empty")
        if reservation["size"] != 0:
            raise ValueError(f"native {name} is not an empty reservation")
        if len(reservation.get("sections", [])) != 1:
            raise ValueError(f"native {name} reservation must contain exactly one section slot")
        start = source["va"] + slide
        end = start + source["size"]
        if start < 0 or end <= start or end > 1 << 64:
            raise ValueError(f"placeholder-derived {name} range is outside 64-bit address space")
        if start % 4096 or source["size"] % 4096:
            raise ValueError(f"placeholder-derived {name} range is not 4K aligned")
        collisions = [segment for segment in native["segments"]
                      if segment["size"]
                      and start < segment["va"] + segment["size"]
                      and segment["va"] < end]
        if collisions:
            other = collisions[0]
            raise ValueError(
                f"placeholder-derived {name} range {start:#x}-{end:#x} collides "
                f"with native {other['name']} {other['va']:#x}-"
                f"{other['va'] + other['size']:#x}"
            )
        placements.append({
            "name": name,
            "original_va": source["va"],
            "native_reservation_va": reservation["va"],
            "mapped_va": start,
            "size": source["size"],
            "mapped_end": end,
        })

    ordered_placements = sorted(placements, key=lambda item: item["mapped_va"])
    for left, right in zip(ordered_placements, ordered_placements[1:]):
        if left["mapped_end"] > right["mapped_va"]:
            raise ValueError(f"placeholder-derived ranges overlap: {left['name']} and {right['name']}")

    return {
        "status": "passed",
        "policy": "native-empty-__PRELINK_TEXT-anchor",
        "anchor": {
            "segment": "__PRELINK_TEXT",
            "original_va": original_anchor["va"],
            "native_reserved_va": native_anchor["va"],
        },
        "slide": slide,
        "slide_hex": f"{slide:#x}",
        "mapped_ranges": placements,
        "native_segment_collisions": 0,
    }


def verify_emitted_prelink_layout(candidate_data: bytes, layout: dict, macho_parser) -> dict:
    """Confirm the emitter used each CI-derived coalesced range exactly."""
    image = macho_parser(candidate_data)
    emitted = []
    for expected in layout["mapped_ranges"]:
        matches = [segment for segment in image["segments"] if segment["name"] == expected["name"]]
        if len(matches) != 1:
            raise ValueError(
                f"emitted candidate must contain exactly one {expected['name']} segment; "
                f"found {len(matches)}"
            )
        actual = matches[0]
        if actual["va"] != expected["mapped_va"] or actual["size"] != expected["size"]:
            raise ValueError(
                f"emitted {expected['name']} geometry differs from placeholder-derived layout: "
                f"expected={expected['mapped_va']:#x}/{expected['size']:#x}, "
                f"actual={actual['va']:#x}/{actual['size']:#x}"
            )
        emitted.append({"name": expected["name"], "va": actual["va"], "size": actual["size"]})
    return {"status": "passed", "segments": emitted}


def audit_component_placement(
    xnu_prelink: Path,
    kernel: Path,
    kernelcache: Path,
    roots: list[str],
    slide: int,
    layout: dict,
) -> dict:
    """Record the selected KEXT segment ranges and every native collision witness."""
    planner = load_prelink_planner(xnu_prelink)
    native_data = kernel.resolve(strict=True).read_bytes()
    original_data = kernelcache.resolve(strict=True).read_bytes()
    try:
        native = planner.macho(native_data)
        original = planner.macho(original_data)
        parent = original["segments"]
        info = next(segment for segment in parent if segment["name"] == "__PRELINK_INFO")
        info_offset = planner.backed_offset(parent, info["va"], info["filesize"], len(original_data))
        metadata = planner.unserialize_xml(original_data[info_offset:info_offset + info["filesize"]])
        entries = {}
        for entry in metadata["_PrelinkInfoDictionary"]:
            identifier = entry["CFBundleIdentifier"]
            if identifier in entries:
                raise ValueError(f"duplicate prelink component {identifier}")
            entries[identifier] = entry

        selected: set[str] = set()
        interfaces: set[str] = set()
        missing_dependencies = []
        pending = list(roots)
        while pending:
            identifier = pending.pop()
            if identifier in selected or identifier in interfaces:
                continue
            entry = entries.get(identifier)
            if entry is None:
                missing_dependencies.append(identifier)
                continue
            if entry.get("OSKernelResource") is True:
                interfaces.add(identifier)
                continue
            selected.add(identifier)
            pending.extend(entry.get("OSBundleLibraries") or {})

        source_segments = {segment["name"]: segment for segment in parent}
        mapped_ranges = {item["name"]: item for item in layout["mapped_ranges"]}
        native_segments = [segment for segment in native["segments"] if segment["size"]]
        modules = {}
        all_component_extents = []
        for identifier, entry in entries.items():
            if entry.get("OSKernelResource") is True:
                continue
            va = entry.get("_PrelinkExecutableLoadAddr")
            if va is None or not entry.get("_PrelinkExecutableSize"):
                continue
            header = planner.backed_offset(parent, va, 32, len(original_data))
            module = planner.macho(original_data, header)
            if module["kind"] != 11:
                raise ValueError(f"prelink component {identifier} is not MH_KEXT_BUNDLE")
            modules[identifier] = module
            for segment in module["segments"]:
                if segment["size"] and segment["name"] != "__LINKEDIT":
                    all_component_extents.append({
                        "component": identifier,
                        "segment": segment["name"],
                        "start": segment["va"],
                        "end": segment["va"] + segment["size"],
                    })
        all_component_extents.sort(key=lambda item: (item["start"], item["end"], item["component"]))
        component_overlaps = []
        for index, left in enumerate(all_component_extents):
            for right in all_component_extents[index + 1:]:
                if right["start"] >= left["end"]:
                    break
                component_overlaps.append({
                    "left": left,
                    "right": right,
                    "intersection_start": max(left["start"], right["start"]),
                    "intersection_end": min(left["end"], right["end"]),
                })
        component_segments = []
        collisions = []
        unmapped_segments = []
        outside_coalesced_ranges = []
        for identifier in sorted(selected):
            module = modules.get(identifier)
            if module is None:
                continue
            for segment in module["segments"]:
                if not segment["size"] or segment["name"] == "__LINKEDIT":
                    continue
                mapping = COMPONENT_SEGMENT_TO_COALESCED.get(segment["name"])
                record = {
                    "component": identifier,
                    "segment": segment["name"],
                    "original_va": segment["va"],
                    "rebased_va": segment["va"] + slide,
                    "size": segment["size"],
                }
                component_segments.append(record)
                if mapping is None:
                    unmapped_segments.append(record)
                    continue
                coalesced_name, source_name = mapping
                source = source_segments.get(source_name)
                mapped = mapped_ranges.get(coalesced_name)
                if source is None or mapped is None:
                    unmapped_segments.append(record)
                    continue
                segment_end = segment["va"] + segment["size"]
                if segment["va"] < source["va"] or segment_end > source["va"] + source["size"]:
                    outside_coalesced_ranges.append({
                        **record,
                        "coalesced_segment": source_name,
                        "coalesced_original_va": source["va"],
                        "coalesced_size": source["size"],
                    })
                for native_segment in native_segments:
                    native_end = native_segment["va"] + native_segment["size"]
                    rebased_end = record["rebased_va"] + segment["size"]
                    if record["rebased_va"] < native_end and native_segment["va"] < rebased_end:
                        collisions.append({
                            **record,
                            "native_segment": native_segment["name"],
                            "native_va": native_segment["va"],
                            "native_size": native_segment["size"],
                            "intersection_start": max(record["rebased_va"], native_segment["va"]),
                            "intersection_end": min(rebased_end, native_end),
                        })
        return {
            "status": "passed" if not (
                missing_dependencies or collisions or unmapped_segments or outside_coalesced_ranges
                or component_overlaps or not component_segments
            ) else "failed",
            "roots": list(roots),
            "selected_components": sorted(selected),
            "kernel_interfaces": sorted(interfaces),
            "slide": slide,
            "segment_count": len(component_segments),
            "component_segments": component_segments,
            "prelinked_component_overlap_count": len(component_overlaps),
            "prelinked_component_overlaps": component_overlaps,
            "collision_count": len(collisions),
            "collisions": collisions,
            "unmapped_segment_count": len(unmapped_segments),
            "unmapped_segments": unmapped_segments,
            "outside_coalesced_range_count": len(outside_coalesced_ranges),
            "outside_coalesced_ranges": outside_coalesced_ranges,
            "missing_dependency_count": len(missing_dependencies),
            "missing_dependencies": missing_dependencies,
        }
    except Exception as error:
        return {"status": "failed", "error": f"{type(error).__name__}: {error}"}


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
                                 roots: list[str], slide: int = 0,
                                 planner_revision: str = "f876e3ee62e18fc06653dd75ed7dafcfb3950ac0") -> dict:
    """Inventory every unresolved/ambiguous kernel import before emitter stops at the first."""
    planner = load_prelink_planner(xnu_prelink)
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
        "planner_revision": planner_revision,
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
            "slide": None,
        },
        "prelink_layout": {"status": "pending"},
        "log": log_path.name,
    }
    report_path.write_text(json.dumps(report, indent=2, sort_keys=True) + "\n")
    work_dir: Path | None = None
    try:
        work_dir = Path(tempfile.mkdtemp(prefix="y35a-prelink-", dir=output.parent))
        cache, cache_report = extract_kernelcache(args.ipsw.resolve(strict=True), args.config, work_dir)
        tool_root = args.xnu_prelink.resolve(strict=True)
        prelink_layout = derive_prelink_layout(
            args.kernel.resolve(strict=True).read_bytes(), cache.resolve(strict=True).read_bytes(),
            tool_root,
        )
        slide = prelink_layout["slide"]
        report["prelink_layout"] = prelink_layout
        report["xnu_prelink"]["slide"] = slide
        component_layout = audit_component_placement(
            tool_root, args.kernel, cache, roots, slide, prelink_layout,
        )
        report["component_layout"] = component_layout
        report_path.write_text(json.dumps(report, indent=2, sort_keys=True) + "\n")
        if component_layout["status"] != "passed":
            raise RuntimeError(
                "selected component placement failed; see component_layout in prelink-report.json")
        binding_closure = audit_kernel_binding_closure(
            tool_root, args.kernel, cache, roots, slide=slide,
            planner_revision=args.xnu_prelink_revision,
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
            "--slide", str(slide),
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
        report["prelink_layout"]["emitted"] = verify_emitted_prelink_layout(
            candidate.resolve(strict=True).read_bytes(),
            prelink_layout,
            load_prelink_planner(tool_root).macho,
        )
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
    parser.add_argument("--root", action="append")
    parser.add_argument("--early-security-init", action="append", default=[])
    return run(parser.parse_args())


if __name__ == "__main__":
    raise SystemExit(main())
