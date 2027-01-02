"""Lock order 177: one default-off, read-only snapshot of the APPS audio path.

The header is cut out of the patch and run against a register model under ASan
and UBSan. Nothing here is silicon evidence.
"""
from pathlib import Path
import re
import shutil
import subprocess

import pytest

ROOT = Path(__file__).resolve().parents[1]
ORDER177 = ROOT / "patches/xnu/native-y35a-order177-live55-audio-ro-v1.patch"
FIXTURES = ROOT / "tests/fixtures/v144-live55-audio"
PROBE = "bsd/kern/y35a_live55_audio_ro_probe_v1.h"

# The last live boot line (live54b, y35a_l53=975).
LIVE54B_LINE = (
    "serial=3 cpus=4 rd=disk0s33 y35a_m7=0xff0f y35a_wdt_pet=240 enable-hactivation-ma=1 "
    "y35a_logical_canvas=2 vm_compressor=2 y35a_hid_edgemask=0x0f043800 y35a_ctl_inject=1 "
    "y35a_g=177 y35a_ms=1 y35a_live52_ro=1 y35a_batt_ro=1 y35a_l53=975")


def added_to(relative):
    section = ORDER177.read_text().split("diff --git a/" + relative + " b/" + relative)[1]
    section = section.split("\ndiff --git ")[0]
    return [line[1:] for line in section.splitlines()
            if line.startswith("+") and not line.startswith("+++")]


def unpack(tmp_path):
    subprocess.run(["git", "apply", "--include=" + PROBE, str(ORDER177)], cwd=tmp_path,
                   check=True, capture_output=True)
    return tmp_path / "bsd/kern"


@pytest.mark.parametrize("fixture", ["a55_host", "a55_default_off"])
def test_probe_header_against_register_model(tmp_path, fixture):
    compiler = shutil.which("clang")
    assert compiler
    binary = tmp_path / fixture
    subprocess.run([compiler, "-std=gnu11", "-Wall", "-Wextra", "-Werror", "-Wno-unused-function",
                    "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
                    "-I", str(unpack(tmp_path)), str(FIXTURES / (fixture + ".c")),
                    "-o", str(binary)], check=True, capture_output=True)
    subprocess.run([str(binary)], check=True, capture_output=True)


def test_header_has_no_store_path(tmp_path):
    text = (unpack(tmp_path) / "y35a_live55_audio_ro_probe_v1.h").read_text()
    code = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
    assert not re.search(r"write32|STORE32|__asm__|\bdsb\b", code)
    # every volatile access is the const load macro
    assert re.findall(r"volatile[^)]*\)", code) == ["volatile uint32_t *)"]
    assert "const volatile uint32_t *)" in code


def test_boot_glue_opens_the_compile_gate_and_runs_after_every_other_probe():
    glue = added_to("bsd/kern/bsd_init.c")
    assert re.findall(r"^#define Y35A_L55_AUDIO_RO_ENABLE (\d+)$", "\n".join(glue), re.M) == ["1"]
    assert not any("write32" in line for line in glue)
    section = ORDER177.read_text().split("diff --git a/bsd/kern/bsd_init.c")[1]
    call = section.index("+\ty35a_live55_audio_boot_v144();")
    assert section.index(" \ty35a_live51_boot_v144();", call - 200) < call


def test_result_line_reaches_the_lock_once_earlylog_head():
    added = [line.strip() for line in added_to("osfmk/arm/y35a_earlylog_route_v2_optionb.h")]
    assert [line for line in added if line.startswith('"')] == ['"Y35A-AUD55:",']


def test_new_token_fits_the_live_boot_line():
    line = LIVE54B_LINE + " y35a_a55=1"
    assert len(LIVE54B_LINE) == 234
    assert len(line) == 245
    assert len(line) <= 247  # packer policy; the XNU hard limit is 255
    assert "y35a_wdt_pet=240" in line
