"""W25-1: lock the arm_vm_prot_finalize() safety invariant.

XNU-4903 arm_vm_init.c:1048-1056,1189,1225 sets segEXTRADATA from the
TrustCache physical address and ml_static_mfree()s [gPhysBase, segEXTRADATA).
The TrustCache must therefore sit BELOW the kernel load address, otherwise the
running kernel, boot-args, ADT and /dev/md0 are handed to the VM free pool.
"""
import importlib.util
import json
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
_spec = importlib.util.spec_from_file_location(
    'v9pkgtest', ROOT / 'tests' / 'test_y35a_v9_drivers_and_var_md0.py')
_v9 = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(_v9)

MACHO_BASE = 0xfffffff007004000
BLOCK = 0x200000


class TrustCachePreKernelTest(unittest.TestCase):
    VAR_SIZE = 0x800000

    def setUp(self):
        self.tmp = Path(tempfile.mkdtemp(prefix='w25-1-tc-'))
        (self.tmp / 'kernel.macho').write_bytes(_v9.synth_macho(base=MACHO_BASE))
        (self.tmp / 'qcdt.bin').write_bytes(_v9.synth_qcdt())
        # 41 KiB TrustCache, like the real merged static cache.
        (self.tmp / 'tc.bin').write_bytes(b'\x01\x00\x00\x00' + bytes(41 * 1024 - 4))
        var = bytearray(self.VAR_SIZE)
        var[1024:1026] = b'H+'
        (self.tmp / 'var.hfs').write_bytes(bytes(var))

    def tearDown(self):
        shutil.rmtree(self.tmp, ignore_errors=True)

    def pack(self, *args, out='out'):
        r = subprocess.run([sys.executable, '-c', _v9.RUNNER, str(ROOT),
                            '--kernel', str(self.tmp / 'kernel.macho'),
                            '--qcdt', str(self.tmp / 'qcdt.bin'),
                            '--directory', str(self.tmp / out), *args],
                           capture_output=True, text=True)
        self.assertEqual(r.returncode, 0, r.stderr)
        d = self.tmp / out
        return json.loads((d / 'manifest.json').read_text()), d

    @staticmethod
    def boot_args(d):
        return struct.unpack_from('<QQQQ', (d / 'boot-args.bin').read_bytes(), 8)

    def check_common(self, m, d, with_tc=True):
        vbase, pbase, msize, top_ba = self.boot_args(d)
        boot_phys = int(m['boot_args_physical_base'], 16)
        kpa = int(m['kernel_load_physical'], 16)
        self.assertEqual(int(m['kernel_physical_base'], 16), kpa)
        args_pa = int(m['args_physical'], 16)
        tree_pa = int(m['tree_physical'], 16)
        top = int(m['top_of_kernel_data'], 16)
        self.assertEqual(pbase, boot_phys)
        self.assertEqual(top_ba, top)
        self.assertEqual(int(m['boot_args_virtual_base'], 16), vbase)
        self.assertEqual((vbase - pbase) % BLOCK, 0)
        # phystokv(kernel_load_physical) == Mach-O base
        self.assertEqual(vbase + (kpa - pbase), MACHO_BASE)
        self.assertLess(kpa, args_pa)
        self.assertLess(args_pa, tree_pa)
        self.assertLess(tree_pa, top)
        pre_pad = int(m['trustcache_pre_pad'], 16)
        self.assertEqual(kpa - boot_phys, pre_pad)
        entry = (d / 'entry.S').read_text()
        # zero loop spans pre-pad + kernel image before any copies
        zero = entry.index('zero_loop:')
        head = entry[:zero]
        self.assertIn(f' ldr x0,={boot_phys:#x}\n ldr x2,=', head)
        size = int(head.rsplit('ldr x2,=', 1)[1].split('\n', 1)[0], 16)
        # synth Mach-O memory_end == 0x8000 -> zero exactly pre_pad + 0x8000
        self.assertEqual(size, pre_pad + 0x8000)
        self.assertEqual(int(m['kernel_entry_physical'], 16), kpa + 0x1000)
        tcs = [s for s in m['sidecars'] if s['name'] == 'TrustCache']
        if with_tc:
            self.assertEqual(pre_pad, BLOCK)
            tc_pa, tc_size = int(tcs[0]['physical'], 16), tcs[0]['size']
            self.assertLessEqual(boot_phys, tc_pa)
            self.assertLessEqual(tc_pa + tc_size, kpa)
            self.assertEqual(tc_pa, kpa - 0xc000)  # align(41KiB, 16KiB) == 48KiB
            # sidecar copied into the slot only after the zero loop
            copy = f' adr x0,sidecar_0\n ldr x1,={tc_pa:#x}'
            self.assertGreater(entry.index(copy), zero)
            tree = (d / 'board.adt').read_bytes()
            self.assertEqual(tree.count(struct.pack('<QQ', tc_pa, tc_size)), 1)
        else:
            self.assertEqual(pre_pad, 0)
            self.assertEqual(kpa, boot_phys)
            self.assertEqual(vbase, MACHO_BASE)
            self.assertEqual(tcs, [])
        return dict(boot_phys=boot_phys, kpa=kpa, tree_pa=tree_pa, top=top)

    def test_prekernel_trustcache_emmc(self):
        m, d = self.pack('--emmc-hfs-root', 'disk0s33', '--trust-cache', str(self.tmp / 'tc.bin'))
        self.check_common(m, d)

    def test_prekernel_trustcache_with_var_ramdisk(self):
        m, d = self.pack('--emmc-hfs-root', 'disk0s33', '--var-ramdisk', str(self.tmp / 'var.hfs'),
                         '--trust-cache', str(self.tmp / 'tc.bin'))
        v = self.check_common(m, d)
        pa, size = int(m['var_ramdisk']['physical'], 16), m['var_ramdisk']['size']
        self.assertLess(v['tree_pa'], pa)
        self.assertLessEqual(pa + size, v['top'])
        self.assertEqual(v['top'], pa + size)

    def test_segments_copied_relative_to_kernel_load(self):
        m, d = self.pack('--emmc-hfs-root', 'disk0s33', '--trust-cache', str(self.tmp / 'tc.bin'))
        kpa = int(m['kernel_load_physical'], 16)
        entry = (d / 'entry.S').read_text()
        # synth __TEXT at macho base -> destination == kernel_load_physical
        self.assertIn(f' .quad 0, {kpa}, ', entry)

    def test_no_trustcache_layout_unchanged(self):
        m, d = self.pack()
        self.check_common(m, d, with_tc=False)
        # Byte-identical to the pre-W25-1 packager when no TrustCache is given.
        old = subprocess.run(['git', '-C', str(ROOT), 'show', 'HEAD:scripts/y35a/package_native.py'],
                             capture_output=True, text=True)
        if old.returncode != 0:
            self.skipTest('git HEAD unavailable')
        legacy = self.tmp / 'legacy'
        shutil.copytree(ROOT / 'scripts', legacy / 'scripts')
        (legacy / 'scripts' / 'y35a' / 'package_native.py').write_text(old.stdout)
        r = subprocess.run([sys.executable, '-c', _v9.RUNNER, str(legacy),
                            '--kernel', str(self.tmp / 'kernel.macho'),
                            '--qcdt', str(self.tmp / 'qcdt.bin'),
                            '--directory', str(self.tmp / 'old')], capture_output=True, text=True)
        self.assertEqual(r.returncode, 0, r.stderr)
        om = json.loads((self.tmp / 'old' / 'manifest.json').read_text())
        for k in ('kernel_physical_base', 'kernel_entry_physical', 'args_physical',
                  'tree_physical', 'top_of_kernel_data'):
            self.assertEqual(m[k], om[k], k)
        self.assertEqual(self.boot_args(d), self.boot_args(self.tmp / 'old'))
        self.assertEqual((d / 'entry.S').read_text(), (self.tmp / 'old' / 'entry.S').read_text())


if __name__ == '__main__':
    unittest.main()
