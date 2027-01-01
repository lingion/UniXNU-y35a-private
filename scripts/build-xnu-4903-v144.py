#!/usr/bin/env python3
"""Add an explicit v144 flag to the hash-frozen native builder."""
from __future__ import annotations

import argparse
import functools
import hashlib
import importlib.util
import json
from pathlib import Path

BASE_PATH = Path(__file__).with_name("build-xnu-4903-native.py")
BASE_SHA256 = "74a78a3b363e3e80a7baea32c5c0caf540300f96564143c8fbbeb9a83432773b"
Y35A_EARLYLOG_DEFAULT_ON_V144_FLAG = "-DY35A_EARLYLOG_DEFAULT_ON_V144=1"
if hashlib.sha256(BASE_PATH.read_bytes()).hexdigest() != BASE_SHA256:
    raise RuntimeError("v144 adapter requires the unchanged native builder")
_spec = importlib.util.spec_from_file_location("v144_frozen_native_builder", BASE_PATH)
_base = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(_base)
_make_step_command = _base.make_step_command


def opt_in(argv=None):
    parser = argparse.ArgumentParser(add_help=False, allow_abbrev=False)
    parser.add_argument("--earlylog-default-on", type=int, choices=(0, 1), default=0)
    return parser.parse_known_args(argv)


def parse_args(argv=None):
    gate, remaining = opt_in(argv)
    args = _base.parse_args(remaining)
    args.earlylog_default_on = gate.earlylog_default_on
    return args


def make_step_command(target, *, earlylog_default_on=0, **options):
    if earlylog_default_on not in (0, 1):
        raise ValueError("earlylog default must be 0 or 1")
    command = _make_step_command(target, **options)
    if target == "build" and earlylog_default_on == 1:
        indices = [i for i, value in enumerate(command) if value.startswith("OTHER_CFLAGS=")]
        if len(indices) != 1 or any("Y35A_EARLYLOG_DEFAULT_ON_V144" in value for value in command):
            raise ValueError("ambiguous v144 compiler flag injection")
        command[indices[0]] += " " + Y35A_EARLYLOG_DEFAULT_ON_V144_FLAG
    return command


class ProfileJSON:
    """Retain the adapter identity wherever the builder emits its profile."""

    def __getattr__(self, name):
        return getattr(json, name)

    def dumps(self, value, *args, **kwargs):
        if isinstance(value, dict) and isinstance(value.get("build_profile"), dict):
            value = dict(value)
            profile = dict(value["build_profile"])
            flags = list(profile.get("other_cflags", []))
            if Y35A_EARLYLOG_DEFAULT_ON_V144_FLAG not in flags:
                flags.append(Y35A_EARLYLOG_DEFAULT_ON_V144_FLAG)
            profile.update(other_cflags=flags, earlylog_default_on=1,
                v144_adapter_sha256=hashlib.sha256(Path(__file__).read_bytes()).hexdigest(),
                frozen_native_builder_sha256=BASE_SHA256)
            value["build_profile"] = profile
        return json.dumps(value, *args, **kwargs)


def main(argv=None):
    gate, remaining = opt_in(argv)
    if gate.earlylog_default_on == 0:
        return _base.main(remaining)
    original_make, original_json = _base.make_step_command, _base.json
    _base.make_step_command = functools.partial(make_step_command, earlylog_default_on=1)
    _base.json = ProfileJSON()
    try:
        return _base.main(remaining)
    finally:
        _base.make_step_command, _base.json = original_make, original_json


if __name__ == "__main__":
    raise SystemExit(main())
