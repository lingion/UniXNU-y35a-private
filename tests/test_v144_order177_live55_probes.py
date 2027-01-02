"""Lock order 177: read-only CCI0, SDCC2/GPIO38 and GPU probes behind y35a_l55.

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
PATCH = ROOT / "patches/xnu/native-y35a-order177-live55-hw-probes-ro-v1.patch"
FIXTURES = ROOT / "tests/fixtures/v144-live55"
GLUE = "y35a_live55_hw_probes_v1.h"
CCI = "y35a_s5k5e2_cci0_ro_probe_v144.h"
GPU = "y35a_gpu_sdcc2_live_ro_probe_v145.h"


def unpack(tmp_path):
    includes = ["--include=bsd/kern/" + name for name in (GLUE, CCI, GPU)]
    subprocess.run(["git", "apply", *includes, str(PATCH)], cwd=tmp_path, check=True,
                   capture_output=True)
    return tmp_path / "bsd/kern"


def section(relative):
    text = PATCH.read_text().split("diff --git a/" + relative + " b/" + relative)[1]
    return text.split("\ndiff --git ")[0]


def added_to(relative):
    return [line[1:] for line in section(relative).splitlines()
            if line.startswith("+") and not line.startswith("+++")]


@pytest.mark.parametrize("fixture", ["l55_host", "l55_default_off"])
def test_probe_header_against_register_model(tmp_path, fixture):
    compiler = shutil.which("clang")
    assert compiler
    binary = tmp_path / fixture
    subprocess.run([compiler, "-std=gnu11", "-Wall", "-Wextra", "-Werror", "-Wno-unused-function",
                    "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
                    "-I", str(unpack(tmp_path)), str(FIXTURES / (fixture + ".c")),
                    "-o", str(binary)], check=True, capture_output=True)
    subprocess.run([str(binary)], check=True, capture_output=True)


def test_verified_headers_are_carried_over_unchanged(tmp_path):
    """The CCI0 header is byte-identical; v145 differs only in its snprintf include."""
    directory = unpack(tmp_path)
    assert hashlib.sha256((directory / CCI).read_bytes()).hexdigest() == CCI_SHA256
    gpu = (directory / GPU).read_text()
    original, count = re.subn(
        r"/\* order 177: .*?\*/\n#if defined\(KERNEL\)\n#include <libkern/libkern\.h>\n"
        r"#else\n#include <stdio\.h>\n#endif\n", "#include <stdio.h>\n", gpu, flags=re.S)
    assert count == 1
    assert hashlib.sha256(original.encode()).hexdigest() == GPU_SHA256


def test_glue_header_has_no_store_path():
    text = "\n".join(added_to("bsd/kern/" + GLUE))
    assert "write32" not in text
    assert "STORE32" not in text
    assert not re.search(r"\*\s*\(\s*volatile\s+uint32_t\s*\*\s*\)", text)


def test_boot_glue_opens_the_gate_and_runs_after_the_existing_probes():
    glue = "\n".join(added_to("bsd/kern/bsd_init.c"))
    assert re.findall(r"^#define Y35A_L55_HW_PROBES_ENABLE (\d+)$", glue, re.M) == ["1"]
    text = section("bsd/kern/bsd_init.c")
    call = text.index("+\ty35a_live55_boot_v1();")
    assert text.index(" \ty35a_live51_boot_v144();", call - 200) < call
    assert call < text.index(" \ty35a_m7_boot_dispatch();", call)
    assert not [line for line in text.splitlines()
                if line.startswith("-") and not line.startswith("---")]


def test_result_lines_reach_the_lock_once_earlylog_head():
    added = [line.strip() for line in added_to("osfmk/arm/y35a_earlylog_route_v2_optionb.h")]
    assert [line for line in added if line.startswith('"')] == [
        '"Y35A-CCI0:",', '"Y35A-SDCC2:",', '"Y35A-GPU:",']


def test_patch_touches_only_its_five_files():
    assert sorted(re.findall(r"^diff --git a/(\S+) ", PATCH.read_text(), re.M)) == sorted([
        "bsd/kern/bsd_init.c", "bsd/kern/" + GLUE, "bsd/kern/" + CCI, "bsd/kern/" + GPU,
        "osfmk/arm/y35a_earlylog_route_v2_optionb.h"])


CCI_SHA256 = "dfd7bd2f7d0d69c5115750ccf4a3a5f98422303f919b22f1e7eb4989ce959a07"
GPU_SHA256 = "c6136b6ba7a3be7e4a8cb85295d8c3a616e078170314cdd22ff2f8c81e632f77"
