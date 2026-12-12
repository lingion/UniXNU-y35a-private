#!/usr/bin/env python3
"""Apply the full fallback-v3 patch chain to the exact pinned XNU in CI."""

from __future__ import annotations

import hashlib
import json
from pathlib import Path
import subprocess
import tempfile


def run(command: list[str], *, cwd: Path | None = None) -> subprocess.CompletedProcess:
    result = subprocess.run(command, cwd=cwd, capture_output=True, text=True)
    if result.returncode:
        raise SystemExit(
            f"command failed ({result.returncode}): {' '.join(command)}\n"
            f"stdout:\n{result.stdout}\nstderr:\n{result.stderr}"
        )
    return result


def sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1 << 20), b""):
            digest.update(block)
    return digest.hexdigest()


def repo_path(repo_root: Path, value: str, label: str) -> Path:
    """Resolve a manifest path without allowing checkout escape."""
    candidate = Path(value)
    if candidate.is_absolute():
        raise SystemExit(f"{label} must be repository-relative: {value}")
    resolved = (repo_root / candidate).resolve(strict=True)
    try:
        resolved.relative_to(repo_root)
    except ValueError as error:
        raise SystemExit(f"{label} escapes repository root: {value}") from error
    return resolved


def extract_data_resolver_body(iokit_text: str) -> str:
    """Extract only the v2 Data resolver function body from applied IOKit source."""
    marker = "native_y35a_resolve_apfs_volume"
    marker_start = iokit_text.find(marker)
    if marker_start < 0:
        raise SystemExit("patched IOKitBSDInit.cpp lacks the v2 Data resolver symbol")
    opening = iokit_text.find("{", marker_start)
    if opening < 0:
        raise SystemExit("v2 Data resolver has no function body")
    depth = 0
    for index in range(opening, len(iokit_text)):
        character = iokit_text[index]
        if character == "{":
            depth += 1
        elif character == "}":
            depth -= 1
            if depth == 0:
                return iokit_text[opening:index + 1]
    raise SystemExit("v2 Data resolver function body is unterminated")


def check_data_resolver_source(iokit_text: str) -> None:
    """Enforce the v2 resolver contract without over-scoping to the IOKit file."""
    resolver = extract_data_resolver_body(iokit_text)
    required = (
        'IOService::serviceMatching("IOMedia")',
        'properties->setObject("UUID",',
        'matching->setObject(gIOPropertyMatchKey, properties)',
        'matching->retain()',
        'volume->metaCast("IOMedia")',
        'volume->getProperty("UUID")',
        'strcmp(volumeUUID->getCStringNoCopy(), uuid) != 0',
        'volumeWhole != kOSBooleanFalse',
        'volume->getProperty("Content")',
        'strcmp(content->getCStringNoCopy(), "Apple_APFS") != 0',
        'parent->getParentEntry(gIOServicePlane)',
        'for (unsigned int depth = 0; depth < 8 && parent; depth++)',
        'parent->getProperty("Whole")',
        '== kOSBooleanTrue',
        'foundWholeMedia',
        'if (!foundWholeMedia)',
        'volume->getProperty(kIOBSDNameKey)',
        'volume->getProperty(kIOBSDMajorKey)',
        'volume->getProperty(kIOBSDMinorKey)',
        'int pathLength = snprintf(bsdPath, sizeof(bsdPath), "/dev/%s",',
        'pathLength < 0',
        '(size_t)pathLength >= sizeof(bsdPath)',
        '(size_t)pathLength >= devicePathSize',
        'if (devMajor == 0 && devMinor == 0)',
        'dev_t selected = makedev(devMajor, devMinor)',
        'if (selected == NODEV)',
        'strlcpy(devicePath, bsdPath, devicePathSize)',
        '*device = NODEV',
        'devicePath[0] = 0',
        'return 0;',
    )
    for token in required:
        if token not in resolver:
            raise SystemExit(f"Data resolver v2 contract is missing: {token}")

    wait_offset = resolver.find('IOService::waitForService(matching, &timeout)')
    retain_offset = resolver.find('matching->retain()')
    if retain_offset < 0 or wait_offset < 0 or retain_offset >= wait_offset:
        raise SystemExit("Data resolver v2 must retain matching before waitForService")
    post_wait = resolver[wait_offset:]
    if post_wait.count('matching->release()') != 1:
        raise SystemExit("Data resolver v2 must release the original matching reference exactly once after waitForService")

    # Whole-file observations are diagnostic only. Other IOKit code may contain
    # these tokens; they are intentionally not resolver contract gates.
    _informational_token_counts = {
        token: iokit_text.count(token)
        for token in ("IOUUIDMatching()", 'publishResource("boot-uuid"',
                      'getProperty("boot-uuid-media")')
    }
    del _informational_token_counts
    for forbidden in (
            "IOUUIDMatching()",
            'publishResource("boot-uuid"',
            'getProperty("boot-uuid-media")'):
        if forbidden in resolver:
            raise SystemExit(f"Data resolver v2 must not use superseded v1 protocol: {forbidden}")


def main() -> int:
    import argparse

    parser = argparse.ArgumentParser()
    parser.add_argument("--manifest", type=Path, required=True)
    parser.add_argument("--repo-root", type=Path, required=True)
    args = parser.parse_args()
    repo_root = args.repo_root.resolve(strict=True)
    manifest_path = args.manifest.resolve(strict=True)
    manifest = json.loads(manifest_path.read_text())
    source_ref = manifest.get("source_ref")

    provenance_path = repo_path(repo_root, manifest["source_provenance"], "source_provenance")
    provenance_sha = sha256(provenance_path)
    provenance = json.loads(provenance_path.read_text())
    phase_a = manifest.get("phase_a_amfi")
    phase_a_provenance = provenance.get("phase_a_amfi")
    if (isinstance(phase_a, dict) and isinstance(phase_a_provenance, dict)
            and phase_a.get("status") == "pin-audit-pending"
            and phase_a_provenance == phase_a):
        from audit_native_source_pins import audit
        pin_report = audit(manifest_path, repo_root)
        print(json.dumps({
            "status": "awaiting_ci_pin_reconciliation",
            "exact_source_apply": "not-run",
            "native_build_allowed": False,
            "device_run_allowed": False,
            "expected_pins": pin_report["expected_pins"],
        }, sort_keys=True))
        return 0
    if provenance_sha != manifest.get("source_provenance_sha256"):
        raise SystemExit("fallback-v3 source provenance SHA does not match its manifest")
    if provenance.get("source", {}).get("commit") != source_ref:
        raise SystemExit("fallback-v3 provenance commit does not match source_ref")
    for contract_name in ("apfs_preroot_provider", "data_mount"):
        if manifest.get(contract_name) != provenance.get(contract_name):
            raise SystemExit(f"fallback-v3 {contract_name} contract differs from source provenance")
    provider = manifest.get("apfs_preroot_provider")
    if (not isinstance(provider, dict)
            or provider.get("version") != 2
            or provider.get("patch") != "patches/xnu/native-y35a-apfs-preroot-provider-v2.patch"
            or provider.get("status") != "source-bound-fail-closed-native-candidate"):
        raise SystemExit("fallback-v3 APFS provider contract is not fixed to the v2 source candidate")

    patches = [
        {key: item.get(key) for key in ("order", "target_tree", "path", "sha256")}
        for item in manifest.get("patches", [])
    ]
    provenance_patches = [
        {key: item.get(key) for key in ("order", "target_tree", "path", "sha256")}
        for item in provenance.get("patches", [])
    ]
    if provenance_patches != patches:
        raise SystemExit("fallback-v3 ordered patch list differs from source provenance")

    expected_prelink = manifest.get("prelink_abi")
    if not isinstance(expected_prelink, dict):
        raise SystemExit("fallback-v3 manifest lacks the prelink ABI contract")
    if provenance.get("prelink_abi") != expected_prelink:
        raise SystemExit("fallback-v3 prelink ABI contract differs from source provenance")
    prelink_patch = next(
        (item for item in patches if item["path"] == expected_prelink.get("patch")), None)
    if (prelink_patch is None
            or prelink_patch.get("sha256") != expected_prelink.get("patch_sha256")
            or expected_prelink.get("version") != 1
            or expected_prelink.get("symbols") != [
                "_kalloc_sparse_prelink_index_version",
                "_native_prelink_security_init_version",
            ]):
        raise SystemExit("fallback-v3 prelink ABI is not bound to its ordered patch")

    candidate = manifest.get("fallback_candidate", {})
    candidate_path = candidate.get("path")
    if candidate_path != "patches/xnu/native-y35a-tf-emmc-root-fallback-v3.patch":
        raise SystemExit("fallback-v3 manifest points at an unexpected candidate patch")
    if candidate.get("sha256") != next(
            (item["sha256"] for item in patches if item["path"] == candidate_path), None):
        raise SystemExit("fallback-v3 candidate hash is not bound to the ordered patch list")
    if "--y35a-storage-fallback" not in manifest.get("build", {}).get("flags", []):
        raise SystemExit("native build manifest does not enable the fallback feature macro")

    if not isinstance(phase_a, dict):
        raise SystemExit("fallback-v3 manifest lacks the Phase-A AMFI contract")
    # Order-39 miniamfi swap: the chain-final AMFI policy is the miniamfi
    # stand-in (version 2). Every pid gets the allow-all dyld answer and
    # adhoc signatures are granted the platform bit through the nine-
    # argument vnode signature hook; the policy stays offline-only.
    expected_phase_a = {
        "version": 2,
        "status": "miniamfi-swap-source-bound",
        "patch": "patches/xnu/native-y35a-miniamfi-v1.patch",
        "patch_sha256": phase_a.get("patch_sha256"),
        "policy_name": "AMFI",
        "allowed_request": [90, 96, 102],
        "allowed_pid": "any",
        "output_flags": 511,
        "adhoc_platform_binary_grant": True,
        "other_requests": "ENOPOLICY",
        "vnode_signature_bypass": False,
        "trustcache_or_ppl_implementation": False,
        "original_amfi_kext_selected_for_prelink": False,
        "device_run_allowed": False,
    }
    if phase_a != expected_phase_a:
        raise SystemExit("Phase-A AMFI contract is not the bounded miniamfi swap form")
    if not {"--phase-a-amfi", "--y35a-a53", "--native-miniamfi"}.issubset(
            set(manifest.get("build", {}).get("flags", []))):
        raise SystemExit("native build must explicitly enable the Y35A, Phase-A AMFI and miniamfi profiles")
    phase_patch = next(
        (item for item in patches if item["path"] == phase_a["patch"]), None)
    if phase_patch is None or phase_patch["sha256"] != phase_a["patch_sha256"]:
        raise SystemExit("Phase-A AMFI patch SHA is not bound to the ordered source patch chain")

    xnu_patches: list[tuple[dict, Path]] = []
    for item in patches:
        if item["target_tree"] != "xnu-source":
            continue
        patch_path = repo_path(repo_root, item["path"], f"patches[{item.get('order')}] path")
        if not patch_path.is_file() or sha256(patch_path) != item["sha256"]:
            raise SystemExit(f"XNU patch SHA mismatch: {item['path']}")
        xnu_patches.append((item, patch_path))
    ordered_paths = [item["path"] for item, _ in xnu_patches]
    if ordered_paths.count(candidate_path) != 1:
        raise SystemExit("fallback-v3 patch must appear exactly once in the XNU patch chain")
    if "patches/xnu/native-y35a-tf-emmc-root-fallback-v2.patch" in ordered_paths:
        raise SystemExit("standalone fallback-v3 candidate must not apply the superseded v2 patch")
    data_mount = manifest.get("data_mount")
    data_mount_path = "patches/xnu/native-y35a-data-mount-v2.patch"
    if (not isinstance(data_mount, dict)
            or data_mount.get("version") != 2
            or data_mount.get("patch") != data_mount_path
            or data_mount.get("status") not in
            ("pin-audit-pending-source-candidate", "source-bound-native-candidate")
            or ordered_paths.count(data_mount_path) != 1):
        raise SystemExit("fallback-v3 manifest lacks the uniquely bound Data mount candidate")

    with tempfile.TemporaryDirectory(prefix="r208-xnu-fallback-v3-") as temp_dir:
        checkout = Path(temp_dir) / "xnu"
        run(["git", "clone", "--filter=blob:none", "--no-checkout",
             "https://github.com/apple-oss-distributions/xnu.git", str(checkout)])
        run(["git", "-C", str(checkout), "fetch", "--depth=1", "origin", source_ref])
        run(["git", "-C", str(checkout), "checkout", "--detach", source_ref])
        actual_source = run(["git", "-C", str(checkout), "rev-parse", "HEAD"]).stdout.strip()
        if actual_source != source_ref:
            raise SystemExit(f"XNU source identity mismatch: {actual_source} != {source_ref}")
        for item, patch_path in xnu_patches:
            run(["git", "-C", str(checkout), "apply", "--check", str(patch_path)])
            run(["git", "-C", str(checkout), "apply", str(patch_path)])

        bsd = (checkout / "bsd/kern/bsd_init.c").read_text()
        iokit = (checkout / "iokit/bsddev/IOKitBSDInit.cpp").read_text()
        kern_exec = (checkout / "bsd/kern/kern_exec.c").read_text()
        for required in (
                "native_y35a_resolve_apfs_volume",
                "native_y35a_mount_data_before_launchd",
                'PE_parse_boot_argn("y35a-data-mount"',
                'PE_parse_boot_argn("y35a-data-uuid"',
                'copyout("/private/var"',
                'strcmp(vfs_statfs(dataMount)->f_fstypename, "apfs")'):
            if required not in kern_exec and required not in iokit:
                raise SystemExit(f"patched XNU lacks Data mount behavior: {required}")
        check_data_resolver_source(iokit)
        setconf = bsd[bsd.index("setconf(void)"):]
        lookup = setconf.index("err = IOFindBSDRoot")
        retry = setconf.index("IOY35ARequestEmmcRootFallback()", lookup)
        legacy_default = setconf.index("setting rootdevice to 'sd0a'")
        if not lookup < retry < legacy_default:
            raise SystemExit("setconf does not retry the eMMC selector before the legacy root fallback")
        for required in (
                "y35aRootWaitAttempts >= 3",
                "return kIOReturnNotFound",
                "Y35A eMMC root failed after the single fallback attempt",
                "Y35A TF root failed without emmc-boot-uuid"):
            if required not in iokit:
                raise SystemExit(f"patched IOKitBSDInit.cpp lacks required behavior: {required}")
        kalloc = (checkout / "osfmk/kern/kalloc.c").read_text()
        for required in (
                "kalloc_sparse_prelink_index_version = 1",
                "native_prelink_security_init_version = 1"):
            if required not in kalloc:
                raise SystemExit(f"patched kalloc.c lacks required prelink ABI: {required}")
        startup = (checkout / "osfmk/kern/startup.c").read_text()
        amfi = (checkout / "bsd/kern/kern_phase_a_amfi.c").read_text()
        initmach = startup.index("mac_policy_initmach();")
        phase_init = startup.index("y35a_phase_a_amfi_init();", initmach)
        if phase_init <= initmach or startup.count("y35a_phase_a_amfi_init();") != 1:
            raise SystemExit("Phase-A AMFI registration must occur exactly once after mac_policy_initmach")
        for required in (
                "call != Y35A_MINIAMFI_CHECK_DYLD_POLICY",
                "return ENOPOLICY;",
                "uint64_t output = Y35A_MINIAMFI_DYLD_OUTPUT_ALLOW_ALL;",
                "#define Y35A_MINIAMFI_DYLD_OUTPUT_ALLOW_ALL  0x1ffULL",
                ".mpo_vnode_check_signature = y35a_phase_a_amfi_vnode_check_signature",
                "*cs_flags |= CS_PLATFORM_BINARY;",
                '.mpc_name = "AMFI"',
                "mac_policy_register(&y35a_phase_a_amfi_conf",
                "if (error != 0)",
                "Y35A Phase-A AMFI policy registration failed"):
            if required not in amfi:
                raise SystemExit(f"miniamfi swap source lacks required bounded behavior: {required}")
        if "proc_pid(p) != 1" in amfi:
            raise SystemExit("miniamfi swap source must not keep the PID1-only dyld gate")
        if amfi.count('.mpc_name = "AMFI"') != 1:
            raise SystemExit("miniamfi swap source must register the AMFI policy exactly once")
        entitlements = (checkout / "libkern/amfi/miniamfi_entitlements.cpp").read_text()
        compat = (checkout / "libkern/amfi/y35a_amfi_compat_4903.h").read_text()
        for required in (
                "miniamfi_entitlement_boolean",
                "miniamfi_entitlement_string",
                "miniamfi_entitlement_present"):
            if required not in entitlements or required not in amfi:
                raise SystemExit(f"miniamfi entitlements delegation is not bound: {required}")
        for required in (
                "#if defined(XNU_NATIVE_MINIAMFI) && XNU_NATIVE_MINIAMFI",
                "#define KERN_NOT_FOUND KERN_FAILURE",
                "#define kalloc_data(size, flags) kalloc(size)",
                "#define kfree_data(addr, size) kfree(addr, size)",
                "#define Z_WAITOK 0"):
            if required not in compat:
                raise SystemExit(f"miniamfi compat bridge lacks its pinned form: {required}")
        conf = (checkout / "libkern/conf/files").read_text()
        if "libkern/amfi/miniamfi_entitlements.cpp\tstandard" not in conf:
            raise SystemExit("libkern conf/files does not register the vendored miniamfi entitlements body")

    print(json.dumps({
        "ok": True,
        "source_commit": source_ref,
        "source_provenance_sha256": provenance_sha,
        "ordered_xnu_patches": ordered_paths,
        "fallback_v3_patch_sha256": candidate["sha256"],
        "data_mount_patch": data_mount_path,
        "data_mount_status": data_mount["status"],
        "storage_fallback_build_flag": "--y35a-storage-fallback",
        "bounded_root_wait_attempts": 3,
        "emmc_failure_policy": "fail-closed",
        "phase_a_amfi": {
            "policy_name": phase_a["policy_name"],
            "allowed_pid": phase_a["allowed_pid"],
            "allowed_request": phase_a["allowed_request"],
            "output_flags": phase_a["output_flags"],
            "adhoc_platform_binary_grant": phase_a["adhoc_platform_binary_grant"],
            "other_requests": phase_a["other_requests"],
            "vnode_signature_bypass": phase_a["vnode_signature_bypass"],
            "original_amfi_kext_selected_for_prelink": phase_a["original_amfi_kext_selected_for_prelink"],
        },
        "device_run_allowed": False,
    }, sort_keys=True))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
