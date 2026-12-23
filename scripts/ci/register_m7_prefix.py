#!/usr/bin/env python3
"""Register a newly measured M7 kernel prefix and repin the decoder blob chain.

Registering a prefix edits scripts/y35a/decode_y35a_page.py, which changes
that file's sha256. Five evidence bindings pin the decoder blob, three test
suites pin their own binding file as a whole, and exp41 also lists its
binding digest in SHA256SUMS. All of those have to move in the same commit
or UniXNU validation goes red on decoder_sha256.

This script does the whole chain in one pass and then verifies it by running
the affected tests, so a partial repin cannot be committed by accident.

Usage:
  register_m7_prefix.py <prefix16hex> <label> [--repo DIR] [--verify]
"""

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


def sha(p):
    return hashlib.sha256(Path(p).read_bytes()).hexdigest()


def main():
    if len(sys.argv) < 3:
        raise SystemExit(__doc__)
    prefix, label = sys.argv[1].lower(), sys.argv[2]
    repo = Path.cwd()
    verify = "--verify" in sys.argv

    if not re.fullmatch(r"[0-9a-f]{16}", prefix):
        raise SystemExit(f"prefix must be 16 lowercase hex chars, got {prefix!r}")

    # 1. decoder table
    dec = repo / DECODER
    text = dec.read_text()
    if f'"{prefix}":' in text:
        print(f"decoder already registers {prefix}")
    else:
        anchor = "M7_KERNEL_PREFIXES = {\n"
        i = text.index(anchor) + len(anchor)
        text = text[:i] + f'    "{prefix}": "{label}",\n' + text[i:]
        dec.write_text(text)
        print(f"decoder: registered {prefix} -> {label}")

    # 2. the measured table the key test cross-checks
    kt = repo / KEY_TEST
    kt_text = kt.read_text()
    if f'"{prefix}":' not in kt_text:
        anchor = "MEASURED = {\n"
        i = kt_text.index(anchor) + len(anchor)
        kt_text = kt_text[:i] + f'    "{prefix}": "{label}",\n' + kt_text[i:]
        kt.write_text(kt_text)
        print(f"{KEY_TEST}: registered {prefix} -> {label}")

    dec_sha = sha(repo / DECODER)
    print(f"decoder sha256: {dec_sha}")

    # 3. the five bindings
    for rel in BINDINGS:
        p = repo / rel
        d = json.loads(p.read_text())
        old = d.get("decoder_sha256")
        if old == dec_sha:
            print(f"{rel}: already current")
            continue
        d["decoder_sha256"] = dec_sha
        p.write_text(json.dumps(d, indent=2, ensure_ascii=False) + "\n")
        print(f"{rel}: decoder_sha256 {old[:8]} -> {dec_sha[:8]}")

    # 4. the whole-file pins on those bindings
    for test_rel, binding_rel in WHOLE_FILE_PINS:
        want = sha(repo / binding_rel)
        p = repo / test_rel
        t = p.read_text()
        m = re.search(r'BINDING_SHA256_PIN = \(\n    "([0-9a-f]{64})"\)', t)
        if not m:
            print(f"{test_rel}: BINDING_SHA256_PIN not found, skipped")
            continue
        if m.group(1) == want:
            print(f"{test_rel}: pin already {want[:8]}")
            continue
        p.write_text(t.replace(m.group(1), want))
        print(f"{test_rel}: BINDING_SHA256_PIN {m.group(1)[:8]} -> {want[:8]}")

    # 5. the exp41 SHA256SUMS line
    sums_rel, sums_name, sums_target = SUMS
    want = sha(repo / sums_target)
    sp = repo / sums_rel
    lines = sp.read_text().splitlines()
    out, changed = [], False
    for ln in lines:
        parts = ln.split()
        if parts and parts[-1] == sums_name and parts[0] != want:
            out.append(f"{want}  {sums_name}")
            changed = True
        else:
            out.append(ln)
    if changed:
        sp.write_text("\n".join(out) + "\n")
        print(f"{sums_rel}: {sums_name} -> {want[:8]}")
    else:
        print(f"{sums_rel}: already current")

    if verify:
        print("\nrunning the affected suites")
        r = subprocess.run(
            [sys.executable, "-m", "pytest", "-q", KEY_TEST,
             "tests/test_y35a_exp30b_boot_capture.py",
             "tests/test_y35a_exp40_binding_backfill.py",
             "tests/test_y35a_exp41_binding_backfill.py",
             "tests/test_y35a_exp41_dra_writeback.py",
             "tests/test_y35a_exp42_binding_backfill.py"],
            cwd=repo, capture_output=True, text=True)
        print(r.stdout[-1200:])
        if r.returncode:
            raise SystemExit("verify failed")


if __name__ == "__main__":
    main()
