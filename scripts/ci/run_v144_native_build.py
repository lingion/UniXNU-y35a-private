#!/usr/bin/env python3
"""Validate with the frozen runner and execute the explicit v144 adapter."""
from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import sys

BASE_PATH = Path(__file__).with_name("run_native_build.py")
BASE_SHA256 = "33a84d29c2fbeb911d70c2edf4f893fb9137060cce41056f3b7e2c4214cfb128"
MANIFEST = "ci/native-build-manifest.r208-ios12-bringup-v144-live51-dry-run.json"


def main(argv=None):
    if hashlib.sha256(BASE_PATH.read_bytes()).hexdigest() != BASE_SHA256:
        raise SystemExit("v144 adapter requires the unchanged native runner")
    parser = argparse.ArgumentParser(add_help=False, allow_abbrev=False)
    parser.add_argument("--earlylog-default-on", type=int, choices=(0, 1), default=0)
    gate, remaining = parser.parse_known_args(argv)
    backend = [sys.executable, "-B", str(BASE_PATH)]
    if gate.earlylog_default_on == 0:
        return subprocess.run(backend + remaining, check=False).returncode
    details = argparse.ArgumentParser(add_help=False, allow_abbrev=False)
    details.add_argument("--manifest", type=Path, required=True)
    details.add_argument("--repo-root", type=Path, default=Path.cwd())
    details.add_argument("--plan-only", action="store_true")
    args, _ = details.parse_known_args(remaining)
    repo = args.repo_root.resolve()
    if args.manifest.resolve() != (repo / MANIFEST).resolve():
        raise SystemExit("earlylog default opt-in requires the exact v144 live51 manifest")
    planned = list(remaining)
    if not args.plan_only:
        planned.append("--plan-only")
    result = subprocess.run(backend + planned, capture_output=True, text=True, check=False)
    if result.stderr:
        print(result.stderr, file=sys.stderr, end="")
    if result.returncode:
        print(result.stdout, end="")
        return result.returncode
    report = json.loads(result.stdout)
    command = list(report["command"])
    if command[:2] != ["python3", str(repo / "scripts/build-xnu-4903-native.py")]:
        raise SystemExit("frozen runner returned an unexpected builder command")
    command[1] = str(repo / "scripts/build-xnu-4903-v144.py")
    command.insert(1, "-B")
    command.extend(["--earlylog-default-on", "1"])
    report.update(command=command, plan_only=args.plan_only, earlylog_default_on=1,
        frozen_native_runner_sha256=BASE_SHA256,
        v144_runner_sha256=hashlib.sha256(Path(__file__).read_bytes()).hexdigest())
    print(json.dumps(report, indent=2), flush=True)
    if args.plan_only:
        return 0
    return subprocess.run(command, check=False).returncode


if __name__ == "__main__":
    raise SystemExit(main())
