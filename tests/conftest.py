"""Pytest collection guards for orphan contract tests.

tests/orphan-contracts.json registers test files whose required artifacts
(patches, evidence device-sequence scripts, kits/XnuPrelink legacy modules)
never existed in this repository's history. The files are kept unchanged as
historical records; they are excluded from pytest collection while any
registered artifact is missing, so a full-suite run reports real regressions
instead of drowning in FileNotFoundError collection errors. When every
artifact of an entry reappears on disk the file is collected again
automatically — restoring the lineage re-arms its contracts.

This guard affects pytest collection only. The package CI step that runs
`python -m unittest` with an explicit file list is unaffected.
"""
import json
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
REGISTRY = Path(__file__).resolve().parent / "orphan-contracts.json"

collect_ignore = []
if REGISTRY.exists():
    _entries = json.loads(REGISTRY.read_text(encoding="utf-8"))["orphan_tests"]
    for _rel, _info in _entries.items():
        if any(not (ROOT / artifact).exists() for artifact in _info["required_artifacts"]):
            collect_ignore.append(str(Path(__file__).resolve().parent / Path(_rel).relative_to("tests")))