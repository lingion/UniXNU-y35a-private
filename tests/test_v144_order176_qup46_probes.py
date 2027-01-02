"""Lock order 176: two default-off probes (SMB358 on QUP4, TFA9897 on QUP6).

The headers are cut out of the patches and run against a register model under
ASan and UBSan. Nothing here is silicon evidence.
"""
from pathlib import Path
import re
import shutil
import subprocess

import pytest

ROOT = Path(__file__).resolve().parents[1]
ORDER174 = ROOT / "patches/xnu/native-y35a-order174-msm8916-clkgate-l51-v144.patch"
ORDER176 = ROOT / "patches/xnu/native-y35a-order176-live54-qup46-ro-v144.patch"
FIXTURES = ROOT / "tests/fixtures/v144-live54"
PROBE = "bsd/kern/y35a_live54_qup46_ro_v144.h"
PARSER = "bsd/kern/y35a_live53_bsd_init_capture_v6.h"


def apply(patch, names, cwd):
    includes = ["--include=" + name for name in names]
    subprocess.run(["git", "apply", *includes, str(patch)], cwd=cwd, check=True,
                   capture_output=True)


def unpack(tmp_path):
    apply(ORDER174, ["bsd/kern/y35a_live52_hw_ro_helpers_unified_v2_draft.h",
                     "bsd/kern/y35a_live53_bsd_init_wire_v144.h", PARSER], tmp_path)
    apply(ORDER176, [PARSER, PROBE], tmp_path)
    return tmp_path / "bsd/kern"


def added_to(relative):
    section = ORDER176.read_text().split("diff --git a/" + relative + " b/" + relative)[1]
    section = section.split("\ndiff --git ")[0]
    return [line[1:] for line in section.splitlines()
            if line.startswith("+") and not line.startswith("+++")]


@pytest.mark.parametrize("fixture", ["q46_host", "q46_default_off"])
def test_probe_header_against_register_model(tmp_path, fixture):
    compiler = shutil.which("clang")
    assert compiler
    binary = tmp_path / fixture
    subprocess.run([compiler, "-std=gnu11", "-Wall", "-Wextra", "-Werror", "-Wno-unused-function",
                    "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
                    "-I", str(unpack(tmp_path)), str(FIXTURES / (fixture + ".c")),
                    "-o", str(binary)], check=True, capture_output=True)
    subprocess.run([str(binary)], check=True, capture_output=True)


def test_boot_glue_opens_the_compile_gate_and_runs_between_capture_and_live51():
    glue = "\n".join(added_to("bsd/kern/bsd_init.c"))
    assert re.findall(r"^#define Y35A_L54_QUP46_ENABLE (\d+)$", glue, re.M) == ["1"]
    assert "Y35A_L54_SPMI_OBS_ENABLE" not in ORDER176.read_text()
    section = ORDER176.read_text().split("diff --git a/bsd/kern/bsd_init.c")[1]
    call = section.index("+\ty35a_live54_qup46_boot_v144();")
    assert section.index("y35a_live53_bsd_boot_args_cb);", call - 300) < call
    assert call < section.index(" \ty35a_live51_boot_v144();", call)


def test_both_result_lines_reach_the_lock_once_earlylog_head():
    added = [line.strip() for line in added_to("osfmk/arm/y35a_earlylog_route_v2_optionb.h")]
    assert [line for line in added if line.startswith('"')] == ['"Y35A-SMB358:",', '"Y35A-TFA9897:",']
