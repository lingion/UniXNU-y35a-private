"""exp41 P4 probe evidence contract (9E-006 + 9E-007, ledger 10.474/10.483).

9E-006: captures/probe.py must fail closed on a FAIL reply to the
``oem y35a panic`` command — the old script only logged the tag and went
on to get_staged, so a stale staged page could masquerade as success.
The fixed script raises SystemExit before any get_staged call and records
both panic-command tags in the verdict (probe1_panic_tag/probe2_panic_tag).

9E-007: the five landed P4 artifacts (probe.py, probe1-page.bin,
probe2-page.bin, probe-transcript.txt, verdict.json) had zero test
references; this contract pins each whole-file sha256, interlocks the
pins with the EV41 SHA256SUMS lines, asserts the two pages are
byte-equal to each other and to the frozen EV40 candidate page, and
locks the historical verdict/transcript oracles. Historical evidence
files (verdict.json four keys, transcript) are immutable — the six-key
verdict shape is locked on the SCRIPT source, not on the landed file.

RED anchor: on the pre-fix tree (probe.py sha 2f426de6…) the sha pin,
the FAIL-gate literal, the panic-tag keys and the SUMS interlock for
probe.py are RED; the page/verdict/transcript oracles stay GREEN
(historical evidence is valid — the defect was script failure semantics).
"""
import ast
import hashlib
import json
import pathlib
import textwrap

import pytest

ROOT = pathlib.Path(__file__).resolve().parents[1]
EV41 = ROOT / "evidence/device-runs/Y35A-EXP-20261213-41"
CAP = EV41 / "captures"
EV40_PAGE = (ROOT / "evidence/device-runs/Y35A-EXP-20261212-40"
             / "captures/candidate-page.bin")

PAGE_SHA = ("76649042c6a32a36540f1ec28e24bef4c8a483ee6ffa89a8e8670550ed56453c")

# Whole-file pins. probe.py pin tracks the FIXED script (9E-006 batch);
# the other four are immutable historical evidence.
PROBE_PY_SHA256_PIN = (
    "78a294af549b2109365f9a0c06b97717da95a4a56e31eaa9532cb740de5e906d")
TRANSCRIPT_SHA256_PIN = (
    "81ebbd3a1ec86f18d52b2bdc88cc179ceede57a7abe6fc967f49579305fbe402")
VERDICT_SHA256_PIN = (
    "728094f89a94c4d10da92ae89c90a4d119f38bae0510c3373d22aab95004bc1c")

FIVE = {
    "captures/probe.py": PROBE_PY_SHA256_PIN,
    "captures/probe1-page.bin": PAGE_SHA,
    "captures/probe2-page.bin": PAGE_SHA,
    "captures/probe-transcript.txt": TRANSCRIPT_SHA256_PIN,
    "captures/verdict.json": VERDICT_SHA256_PIN,
}

# 9E-006 FAIL hard gate: literal two-line hunk right after the panic out().
FAIL_GATE_LITERAL = (
    '    if tag != b"OKAY":\n'
    '        raise SystemExit("probe%d panic cmd FAIL: %r" % (idx, data[:80]))\n')


def _sha(p):
    return hashlib.sha256(p.read_bytes()).hexdigest()


def test_probe_py_whole_file_sha_pinned():
    assert _sha(CAP / "probe.py") == PROBE_PY_SHA256_PIN, (
        "captures/probe.py 偏离修后整文件钉值:9E-006 修复被回退或脚本被改写")


def test_probe_py_panic_fail_gate_present():
    text = (CAP / "probe.py").read_text(encoding="utf-8")
    assert text.count(FAIL_GATE_LITERAL) == 1, (
        "panic 命令 FAIL 硬闸缺失或被改写:FAIL 后必须 SystemExit,禁继续 get_staged")
    # the gate must sit between the panic out() and the get_staged call
    i_gate = text.index(FAIL_GATE_LITERAL)
    i_panic = text.index('fb2.cmd(d, b"oem y35a panic"')
    i_staged = text.index("fb2.get_staged(")
    assert i_panic < i_gate < i_staged, "FAIL 闸位置不在 panic 命令与 get_staged 之间"


def test_probe_py_verdict_records_panic_tags():
    text = (CAP / "probe.py").read_text(encoding="utf-8")
    assert '"probe1_panic_tag": t1,' in text
    assert '"probe2_panic_tag": t2,' in text
    assert "return sha, b, panic_tag" in text


def _fake_probe_globals(page_bytes, panic_tag=b"OKAY", staged_tag=b"OKAY"):
    """Build globals for executing ONLY the probe() function with a fake fb2."""
    calls = []

    class FakeFb2:
        @staticmethod
        def cmd(d, payload, timeout_ms=8000):
            calls.append(("cmd", payload))
            return panic_tag, b"", []

        @staticmethod
        def get_staged(d, path, timeout_ms=180000):
            calls.append(("get_staged", path))
            pathlib.Path(path).write_bytes(page_bytes)
            return staged_tag, b"", [], len(page_bytes)

    return {
        "fb2": FakeFb2,
        "out": lambda m: None,
        "hashlib": hashlib,
    }, calls


def _load_probe_func(tmp_path, page_bytes, panic_tag=b"OKAY"):
    src = (CAP / "probe.py").read_text(encoding="utf-8")
    tree = ast.parse(src)
    fn = next(n for n in tree.body
              if isinstance(n, ast.FunctionDef) and n.name == "probe")
    g, calls = _fake_probe_globals(page_bytes, panic_tag=panic_tag)
    g["OUT"] = tmp_path
    mod = ast.Module(body=[fn], type_ignores=[])
    exec(compile(mod, "probe.py:probe()", "exec"), g)
    return g["probe"], calls


def test_probe_fail_reply_aborts_before_get_staged(tmp_path):
    # 9E-006 behavior: FAIL on the panic command must abort, no staged read.
    probe, calls = _load_probe_func(tmp_path, b"x" * 69632, panic_tag=b"FAIL")
    with pytest.raises(SystemExit, match="panic cmd FAIL"):
        probe(None, 1)
    assert [c[0] for c in calls] == ["cmd"], (
        "FAIL 后仍调用了 get_staged:失败关闭语义被破坏")
    assert not (tmp_path / "probe1-page.bin").exists()


def test_probe_okay_reply_returns_tag_and_page(tmp_path):
    page = b"y" * 69632
    probe, calls = _load_probe_func(tmp_path, page)
    sha, b, tag = probe(None, 1)
    assert sha == hashlib.sha256(page).hexdigest()
    assert b == page and tag == "OKAY"
    assert [c[0] for c in calls] == ["cmd", "get_staged"]


def test_five_artifact_sha_pins():
    for rel, pin in FIVE.items():
        assert _sha(EV41 / rel) == pin, rel + " 偏离整文件钉值"


def test_five_artifact_pins_interlock_with_sums():
    sums = {}
    for line in (EV41 / "SHA256SUMS").read_text(encoding="utf-8").split("\n"):
        if not line.strip():
            continue
        h, name = line.split("  ", 1)
        sums[name] = h
    for rel, pin in FIVE.items():
        assert rel in sums, "EV41 SUMS 缺件: " + rel
        assert sums[rel] == pin, (
            rel + " SUMS 行与契约钉值失配:成对重钉被拆散")


def test_probe_pages_byte_equal_and_equal_ev40():
    b1 = (CAP / "probe1-page.bin").read_bytes()
    b2 = (CAP / "probe2-page.bin").read_bytes()
    assert len(b1) == 69632 and len(b2) == 69632
    assert b1 == b2, "双探针页逐字节不判等"
    assert b1 == EV40_PAGE.read_bytes(), "探针页与 EV40 冻结候选页不判等"


def test_historical_verdict_four_key_oracle():
    v = json.loads((CAP / "verdict.json").read_text(encoding="utf-8"))
    assert v == {
        "probe1_sha256": PAGE_SHA,
        "probe2_sha256": PAGE_SHA,
        "byte_equal": True,
        "equals_exp40_page_76649042": True,
    }, "历史 verdict.json 被改写(历史证据不可变;六键形归修后脚本,不回填历史件)"


RP = ROOT / "evidence/run-plans/Y35A-EXP-20261213-41-run-plan.md"
DESIGN = EV41 / "DESIGN.md"


def test_rp58_full_verbatim_lock():
    # 9D :58 (58622 67.195 ruling, RULING-58622-rp58-fulltext-20261214-0043):
    # strip the "- " bullet and the trailing source annotation, then the body
    # must equal DESIGN lines 19-22 joined with NO other transformation.
    rp_lines = RP.read_text(encoding="utf-8").split("\n")
    dl = DESIGN.read_text(encoding="utf-8").split("\n")
    line = rp_lines[57]
    tail = "(DESIGN :19-22 去换行拼接逐字,含出处括注)。"
    assert line.startswith("- ") and line.endswith(tail), (
        "rp :58 前后缀失配:全量逐字版须含出处括注与尾注(67.195 裁定)")
    assert line[2:-len(tail)] == "".join(dl[18:22]), (
        "rp :58 body 偏离 DESIGN :19-22 去换行拼接:勘误被回退或改写")


def test_rp98_verbatim_lock():
    # 9D :98 (67.182 甲 + 67.195 prefix correction): the prefix keeps the
    # original wording; "去换行拼接" is the LOCK's comparison convention
    # (this comment), not part of the run-plan text. Body = DESIGN :84 with
    # the leading "注:" stripped, plus :85-87 joined.
    rp_lines = RP.read_text(encoding="utf-8").split("\n")
    dl = DESIGN.read_text(encoding="utf-8").split("\n")
    line = rp_lines[97]
    prefix = "注照 DESIGN :84-87 逐字:"
    assert line.startswith(prefix), "rp :98 前缀偏离原文(67.195 第 2 条)"
    body = dl[83].removeprefix("注:") + "".join(dl[84:87])
    assert line[len(prefix):] == body, (
        "rp :98 body 偏离 DESIGN :84-87 去换行拼接:甲版勘误被回退或改写")


def test_rp_instrument_table_norm_subset():
    # 9D :65+:71 (67.185 甲): each of the six table rows :67-72, whitespace
    # normalized, must be a substring of whitespace-normalized DESIGN.
    rp_lines = RP.read_text(encoding="utf-8").split("\n")
    dn = "".join(DESIGN.read_text(encoding="utf-8").split())
    for i in range(66, 72):
        assert "".join(rp_lines[i].split()) in dn, (
            "rp 仪器表行 :%d 归一后非 DESIGN 子串:「逐字」声明失实" % (i + 1))


def test_transcript_key_lines_present():
    t = (CAP / "probe-transcript.txt").read_text(encoding="utf-8")
    for needle in (
        "probe1 oem y35a panic -> OKAY",
        "probe2 oem y35a panic -> OKAY",
        "probe1 get_staged -> OKAY [] size=69632",
        "probe2 get_staged -> OKAY [] size=69632",
        "probe1 page sha256=" + PAGE_SHA,
        "probe2 page sha256=" + PAGE_SHA,
        '"byte_equal": true',
    ):
        assert needle in t, "transcript 关键行缺失: " + needle