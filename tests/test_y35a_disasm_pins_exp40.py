"""Contract lock for the exp-40 LINKED-GATE disasm evidence pins (ruling C2).

The exp40 gate keeps its OWN manifest (PINS-exp40.json in the gate round
directory); the frozen 30b PINS.json five-key closed set, its contract
(tests/test_y35a_disasm_pins.py) and the 30b workflow stay byte-frozen.
The three negative xz blobs are SHARED with evidence/gates/disasm-pins/
(one physical copy, referenced by both manifests); the two exp40-specific
xz blobs (exp31 baseline + exp40 candidate stripped) live in the gate
directory. These tests lock:
  1. the exp40 manifest lists exactly five pins, no extras, no missing;
  2. the gate directory carries exactly the two gate-dir blobs plus the
     manifest and the gate source (raw disasm/pycache are gitignored or
     transient and excluded by name);
  3. each xz blob matches its manifest xz sha256/size, and each
     decompressed stream matches its uncompressed sha256/size;
  4. shared-blob entries equal the 30b manifest entries value-for-value
     (a silent divergence between the two manifests turns red);
  5. the manifest values agree with the exp40 gate's own pinned constants
     (EXP31_DISASM_SHA256 / NEGATIVE_DISASM_SHA256);
  6. the stripped pin reconstructs the measured full exp40 candidate
     disasm identity (path line re-inserted), and is NOT the full file.
"""
from __future__ import annotations

import hashlib
import importlib.util
import json
import lzma
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
# full-path literals below are GATE_INPUTS declaration anchors:
#   evidence/gates/2026-12-13T0125Z-exp40/PINS-exp40.json
#   evidence/gates/2026-12-13T0125Z-exp40/gen_linked_gate_exp40.py
#   evidence/gates/disasm-pins/PINS.json
GATE_DIR = ROOT / "evidence/gates/2026-12-13T0125Z-exp40"
PINS_MANIFEST = GATE_DIR / "PINS-exp40.json"
SHARED_PINS_DIR = ROOT / "evidence/gates/disasm-pins"
SHARED_MANIFEST = SHARED_PINS_DIR / "PINS.json"
GATE_PATH = GATE_DIR / "gen_linked_gate_exp40.py"

SHARED_KEYS = {
    "exp29-27132c2-kernel.disasm.xz",
    "exp28-ac3bd64-kernel.disasm.xz",
    "exp27-c77051a-kernel.disasm.xz",
}
GATE_DIR_KEYS = {
    "exp31-baseline.disasm.xz",
    "exp40-candidate-stripped.disasm.xz",
}
EXPECTED_FILES = SHARED_KEYS | GATE_DIR_KEYS
STRIPPED_PIN = "exp40-candidate-stripped.disasm.xz"
# local-only authoring artifact: the 98 MB raw disasm is gitignored
# (.gitignore: /evidence/**/*.disasm). When present under work/, the pin
# must be EXACTLY its path-stripped bytes; on a fresh checkout the
# derivation chain is locked manifest-internally instead.
CANDIDATE_DISASM = GATE_DIR / "work/exp40-candidate.disasm"
# measured full-file identity of the authoring disasm (2026-12-13,
# round-exp40-g5-draft-20261212-2330/work, fresh shasum):
CANDIDATE_FULL_SHA = ("e83ba1a6d69f40fb5f2dc97a9ed1eaa5239b46c420a0f0a7e7"
                      "c0592e2c58c63d")
CANDIDATE_FULL_SIZE = 98351960
CANDIDATE_PATH_LINE = (
    b"/Volumes/Mobile/UniXNU-build/artifacts/48968635211/"
    b"ramboot-unpacked/kernel.macho:\tfile format mach-o arm64")


def load_gate():
    spec = importlib.util.spec_from_file_location("gate40_pins", GATE_PATH)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


def load_manifest():
    return json.loads(PINS_MANIFEST.read_text(encoding="utf-8"))


def blob_path(name, meta):
    if meta["blob_dir"] == "disasm-pins":
        return SHARED_PINS_DIR / name
    return GATE_DIR / name


class Exp40PinsManifestTest(unittest.TestCase):
    def test_manifest_lists_exactly_the_five_pins(self):
        self.assertEqual(set(load_manifest()), EXPECTED_FILES)

    def test_blob_dir_partition_is_exact(self):
        manifest = load_manifest()
        for name, meta in manifest.items():
            with self.subTest(pin=name):
                want = "disasm-pins" if name in SHARED_KEYS else "gate-dir"
                self.assertEqual(meta["blob_dir"], want)

    def test_gate_directory_contains_no_unlisted_blobs(self):
        # only gate-dir blobs live here; shared negatives stay in the
        # 30b pins dir (ruling C2: one physical copy, two manifests)
        allowed = GATE_DIR_KEYS | {"PINS-exp40.json",
                                   "gen_linked_gate_exp40.py"}
        on_disk = {p.name for p in GATE_DIR.iterdir()
                   if not p.name.startswith(".")
                   and p.name not in ("work", "__pycache__")
                   and not p.name.endswith(".disasm")}
        self.assertEqual(on_disk, allowed)

    def test_shared_entries_equal_the_30b_manifest_values(self):
        manifest = load_manifest()
        shared = json.loads(SHARED_MANIFEST.read_text(encoding="utf-8"))
        for name in SHARED_KEYS:
            with self.subTest(pin=name):
                for key in ("uncompressed_sha256", "uncompressed_size",
                            "xz_sha256", "xz_size"):
                    self.assertEqual(manifest[name][key], shared[name][key])

    def test_manifest_values_agree_with_gate_pinned_constants(self):
        gate = load_gate()
        manifest = load_manifest()
        self.assertEqual(
            manifest["exp31-baseline.disasm.xz"]["uncompressed_sha256"],
            gate.EXP31_DISASM_SHA256)
        for name, key in (("exp29", "exp29-27132c2-kernel.disasm.xz"),
                          ("exp28", "exp28-ac3bd64-kernel.disasm.xz"),
                          ("exp27", "exp27-c77051a-kernel.disasm.xz")):
            with self.subTest(negative=name):
                self.assertEqual(
                    manifest[key]["uncompressed_sha256"],
                    gate.NEGATIVE_DISASM_SHA256[name])


class Exp40StrippedPinTest(unittest.TestCase):
    def test_stripped_pin_derives_from_local_candidate_disasm(self):
        if not CANDIDATE_DISASM.exists():
            self.skipTest("authoring disasm not on this checkout "
                          "(gitignored); manifest-internal leg still runs")
        raw = CANDIDATE_DISASM.read_bytes()
        lines = raw.split(b"\n")
        self.assertEqual(lines[0], b"")
        self.assertEqual(lines[1], CANDIDATE_PATH_LINE)
        stripped = b"\n".join(lines[:1] + lines[2:])
        meta = load_manifest()[STRIPPED_PIN]
        self.assertEqual(len(stripped), meta["uncompressed_size"])
        self.assertEqual(hashlib.sha256(stripped).hexdigest(),
                         meta["uncompressed_sha256"])
        blob = lzma.decompress(blob_path(STRIPPED_PIN, meta).read_bytes())
        self.assertEqual(blob, stripped)

    def test_stripped_pin_reconstructs_full_candidate_identity(self):
        meta = load_manifest()[STRIPPED_PIN]
        self.assertIn("remove line 1 only", meta["strip_rule"])
        stripped = lzma.decompress(
            blob_path(STRIPPED_PIN, meta).read_bytes())
        lines = stripped.split(b"\n")
        self.assertEqual(lines[0], b"")
        full = b"\n".join(lines[:1] + [CANDIDATE_PATH_LINE] + lines[1:])
        self.assertEqual(len(full), CANDIDATE_FULL_SIZE)
        self.assertEqual(hashlib.sha256(full).hexdigest(),
                         CANDIDATE_FULL_SHA)

    def test_stripped_pin_differs_from_full_candidate(self):
        meta = load_manifest()[STRIPPED_PIN]
        self.assertNotEqual(meta["uncompressed_sha256"], CANDIDATE_FULL_SHA)
        self.assertNotEqual(meta["uncompressed_size"], CANDIDATE_FULL_SIZE)


class Exp40PinsBlobTest(unittest.TestCase):
    def test_xz_blobs_match_manifest_sha_and_size(self):
        for name, meta in load_manifest().items():
            with self.subTest(pin=name):
                data = blob_path(name, meta).read_bytes()
                self.assertEqual(len(data), meta["xz_size"])
                self.assertEqual(
                    hashlib.sha256(data).hexdigest(), meta["xz_sha256"])

    def test_decompressed_streams_match_manifest_sha_and_size(self):
        for name, meta in load_manifest().items():
            with self.subTest(pin=name):
                raw = lzma.decompress(blob_path(name, meta).read_bytes())
                self.assertEqual(len(raw), meta["uncompressed_size"])
                self.assertEqual(
                    hashlib.sha256(raw).hexdigest(),
                    meta["uncompressed_sha256"])


if __name__ == "__main__":
    unittest.main()