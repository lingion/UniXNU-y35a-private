#!/usr/bin/env python3
"""Reproducibility gate for the vendored slices (exp-31 design step 3,
extended by the order-39 miniamfi swap).

Regenerates all three vendor patches from their pinned upstream sources
and requires byte-identity with the checked-in patches, then re-checks
the manifest binding (order/sha256/provenance hash closure). This is the
CI-facing entry point; the per-patch logic lives in the vendor scripts
and their contract tests.

Inputs:
  --repo-root        repository checkout (default: script's repo)
  --minicrypto-source  pinned hakios-xnu-kernel repo (env MINICRYPTO_SOURCE)
  --hfs-source         pinned apple-oss-distributions/hfs repo (env HFS_SOURCE)
  --miniamfi-source    pinned hakios-xnu-kernel repo (env MINIAMFI_SOURCE,
                       falls back to MINICRYPTO_SOURCE: same repo, same pin)
  --xnu-source         pinned xnu-4903 repo (env XNU_PINNED_SOURCE); a
                       pristine checkout at the pin is materialized and
                       the manifest chain (orders 0-35, 38) is applied to
                       a scratch copy, never to the given repo.

Exit 0 = all three patches reproduce byte-exact and the binding holds.
Exit 1 = any mismatch (diff printed by the vendor script).
"""
import argparse
import hashlib
import json
import os
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
XNU_COMMIT = "494ffe1c29d37ca720c37328feb83069c9641b67"


def post_chain_tree(xnu_source: Path, manifest: dict, tmp: Path) -> Path:
    """Materialize pristine pinned pre-images and apply the non-vendor chain
    orders (0-35 plus the exp-30b instrumentation at 38).

    Same recipe as tests/test_y35a_hfs_vendor.py ReDerivationContract:
    parse each chain patch for touched files, `git show` the pristine
    pre-images, then `git apply` in order. The minicrypto/HFS/miniamfi
    entries (36/37/39) are the subjects of verification and are NOT
    applied here.
    """
    chain = [p for p in manifest["patches"]
             if p["path"] not in ("patches/xnu/native-y35a-minicrypto-v1.patch",
                                  "patches/xnu/native-y35a-hfs-root-v1.patch",
                                  "patches/xnu/native-y35a-miniamfi-v1.patch")]
    tree = tmp / "xnu"
    tree.mkdir()
    subprocess.run(["git", "init", "-q", str(tree)], check=True)
    needed, created = set(), set()
    for p in chain:
        lines = (ROOT / p["path"]).read_bytes().decode("latin-1").split("\n")
        prev = None
        for i, line in enumerate(lines):
            if line.startswith("--- "):
                prev = line
            elif line.startswith("+++ b/") and prev is not None:
                rel = line[6:]
                hunk = lines[i + 1] if i + 1 < len(lines) else ""
                if prev == "--- /dev/null" or hunk.startswith("@@ -0,0 "):
                    created.add(rel)
                else:
                    needed.add(prev[6:])
                prev = None
    needed -= created
    needed |= {"bsd/conf/files", "bsd/conf/Makefile.template",
               "bsd/kern/bsd_init.c", "osfmk/arm/arm_init.c",
               "libkern/conf/files"}
    for rel in sorted(needed):
        result = subprocess.run(
            ["git", "-C", str(xnu_source), "show", f"{XNU_COMMIT}:{rel}"],
            capture_output=True)
        if result.returncode:
            raise SystemExit(f"pinned XNU missing {rel}: {result.stderr}")
        dst = tree / rel
        dst.parent.mkdir(parents=True, exist_ok=True)
        dst.write_bytes(result.stdout)
    for p in chain:
        result = subprocess.run(
            ["git", "-C", str(tree), "apply", str(ROOT / p["path"])],
            capture_output=True, text=True)
        if result.returncode:
            raise SystemExit(
                f"chain apply failed at order {p['order']}: {result.stderr}")
    return tree


def check_binding(manifest: dict) -> None:
    provenance_path = ROOT / manifest["source_provenance"]
    raw = provenance_path.read_bytes()
    digest = hashlib.sha256(raw).hexdigest()
    if manifest["source_provenance_sha256"] != digest:
        raise SystemExit("provenance hash closure broken")
    provenance = json.loads(raw)
    for rel in ("patches/xnu/native-y35a-minicrypto-v1.patch",
                "patches/xnu/native-y35a-hfs-root-v1.patch",
                "patches/xnu/native-y35a-miniamfi-v1.patch"):
        patch_sha = hashlib.sha256((ROOT / rel).read_bytes()).hexdigest()
        for label, patches in (("manifest", manifest["patches"]),
                               ("provenance", provenance["patches"])):
            matches = [p for p in patches if p["path"] == rel]
            if len(matches) != 1 or matches[0]["sha256"] != patch_sha:
                raise SystemExit(f"{label} does not bind {rel} to its bytes")


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--repo-root", type=Path, default=ROOT)
    ap.add_argument("--minicrypto-source", type=Path,
                    default=Path(os.environ.get("MINICRYPTO_SOURCE", "")))
    ap.add_argument("--hfs-source", type=Path,
                    default=Path(os.environ.get("HFS_SOURCE", "")))
    ap.add_argument("--miniamfi-source", type=Path,
                    default=Path(os.environ.get(
                        "MINIAMFI_SOURCE", os.environ.get("MINICRYPTO_SOURCE", ""))))
    ap.add_argument("--xnu-source", type=Path,
                    default=Path(os.environ.get("XNU_PINNED_SOURCE", "")))
    args = ap.parse_args()
    for label, path in (("minicrypto", args.minicrypto_source),
                        ("hfs", args.hfs_source),
                        ("miniamfi", args.miniamfi_source),
                        ("xnu", args.xnu_source)):
        if not (path / ".git").exists():
            raise SystemExit(f"pinned {label} source repo required: {path}")

    manifest = json.loads(
        (args.repo_root / "ci/native-build-manifest.r208-fallback-v3.json").read_text())
    check_binding(manifest)

    failures = 0
    with tempfile.TemporaryDirectory(prefix="vendor-provenance-") as td:
        tree = post_chain_tree(args.xnu_source, manifest, Path(td))
        result = subprocess.run(
            [sys.executable, "-I", str(ROOT / "scripts/ci/vendor_minicrypto.py"),
             "--source", str(args.minicrypto_source), "--source-tree", str(tree),
             "--check"],
            capture_output=True, text=True)
        print(result.stdout[-4000:], end="")
        minicrypto_ok = result.returncode == 0
        if result.returncode:
            print(result.stderr, end="")
            failures += 1
        result = subprocess.run(
            [sys.executable, "-I", str(ROOT / "scripts/ci/vendor_hfs_core.py"),
             "--source", str(args.hfs_source), "--source-tree", str(tree),
             "--check"],
            capture_output=True, text=True)
        print(result.stdout[-4000:], end="")
        if result.returncode:
            print(result.stderr, end="")
            failures += 1
        # The miniamfi conf/files hunk anchors on the minicrypto registration
        # line added at order 36, so its pre-image tree must include the
        # minicrypto slice. Only apply it after the byte-identity check above
        # passed (the applied bytes are then the verified checked-in bytes).
        if minicrypto_ok:
            result = subprocess.run(
                ["git", "-C", str(tree), "apply",
                 str(ROOT / "patches/xnu/native-y35a-minicrypto-v1.patch")],
                capture_output=True, text=True)
            if result.returncode:
                print(result.stderr, end="")
                failures += 1
        # The swap pre-image is the order-6 stub inside the same post-chain
        # tree; hfs at 37 does not touch kern_phase_a_amfi.c.
        result = subprocess.run(
            [sys.executable, "-I", str(ROOT / "scripts/ci/vendor_miniamfi.py"),
             "--source", str(args.miniamfi_source), "--source-tree", str(tree),
             "--check"],
            capture_output=True, text=True)
        print(result.stdout[-4000:], end="")
        if result.returncode:
            print(result.stderr, end="")
            failures += 1

    if failures:
        print(f"vendor provenance gate: {failures} patch(es) failed re-derivation")
        return 1
    print("vendor provenance gate: all three patches reproduce byte-exact; binding holds")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())