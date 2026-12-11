"""Contract lock for the committed xz-compressed disasm evidence pins.

The exp-30b LINKED-GATE formal Actions execution needs four byte-exact
disassembly inputs that only exist as local artifacts: the exp-30
baseline disasm and the exp-29/28/27 negative disassemblies. They are
committed xz-compressed under evidence/gates/disasm-pins/ so the runner
decompresses and sha-verifies them instead of re-disassembling with a
possibly different objdump version. These tests lock:
  1. the manifest lists exactly the four pins, no extras, no missing;
  2. each xz blob matches its manifest xz sha256 and size;
  3. each decompressed stream matches its manifest uncompressed sha256
     and size (byte-exact roundtrip);
  4. the manifest values agree with the gate's own pinned constants
     (EXP30_DISASM_SHA256 / NEGATIVE_DISASM_SHA256), so the committed
     pins can never silently diverge from what the gate will verify.
"""
from __future__ import annotations

import hashlib
import importlib.util
import json
import lzma
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
PINS_MANIFEST = ROOT / "evidence/gates/disasm-pins/PINS.json"
PINS_DIR = PINS_MANIFEST.parent
GATE_PATH = ROOT / "evidence/gates/2026-12-10T1455Z-exp30b/gen_linked_gate_30b.py"

EXPECTED_FILES = {
    "linked-gate-candidate.disasm.xz",
    "exp29-27132c2-kernel.disasm.xz",
    "exp28-ac3bd64-kernel.disasm.xz",
    "exp27-c77051a-kernel.disasm.xz",
}


def load_gate():
    spec = importlib.util.spec_from_file_location("gate30b_pins", GATE_PATH)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


def load_manifest():
    return json.loads(PINS_MANIFEST.read_text(encoding="utf-8"))


class DisasmPinsManifestTest(unittest.TestCase):
    def test_manifest_lists_exactly_the_four_pins(self):
        manifest = load_manifest()
        self.assertEqual(set(manifest), EXPECTED_FILES)

    def test_directory_contains_no_unlisted_blobs(self):
        on_disk = {p.name for p in PINS_DIR.iterdir()
                   if p.name != "PINS.json" and not p.name.startswith(".")}
        self.assertEqual(on_disk, EXPECTED_FILES)

    def test_manifest_values_agree_with_gate_pinned_constants(self):
        gate = load_gate()
        manifest = load_manifest()
        self.assertEqual(
            manifest["linked-gate-candidate.disasm.xz"]["uncompressed_sha256"],
            gate.EXP30_DISASM_SHA256)
        for name, key in (("exp29", "exp29-27132c2-kernel.disasm.xz"),
                          ("exp28", "exp28-ac3bd64-kernel.disasm.xz"),
                          ("exp27", "exp27-c77051a-kernel.disasm.xz")):
            with self.subTest(negative=name):
                self.assertEqual(
                    manifest[key]["uncompressed_sha256"],
                    gate.NEGATIVE_DISASM_SHA256[name])


class DisasmPinsBlobTest(unittest.TestCase):
    def test_xz_blobs_match_manifest_sha_and_size(self):
        manifest = load_manifest()
        for name, meta in manifest.items():
            with self.subTest(pin=name):
                data = (PINS_DIR / name).read_bytes()
                self.assertEqual(len(data), meta["xz_size"])
                self.assertEqual(
                    hashlib.sha256(data).hexdigest(), meta["xz_sha256"])

    def test_decompressed_streams_match_manifest_sha_and_size(self):
        manifest = load_manifest()
        for name, meta in manifest.items():
            with self.subTest(pin=name):
                raw = lzma.decompress((PINS_DIR / name).read_bytes())
                self.assertEqual(len(raw), meta["uncompressed_size"])
                self.assertEqual(
                    hashlib.sha256(raw).hexdigest(),
                    meta["uncompressed_sha256"])


if __name__ == "__main__":
    unittest.main()