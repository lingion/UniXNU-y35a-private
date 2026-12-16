"""Unit tests for scripts/build-libpthread-kernel-330.py (exp47, no toolchain needed)."""
import importlib.util
import struct
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
_spec = importlib.util.spec_from_file_location(
    "blk330", ROOT / "scripts/build-libpthread-kernel-330.py")
blk = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(blk)


def _macho(cmds):
    body = b"".join(cmds)
    header = struct.pack("<8I", 0xFEEDFACF, 0x0100000C, 0, 1, len(cmds), len(body), 0, 0)
    return header + body


class Build330Tests(unittest.TestCase):
    def test_pins(self):
        self.assertEqual(blk.REVISION, "b4b8795e1d4030f45efe04947773b265240ce03c")
        self.assertEqual(blk.PREFIX, "pthread330_")
        self.assertEqual(blk.KEEP_SYMBOLS, {"_pthread_start"})
        self.assertEqual(blk.SOURCES, ("kern_init.c", "kern_support.c", "kern_synch.c"))

    def test_compile_flags(self):
        cmd = blk.compile_command("clang", Path("a.c"), Path("a.o"), sysroot=None,
                                  includes=[Path("/x/EXPORT_HDRS/bsd")])
        for flag in ("-mkernel", "-ffreestanding", "arm64-apple-ios12.0", "-DKERNEL=1",
                     "-DKERNEL_PRIVATE=1", "-DPRIVATE=1",
                     "-D__PTHREAD_EXPOSE_INTERNALS__=1", "/x/EXPORT_HDRS/bsd"):
            self.assertIn(flag, cmd)
        self.assertNotIn("-DXNU_KERNEL_PRIVATE=1", cmd)
        self.assertNotIn("-nostdinc", cmd)

    def test_include_dirs_include_overlay_and_external_headers(self):
        dirs = blk.include_dirs(Path("/p"), Path("/e"), Path("/x"), Path("/f"), Path("/o"))
        self.assertIn(Path("/x/EXTERNAL_HEADERS"), dirs)
        self.assertIn(Path("/f/usr/include"), dirs)
        self.assertIn(Path("/o/usr/include"), dirs)
        self.assertIn(Path("/e/bsd/sys"), dirs)
        self.assertIn(Path("/p/pthread"), dirs)
        self.assertIn(Path("/p/private"), dirs)
        self.assertLess(dirs.index(Path("/e/bsd")), dirs.index(Path("/p/private")))
        self.assertLess(dirs.index(Path("/x/bsd")), dirs.index(Path("/f/usr/local/include")))

    def test_namespace_keeps_pthread_start(self):
        text = blk.namespace_header({"_pthread_start", "_pthread_kern", "_workq_x"})
        self.assertIn("#define pthread_kern pthread330_pthread_kern", text)
        self.assertIn("#define workq_x pthread330_workq_x", text)
        self.assertNotIn("define pthread_start ", text)

    def test_isolation_ok(self):
        self.assertEqual(blk.check_isolation(
            {"_pthread_start", "_pthread330_pthread_kern"}, {"_kalloc"}), [])

    def test_isolation_detects_escape_and_collision(self):
        errs = blk.check_isolation({"_pthread_start", "_pthread_kern"},
                                   {"_pthread330_missing"})
        self.assertTrue(any("escaped" in e for e in errs))
        self.assertTrue(any("collision" in e for e in errs))
        errs = blk.check_isolation({"_pthread330_a"}, {"_a"})
        self.assertTrue(any("_pthread_start" in e for e in errs))
        self.assertTrue(any("unrenamed" in e for e in errs))

    def test_deployment_ios12(self):
        lc = struct.pack("<6I", 0x32, 24, 2, 0x000C0000, 0x000C0000, 0)
        self.assertEqual(blk.deployment(_macho([lc])), (2, blk.EXPECTED_MINOS))
        with self.assertRaises(ValueError):
            blk.deployment(b"\0" * 40)


if __name__ == "__main__":
    unittest.main()


def test_mach_vm_kpi_bound_to_external():
    cmd = blk.compile_command("clang", Path("a.c"), Path("a.o"), sysroot=None, includes=[])
    assert "-Dmach_vm_allocate=mach_vm_allocate_external" in cmd
    assert "-Dmach_vm_map=mach_vm_map_external" in cmd
