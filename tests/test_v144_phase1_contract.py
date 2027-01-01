"""Host-only contracts for the default-closed v144 Batch A interfaces."""
import hashlib
import importlib.util
import json
from pathlib import Path
import shutil
import subprocess

import pytest

ROOT = Path(__file__).resolve().parents[1]


def verifier():
    spec = importlib.util.spec_from_file_location(
        "v144_ci_rebind", ROOT / "scripts/ci/verify_v144_ci_rebind.py")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def test_six_binding_documents_close_the_same_167_patch_stack():
    result = verifier().verify(ROOT)
    assert result["status"] == "PASS", result["errors"]
    assert len(result["files"]) == 6
    assert result["direct_order166_bindings"] == 12
    assert sum(row["patch_file_hashes_checked"] for row in result["files"]) == 1002
    assert {row["variant"] for row in result["provenance_chains"]} == {
        "phase1", "unified", "dry-run"}


@pytest.fixture
def bound_copy(tmp_path):
    module = verifier()
    paths = set(module.FILES)
    for relative in module.FILES:
        document = json.loads((ROOT / relative).read_text())
        paths.update(entry["path"] for entry in document["patches"])
    for relative in paths:
        target = tmp_path / relative
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_bytes((ROOT / relative).read_bytes())
    return module, tmp_path


@pytest.mark.parametrize("mutation", ["count", "dry-run-digest", "patch-bytes"])
def test_rebind_verifier_rejects_incomplete_or_tampered_closure(bound_copy, mutation):
    module, root = bound_copy
    path = root / "ci/native-build-manifest.r208-ios12-bringup-v143-dry-run.json"
    document = json.loads(path.read_text())
    if mutation == "count":
        document["m7_bringup"]["patch_count"] = 168
        path.write_text(json.dumps(document))
    elif mutation == "dry-run-digest":
        document["patches"][166]["sha256"] = module.OLD_SHA
        path.write_text(json.dumps(document))
    else:
        patch = root / module.PATCH_PATH
        patch.write_bytes(patch.read_bytes() + b"\n")
    result = module.verify(root)
    assert result["status"] == "FAIL"
    assert result["errors"]
    if mutation == "count":
        assert any("patch_count == len(patches) == 167 failed" in e for e in result["errors"])
    elif mutation == "dry-run-digest":
        assert any("does not bind the v144 L51 patch" in e for e in result["errors"])
    else:
        assert any("patch bytes mismatch at order 166" in e for e in result["errors"])


def compile_and_run(tmp_path, language, source, definitions=()):
    compiler = shutil.which("clang++" if language == "c++" else "clang")
    assert compiler, "The host contract requires the installed Clang compiler"
    unit = tmp_path / ("contract.cpp" if language == "c++" else "contract.c")
    unit.write_text(source)
    binary = tmp_path / "contract"
    command = [compiler, "-std=c++17" if language == "c++" else "-std=c11",
               "-Wall", "-Wextra", "-Werror", "-pedantic-errors",
               "-fsanitize=address,undefined", "-I", str(ROOT),
               *definitions, str(unit), "-o", str(binary)]
    result = subprocess.run(command, capture_output=True, text=True)
    assert result.returncode == 0, result.stdout + result.stderr
    result = subprocess.run([str(binary)], capture_output=True, text=True)
    assert result.returncode == 0, result.stdout + result.stderr


@pytest.mark.parametrize("language", ["c", "c++"])
def test_batch_a_headers_coexist_with_closed_build_gates(tmp_path, language):
    headers = [
        "drivers/QcomQupI2c/y35a_spmi_arb_read_v144.h",
        "drivers/QcomAudio/y35a_audio_spmi_ro_cb_v144.h",
        "drivers/QcomAudio/y35a_pm8916_cdc_ro_probe_v144.h",
        "drivers/QcomAudio/y35a_audio_gpio9_hph_det_ro_v144.h",
        "drivers/QcomAudio/y35a_qup6_ro_snapshot.h",
        "drivers/QcomAudio/y35a_gcc_blsp1_cbcr_ro_v144.h",
        "drivers/QcomBattery/y35a_smb358_status_ro_v144.h",
        "drivers/QcomBattery/y35a_pd1502_ocv_raw_probe_v143.h",
        "drivers/QcomBattery/y35a_batt_p4_ro_sampler_v144.h",
        "drivers/QcomBattery/y35a_battery_live_source_v144.h",
        "drivers/QcomGpuA306/y35a_a306_stage2_ro_probe_v144.h",
        "drivers/QcomSdcc2Ro/y35a_sdcc2_gpio38_cd_ro_v144.h",
        "drivers/QcomAudio/y35a_pathb_audio_live51_v144.h",
        "drivers/QcomAudio/y35a_l51_audio_fmt_v144.h",
    ]
    if language == "c++":
        headers += ["drivers/QcomAudio/y35a_qup6_snapshot_producer_v144.h",
                    "scripts/y35a/emmc_pram_guard.h"]
    source = "".join('#include "' + path + '"\n' for path in headers)
    compile_and_run(tmp_path, language, source + "int main(void) { return 0; }\n")


@pytest.mark.parametrize("language", ["c", "c++"])
def test_smb358_declares_null_without_an_indirect_include(tmp_path, language):
    compile_and_run(tmp_path, language,
        '#include "drivers/QcomBattery/y35a_smb358_status_ro_v144.h"\n'
        "int main(void) { y35a_smb358_status_ro_clear(NULL); return 0; }\n")


def test_qup6_producer_compiles_in_its_cpp17_platform_context(tmp_path):
    compile_and_run(tmp_path, "c++",
        '#include "drivers/QcomAudio/y35a_qup6_snapshot_producer_v144.h"\n'
        "int main(void) { return 0; }\n",
        ["-DXNU_Y35A_A53=1", "-DY35A_M0_RO_DIAG=1",
         "-DY35A_QUP6_SNAPSHOT_PRODUCER_V144=1",
         "-I", str(ROOT / "drivers/QcomQupI2c")])


LIVE51 = r'''
#include <assert.h>
#include <stdint.h>
#include "drivers/QcomAudio/y35a_pathb_audio_live51_v144.h"
static unsigned reads, gpio_reads;
static const uint16_t expected[] = {0xF004u, 0xF005u, 0xF104u, 0xF105u};
static int read_cdc(void *ctx, uint8_t sid, uint16_t address, uint8_t *out) {
    (void)ctx;
    assert(sid == 1u && reads < 4u && address == expected[reads]);
    ++reads; *out = (uint8_t)reads; return 0;
}
static int read_gpio(void *ctx, uint32_t *out) {
    (void)ctx; ++gpio_reads; *out = 1u; return 0;
}
int main(void) {
    y35a_l51_ctx_t ctx = Y35A_L51_CTX_INITIALIZER;
    y35a_l51_sample_t sample;
    y35a_l51_io_t io = {0, read_cdc, 0, read_gpio};
    assert(y35a_pathb_live51_init(&ctx) == 0);
    assert(y35a_pathb_live51_capture(&ctx, &io, &sample) == Y35A_L51_E_GATE_CLOSED);
    assert(reads == 0u && gpio_reads == 0u && sample.valid == 0u);
#if Y35A_PATHB_AUDIO_LIVE51_V144_ENABLE
    assert(y35a_pathb_live51_set_gate(&ctx, 1u) == 0);
    assert(y35a_pathb_live51_capture(&ctx, &io, &sample) == 0);
    assert(reads == 4u && gpio_reads == 1u && sample.valid == 1u);
    assert(sample.cdc_d_type == 1u && sample.cdc_d_subtype == 2u);
    assert(sample.cdc_a_type == 3u && sample.cdc_a_subtype == 4u);
    assert(sample.gpio9_raw_bit == 1u);
#else
    assert(y35a_pathb_live51_set_gate(&ctx, 1u) == Y35A_L51_E_GATE_CLOSED);
    assert(y35a_pathb_live51_capture(&ctx, &io, &sample) == Y35A_L51_E_GATE_CLOSED);
    assert(reads == 0u && gpio_reads == 0u && sample.valid == 0u);
#endif
    assert(!y35a_pathb_live51_whitelisted_ext_readl(0u, 0xF004u));
    assert(!y35a_pathb_live51_whitelisted_ext_readl(1u, 0xF200u));
    assert(y35a_pathb_live51_latch(&ctx) == Y35A_L51_E_LATCHED);
    assert(y35a_pathb_live51_capture(&ctx, &io, &sample) == Y35A_L51_E_LATCHED);
    assert(y35a_pathb_live51_set_gate(&ctx, 1u) == Y35A_L51_E_LATCHED);
    assert(y35a_pathb_live51_init(&ctx) == Y35A_L51_E_LATCHED);
    return 0;
}
'''


@pytest.mark.parametrize("language", ["c", "c++"])
@pytest.mark.parametrize("enabled", [0, 1])
def test_live51_build_gate_runtime_gate_and_latch(tmp_path, language, enabled):
    definitions = ["-DY35A_PATHB_AUDIO_LIVE51_V144_ENABLE=1"] if enabled else []
    compile_and_run(tmp_path, language, LIVE51, definitions)


@pytest.mark.parametrize("language", ["c", "c++"])
def test_audio_line_retains_raw_values_and_unverified_polarity(tmp_path, language):
    compile_and_run(tmp_path, language, r'''
#include <assert.h>
#include <string.h>
#include "drivers/QcomAudio/y35a_l51_audio_fmt_v144.h"
int main(void) {
    y35a_l51_audio_in_t input = Y35A_L51_AUDIO_IN_DEFAULT;
    char line[97];
    int count = y35a_l51_audio_fmt(line, sizeof line, &input);
    assert(count > 0 && count <= 96);
    assert(strcmp(line, "Y35A-L51-AUDIO: g9=na st=-4920 pol=UNVERIFIED cdc_d=na cdc_a=na\n") == 0);
    input.gpio9_have_raw = 1; input.gpio9_raw_bit = 1u; input.gpio9_status = 0;
    input.cdc_d_have = 1; input.cdc_d_id = 4u; input.cdc_d_sub = 5u;
    input.cdc_a_have = 1; input.cdc_a_id = 6u; input.cdc_a_sub = 7u;
    count = y35a_l51_audio_fmt(line, sizeof line, &input);
    assert(count > 0 && count <= 96);
    assert(strcmp(line, "Y35A-L51-AUDIO: g9=1 st=0 pol=UNVERIFIED cdc_d=04/05 cdc_a=06/07\n") == 0);
    input.gpio9_raw_bit = 2u;
    assert(y35a_l51_audio_fmt(line, sizeof line, &input) == -4925);
    assert(y35a_l51_audio_fmt(line, 96u, &input) == -4921);
    return 0;
}
''')


def test_pram_guard_only_reads_host_fixture_and_refuses_existing_rings(tmp_path):
    compile_and_run(tmp_path, "c++", r'''
#include <assert.h>
#include "scripts/y35a/emmc_pram_guard.h"
int main(void) {
    using namespace y35a_emmc_guard;
    alignas(8) uint64_t words[kClearBytes / 8] = {};
    uintptr_t base = reinterpret_cast<uintptr_t>(words);
    assert(check(base, false) == kRefuseNoAck);
    assert(check(base, true) == kAllow);
    words[kRingHdrOff / 8] = kEarlylogMagic;
    assert(check(base, false) == kRefuseRing && check(base, true) == kRefuseRing);
    words[kRingHdrOff / 8] = kConsoleRingMagic;
    assert(check(base, true) == kRefuseRing);
    words[kRingHdrOff / 8] = 0; words[kStampOff / 8] = kBootShimMagic;
    assert(check(base, false) == kRefuseShimStamp && check(base, true) == kAllow);
    return 0;
}
''')
