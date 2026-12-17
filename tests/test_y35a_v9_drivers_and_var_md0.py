#!/usr/bin/env python3
"""r208-ios12-bringup-v9: built-in driver personalities (order 59) + /dev/md0 -> /private/var (order 60).

Covers:
  * v9 manifest: 61 patches 0..60, v8 prefix byte-identical, sha256 pins,
    provenance link and hash, storage/input/display/keystore pins unchanged
  * sequential `git apply` of v9 0..60 on xnu 494ffe1c (env Y35A_XNU_SRC; skipped when absent)
  * OSUnserialize-syntax parse of gIOKernelConfigTables for all 13 IOClass entries
    (driver defines on) and for the reduced set (driver defines off)
  * host C syntax check and behaviour check of the order-60 mount helper with stubs
  * TMARK slot 0xF7 (0xF7B8) unused by orders 0..59 and owned by order 60
  * package_native.py --emmc-hfs-root disk0s33 --var-ramdisk: placement window,
    entry.S copy row, ADT /chosen/memory-map/RAMDisk, manifest and rejections
"""
import hashlib
import json
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import textwrap
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
V8 = ROOT / 'ci/native-build-manifest.r208-ios12-bringup-v8.json'
V9 = ROOT / 'ci/native-build-manifest.r208-ios12-bringup-v9.json'
PROV9 = ROOT / 'ci/native-source-provenance.r208-ios12-bringup-v9.json'
P59 = ROOT / 'patches/xnu/native-y35a-ios12-driver-personalities-v1.patch'
P60 = ROOT / 'patches/xnu/native-y35a-var-md0-mount-v1.patch'
XNU_BASE = '494ffe1c29d37ca720c37328feb83069c9641b67'
GUARD = '#if defined(XNU_Y35A_A53) && XNU_Y35A_A53 && !defined(__ARM_16K_PG__)'


def sha(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def patches(manifest):
    return sorted(json.loads(manifest.read_text())['patches'], key=lambda p: p['order'])


class ManifestTest(unittest.TestCase):
    def test_v9_extends_v8_by_two(self):
        v8, v9 = patches(V8), patches(V9)
        self.assertEqual([p['order'] for p in v9], list(range(61)))
        self.assertEqual(v9[:59], v8)
        self.assertEqual(v9[59]['path'], 'patches/xnu/native-y35a-ios12-driver-personalities-v1.patch')
        self.assertEqual(v9[60]['path'], 'patches/xnu/native-y35a-var-md0-mount-v1.patch')
        for p in v9:
            self.assertEqual(sha(ROOT / p['path']), p['sha256'], p['path'])

    def test_pins_and_provenance(self):
        m8, m9 = json.loads(V8.read_text()), json.loads(V9.read_text())
        self.assertEqual(m9['source_provenance'], 'ci/native-source-provenance.r208-ios12-bringup-v9.json')
        self.assertEqual(m9['source_provenance_sha256'], sha(PROV9))
        for key in ('driver_artifact', 'input_driver_artifact', 'display_driver_artifact',
                    'keystore_driver_artifact', 'build', 'source_ref', 'external_driver_patches'):
            self.assertEqual(m9[key], m8[key], key)
        self.assertEqual(m9['driver_artifact']['run_id'], 49955293567)
        b = m9['m7_bringup']
        self.assertEqual((b['name'], b['base'], b['patch_count']),
                         ('r208-ios12-bringup-v9', 'r208-ios12-bringup-v8', 61))
        self.assertEqual(b['driver_pins'], m8['m7_bringup']['driver_pins'])
        self.assertEqual(b['var_md0_mount']['default'], 0)
        prov = json.loads(PROV9.read_text())
        self.assertEqual(sorted(prov['patches'], key=lambda p: p['order']), patches(V9))


def added_files(patch):
    return sorted(re.findall(r'^diff --git a/(\S+)', patch.read_text(), re.M))


class PatchShapeTest(unittest.TestCase):
    def test_patch59_only_touches_config_tables(self):
        self.assertEqual(added_files(P59), ['iokit/KernelConfigTables.cpp'])
        text = P59.read_text()
        for guard in ('#if defined(XNU_NATIVE_TOUCH) && XNU_NATIVE_TOUCH',
                      '#if defined(XNU_NATIVE_DISPLAY) && XNU_NATIVE_DISPLAY',
                      '#if defined(XNU_NATIVE_KEYSTORE) && XNU_NATIVE_KEYSTORE'):
            self.assertIn('+' + guard, text)
        self.assertNotIn('XNU_NATIVE_IOSURFACE', text)
        self.assertEqual(len([l for l in text.splitlines() if l.startswith('-') and not l.startswith('---')]), 0)

    def test_arm_driver_personality_patches_untouched(self):
        for name in ('0007-qcom-touch-personality.patch', '0008-qcom-display-personality.patch',
                     '0009-qcom-iosurface-personality.patch', '0010-qcom-keystore-personality.patch'):
            r = subprocess.run(['git', '-C', str(ROOT), 'diff', '--quiet', 'HEAD', '--',
                                f'patches/arm-driver-4903/{name}'])
            self.assertEqual(r.returncode, 0, name)

    def test_patch60_shape(self):
        self.assertEqual(added_files(P60), ['bsd/kern/bsd_init.c', 'bsd/kern/kern_exec.c'])
        text = P60.read_text()
        ifs = [l for l in text.splitlines() if l.startswith('+#if')]
        self.assertTrue(ifs)
        for line in ifs:
            self.assertEqual(line[1:], GUARD)
        self.assertIn('PE_parse_boot_argn("y35a_var_md", &enabled, sizeof(enabled))', text)
        self.assertIn('uint32_t enabled = 0;', text)
        self.assertIn('.flags = MNT_NOSUID | MNT_NODEV,', text)
        self.assertNotIn('MNT_RDONLY', text)
        self.assertIn('printf("y35a: var_md0 mount /dev/md0 -> /private/var rc=%d\\n", error);', text)
        self.assertIn('"/dev/md0"', text)
        self.assertIn('"/private/var"', text)
        self.assertIn('"hfs"', text)
        self.assertNotIn('panic(', ''.join(l for l in text.splitlines() if l.startswith('+')))
        call = text.index('+\tnative_y35a_mount_var_md0(p);')
        self.assertLess(call, text.index(' \tload_init_program(p);', call))


@unittest.skipUnless(os.environ.get('Y35A_XNU_SRC'), 'set Y35A_XNU_SRC to an xnu repo containing ' + XNU_BASE)
class SequentialApplyTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.mkdtemp(prefix='w21-1-apply-')
        cls.tree = Path(cls.tmp) / 'xnu'
        subprocess.run(['git', 'clone', '-q', '--shared', '--no-checkout', os.environ['Y35A_XNU_SRC'],
                        str(cls.tree)], check=True)
        subprocess.run(['git', '-C', str(cls.tree), 'checkout', '-q', XNU_BASE], check=True)
        cls.results = []
        for p in patches(V9):
            r = subprocess.run(['git', '-C', str(cls.tree), 'apply', '--whitespace=nowarn', str(ROOT / p['path'])],
                               capture_output=True, text=True)
            cls.results.append((p['order'], p['path'], r.returncode, r.stderr))
            if r.returncode:
                break

    @classmethod
    def tearDownClass(cls):
        shutil.rmtree(cls.tmp, ignore_errors=True)

    def test_0_to_60_apply(self):
        self.assertEqual([o for o, _, rc, _ in self.results if rc == 0], list(range(61)),
                         [r for r in self.results if r[2]])

    def test_config_tables_parse_with_drivers_on(self):
        src = (self.tree / 'iokit/KernelConfigTables.cpp').read_text()
        on = {d: 1 for d in ('XNU_NATIVE_SDCC', 'XNU_NATIVE_SDCARD', 'XNU_NATIVE_TOUCH',
                             'XNU_NATIVE_DISPLAY', 'XNU_NATIVE_KEYSTORE')}
        classes = [d['IOClass'] for d in parse_osunserialize(config_table_string(src, on))]
        self.assertEqual(classes, ['ArmCpu', 'ArmDTPlatform', 'NativeSdcard', 'NativeSdcc',
                                   'IOBlockStorageDriver', 'IOGUIDPartitionScheme', 'IOMediaBSDClient',
                                   'NativeQupI2c', 'NativeHidDigitizer', 'NativeDisplay',
                                   'QcomIOSurfaceRoot', 'AppleKeyStore', 'IOPanicPlatform'])
        tables = {d['IOClass']: d for d in parse_osunserialize(config_table_string(src, on))}
        self.assertEqual(tables['NativeQupI2c'], {'IOClass': 'NativeQupI2c', 'IOProviderClass': 'IOPlatformDevice',
                                                  'IONameMatch': 'qcom,i2c-msm-v2', 'IOProbeScore': 1000})
        self.assertEqual(tables['NativeHidDigitizer']['IOProviderClass'], 'NativeQupI2c')
        self.assertEqual(tables['QcomIOSurfaceRoot']['IOMatchCategory'], 'IOCoreSurfaceRoot')
        self.assertEqual(tables['NativeDisplay']['IOMatchCategory'], 'NativeDisplay')
        self.assertEqual(tables['AppleKeyStore']['IOMatchCategory'], 'AppleKeyStore')
        for name in ('NativeDisplay', 'QcomIOSurfaceRoot', 'AppleKeyStore'):
            self.assertEqual(tables[name]['IOProviderClass'], 'IOResources')
            self.assertEqual(tables[name]['IOProbeScore'], 1000)

    def test_config_tables_parse_with_drivers_off(self):
        src = (self.tree / 'iokit/KernelConfigTables.cpp').read_text()
        classes = [d['IOClass'] for d in parse_osunserialize(config_table_string(src, {}))]
        self.assertEqual(classes, ['ArmCpu', 'ArmDTPlatform', 'IOPanicPlatform'])

    def test_iosurface_follows_display_define(self):
        src = (self.tree / 'iokit/KernelConfigTables.cpp').read_text()
        classes = [d['IOClass'] for d in parse_osunserialize(
            config_table_string(src, {'XNU_NATIVE_DISPLAY': 1, 'XNU_NATIVE_IOSURFACE': 0}))]
        self.assertIn('QcomIOSurfaceRoot', classes)

    @unittest.skipUnless(shutil.which('cc'), 'host C compiler required')
    def test_hfs_mount_args_kernel_layout(self):
        hdr = (self.tree / 'bsd/hfs/hfs_mount.h').read_text()
        body = hdr.split('struct hfs_mount_args {', 1)[1].split('};', 1)[0]
        fields = re.findall(r'\b(\w+)\s*;', body)
        self.assertEqual(fields, ['fspec', 'hfs_uid', 'hfs_gid', 'hfs_mask', 'hfs_encoding', 'hfs_timezone',
                                  'flags', 'journal_tbuffer_size', 'journal_flags', 'journal_disable'])
        self.assertIn('#ifndef KERNEL\n\tchar\t*fspec;', hdr)


def config_table_string(src, defines):
    """Preprocess the gIOKernelConfigTables initializer and join its literals."""
    body = src.split('const char * gIOKernelConfigTables =', 1)[1].split(';\n\n', 1)[0] + ';'
    out, stack = [], []

    def defined(name):
        return bool(defines.get(name, 0))

    def evaluate(expr):
        expr = re.sub(r'defined\((\w+)\)', lambda m: '1' if m.group(1) in defines else '0', expr)
        expr = re.sub(r'\b(XNU_\w+)\b', lambda m: str(int(defined(m.group(1)))), expr)
        expr = expr.replace('&&', ' and ').replace('||', ' or ').replace('!', ' not ')
        return bool(eval(expr, {}, {}))

    for line in body.splitlines():
        s = line.strip()
        if s.startswith('#if '):
            stack.append(evaluate(s[4:]))
        elif s.startswith('#endif'):
            stack.pop()
        elif s.startswith('#'):
            raise AssertionError(f'unexpected directive {s}')
        elif all(stack):
            out.append(line)
    assert not stack
    text = re.sub(r'/\*.*?\*/', '', '\n'.join(out), flags=re.S)
    return ''.join(re.findall(r'"((?:[^"\\]|\\.)*)"', text))


def parse_osunserialize(text):
    """Strict parser for the OSUnserialize subset used by gIOKernelConfigTables."""
    tokens = re.findall(r"'[^']*'|<[0-9a-fA-F]*>|\.true\.|\.false\.|[(){},;=]|[A-Za-z0-9_.:,\-]+", text)
    assert ''.join(tokens).replace(' ', '') == re.sub(r'\s+', '', text), 'untokenizable input'
    pos = 0

    def take(expected=None):
        nonlocal pos
        tok = tokens[pos]
        pos += 1
        if expected is not None and tok != expected:
            raise AssertionError(f'expected {expected!r}, got {tok!r} at token {pos - 1}')
        return tok

    def value():
        tok = tokens[pos]
        if tok == '{':
            return dictionary()
        if tok == '(':
            return array()
        take()
        if tok.startswith("'"):
            return tok[1:-1]
        if tok in ('.true.', '.false.'):
            return tok == '.true.'
        if tok.startswith('<'):
            return bytes.fromhex(tok[1:-1])
        m = re.fullmatch(r'(\d+):(8|16|32|64)', tok)
        if m:
            return int(m.group(1))
        if re.fullmatch(r'[A-Za-z_][A-Za-z0-9_.\-]*', tok):
            return tok
        raise AssertionError(f'bad scalar {tok!r}')

    def dictionary():
        take('{')
        d = {}
        while tokens[pos] != '}':
            key = value()
            assert isinstance(key, str), key
            take('=')
            assert key not in d, f'duplicate key {key}'
            d[key] = value()
            take(';')
        take('}')
        return d

    def array():
        take('(')
        items = []
        while tokens[pos] != ')':
            items.append(value())
            if tokens[pos] == ',':
                take(',')
                assert tokens[pos] != ')', 'trailing comma'
        take(')')
        return items

    result = array()
    assert pos == len(tokens), 'trailing tokens'
    for item in result:
        assert isinstance(item, dict) and 'IOClass' in item and 'IOProviderClass' in item, item
    return result


def patch60_function():
    text = P60.read_text()
    hunk = text.split('diff --git a/bsd/kern/kern_exec.c', 1)[1]
    added = [l[1:] for l in hunk.splitlines() if l.startswith('+') and not l.startswith('+++')]
    return '\n'.join(added) + '\n'


C_STUBS = r'''
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <errno.h>
#include <sys/types.h>
#define XNU_Y35A_A53 1
typedef uint64_t user_addr_t; typedef uint64_t user64_addr_t; typedef uint32_t user32_addr_t;
typedef struct proc { int is64; } *proc_t;
typedef void *vm_map_t; typedef uint64_t mach_vm_offset_t; typedef int kern_return_t;
#define KERN_SUCCESS 0
#define VM_FLAGS_ANYWHERE 1
#define VM_KERN_MEMORY_NONE 0
#define VNOVAL (-1)
#define MNT_RDONLY 0x1
#define MNT_NOSUID 0x8
#define MNT_NODEV 0x10
#undef bzero
#define bzero(p, n) memset((p), 0, (n))
struct timezone_k { int tz_minuteswest; int tz_dsttime; };
struct hfs_mount_args { uid_t hfs_uid; gid_t hfs_gid; mode_t hfs_mask; uint32_t hfs_encoding;
    struct timezone_k hfs_timezone; int flags; int journal_tbuffer_size; int journal_flags; int journal_disable; };
struct mount_args { user_addr_t type; user_addr_t path; int flags; user_addr_t data; };
static uint64_t panic_page[0x2000];
static uintptr_t gPanicBase;
static unsigned char user_page[4096];
static uint64_t user_base = 0x10000000ULL;  /* below 4 GiB so the ILP32 pointer form round-trips */
static int arg_present, arg_value, fail_alloc, mount_errno, mount_calls, last_flags;
static char got_type[16], got_path[32], got_spec[32];
static struct hfs_mount_args got_args;
static uint64_t got_ptr;
static int PE_parse_boot_argn(const char *name, void *out, int size) {
    if (strcmp(name, "y35a_var_md") || !arg_present) return 0;
    if (size != 4) abort();
    memcpy(out, &arg_value, 4); return 1; }
static vm_map_t current_map(void) { return (vm_map_t)1; }
static unsigned vm_map_page_size(vm_map_t m) { (void)m; return 4096; }
static kern_return_t mach_vm_allocate_kernel(vm_map_t m, mach_vm_offset_t *a, unsigned s, int f, int t) {
    (void)m; (void)s; (void)f; (void)t; if (fail_alloc) return 3; *a = user_base; return KERN_SUCCESS; }
static int mach_vm_deallocate(vm_map_t m, mach_vm_offset_t a, unsigned s) { (void)m; (void)a; (void)s; return 0; }
static int proc_is64bit(proc_t p) { return p->is64; }
static int copyout(const void *src, user_addr_t dst, size_t n) {
    if (dst < user_base || dst + n > user_base + sizeof(user_page)) return EFAULT;
    memcpy(user_page + (dst - user_base), src, n); return 0; }
static int mount(proc_t p, struct mount_args *a, int32_t *r) {
    (void)r; mount_calls++; last_flags = a->flags;
    strcpy(got_type, (char *)user_page + (a->type - user_base));
    strcpy(got_path, (char *)user_page + (a->path - user_base));
    size_t off = a->data - user_base; size_t plen = p->is64 ? 8 : 4;
    got_ptr = 0; memcpy(&got_ptr, user_page + off, plen);
    strcpy(got_spec, (char *)user_page + (got_ptr - user_base));
    memcpy(&got_args, user_page + off + plen, sizeof(got_args));
    return mount_errno; }
'''

C_MAIN = r'''
static uint64_t slot(void) { return panic_page[0xF000 / 8 + 0xF7]; }
int main(void) {
    struct proc p64 = {1}, p32 = {0};
    gPanicBase = (uintptr_t)panic_page;
    if ((uintptr_t)&panic_page[0xF000 / 8 + 0xF7] - gPanicBase != 0xF7B8) return 10;
    /* default: absent and zero boot-arg are exact no-ops */
    native_y35a_mount_var_md0(&p64);
    arg_present = 1; arg_value = 0; native_y35a_mount_var_md0(&p64);
    if (mount_calls || slot()) return 11;
    /* success, LP64 */
    arg_value = 1; native_y35a_mount_var_md0(&p64);
    if (mount_calls != 1 || slot() != 0x02) return 12;
    if (strcmp(got_type, "hfs") || strcmp(got_path, "/private/var") || strcmp(got_spec, "/dev/md0")) return 13;
    if (last_flags != (MNT_NOSUID | MNT_NODEV) || (last_flags & MNT_RDONLY)) return 14;
    if (got_args.hfs_uid != (uid_t)VNOVAL || got_args.hfs_gid != (gid_t)VNOVAL ||
        got_args.hfs_mask != (mode_t)VNOVAL || got_args.hfs_encoding || got_args.flags ||
        got_args.journal_disable) return 15;
    /* success, ILP32 caller: 4-byte device pointer */
    native_y35a_mount_var_md0(&p32);
    if (mount_calls != 2 || slot() != 0x02 || strcmp(got_spec, "/dev/md0")) return 16;
    /* mount error is recorded and returned to the caller (non-fatal) */
    mount_errno = ENOENT; native_y35a_mount_var_md0(&p64);
    if (slot() != (0xE0 | ENOENT)) return 17;
    mount_errno = 0x1FF; native_y35a_mount_var_md0(&p64);
    if (slot() != 0xFF) return 18;
    mount_errno = 0; fail_alloc = 1; native_y35a_mount_var_md0(&p64);
    if (slot() != (0xE0 | ENOMEM)) return 19;
    puts("ok"); return 0;
}
'''


@unittest.skipUnless(shutil.which('cc'), 'host C compiler required')
class Patch60CTest(unittest.TestCase):
    def build(self, tmp):
        func = patch60_function().replace('#include <hfs/hfs_mount.h>', '')
        func = func.replace('#endif\n\n#if defined(XNU_Y35A_A53)', '#if defined(XNU_Y35A_A53)', 1)
        # Host may not be arm64: keep the barrier statement, drop its mnemonic.
        self.assertEqual(func.count('__asm__ volatile("dsb sy" ::: "memory");'), 1)
        func = func.replace('__asm__ volatile("dsb sy" ::: "memory");', '__asm__ volatile("" ::: "memory");')
        src = C_STUBS + func + C_MAIN
        path = Path(tmp) / 'p60.c'
        path.write_text(src)
        return path

    def test_syntax_and_behaviour(self):
        with tempfile.TemporaryDirectory(prefix='w21-1-c-') as tmp:
            src = self.build(tmp)
            exe = Path(tmp) / 'p60'
            r = subprocess.run(['cc', '-std=c11', '-Wall', '-Wextra', '-Werror', '-Wno-unused-function',
                                '-o', str(exe), str(src)], capture_output=True, text=True)
            self.assertEqual(r.returncode, 0, r.stderr)
            r = subprocess.run([str(exe)], capture_output=True, text=True)
            self.assertEqual((r.returncode, r.stdout.strip().splitlines()[-1]), (0, 'ok'), r.stdout + r.stderr)
            self.assertIn('y35a: var_md0 mount /dev/md0 -> /private/var rc=0\n', r.stdout)
            self.assertIn('y35a: var_md0 mount /dev/md0 -> /private/var rc=2\n', r.stdout)


class TmarkCollisionTest(unittest.TestCase):
    SLOT_USE = re.compile(r'\b[A-Z0-9_]*(?:MARK|SLOT|STORE|REC)[A-Z0-9_]*\(\s*(0x[0-9A-Fa-f]+|\d+)\b')

    def test_0xf7_unused_by_orders_0_to_59(self):
        hits = []
        for p in patches(V9)[:60]:
            for n, line in enumerate((ROOT / p['path']).read_text(errors='replace').splitlines(), 1):
                if not line.startswith('+'):
                    continue
                for m in self.SLOT_USE.finditer(line):
                    if int(m.group(1), 0) == 0xF7:
                        hits.append(f"{p['path']}:{n}: {line.strip()}")
                if re.search(r'0x0*F7B8\b|8ULL \* 0xF7(ULL)?\b|8 \* 0xF7\b', line, re.I):
                    hits.append(f"{p['path']}:{n}: {line.strip()}")
        self.assertEqual(hits, [])

    def test_patch60_owns_0xf7(self):
        text = P60.read_text()
        self.assertIn('gPanicBase + 0xF000ULL + 8ULL * 0xF7ULL', text)
        self.assertIn('Y35A_VAR_MD_SLOT(0x01);', text)
        self.assertIn('Y35A_VAR_MD_SLOT(0x02);', text)
        self.assertIn('Y35A_VAR_MD_SLOT(0xE0ULL | (uint64_t)(error & 0xFF));', text)
        self.assertEqual(0xF000 + 8 * 0xF7, 0xF7B8)


RUNNER = textwrap.dedent('''
    import sys, importlib.util
    sys.path.insert(0, sys.argv[1] + '/scripts/y35a')
    spec = importlib.util.spec_from_file_location('pkg', sys.argv[1] + '/scripts/y35a/package_native.py')
    pkg = importlib.util.module_from_spec(spec); spec.loader.exec_module(pkg)
    def fake_assemble(source, directory, compiler, objcopy):
        (directory / 'entry.S').write_text(source)
        blob = bytearray(4096)
        blob[56:60] = b'ARMd'
        (directory / 'entry.bin').write_bytes(bytes(blob))
        return (directory / 'entry.bin').read_bytes()
    pkg.assemble_entry = fake_assemble
    sys.argv = ['package_native.py'] + sys.argv[2:]
    pkg.main()
''')


def synth_macho(base=0xfffffff007004000, size=0x8000):
    seg = struct.pack('<II16sQQQQIIII', 0x19, 72, b'__TEXT', base, size, 0, size, 5, 5, 0, 0)
    thread = bytearray(288)
    struct.pack_into('<IIII', thread, 0, 5, 288, 6, 68)
    struct.pack_into('<Q', thread, 272, base + 0x1000)
    cmds = seg + bytes(thread)
    hdr = struct.pack('<8I', 0xfeedfacf, 0x100000c, 0, 2, 2, len(cmds), 0, 0)
    img = bytearray(size)
    img[:len(hdr) + len(cmds)] = hdr + cmds
    return bytes(img)


def synth_qcdt(fdt_size=4096):
    fdt = bytearray(fdt_size)
    fdt[:4] = b'\xd0\x0d\xfe\xed'
    struct.pack_into('>I', fdt, 4, fdt_size)
    table = bytearray(2048 + fdt_size)
    struct.pack_into('<III', table, 0, 0x54444351, 3, 1)
    struct.pack_into('<10I', table, 12, 206, 8, 23, 0, 0, 0, 0, 0, 2048, fdt_size)
    table[2048:2048 + fdt_size] = fdt
    return bytes(table)


class VarRamdiskPackagerTest(unittest.TestCase):
    VAR_SIZE = 0x800000

    def setUp(self):
        self.tmp = Path(tempfile.mkdtemp(prefix='w21-1-pkg-'))
        (self.tmp / 'kernel.macho').write_bytes(synth_macho())
        (self.tmp / 'qcdt.bin').write_bytes(synth_qcdt())
        (self.tmp / 'tc.bin').write_bytes(b'\x01\x00\x00\x00' + bytes(60))
        (self.tmp / 'rd.bin').write_bytes(b'H+' + bytes(8190))
        var = bytearray(self.VAR_SIZE)
        var[1024:1026] = b'H+'
        var[-8:] = b'VAREND!!'
        (self.tmp / 'var.hfs').write_bytes(bytes(var))

    def tearDown(self):
        shutil.rmtree(self.tmp, ignore_errors=True)

    def pack(self, *args, out='out'):
        r = subprocess.run([sys.executable, '-c', RUNNER, str(ROOT), '--kernel', str(self.tmp / 'kernel.macho'),
                            '--qcdt', str(self.tmp / 'qcdt.bin'), '--directory', str(self.tmp / out), *args],
                           capture_output=True, text=True)
        manifest = self.tmp / out / 'manifest.json'
        return r, (json.loads(manifest.read_text()) if manifest.exists() else None)

    def test_var_ramdisk_layout(self):
        tc = ['--trust-cache', str(self.tmp / 'tc.bin')]
        r, m = self.pack('--emmc-hfs-root', 'disk0s33', '--var-ramdisk', str(self.tmp / 'var.hfs'), *tc,
                         '--extra-boot-args', 'y35a_var_md=1 y35a_con_ring=1')
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertEqual(m['boot_arguments'], '-v serial=3 cpus=1 debug=0x8 rd=disk0s33 y35a_var_md=1 y35a_con_ring=1')
        self.assertEqual(m['root_selection']['selector'], 'rd=disk0s33')
        base = int(m['memory_range']['base'], 16)
        end = int(m['memory_range']['end'], 16)
        top = int(m['top_of_kernel_data'], 16)
        vr = m['var_ramdisk']
        pa, size = int(vr['physical'], 16), vr['size']
        self.assertEqual(size, self.VAR_SIZE)
        self.assertEqual(pa % 0x4000, 0)
        self.assertEqual(top % 0x4000, 0)
        # XNU arm_vm_init only reserves [gPhysBase, topOfKernelData): the
        # RAMDisk must sit inside it, with >=64 MiB of free RAM above top.
        self.assertGreaterEqual(pa, base)
        self.assertLessEqual(pa + size, top)
        self.assertLessEqual(top + 0x4000000, end)
        self.assertGreater(pa, int(m['tree_physical'], 16))
        self.assertEqual(vr['sha256'], sha(self.tmp / 'var.hfs'))
        self.assertEqual((vr['bsd_device'], vr['mountpoint'], vr['filesystem']), ('/dev/md0', '/private/var', 'hfs'))
        names = [s['name'] for s in m['sidecars']]
        self.assertEqual(sorted(names), ['RAMDisk', 'TrustCache'])
        tcs = next(s for s in m['sidecars'] if s['name'] == 'TrustCache')
        tc_pa = int(tcs['physical'], 16)
        self.assertEqual(tc_pa % 0x4000, 0)
        self.assertTrue(tc_pa >= pa + size or tc_pa + tcs['size'] <= pa)
        self.assertLessEqual(tc_pa + tcs['size'], top)
        # ADT advertises /chosen/memory-map/RAMDisk = (addr, size)
        tree = (self.tmp / 'out' / 'board.adt').read_bytes()
        self.assertIn(b'memory-map', tree)
        idx = tree.index(b'RAMDisk\0')
        self.assertEqual(tree.count(struct.pack('<QQ', pa, size)), 1)
        self.assertGreater(tree.index(struct.pack('<QQ', pa, size)), idx)
        # entry.S copies the second-domain bytes to the placed address
        entry = (self.tmp / 'out' / 'entry.S').read_text()
        scratch = int(vr['scratch'], 16)
        self.assertIn(f" ldr x0,={scratch:#x}\n ldr x1,={pa:#x}\n ldr x2,={size:#x}\n bl copy_bytes", entry)
        self.assertEqual((self.tmp / 'out' / 'ramdisk-second.bin').read_bytes(), (self.tmp / 'var.hfs').read_bytes())
        self.assertIn('ramdisk-second.bin', m['package_components'])
        self.assertNotIn('rd=md0', m['boot_arguments'])

    def test_emmc_without_var_ramdisk_unchanged(self):
        r, m = self.pack('--emmc-hfs-root', 'disk0s33', '--trust-cache', str(self.tmp / 'tc.bin'))
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertIsNone(m['var_ramdisk'])
        self.assertEqual([s['name'] for s in m['sidecars']], ['TrustCache'])

    def test_var_ramdisk_rejections(self):
        tc = ['--trust-cache', str(self.tmp / 'tc.bin')]
        (self.tmp / 'odd.hfs').write_bytes(bytes(4097))
        (self.tmp / 'empty.hfs').write_bytes(b'')
        with open(self.tmp / 'big.hfs', 'wb') as f:
            f.truncate(0xC000000 + 4096)
        cases = [
            (['--var-ramdisk', str(self.tmp / 'var.hfs'), *tc], 'requires --emmc-hfs-root'),
            (['--emmc-hfs-root', 'disk0s33', '--ramdisk', str(self.tmp / 'rd.bin'),
              '--var-ramdisk', str(self.tmp / 'var.hfs'), *tc], '--ramdisk'),
            (['--emmc-hfs-root', 'disk0s33', '--var-ramdisk', str(self.tmp / 'missing.hfs'), *tc], 'does not exist'),
            (['--emmc-hfs-root', 'disk0s33', '--var-ramdisk', str(self.tmp / 'empty.hfs'), *tc], 'empty'),
            (['--emmc-hfs-root', 'disk0s33', '--var-ramdisk', str(self.tmp / 'odd.hfs'), *tc], '4096'),
            (['--emmc-hfs-root', 'disk0s33', '--var-ramdisk', str(self.tmp / 'big.hfs'), *tc], 'exceeds'),
        ]
        for i, (args, needle) in enumerate(cases):
            r, m = self.pack(*args, out=f'bad{i}')
            self.assertNotEqual(r.returncode, 0, args)
            self.assertIn(needle, r.stderr, args)
            self.assertIsNone(m)

    def test_max_size_fits(self):
        with open(self.tmp / 'max.hfs', 'wb') as f:
            f.truncate(0xC000000)
        r, m = self.pack('--emmc-hfs-root', 'disk0s33', '--var-ramdisk', str(self.tmp / 'max.hfs'),
                         '--trust-cache', str(self.tmp / 'tc.bin'), '--owned-memory-size', '0x40000000')
        self.assertEqual(r.returncode, 0, r.stderr)
        pa = int(m['var_ramdisk']['physical'], 16)
        top = int(m['top_of_kernel_data'], 16)
        self.assertGreaterEqual(pa, int(m['memory_range']['base'], 16))
        self.assertLessEqual(pa + 0xC000000, top)
        self.assertLessEqual(top + 0x4000000, int(m['memory_range']['end'], 16))

    def test_insufficient_headroom_rejected(self):
        # 0xC000000 image + tiny kernel in a 0x10000000 window leaves < 64 MiB above top.
        with open(self.tmp / 'max.hfs', 'wb') as f:
            f.truncate(0xC000000)
        r, m = self.pack('--emmc-hfs-root', 'disk0s33', '--var-ramdisk', str(self.tmp / 'max.hfs'),
                         '--trust-cache', str(self.tmp / 'tc.bin'), '--owned-memory-size', '0x10000000',
                         out='tight')
        self.assertNotEqual(r.returncode, 0)
        self.assertIsNone(m)
        self.assertIn('insufficient free RAM above topOfKernelData', r.stderr)


if __name__ == '__main__':
    unittest.main()
