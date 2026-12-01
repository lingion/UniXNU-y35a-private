#!/usr/bin/env python3
"""Apply and verify the bounded APFS pre-root source candidate in CI."""

from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
import re
import subprocess
import tempfile


SOURCE_REF = "494ffe1c29d37ca720c37328feb83069c9641b67"
PATCH_PATH = "patches/xnu/native-y35a-apfs-preroot-provider-v2.patch"


def apfs_registration_is_root_capable(*, load_succeeded: bool, match_count: int,
                                      vfsops_present: bool, mountroot_present: bool,
                                      scan_mountroot: bool) -> bool:
    return (load_succeeded is True and match_count == 1 and vfsops_present is True
            and (mountroot_present is True or scan_mountroot is True))


def require_non_deferred_wrapper(source: str) -> None:
    match = re.search(
        r"kern_return_t\s+OSKextLoadKextWithIdentifierNoDefer\s*"
        r"\(\s*const char\s*\*\s*bundle_id\s*\)\s*\{(?P<body>[^{}]*)\}",
        source,
        re.DOTALL,
    )
    if not match:
        raise ValueError("non-deferred APFS KEXT wrapper is missing")
    body = re.sub(r"\s+", " ", match.group("body")).strip()
    if body != (
        "return OSKext::loadKextWithIdentifier(bundle_id, false, false, "
        "kOSKextExcludeNone, kOSKextExcludeAll, NULL);"
    ):
        raise ValueError("APFS KEXT wrapper must use the explicit non-deferred load contract")


def require_apfs_root_capability(source: str) -> None:
    normalized = re.sub(r"\s+", " ", source)
    expected = (
        "if (native_apfs_preroot_load_status == KERN_SUCCESS && "
        "native_apfs_preroot_match_count == 1 && "
        "native_apfs_preroot_vfsops != 0 && "
        "(native_apfs_preroot_mountroot != 0 || "
        "(native_apfs_preroot_vfsflags & VFC_VFSCANMOUNTROOT) != 0)) { "
        "native_apfs_preroot_root_capable = 1;"
    )
    if expected not in normalized:
        raise ValueError("APFS registration must prove operations and root-mount capability")


def require_fail_closed_root_mode(source: str) -> None:
    try:
        start = source.index("bsd_init(void)")
        end = source.index("bsdinit_task(void)", start)
        body = re.sub(r"\s+", " ", source[start:end])
        guard = body.index(
            'if (PE_parse_boot_argn("y35a-apfs-root", &native_apfs_preroot_required, '
            'sizeof(native_apfs_preroot_required))) {')
        open_brace = body.index("{", guard)
        depth = 0
        close_brace = None
        for index in range(open_brace, len(body)):
            if body[index] == "{":
                depth += 1
            elif body[index] == "}":
                depth -= 1
                if depth == 0:
                    close_brace = index
                    break
        if close_brace is None:
            raise ValueError("APFS root-mode guard is not closed")
        guarded_body = body[open_brace + 1:close_brace]
        load = guarded_body.index("native_apfs_preroot_provider_load();")
        failure = guarded_body.index(
            "if (native_apfs_preroot_root_capable != 1) {")
        panic = guarded_body.index(
            'panic("Y35A required APFS root provider unavailable "')
        autoconf = body.index("bsd_autoconf();")
    except ValueError as error:
        raise ValueError("APFS root mode must be fail-closed before root selection when provider validation fails") from error
    if not load < failure < panic or close_brace > autoconf:
        raise ValueError("APFS provider failure is not fail-closed before root selection")
    if body.count("native_apfs_preroot_provider_load();") != 1:
        raise ValueError("APFS provider must be loaded exactly once in the explicit root mode")


def require_pre_root_order(source: str) -> None:
    try:
        start = source.index("bsd_init(void)")
        end = source.index("bsdinit_task(void)", start)
        body = source[start:end]
        positions = [
            body.index("vfsinit();"),
            body.index("native_apfs_preroot_provider_load();"),
            body.index("bsd_autoconf();"),
            body.index("vfs_mountroot()"),
            body.index("mountroot_post_hook()"),
        ]
    except ValueError as error:
        raise ValueError("bsd_init lacks the required pre-root APFS load path") from error
    if positions != sorted(positions):
        raise ValueError("APFS provider load is outside the required pre-root order")
    if body.count("native_apfs_preroot_provider_load();") != 1:
        raise ValueError("APFS provider load must be called exactly once")


def sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1 << 20), b""):
            digest.update(block)
    return digest.hexdigest()


def run(command: list[str], *, cwd: Path | None = None) -> str:
    result = subprocess.run(command, cwd=cwd, capture_output=True, text=True)
    if result.returncode:
        raise SystemExit(
            f"command failed ({result.returncode}): {' '.join(command)}\n"
            f"stdout:\n{result.stdout}\nstderr:\n{result.stderr}"
        )
    return result.stdout


def verify_source(source: str, patch: Path) -> dict[str, object]:
    with tempfile.TemporaryDirectory(prefix="xnu-apfs-preroot-") as directory:
        checkout = Path(directory) / "xnu"
        run(["git", "clone", "--filter=blob:none", "--no-checkout",
             "https://github.com/apple-oss-distributions/xnu.git", str(checkout)])
        run(["git", "-C", str(checkout), "fetch", "--depth=1", "origin", source])
        run(["git", "-C", str(checkout), "checkout", "--detach", source])
        actual = run(["git", "-C", str(checkout), "rev-parse", "HEAD"]).strip()
        if actual != source:
            raise SystemExit(f"XNU source identity mismatch: {actual} != {source}")
        run(["git", "-C", str(checkout), "apply", "--check", str(patch)])
        run(["git", "-C", str(checkout), "apply", str(patch)])

        bsd = (checkout / "bsd/kern/bsd_init.c").read_text()
        kext = (checkout / "libkern/OSKextLib.cpp").read_text()
        require_non_deferred_wrapper(kext)
        require_apfs_root_capability(bsd)
        require_fail_closed_root_mode(bsd)
        require_pre_root_order(bsd)
        required_bsd = (
            "OSKextLoadKextWithIdentifierNoDefer",
            '"com.apple.filesystems.apfs"',
            '"y35a-apfs-root"',
            "native_apfs_preroot_load_status",
            "native_apfs_preroot_match_count",
            "native_apfs_preroot_root_capable",
            "native_apfs_preroot_required",
            "native_apfs_preroot_vfsops = (uintptr_t)entry->vfc_vfsops;",
            "native_apfs_preroot_mountroot = (uintptr_t)entry->vfc_mountroot;",
            "native_apfs_preroot_vfsflags = (uint32_t)entry->vfc_vfsflags;",
        )
        for needle in required_bsd:
            if needle not in bsd:
                raise SystemExit(f"patched bsd_init.c lacks required contract: {needle}")

    return {
        "source_commit": source,
        "patch": PATCH_PATH,
        "patch_sha256": sha256(patch),
        "exact_source_apply": "passed",
        "order": "vfsinit < explicit-y35a-apfs-root-provider-check < bsd_autoconf < vfs_mountroot < mountroot_post_hook",
        "root_capability": "vfc_mountroot or VFC_VFSCANMOUNTROOT",
        "failure_policy": "panic-before-root-selection-when-explicit-y35a-apfs-root-provider-is-invalid",
        "required_boot_argument": "y35a-apfs-root=1",
        "device_run_allowed": False,
    }


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--repo-root", type=Path, required=True)
    parser.add_argument("--source-ref", default=SOURCE_REF)
    args = parser.parse_args()
    repo_root = args.repo_root.resolve(strict=True)
    patch = (repo_root / PATCH_PATH).resolve(strict=True)
    if not patch.is_file():
        raise SystemExit(f"APFS pre-root patch is missing: {patch}")
    manifest_path = repo_root / "ci/native-build-manifest.r208-fallback-v3.json"
    manifest = json.loads(manifest_path.read_text())
    provenance_path = repo_root / manifest["source_provenance"]
    provenance = json.loads(provenance_path.read_text())
    contract = manifest.get("apfs_preroot_provider", {})
    provenance_contract = provenance.get("apfs_preroot_provider", {})
    if contract != provenance_contract:
        raise SystemExit("APFS pre-root provider contract differs between manifest and provenance")
    patch_records = [item for item in manifest.get("patches", [])
                     if item.get("path") == PATCH_PATH]
    provenance_patch_records = [item for item in provenance.get("patches", [])
                                if item.get("path") == PATCH_PATH]
    if (contract.get("version") != 2
            or contract.get("patch") != PATCH_PATH
            or contract.get("required_boot_argument") != "y35a-apfs-root=1"
            or contract.get("failure_policy") != "panic-before-root-selection"
            or contract.get("required_symbols") != [
                "_native_apfs_preroot_load_status",
                "_native_apfs_preroot_match_count",
                "_native_apfs_preroot_root_capable",
                "_native_apfs_preroot_required",
            ]
            or len(patch_records) != 1
            or patch_records != provenance_patch_records
            or patch_records[0].get("sha256") != contract.get("patch_sha256")):
        raise SystemExit("native manifest does not select the v2 APFS pre-root provider patch")
    result = verify_source(args.source_ref, patch)
    status = contract.get("status")
    if status == "pin-audit-pending":
        result["status"] = "pin-audit-pending"
        result["manifest_patch_sha256"] = contract.get("patch_sha256")
    elif status == "source-bound-fail-closed-native-candidate":
        if contract.get("patch_sha256") != result["patch_sha256"]:
            raise SystemExit("APFS pre-root provider patch SHA differs from the source-bound manifest")
        result["status"] = "source-bound-fail-closed-native-candidate"
    else:
        raise SystemExit(f"unexpected APFS pre-root provider pin status: {status!r}")
    print(json.dumps(result, sort_keys=True))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
