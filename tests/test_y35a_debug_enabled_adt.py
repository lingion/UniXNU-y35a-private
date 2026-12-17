"""Opt-in /chosen/debug-enabled contract (PE_i_can_has_debugger gate)."""
import json
import os
import struct
import subprocess
import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts/y35a"))
from make_adt import make_tree  # noqa: E402
from test_board_adt import decode  # noqa: E402

SEED = bytes(range(64))
S = Path("/Users/lingion_k/unixnu-offline-scratch")
KERNEL = S / "m7-v10-build/run-49993832894/unixnu-kernel-49993832894/kernel/mach.development.t7001.unstripped"
QCDT = S / "exp43-fixA/g3-672/unpacked/y35a.qcdt"
TC = S / "ios12-16g102-staging/trustcache/merged-16g102-serialized.bin"
VAR = S / "ios12-r2-var/var-hfsx-64m-v2.raw"


def chosen(blob):
    (_, nodes), _ = decode(blob)
    return nodes["chosen"][0]


def test_default_omits_debug_enabled_and_is_byte_identical():
    default = make_tree(random_seed=SEED)
    explicit = make_tree(random_seed=SEED, debug_enabled=False)
    assert default == explicit
    assert "debug-enabled" not in chosen(explicit)
    assert b"debug-enabled" not in explicit


def test_opt_in_publishes_le32_one_under_chosen():
    tree = make_tree(random_seed=SEED, debug_enabled=True)
    assert chosen(tree)["debug-enabled"] == struct.pack("<I", 1)
    assert len(tree) <= 16384


def _package(tmp_path, *extra):
    if not all(p.exists() for p in (KERNEL, QCDT, TC, VAR)):
        pytest.skip("offline packaging inputs not present")
    d = tmp_path / "pkg"
    env = dict(os.environ, PATH="/tmp/w22lld:" + os.environ["PATH"])
    cmd = [sys.executable, str(ROOT / "scripts/y35a/package_native.py"), "--kernel", str(KERNEL),
           "--qcdt", str(QCDT), "--trust-cache", str(TC), "--directory", str(d),
           "--emmc-hfs-root", "disk0s33", "--var-ramdisk", str(VAR), *extra]
    r = subprocess.run(cmd, cwd=ROOT, capture_output=True, text=True, env=env, timeout=120)
    assert r.returncode == 0, r.stderr[-2000:]
    return json.loads((d / "manifest.json").read_text()), (d / "board.adt").read_bytes()


def test_package_default_has_no_debug_enabled(tmp_path):
    manifest, adt = _package(tmp_path)
    assert manifest["debug_enabled"] is False
    assert b"debug-enabled" not in adt


def test_package_opt_in_writes_debug_enabled(tmp_path):
    manifest, adt = _package(tmp_path, "--debug-enabled")
    assert manifest["debug_enabled"] is True
    assert b"debug-enabled" in adt
    assert chosen(adt)["debug-enabled"] == struct.pack("<I", 1)
