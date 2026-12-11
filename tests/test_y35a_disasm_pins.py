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
    # fifth pin (Actions wiring batch): the exp-30b CANDIDATE disasm with
    # the machine-specific path line removed. objdump emits a blank first
    # line and "<macho path>:\tfile format mach-o arm64" as the SECOND
    # line; the runner re-disassembles the downloaded candidate macho and
    # must compare path-stripped bytes against this frozen reference.
    "exp30b-candidate-stripped.disasm.xz",
}
CANDIDATE_STRIPPED_PIN = "exp30b-candidate-stripped.disasm.xz"
# local-only authoring artifact: the 93 MB disasm is gitignored
# (.gitignore: /evidence/**/*.disasm — compressed pins are the committed
# form). When present, the pin must be EXACTLY its path-stripped bytes;
# on a fresh checkout the derivation chain is locked manifest-internally
# instead (strip_rule + source + full-file identity below).
CANDIDATE_DISASM = (ROOT / "evidence/gates/2026-12-10T1455Z-exp30b"
                    / "linked-gate-candidate.disasm")
# measured full-file identity of the authoring disasm (2026-12-11):
# the stripped pin plus the recorded path header line must reconstruct
# these exact bytes, so the pin can never drift from the frozen evidence
CANDIDATE_FULL_SHA = ("647446372bbfba98f12c75625acf494feae106e01b66554f8"
                      "bb3a6e854ddc990")
CANDIDATE_FULL_SIZE = 93555240
CANDIDATE_PATH_LINE = (
    b"/private/tmp/exp30b-prefix-verify/cand/"
    b"mach.development.t7001.unstripped:\tfile format mach-o arm64")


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


class CandidateStrippedPinTest(unittest.TestCase):
    """The fifth pin must be EXACTLY the local candidate disasm with the
    path line removed — derived, never hand-copied. The measured format
    (2026-12-11): line 0 is empty, line 1 is the macho path header; the
    strip removes line 1 only. The Actions runner applies the same rule
    to its freshly disassembled candidate before comparing."""

    def test_stripped_pin_derives_from_local_candidate_disasm(self):
        # authoring-machine leg: when the gitignored 93 MB disasm is
        # present, the pin must be EXACTLY its path-stripped bytes
        if not CANDIDATE_DISASM.exists():
            self.skipTest("authoring disasm not on this checkout "
                          "(gitignored); manifest-internal leg still runs")
        raw = CANDIDATE_DISASM.read_bytes()
        lines = raw.split(b"\n")
        self.assertEqual(lines[0], b"")
        self.assertEqual(lines[1], CANDIDATE_PATH_LINE)
        stripped = b"\n".join(lines[:1] + lines[2:])
        meta = load_manifest()[CANDIDATE_STRIPPED_PIN]
        self.assertEqual(len(stripped), meta["uncompressed_size"])
        self.assertEqual(hashlib.sha256(stripped).hexdigest(),
                         meta["uncompressed_sha256"])
        blob = lzma.decompress(
            (PINS_DIR / CANDIDATE_STRIPPED_PIN).read_bytes())
        self.assertEqual(blob, stripped)

    def test_stripped_pin_reconstructs_full_candidate_identity(self):
        # fresh-checkout leg (runs everywhere, no gitignored input):
        # stripped pin + the recorded path header line must rebuild the
        # measured full-file sha/size — locks the pin to the frozen
        # authoring evidence without committing the 93 MB artifact
        meta = load_manifest()[CANDIDATE_STRIPPED_PIN]
        self.assertEqual(meta["source"],
                         "evidence/gates/2026-12-10T1455Z-exp30b/"
                         "linked-gate-candidate.disasm")
        self.assertIn("remove line 1 only", meta["strip_rule"])
        stripped = lzma.decompress(
            (PINS_DIR / CANDIDATE_STRIPPED_PIN).read_bytes())
        lines = stripped.split(b"\n")
        self.assertEqual(lines[0], b"")
        full = b"\n".join(lines[:1] + [CANDIDATE_PATH_LINE] + lines[1:])
        self.assertEqual(len(full), CANDIDATE_FULL_SIZE)
        self.assertEqual(hashlib.sha256(full).hexdigest(),
                         CANDIDATE_FULL_SHA)

    def test_stripped_pin_differs_from_full_candidate(self):
        # control: the pin is NOT the full file (path line included) —
        # a manifest that pinned the full sha would pass a runner whose
        # macho lives at the original authoring path only
        meta = load_manifest()[CANDIDATE_STRIPPED_PIN]
        self.assertNotEqual(meta["uncompressed_sha256"], CANDIDATE_FULL_SHA)
        self.assertNotEqual(meta["uncompressed_size"], CANDIDATE_FULL_SIZE)
        if CANDIDATE_DISASM.exists():
            full_sha = hashlib.sha256(
                CANDIDATE_DISASM.read_bytes()).hexdigest()
            self.assertNotEqual(meta["uncompressed_sha256"], full_sha)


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