"""Host fixtures test refusal paths; only actual CI objects may issue a receipt."""
import hashlib
import importlib.util
import json
from pathlib import Path
import subprocess

import pytest

ROOT = Path(__file__).resolve().parents[1]


def module():
    spec = importlib.util.spec_from_file_location(
        "v144_receipt_test", ROOT / "scripts/ci/write_v144_live51_receipt.py")
    script = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(script)
    return script


@pytest.fixture
def proof(tmp_path, monkeypatch):
    script = module()
    run = tmp_path / "run"
    records = tmp_path / "records"
    evidence = tmp_path / "evidence"
    for path in (run, records, evidence):
        path.mkdir()
    kernel = run / "obj/DEVELOPMENT_ARM64_T7001/mach.development.t7001.unstripped"
    kernel.parent.mkdir(parents=True)
    kernel.write_bytes(b"host fixture, not a real kernel")
    (run / "build-provenance.json").write_text(json.dumps(dict(status="complete",
        kernel_static_verification=dict(status="passed"), kernel_artifact=dict(sha256=script.sha(kernel)))))
    (evidence / "collection.json").write_text(json.dumps(dict(publication_allowed=True)))
    (evidence / "pshold-object.json").write_text(json.dumps(dict(status="PASS")))
    (evidence / "pshold-linked.json").write_text(json.dumps(dict(status="PASS", kernel=dict(sha256=script.sha(kernel)))))
    base = "#define Y35A_EARLYLOG_DEFAULT_ON_V144 1" + chr(10)
    contents = dict(debug=base + "#define Y35A_DIAG_RESERVE 0x1000U" + chr(10)
                    + "y35a_earlylog_refresh_due (" * 2 + "y35a_route_line_refresh_crcs (" * 3,
                    bsd_init=base + "#define Y35A_LIVE51_RO_PROBES_V144_ENABLE 1" + chr(10)
                    + "y35a_live51_boot_v144 (" * 2 + "y35a_live51_ro_v144_run (")
    for stem, text in contents.items():
        obj = run / (stem + ".o")
        obj.write_bytes(b"host object fixture: " + stem.encode())
        pp = records / (stem + ".i")
        pp.write_text(text)
        record = dict(output=str(obj), arguments=["clang", "-DY35A_EARLYLOG_DEFAULT_ON_V144=1"],
            compiler_returncode=0, object_sha256=script.sha(obj),
            preprocessor=dict(source=str(pp), returncode=0, source_sha256=script.sha(pp)))
        (records / (stem + ".json")).write_text(json.dumps(record))
    staged = run / "src"
    staged.mkdir()
    subprocess.run(["git", "apply", "--include=bsd/kern/y35a_live51_ro_probes_v144.h",
                    str(ROOT / "patches/xnu/native-y35a-live51-boot-consumer-v144.patch")],
                   cwd=staged, check=True, capture_output=True)
    monkeypatch.setattr(script.subprocess, "run", lambda *a, **kw:
                        subprocess.CompletedProcess(a[0], 0, "", ""))
    return script, run, records, evidence, kernel


def issue(proof):
    script, run, records, evidence, _ = proof
    return script.build_receipt(run, records, evidence, ROOT / script.MANIFEST, 1, "123", "a" * 40)


def manifest_doc(script, with_fp171=True):
    doc = json.loads((ROOT / script.MANIFEST).read_text())
    if not with_fp171:
        doc["patches"] = [patch for patch in doc["patches"] if patch.get("order") != 171]
    return doc


def debug_text(refresh, route):
    return "y35a_earlylog_refresh_due (" * refresh + "y35a_route_line_refresh_crcs (" * route


def test_fp171_accepts_two_refresh_and_three_per_line_call_sites():
    script = module()
    assert script.require_crc_call_sites(manifest_doc(script), debug_text(2, 3)) is True


def test_fp171_rejects_missing_per_line_crc_call_sites():
    script = module()
    with pytest.raises(ValueError, match="per-line CRC refresh"):
        script.require_crc_call_sites(manifest_doc(script), debug_text(2, 2))


def test_legacy_path_without_fp171_still_requires_four_refresh_sites():
    script = module()
    doc = manifest_doc(script, with_fp171=False)
    assert script.require_crc_call_sites(doc, debug_text(4, 0)) is False
    with pytest.raises(ValueError, match="CRC crossing helper/call sites"):
        script.require_crc_call_sites(doc, debug_text(2, 3))


def test_receipt_schema_binds_kernel_macro_and_limitation(proof):
    script, _, _, _, kernel = proof
    receipt = issue(proof)
    assert type(receipt["Y35A_EARLYLOG_DEFAULT_ON_V144"]) is int
    assert receipt["Y35A_EARLYLOG_DEFAULT_ON_V144"] == 1
    assert receipt["kernel_sha256"] == script.sha(kernel)
    assert receipt["Y35A_DIAG_RESERVE"] == "0x1000U"
    assert receipt["undefined_symbol_count"] == 0
    assert receipt["device_run_allowed"] is False
    assert "NO_CALLBACK" in receipt["live51_read_transports"]


@pytest.mark.parametrize("change", ["object", "preprocessor", "kernel", "pshold", "macro", "reserve", "consumer", "undefined"])
def test_receipt_rejects_incomplete_or_mismatched_actual_evidence(proof, change, monkeypatch):
    script, run, records, evidence, kernel = proof
    if change == "object":
        (run / "debug.o").write_bytes(b"tampered")
    elif change == "preprocessor":
        (records / "debug.i").write_text("tampered")
    elif change == "kernel":
        kernel.write_bytes(b"tampered")
    elif change == "pshold":
        (evidence / "pshold-object.json").write_text(json.dumps(dict(status="UNVERIFIED")))
    elif change in ("macro", "reserve", "consumer"):
        stem = "bsd_init" if change == "consumer" else "debug"
        pp = records / (stem + ".i")
        old, new = dict(macro=("DEFAULT_ON_V144 1", "DEFAULT_ON_V144 0"),
                        reserve=("0x1000U", "0U"),
                        consumer=("y35a_live51_boot_v144", "other_function"))[change]
        pp.write_text(pp.read_text().replace(old, new))
        path = records / (stem + ".json")
        record = json.loads(path.read_text())
        record["preprocessor"]["source_sha256"] = script.sha(pp)
        path.write_text(json.dumps(record))
    else:
        monkeypatch.setattr(script.subprocess, "run", lambda *a, **kw:
                            subprocess.CompletedProcess(a[0], 0, "_unresolved_symbol", ""))
    with pytest.raises(ValueError):
        issue(proof)


def test_v144_workflow_keeps_original_gates_and_receipt_before_publication():
    text = (ROOT / ".github/workflows/unixnu-v144-kernel.yml").read_text()
    assert text.count('--earlylog-default-on "$EARLYLOG_DEFAULT_ON"') == 4
    order = [text.index("- name: " + name) for name in (
        "Run native build", "Preserve actual v144 machine routines and console evidence",
        "Check the linked v144 PSHOLD dry-run kernel", "Prepare kernel artifact contract",
        "Require same-run live51 kernel receipt", "Upload kernel artifact contract")]
    assert order == sorted(order)
    assert "--require-dry-run --backend otool" in text
    assert "collect_v143_native_evidence.py" in text
    assert "record_v144_native_compile.py" in text
