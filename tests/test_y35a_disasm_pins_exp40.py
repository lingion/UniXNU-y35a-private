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
     disasm identity (path line re-inserted), and is NOT the full file;
  7. each of the 11 dialect-rebase added ops exists in the frozen
     authoring-14 exp31 baseline disasm with its measured row count
     (P2 persistent existence lock, 2026-12-13).
"""
from __future__ import annotations

import collections
import hashlib
import importlib.util
import json
import lzma
import os
import re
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


# ---------------------------------------------------------------------------
# P2 dialect-addition existence lock (orchestrator fefb9ee independent
# review, 2026-12-13). The exp40 dialect rebase added 11 ops to OPS14_VOCAB
# (328 -> 339, zero deletions); the acceptance wording registered "each
# added op verified present in the frozen authoring-14 disasm", but that
# existence claim lived only in verification archives, not as a
# re-runnable assertion. This lock makes it persistent: each of the 11
# registered added ops must appear in the frozen authoring LLVM-14 exp31
# baseline disasm (04d2dd5c) with its measured row count. Vocab CONTENT
# is already frozen by the normalize contract's GATE_SHA256 (c0d8d6ac);
# this adds the orthogonal authoring-existence claim. Counts measured
# fresh 2026-12-13 against the committed exp31-baseline.disasm.xz,
# cross-equal to the orchestrator's run-49015550723 failure-sample
# measurement.
DIALECT_ADDED_OPS = (
    "add.4h", "add.8h", "cmlt.4h", "fcsel", "ld1.b", "ld2.4s",
    "ld4.16b", "shl.4h", "umin.4s", "uminv.4s", "umnegl",
)
DIALECT_ADDED_COUNTS = {
    "add.4h": 12, "add.8h": 10, "cmlt.4h": 12, "fcsel": 1,
    "ld1.b": 9, "ld2.4s": 4, "ld4.16b": 1, "shl.4h": 12,
    "umin.4s": 3, "uminv.4s": 1, "umnegl": 1,
}
EXP31_BASELINE_PIN = "exp31-baseline.disasm.xz"
# 14-style instruction row: "addr: bb bb bb bb  \top\targs" (args optional)
_INS14_ROW = re.compile(
    rb"^[0-9a-f]+: (?:[0-9a-f]{2} )+ \t([^\t\n]+)(?:\t|$)", re.M)


def _authoring_exp31_disasm():
    # Sandbox red-green seam (P3 EXP40_PAGES precedent): an env override
    # points at a raw mutant disasm; the GREEN/CI path (no env) reads the
    # real committed xz blob, so CI always exercises the frozen artifact.
    override = os.environ.get("EXP40_AUTHORING_DISASM")
    if override:
        return Path(override).read_bytes()
    meta = load_manifest()[EXP31_BASELINE_PIN]
    return lzma.decompress(blob_path(EXP31_BASELINE_PIN, meta).read_bytes())


class Exp40DialectAdditionExistenceTest(unittest.TestCase):
    def test_added_ops_present_in_authoring_exp31_disasm(self):
        raw = _authoring_exp31_disasm()
        counts = collections.Counter(
            m.group(1).decode() for m in _INS14_ROW.finditer(raw))
        for op in DIALECT_ADDED_OPS:
            with self.subTest(op=op):
                self.assertEqual(
                    counts.get(op, 0), DIALECT_ADDED_COUNTS[op],
                    "%s: authoring-14 exp31 disasm row count drift "
                    "(expected %d, measured %d)"
                    % (op, DIALECT_ADDED_COUNTS[op], counts.get(op, 0)))


# ---------------------------------------------------------------------------
# P2 keyset entry locks (candidate 24, 2026-12-13, orchestrator 0626 + audit
# five-variant reproduction): the existence lock above reads its expected
# table from THIS file, so a coordinated edit of both tables (delete a word
# from both, rename in both, duplicate an OPS entry, add a COUNTS-only key)
# stayed green while the frozen acceptance claim drifted. These entry locks
# pin the table SHAPE and derive the expected word set from the gate source
# whose content is frozen by the normalize contract's GATE_SHA256
# (c0d8d6ac), closing the coordinated-drift channel.
GATE_ADDITIONS_MARKER = "# exp40 dialect-rebase additions (2026-12-13)"
_GATE_QUOTED_WORD = re.compile(r"'([^']+)'")


def _gate_added_ops_from_source():
    text = GATE_PATH.read_text(encoding="utf-8")
    idx = text.find(GATE_ADDITIONS_MARKER)
    if idx < 0:
        raise AssertionError("gate 增词段标记缺失: " + GATE_ADDITIONS_MARKER)
    tail = text[idx:]
    end = tail.find("))")
    if end < 0:
        raise AssertionError("gate 增词段闭合 )) 缺失")
    segment = tail[:end]
    # skip the comment block: words start at the first line whose stripped
    # form begins with a quoted token
    words = []
    for line in segment.splitlines():
        s = line.strip()
        if s.startswith("'"):
            words.extend(_GATE_QUOTED_WORD.findall(s))
    return words


class Exp40DialectAdditionKeysetTest(unittest.TestCase):
    def test_ops_tuple_is_exactly_11_unique_entries(self):
        self.assertEqual(len(DIALECT_ADDED_OPS), 11,
                         "DIALECT_ADDED_OPS 必须恰 11 项(协调删词在此 RED)")
        self.assertEqual(len(set(DIALECT_ADDED_OPS)), 11,
                         "DIALECT_ADDED_OPS 出现重复项(重复尾项在此 RED)")

    def test_counts_keys_equal_ops_set_exactly(self):
        self.assertEqual(set(DIALECT_ADDED_COUNTS), set(DIALECT_ADDED_OPS),
                         "COUNTS 键集必须与 OPS 集合恰相等"
                         "(协调改名/COUNTS 额外键在此 RED)")
        self.assertEqual(len(DIALECT_ADDED_COUNTS), 11,
                         "DIALECT_ADDED_COUNTS 必须恰 11 键")

    def test_expected_set_derives_from_frozen_gate_additions(self):
        gate_words = _gate_added_ops_from_source()
        self.assertEqual(len(gate_words), 11,
                         "gate 增词段解析必须恰 11 词,实得 %d" % len(gate_words))
        self.assertEqual(set(gate_words), set(DIALECT_ADDED_OPS),
                         "预期词集必须与 GATE_SHA256 已冻结 gate 增词段派生集合"
                         "判等(双表协调删词/改名在此 RED)")


if __name__ == "__main__":
    unittest.main()