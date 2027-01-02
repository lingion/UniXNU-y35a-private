"""Lock the read-only gates carried by the order 174 patch."""
from pathlib import Path
import re
import subprocess

ROOT = Path(__file__).resolve().parents[1]
PATCH = ROOT / "patches/xnu/native-y35a-order174-msm8916-clkgate-l51-v144.patch"
HEADERS = (
    "y35a_live53_bsd_init_capture_v6.h",
    "y35a_live54_live51_bind_v1.h",
    "y35a_live54_spmi_obs_ro_v1.h",
)


def added_to(relative):
    section = PATCH.read_text().split("diff --git a/" + relative + " b/" + relative)[1]
    section = section.split("\ndiff --git ")[0]
    return "\n".join(line[1:] for line in section.splitlines()
                     if line.startswith("+") and not line.startswith("+++"))


def unpack(tmp_path):
    includes = ["--include=bsd/kern/" + name for name in HEADERS]
    subprocess.run(["git", "apply", *includes, str(PATCH)], cwd=tmp_path, check=True,
                   capture_output=True)
    return tmp_path / "bsd/kern"


def test_spmi_observer_command_store_stays_compiled_out():
    glue = added_to("bsd/kern/bsd_init.c")
    assert re.findall(r"^#define Y35A_L54_SPMI_OBS_ENABLE (\d+)$", glue, re.M) == ["0"]


def test_clock_gate_headers_write_no_clock_register_and_bind_no_i2c(tmp_path):
    directory = unpack(tmp_path)
    capture = (directory / HEADERS[0]).read_text()
    bind = (directory / HEADERS[1]).read_text()
    assert "*(volatile" not in capture
    assert "ops->i2c_read8 = NULL;" in bind
    assert bind.index("#if Y35A_L54_SPMI_OBS_ENABLE == 1") < bind.index(
        "ops->spmi_read8 = y35a_l54_bind_spmi_read8;")


def test_clock_probe_runs_before_the_live51_consumer():
    section = PATCH.read_text().split("diff --git a/bsd/kern/bsd_init.c")[1]
    assert section.index("+\t(void)y35a_live53_v6_capture_from_bootargs(") < section.index(
        " \ty35a_live51_boot_v144();")
