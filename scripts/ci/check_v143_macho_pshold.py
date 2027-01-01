#!/usr/bin/env python3
"""Linked ARM64 PSHOLD gate. PASS=0, FAIL=1, UNVERIFIED=3.

The exact v142 baseline may retain its known, guarded legacy writer. Production
Path A1 always requests --require-dry-run and cannot use that exception.
This is a scoped static gate, not a certificate of hardware shutdown safety.
"""
from __future__ import annotations

import argparse
from collections import Counter
import hashlib
import importlib.util
import json
from pathlib import Path
import re
import shutil
import struct
import subprocess
import sys
import time

sys.dont_write_bytecode = True
ROOT = Path(__file__).resolve().parent
V142_SHA = 'af010f917014b5b2085a3f66c61623f9b01cfb13720c4bdbdc6c49db126f3161'
PS_HOLD = 0x004AB000
OLD_GATE_SHA = '44a1e3be6eae33389390dc724bbc53b6eeec52f320af5e23d6990408cd84b56f'
CORE = ('_halt_all_cpus', '_PEHaltRestart', '_machine_startup', '_machine_init')
_ORIGINAL_GATE = None


class EvidenceError(ValueError):
    pass


def sha(data):
    return hashlib.sha256(data).hexdigest()


def old_gate():
    global _ORIGINAL_GATE
    if _ORIGINAL_GATE is not None:
        return _ORIGINAL_GATE
    path = ROOT / 'gate_v143_pshold_object.py'
    if sha(path.read_bytes()) != OLD_GATE_SHA:
        raise EvidenceError('bundled original PSHOLD gate hash mismatch')
    spec = importlib.util.spec_from_file_location('path_a1_original_pshold_gate', path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    _ORIGINAL_GATE = module
    return module


def read_linked(data):
    """Bound all tables; STAB rows are debug metadata, not function boundaries."""
    def get(fmt, offset):
        if offset < 0 or offset + struct.calcsize(fmt) > len(data):
            raise EvidenceError('truncated Mach-O structure')
        return struct.unpack_from(fmt, data, offset)

    def bound(offset, length):
        if offset < 0 or length < 0 or offset + length > len(data):
            raise EvidenceError('Mach-O range outside file')

    magic, cpu, subtype, kind, count, length, flags, reserved = get('<8I', 0)
    if (magic, cpu, subtype & 0xFFFFFF, kind) != (0xFEEDFACF, 0x0100000C, 0, 2):
        raise EvidenceError('requires a thin linked baseline-arm64 MH_EXECUTE kernel')
    bound(32, length)
    sections, symtab, offset = [], None, 32
    for _ in range(count):
        cmd, size = get('<II', offset)
        if size < 8 or size % 8 or offset + size > 32 + length:
            raise EvidenceError('invalid load command bounds')
        if cmd == 0x19:
            if size < 72:
                raise EvidenceError('truncated segment command')
            seg, va, vs, fo, fs, maxprot, prot, ns, sf = get('<16sQQQQIIII', offset + 8)
            if size != 72 + ns * 80 or fs > vs:
                raise EvidenceError('invalid segment/section table')
            bound(fo, fs)
            for i in range(ns):
                sn, sg, address, sl, so, al, ro, nr, fl, _, _, _ = get('<16s16sQQ8I', offset + 72 + i * 80)
                name = lambda s: s.split(b'\0', 1)[0].decode('ascii')
                backed = fl & 255 not in (1, 12, 18)
                if backed:
                    bound(so, sl)
                    if sl and not (fo <= so and so + sl <= fo + fs):
                        raise EvidenceError('section outside its file-backed segment')
                if sl and not (va <= address and address + sl <= va + vs):
                    raise EvidenceError('section outside segment virtual range')
                bound(ro, nr * 8)
                sections.append(dict(index=len(sections) + 1, segment=name(sg), name=name(sn),
                    address=address, size=sl, offset=so, executable=bool(prot & 4),
                    backed=backed, flags=fl, relocations=[], relocation_count=nr))
        elif cmd == 2:
            if symtab is not None or size != 24:
                raise EvidenceError('duplicate/malformed symbol table')
            symtab = get('<4I', offset + 8)
        offset += size
    if offset != 32 + length or symtab is None:
        raise EvidenceError('missing or inconsistent symbol table')
    so, number, st, string_size = symtab
    bound(so, number * 16)
    bound(st, string_size)
    symbols = []
    for i in range(number):
        ix, typ, sec, desc, value = get('<IBBHQ', so + 16 * i)
        if ix >= string_size:
            raise EvidenceError('invalid symbol string offset')
        end = data.find(b'\0', st + ix, st + string_size)
        if end < 0:
            raise EvidenceError('unterminated symbol name')
        name = data[st + ix:end].decode('utf-8')
        if typ & 0xE0:
            continue
        if typ & 14 == 14 and not 1 <= sec <= len(sections):
            raise EvidenceError('invalid section symbol')
        symbols.append(dict(name=name, type=typ, section=sec, address=value))
    return dict(sections=sections, symbols=symbols)


def function_range(macho, symbol):
    section = macho['sections'][symbol['section'] - 1]
    start = symbol['address']
    following = [s['address'] for s in macho['symbols'] if s['section'] == symbol['section']
        and s['type'] & 14 == 14 and s['address'] > start
        and s['name'].startswith('_') and not s['name'].startswith('_L')]
    end = min(following + [section['address'] + section['size']])
    if not section['backed'] or not section['executable'] or start % 4 or end <= start or (end - start) % 4:
        raise EvidenceError('invalid executable symbol range: ' + symbol['name'])
    if not section['address'] <= start < end <= section['address'] + section['size']:
        raise EvidenceError('symbol outside its code section')
    return section, start, end


def direct_target(word, pc):
    if word & 0x7C000000 != 0x14000000:
        return None
    immediate = word & 0x3FFFFFF
    if immediate & 0x2000000:
        immediate -= 0x4000000
    return pc + 4 * immediate


def scan_function(rows, address_in_data):
    """Conservative local value tracking. Unknown zero destinations block PASS.

    This deliberately does not infer safety from the presence of a branch or
    helper name. Nonempty legacy code has no generic guard exemption.
    """
    registers = {'sp': ('stack', 0), 'x29': ('unknown', 0)}
    findings, writes = [], []

    def reg(s):
        s = s.strip().lower()
        return 'x' + s[1:] if re.fullmatch(r'w\d+', s) else s

    def val(s):
        s = reg(s)
        if s in ('xzr', 'wzr'):
            return ('constant', 0)
        if s.startswith('#'):
            try:
                return ('constant', int(s[1:], 0))
            except ValueError:
                return ('unknown', 0)
        return registers.get(s, ('unknown', 0))

    def shifted(parts, pos):
        found = re.search(r'lsl\s*#(\d+)', ','.join(parts[pos:]))
        return int(found.group(1)) if found else 0

    for row in rows:
        op = row['mnemonic']
        args = row['operands'].split(';', 1)[0].strip()
        parts = [p.strip() for p in args.split(',')]
        dst = reg(parts[0]) if parts else ''
        handled = False
        if op in ('mov', 'movz', 'movn') and len(parts) >= 2:
            kind, value = val(parts[1])
            if kind == 'constant':
                value <<= shifted(parts, 2)
                if op == 'movn':
                    value = ~value & ((1 << (32 if parts[0].startswith('w') else 64)) - 1)
            registers[dst] = (kind, value)
            handled = True
        elif op == 'movk' and len(parts) >= 2:
            kind, previous = registers.get(dst, ('unknown', 0))
            vk, value = val(parts[1])
            shift = shifted(parts, 2)
            registers[dst] = ('constant', (previous & ~(65535 << shift)) | value << shift) if kind == vk == 'constant' else ('unknown', 0)
            handled = True
        elif op in ('adr', 'adrp'):
            word, pc = row['word'], row['address']
            imm = ((word >> 5) & 0x7FFFF) << 2 | ((word >> 29) & 3)
            if imm & 0x100000:
                imm -= 0x200000
            value = ((pc & ~4095) + (imm << 12)) if op == 'adrp' else pc + imm
            registers[dst] = ('constant', value)
            handled = True
        elif op in ('add', 'sub') and len(parts) >= 3:
            kind, value = val(parts[1]); ik, iv = val(parts[2])
            registers[dst] = (kind, value + (iv << shifted(parts, 3)) * (1 if op == 'add' else -1)) if ik == 'constant' else ('unknown', 0)
            handled = True
        memory = re.search(r'\[([xw]\d+|sp)(?:,\s*#(-?0x[\da-f]+|-?\d+))?\]', args)
        if memory:
            base, displacement = memory.groups()
            vk, address = val(base)
            address += int(displacement or '0', 0)
            known_data = vk == 'constant' and address_in_data(address)
            store = old_gate_is_store(op)
            if store:
                source_parts = args[:args.index('[')].rstrip(', ').split(',')
                if op.startswith(('stxr', 'stlxr')):
                    source_parts = source_parts[1:]
                source_values = [val(x) for x in source_parts]
                zero = any(v == ('constant', 0) for v in source_values)
                maybe_zero = zero or any(v[0] == 'unknown' for v in source_values)
                category = 'stack' if vk == 'stack' else 'data_global' if known_data else 'unresolved'
                if vk == 'constant' and address <= PS_HOLD < address + (8 if parts[0].startswith('x') else 4):
                    category = 'PS_HOLD'
                entry = dict(address=row['address'], instruction=row['raw_line'], zero=zero,
                             destination=category, resolved_address=address if vk == 'constant' else None)
                writes.append(entry)
                if category == 'PS_HOLD' or (maybe_zero and category == 'unresolved'):
                    findings.append(dict(entry, reason='physical PS_HOLD store' if category == 'PS_HOLD' else 'possible zero write through an unproven pointer'))
            elif op.startswith(('ldr', 'ldur', 'ldar', 'ldax', 'ldxr', 'ldp')):
                registers[dst] = ('unknown', 0)
                if op == 'ldp' and len(parts) > 1:
                    registers[reg(parts[1])] = ('unknown', 0)
                handled = True
        elif old_gate_is_store(op):
            findings.append(dict(address=row['address'], instruction=row['raw_line'],
                                 reason='unsupported store addressing'))
        if op in ('bl', 'blr') or op.startswith('blra'):
            for i in range(19):
                registers['x' + str(i)] = ('unknown', 0)
        elif not handled and re.fullmatch(r'[wx]\d+', parts[0] if parts else '') and op not in ('cmp', 'cmn', 'tst', 'ccmp', 'ccmn', 'cbz', 'cbnz', 'tbz', 'tbnz', 'br', 'ret') and not old_gate_is_store(op):
            registers[dst] = ('unknown', 0)
        # Merge points can invalidate a linear value. Discard values written
        # only on one predecessor rather than use them to certify a store.
        if op == 'b' or op.startswith('b.') or op in ('cbz', 'cbnz', 'tbz', 'tbnz'):
            registers = {k: v for k, v in registers.items() if v[0] == 'stack'}
            registers['sp'] = ('stack', 0)
    return writes, findings


def old_gate_is_store(op):
    return old_gate().is_store(op)


def audit(kernel_path, require_dry_run=False, backend='auto'):
    started = time.monotonic()
    report = dict(schema_version=1, scope='linked machine_routines/PSHOLD symbols and direct exit entry points',
        kernel={'path': str(Path(kernel_path).resolve())}, require_dry_run=require_dry_run,
        checks=[], tools=[], functions=[], related_symbols=[], legacy_v142_exception=False,
        limitations=['Static evidence only; no device access or hardware shutdown claim.',
            'Unknown zero-write pointers, missing symbols, incomplete disassembly or novel call targets block PASS.',
            'The v142 legacy exception requires the exact full known-good SHA-256 and never applies to production.',
            'CI/source provenance and unrelated code remain separate acceptance requirements.'])

    def check(name, status, message, **details):
        report['checks'].append(dict(name=name, status=status, message=message, **details))

    def run(args):
        result = subprocess.run(args, capture_output=True, text=True, timeout=45)
        report['tools'].append(dict(argv=args, returncode=result.returncode, stdout_sha256=sha(result.stdout.encode()),
                                    stderr=result.stderr, stdout=result.stdout))
        if result.returncode:
            raise EvidenceError('tool failed: ' + ' '.join(args))
        return result.stdout

    try:
        gate = old_gate()
        data = Path(kernel_path).read_bytes()
        report['kernel'].update(size=len(data), sha256=sha(data))
        macho = read_linked(data)
        check('linked-arm64', 'PASS', 'bounded Mach-O MH_EXECUTE tables parsed')
        nm = shutil.which('nm') or shutil.which('llvm-nm')
        if not nm:
            raise EvidenceError('nm unavailable')
        nm_rows = gate.parse_nm(run([nm, '-n', str(Path(kernel_path).resolve())]))
        expected = Counter((s['name'], None if s['type'] & 14 == 0 and s['address'] == 0 else s['address']) for s in macho['symbols'])
        actual = Counter((s['name'], s['address']) for s in nm_rows)
        if expected != actual:
            raise EvidenceError('nm -n differs from non-STAB nlist records')
        check('nm-parity', 'PASS', 'nm matches complete non-STAB symbol table', count=len(nm_rows))
        symbols = [s for s in macho['symbols'] if s['section'] and s['type'] & 14 == 14]
        for name in CORE:
            found = [s for s in symbols if s['name'] == name]
            if len(found) != 1:
                raise EvidenceError('missing/ambiguous required symbol ' + name)
            function_range(macho, found[0])
        report['related_symbols'] = [s for s in symbols if 'pshold' in s['name'].lower() or s['name'] in CORE + ('_PE_halt_restart',)]
        def core_name(name):
            return any(name == x or name.startswith((x + '.', x + '$')) for x in CORE)
        selected = [s for s in symbols if core_name(s['name']) or gate.is_target(s['name']) or re.match(r'^_y35a_pshold_', s['name'])]
        selected = [s for s in selected if macho['sections'][s['section'] - 1]['executable']]
        if not any('pshold' in s['name'] for s in report['related_symbols']):
            raise EvidenceError('PSHOLD inventory absent; stripping cannot prove safety')
        slots = [s for s in symbols if s['name'] == '_PE_halt_restart']
        if len(slots) != 1:
            raise EvidenceError('missing/ambiguous PE_halt_restart callback slot')
        slot = slots[0]; section = macho['sections'][slot['section'] - 1]
        if section['executable']:
            selected.append(slot)
        else:
            off = section['offset'] + slot['address'] - section['address']
            pointer = struct.unpack_from('<Q', data, off)[0] if section['backed'] else 0
            report['PE_halt_restart_callback'] = dict(address=slot['address'], initial_pointer=pointer,
                interpretation='runtime callback slot; _PEHaltRestart is the executable wrapper')
            if pointer:
                matches = [s for s in symbols if s['address'] == pointer and macho['sections'][s['section'] - 1]['executable']]
                if not matches:
                    raise EvidenceError('nonzero PE_halt_restart pointer has no auditable function')
                selected += matches[:1]
        llvm = shutil.which('llvm-objdump')
        if not llvm and shutil.which('xcrun'):
            candidate = subprocess.run(['xcrun', '--find', 'llvm-objdump'], capture_output=True, text=True, timeout=15)
            if candidate.returncode == 0:
                llvm = candidate.stdout.strip()
        names = sorted({s['name'] for s in selected})
        instructions = {}
        if backend != 'otool' and llvm:
            text = run([llvm, '-d', '--disassemble-symbols=' + ','.join(names), str(Path(kernel_path).resolve())])
            instructions = gate.parse_disassembly(text)
            report['backend'] = 'llvm-objdump'
        elif shutil.which('otool'):
            for segment, section in sorted({(macho['sections'][s['section'] - 1]['segment'], macho['sections'][s['section'] - 1]['name']) for s in selected}):
                text = run([shutil.which('otool'), '-vV', '-s', segment, section, str(Path(kernel_path).resolve())])
                text = re.sub(r'Contents of \(([^)]+)\) section', r'(\1) section', text)
                instructions.update(gate.parse_disassembly(text))
            report['backend'] = 'otool-explicit-executable-sections'
        else:
            raise EvidenceError('llvm-objdump/otool unavailable')
        baseline = sha(data) == V142_SHA and not require_dry_run
        report['legacy_v142_exception'] = baseline
        by_address = {s['address']: s['name'] for s in symbols}
        def is_data(address):
            return any(not s['executable'] and s['address'] <= address < s['address'] + s['size'] for s in macho['sections'])
        for symbol in selected:
            section, start, end = function_range(macho, symbol)
            if section['relocation_count']:
                raise EvidenceError('linked executable code contains unresolved section relocations')
            rows, raw = [], bytearray()
            for pc in range(start, end, 4):
                row = instructions.get((section['name'], pc))
                if row is None or row['mnemonic'] in ('.long', '.word', '<unknown>'):
                    raise EvidenceError('incomplete instruction coverage at ' + hex(pc))
                offset = section['offset'] + pc - section['address']
                word = struct.unpack_from('<I', data, offset)[0]
                if report['backend'] == 'llvm-objdump':
                    match = re.match(r'^\s*[\da-f]+:\s+((?:[\da-f]{2}\s+){4})', row['raw_line'])
                    if not match or bytes.fromhex(match.group(1)) != data[offset:offset + 4]:
                        raise EvidenceError('tool/raw instruction byte mismatch')
                raw += data[offset:offset + 4]
                rows.append(dict(row, word=word, direct_target=direct_target(word, pc)))
            writes, findings = scan_function(rows, is_data)
            entry = dict(name=symbol['name'], start=start, end=end, instruction_count=len(rows),
                bytes_sha256=sha(raw), instructions=rows, writes=writes, findings=findings)
            report['functions'].append(entry)
            if gate.is_target(symbol['name']):
                words = list(struct.unpack('<' + 'I' * (len(raw) // 4), raw))
                empty = gate.SAFE_WORDS.get(words[0]) == 'ret' and all(gate.SAFE_WORDS.get(w) == 'nop' for w in words[1:])
                check('original-empty-stub:' + symbol['name'], 'PASS' if empty else 'PASS' if baseline else 'FAIL',
                      'original gate RET/NOP, no stores/calls/relocations criterion' if empty else 'legacy body only permitted for exact v142 baseline')
            status = 'PASS' if not findings or baseline else 'FAIL'
            check('zero-writes:' + symbol['name'], status,
                  'exact v142 known-good legacy code' if findings and baseline else 'no unproven PSHOLD zero write' if not findings else 'potential PSHOLD write cannot be certified safe', findings=findings)
            if require_dry_run and symbol['name'] == '_halt_all_cpus':
                allowed = {'_printf', '_PEHaltRestart'}
                targets = [by_address.get(r['direct_target'], '') for r in rows if r['mnemonic'] == 'bl']
                extra = [x for x in targets if x not in allowed and not gate.is_target(x)]
                extra += [r['raw_line'] for r in rows if r['mnemonic'] in ('br', 'blr') or r['mnemonic'].startswith(('bra', 'blra'))]
                extra += [r['raw_line'] for r in rows if r['mnemonic'] == 'b' and not start <= (r['direct_target'] or 0) < end]
                check('dry-run-halt-call-surface', 'FAIL' if extra else 'PASS',
                      'only platform notification and an audited empty legacy stub may be called', unexpected=extra)
        if not any(gate.is_target(s['name']) for s in selected):
            check('legacy-inline-coverage', 'PASS', 'named stub absent; mandatory linked halt_all_cpus body was audited including inlined instructions')
        if require_dry_run and sha(data) == V142_SHA:
            check('production-no-v142', 'FAIL', 'v142 guarded legacy writer is not the v143 dry-run kernel')
        if Path(kernel_path).read_bytes() != data:
            check('input-stability', 'FAIL', 'kernel changed during audit')
        else:
            check('input-stability', 'PASS', 'kernel bytes unchanged')
    except (OSError, ValueError, UnicodeError, struct.error, subprocess.SubprocessError) as error:
        check('evidence', 'UNVERIFIED', str(error))
    states = {c['status'] for c in report['checks']}
    report['status'] = 'FAIL' if 'FAIL' in states else 'UNVERIFIED' if 'UNVERIFIED' in states else 'PASS'
    report['exit_code'] = {'PASS': 0, 'FAIL': 1, 'UNVERIFIED': 3}[report['status']]
    report['gate_permits'] = report['exit_code'] == 0
    report['elapsed_seconds'] = round(time.monotonic() - started, 3)
    return report


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--kernel', '--macho', required=True, type=Path)
    parser.add_argument('--require-dry-run', action='store_true')
    parser.add_argument('--backend', choices=('auto', 'llvm', 'otool'), default='auto')
    parser.add_argument('--json', nargs='?', const='-')
    args = parser.parse_args(argv)
    report = audit(args.kernel, args.require_dry_run, args.backend)
    payload = json.dumps(report, ensure_ascii=False, indent=2) + '\n'
    if args.json == '-':
        print(payload, end='')
    elif args.json:
        with Path(args.json).open('x') as stream:
            stream.write(payload)
        print(report['status'], report['kernel'].get('sha256'), args.json)
    else:
        print(report['status'], report['kernel'])
        for item in report['checks']:
            print(item['status'], item['name'], item['message'])
    return report['exit_code']


if __name__ == '__main__':
    sys.exit(main())
