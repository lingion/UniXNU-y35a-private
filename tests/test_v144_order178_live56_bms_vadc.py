"""Lock order 178: the PM8916 VADC / VM_BMS / USBIN sample behind y35a_b56=1.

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
PATCH = ROOT / "patches/xnu/native-y35a-order178-live56-bms-vadc-v1.patch"
FIXTURES = ROOT / "tests/fixtures/v144-live56"
GLUE = "y35a_live56_bms_vadc_v1.h"
ABI = "y35a_pd1502_pm8916_bms_vadc_abi_v145.h"
ABI_SHA256 = "c4ef2abcdb8c7b19d03c53e4c39a3a188c23fe2a8b02553d6f7d6fe70316038f"


def unpack(tmp_path):
    includes = ["--include=bsd/kern/" + name for name in (GLUE, ABI)]
    subprocess.run(["git", "apply", *includes, str(PATCH)], cwd=tmp_path, check=True,
                   capture_output=True)
    return tmp_path / "bsd/kern"


def section(relative):
    text = PATCH.read_text().split("diff --git a/" + relative + " b/" + relative)[1]
    return text.split("\ndiff --git ")[0]


def added_to(relative):
    return [line[1:] for line in section(relative).splitlines()
            if line.startswith("+") and not line.startswith("+++")]


def build_and_run(directory, fixture, binary):
    compiler = shutil.which("clang")
    assert compiler
    subprocess.run([compiler, "-std=gnu11", "-Wall", "-Wextra", "-Werror", "-Wno-unused-function",
                    "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
                    "-I", str(directory), str(FIXTURES / (fixture + ".c")),
                    "-o", str(binary)], check=True, capture_output=True)
    return subprocess.run([str(binary)], capture_output=True, timeout=120)


@pytest.mark.parametrize("fixture", ["b56_host", "b56_default_off"])
def test_probe_header_against_register_model(tmp_path, fixture):
    result = build_and_run(unpack(tmp_path), fixture, tmp_path / fixture)
    assert result.returncode == 0, result.stderr.decode(errors="replace")


MUTANTS = {
    "gate_open_by_default": (
        "#define Y35A_B56_ENABLE 0\n", "#define Y35A_B56_ENABLE 1\n"),
    "any_vadc_value_writable": (
        "return value == 0x00u || value == 0x80u;", "return 1;"),
    "token_accepts_any_value": (
        "on = n == key_size + 2u && args[start + key_size + 1u] == '1';", "on = 1;"),
    "vadc_left_enabled": (
        "        off = y35a_b56_vadc_write(bus, Y35A_PM_VADC_EN_CTL1, 0x00u);\n        if (off",
        "        off = Y35A_B56_OK;\n        if (off"),
    "writes_without_pmic_check": (
        "        return;\n    }\n    rc = y35a_b56_read8(bus, Y35A_PM_VADC_BASE + Y35A_PM_VADC_DIG",
        "    }\n    rc = y35a_b56_read8(bus, Y35A_PM_VADC_BASE + Y35A_PM_VADC_DIG"),
    "percent_without_temperature": (
        "if (r->has_ocv && r->has_tbat &&", "if (r->has_ocv &&"),
    "eoc_never_checked": (
        "if (rc == Y35A_B56_OK && (status & 3u) != 1u) rc = Y35A_B56_ERR_EOC;", ""),
    "reference_decimation_zero": (
        "{Y35A_PM_CH_REF_625MV, 1u, 0u},", "{Y35A_PM_CH_REF_625MV, 0u, 0u},"),
    "missing_percent_prints_50": (
        "    if (have) (void)snprintf(t.s, sizeof(t.s), \"%d%%\", (int)soc);",
        "    (void)snprintf(t.s, sizeof(t.s), \"%d%%\", have ? (int)soc : 50);"),
}


@pytest.mark.parametrize("name", sorted(MUTANTS))
def test_each_guard_is_load_bearing(tmp_path, name):
    directory = unpack(tmp_path)
    header = directory / GLUE
    old, new = MUTANTS[name]
    text = header.read_text()
    assert text.count(old) == 1, name
    header.write_text(text.replace(old, new))
    fixture = "b56_default_off" if name == "gate_open_by_default" else "b56_host"
    assert build_and_run(directory, fixture, tmp_path / "mutant").returncode != 0


def test_abi_header_is_carried_over_unchanged(tmp_path):
    assert hashlib.sha256((unpack(tmp_path) / ABI).read_bytes()).hexdigest() == ABI_SHA256


def test_boot_glue_opens_the_gate_and_runs_after_the_existing_probes():
    glue = "\n".join(added_to("bsd/kern/bsd_init.c"))
    assert re.findall(r"^#define Y35A_B56_ENABLE (\d+)$", glue, re.M) == ["1"]
    assert "ops.load32 = y35a_b56_mmio_load32;" in glue
    assert "ops.store32 = y35a_b56_mmio_store32;" in glue
    text = section("bsd/kern/bsd_init.c")
    call = text.index("+\ty35a_live56_boot_v1();")
    assert " \ty35a_live55_boot_v1();\n" in text[call - 120:call]
    assert not [line for line in text.splitlines()
                if line.startswith("-") and not line.startswith("---")]


def test_watchdog_and_earlier_probes_are_not_touched():
    body = PATCH.read_text()
    assert "y35a_wdt" not in body
    assert sorted(re.findall(r"^diff --git a/(\S+) ", body, re.M)) == sorted([
        "bsd/kern/bsd_init.c", "bsd/kern/" + GLUE, "bsd/kern/" + ABI,
        "osfmk/arm/y35a_earlylog_route_v2_optionb.h"])


def test_result_lines_reach_the_lock_once_earlylog_head():
    added = [line.strip() for line in added_to("osfmk/arm/y35a_earlylog_route_v2_optionb.h")]
    assert [line for line in added if line.startswith('"')] == ['"Y35A-BMS56",']
