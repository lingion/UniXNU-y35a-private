"""The dry-run profile changes the actual writer without rewriting history."""
import hashlib
import importlib.util
import json
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[1]
MANIFEST = ROOT / "ci/native-build-manifest.r208-ios12-bringup-v143-dry-run.json"


def load_script(name):
    spec = importlib.util.spec_from_file_location(name, ROOT / ("scripts/ci/" + name + ".py"))
    script = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(script)
    return script


def test_dry_run_changes_exactly_the_writer_patch_and_preserves_all_producers():
    current = json.loads(MANIFEST.read_text())
    old = json.loads((ROOT / "ci/native-build-manifest.r208-ios12-bringup-v143-unified.json").read_text())
    provenance = json.loads((ROOT / current["source_provenance"]).read_text())
    assert current["patches"] == provenance["patches"]
    assert len(current["patches"]) == len(old["patches"]) == 167
    assert [i for i, pair in enumerate(zip(current["patches"], old["patches"])) if pair[0] != pair[1]] == [143]
    for key, value in old.items():
        if "artifact" in key or key == "goal5_stage3":
            assert current[key] == value, key
    for entry in current["patches"]:
        assert hashlib.sha256((ROOT / entry["path"]).read_bytes()).hexdigest() == entry["sha256"]
    assert hashlib.sha256((ROOT / current["source_provenance"]).read_bytes()).hexdigest() == current["source_provenance_sha256"]
    assert current["pshold_gate"] == provenance["pshold_gate"]
    original = load_script("check_goal57_obj_and_mutex")
    result = original.check_pshold_patch(str(ROOT / current["pshold_gate"]["patch"]))
    assert result["status"] == "PASS", result
    text = (ROOT / current["pshold_gate"]["patch"]).read_text()
    assert "+debug.o_CFLAGS_ADD += -o $@" in text
    for flag in current["pshold_gate"]["required_compile_flags"]:
        assert flag in text


def test_dry_run_dispatch_requires_the_same_closed_aux_binding():
    validator = load_script("validate_v143_native_inputs")
    result = validator.validate(ROOT, MANIFEST, validator.ARCHIVE, validator.DIGEST)
    assert result["applicable"] is True
    assert result["profile"] == "closed-v28-pshold-dry-run"
    with pytest.raises(ValueError, match="explicitly select"):
        validator.validate(ROOT, MANIFEST, "", "")


@pytest.mark.parametrize("definitions,expected", [
    (["0x1000U"], "PASS"), (["0U"], "UNVERIFIED"),
    ([], "UNVERIFIED"), (["0x1000U", "0U"], "UNVERIFIED"),
])
def test_debug_reserve_requires_same_compile_preprocessor_proof(tmp_path, definitions, expected):
    collector = load_script("collect_v143_native_evidence")
    obj = tmp_path / "debug.o"
    obj.write_bytes(b"record-binding fixture; not a real Mach-O")
    pp = tmp_path / "debug.i"
    pp.write_text("".join("#define Y35A_DIAG_RESERVE " + value + chr(10) for value in definitions))
    records = tmp_path / "records"
    records.mkdir()
    receipt = dict(output=str(obj.resolve()), arguments=["clang"], compiler_returncode=0,
        object_sha256=hashlib.sha256(obj.read_bytes()).hexdigest(),
        preprocessor=dict(source=str(pp), returncode=0, source_sha256=hashlib.sha256(pp.read_bytes()).hexdigest()))
    (records / "debug.json").write_text(json.dumps(receipt))
    output = tmp_path / "evidence"
    output.mkdir()
    result, = collector.compiler_evidence(tmp_path, output, [obj], records)
    assert result["status"] == expected
