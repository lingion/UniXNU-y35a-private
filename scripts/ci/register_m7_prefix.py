#!/usr/bin/env python3
"""Register a newly measured M7 kernel prefix and repin the decoder blob chain.

Registering a prefix edits scripts/y35a/decode_y35a_page.py, which changes
that file's sha256. Five evidence bindings pin the decoder blob, three test
suites pin their own binding file as a whole, and exp41 also lists its
binding digest in SHA256SUMS. All of those have to move in the same commit
or UniXNU validation goes red on decoder_sha256.

Use --cpu1 to register a new CPU1 beacon and RO probe together. Use
--cpu1-repin to require an existing pair and refresh only the nine pins.
The legacy decoder and MEASURED table are for non-CPU1 registrations.
Pass --verify to run the affected tests after writing.
"""

import argparse
import ast
import hashlib
import json
import re
import subprocess
import sys
from pathlib import Path

BINDINGS = [
    "evidence/device-runs/Y35A-EXP-20261210-30B/exp30b-binding.json",
    "evidence/device-runs/Y35A-EXP-20261212-40/exp40-binding.json",
    "evidence/device-runs/Y35A-EXP-20261213-41/exp41-binding.json",
    "evidence/device-runs/Y35A-EXP-20261214-42/exp42-binding.json",
    "evidence/device-runs/Y35A-EXP-20261215-43/exp43-binding.json",
]

# (test file, binding file whose digest it pins)
WHOLE_FILE_PINS = [
    ("tests/test_y35a_exp40_binding_backfill.py",
     "evidence/device-runs/Y35A-EXP-20261212-40/exp40-binding.json"),
    ("tests/test_y35a_exp41_binding_backfill.py",
     "evidence/device-runs/Y35A-EXP-20261213-41/exp41-binding.json"),
    ("tests/test_y35a_exp42_binding_backfill.py",
     "evidence/device-runs/Y35A-EXP-20261214-42/exp42-binding.json"),
]

SUMS = ("evidence/device-runs/Y35A-EXP-20261213-41/SHA256SUMS",
        "exp41-binding.json",
        "evidence/device-runs/Y35A-EXP-20261213-41/exp41-binding.json")

DECODER = "scripts/y35a/decode_y35a_page.py"
KEY_TEST = "tests/test_y35a_m7_decoder_key.py"


def table(module, name, kind, optional=False):
    nodes = [
        stmt.value for stmt in module.body
        if isinstance(stmt, ast.Assign)
        and any(isinstance(t, ast.Name) and t.id == name for t in stmt.targets)
    ]
    if optional and not nodes:
        return {}, None
    if len(nodes) != 1 or not isinstance(nodes[0], kind):
        raise SystemExit(f"expected one literal {name} table")
    node = nodes[0]
    entries = ast.literal_eval(node)
    keys = node.keys if isinstance(node, ast.Dict) else node.elts
    if len(set(entries)) != len(keys):
        raise SystemExit(f"duplicate prefix in {name}")
    return entries, node


def add_legacy(text, name, prefix, label):
    entries, node = table(ast.parse(text), name, ast.Dict)
    if prefix in entries:
        if entries[prefix] != label:
            raise SystemExit(f"conflicting label in {name} for {prefix}")
        return text
    lines = text.splitlines(keepends=True)
    if not lines[node.lineno - 1].rstrip().endswith("{"):
        raise SystemExit(f"unexpected {name} layout")
    lines.insert(node.lineno, f'    "{prefix}": {json.dumps(label)},\n')
    return "".join(lines)


def register_decoder(text, args):
    prefix, label = args.prefix, args.label
    module = ast.parse(text)
    requested = args.cpu1 or args.cpu1_repin
    beacons, beacon = table(module, "M7_CPU1_BEACON_PREFIXES", ast.Tuple, optional=not requested)
    probes, probe = table(module, "M7_CPU1_RO_PROBE_PREFIXES", ast.Dict, optional=not requested)
    if not requested and prefix not in beacons and prefix not in probes:
        return add_legacy(text, "M7_KERNEL_PREFIXES", prefix, label), False
    legacy, _ = table(module, "M7_KERNEL_PREFIXES", ast.Dict)
    if prefix in legacy:
        raise SystemExit(f"{prefix} already belongs to M7_KERNEL_PREFIXES")
    if prefix in beacons and probes.get(prefix) == label:
        return text, True
    if not args.cpu1 or prefix in beacons or prefix in probes:
        raise SystemExit(f"expected matching CPU1 beacon and RO probe for {prefix} / {label}")

    # Follow v115's append order and preserve the rest of the decoder verbatim.
    lines = text.splitlines(keepends=True)
    last = beacon.end_lineno - 1
    end = probe.end_lineno - 1
    if not lines[last].rstrip().endswith(")") or lines[end].strip() != "}":
        raise SystemExit("unexpected CPU1 table layout")
    head, _, tail = lines[last].rpartition(")")
    if beacons:
        separator = " " if head.rstrip().endswith(",") else ", "
        lines[last] = f'{head}{separator}"{prefix}"){tail}'
    else:
        lines[last] = f'{head}"{prefix}",){tail}'
    lines.insert(end, f'    "{prefix}": {json.dumps(label)},\n')
    updated = "".join(lines)
    ast.parse(updated)
    return updated, True


def digest(text):
    return hashlib.sha256(text.encode()).hexdigest()


def repin(files, rel, pattern, want):
    text = files[rel]
    matches = list(re.finditer(pattern, text, re.MULTILINE))
    if len(matches) != 1:
        raise SystemExit(f"{rel}: expected exactly one digest pin")
    start, end = matches[0].span(1)
    files[rel] = text[:start] + want + text[end:]


def main():
    parser = argparse.ArgumentParser(description=__doc__, allow_abbrev=False)
    parser.add_argument("prefix", type=str.lower)
    parser.add_argument("label")
    parser.add_argument("--repo", type=Path, default=Path.cwd())
    parser.add_argument("--verify", action="store_true")
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--cpu1", action="store_true")
    mode.add_argument("--cpu1-repin", action="store_true")
    args = parser.parse_args()
    prefix, label, repo = args.prefix, args.label, args.repo
    if not re.fullmatch(r"[0-9a-f]{16}", prefix):
        raise SystemExit(f"prefix must be 16 lowercase hex chars, got {prefix!r}")

    # Validate every anchor and compute the entire chain before the first write.
    decoder = (repo / DECODER).read_bytes().decode()
    new_decoder, cpu1 = register_decoder(decoder, args)
    sums_rel, sums_name, sums_target = SUMS
    pins = [test for test, _ in WHOLE_FILE_PINS]
    original = {DECODER: decoder}
    for rel in [*BINDINGS, *pins, sums_rel]:
        original[rel] = (repo / rel).read_bytes().decode()
    if not cpu1:
        original[KEY_TEST] = (repo / KEY_TEST).read_bytes().decode()

    updated = original.copy()
    updated[DECODER] = new_decoder
    if not cpu1:
        updated[KEY_TEST] = add_legacy(original[KEY_TEST], "MEASURED", prefix, label)
    dec_sha = digest(new_decoder)
    print(f"decoder sha256: {dec_sha}")
    for rel in BINDINGS:
        repin(updated, rel, r'"decoder_sha256"\s*:\s*"([0-9a-f]{64})"', dec_sha)
        if json.loads(updated[rel]).get("decoder_sha256") != dec_sha:
            raise SystemExit(f"{rel}: missing top-level decoder_sha256")

    pin = r'^[ \t]*\w*BINDING_SHA256_PIN\s*=\s*\(\s*"([0-9a-f]{64})"\s*\)'
    for test_rel, binding_rel in WHOLE_FILE_PINS:
        repin(updated, test_rel, pin, digest(updated[binding_rel]))
    repin(updated, sums_rel, rf'^([0-9a-f]{{64}})[ \t]+{re.escape(sums_name)}[ \t]*\r?$',
          digest(updated[sums_target]))

    written = []
    try:
        for rel, text in updated.items():
            if text == original[rel]:
                continue
            path = repo / rel
            if path.read_bytes() != original[rel].encode():
                raise OSError(f"{rel} changed during registration")
            written.append(rel)
            path.write_bytes(text.encode())
            print(f"{rel}: updated")
    except OSError:
        for rel in reversed(written):
            path = repo / rel
            try:
                if path.read_bytes() != original[rel].encode():
                    path.write_bytes(original[rel].encode())
            except OSError as error:
                print(f"cannot restore {rel}: {error}", file=sys.stderr)
        raise

    if args.verify:
        print("\nrunning the affected suites")
        r = subprocess.run(
            [sys.executable, "-m", "pytest", "-q", KEY_TEST,
             "tests/test_y35a_exp30b_boot_capture.py",
             "tests/test_y35a_exp40_binding_backfill.py",
             "tests/test_y35a_exp41_binding_backfill.py",
             "tests/test_y35a_exp41_dra_writeback.py",
             "tests/test_y35a_exp42_binding_backfill.py",
             *(["tests/test_y35a_cpu1_ro_decoder_contract.py"] if cpu1 else [])],
            cwd=repo, capture_output=True, text=True)
        print(r.stdout[-1200:])
        if r.returncode:
            raise SystemExit("verify failed")


if __name__ == "__main__":
    main()
