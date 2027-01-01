#!/usr/bin/env python3
"""Retain actual native objects and source evidence without rebuilding them."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import shutil
import subprocess
import sys


def compiler_evidence(run_root, output, objects, records):
    log = run_root / 'logs/build.log'
    lines = log.read_text(errors='replace').splitlines() if log.is_file() else []
    (output / 'compile-log-excerpts.txt').write_text(chr(10).join(
        line for line in lines if 'machine_routines.c' in line or '/kern/debug.c' in line) + chr(10))
    if records is None or not records.is_dir():
        return [dict(status='UNVERIFIED', reason='actual compiler recording directory is missing')]
    shutil.copytree(records, output / 'compiler-records')
    invocations = [json.loads(path.read_text()) for path in sorted(records.glob('*.json'))]
    results = []
    for obj in objects:
        matches = [r for r in invocations if r.get('output') == str(obj.resolve()) and 'arguments' in r]
        if len(matches) != 1:
            results.append(dict(object=str(obj), status='UNVERIFIED', reason='actual compiler command is absent or ambiguous', count=len(matches)))
            continue
        record = matches[0]
        flags = output / (obj.stem + '-compile-flags.json')
        flags.write_text(json.dumps(record, indent=2) + chr(10))
        preparation = record.get('preprocessor', {})
        path = Path(preparation.get('source', 'absent-preprocessor-output'))
        preprocessed = path.read_text(errors='replace') if path.is_file() else ''
        macros = re.findall(r'^#define Y35A_DIAG_RESERVE\s+(.+)$', preprocessed, re.MULTILINE)
        reserve_ok = (obj.name != 'debug.o' or
                      len(macros) == 1 and re.fullmatch(r'0[xX]0*1000[uUlL]*', macros[0]) is not None)
        actual = hashlib.sha256(obj.read_bytes()).hexdigest()
        ok = (record.get('compiler_returncode') == 0 and record.get('object_sha256') == actual
              and preparation.get('returncode') == 0 and path.is_file()
              and hashlib.sha256(path.read_bytes()).hexdigest() == preparation.get('source_sha256')
              and reserve_ok)
        results.append(dict(object=str(obj), compile_flags=str(flags),
            preprocessor_returncode=preparation.get('returncode'), diag_reserve_definitions=macros,
            object_sha256=actual, diag_reserve_4096=reserve_ok if obj.name == 'debug.o' else None,
            status='PASS' if ok else 'UNVERIFIED'))
    return results


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--run-root', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--compile-records', type=Path)
    parser.add_argument('--manifest', type=Path)
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=False)
    records = []
    objects = []
    for pattern in ('machine_routines.o', 'debug.o', 'machine_routines.c', 'debug.c',
                    'machine_routines.i', 'debug.i'):
        for source in sorted(args.run_root.rglob(pattern)):
            if not source.is_file():
                continue
            relative = source.relative_to(args.run_root)
            target = args.output / relative
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(source, target)
            records.append(dict(path=str(relative), sha256=hashlib.sha256(source.read_bytes()).hexdigest(),
                                bytes=source.stat().st_size))
            if source.suffix == '.o':
                objects.append(source)
                for name, flags in [('nm', ['nm', '-a', '-n']),
                                    ('disassembly', ['otool', '-tvV']),
                                    ('relocations', ['otool', '-rv'])]:
                    cmd = ['xcrun', *flags, str(source)]
                    result = subprocess.run(cmd, capture_output=True, text=True)
                    target.with_suffix('.' + name + '.txt').write_text(result.stdout + result.stderr)
                    records.append(dict(argv=cmd, returncode=result.returncode))
    machines = [r for r in records if Path(r.get('path', '')).name == 'machine_routines.o']
    compilation = compiler_evidence(args.run_root, args.output, objects, args.compile_records)
    gate_results = []
    root = Path(__file__).resolve().parents[2]
    manifest = json.loads(args.manifest.read_text()) if args.manifest else {}
    profile = manifest.get('pshold_gate', {})
    patch = root / profile.get('patch', 'patches/xnu/native-y35a-pshold-v3-default-on.patch')
    if profile and hashlib.sha256(patch.read_bytes()).hexdigest() != profile.get('patch_sha256'):
        raise SystemExit('selected PSHOLD patch differs from manifest binding')
    for machine in [p for p in objects if p.name == 'machine_routines.o']:
        commands = [
            ('original-iu', [sys.executable, str(root / 'scripts/ci/check_goal57_obj_and_mutex.py'),
                '--source-root', str(root), '--pshold-patch',
                str(patch),
                '--object', str(machine), '--report-json', str(args.output / 'original-iu.json')]),
            ('pshold-object', [sys.executable, str(root / 'scripts/ci/gate_v143_pshold_object.py'),
                '--object', str(machine), '--compile-flags', str(args.output / 'machine_routines-compile-flags.json'),
                '--json', str(args.output / 'pshold-object.json')]),
        ]
        for name, command in commands:
            result = subprocess.run(command, capture_output=True, text=True)
            (args.output / (name + '.stdout')).write_text(result.stdout)
            (args.output / (name + '.stderr')).write_text(result.stderr)
            gate_results.append(dict(name=name, argv=command, returncode=result.returncode))
    tools_ok = all(r['returncode'] == 0 for r in records if 'returncode' in r)
    compilation_ok = (sorted(p.name for p in objects) == ['debug.o', 'machine_routines.o']
                      and len(compilation) == len(objects)
                      and all(r['status'] == 'PASS' for r in compilation))
    gates_ok = len(machines) == 1 and len(gate_results) == 2 and all(r['returncode'] == 0 for r in gate_results)
    report = dict(files=records, machine_routines_objects=len(machines),
                  profile=profile.get('profile', 'UNVERIFIED: no dry-run manifest profile'),
                  compilation=compilation, gates=gate_results, tools_ok=tools_ok,
                  dry_run_writer_exclusion='PASS' if gates_ok else 'UNVERIFIED',
                  publication_allowed=tools_ok and gates_ok and compilation_ok, device_run_allowed=False)
    (args.output / 'collection.json').write_text(json.dumps(report, indent=2) + chr(10))
    print(json.dumps(report, indent=2))
    return 0 if report['publication_allowed'] else 3


if __name__ == '__main__':
    raise SystemExit(main())
