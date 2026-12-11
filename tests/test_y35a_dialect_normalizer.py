"""Dialect normalizer contract (exp-30b LINKED-GATE, plan B adjudicated).

The runner (Xcode 16.4, Apple LLVM 17.0.0) re-disassembles the candidate
macho in a third objdump dialect; the frozen evidence was authored with
Apple LLVM 14.0.3. dispatch 48789260949 produced the measured 17 sample
(committed xz under tests/fixtures/exp30b-dialect/). 58622 adjudicated
plan B: an explicit 17->14 normalizer inside the gate, AFTER disassemble()
and BEFORE parse, with six locks (five adjudicated + lock six added on
the adrp-rule review):

  1. full-file equality: normalize(17 sample) equals the frozen 14 bytes
     (64744637..., 93555240 B) byte-for-byte, not sampled. The only
     machine-specific line is line 1 (macho path header), handled by the
     workflow's measured strip rule; this lock substitutes the recorded
     authoring path line before comparing, every other byte must match;
  2. passthrough control: normalize(frozen 14 text) is byte-identical
     passthrough (the normalizer must never rewrite its own dialect);
  3. 19-word whitelist double anchor: addr+word keyed entries map the
     LLVM-17-only decodes (6 smc + 13 ASCII-pool SVE misdecodes) back to
     <unknown>; any new decode OUTSIDE the whitelist fails closed.
     Dialect detection is anchored on the frozen authoring identity
     (CANDIDATE_DISASM_SHA256, the same constant the gate pins): an
     instruction line whose byte column is a fused big-endian word is
     the 17 dialect; a file mixing fused-word lines with 14-style
     byte-column lines is corruption, never a third dialect, and fails
     closed;
  4. shift-amount preservation: lsl/lsr shift amounts are decimal in
     BOTH generations and must survive conversion unchanged;
  5. comment classification: the 1232 composite-value comments convert
     hex->decimal to the frozen 14 form; the 123573 mov materialization
     comments (already decimal in 17) are dropped, because the frozen
     14 mov lines carry no comment at all;
  6. adrp annotation rule unit locks (six items): imm21 bit expression,
     the LLVM-14 <<2 symbolization bug behavior, nearest-preceding-symbol
     with same-address ties resolved to the LAST in file order, no-debug
     filtering, the zero-offset <sym> form (2461 measured lines, no
     +0x0 suffix), and bare-line None prediction (15 measured lines).

The adrp rule was measured closed on all 84338 adrp lines of the frozen
14 (independently re-verified by 58622 with its own implementation):
reference = pc + (sign_extend21(imm21) << 2)  [14 symbolizes the adrp
immediate shifted by 2, not 12]; annotation = nearest preceding symbol
at that reference in the objdump -t table with d (debug) entries
filtered, same-address ties take the last in file order, plus offset.
The symbol table is therefore a normalizer INPUT (objdump -t on the
same macho); an empty parsed table fails closed, never a vacuous pass.

RED-first: before the normalizer exists these locks fail (lock 1 on the
missing API). The frozen objects are never edited to make them pass.
"""
import functools
import hashlib
import importlib.util
import json
import lzma
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[1]
GATE = ROOT / "evidence/gates/2026-12-10T1455Z-exp30b/gen_linked_gate_30b.py"
PINS = ROOT / "evidence/gates/disasm-pins/PINS.json"
# full-path literals: GATE_INPUTS declaration-driven coverage asserts each
# declared input string really appears in this source
MANIFEST_REL = "tests/fixtures/exp30b-dialect/DIALECT.json"
SAMPLE_REL = "tests/fixtures/exp30b-dialect/runner17-candidate.disasm.xz"
SYMTAB_REL = "tests/fixtures/exp30b-dialect/candidate-symtab-objdump-t.txt.xz"

_spec = importlib.util.spec_from_file_location("gate30b_dialect", GATE)
mod = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(mod)

# measured identities (2026-12-11, both generations read byte-exact)
FROZEN14_FULL_SHA = ("647446372bbfba98f12c75625acf494feae106e01b66554f8"
                     "bb3a6e854ddc990")
FROZEN14_FULL_SIZE = 93555240
SAMPLE17_SHA = ("8d01612f5930b88e8f865af640cb00722207376e82a6c47704"
                "c4ca7894fbd5a2")
SAMPLE17_SIZE = 96012633
PATH_LINE = (b"/private/tmp/exp30b-prefix-verify/cand/"
             b"mach.development.t7001.unstripped:\tfile format mach-o arm64")


def _manifest():
    return json.loads((ROOT / MANIFEST_REL).read_text(encoding="utf-8"))


@functools.lru_cache(maxsize=None)
def _blob(rel):
    name = rel.rsplit("/", 1)[-1]
    meta = _manifest()[name]
    raw_blob = (ROOT / rel).read_bytes()
    assert len(raw_blob) == meta["xz_size"], name
    assert hashlib.sha256(raw_blob).hexdigest() == meta["xz_sha256"], name
    raw = lzma.decompress(raw_blob)
    assert len(raw) == meta["uncompressed_size"], name
    assert hashlib.sha256(raw).hexdigest() == meta["uncompressed_sha256"], name
    return raw


@functools.lru_cache(maxsize=None)
def _frozen14_full():
    pins = json.loads(PINS.read_text(encoding="utf-8"))
    meta = pins["exp30b-candidate-stripped.disasm.xz"]
    blob = (PINS.parent / "exp30b-candidate-stripped.disasm.xz").read_bytes()
    assert hashlib.sha256(blob).hexdigest() == meta["xz_sha256"]
    stripped = lzma.decompress(blob)
    assert hashlib.sha256(stripped).hexdigest() == meta["uncompressed_sha256"]
    # the strip rule removes line 1 ONLY (lines[:1] + lines[2:]), so the
    # stripped pin already carries the blank line that followed the path
    # header; reinsert just the path line after the leading empty line
    full = b"\n" + PATH_LINE + b"\n" + stripped[len(b"\n"):]
    assert len(full) == FROZEN14_FULL_SIZE
    assert hashlib.sha256(full).hexdigest() == FROZEN14_FULL_SHA
    return full


def _sample17():
    raw = _blob(SAMPLE_REL)
    assert hashlib.sha256(raw).hexdigest() == SAMPLE17_SHA
    assert len(raw) == SAMPLE17_SIZE
    return raw.decode("utf-8", errors="replace")


def _symtab():
    return _blob(SYMTAB_REL).decode("utf-8", errors="replace")


# ---------------------------------------------------------------------------
# fixture identity locks
# ---------------------------------------------------------------------------

def test_fixture_manifest_identities_roundtrip():
    for rel in (SAMPLE_REL, SYMTAB_REL):
        _blob(rel)  # asserts xz + uncompressed sha/size inside


def test_whitelist_has_exactly_nineteen_double_keyed_entries():
    entries = _manifest()["new-decode-words.json"]["entries"]
    assert len(entries) == 19
    ops = [e["op17"] for e in entries.values()]
    assert ops.count("smc") == 6
    assert len(ops) - ops.count("smc") == 13
    for addr, e in entries.items():
        assert len(addr) == 16 and len(e["word"]) == 8
        assert e["op14"] == "<unknown>"


# ---------------------------------------------------------------------------
# lock 1: full-file equality (RED before the normalizer exists)
# ---------------------------------------------------------------------------

def test_lock1_normalizer_sample_equals_frozen_full_file():
    out = mod.normalize_disasm(_sample17(), _symtab())
    lines = out.encode("utf-8").split(b"\n")
    # line 1 is the machine-specific macho path header (workflow strip
    # rule territory); substitute the recorded authoring path so every
    # remaining byte must equal the frozen full file exactly.
    lines[1] = PATH_LINE
    rebuilt = b"\n".join(lines)
    assert hashlib.sha256(rebuilt).hexdigest() == FROZEN14_FULL_SHA, \
        "normalized 17 sample diverges from the frozen 14 full file"


# ---------------------------------------------------------------------------
# lock 2: passthrough control on the 14 dialect
# ---------------------------------------------------------------------------

def test_lock2_frozen14_passthrough_byte_identical():
    text = _frozen14_full().decode("utf-8", errors="replace")
    assert mod.normalize_disasm(text, _symtab()) == text


# ---------------------------------------------------------------------------
# lock 3: 19-word whitelist double anchor + fail-closed control
# ---------------------------------------------------------------------------

def test_lock3_whitelisted_words_map_back_to_unknown():
    entries = _manifest()["new-decode-words.json"]["entries"]
    symtab = _symtab()
    for addr, e in entries.items():
        line17 = "%s: %s     \t%s\tfake-args\n" % (addr, e["word"], e["op17"])
        out = mod.normalize_disasm(line17, symtab)
        w = bytes.fromhex(e["word"])
        col = " ".join("%02x" % b for b in reversed(w))
        expect = "%s: %s  \t<unknown>\n" % (addr, col)
        assert out == expect, (addr, out, expect)


def test_lock3_unwhitelisted_new_decode_fails_closed():
    # 17 dialect established by a real whitelisted line (byte-verified
    # against the committed 17 sample), then the same smc word at an
    # address OUTSIDE the whitelist: a new decode the frozen 14 never
    # had must fail closed, never pass through as a parsed instruction
    anchor = ("fffffff00725b750: d4000223     \tsmc\t#0x11\n")
    assert anchor in _sample17(), "whitelist anchor drifted from sample"
    line17 = "fffffff007999000: d4000223     \tsmc\t#0x11\n"
    with pytest.raises(SystemExit):
        mod.normalize_disasm(anchor + line17, _symtab())


def test_lock3_mixed_dialect_lines_fail_closed():
    # fused-word 17 line + 14-style byte-column line in one file is
    # corruption, never a third dialect
    mixed = ("fffffff00725b750: d4000223     \tsmc\t#0x11\n"
             "fffffff0070f4000: ff c3 01 d1  \tsub\tsp, sp, #112\n")
    with pytest.raises(SystemExit):
        mod.normalize_disasm(mixed, _symtab())


# ---------------------------------------------------------------------------
# lock 4: shift amounts stay decimal (measured pair, movk w8)
# ---------------------------------------------------------------------------

def test_lock4_shift_amount_decimal_preserved():
    line17 = ("fffffff0070f4118: 72b00008     \t"
              "movk\tw8, #0x8000, lsl #16\n")
    expect = ("fffffff0070f4118: 08 00 b0 72  \t"
              "movk\tw8, #32768, lsl #16\n")
    assert mod.normalize_disasm(line17, _symtab()) == expect
    # shifted-register logical form: the shift amount is decimal in BOTH
    # generations and the register operand must survive untouched
    line17b = ("fffffff0070f4064: 2a084128     \t"
               "orr\tw8, w9, w8, lsl #16\n")
    expectb = ("fffffff0070f4064: 28 41 08 2a  \t"
               "orr\tw8, w9, w8, lsl #16\n")
    assert mod.normalize_disasm(line17b, _symtab()) == expectb


# ---------------------------------------------------------------------------
# lock 5: comment classification (measured pairs)
# ---------------------------------------------------------------------------

def test_lock5_composite_hex_comment_converts_to_decimal():
    line17 = ("fffffff0070f53b4: 7144411f     \tcmp\t"
              "w8, #0x110, lsl #12 ; =0x110000\n")
    expect = ("fffffff0070f53b4: 1f 41 44 71  \tcmp\t"
              "w8, #272, lsl #12 ; =1114112\n")
    assert mod.normalize_disasm(line17, _symtab()) == expect


def test_lock5_mov_materialization_comment_dropped():
    # 17 prints "; =2160" (already decimal); the frozen 14 mov line has
    # NO comment, so byte-equality requires dropping it, not converting
    line17 = ("fffffff0070f4044: 52810e00     \tmov\t"
              "w0, #0x870      ; =2160\n")
    expect = "fffffff0070f4044: 00 0e 81 52  \tmov\tw0, #2160\n"
    assert mod.normalize_disasm(line17, _symtab()) == expect


# ---------------------------------------------------------------------------
# lock 6: adrp annotation rule, six unit items (measured anchors)
# ---------------------------------------------------------------------------

# measured adrp pair: pc fffffff0070f6568, word d00032e1, semantic target
# page 0xfffffff007754000; frozen 14 annotation <_kdp_writemsr64+0x60>
PC_OFF = 0xFFFFFFF0070F6568
WORD_OFF = 0xD00032E1
# measured zero-offset pair: annotation <_kdp_version>, no +0x0
PC_ZERO = 0xFFFFFFF0070F5624
WORD_ZERO = 0xF00035C9
# measured bare pair: word 90909090, frozen 14 line has no annotation
PC_BARE = 0xFFFFFFF00723C6F4
WORD_BARE = 0x90909090


def test_lock6_imm21_bit_expression():
    # semantic sanity: (pc & ~0xfff) + (imm21 << 12) == 0xfffffff007754000
    imm21 = mod.adrp_imm21(WORD_OFF)
    assert imm21 == 0x65E
    assert (PC_OFF & ~0xFFF) + (imm21 << 12) == 0xFFFFFFF007754000


def test_lock6_reference_uses_shift2_bug_not_shift12():
    ref = mod.adrp_reference(PC_OFF, WORD_OFF)
    assert ref == PC_OFF + (0x65E << 2)
    assert ref != (PC_OFF & ~0xFFF) + (0x65E << 12)


def test_lock6_nearest_preceding_symbol_tie_takes_last_in_file_order():
    symbols = [(0x2000, "_hi"), (0x1000, "_a"), (0x1000, "_b")]
    assert mod.adrp_annotation(0x1000, symbols) == "<_b>"
    assert mod.adrp_annotation(0x1500, symbols) == "<_a+0x500>" or \
        mod.adrp_annotation(0x1500, symbols) == "<_b+0x500>"
    # tie rule is about SAME address; at 0x1500 the nearest preceding
    # address is 0x1000 whose LAST file-order entry is _b
    assert mod.adrp_annotation(0x1500, symbols) == "<_b+0x500>"


def test_lock6_no_debug_filter_excludes_d_entries():
    mini = ("fffffff0070f7110 l     F __TEXT_EXEC,__text _kdp_version\n"
            "fffffff0070f7110      d  *UND* _kdp_version\n")
    assert mod.parse_symtab(mini) == [(0xFFFFFFF0070F7110, "_kdp_version")]


def test_lock6_zero_offset_form_has_no_plus_zero_suffix():
    symbols = mod.parse_symtab(_symtab())
    ref = mod.adrp_reference(PC_ZERO, WORD_ZERO)
    assert ref == 0xFFFFFFF0070F7110  # exactly _kdp_version's address
    assert mod.adrp_annotation(ref, symbols) == "<_kdp_version>"


def test_lock6_bare_line_predicts_none():
    symbols = mod.parse_symtab(_symtab())
    ref = mod.adrp_reference(PC_BARE, WORD_BARE)
    assert mod.adrp_annotation(ref, symbols) is None


def test_empty_symtab_fails_closed():
    with pytest.raises(SystemExit):
        mod.parse_symtab("")


# ---------------------------------------------------------------------------
# lock 7: LLVM-17 objdump -t visibility prefix (dispatch 48813926632)
# ---------------------------------------------------------------------------
# Measured on the runner: the normalized candidate diverged from the frozen
# stripped pin on exactly 1926 lines, ALL of one class: the recomputed adrp
# annotation carried a ".hidden " prefix inside the symbol name
# (<.hidden _stackshot_init+0x6c> vs frozen <_stackshot_init+0x6c>).
# The 17 objdump -t prints ELF visibility as a name prefix; the 14 -t
# (committed symtab fixture: zero ".hidden" occurrences) does not, and the
# frozen 14 -d annotations never carry it. parse_symtab must strip the
# leading visibility token so the annotation name equals the 14 name.
# The prefixed -t row below is reconstructed from the measured annotation
# (the runner -t file itself was not yet in the failure sample; the
# workflow now captures it for future adjudication).

def test_lock7_parse_symtab_strips_hidden_visibility_prefix():
    mini = ("fffffff0070f7f98 l     F __TEXT_EXEC,__text "
            ".hidden _stackshot_init\n"
            "fffffff0070f7110 l     F __TEXT_EXEC,__text _kdp_version\n")
    assert mod.parse_symtab(mini) == [
        (0xFFFFFFF0070F7F98, "_stackshot_init"),
        (0xFFFFFFF0070F7110, "_kdp_version"),
    ]


def test_lock7_hidden_prefixed_annotation_matches_frozen_line():
    # measured pair: 17 sample line at fffffff0070f6690 (word b00032e8,
    # ref = pc + (imm21 << 2) = fffffff0070f8004, nearest preceding symbol
    # _stackshot_init at fffffff0070f7f98, offset 0x6c). With the runner's
    # visibility-prefixed -t name the annotation must still equal the
    # frozen 14 line byte-for-byte.
    line17 = ("fffffff0070f6690: b00032e8     \tadrp\t"
              "x8, 0xfffffff007753000 <_reattach_wait>\n")
    assert line17 in _sample17(), "lock7 anchor drifted from 17 sample"
    symtab = ("fffffff0070f7f98 l     F __TEXT_EXEC,__text "
              ".hidden _stackshot_init\n")
    expect = ("fffffff0070f6690: e8 32 00 b0  \tadrp\t"
              "x8, 0xfffffff007753000 <_stackshot_init+0x6c>\n")
    assert mod.normalize_disasm(line17, symtab) == expect


def test_lock7_frozen14_symtab_parse_idempotent_under_fix():
    # control (58622 review): the committed 14 -t carries zero ".hidden"
    # occurrences, so the visibility strip must never fire on it; the
    # parsed table stays exactly the 40167 no-debug rows, names untouched.
    rows = mod.parse_symtab(_symtab())
    assert len(rows) == 40167
    assert not any(".hidden" in name for _, name in rows)


def test_lock7_hidden_prefix_only_stripped_not_substring():
    # a symbol whose name merely CONTAINS ".hidden" (not a leading
    # visibility token) must survive untouched
    mini = ("fffffff0070f7f98 l     F __TEXT_EXEC,__text "
            "x.hidden_y\n")
    assert mod.parse_symtab(mini) == [(0xFFFFFFF0070F7F98, "x.hidden_y")]