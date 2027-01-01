#!/usr/bin/env python3
"""Conservative, standard-library-only Mach-O PSHOLD dry-run evidence gate.

Exit 0 = PASS; 1 = FAIL; 3 = UNVERIFIED. Only 0 permits this gate.
JSON: one compile_commands-style record (or an unambiguous list), with
object_sha256 added. TXT: a single complete compiler command, optionally
preceded by '# directory=...' and '# object_sha256=...' metadata. A bare
flag list is parsed but cannot prove compile provenance. Never runs a
compiler command from an input. Apple nm -a -n retains local symbols.

PASS certifies the specified function and compiler-named clones as empty
stubs, with no stores, calls or relocations. It is not a kernel release
verdict or a substitute for same-run CI/source/preprocessor provenance.
Absent/stripped/inlined symbols, unknown instructions, opaque arguments,
missing no-inline evidence and unbound objects do not produce PASS.
"""

import argparse
from collections import Counter
from datetime import datetime, timezone
import hashlib
import json
from pathlib import Path
import re
import shlex
import shutil
import struct
import subprocess
import sys

TARGET = 'y35a_try_pshold'
MACROS = ('CONFIG_Y35A_PSHOLD', 'CONFIG_Y35A_GOAL7_EXIT_DRY_RUN')
SOURCE_SUFFIX = '/osfmk/arm64/machine_routines.c'
SAFE_WORDS = {0xD65F03C0: 'ret', 0xD503201F: 'nop'}


class EvidenceError(ValueError):
    pass


def digest(data):
    return hashlib.sha256(data).hexdigest()


def check(report, name, status, message, **details):
    report['checks'].append(dict(name=name, status=status, message=message,
                                 details=details))


def read_macho(data):
    """Read nlist_64 and section relocations independently of tool text."""
    def unpack(fmt, offset):
        if offset < 0 or offset + struct.calcsize(fmt) > len(data):
            raise EvidenceError('truncated Mach-O structure')
        return struct.unpack_from(fmt, data, offset)

    def bounded(offset, size):
        if offset < 0 or size < 0 or offset + size > len(data):
            raise EvidenceError('Mach-O range outside file')

    magic, cpu, subtype, kind, ncmds, sizeofcmds, flags, _ = unpack('<8I', 0)
    if (magic, cpu, kind) != (0xFEEDFACF, 0x0100000C, 1):
        raise EvidenceError('requires thin little-endian arm64 MH_OBJECT, not archive/fat/LTO/kernel')
    if subtype & 0xFFFFFF:
        raise EvidenceError('only baseline arm64 subtype is supported')
    bounded(32, sizeofcmds)
    sections, symtab, offset = [], None, 32
    for _ in range(ncmds):
        cmd, size = unpack('<II', offset)
        if size < 8 or size % 8 or offset + size > 32 + sizeofcmds:
            raise EvidenceError('invalid load command bounds')
        if cmd == 0x19:
            if size < 72:
                raise EvidenceError('truncated LC_SEGMENT_64')
            nsects = unpack('<I', offset + 64)[0]
            if size != 72 + 80 * nsects:
                raise EvidenceError('invalid section table size')
            for index in range(nsects):
                values = unpack('<16s16sQQ8I', offset + 72 + index * 80)
                sect, seg, addr, length, fileoff, align, reloff, nreloc, sflags, _, _, _ = values
                decode = lambda value: value.split(b'\0', 1)[0].decode('ascii')
                section = dict(index=len(sections) + 1, segment=decode(seg),
                               name=decode(sect), address=addr, size=length,
                               offset=fileoff, flags=sflags, relocations=[])
                if sflags & 0xFF not in (1, 0xC, 0x12):
                    bounded(fileoff, length)
                bounded(reloff, nreloc * 8)
                for ri in range(nreloc):
                    raddr, bits = unpack('<II', reloff + ri * 8)
                    if raddr & 0x80000000:
                        raise EvidenceError('scattered/negative arm64 relocation unsupported')
                    if raddr >= length:
                        raise EvidenceError('relocation outside section')
                    section['relocations'].append(dict(offset=raddr, symbol_index=bits & 0xFFFFFF,
                        pcrel=(bits >> 24) & 1, length=(bits >> 25) & 3,
                        external=(bits >> 27) & 1, type=(bits >> 28) & 15))
                sections.append(section)
        elif cmd == 2:
            if symtab is not None or size != 24:
                raise EvidenceError('missing/duplicate/malformed LC_SYMTAB')
            symtab = unpack('<4I', offset + 8)
        offset += size
    if offset != 32 + sizeofcmds or symtab is None:
        raise EvidenceError('load command/symbol table evidence incomplete')
    symoff, count, stroff, strsize = symtab
    bounded(symoff, count * 16)
    bounded(stroff, strsize)
    symbols = []
    for index in range(count):
        strx, ntype, sect, desc, value = unpack('<IBBHQ', symoff + index * 16)
        if strx >= strsize:
            raise EvidenceError('invalid symbol string offset')
        end = data.find(b'\0', stroff + strx, stroff + strsize)
        if end == -1:
            raise EvidenceError('unterminated symbol name')
        name = data[stroff + strx:end].decode('utf-8', errors='strict')
        if ntype & 0xE0:
            raise EvidenceError('STAB debug symbols unsupported; cannot certify complete nm parity')
        if ntype & 0xE == 0xE and not (1 <= sect <= len(sections)):
            raise EvidenceError('invalid symbol section index')
        symbols.append(dict(index=index, name=name, type=ntype, section=sect,
                            description=desc, address=value))
    for section in sections:
        for relocation in section['relocations']:
            index = relocation['symbol_index']
            if relocation['type'] == 10:  # ARM64_RELOC_ADDEND carries an addend, not an index.
                relocation['target'] = 'addend:' + str(index)
            elif relocation['external']:
                if index >= len(symbols):
                    raise EvidenceError('relocation has invalid external symbol index')
                relocation['target'] = symbols[index]['name']
            else:
                if not 1 <= index <= len(sections):
                    raise EvidenceError('relocation has invalid local section index')
                relocation['target'] = sections[index - 1]['name']
    return dict(format='Mach-O 64-bit arm64 MH_OBJECT', cpu_subtype=subtype,
                header_flags=flags, sections=sections, symbols=symbols)


def parse_nm(text):
    records = []
    for line in text.splitlines():
        if not line.strip() or line.endswith(':'):
            continue
        match = re.fullmatch(r'\s*(?:([0-9a-fA-F]{1,16})\s+)?([A-Za-z?])\s+(.+?)\s*', line)
        if not match:
            raise EvidenceError('unrecognized nm row: ' + line)
        value, kind, name = match.groups()
        records.append(dict(address=int(value, 16) if value else None, type=kind, name=name))
    return records


def parse_disassembly(text):
    """Apple otool -tvV and LLVM objdump -dr, with or without raw bytes."""
    result, section = {}, None
    for line in text.splitlines():
        heading = re.search(r'^\(([^,]+),([^)]*)\) section', line)
        llvm_heading = re.match(r'Disassembly of section ([^:]+):', line)
        if heading:
            section = heading.group(2)
            continue
        if llvm_heading:
            section = llvm_heading.group(1).split(',')[-1]
            continue
        match = re.match(r'^\s*([0-9a-fA-F]{1,16})(?::|\s)\s*(.+)$', line)
        if not match or section is None:
            continue
        address, body = int(match.group(1), 16), match.group(2).strip()
        if re.match(r'(?:ARM64_RELOC|R_AARCH64)_', body) or body.startswith('<'):
            continue
        body = re.sub(r'^(?:[0-9a-fA-F]{2}\s+){4}', '', body)
        body = re.sub(r'^[0-9a-fA-F]{8}\s+', '', body)
        parts = body.split(None, 1)
        if not parts or not re.fullmatch(r'[A-Za-z.][A-Za-z0-9_.]*', parts[0]):
            raise EvidenceError('undecodable instruction row: ' + line)
        key = (section, address)
        if key in result:
            raise EvidenceError('duplicate disassembly address')
        result[key] = dict(address=address, mnemonic=parts[0].lower(),
                           operands=parts[1] if len(parts) > 1 else '', raw_line=line)
    return result


def parse_relocations(text, backend, sections):
    result, section = [], None
    for line in text.splitlines():
        apple = re.match(r'Relocation information \(([^,]+),([^)]*)\) (\d+) entries', line)
        llvm = re.match(r'RELOCATION RECORDS FOR \[([^]]+)\]:', line)
        if apple:
            section = apple.group(2)
            continue
        if llvm:
            section = llvm.group(1).split(',')[-1]
            continue
        row = re.match(r'^\s*([0-9a-fA-F]{8,16})\s+(.+)$', line)
        if row and section is not None:
            result.append((section, int(row.group(1), 16)))
    names = [s['name'] for s in sections]
    if len(names) != len(set(names)):
        raise EvidenceError('duplicate section names make text relocation evidence ambiguous')
    expected = Counter((s['name'], r['offset']) for s in sections for r in s['relocations'])
    if Counter(result) != expected:
        raise EvidenceError('text relocation offsets/counts differ from complete Mach-O tables')
    return result


def path_from(value, directory):
    path = Path(value)
    return (path if path.is_absolute() else directory / path).resolve()


def option_values(args, option):
    values = []
    for index, arg in enumerate(args):
        if arg == option:
            if index + 1 >= len(args):
                raise EvidenceError('missing argument after ' + option)
            values.append(args[index + 1])
        elif option == '-o' and arg.startswith('-o') and len(arg) > 2:
            values.append(arg[2:])
    return values


def load_compile_record(path, obj):
    data = path.read_bytes()
    text = data.decode('utf-8')
    if path.suffix.lower() == '.json' or text.lstrip().startswith(('{', '[')):
        payload = json.loads(text)
        records = payload if isinstance(payload, list) else [payload]
        if records and all(isinstance(x, str) for x in records):
            records = [dict(arguments=records)]
        if not records or not all(isinstance(x, dict) for x in records):
            raise EvidenceError('JSON must contain a compile record, array of records, or argv')
    else:
        metadata, command = {}, []
        for line in text.splitlines():
            if line.startswith('# '):
                key, sep, value = line[2:].partition('=')
                if sep:
                    metadata[key.strip()] = value.strip()
            elif line.strip():
                command.append(line)
        metadata['command'] = '\n'.join(command)
        records = [metadata]
    prepared = []
    for record in records:
        directory = Path(record.get('directory', str(path.parent))).resolve()
        args = record.get('arguments')
        if args is None:
            command = record.get('command', '')
            if not isinstance(command, str):
                raise EvidenceError('compiler command must be a string')
            args = shlex.split(command)
        if not isinstance(args, list) or not all(isinstance(a, str) for a in args) or not args:
            raise EvidenceError('missing compiler argv/command')
        outputs = option_values(args, '-o')
        matches = len(outputs) == 1 and path_from(outputs[0], directory) == obj
        prepared.append((record, directory, args, matches))
    selected = [item for item in prepared if item[3]]
    if len(prepared) == 1:
        selected = prepared
    if len(selected) != 1:
        raise EvidenceError('compile records do not uniquely bind this output object')
    return data, selected[0]


def audit_flags(report, path, obj, object_hash):
    if path is None or not path.is_file():
        check(report, 'compile-flags', 'UNVERIFIED', 'compile-flags file is missing')
        return
    try:
        data, (record, directory, args, output_matches) = load_compile_record(path, obj)
        report['compile_flags'] = dict(path=str(path), sha256=digest(data),
            record=record, arguments=args, directory=str(directory))
        if record.get('compiler_returncode', 0) != 0:
            check(report, 'compile-success', 'FAIL', 'compiler receipt records a failure')
        opaque = [a for a in args if a.startswith(('@', '-Wp,', '-Xclang', '-Xpreprocessor',
                                                   '--config', '-mllvm'))
                  or a in (';', '&&', '||', '|', '>', '>>', '<', '2>')]
        check(report, 'transparent-arguments', 'UNVERIFIED' if opaque else 'PASS',
              'opaque compiler options require expanded evidence' if opaque else 'argv has no opaque preprocessor options',
              opaque=opaque)
        compiler_ok = re.fullmatch(r'(?:.*-)?clang(?:-[0-9]+)?', Path(args[0]).name) is not None
        check(report, 'compiler-command', 'PASS' if compiler_ok else 'UNVERIFIED',
              'receipt must contain a direct clang invocation; expand wrappers first', compiler=args[0])
        targets = option_values(args, '-target') + option_values(args, '--target')
        targets += [a.split('=', 1)[1] for a in args if a.startswith('--target=')]
        arches = option_values(args, '-arch')
        target_ok = ((len(targets) == 1 and re.fullmatch(r'arm64-apple-ios[0-9.]+', targets[0]))
                     or (not targets and arches == ['arm64']))
        if arches and arches != ['arm64']:
            target_ok = False
        check(report, 'compile-architecture', 'PASS' if target_ok else 'UNVERIFIED',
              'require one arm64 iOS target or -arch arm64, consistent with object identity',
              targets=targets, arches=arches)
        definitions = {name: [] for name in MACROS}
        i = 0
        while i < len(args):
            arg = args[i]
            prefix = arg[:2]
            if prefix in ('-D', '-U'):
                if len(arg) == 2:
                    i += 1
                    if i == len(args):
                        raise EvidenceError('incomplete macro option')
                    token = args[i]
                else:
                    token = arg[2:]
                name, sep, value = token.partition('=')
                if name in definitions:
                    definitions[name].append(value if prefix == '-D' and sep else
                                             '1' if prefix == '-D' else 'UNDEFINED')
            i += 1
        report['compile_flags']['required_definitions'] = definitions
        for name, values in definitions.items():
            # Repeated/conflicting definitions are rejected, even if the last looks safe.
            ok = len(values) == 1 and re.fullmatch(r'(?:1|0[xX]0*1)[uUlL]*', values[0]) is not None
            check(report, 'macro:' + name, 'PASS' if ok else 'FAIL',
                  'macro must be explicitly and unambiguously 1', values=values)
        inline_options = [a for a in args if a in ('-fno-inline', '-fno-inline-functions',
            '-finline', '-finline-functions', '-finline-hint-functions') or a.startswith('-flto')]
        inline_ok = ('-fno-inline' in inline_options and '-fno-inline-functions' in inline_options
                     and not any(a in ('-finline', '-finline-functions', '-finline-hint-functions')
                                 or a.startswith('-flto') for a in inline_options))
        check(report, 'no-inline-no-lto', 'PASS' if inline_ok else 'UNVERIFIED',
              'require -fno-inline and -fno-inline-functions with no enabling inline/LTO options',
              options=inline_options)
        sources = [a for a in args if a.endswith(('.c', '.cc', '.cpp', '.m', '.mm', '.s', '.S'))]
        source_ok = len(sources) == 1 and str(path_from(sources[0], directory)).endswith(SOURCE_SUFFIX)
        if 'file' in record:
            source_ok = source_ok and path_from(record['file'], directory) == path_from(sources[0], directory)
        command_ok = source_ok and output_matches and '-c' in args
        check(report, 'source-output-binding', 'PASS' if command_ok else 'UNVERIFIED',
              'require one osfmk/arm64/machine_routines.c -c command bound to this -o output',
              sources=sources, output_matches=output_matches)
        supplied_hash = record.get('object_sha256')
        hash_status = 'UNVERIFIED' if not supplied_hash else 'PASS' if supplied_hash == object_hash else 'FAIL'
        check(report, 'compile-object-sha256', hash_status,
              'compile receipt must bind the exact object SHA-256', supplied=supplied_hash, actual=object_hash)
    except (OSError, ValueError, TypeError, IndexError, KeyError) as error:
        check(report, 'compile-flags-parse', 'UNVERIFIED', str(error))


def run_tool(report, args):
    result = subprocess.run(args, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                            text=True, encoding='utf-8', errors='replace', check=False)
    record = dict(argv=args, returncode=result.returncode, stdout=result.stdout, stderr=result.stderr)
    report['tools'].append(record)
    if result.returncode:
        raise EvidenceError('tool failed: ' + ' '.join(args))
    return result.stdout


def is_target(name):
    return re.fullmatch(r'_?y35a_try_pshold(?:[.$].+)?', name) is not None


def is_store(mnemonic):
    return mnemonic.startswith(('st', 'cas', 'swp', 'ldadd', 'ldclr', 'ldeor',
                                'ldset', 'ldsmax', 'ldsmin', 'ldumax', 'ldumin'))


def audit_targets(report, macho, data, instructions):
    targets = [s for s in macho['symbols'] if is_target(s['name'])]
    report['targets'] = []
    if not targets:
        check(report, 'target-symbols', 'UNVERIFIED',
              'no target symbol; optimization/stripping/inline removal cannot prove absence of MMIO')
        return
    check(report, 'target-symbols', 'PASS', 'all target names and compiler-named clones will be checked',
          names=[s['name'] for s in targets])
    for symbol in targets:
        name, start = symbol['name'], symbol['address']
        if symbol['type'] & 0xE != 0xE or not symbol['section']:
            check(report, 'function:' + name, 'UNVERIFIED', 'target is not a defined section symbol')
            continue
        section = macho['sections'][symbol['section'] - 1]
        if (section['segment'], section['name']) != ('__TEXT', '__text'):
            check(report, 'function:' + name, 'UNVERIFIED', 'unsupported target code section')
            continue
        # Ignore temporary/basic-block labels as boundaries: they must not hide stores.
        following = [s['address'] for s in macho['symbols'] if s['section'] == symbol['section']
                     and s['type'] & 0xE == 0xE and s['address'] > start
                     and s['name'].startswith('_') and not s['name'].startswith('_L')]
        end = min(following + [section['address'] + section['size']])
        offset = section['offset'] + start - section['address']
        if start < section['address'] or end <= start or (end - start) % 4 or start % 4:
            check(report, 'function:' + name, 'UNVERIFIED', 'invalid/empty/unaligned function range')
            continue
        raw = data[offset:offset + end - start]
        target_relocs = [r for r in section['relocations'] if start <= section['address'] + r['offset'] < end]
        target = dict(name=name, start=start, end=end, bytes_hex=raw.hex(),
                      relocations=target_relocs, instructions=[])
        report['targets'].append(target)
        stores, transfers, unknown, missing = [], [], [], []
        words = []
        for delta in range(0, len(raw), 4):
            address = start + delta
            word = struct.unpack_from('<I', raw, delta)[0]
            words.append(word)
            instruction = instructions.get((section['name'], address))
            if instruction is None:
                missing.append(address)
                continue
            target['instructions'].append(dict(instruction, word_hex=f'{word:08x}'))
            op = instruction['mnemonic']
            if is_store(op):
                stores.append(instruction)
            elif op in ('bl', 'blr', 'b', 'br') or op.startswith(('blra', 'bra')):
                transfers.append(instruction)
            elif word not in SAFE_WORDS or op != SAFE_WORDS[word]:
                unknown.append(instruction)
        check(report, 'instruction-coverage:' + name, 'UNVERIFIED' if missing else 'PASS',
              'every four-byte slot must be decoded in the full symbol range', missing_addresses=missing)
        check(report, 'no-memory-writes:' + name, 'FAIL' if stores else 'PASS',
              'all store/atomic-RMW instructions are forbidden in this empty dry-run stub', instructions=stores)
        check(report, 'no-calls-or-tail-transfers:' + name, 'FAIL' if transfers else 'PASS',
              'all calls and tail transfers are rejected; no unaudited MMIO writer is allowed', instructions=transfers)
        check(report, 'no-target-relocations:' + name, 'FAIL' if target_relocs else 'PASS',
              'empty stub must have zero code relocations, including MMIO helper references', relocations=target_relocs)
        empty = bool(words) and words[0] == 0xD65F03C0 and all(w == 0xD503201F for w in words[1:])
        check(report, 'raw-empty-stub:' + name, 'PASS' if empty and not unknown and not missing else 'UNVERIFIED',
              'PASS requires raw RET x30 followed only by NOP padding; unknown code is never accepted',
              unknown_instructions=unknown)


def audit(object_path, flags_path):
    obj = Path(object_path).resolve()
    flags = Path(flags_path).resolve() if flags_path else None
    report = dict(schema_version=1, generated_at=datetime.now(timezone.utc).isoformat(),
        scope='single-object v4 empty PSHOLD stub and named clones; not complete Phase 2 acceptance',
        object=dict(path=str(obj)), compile_flags=None, tools=[], checks=[],
        limitations=[
            'Compiler receipts and object hashes must come from the same trusted CI run.',
            'Source/header macro redefinitions require separate preprocessed-source evidence.',
            'Absent symbols cannot certify inlined callers; this gate returns UNVERIFIED.',
            'Ordinary stores in unrelated machine_routines functions are outside this function gate.',
            'Final kernel, aux objects, source mutex and original AWS-IU gate still require CI validation.'])
    data = None
    try:
        data = obj.read_bytes()
        report['object'].update(sha256=digest(data), size=len(data))
    except OSError as error:
        check(report, 'object-input', 'UNVERIFIED', str(error))
    audit_flags(report, flags, obj, digest(data) if data is not None else None)
    if data is not None:
        try:
            macho = read_macho(data)
            report['object']['macho'] = macho
            check(report, 'object-identity', 'PASS', macho['format'])
            nm = shutil.which('nm') or shutil.which('llvm-nm')
            if not nm:
                raise EvidenceError('nm/llvm-nm unavailable; full symbol table cannot be verified')
            symbols = parse_nm(run_tool(report, [nm, '-a', '-n', str(obj)]))
            expected = Counter((s['name'], None if s['type'] & 0xE == 0 and s['address'] == 0
                                else s['address']) for s in macho['symbols'])
            actual = Counter((s['name'], s['address']) for s in symbols)
            if actual != expected:
                raise EvidenceError('full nm output differs from Mach-O nlist table (possibly stripped/filtered)')
            report['nm_symbols'] = symbols
            check(report, 'complete-nm', 'PASS', 'nm -a -n matches every Mach-O nlist record, including static symbols', count=len(symbols))
            decoded, last_error = None, None
            for backend, tool in (('apple', shutil.which('otool')), ('llvm', shutil.which('llvm-objdump'))):
                if not tool:
                    continue
                try:
                    disasm = run_tool(report, [tool, '-tvV' if backend == 'apple' else '-dr', str(obj)])
                    relocs = run_tool(report, [tool, '-rv' if backend == 'apple' else '-r', str(obj)])
                    decoded = parse_disassembly(disasm)
                    parse_relocations(relocs, backend, macho['sections'])
                    report['disassembly_backend'] = backend
                    break
                except (OSError, EvidenceError) as error:
                    decoded, last_error = None, str(error)
            if decoded is None:
                raise EvidenceError(last_error or 'otool/llvm-objdump unavailable')
            check(report, 'complete-relocations', 'PASS', 'full tool relocation offsets/counts match every section table')
            audit_targets(report, macho, data, decoded)
        except (OSError, ValueError, UnicodeError, struct.error) as error:
            check(report, 'object-evidence', 'UNVERIFIED', str(error))
        try:
            unchanged = obj.read_bytes() == data
            check(report, 'object-stability', 'PASS' if unchanged else 'FAIL', 'object bytes unchanged across evidence collection')
        except OSError as error:
            check(report, 'object-stability', 'FAIL', str(error))
    if flags and report['compile_flags']:
        try:
            unchanged = digest(flags.read_bytes()) == report['compile_flags']['sha256']
            check(report, 'compile-record-stability', 'PASS' if unchanged else 'FAIL', 'compile receipt unchanged across collection')
        except OSError as error:
            check(report, 'compile-record-stability', 'FAIL', str(error))
    states = {c['status'] for c in report['checks']}
    report['status'] = 'FAIL' if 'FAIL' in states else 'UNVERIFIED' if 'UNVERIFIED' in states else 'PASS'
    report['exit_code'] = {'PASS': 0, 'FAIL': 1, 'UNVERIFIED': 3}[report['status']]
    report['gate_permits'] = report['status'] == 'PASS'
    return report


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--object', required=True, help='actual arm64 Mach-O machine_routines.o')
    parser.add_argument('--compile-flags', help='JSON/TXT compile receipt; missing evidence blocks PASS')
    parser.add_argument('--json', nargs='?', const='-', metavar='PATH', help='full audit JSON to stdout or a NEW file')
    args = parser.parse_args(argv)
    report = audit(args.object, args.compile_flags)
    payload = json.dumps(report, ensure_ascii=False, indent=2, sort_keys=True) + '\n'
    if args.json == '-':
        sys.stdout.write(payload)
    elif args.json:
        try:
            with Path(args.json).open('x', encoding='utf-8') as stream:
                stream.write(payload)
        except OSError as error:
            print('FAIL: cannot create audit JSON: ' + str(error), file=sys.stderr)
            return 1
        print(report['status'] + ': audit JSON written to ' + args.json)
    else:
        print(report['status'] + ': ' + str(report['object']['path']))
        for entry in report['checks']:
            print(entry['status'] + ' ' + entry['name'] + ': ' + entry['message'])
    return report['exit_code']


if __name__ == '__main__':
    sys.exit(main())
