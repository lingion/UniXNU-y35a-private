#!/usr/bin/env python3
"""Y35ACON1 console ring + KPSS WDT pet (v7 candidates) and packager flags.

Covers:
  * sequential `git apply` of v6 manifest patches 0..54, then
    native-y35a-console-ring-v1.patch, then native-y35a-kpss-wdt-pet-v1.patch
    (needs an xnu checkout: env Y35A_XNU_SRC, a repo containing
    494ffe1c29d37ca720c37328feb83069c9641b67; skipped when absent)
  * host C unit tests built with -Wall -Wextra -Werror from the headers the
    patches add (ring wrap, 53232-byte boundary, header invariants, WDT
    window for modes 0 / 1 / N>=2)
  * decode_console_ring.py on unwrapped and wrapped synthetic candidate.bin
  * TMARK slot 0xF5 (0xF7A8) unused by v6 patches 0..54
  * package_native.py --extra-boot-args and --emmc-hfs-root through the CLI
"""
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
PATCH_A = ROOT / 'patches/xnu/native-y35a-console-ring-v1.patch'
PATCH_B = ROOT / 'patches/xnu/native-y35a-kpss-wdt-pet-v1.patch'
MANIFEST = ROOT / 'ci/native-build-manifest.r208-ios12-bringup-v6.json'
DECODER = ROOT / 'scripts/y35a/decode_console_ring.py'
PACKAGER = ROOT / 'scripts/y35a/package_native.py'
XNU_BASE = '494ffe1c29d37ca720c37328feb83069c9641b67'

MAGIC = 0x314E4F4341353359
PAYLOAD = 53232
GUARD = '#if defined(XNU_Y35A_A53) && XNU_Y35A_A53 && !defined(__ARM_16K_PG__)'


def new_file_from_patch(patch, path):
    """Reconstruct a file the patch creates (new file mode, all '+' lines)."""
    text = patch.read_text()
    m = re.search(r'^diff --git a/%s b/%s\n(.*?)(?=^diff --git |\Z)' % (re.escape(path), re.escape(path)),
                  text, re.S | re.M)
    if not m:
        raise AssertionError(f'{path} not in {patch.name}')
    body = m.group(1)
    assert 'new file mode' in body, f'{path} is not a new file in {patch.name}'
    hunk = body.split('\n@@', 1)[1].split('\n', 1)[1]
    return ''.join(l[1:] + '\n' for l in hunk.splitlines() if l.startswith('+'))


def v6_patches():
    m = json.loads(MANIFEST.read_text())
    pats = sorted(m['patches'], key=lambda p: p['order'])
    assert [p['order'] for p in pats] == list(range(55))
    return [ROOT / p['path'] for p in pats]


class PatchShapeTest(unittest.TestCase):
    def test_patch_a_touches_exactly_the_console_producers(self):
        files = re.findall(r'^diff --git a/(\S+)', PATCH_A.read_text(), re.M)
        self.assertEqual(sorted(files), sorted([
            'bsd/dev/arm/cons.c', 'osfmk/arm/y35a_con_ring.h', 'osfmk/kern/debug.c',
            'osfmk/kern/printf.c', 'pexpert/arm/pe_kprintf.c']))

    def test_patch_b_touches_only_rtclock_and_its_header(self):
        files = re.findall(r'^diff --git a/(\S+)', PATCH_B.read_text(), re.M)
        self.assertEqual(sorted(files), ['osfmk/arm/rtclock.c', 'osfmk/arm/y35a_wdt_pet.h'])

    def test_every_added_code_block_is_guarded(self):
        for patch in (PATCH_A, PATCH_B):
            added = [l for l in patch.read_text().splitlines() if l.startswith('+#if')]
            self.assertTrue(added)
            for line in added:
                if 'XNU_Y35A_A53' in line:
                    self.assertIn('!defined(__ARM_16K_PG__)', line, f'{patch.name}: {line}')

    def test_cnputc_itself_is_not_hooked(self):
        # cnputc is the shared sink of kprintf/consdebug/early printf; hooking
        # it as well as the producers would double-log every byte.
        text = PATCH_A.read_text()
        self.assertNotIn('osfmk/console/serial_console.c', text)
        code = [l for l in text.splitlines() if l.startswith('+') and not l.lstrip('+\t ').startswith(('*', '/*'))]
        self.assertFalse([l for l in code if re.search(r'\bPE_kputc\s*=[^=]', l)])
        # Each mirrored producer gets exactly one Y35A_CON_MIRROR before its sink.
        self.assertEqual(text.count('+\tY35A_CON_MIRROR(c);'), 4)  # conslog, cons_putc_locked, consdebug x2
        self.assertEqual(text.count('Y35A_PRINTBUF_PUTC, &info_data'), 1)
        self.assertEqual(text.count('_doprnt_log(fmt, &listp, Y35A_KPRINTF_PUTC, 16);'), 1)

    def test_ring_is_cleared_only_once(self):
        # kdp_init calls debug_log_init a second time under MACH_KDP.
        self.assertIn('if (!y35a_con_ring_enabled) {\n+\t\t\ty35a_con_init_region', PATCH_A.read_text())

    def test_default_off_paths(self):
        a = PATCH_A.read_text()
        self.assertIn('static uint32_t y35a_con_ring_arg = 0;', a)
        self.assertIn('PE_parse_boot_argn("y35a_con_ring"', a)
        self.assertIn('debug_buf_size = Y35A_CON_HDR_OFF - sizeof(struct embedded_panic_header);', a)
        b = PATCH_B.read_text()
        self.assertIn('static uint32_t y35a_wdt_mode = 0;', b)
        self.assertIn('PE_parse_boot_argn("y35a_wdt_pet"', b)
        self.assertIn('panic_active()', b)
        self.assertIn('ml_io_map(Y35A_WDT_PHYS, Y35A_WDT_SIZE)', b)


@unittest.skipUnless(os.environ.get('Y35A_XNU_SRC'), 'set Y35A_XNU_SRC to an xnu repo containing ' + XNU_BASE)
class SequentialApplyTest(unittest.TestCase):
    def test_v6_then_a_then_b_apply_cleanly(self):
        with tempfile.TemporaryDirectory(prefix='w17-1-apply-') as tmp:
            tree = Path(tmp) / 'xnu'
            subprocess.run(['git', 'clone', '-q', '--shared', '--no-checkout', os.environ['Y35A_XNU_SRC'], str(tree)], check=True)
            subprocess.run(['git', '-C', str(tree), 'checkout', '-q', XNU_BASE], check=True)
            for p in v6_patches() + [PATCH_A, PATCH_B]:
                r = subprocess.run(['git', '-C', str(tree), 'apply', '--whitespace=nowarn', str(p)],
                                   capture_output=True, text=True)
                self.assertEqual(r.returncode, 0, f'{p.name}: {r.stderr}')
            self.assertTrue((tree / 'osfmk/arm/y35a_con_ring.h').exists())
            self.assertTrue((tree / 'osfmk/arm/y35a_wdt_pet.h').exists())

    def test_a_checks_clean_on_v6_alone(self):
        with tempfile.TemporaryDirectory(prefix='w17-1-apply-') as tmp:
            tree = Path(tmp) / 'xnu'
            subprocess.run(['git', 'clone', '-q', '--shared', '--no-checkout', os.environ['Y35A_XNU_SRC'], str(tree)], check=True)
            subprocess.run(['git', '-C', str(tree), 'checkout', '-q', XNU_BASE], check=True)
            for p in v6_patches():
                subprocess.run(['git', '-C', str(tree), 'apply', '--whitespace=nowarn', str(p)], check=True)
            r = subprocess.run(['git', '-C', str(tree), 'apply', '--check', str(PATCH_A)], capture_output=True)
            self.assertEqual(r.returncode, 0)


C_TEST = r'''
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "y35a_con_ring.h"
#include "y35a_wdt_pet.h"

static unsigned char region[0x10000];

static void check(int cond, const char *what)
{
	if (!cond) {
		fprintf(stderr, "FAIL: %s\n", what);
		exit(1);
	}
}

int main(void)
{
	uintptr_t base = (uintptr_t)region;
	const struct y35a_con_hdr *hdr = (const struct y35a_con_hdr *)(region + Y35A_CON_HDR_OFF);
	uint32_t i;

	/* layout invariants */
	check(Y35A_CON_PAYLOAD_OFF == 0x1010, "payload at 0x1010");
	check(Y35A_CON_PAYLOAD_SIZE == 53232, "payload 53232");
	check(Y35A_CON_PAYLOAD_OFF + Y35A_CON_PAYLOAD_SIZE == 0xE000, "payload ends at 0xE000");
	check(Y35A_WDT_TMARK_OFF == 0xF7A8, "wdt tmark 0xF7A8");
	check(sizeof(struct y35a_con_hdr) == 16, "header 16 bytes");

	/* init: fill guard + tmark + panic areas with a canary and prove only 0x1000..0xDFFF changes */
	memset(region, 0xA5, sizeof(region));
	y35a_con_init_region(base);
	check(hdr->magic == Y35A_CON_MAGIC, "magic published");
	check(memcmp(region + 0x1000, "Y35ACON1", 8) == 0, "magic bytes spell Y35ACON1");
	check(hdr->write_pos == 0 && hdr->total_bytes == 0, "header zeroed");
	for (i = 0; i < 0x1000; i++) check(region[i] == 0xA5, "panic area untouched by init");
	for (i = 0xE000; i < 0x10000; i++) check(region[i] == 0xA5, "guard+tmark untouched by init");
	for (i = 0x1010; i < 0xE000; i++) check(region[i] == 0, "payload zeroed");

	/* sequential fill to exactly the boundary */
	for (i = 0; i < Y35A_CON_PAYLOAD_SIZE - 1; i++) {
		y35a_con_store(base, i, (char)('a' + i % 26));
		check(hdr->write_pos == i + 1 && hdr->total_bytes == i + 1, "write_pos tracks seq");
	}
	y35a_con_store(base, Y35A_CON_PAYLOAD_SIZE - 1, 'Z');
	check(hdr->write_pos == 0, "write_pos wraps to 0 at 53232");
	check(hdr->total_bytes == Y35A_CON_PAYLOAD_SIZE, "total 53232");
	check(region[0xE000 - 1] == 'Z', "last payload byte at 0xDFFF");
	check(region[0xE000] == 0xA5, "byte 53232 never written past payload");

	/* wrap */
	y35a_con_store(base, Y35A_CON_PAYLOAD_SIZE, '!');
	check(region[0x1010] == '!', "byte 53232 wraps to payload[0]");
	check(hdr->write_pos == 1 && hdr->total_bytes == Y35A_CON_PAYLOAD_SIZE + 1, "post-wrap header");
	for (i = 0; i < 3 * Y35A_CON_PAYLOAD_SIZE; i++) {
		y35a_con_store(base, Y35A_CON_PAYLOAD_SIZE + 1 + i, 'x');
	}
	for (i = 0; i < 0x1000; i++) check(region[i] == 0xA5, "panic area untouched after wraps");
	for (i = 0xE000; i < 0x10000; i++) check(region[i] == 0xA5, "guard+tmark untouched after wraps");
	check(hdr->write_pos == hdr->total_bytes % Y35A_CON_PAYLOAD_SIZE, "write_pos == total % 53232");
	check(y35a_con_slot(Y35A_CON_PAYLOAD_SIZE * 7 + 5) == 5, "slot modulo");

	/* sync cadence */
	check(y35a_con_needs_sync('\n', 3), "newline syncs");
	check(y35a_con_needs_sync('a', 64), "every 64 bytes syncs");
	check(!y35a_con_needs_sync('a', 63), "no sync at 63");
	check(y35a_con_needs_sync('a', 128), "sync at 128");

	/* WDT mode 0: never */
	check(!y35a_wdt_in_window(0, 0, 0), "mode0 off");
	check(!y35a_wdt_should_pet(0, 100000000000ULL, 0, 0, 0), "mode0 never pets");
	/* mode 1: forever while not panicking, at the 2 s cadence */
	check(y35a_wdt_in_window(1, 0xFFFFFFFFFFFFULL, 0), "mode1 forever");
	check(y35a_wdt_should_pet(1, Y35A_WDT_PET_INTERVAL, 0, 0, 0), "mode1 pets at 2s");
	check(!y35a_wdt_should_pet(1, Y35A_WDT_PET_INTERVAL - 1, 0, 0, 0), "mode1 not before 2s");
	check(!y35a_wdt_should_pet(1, Y35A_WDT_PET_INTERVAL * 5, 0, 0, 1), "mode1 stops on panic");
	/* N >= 2: window boundary is exactly N * 19.2 MHz ticks after boot */
	{
		const uint64_t boot = 1000;
		uint32_t n;
		for (n = 2; n <= 600; n += 59) {
			uint64_t lim = (uint64_t)n * 19200000ULL;
			check(y35a_wdt_in_window(n, boot + lim - 1, boot), "N: inside at lim-1");
			check(!y35a_wdt_in_window(n, boot + lim, boot), "N: outside at lim");
			check(!y35a_wdt_should_pet(n, boot + lim, boot, 0, 0), "N: no pet at lim");
			check(!y35a_wdt_should_pet(n, boot + lim - 1, boot, 0, 1), "N: no pet when panicking");
		}
		check(y35a_wdt_should_pet(60, boot + 59ULL * 19200000ULL, boot, boot + 57ULL * 19200000ULL, 0),
		    "N=60 pets at 59s after 2s gap");
		check(!y35a_wdt_should_pet(60, boot + 60ULL * 19200000ULL, boot, boot, 0), "N=60 stops at 60s");
	}
	/* first-tick convention used by rtclock: last_pet = boot - interval */
	check(y35a_wdt_should_pet(2, 5000, 5000, 5000 - Y35A_WDT_PET_INTERVAL, 0), "first tick pets");
	puts("C unit tests: OK");
	return 0;
}
'''


@unittest.skipUnless(shutil.which('cc'), 'host C compiler required')
class HostCUnitTest(unittest.TestCase):
    def test_ring_and_wdt_logic(self):
        with tempfile.TemporaryDirectory(prefix='w17-1-c-') as tmp:
            d = Path(tmp)
            (d / 'y35a_con_ring.h').write_text(new_file_from_patch(PATCH_A, 'osfmk/arm/y35a_con_ring.h'))
            (d / 'y35a_wdt_pet.h').write_text(new_file_from_patch(PATCH_B, 'osfmk/arm/y35a_wdt_pet.h'))
            (d / 't.c').write_text(C_TEST)
            for extra in ([], ['-O2']):
                r = subprocess.run(['cc', '-std=c11', '-Wall', '-Wextra', '-Werror', *extra,
                                    '-DXNU_Y35A_A53=1', '-I', str(d), '-o', str(d / 't'), str(d / 't.c')],
                                   capture_output=True, text=True)
                self.assertEqual(r.returncode, 0, r.stderr)
                r = subprocess.run([str(d / 't')], capture_output=True, text=True)
                self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
                self.assertIn('OK', r.stdout)

    def test_headers_compile_to_nothing_when_unguarded(self):
        with tempfile.TemporaryDirectory(prefix='w17-1-c-') as tmp:
            d = Path(tmp)
            (d / 'y35a_con_ring.h').write_text(new_file_from_patch(PATCH_A, 'osfmk/arm/y35a_con_ring.h'))
            (d / 'y35a_wdt_pet.h').write_text(new_file_from_patch(PATCH_B, 'osfmk/arm/y35a_wdt_pet.h'))
            (d / 't.c').write_text('#include "y35a_con_ring.h"\n#include "y35a_wdt_pet.h"\n'
                                   '#ifdef Y35A_CON_MAGIC\n#error leaked\n#endif\n'
                                   '#ifdef Y35A_WDT_PHYS\n#error leaked\n#endif\nint main(void){return 0;}\n')
            for flags in ([], ['-DXNU_Y35A_A53=0'], ['-DXNU_Y35A_A53=1', '-D__ARM_16K_PG__=1']):
                r = subprocess.run(['cc', '-Wall', '-Wextra', '-Werror', *flags, '-I', str(d),
                                    '-o', str(d / 't'), str(d / 't.c')], capture_output=True, text=True)
                self.assertEqual(r.returncode, 0, f'{flags}: {r.stderr}')


def synth_candidate(text, ring_offset=0x1000, size=0x10000):
    """Simulate the kernel writer byte-for-byte."""
    buf = bytearray(b'\xA5' * size)
    hdr = ring_offset
    pay = hdr + 16
    buf[pay:pay + PAYLOAD] = bytes(PAYLOAD)
    for seq, b in enumerate(text):
        buf[pay + seq % PAYLOAD] = b
    struct.pack_into('<QII', buf, hdr, MAGIC, len(text) % PAYLOAD, len(text))
    return bytes(buf)


class DecoderTest(unittest.TestCase):
    def run_decoder(self, data, *args):
        with tempfile.TemporaryDirectory(prefix='w17-1-dec-') as tmp:
            p = Path(tmp) / 'candidate.bin'
            p.write_bytes(data)
            out = Path(tmp) / 'out.txt'
            r = subprocess.run([sys.executable, '-I', str(DECODER), str(p), '--output', str(out), *args],
                               capture_output=True, text=True)
            text = out.read_bytes() if out.exists() else None
            return r, text

    def test_unwrapped(self):
        msg = b'launchd: hello\nkprintf: second line\n'
        r, text = self.run_decoder(synth_candidate(msg))
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertEqual(text, msg)
        self.assertIn('magic: 0x314e4f4341353359 (Y35ACON1)', r.stdout)
        self.assertIn(f'total_bytes: {len(msg)}', r.stdout)
        self.assertIn(f'write_pos: {len(msg)}', r.stdout)
        self.assertIn('wrapped: False', r.stdout)

    def test_exact_boundary(self):
        msg = bytes((ord('a') + i % 26) for i in range(PAYLOAD))
        r, text = self.run_decoder(synth_candidate(msg))
        self.assertEqual(r.returncode, 0, r.stdout)
        self.assertEqual(text, msg)
        self.assertIn('write_pos: 0', r.stdout)
        self.assertIn('wrapped: False', r.stdout)

    def test_wrapped(self):
        lines = b''.join(b'line %05d\n' % i for i in range(9000))  # 99000 bytes
        r, text = self.run_decoder(synth_candidate(lines), '--json')
        self.assertEqual(r.returncode, 0, r.stdout)
        self.assertEqual(text, lines[-PAYLOAD:])
        meta = json.loads(r.stdout)
        self.assertEqual(meta['status'], 'valid')
        self.assertTrue(meta['wrapped'])
        self.assertEqual(meta['total_bytes'], len(lines))
        self.assertEqual(meta['write_pos'], len(lines) % PAYLOAD)
        self.assertEqual(meta['lost_bytes'], len(lines) - PAYLOAD)

    def test_ring_found_in_larger_dump(self):
        msg = b'offset dump\n'
        data = bytes(0x20000) + synth_candidate(msg)
        r, text = self.run_decoder(data)
        self.assertEqual(r.returncode, 0, r.stdout)
        self.assertEqual(text, msg)
        self.assertIn('offset: 0x21000', r.stdout)

    def test_absent_is_informative(self):
        r, _ = self.run_decoder(bytes(0x10000))
        self.assertEqual(r.returncode, 2)
        self.assertIn('absent', r.stdout)

    def test_inconsistent_header(self):
        data = bytearray(synth_candidate(b'abc'))
        struct.pack_into('<I', data, 0x1008, 99)
        r, _ = self.run_decoder(bytes(data))
        self.assertEqual(r.returncode, 3)
        self.assertIn('invalid', r.stdout)


class TmarkCollisionTest(unittest.TestCase):
    SLOT_USE = re.compile(r'\b[A-Z0-9_]*(?:MARK|SLOT|STORE|REC)[A-Z0-9_]*\(\s*(0x[0-9A-Fa-f]+|\d+)\b')

    def test_0xf5_unused_by_v6_patches(self):
        hits = []
        for p in v6_patches():
            for n, line in enumerate(p.read_text(errors='replace').splitlines(), 1):
                if not line.startswith('+'):
                    continue
                for m in self.SLOT_USE.finditer(line):
                    if int(m.group(1), 0) == 0xF5:
                        hits.append(f'{p.name}:{n}: {line.strip()}')
                if re.search(r'0x0*F7A8\b|8ULL \* 0xF5\b|8 \* 0xF5\b', line, re.I):
                    hits.append(f'{p.name}:{n}: {line.strip()}')
        self.assertEqual(hits, [])

    def test_patch_b_owns_0xf5(self):
        b = PATCH_B.read_text()
        self.assertIn('#define Y35A_WDT_TMARK_SLOT    0xF5U', b)
        self.assertIn('0xF7A8', b)


RUNNER = textwrap.dedent('''
    import sys, importlib.util
    from pathlib import Path
    sys.path.insert(0, sys.argv[1] + '/scripts/y35a')
    spec = importlib.util.spec_from_file_location('pkg', sys.argv[1] + '/scripts/y35a/package_native.py')
    pkg = importlib.util.module_from_spec(spec); spec.loader.exec_module(pkg)
    # Only the aarch64 shim assembler is stubbed (no lld/llvm-objcopy on hosts);
    # the generated entry.S is still written and everything else is real.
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


class PackagerCliTest(unittest.TestCase):
    def setUp(self):
        self.tmp = Path(tempfile.mkdtemp(prefix='w17-1-pkg-'))
        (self.tmp / 'kernel.macho').write_bytes(synth_macho())
        (self.tmp / 'qcdt.bin').write_bytes(synth_qcdt())
        (self.tmp / 'tc.bin').write_bytes(b'\x01\x00\x00\x00' + bytes(60))
        (self.tmp / 'rd.bin').write_bytes(b'H+' + bytes(8190))

    def tearDown(self):
        shutil.rmtree(self.tmp, ignore_errors=True)

    def pack(self, *args, out='out'):
        r = subprocess.run([sys.executable, '-c', RUNNER, str(ROOT), '--kernel', str(self.tmp / 'kernel.macho'),
                            '--qcdt', str(self.tmp / 'qcdt.bin'), '--directory', str(self.tmp / out), *args],
                           capture_output=True, text=True)
        manifest = self.tmp / out / 'manifest.json'
        return r, (json.loads(manifest.read_text()) if manifest.exists() else None)

    def boot_line(self, out='out'):
        raw = (self.tmp / out / 'boot-args.bin').read_bytes()
        m = re.search(rb'-v serial=3[ -~]*', raw)
        return m.group(0).decode()

    def test_default_ramdisk_mode_unchanged(self):
        r, m = self.pack('--ramdisk', str(self.tmp / 'rd.bin'), '--trust-cache', str(self.tmp / 'tc.bin'))
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertEqual(m['boot_arguments'], '-v serial=3 cpus=1 debug=0x8 rd=md0')
        self.assertEqual(m['root_selection'], {'mode': 'ramdisk-diagnostic', 'selector': 'rd=md0',
                                               'runtime_selection_status': 'unverified'})
        self.assertEqual(m['extra_boot_args'], [])

    def test_extra_boot_args_appended(self):
        r, m = self.pack('--ramdisk', str(self.tmp / 'rd.bin'), '--trust-cache', str(self.tmp / 'tc.bin'),
                         '--extra-boot-args', ' y35a_con_ring=1  y35a_wdt_pet=60 y35a_emmc_rw_userdata=1 ')
        self.assertEqual(r.returncode, 0, r.stderr)
        want = '-v serial=3 cpus=1 debug=0x8 rd=md0 y35a_con_ring=1 y35a_wdt_pet=60 y35a_emmc_rw_userdata=1'
        self.assertEqual(m['boot_arguments'], want)
        self.assertEqual(self.boot_line(), want)
        self.assertEqual(m['extra_boot_args'], ['y35a_con_ring=1', 'y35a_wdt_pet=60', 'y35a_emmc_rw_userdata=1'])

    def test_extra_boot_args_rejects_unsafe_tokens(self):
        for bad in ('a;b', 'x="1 2"', 'rd=md1', 'boot-uuid=X', 'y35a_con_ring=$(id)', 'a\x01b'):
            r, m = self.pack('--extra-boot-args', bad, out='bad')
            self.assertNotEqual(r.returncode, 0, bad)
            self.assertIn('extra', r.stderr.lower() + r.stderr, bad)
            self.assertIsNone(m)

    def test_extra_boot_args_respects_boot_line_limit(self):
        r, m = self.pack('--extra-boot-args', ' '.join(f'y35a_pad{i}=1' for i in range(40)), out='long')
        self.assertNotEqual(r.returncode, 0)
        self.assertIsNone(m)

    def test_emmc_hfs_root(self):
        r, m = self.pack('--emmc-hfs-root', 'disk0s33', '--trust-cache', str(self.tmp / 'tc.bin'),
                         '--retained-framebuffer', '--extra-boot-args', 'y35a_con_ring=1 y35a_wdt_pet=60')
        self.assertEqual(r.returncode, 0, r.stderr)
        want = '-v serial=3 cpus=1 debug=0x8 rd=disk0s33 y35a_con_ring=1 y35a_wdt_pet=60'
        self.assertEqual(m['boot_arguments'], want)
        self.assertEqual(self.boot_line(), want)
        self.assertEqual(m['root_selection']['mode'], 'emmc-hfs-root')
        self.assertEqual(m['root_selection']['selector'], 'rd=disk0s33')
        self.assertNotIn('ramdisk-second.bin', m['package_components'])
        self.assertIn('trustcache.bin', m['package_components'])
        self.assertEqual([s['name'] for s in m['sidecars']], ['TrustCache'])
        self.assertFalse((self.tmp / 'out' / 'boot3.img').exists())
        self.assertNotIn('rd=md0', self.boot_line())

    def test_emmc_hfs_root_rejections(self):
        tc = ['--trust-cache', str(self.tmp / 'tc.bin')]
        cases = [
            ['--emmc-hfs-root', 'disk0s33', '--ramdisk', str(self.tmp / 'rd.bin'), *tc],
            ['--emmc-hfs-root', 'disk0s33'],
            ['--emmc-hfs-root', 'disk0s33', '--command-line', '-v rd=md0', *tc],
            ['--emmc-hfs-root', '/dev/disk0s33', *tc],
            ['--emmc-hfs-root', 'disk0s33 rd=md0', *tc],
            ['--emmc-hfs-root', 'disk0s33', '--extra-boot-args', 'rd=disk1s1', *tc],
        ]
        for i, extra in enumerate(cases):
            r, m = self.pack(*extra, out=f'rej{i}')
            self.assertNotEqual(r.returncode, 0, extra)
            self.assertIsNone(m, extra)

    def test_emmc_hfs_root_requires_qcdt(self):
        stock = self.tmp / 'stock.img'
        stock.write_bytes(b'ANDROID!' + bytes(4096))
        r = subprocess.run([sys.executable, '-c', RUNNER, str(ROOT), '--kernel', str(self.tmp / 'kernel.macho'),
                            '--stock-boot', str(stock), '--directory', str(self.tmp / 'stock-out'),
                            '--emmc-hfs-root', 'disk0s33', '--trust-cache', str(self.tmp / 'tc.bin')],
                           capture_output=True, text=True)
        self.assertNotEqual(r.returncode, 0)
        self.assertIn('requires --qcdt', r.stderr)


if __name__ == '__main__':
    unittest.main()
