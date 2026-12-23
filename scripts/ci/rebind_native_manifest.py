#!/usr/bin/env python3
"""Rebind a v53-style native build manifest to its provenance file.

The manifest carries source_provenance and source_provenance_sha256; the
provenance file carries the same ordered patch list. Editing either one
leaves the other stale, and run_native_build.py refuses a manifest whose
recorded digest disagrees with the file (run 51246687141 failed exactly
that way after a patch order was renumbered).

This script rewrites both files canonically and then re-derives the
binding, so the two can never disagree after a run.

Usage:
  rebind_native_manifest.py <manifest.json> <provenance.json> [--repo DIR]
"""

import hashlib
import json
import sys
from pathlib import Path


def canonical(obj):
    return json.dumps(obj, indent=2, sort_keys=True) + "\n"


def main():
    if len(sys.argv) < 3:
        raise SystemExit(__doc__)
    manifest_path = Path(sys.argv[1])
    provenance_path = Path(sys.argv[2])
    repo = Path(sys.argv[4]) if len(sys.argv) > 4 and sys.argv[3] == "--repo" else Path.cwd()

    prov = json.loads(provenance_path.read_text())
    prov.pop("source_provenance_sha256", None)     # self-referential; the manifest binds it
    provenance_path.write_text(canonical(prov))
    prov_sha = hashlib.sha256(provenance_path.read_bytes()).hexdigest()

    man = json.loads(manifest_path.read_text())
    man["source_provenance"] = str(provenance_path.resolve().relative_to(repo.resolve()))
    man["source_provenance_sha256"] = prov_sha

    # Cross-check: the two patch lists must be identical, and every file on
    # disk must still hash to what the manifest records.
    mp = {e["path"]: e["sha256"] for e in man["patches"]}
    pp = {e["path"]: e["sha256"] for e in prov["patches"]}
    problems = []
    if set(mp) != set(pp):
        problems.append(f"patch sets differ: only-manifest={set(mp)-set(pp)} "
                        f"only-provenance={set(pp)-set(mp)}")
    for path, want in mp.items():
        if pp.get(path) != want:
            problems.append(f"sha differs for {path}: manifest={want} provenance={pp.get(path)}")
        f = repo / path
        if not f.exists():
            problems.append(f"missing on disk: {path}")
        elif hashlib.sha256(f.read_bytes()).hexdigest() != want:
            problems.append(f"sha mismatch on disk: {path}")
    orders = [e["order"] for e in man["patches"]]
    if orders != list(range(len(orders))):
        problems.append(f"patch orders are not 0..{len(orders)-1}: {orders}")

    manifest_path.write_text(canonical(man))
    print(f"provenance sha256: {prov_sha}")
    print(f"manifest: {manifest_path} -> {man['source_provenance']}")
    print(f"patches: {len(orders)} (orders 0..{len(orders)-1})")
    if problems:
        print("\nPROBLEMS:")
        for p in problems:
            print("  " + p)
        raise SystemExit(1)
    print("all patch shas verified against disk; binding is consistent")


if __name__ == "__main__":
    main()
