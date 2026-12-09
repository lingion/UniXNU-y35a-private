"""Contract: no inline-asm template may contain ';' on Apple Mach-O ARM64.

The Apple assembler treats ';' inside an __asm__ template string as a
line-comment start, silently dropping every instruction after it (exp-27
LESSONS precedent: `mrs cntpct_el0` was swallowed). This test composes the
in-tree ArmCpu translation unit from the ordered XNU patch chain and asserts
the final source carries zero semicolon templates, and that the external
SGI-probe patch's added lines are likewise clean.

Runnable without submodules or an XNU checkout: patch 30 is a whole-file add,
so its '+' payload reconstructs iokit/Kernel/ArmCpu.cpp; patches 31-33 are
applied on top with `git apply --include` scoping.
"""
import re
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]

# A semicolon inside the template string (first quoted argument) of an
# __asm__ volatile statement. Semicolons in C code outside the string are fine.
ASM_SEMICOLON = re.compile(r'__asm__\s+volatile\s*\(\s*"[^"]*;[^"]*"')

ARMCPU_CHAIN = [
    "patches/xnu/native-y35a-armcpu-gic-v1.patch",
    "patches/xnu/native-y35a-armcpu-init-probe-v1.patch",
    "patches/xnu/native-y35a-armcpu-exp27-irq-probe-v1.patch",
    "patches/xnu/native-y35a-armcpu-gicv2-phys-timer-v1.patch",
]
SCOPE = ["--include=iokit/Kernel/ArmCpu.cpp", "--include=iokit/Kernel/GicV2.h"]


def compose_armcpu(patch_overrides=None):
    """Return composed ArmCpu.cpp text. patch_overrides maps relpath->bytes."""
    overrides = patch_overrides or {}
    with tempfile.TemporaryDirectory(prefix="asm-semicolon-contract-") as tmp:
        repo = Path(tmp)
        subprocess.run(["git", "init", "-q", str(repo)], check=True)
        for rel in ARMCPU_CHAIN:
            data = overrides.get(rel)
            if data is None:
                pp = ROOT / rel
            else:
                pp = repo / "override.patch"
                pp.write_bytes(data)
            result = subprocess.run(
                ["git", "-C", str(repo), "apply", *SCOPE, str(pp)],
                capture_output=True, text=True)
            if result.returncode:
                raise AssertionError(f"chain apply failed at {rel}: {result.stderr}")
        return (repo / "iokit/Kernel/ArmCpu.cpp").read_text()


class AsmSemicolonContract(unittest.TestCase):
    def test_composed_in_tree_armcpu_has_no_semicolon_templates(self):
        source = compose_armcpu()
        hits = [(i, l.strip()) for i, l in enumerate(source.split("\n"), 1)
                if ASM_SEMICOLON.search(l)]
        self.assertEqual(hits, [], f"semicolon asm survives in composed ArmCpu.cpp: {hits}")

    def test_external_sgi_probe_added_lines_have_no_semicolon_templates(self):
        patch = (ROOT / "patches/arm-driver-4903/0004-armcpu-sgi-probe-constraints.patch").read_text()
        added = [l[1:] for l in patch.split("\n") if l.startswith("+")]
        hits = [l.strip() for l in added if ASM_SEMICOLON.search(l)]
        self.assertEqual(hits, [], f"0004 adds semicolon asm: {hits}")

    def test_red_control_old_patch_chain_is_detected(self):
        """Negative control: the pre-fix patch 30 must trip the detector."""
        old = subprocess.run(
            ["git", "-C", str(ROOT), "show",
             "840b6a6:patches/xnu/native-y35a-armcpu-gic-v1.patch"],
            capture_output=True, text=True)
        if old.returncode:
            self.skipTest("historical pre-fix revision unavailable")
        # The old whole-file add carries semicolon templates directly.
        added = [l[1:] for l in old.stdout.split("\n") if l.startswith("+")]
        hits = [l for l in added if ASM_SEMICOLON.search(l)]
        self.assertGreaterEqual(len(hits), 14,
                                "red control lost: pre-fix patch should carry >=14 semicolon asm lines")


if __name__ == "__main__":
    unittest.main()