"""Contract tests for scripts/y35a/sync_exp_manifest.py.

Positive cases run read-only on the real repo. Negative cases mutate a
sandbox copy (ci/, patches/, decoder) under tmp_path; the real worktree is
never written.
"""

from __future__ import annotations

import hashlib
import json
import os
import shutil
import subprocess
import sys
from pathlib import Path

import pytest

HERE = Path(__file__).resolve().parent
TOOL = next(p for p in (HERE.parent / "scripts/y35a/sync_exp_manifest.py",
                        HERE.parents[1] / "scripts/y35a/sync_exp_manifest.py") if p.is_file())
REPO = Path(os.environ.get("Y35A_REPO_ROOT", "/Users/lingion_k/unixnu-ci-package-worktree"))
XNU_BASE = Path(os.environ.get("Y35A_XNU_BASE", "/Users/lingion_k/unixnu-offline-scratch/exp43-prep/xnu"))
M43 = "ci/native-build-manifest.r208-exp43-v1.json"
M44 = "ci/native-build-manifest.r208-exp44-v1.json"
P44 = "ci/native-source-provenance.r208-exp44-v1.json"
ENOTSUP = "patches/xnu/native-y35a-pthread-syscall-enotsup-v1.patch"

pytestmark = pytest.mark.skipif(not (REPO / M44).is_file(), reason="repo not present")


def run(repo: Path, manifest: str, *extra: str):
    r = subprocess.run([sys.executable, str(TOOL), "--repo-root", str(repo),
                        "--manifest", manifest, *extra], capture_output=True, text=True)
    return r.returncode, r.stdout + r.stderr


@pytest.fixture
def sandbox(tmp_path: Path) -> Path:
    root = tmp_path / "repo"
    for sub in ("ci", "patches"):
        shutil.copytree(REPO / sub, root / sub)
    (root / "scripts/y35a").mkdir(parents=True)
    shutil.copy(REPO / "scripts/y35a/decode_y35a_page.py", root / "scripts/y35a")
    return root


@pytest.fixture
def synced44(sandbox: Path) -> Path:
    code, out = run(sandbox, M44, "--write")
    assert code == 0, out
    return sandbox


def load(p: Path):
    return json.loads(p.read_text())


def save(p: Path, doc) -> None:
    p.write_text(json.dumps(doc, indent=2) + "\n")


def reseal(root: Path) -> None:
    """Re-pin source_provenance_sha256 so only the injected defect remains."""
    m = load(root / M44)
    m["source_provenance_sha256"] = hashlib.sha256((root / P44).read_bytes()).hexdigest()
    save(root / M44, m)


# ------------------------------------------------------------ positive
def test_exp43_real_check_passes():
    code, out = run(REPO, M43, "--check")
    assert code == 0, out
    assert "RESULT PASS" in out


def test_exp44_real_check_passes():
    code, out = run(REPO, M44, "--check")
    assert code == 0, out
    assert "RESULT PASS" in out


def test_stale_nested_order44_entry_fails(synced44: Path):
    stale = "3a2c67212f9fb178a0cb08f3d13cd9c34a706d4f3280d8e808d9984ac0cc8955"
    for p in (synced44 / M44, synced44 / P44):
        doc = load(p)
        doc["exp44_experiment"]["order44_entry"]["sha256"] = stale
        save(p, doc)
    reseal(synced44)
    code, out = run(synced44, M44, "--check")
    assert code == 1
    fails = [l for l in out.splitlines() if l.startswith("FAIL [")]
    assert fails == ["FAIL [B patch-lists] 2 issue(s)"], out
    assert out.count("stale nested entry") == 2 and "order44_entry" in out


def test_exp44_write_repairs_then_check_passes(synced44: Path):
    m = load(synced44 / M44)
    disk = hashlib.sha256((synced44 / ENOTSUP).read_bytes()).hexdigest()
    assert m["exp44_experiment"]["order44_entry"]["sha256"] == disk
    assert load(synced44 / P44)["exp44_experiment"]["order44_entry"]["sha256"] == disk
    code, out = run(synced44, M44, "--check")
    assert code == 0 and "RESULT PASS" in out, out
    code, out = run(synced44, M44, "--write")  # idempotent
    assert code == 0 and "WRITE" not in out, out


@pytest.mark.skipif(not (XNU_BASE / ".git").exists(), reason="no clean xnu base")
def test_exp44_chain_apply_on_clean_base(synced44: Path):
    code, out = run(synced44, M44, "--check", "--xnu-base", str(XNU_BASE))
    assert code == 0 and "ok   [A chain-apply]" in out, out


# ------------------------------------------------------------ negative
def test_corrupt_hunk_fails(synced44: Path):
    p = synced44 / ENOTSUP
    lines = p.read_text().splitlines(keepends=True)
    idx = next(i for i, l in enumerate(lines) if l.startswith("+") and not l.startswith("+++"))
    lines[idx] = lines[idx][1:]  # drop '+' prefix -> git "corrupt patch"
    p.write_text("".join(lines))
    code, out = run(synced44, M44, "--check")
    assert code == 1 and "FAIL [A patch-format]" in out and "corrupt patch" in out, out
    code, out = run(synced44, M44, "--write")
    assert code == 1 and "REFUSED" in out, out


def test_truncated_hunk_count_fails(synced44: Path):
    p = synced44 / ENOTSUP
    lines = p.read_text().splitlines(keepends=True)
    p.write_text("".join(lines[:-3]))
    code, out = run(synced44, M44, "--check")
    assert code == 1 and "hunk line counts off" in out, out


def test_provenance_order_swap_fails(synced44: Path):
    prov = load(synced44 / P44)
    prov["patches"][3], prov["patches"][4] = prov["patches"][4], prov["patches"][3]
    save(synced44 / P44, prov)
    reseal(synced44)
    code, out = run(synced44, M44, "--check")
    assert code == 1 and "patch list differs at index 3" in out, out


def test_manifest_sha_drift_fails(synced44: Path):
    m = load(synced44 / M44)
    m["patches"][-1]["sha256"] = "0" * 64
    save(synced44 / M44, m)
    code, out = run(synced44, M44, "--check")
    assert code == 1 and "sha256 drift" in out, out


def test_source_provenance_sha_mismatch_fails(synced44: Path):
    m = load(synced44 / M44)
    m["source_provenance_sha256"] = "f" * 64
    save(synced44 / M44, m)
    code, out = run(synced44, M44, "--check")
    assert code == 1 and "FAIL [C provenance-sha]" in out, out
    code, out = run(synced44, M44, "--write")
    assert code == 0 and "source_provenance_sha256 ->" in out, out


def _inject_mark(root: Path, slot: str) -> None:
    p = root / ENOTSUP
    text = p.read_text()
    text = text.replace("+\tY35A_PTH_SYSCALL_GUARD(0xD8);\n",
                        f"+\tY35A_PTH_SYSCALL_GUARD(0xD8);\n+\tY35A_TMARK({slot});\n", 1)
    p.write_text(text)
    # keep the hunk header consistent so only D (not A) trips
    lines = p.read_text().splitlines(keepends=True)
    pos = next(i for i, l in enumerate(lines) if f"Y35A_TMARK({slot})" in l)
    hdr = max(i for i in range(pos) if lines[i].startswith("@@"))
    import re
    m = re.match(r"@@ -(\d+),(\d+) \+(\d+),(\d+) @@(.*)", lines[hdr], re.S)
    a, b, c, d, rest = m.groups()
    lines[hdr] = f"@@ -{a},{b} +{c},{int(d) + 1} @@{rest}"
    p.write_text("".join(lines))
    reseal_patch_sha(root)


def reseal_patch_sha(root: Path) -> None:
    """Re-pin the mutated patch sha in manifest+provenance so only D trips."""
    disk = hashlib.sha256((root / ENOTSUP).read_bytes()).hexdigest()
    for rel in (M44, P44):
        doc = load(root / rel)
        for e in doc["patches"]:
            if e["path"] == ENOTSUP:
                e["sha256"] = disk
        doc["exp44_experiment"]["order44_entry"]["sha256"] = disk
        save(root / rel, doc)
    reseal(root)


@pytest.mark.parametrize("slot,needle", [
    ("0xD2", "written by both"),            # exp43 mountroot marker already owned
    ("0xBC", "DEFAULT_RESERVED"),           # decoder reserved canary set
    ("0xCE", "frozen decoder slot"),        # exp41 frozen label
])
def test_conflicting_tmark_fails(synced44: Path, slot: str, needle: str):
    _inject_mark(synced44, slot)
    code, out = run(synced44, M44, "--check")
    assert code == 1 and "FAIL [D marker-slots]" in out and needle in out, out
    assert "FAIL [A patch-format]" not in out, out


def test_volumes_path_fails(synced44: Path):
    m = load(synced44 / M44)
    m["exp44_experiment"]["evidence"] = "/Volumes/Mobile/unixnu-evidence-backup/x.md"
    save(synced44 / M44, m)
    code, out = run(synced44, M44, "--check")
    assert code == 1 and "FAIL [E forbidden]" in out and "/Volumes/" in out, out
    code, out = run(synced44, M44, "--write")
    assert code == 1 and "REFUSED" in out


def test_10063_patch_fails(synced44: Path):
    m = load(synced44 / M44)
    m["patches"].append({"order": len(m["patches"]), "target_tree": "xnu-source",
                         "path": "patches/xnu/xnu-10063-base.patch", "sha256": "0" * 64})
    save(synced44 / M44, m)
    code, out = run(synced44, M44, "--check")
    assert code == 1 and "10063" in out, out
