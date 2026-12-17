#!/usr/bin/env python3
"""r208-ios12-bringup-v8: IOStorageFamily personalities (order 57) + IOLog Y35ACON1 mirror (order 58).

Covers:
  * v8 manifest: 59 patches 0..58, v7 prefix byte-identical, sha256 pins, provenance link
  * sequential `git apply` of v8 0..58 on xnu 494ffe1c (env Y35A_XNU_SRC; skipped when absent)
  * gIOKernelConfigTables after patch 57 parses under the OSUnserialize grammar
    (.true./.false. booleans, :32 numbers, nested dicts) and carries exact provider
    classes with non-colliding IOMatchCategory on IOMedia
  * IOLog hook from patch 58 compiles (host c++ -Wall -Wextra -Werror) and mirrors
    each console byte exactly once when the ring is active, zero bytes when inactive
"""
import hashlib
import json
import os
import re
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
V7 = ROOT / 'ci/native-build-manifest.r208-ios12-bringup-v7.json'
V8 = ROOT / 'ci/native-build-manifest.r208-ios12-bringup-v8.json'
PROV8 = ROOT / 'ci/native-source-provenance.r208-ios12-bringup-v8.json'
P57 = ROOT / 'patches/xnu/native-y35a-iostorage-personalities-v1.patch'
P58 = ROOT / 'patches/xnu/native-y35a-console-ring-iolog-v1.patch'
XNU_BASE = '494ffe1c29d37ca720c37328feb83069c9641b67'
RING_GUARD = '#if defined(XNU_Y35A_A53) && XNU_Y35A_A53 && !defined(__ARM_16K_PG__)'


def v8_patches():
    m = json.loads(V8.read_text())
    pats = sorted(m['patches'], key=lambda p: p['order'])
    assert [p['order'] for p in pats] == list(range(59))
    return pats


def added_lines(patch):
    return [l[1:] for l in patch.read_text().splitlines()
            if l.startswith('+') and not l.startswith('+++')]


# ---- minimal OSUnserialize (libkern/c++/OSUnserialize.y) ---------------------------------

class OSUnserializeError(ValueError):
    pass


def os_unserialize(text):
    """Parse the old-style OSUnserialize syntax used by gIOKernelConfigTables."""
    i = 0
    n = len(text)

    def ws():
        nonlocal i
        while i < n and text[i].isspace():
            i += 1

    def obj():
        nonlocal i
        ws()
        if i >= n:
            raise OSUnserializeError('eof')
        c = text[i]
        if c == '{':
            i += 1
            d = {}
            while True:
                ws()
                if text[i] == '}':
                    i += 1
                    return d
                k = obj()
                if not isinstance(k, str):
                    raise OSUnserializeError('dict key must be string at %d' % i)
                ws()
                if text[i] != '=':
                    raise OSUnserializeError('expected = at %d' % i)
                i += 1
                d[k] = obj()
                ws()
                if text[i] != ';':
                    raise OSUnserializeError('expected ; at %d' % i)
                i += 1
        if c == '(':
            i += 1
            a = []
            ws()
            if text[i] == ')':
                i += 1
                return a
            while True:
                a.append(obj())
                ws()
                if text[i] == ',':
                    i += 1
                    continue
                if text[i] == ')':
                    i += 1
                    return a
                raise OSUnserializeError('expected , or ) at %d' % i)
        if c == '.':
            for lit, val in (('.true.', True), ('.false.', False)):
                if text.startswith(lit, i):
                    i += len(lit)
                    return val
            raise OSUnserializeError('bad boolean at %d' % i)
        if c in "'\"":
            j = text.index(c, i + 1)
            s = text[i + 1:j]
            i = j + 1
            return s
        if c == '<':
            j = text.index('>', i)
            s = bytes.fromhex(text[i + 1:j])
            i = j + 1
            return s
        if c.isdigit():
            m = re.compile(r'(0x[0-9a-fA-F]+|\d+)(:(\d+))?').match(text, i)
            i = m.end()
            return int(m.group(1), 0)
        if c.isalpha():
            m = re.compile(r'[A-Za-z_][A-Za-z0-9_.\-]*').match(text, i)
            i = m.end()
            return m.group(0)
        raise OSUnserializeError('unexpected %r at %d' % (c, i))

    r = obj()
    ws()
    if i != n:
        raise OSUnserializeError('trailing data at %d' % i)
    return r


def config_tables_text(cpp, defines):
    """Evaluate the #if blocks of gIOKernelConfigTables and join the string literals."""
    body = cpp.split('gIOKernelConfigTables =', 1)[1].split('";\n', 1)[0] + '"'
    out, stack = [], [True]
    for line in body.splitlines():
        s = line.strip()
        if s.startswith('#if'):
            names = re.findall(r'defined\((\w+)\)', s)
            stack.append(stack[-1] and any(defines.get(x) for x in names))
        elif s.startswith('#endif'):
            stack.pop()
        elif stack[-1]:
            out.extend(re.findall(r'"((?:[^"\\]|\\.)*)"', line))
    return ''.join(out)


def patched_config_tables():
    """Patch 57's added block wrapped as a standalone gIOKernelConfigTables array."""
    text = P57.read_text()
    assert text.count('diff --git') == 1 and 'iokit/KernelConfigTables.cpp' in text
    add = added_lines(P57)
    # git may anchor the hunk so the added run starts with the previous block's #endif
    if add and add[0].strip() == '#endif':
        add = add[1:] + ['#endif']
    body = '\n'.join(add).rstrip()
    assert body.endswith('#endif')
    # last dict in the block ends with "},"; close the array after it
    body = body[:-len('#endif')].rstrip()
    assert body.endswith('"   },"')
    body = body[:-len('"   },"')] + '"   }"\n#endif'
    return 'gIOKernelConfigTables =\n    "("\n' + body + '\n    ")";\n'


class TestV8Manifest(unittest.TestCase):
    def test_v7_prefix_and_new_entries(self):
        v7 = sorted(json.loads(V7.read_text())['patches'], key=lambda p: p['order'])
        v8 = v8_patches()
        self.assertEqual(v8[:57], v7)
        self.assertEqual(v8[57]['path'], 'patches/xnu/native-y35a-iostorage-personalities-v1.patch')
        self.assertEqual(v8[58]['path'], 'patches/xnu/native-y35a-console-ring-iolog-v1.patch')
        for p in v8:
            self.assertEqual(hashlib.sha256((ROOT / p['path']).read_bytes()).hexdigest(), p['sha256'], p['path'])

    def test_pins_and_provenance(self):
        m7, m8 = json.loads(V7.read_text()), json.loads(V8.read_text())
        for k in m7:
            if k not in ('kind', 'patches', 'm7_bringup', 'source_provenance', 'source_provenance_sha256'):
                self.assertEqual(m8[k], m7[k], k)
        self.assertEqual(m8['m7_bringup']['driver_pins'], m7['m7_bringup']['driver_pins'])
        self.assertEqual(m8['m7_bringup']['driver_pins']['storage_run_id'], 49955293567)
        self.assertEqual(m8['m7_bringup']['patch_count'], 59)
        self.assertEqual(m8['source_provenance'], 'ci/native-source-provenance.r208-ios12-bringup-v8.json')
        self.assertEqual(hashlib.sha256(PROV8.read_bytes()).hexdigest(), m8['source_provenance_sha256'])
        p7 = json.loads((ROOT / 'ci/native-source-provenance.r208-ios12-bringup-v7.json').read_text())
        p8 = json.loads(PROV8.read_text())
        self.assertEqual(set(p8), set(p7))
        self.assertEqual(p8['patches'], m8['patches'])
        self.assertEqual(p8['m7_bringup'], m8['m7_bringup'])


class TestIOStoragePersonalities(unittest.TestCase):
    def setUp(self):
        self.cpp = patched_config_tables()

    def personalities(self, **defines):
        return {p['IOClass']: p for p in os_unserialize(config_tables_text(self.cpp, defines))}

    def test_guard(self):
        self.assertIn('#if (defined(XNU_NATIVE_SDCC) && XNU_NATIVE_SDCC) || '
                      '(defined(XNU_NATIVE_SDCARD) && XNU_NATIVE_SDCARD)', P57.read_text())
        self.assertNotIn('IOMediaBSDClient', self.personalities())

    def test_exact_dicts(self):
        for flags in ({'XNU_NATIVE_SDCC': 1}, {'XNU_NATIVE_SDCARD': 1}):
            ps = self.personalities(**flags)
            self.assertEqual(ps['IOBlockStorageDriver'], {
                'IOClass': 'IOBlockStorageDriver', 'IOProviderClass': 'IOBlockStorageDevice',
                'IOMatchCategory': 'IOStorage'})
            self.assertEqual(ps['IOGUIDPartitionScheme'], {
                'IOClass': 'IOGUIDPartitionScheme', 'IOProviderClass': 'IOMedia',
                'IOMatchCategory': 'IOStorage', 'IOPropertyMatch': {'Whole': True},
                'IOProbeScore': 2000})
            self.assertEqual(ps['IOMediaBSDClient'], {
                'IOClass': 'IOMediaBSDClient', 'IOProviderClass': 'IOMedia',
                'IOMatchCategory': 'IOMediaBSDClient', 'IOResourceMatch': 'IOBSD'})
            self.assertNotIn('IOFDiskPartitionScheme', ps)
            self.assertNotIn('IOApplePartitionScheme', ps)

    def test_no_category_collision_per_provider(self):
        ps = self.personalities(XNU_NATIVE_SDCC=1)
        seen = {}
        for p in ps.values():
            key = (p['IOProviderClass'], p.get('IOMatchCategory', 'IODefaultMatchCategory'))
            if p['IOProviderClass'] in ('IOMedia', 'IOBlockStorageDevice'):
                self.assertNotIn(key, seen, (p['IOClass'], seen.get(key)))
            seen[key] = p['IOClass']

    def test_booleans_use_dot_syntax(self):
        txt = config_tables_text(self.cpp, {'XNU_NATIVE_SDCC': 1})
        self.assertIn('.true.', txt)
        self.assertIsNone(re.search(r"=\s*(true|false)\s*;", txt))
        with self.assertRaises(OSUnserializeError):
            os_unserialize("{ 'Whole' = .tru.; }")


@unittest.skipUnless(os.environ.get('Y35A_XNU_SRC'), 'set Y35A_XNU_SRC to an xnu repo containing ' + XNU_BASE)
class TestV8Apply(unittest.TestCase):
    def test_sequential_apply_0_58(self):
        with tempfile.TemporaryDirectory() as td:
            tree = Path(td) / 'xnu'
            subprocess.run(['git', 'clone', '-q', '--shared', '--no-checkout', os.environ['Y35A_XNU_SRC'], str(tree)], check=True)
            subprocess.run(['git', '-C', str(tree), 'checkout', '-q', XNU_BASE], check=True)
            for p in v8_patches():
                r = subprocess.run(['git', '-C', str(tree), 'apply', '--whitespace=nowarn', str(ROOT / p['path'])],
                                   capture_output=True, text=True)
                self.assertEqual(r.returncode, 0, '%d %s: %s' % (p['order'], p['path'], r.stderr))
            cpp = (tree / 'iokit/KernelConfigTables.cpp').read_text()
            ps = {p['IOClass'] for p in os_unserialize(config_tables_text(cpp, {'XNU_NATIVE_SDCC': 1}))}
            self.assertTrue({'IOBlockStorageDriver', 'IOGUIDPartitionScheme', 'IOMediaBSDClient',
                             'NativeSdcc', 'IOPanicPlatform'} <= ps)
            iolib = (tree / 'iokit/Kernel/IOLib.cpp').read_text()
            self.assertEqual(iolib.count('y35a_iolog_printbuf_putc'), 2)


HARNESS = r'''
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#define TRUE 1
struct console_printbuf_state { int unused; };
static int g_ring, g_cons, g_active;
extern "C" void y35a_console_ring_putc(char) { g_ring++; }
extern "C" int y35a_console_ring_active(void) { return g_active; }
static void console_printbuf_putc(int, void *) { g_cons++; }
static void __doprnt(const char *fmt, va_list ap, void (*putc)(int, void *), void *arg, int, int)
{
	char b[256];
	int n = vsnprintf(b, sizeof(b), fmt, ap);
	for (int i = 0; i < n; i++) putc(b[i], arg);
}
@HELPER@
static void _IOLogv(const char *format, va_list ap2)
{
	struct console_printbuf_state info_data;
@SELECT@
}
static void IOLog(const char *format, ...) __attribute__((format(printf, 1, 2)));
static void IOLog(const char *format, ...)
{
	va_list ap; va_start(ap, format); _IOLogv(format, ap); va_end(ap);
}
int main(void)
{
	const char *tags[] = { "NativeSdcc", "IOMediaBSDClient", "IOGUIDPartitionScheme",
	                       "QcomDisplay", "QcomIOSurface", "QcomKeyStore" };
	int expect = 0;
	g_active = 1;
	for (unsigned i = 0; i < 6; i++) { IOLog("%s: probe %u\n", tags[i], i); expect += (int)strlen(tags[i]) + 10; }
	if (g_ring != g_cons || g_cons != expect) { printf("active ring=%d cons=%d exp=%d\n", g_ring, g_cons, expect); return 1; }
	g_ring = g_cons = 0; g_active = 0;
	IOLog("NativeSdcc: off\n");
	if (g_ring != 0 || g_cons != 16) { printf("inactive ring=%d cons=%d\n", g_ring, g_cons); return 2; }
	puts("ok");
	return 0;
}
'''


@unittest.skipUnless(shutil.which('c++'), 'host C++ compiler required')
class TestIOLogHook(unittest.TestCase):
    def test_guard_and_single_producer(self):
        text = P58.read_text()
        self.assertEqual(text.count('diff --git'), 1)
        self.assertIn('iokit/Kernel/IOLib.cpp', text)
        self.assertEqual(text.count('+' + RING_GUARD), 2)
        self.assertIn('y35a_console_ring_active() ? y35a_iolog_printbuf_putc : console_printbuf_putc', text)
        # mirror only at the IOLog producer: no printf.c / cnputc hook in this patch
        self.assertNotIn('osfmk/kern/printf.c', text)
        code = [l for l in added_lines(P58) if not l.lstrip().startswith(('*', '/*'))]
        self.assertNotIn('cnputc', ''.join(code))

    def test_compile_and_no_double_logging(self):
        add = added_lines(P58)
        end = add.index('#endif')
        helper = '\n'.join(add[:end + 1])
        sel_start = len(add) - 1 - add[::-1].index(RING_GUARD)
        select = '\n'.join(add[sel_start:])
        src = HARNESS.replace('@HELPER@', helper).replace('@SELECT@', select)
        with tempfile.TemporaryDirectory() as td:
            c = Path(td) / 'h.cpp'
            exe = Path(td) / 'h'
            c.write_text(src)
            for d in (['-DXNU_Y35A_A53=1'],):
                r = subprocess.run(['c++', '-std=c++11', '-Wall', '-Wextra', '-Werror', '-Wno-unused-parameter',
                                    *d, str(c), '-o', str(exe)], capture_output=True, text=True)
                self.assertEqual(r.returncode, 0, r.stderr)
                r = subprocess.run([str(exe)], capture_output=True, text=True)
                self.assertEqual(r.returncode, 0, r.stdout)
                self.assertEqual(r.stdout.strip(), 'ok')


if __name__ == '__main__':
    unittest.main()
