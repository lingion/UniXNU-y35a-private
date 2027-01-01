"""Exercise the actual compiler shim with XNU source path spellings."""
import hashlib
import importlib.util
import json
from pathlib import Path
import subprocess
import sys

import pytest

ROOT = Path(__file__).resolve().parents[1]


def module():
    spec = importlib.util.spec_from_file_location(
        "v144_recording_regression", ROOT / "scripts/ci/record_v144_native_compile.py")
    result = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(result)
    return result


@pytest.mark.parametrize("relative", [
    "osfmk/arm64/./machine_routines.c", "osfmk/kern/./debug.c",
    "osfmk/arm64/../arm64/machine_routines.c",
    "bsd/kern/./bsd_init.c",
])
@pytest.mark.parametrize("explicit_output", [False, True])
def test_records_compiler_and_preprocessor_for_normalized_source(tmp_path, relative, explicit_output):
    compiler = tmp_path / "clang"
    compiler.write_text("#!" + sys.executable + "\n" +
        "import pathlib, sys\n" +
        "if '-E' in sys.argv:\n" +
        "    print('#define Y35A_DIAG_RESERVE 0x1000U')\n" +
        "else:\n" +
        "    source = next(x for x in sys.argv if x.endswith('.c'))\n" +
        "    output = sys.argv[sys.argv.index('-o')+1] if '-o' in sys.argv else pathlib.Path(source).stem+'.o'\n" +
        "    pathlib.Path(output).write_bytes(b'recording fixture')\n")
    compiler.chmod(0o755)
    source = tmp_path / relative
    source.parent.mkdir(parents=True, exist_ok=True)
    source.write_text("/* recording fixture; not a kernel object */\n")
    output = tmp_path / (source.stem + ".o")
    records = tmp_path / "records"
    records.mkdir()
    config = records / "compiler-config.json"
    config.write_text(json.dumps(dict(compiler=str(compiler), records=str(records))))
    command = [sys.executable, "-B", str(ROOT / "scripts/ci/record_v144_native_compile.py"),
        "--record-compiler", str(config), "-c", str(tmp_path) + "/" + relative]
    if explicit_output:
        command += ["-o", str(output)]
    result = subprocess.run(command, cwd=tmp_path, capture_output=True, text=True)
    assert result.returncode == 0, result.stderr
    receipts = [p for p in records.glob("*.json") if p != config]
    assert len(receipts) == 1, "the successful compile must produce one actual invocation receipt"
    receipt = json.loads(receipts[0].read_text())
    assert receipt["file"] == str(source.resolve())
    assert receipt["output"] == str(output.resolve())
    assert receipt["object_sha256"] == hashlib.sha256(output.read_bytes()).hexdigest()
    assert receipt["arguments"] == [str(compiler), *command[5:]]
    pp = receipt["preprocessor"]
    assert pp["returncode"] == 0
    assert hashlib.sha256(Path(pp["source"]).read_bytes()).hexdigest() == pp["source_sha256"]
    assert "-c" not in pp["argv"] and "-o" not in pp["argv"]


def test_normalized_non_arm64_machine_routines_is_not_selected(tmp_path):
    script = module()
    assert script.target_sources([str(tmp_path / "osfmk/arm64/./machine_routines.c")])
    assert not script.target_sources([str(tmp_path / "osfmk/arm/./machine_routines.c")])
    assert not script.target_sources([str(tmp_path / "other/debug.c")])
