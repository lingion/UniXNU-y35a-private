#!/usr/bin/env python3
"""Deterministic pre-merge gate for r208 expNN native build manifests.

Checks (all read-only under --check):
  A  every ordered .patch is a well-formed unified diff (headers, hunk line
     counts, line prefixes); optional sequential `git apply` on a throwaway
     clone of a clean XNU base (--xnu-base) at manifest source_ref.
  B  manifest["patches"] == provenance["patches"] (order/target_tree/path/
     sha256), orders are 0..n-1, sha256 equals the on-disk file; every nested
     "*_entry" {order,path,sha256} record also matches the disk file.
  C  manifest["source_provenance_sha256"] == sha256(provenance file).
  D  marker slots (Y35A_*MARK / *_GUARD(0x..) / 8ULL * 0x..) added by each
     patch: no slot written by two different patches, no write into the
     decoder DEFAULT_RESERVED set, and slots introduced by patches that are
     new relative to the base manifest must not reuse a frozen decoder slot
     owned by another experiment.
  E  no 10063 patch / reference and no hard-coded /Volumes/ path anywhere in
     the manifest or provenance.

--write repairs B/C only (sha256 + order renumbering, provenance patch list
and nested entries mirrored from the manifest, source_provenance_sha256
recomputed). It never edits patches and refuses to write while A/D/E fail.
Exit codes: 0 ok, 1 check failures, 2 usage/IO error.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

PATCH_KEYS = ("order", "target_tree", "path", "sha256")
HUNK_RE = re.compile(r"^@@ -(\d+)(?:,(\d+))? \+(\d+)(?:,(\d+))? @@")
MARK_RE = re.compile(
    r"(?:Y35A_[A-Z]*MARK|Y35A_[A-Z_]*GUARD)\s*\(\s*(0x[0-9A-Fa-f]+)\s*\)"
    r"|8ULL\s*\*\s*(0x[0-9A-Fa-f]+)\s*\)\s*\)\s*=[^=]")
LABEL_RE = re.compile(r"^\s+0x([0-9A-Fa-f]{2}):\s*\"([^\"]*)\"", re.M)
RESERVED_RE = re.compile(r"^DEFAULT_RESERVED\s*=\s*\(([^)]*)\)", re.M)
FORBIDDEN_STRINGS = (("/Volumes/", "hard-coded local /Volumes/ path"),
                     ("10063", "10063 base patch/reference"))


def sha256(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def exp_name(manifest_path: Path) -> str | None:
    m = re.search(r"r208-(exp\d+[a-z]?)-v\d+", manifest_path.name)
    return m.group(1) if m else None


# ---------------------------------------------------------------- A
def check_patch_format(path: Path) -> list[str]:
    errors: list[str] = []
    lines = path.read_text(errors="replace").split("\n")
    if lines and lines[-1] == "":
        lines.pop()
    i, files = 0, 0
    while i < len(lines):
        line = lines[i]
        if line.startswith("--- "):
            if i + 1 >= len(lines) or not lines[i + 1].startswith("+++ "):
                errors.append(f"{path.name}:{i+1}: '---' header without '+++'")
            files += 1
            i += 2
            continue
        m = HUNK_RE.match(line)
        if not m:
            i += 1
            continue
        old = int(m.group(2) or 1)
        new = int(m.group(4) or 1)
        start = i + 1
        i += 1
        while (old > 0 or new > 0) and i < len(lines):
            body = lines[i]
            tag = body[:1]
            if tag == " " or body == "":
                # git accepts a bare empty line as empty context (whitespace-stripped)
                old -= 1; new -= 1
            elif tag == "-":
                old -= 1
            elif tag == "+":
                new -= 1
            elif tag == "\\":
                pass
            else:
                errors.append(
                    f"{path.name}:{i+1}: corrupt patch: hunk line lacks ' '/'+'/'-' prefix "
                    f"(hunk at line {start}): {body[:60]!r}")
                break
            i += 1
        if old != 0 or new != 0:
            if not errors or f"hunk at line {start}" not in errors[-1]:
                errors.append(f"{path.name}:{start}: corrupt patch: hunk line counts "
                              f"off by old={old} new={new}")
            while i < len(lines) and not (lines[i].startswith("@@") or lines[i].startswith("diff ")
                                          or lines[i].startswith("--- ")):
                i += 1
        while i < len(lines) and lines[i].startswith("\\"):
            i += 1
    if files == 0:
        errors.append(f"{path.name}: no '---/+++' file header found")
    return errors


def apply_on_base(xnu_base: Path, source_ref: str, patches: list[Path]) -> list[str]:
    tmp = Path(tempfile.mkdtemp(prefix="sync-exp-manifest-"))
    try:
        tree = tmp / "xnu"
        r = subprocess.run(["git", "clone", "-q", "--shared", "--no-checkout",
                            str(xnu_base), str(tree)], capture_output=True, text=True)
        if r.returncode:
            return [f"git clone of --xnu-base failed: {r.stderr.strip()}"]
        r = subprocess.run(["git", "-C", str(tree), "checkout", "-q", source_ref],
                           capture_output=True, text=True)
        if r.returncode:
            return [f"checkout {source_ref} in base clone failed: {r.stderr.strip()}"]
        for patch in patches:
            r = subprocess.run(["git", "-C", str(tree), "apply", "--check", str(patch)],
                               capture_output=True, text=True)
            if r.returncode:
                return [f"git apply --check {patch.name} failed on chain: {r.stderr.strip()}"]
            subprocess.run(["git", "-C", str(tree), "apply", str(patch)], check=True)
        return []
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


# ---------------------------------------------------------------- B / C
def norm(entries) -> list[dict]:
    return [{k: e.get(k) for k in PATCH_KEYS} for e in entries or []]


def nested_entries(node, trail=""):
    if isinstance(node, dict):
        if {"order", "path", "sha256"} <= node.keys() and trail.endswith("_entry"):
            yield trail, node
        for key, value in node.items():
            if key != "patches":
                yield from nested_entries(value, f"{trail}.{key}" if trail else key)
    elif isinstance(node, list):
        for idx, value in enumerate(node):
            yield from nested_entries(value, f"{trail}[{idx}]")


def check_lists(repo: Path, manifest: dict, prov: dict, label: str) -> list[str]:
    errors: list[str] = []
    mp, pp = norm(manifest.get("patches")), norm(prov.get("patches"))
    if not mp:
        errors.append("manifest patches list is empty")
    if mp != pp:
        if len(mp) != len(pp):
            errors.append(f"manifest has {len(mp)} patches, provenance has {len(pp)}")
        for idx, (a, b) in enumerate(zip(mp, pp)):
            if a != b:
                errors.append(f"patch list differs at index {idx}: manifest={a} provenance={b}")
    for idx, entry in enumerate(mp):
        if entry["order"] != idx:
            errors.append(f"manifest patch index {idx} has order {entry['order']} (expected {idx})")
        if entry["target_tree"] != "xnu-source":
            errors.append(f"patch {entry['path']} target_tree {entry['target_tree']!r} != 'xnu-source'")
        path = repo / str(entry["path"])
        if not path.is_file():
            errors.append(f"patch file missing on disk: {entry['path']}")
        elif sha256(path) != entry["sha256"]:
            errors.append(f"sha256 drift: {entry['path']} manifest={entry['sha256']} disk={sha256(path)}")
    for doc_label, doc in (("manifest", manifest), ("provenance", prov)):
        for trail, entry in nested_entries(doc):
            path = repo / str(entry["path"])
            if path.is_file() and sha256(path) != entry["sha256"]:
                errors.append(f"stale nested entry {doc_label}:{trail} sha256={entry['sha256']} "
                              f"disk={sha256(path)} ({entry['path']})")
    return errors


# ---------------------------------------------------------------- D
def patch_slots(path: Path) -> set[int]:
    slots: set[int] = set()
    for line in path.read_text(errors="replace").splitlines():
        if not line.startswith("+") or line.startswith("+++"):
            continue
        for m in MARK_RE.finditer(line):
            slots.add(int(m.group(1) or m.group(2), 16))
    return slots


def decoder_tables(repo: Path) -> tuple[dict[int, str], set[int]]:
    path = repo / "scripts/y35a/decode_y35a_page.py"
    if not path.is_file():
        return {}, set()
    text = path.read_text()
    labels = {int(h, 16): text_ for h, text_ in LABEL_RE.findall(text)}
    m = RESERVED_RE.search(text)
    reserved = {int(v, 16) for v in re.findall(r"0x[0-9A-Fa-f]+", m.group(1))} if m else set()
    return labels, reserved


def check_markers(repo: Path, manifest: dict, manifest_path: Path) -> list[str]:
    errors: list[str] = []
    labels, reserved = decoder_tables(repo)
    owners: dict[int, str] = {}
    per_patch: dict[str, set[int]] = {}
    for entry in manifest.get("patches", []):
        path = repo / entry["path"]
        if not path.is_file():
            continue
        slots = patch_slots(path)
        per_patch[entry["path"]] = slots
        for slot in sorted(slots):
            if slot in owners:
                errors.append(f"marker slot 0x{slot:02X} written by both {owners[slot]} and {entry['path']}")
            else:
                owners[slot] = entry["path"]
            if slot in reserved:
                errors.append(f"marker slot 0x{slot:02X} in {entry['path']} hits decoder DEFAULT_RESERVED")
            if slot % 1 or slot > 0x1FF:
                errors.append(f"marker slot 0x{slot:X} in {entry['path']} outside the 0xF000 page")
    base_paths: set[str] = set()
    for key, value in manifest.items():
        if key.endswith("_experiment") and isinstance(value, dict) and value.get("base_manifest_path"):
            base_file = repo / value["base_manifest_path"]
            if base_file.is_file() and exp_name(manifest_path) and key.startswith(exp_name(manifest_path)):
                base_paths = {e["path"] for e in json.loads(base_file.read_text()).get("patches", [])}
    me = exp_name(manifest_path) or ""
    for patch, slots in per_patch.items():
        if not base_paths or patch in base_paths:
            continue
        for slot in sorted(slots):
            label = labels.get(slot)
            if label is not None and not label.startswith(me + " "):
                errors.append(f"new patch {patch} reuses frozen decoder slot 0x{slot:02X} ({label!r})")
    return errors


# ---------------------------------------------------------------- E
def walk_strings(node, trail=""):
    if isinstance(node, dict):
        for k, v in node.items():
            yield from walk_strings(v, f"{trail}.{k}" if trail else k)
    elif isinstance(node, list):
        for i, v in enumerate(node):
            yield from walk_strings(v, f"{trail}[{i}]")
    elif isinstance(node, str):
        yield trail, node


def check_forbidden(manifest: dict, prov: dict) -> list[str]:
    errors = []
    for label, doc in (("manifest", manifest), ("provenance", prov)):
        for trail, value in walk_strings(doc):
            for needle, why in FORBIDDEN_STRINGS:
                if needle in value:
                    errors.append(f"{label}:{trail} contains {why}: {value[:100]!r}")
    return errors


# ---------------------------------------------------------------- write
def dump(doc) -> str:
    return json.dumps(doc, indent=2, ensure_ascii=False) + "\n"


def sync(repo: Path, manifest_path: Path, prov_path: Path, manifest: dict, prov: dict) -> list[str]:
    changes = []
    for idx, entry in enumerate(manifest["patches"]):
        disk = sha256(repo / entry["path"])
        if entry.get("order") != idx:
            changes.append(f"order {entry.get('order')} -> {idx} for {entry['path']}")
            entry["order"] = idx
        if entry.get("sha256") != disk:
            changes.append(f"sha256 {entry.get('sha256')} -> {disk} for {entry['path']}")
            entry["sha256"] = disk
    by_path = {e["path"]: e for e in manifest["patches"]}
    for doc in (manifest, prov):
        for trail, entry in nested_entries(doc):
            ref = by_path.get(entry["path"])
            if ref and (entry["sha256"], entry["order"]) != (ref["sha256"], ref["order"]):
                changes.append(f"nested {trail} -> order {ref['order']} sha256 {ref['sha256']}")
                entry["sha256"], entry["order"] = ref["sha256"], ref["order"]
    new_prov = [dict(e) for e in manifest["patches"]]
    if norm(prov.get("patches")) != norm(new_prov):
        changes.append("provenance patches mirrored from manifest")
    prov["patches"] = new_prov
    prov_text = dump(prov)
    if prov_path.read_text() != prov_text:
        prov_path.write_text(prov_text)
    digest = hashlib.sha256(prov_text.encode()).hexdigest()
    if manifest.get("source_provenance_sha256") != digest:
        changes.append(f"source_provenance_sha256 -> {digest}")
        manifest["source_provenance_sha256"] = digest
    man_text = dump(manifest)
    if manifest_path.read_text() != man_text:
        manifest_path.write_text(man_text)
    return changes


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--repo-root", type=Path, required=True)
    ap.add_argument("--manifest", type=Path, required=True)
    ap.add_argument("--provenance", type=Path)
    ap.add_argument("--xnu-base", type=Path, help="clean xnu git tree; enables chain git apply")
    mode = ap.add_mutually_exclusive_group()
    mode.add_argument("--check", action="store_true", help="read-only (default)")
    mode.add_argument("--write", action="store_true", help="repair sha/order/provenance sha")
    args = ap.parse_args(argv)
    repo = args.repo_root.resolve()
    manifest_path = args.manifest if args.manifest.is_absolute() else repo / args.manifest
    try:
        manifest = json.loads(manifest_path.read_text())
        prov_rel = args.provenance or Path(manifest.get("source_provenance", ""))
        prov_path = prov_rel if prov_rel.is_absolute() else repo / prov_rel
        prov = json.loads(prov_path.read_text())
    except (OSError, ValueError) as error:
        print(f"ERROR: cannot load manifest/provenance: {error}", file=sys.stderr)
        return 2
    if manifest.get("source_provenance") and (repo / manifest["source_provenance"]).resolve() != prov_path.resolve():
        print(f"ERROR: --provenance {prov_path} != manifest source_provenance "
              f"{manifest['source_provenance']}", file=sys.stderr)
        return 2

    groups: dict[str, list[str]] = {}
    fmt = []
    for entry in manifest.get("patches", []):
        path = repo / entry["path"]
        if path.is_file():
            fmt += check_patch_format(path)
    groups["A patch-format"] = fmt
    if args.xnu_base and not fmt:
        groups["A chain-apply"] = apply_on_base(
            args.xnu_base, manifest.get("source_ref", "HEAD"),
            [repo / e["path"] for e in manifest.get("patches", [])])
    groups["B patch-lists"] = check_lists(repo, manifest, prov, manifest_path.name)
    actual = sha256(prov_path)
    groups["C provenance-sha"] = ([] if manifest.get("source_provenance_sha256") == actual else
                                  [f"source_provenance_sha256 {manifest.get('source_provenance_sha256')} "
                                   f"!= sha256({prov_path.name}) {actual}"])
    groups["D marker-slots"] = check_markers(repo, manifest, manifest_path)
    groups["E forbidden"] = check_forbidden(manifest, prov)

    hard = [g for g in groups if g[0] in "ADE" and groups[g]]
    if args.write:
        if hard:
            for g in hard:
                for e in groups[g]:
                    print(f"FAIL [{g}] {e}")
            print("REFUSED: --write only repairs B/C; fix the failures above first")
            return 1
        for c in sync(repo, manifest_path, prov_path, manifest, prov):
            print(f"WRITE {c}")
        return main(["--repo-root", str(repo), "--manifest", str(manifest_path),
                     "--provenance", str(prov_path), "--check"])
    failed = False
    for g, errs in groups.items():
        print(f"{'FAIL' if errs else 'ok  '} [{g}] {len(errs)} issue(s)")
        for e in errs:
            print(f"     - {e}")
        failed |= bool(errs)
    print(f"RESULT {'FAIL' if failed else 'PASS'} {manifest_path.name} "
          f"({len(manifest.get('patches', []))} patches)")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
