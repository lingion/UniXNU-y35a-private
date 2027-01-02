"""Lock order 178: read-only TSENS temperatures behind y35a_t56=1.

The headers are cut out of the patch and run against a register model under
ASan and UBSan. Nothing here is silicon evidence.
"""
import hashlib
from pathlib import Path
import re
import shutil
import subprocess

import pytest

ROOT = Path(__file__).resolve().parents[1]
PATCH = ROOT / "patches/xnu/native-y35a-order178-live56-tsens-ro-v1.patch"
FIXTURES = ROOT / "tests/fixtures/v144-live56"
BRIDGE_SOURCE = ROOT / "drivers/Y35aTsensThermalRo/y35a_tsens_thermal_bridge.h"
GLUE = "y35a_live56_tsens_ro_v1.h"
BRIDGE = "y35a_tsens_thermal_bridge.h"
CORE = "y35a_tsens_ro_core_v2.h"
CORE_SHA256 = "c449a5a8a741f8391057d2af35c4e0d32f9187167b303d544d8114e43758135b"


def unpack(tmp_path):
    includes = ["--include=bsd/kern/" + name for name in (GLUE, BRIDGE, CORE)]
    subprocess.run(["git", "apply", *includes, str(PATCH)], cwd=tmp_path, check=True,
                   capture_output=True)
    return tmp_path / "bsd/kern"


def section(relative):
    text = PATCH.read_text().split("diff --git a/" + relative + " b/" + relative)[1]
    return text.split("\ndiff --git ")[0]


def added_to(relative):
    return [line[1:] for line in section(relative).splitlines()
            if line.startswith("+") and not line.startswith("+++")]


@pytest.mark.parametrize("fixture", ["l56_host", "l56_default_off"])
def test_probe_header_against_register_model(tmp_path, fixture):
    compiler = shutil.which("clang")
    assert compiler
    binary = tmp_path / fixture
    subprocess.run([compiler, "-std=gnu11", "-Wall", "-Wextra", "-Werror", "-Wno-unused-function",
                    "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
                    "-I", str(unpack(tmp_path)), str(FIXTURES / (fixture + ".c")),
                    "-o", str(binary)], check=True, capture_output=True)
    subprocess.run([str(binary)], check=True, capture_output=True)


def test_kernel_copies_match_their_sources(tmp_path):
    """The linked bridge is the repo header, sentinel guard included."""
    directory = unpack(tmp_path)
    assert (directory / BRIDGE).read_bytes() == BRIDGE_SOURCE.read_bytes()
    assert "Y35A_TSENS_BRIDGE_BUS_FAULT" in (directory / BRIDGE).read_text()
    assert hashlib.sha256((directory / CORE).read_bytes()).hexdigest() == CORE_SHA256


def test_glue_header_has_no_store_path():
    text = "\n".join(added_to("bsd/kern/" + GLUE))
    assert "write32" not in text
    assert "STORE32" not in text
    assert not re.search(r"\*\s*\(\s*volatile\s+uint32_t\s*\*\s*\)", text)


def test_boot_glue_opens_the_gate_and_runs_after_live55():
    glue = "\n".join(added_to("bsd/kern/bsd_init.c"))
    assert re.findall(r"^#define Y35A_L56_TSENS_ENABLE (\d+)$", glue, re.M) == ["1"]
    text = section("bsd/kern/bsd_init.c")
    call = text.index("+\ty35a_live56_boot_v1();")
    assert text.index(" \ty35a_live55_boot_v1();", call - 200) < call
    assert call < text.index(" \ty35a_m7_boot_dispatch();", call)
    assert not [line for line in text.splitlines()
                if line.startswith("-") and not line.startswith("---")]


def test_result_lines_reach_the_lock_once_earlylog_head():
    added = [line.strip() for line in added_to("osfmk/arm/y35a_earlylog_route_v2_optionb.h")]
    assert [line for line in added if line.startswith('"')] == ['"Y35A-TSENS:",']


def test_patch_touches_only_its_five_files():
    assert sorted(re.findall(r"^diff --git a/(\S+) ", PATCH.read_text(), re.M)) == sorted([
        "bsd/kern/bsd_init.c", "bsd/kern/" + GLUE, "bsd/kern/" + BRIDGE, "bsd/kern/" + CORE,
        "osfmk/arm/y35a_earlylog_route_v2_optionb.h"])
