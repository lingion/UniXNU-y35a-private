"""Tests for merge_static_trustcache.py (synthetic + real 16G102 inputs, read-only)."""
import importlib.util, os, struct, subprocess, sys
from pathlib import Path

import pytest

HERE = Path(__file__).resolve().parent
SCRIPT = HERE.parent / "scripts" / "y35a" / "merge_static_trustcache.py"
REPO = Path(os.environ.get("Y35A_REPO", str(HERE.parent)))
FW = Path("/Volumes/Mobile/unixnu-research/dl/Firmware")
G3 = Path("/Users/lingion_k/unixnu-offline-scratch/exp43-fixA/g3-672/unpacked")


def _load(name, path):
    spec = importlib.util.spec_from_file_location(name, path)
    mod = importlib.util.module_from_spec(spec); sys.modules[name] = mod; spec.loader.exec_module(mod)
    return mod


m = _load("merge_static_trustcache", SCRIPT)
HARNESS = REPO / "scripts" / "y35a" / "r158_trustcache_harness.py"
harness = _load("r158", HARNESS) if HARNESS.exists() else None


def v1(entries, u=b"\x11" * 16):
    out = struct.pack("<I16sI", 1, u, len(entries))
    for cd, ht, fl in entries:
        out += struct.pack("<20sBB", cd, ht, fl)
    return out


def der(tag, body):
    n = len(body)
    ln = bytes([n]) if n < 0x80 else bytes([0x80 | ((n.bit_length() + 7) // 8)]) + n.to_bytes((n.bit_length() + 7) // 8, "big")
    return bytes([tag]) + ln + body


def im4p(payload):
    return der(0x30, der(0x16, b"IM4P") + der(0x16, b"trst") + der(0x16, b"1") + der(0x04, payload))


A, B, C = b"\x01" * 20, b"\x05" * 20, b"\x09" * 20


def test_merge_sorts_dedups_and_unwraps_im4p():
    out, rep = m.merge([("a", v1([(A, 2, 0), (C, 2, 0)])), ("b", im4p(v1([(B, 2, 0), (C, 2, 0)], b"\x22" * 16)))])
    _, ents, st = m.parse_v1(out, "o")
    assert [e[0] for e in ents] == [A, B, C] and st["strictly_increasing"]
    assert rep["duplicates_removed"] == 1 and rep["inputs"][1]["container"] == "im4p"


def test_conflicting_metadata_rejected():
    with pytest.raises(ValueError, match="conflicting"):
        m.merge([("a", v1([(A, 2, 0)])), ("b", v1([(A, 2, 1)], b"\x22" * 16))])


def test_unsorted_and_bad_size_rejected():
    with pytest.raises(ValueError):
        m.parse_v1(v1([(A, 2, 0)])[:-1], "x")
    _, _, st = m.parse_v1(v1([(C, 2, 0), (A, 2, 0)]), "x")
    assert not st["sorted"]


def test_wrong_im4p_type_rejected():
    bad = der(0x30, der(0x16, b"IM4P") + der(0x16, b"krnl") + der(0x16, b"1") + der(0x04, v1([])))
    with pytest.raises(ValueError, match="not trst"):
        m.unwrap(bad)


def test_serialized_validator_mirrors_c():
    mod, _ = m.merge([("a", v1([(A, 2, 0), (B, 2, 0)]))])
    ser = m.serialize([mod])
    assert m.validate_serialized(ser) == 0
    assert struct.unpack_from("<II", ser) == (1, 8)
    assert m.validate_serialized(b"") == 1
    assert m.validate_serialized(struct.pack("<I", 17)) == 2
    dup = m.serialize([v1([(A, 2, 0), (A, 2, 0)])])
    assert m.validate_serialized(dup) == 0x100


def test_cli_refuses_overwrite(tmp_path):
    src = tmp_path / "in.bin"; src.write_bytes(v1([(A, 2, 0)]))
    out = tmp_path / "o.bin"; out.write_bytes(b"x")
    r = subprocess.run([sys.executable, str(SCRIPT), str(src), "--out-module", str(out)], capture_output=True, text=True)
    assert r.returncode != 0 and out.read_bytes() == b"x"


REAL = FW / "048-78033-095.dmg.trustcache"
RD = G3 / "restore-trustcache.bin"


@pytest.mark.skipif(not (REAL.exists() and RD.exists()), reason="real 16G102 inputs absent")
def test_real_16g102_merge(tmp_path):
    raw = REAL.read_bytes()
    payload, container = m.unwrap(raw)
    _, ents, st = m.parse_v1(payload, "78033")
    # real 16G102 cache: sorted but carries duplicate cdhashes -> C loader would reject it raw
    assert container == "im4p" and st["sorted"] and st["entries"] == 1737 and st["unique"] == 1732
    assert m.validate_serialized(m.serialize([payload])) == 0x100
    module, rep = m.merge([(REAL.name, raw), (RD.name, RD.read_bytes())])
    assert m.validate_serialized(m.serialize([module])) == 0
    if harness:
        _, hents = harness.parse_v1(module)
        assert len(hents) == rep["merged_entries"]
        for cd in (ents[0][0], ents[-1][0]):
            assert harness.lookup_static(hents, cd) is not None
    combined = G3 / "combined-trustcache.bin"
    if combined.exists():
        _, cents, _ = m.parse_v1(combined.read_bytes(), "g3")
        _, ments, _ = m.parse_v1(module, "merged")
        assert [e for e in cents] == [e for e in ments]  # same entry set as shipped g3-672 combined
    cov = G3 / "trustcache-coverage.json"
    if cov.exists():
        import json
        machos = json.loads(cov.read_text())["coverage"]["machos"]
        have = {e[0] for e in m.parse_v1(module, "m")[1]}
        assert all(bytes.fromhex(h) in have for h in machos.values())
