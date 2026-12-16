"""Static contract tests for native-y35a-sandbox-allow-stub-v1.patch (TMARK 0xEB/0xEC)."""
import re
from pathlib import Path

import pytest

PATCH = Path(__file__).resolve().parents[1] / "patches" / "xnu" / "native-y35a-sandbox-allow-stub-v1.patch"


@pytest.fixture(scope="module")
def patch_text():
    assert PATCH.is_file(), PATCH
    return PATCH.read_text()


@pytest.fixture(scope="module")
def added(patch_text):
    return "\n".join(l[1:] for l in patch_text.splitlines() if l.startswith("+") and not l.startswith("+++"))


def test_touches_only_expected_files(patch_text):
    files = set(re.findall(r"^diff --git a/(\S+) b/", patch_text, re.M))
    assert files == {"bsd/conf/files", "bsd/kern/kern_y35a_sandbox_stub.c", "osfmk/kern/startup.c"}


def test_no_removed_lines(patch_text):
    removed = [l for l in patch_text.splitlines() if l.startswith("-") and not l.startswith("---")]
    assert removed == []


def test_files_entry_optional_config_macf(added):
    assert re.search(r"bsd/kern/kern_y35a_sandbox_stub\.c\s+optional config_macf", added)


def test_policy_named_sandbox(added):
    assert '.mpc_name = "Sandbox"' in added
    assert ".mpo_policy_syscall = y35a_sbx_policy_syscall" in added
    assert "mac_policy_register(&y35a_sbx_conf" in added


def test_calls_allowed_and_default_enosys(added):
    assert "#define Y35A_SBX_CALL_CHECK       0x02" in added
    assert "#define Y35A_SBX_CALL_CHECK_BULK  0x15" in added
    assert "#define Y35A_SBX_BULK_HDR_SIZE    0x38" in added
    assert re.search(r"default:\s*\n\s*return ENOSYS;", added)
    assert "copyout(&allow" in added


def test_skip_if_sandbox_present(added):
    assert "y35a_sbx_policy_present()" in added
    assert 'strcmp(mpc->mpc_name, "Sandbox") == 0' in added


def test_tmark_slots_and_guard(added):
    assert "defined(XNU_Y35A_A53) && XNU_Y35A_A53 && !defined(__ARM_16K_PG__)" in added
    assert "extern vm_offset_t gPanicBase;" in added
    assert "gPanicBase + 0xF000ULL + 8ULL * (v)" in added
    slots = set(re.findall(r"Y35A_SBX_TMARK\((0x[0-9A-Fa-f]+)\)", added))
    assert slots == {"0xEB", "0xEC"}
    assert "0xEA" not in added


def test_first_allow_once(added):
    assert "OSCompareAndSwap(0, 1, &y35a_sbx_first_allow)" in added


def test_startup_callsite_after_initmach(patch_text):
    assert "+extern void y35a_sandbox_stub_init(void);" in patch_text
    assert "+\ty35a_sandbox_stub_init();" in patch_text
    hunk = patch_text.split("osfmk/kern/startup.c", 1)[1]
    assert hunk.index("y35a_phase_a_amfi_init();") < hunk.index("+\ty35a_sandbox_stub_init();")
