"""Offline CI gate for the D2/D3 driver evidence matrix.

Contract: docs/design/d2-d3-offline-driver-matrix-20261202.md

This is a CI-only, offline gate. It never runs a build, apply-check or device
command and never invents runtime evidence. It asserts the matrix stays
fail-closed:

- the matrix document keeps `device_run_allowed=false` and D1/D2/D3 NOT_MET;
- no tracked manifest or CI contract claims `device_run_allowed=true`;
- no `y35a` device/component registration or `native-y35a-*` /
  `native-touch-personality` patch-series entry exists that could be read as a
  runtime D2/D3 claim while the gate is closed.

When a claim is legitimately promoted (a `y35a` entry, a verified driver
component, a series entry), the matching assertion here must be updated in the
same change that carries the promotion, so the gate never silently passes.
"""

from __future__ import annotations

from pathlib import Path
import re
import unittest


ROOT = Path(__file__).resolve().parents[1]
MATRIX = ROOT / "docs/design/d2-d3-offline-driver-matrix-20261202.md"
DEVICES = ROOT / "devices.toml"
COMPONENTS = ROOT / "components.toml"
SERIES = ROOT / "profiles/arch/arm64/patches/xnu/series"


def read(relative: str) -> str:
    return (ROOT / relative).read_text(encoding="utf-8")


class D2D3MatrixFailClosedTest(unittest.TestCase):
    def test_matrix_document_is_committed_at_expected_path(self):
        self.assertTrue(MATRIX.is_file(), f"missing {MATRIX.relative_to(ROOT)}")

    def test_matrix_declares_device_run_allowed_false(self):
        text = read("docs/design/d2-d3-offline-driver-matrix-20261202.md")
        self.assertIn("`device_run_allowed=false`", text)

    def test_matrix_declares_d1_d2_d3_not_met(self):
        text = read("docs/design/d2-d3-offline-driver-matrix-20261202.md")
        self.assertIn("D1、D2、D3 全部 `NOT_MET`", text)

    def test_matrix_disclaims_runtime_evidence(self):
        text = read("docs/design/d2-d3-offline-driver-matrix-20261202.md")
        self.assertIn("不构成任何 runtime 证据", text)
        self.assertIn("不把任何静态结论升级为功能性", text)

    def test_matrix_does_not_claim_runtime_confirmed_for_any_row(self):
        """No judged row may read as a functional Y35A runtime CONFIRMED."""
        text = read("docs/design/d2-d3-offline-driver-matrix-20261202.md")
        for line in text.splitlines():
            if line.lstrip().startswith("|") and "CONFIRMED" in line:
                self.assertNotIn("RUNTIME_CONFIRMED", line)


class D2D3NoFalseRunClaimTest(unittest.TestCase):
    def test_no_tracked_manifest_claims_device_run_allowed_true(self):
        offenders: list[str] = []
        for path in ROOT.rglob("*.json"):
            relative = path.relative_to(ROOT).as_posix()
            if not relative.startswith(("ci/", "docs/", ".")):
                continue
            text = path.read_text(encoding="utf-8")
            if re.search(r"device_run_allowed['\"]?\s*[:=]\s*['\"]?true", text):
                offenders.append(relative)
        self.assertEqual(offenders, [])


class D2D3RegistrationGateTest(unittest.TestCase):
    def test_devices_toml_has_no_y35a_entry(self):
        text = DEVICES.read_text(encoding="utf-8")
        for line in text.splitlines():
            if re.match(r"\s*\[\[device\]\]", line):
                self.assertNotIn("y35a", line)

    def test_components_toml_has_no_y35a_registration(self):
        text = COMPONENTS.read_text(encoding="utf-8")
        for line in text.splitlines():
            if re.search(r"verified_devices", line):
                self.assertNotIn("y35a", line)

    def test_patch_series_has_no_native_y35a_or_touch_personality_entry(self):
        text = SERIES.read_text(encoding="utf-8")
        for line in text.splitlines():
            if line.strip().startswith("#") or not line.strip():
                continue
            self.assertNotIn("native-y35a-", line)
            self.assertNotIn("native-touch-personality", line)


if __name__ == "__main__":
    unittest.main()
