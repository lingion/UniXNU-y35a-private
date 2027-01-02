"""Lock order 178: Adreno 306 power-up and identity read behind y35a_g56.

The header is cut out of the patch and run against a register model under ASan
and UBSan. Nothing here is silicon evidence.
"""
from pathlib import Path
import re
import shutil
import subprocess

import pytest

ROOT = Path(__file__).resolve().parents[1]
PATCH = ROOT / "patches/xnu/native-y35a-order178-live56-gpu-id-v1.patch"
FIXTURES = ROOT / "tests/fixtures/v144-live56"
HEADER = "y35a_live56_gpu_id_v1.h"


def unpack(tmp_path):
    subprocess.run(["git", "apply", "--include=bsd/kern/" + HEADER, str(PATCH)],
                   cwd=tmp_path, check=True, capture_output=True)
    return tmp_path / "bsd/kern"


def section(relative):
    text = PATCH.read_text().split("diff --git a/" + relative + " b/" + relative)[1]
    return text.split("\ndiff --git ")[0]


def added_to(relative):
    return [line[1:] for line in section(relative).splitlines()
            if line.startswith("+") and not line.startswith("+++")]


@pytest.mark.parametrize("fixture", ["g56_host", "g56_default_off"])
def test_probe_header_against_register_model(tmp_path, fixture):
    compiler = shutil.which("clang")
    assert compiler
    binary = tmp_path / fixture
    subprocess.run([compiler, "-std=gnu11", "-Wall", "-Wextra", "-Werror", "-Wno-unused-function",
                    "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
                    "-I", str(unpack(tmp_path)), str(FIXTURES / (fixture + ".c")),
                    "-o", str(binary)], check=True, capture_output=True)
    subprocess.run([str(binary)], check=True, capture_output=True)


def test_boot_glue_opens_the_gate_and_runs_after_the_order177_probes():
    glue = "\n".join(added_to("bsd/kern/bsd_init.c"))
    assert re.findall(r"^#define Y35A_G56_GPU_ID_ENABLE (\d+)$", glue, re.M) == ["1"]
    text = section("bsd/kern/bsd_init.c")
    call = text.index("+\ty35a_live56_boot_v1();")
    assert text.index(" \ty35a_live55_boot_v1();", call - 100) < call
    assert call < text.index(" \ty35a_m7_boot_dispatch();", call)
    assert not [line for line in text.splitlines()
                if line.startswith("-") and not line.startswith("---")]


def test_result_lines_reach_the_lock_once_earlylog_head():
    added = [line.strip() for line in added_to("osfmk/arm/y35a_earlylog_route_v2_optionb.h")]
    assert [line for line in added if line.startswith('"')] == ['"Y35A-GPU56:",']


def test_patch_touches_only_its_three_files():
    assert sorted(re.findall(r"^diff --git a/(\S+) ", PATCH.read_text(), re.M)) == sorted([
        "bsd/kern/bsd_init.c", "bsd/kern/" + HEADER,
        "osfmk/arm/y35a_earlylog_route_v2_optionb.h"])


def test_watchdog_auto_return_is_not_touched():
    assert "wdt" not in PATCH.read_text().lower()
