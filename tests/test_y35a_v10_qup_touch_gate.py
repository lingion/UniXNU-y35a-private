"""M7 v10: Patch 61 gates NativeQupI2c/NativeHidDigitizer behind #if 0."""
import hashlib
import json
import re
import shutil
import subprocess
import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts" / "ci"))
import run_native_build  # noqa: E402

PREP = Path("/Users/lingion_k/unixnu-offline-scratch/exp43-prep/xnu/iokit/KernelConfigTables.cpp")
P61 = "patches/xnu/native-y35a-disable-qup-touch-personality-v1.patch"
V10 = ROOT / "ci/native-build-manifest.r208-ios12-bringup-v10.json"
V10P = ROOT / "ci/native-source-provenance.r208-ios12-bringup-v10.json"
KCT = "iokit/KernelConfigTables.cpp"


def h(p):
    return hashlib.sha256(Path(p).read_bytes()).hexdigest()


def manifest():
    return json.loads(V10.read_text())


def active_lines(text):
    """Return lines that are active under a simple #if 0 / #if evaluator."""
    out, stack = [], []
    for line in text.splitlines():
        s = line.strip()
        if s.startswith("#if"):
            stack.append(s == "#if 0")
        elif s.startswith("#endif"):
            stack.pop()
        elif not any(stack):
            out.append(line)
    return "\n".join(out)


@pytest.fixture(scope="module")
def patched(tmp_path_factory):
    if not PREP.is_file():
        pytest.skip("exp43-prep source not available")
    d = tmp_path_factory.mktemp("kct")
    (d / "iokit").mkdir()
    shutil.copy(PREP, d / KCT)
    subprocess.run(["git", "init", "-q"], cwd=d, check=True)
    # exp43-prep already carries orders 0..2; apply later KernelConfigTables patches in order.
    for p in manifest()["patches"]:
        if p["order"] < 57:
            continue
        if KCT not in (ROOT / p["path"]).read_text(errors="replace"):
            continue
        subprocess.run(["git", "apply", "--check", str(ROOT / p["path"])], cwd=d, check=True)
        subprocess.run(["git", "apply", str(ROOT / p["path"])], cwd=d, check=True)
    return (d / KCT).read_text()


def test_patch61_applies_and_gates_touch(patched):
    act = active_lines(patched)
    for name in ("NativeQupI2c", "NativeHidDigitizer"):
        lit = "'IOClass'         = %s;" % name
        assert lit in patched and lit not in act, name
    for name in ("NativeDisplay", "QcomIOSurfaceRoot", "AppleKeyStore", "NativeSdcc",
                 "IOBlockStorageDriver", "IOGUIDPartitionScheme", "IOMediaBSDClient"):
        assert "'IOClass'         = %s;" % name in act, name


def test_v10_manifest_and_provenance():
    m = manifest()
    assert m["m7_bringup"]["patch_count"] == 62 == len(m["patches"])
    assert [p["order"] for p in m["patches"]] == sorted(p["order"] for p in m["patches"])
    last = m["patches"][-1]
    assert last == {"order": 61, "path": P61, "sha256": h(ROOT / P61), "target_tree": "xnu-source"}
    for p in m["patches"]:
        assert h(ROOT / p["path"]) == p["sha256"], p["path"]
    pv = json.loads(V10P.read_text())
    assert pv["patches"] == m["patches"]
    assert m["source_provenance_sha256"] == h(V10P)
    b = m["m7_bringup"]
    assert b["name"] == "r208-ios12-bringup-v10" and b["base"] == "r208-ios12-bringup-v9"
    assert b["order61_entry"] == last and pv["m7_bringup"] == b
    dp = b["driver_personalities"]
    for k in ("NativeQupI2c", "NativeHidDigitizer"):
        assert dp[k]["enabled"] is False and dp[k]["disabled_by"] == P61
    for k in ("NativeDisplay", "QcomIOSurfaceRoot", "AppleKeyStore"):
        assert dp[k]["enabled"] is True
    run_native_build.validate_native_provenance(m, ROOT)


def test_v1_to_v9_unmodified():
    files = [f"ci/native-{k}.r208-ios12-bringup-v{i}.json"
             for i in range(1, 10) for k in ("build-manifest", "source-provenance")]
    files = [f for f in files if (ROOT / f).exists()]
    r = subprocess.run(["git", "diff", "--quiet", "HEAD", "--", *files], cwd=ROOT)
    assert r.returncode == 0
