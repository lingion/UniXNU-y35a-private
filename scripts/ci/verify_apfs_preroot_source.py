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
PATCH_PATH = "patches/xnu/native-y35a-apfs-preroot-provider-v1.patch"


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
        require_pre_root_order(bsd)
        required_bsd = (
            "OSKextLoadKextWithIdentifierNoDefer",
            '"com.apple.filesystems.apfs"',
            "native_apfs_preroot_load_status",
            "native_apfs_preroot_match_count",
            "native_apfs_preroot_root_capable",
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
        "order": "vfsinit < apfs-provider-load < bsd_autoconf < vfs_mountroot < mountroot_post_hook",
        "root_capability": "vfc_mountroot or VFC_VFSCANMOUNTROOT",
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
    print(json.dumps(verify_source(args.source_ref, patch), sort_keys=True))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
