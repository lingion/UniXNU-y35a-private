"""Exercise the exact header and boot consumer carried by the live51 patch."""
import hashlib
import importlib.util
import json
from pathlib import Path
import shutil
import subprocess

import pytest

ROOT = Path(__file__).resolve().parents[1]
PATCH = ROOT / "patches/xnu/native-y35a-live51-boot-consumer-v144.patch"


def validator():
    spec = importlib.util.spec_from_file_location(
        "v144_kernel_inputs", ROOT / "scripts/ci/validate_v144_kernel_inputs.py")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def test_live51_keeps_all_169_parent_patches_and_the_dry_run_writer():
    module = validator()
    result = module.validate(ROOT, ROOT / module.MANIFEST,
                             "ci/aux-libs/libY35aAux-v28.a", module.parent.DIGEST, 1)
    assert result["patch_count"] == 170
    assert result["profile"] == "closed-v28-pshold-dry-run"
    assert result["device_run_allowed"] is False
    for enabled in (0, 2):
        with pytest.raises(ValueError, match="earlylog_default_on=1"):
            module.validate(ROOT, ROOT / module.MANIFEST, module.parent.ARCHIVE, module.parent.DIGEST, enabled)
    manifest = json.loads((ROOT / module.MANIFEST).read_text())
    parent = json.loads((ROOT / module.BASE).read_text())
    assert manifest["patches"][:-1] == parent["patches"]
    assert manifest["pshold_gate"] == parent["pshold_gate"]


def unpack_header(tmp_path):
    subprocess.run(["git", "apply", "--include=bsd/kern/y35a_live51_ro_probes_v144.h",
                    str(PATCH)], cwd=tmp_path, check=True, capture_output=True)
    header = tmp_path / "bsd/kern/y35a_live51_ro_probes_v144.h"
    assert hashlib.sha256(header.read_bytes()).hexdigest() == validator().HEADER_SHA
    return header


@pytest.mark.parametrize("language", ["c", "c++"])
@pytest.mark.parametrize("enabled", [0, 1])
def test_production_probe_header_with_original_sanitizer_harness(tmp_path, language, enabled):
    header = unpack_header(tmp_path)
    compiler = shutil.which("clang++" if language == "c++" else "clang")
    assert compiler
    binary = tmp_path / "live51-contract"
    subprocess.run([compiler, "-x", language, "-std=c++17" if language == "c++" else "-std=c11",
        "-Wall", "-Wextra", "-Werror", "-pedantic-errors", "-fsanitize=address,undefined",
        "-fno-sanitize-recover=all", "-DY35A_LIVE51_RO_PROBES_V144_ENABLE=" + str(enabled),
        "-I", str(header.parent), str(ROOT / "tests/fixtures/v144-live51/live51_host.c"),
        "-o", str(binary)], check=True, capture_output=True)
    subprocess.run([str(binary)], check=True, capture_output=True)


@pytest.mark.parametrize("enabled", [0, 1])
def test_actual_boot_hook_is_one_shot_bounded_and_reports_unbound_reads(tmp_path, enabled):
    header = unpack_header(tmp_path)
    added = chr(10).join(line[1:] for line in PATCH.read_text().splitlines()
                         if line.startswith("+") and not line.startswith("+++"))
    start = added.index("#if defined(Y35A_EARLYLOG_DEFAULT_ON_V144)")
    stop = added.index("#endif", start) + len("#endif")
    hook = added[start:stop]
    fixture = r'''
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#define BOOT_LINE_LENGTH 256
static char arguments[BOOT_LINE_LENGTH];
static unsigned logs;
static const char *PE_boot_args(void) { return arguments; }
static void IOLog(const char *format, ...) {
    char out[384]; va_list ap; va_start(ap, format);
    vsnprintf(out, sizeof out, format, ap); va_end(ap);
    assert(strlen(out) == 215u);
    assert(strstr(out, "Y35A-L51:smb s=4 m=0") != NULL);
    assert(strstr(out, "Y35A-L51:ocv s=4 m=00") != NULL);
    assert(strstr(out, "Y35A-L51:cdc s=4 m=0") != NULL);
    assert(strstr(out, "Y35A-L51:cd s=4 m=0") != NULL);
    ++logs;
}
''' + hook + r'''
int main(void) {
#if Y35A_EARLYLOG_DEFAULT_ON_V144 == 1
    y35a_live51_boot_v144(); assert(logs == 0u);
    memset(arguments, 'x', sizeof arguments);
    y35a_live51_boot_v144(); assert(logs == 0u);
    strcpy(arguments, "y35a_live51_ro=1 y35a_live51_ro=1");
    y35a_live51_boot_v144(); assert(logs == 0u);
    strcpy(arguments, "y35a_live51_ro=1");
    y35a_live51_boot_v144(); assert(logs == 1u);
    y35a_live51_boot_v144(); assert(logs == 1u);
#else
    (void)PE_boot_args; (void)IOLog; assert(logs == 0u);
#endif
    return 0;
}
'''
    source = tmp_path / "hook.c"
    source.write_text(fixture)
    binary = tmp_path / "hook"
    subprocess.run([shutil.which("clang"), "-std=c11", "-Wall", "-Wextra", "-Werror",
        "-fsanitize=address,undefined", "-I", str(header.parent),
        "-DY35A_EARLYLOG_DEFAULT_ON_V144=" + str(enabled), str(source), "-o", str(binary)],
        check=True, capture_output=True)
    subprocess.run([str(binary)], check=True, capture_output=True)
