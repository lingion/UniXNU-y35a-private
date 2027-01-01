#!/usr/bin/env python3
"""Record v144 native compiler invocations, including the live51 boot consumer."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def target_sources(arguments):
    """XNU spells VPATH sources with /./; match their canonical identity."""
    return [a for a in arguments if a.endswith(".c") and
            str(Path(a).resolve()).endswith((
                "/osfmk/arm64/machine_routines.c", "/osfmk/kern/debug.c",
                "/bsd/kern/bsd_init.c"))]


def install(inputs, developer, records):
    manifest_path = inputs / 'native-inputs-manifest.json'
    manifest = json.loads(manifest_path.read_text())
    xcrun = Path(manifest['paths']['xcrun_wrapper'])
    assert sha(xcrun) == manifest['trees']['xcrun_wrapper_sha256']
    records.mkdir(parents=True, exist_ok=False)
    tools = records / 'tools'
    tools.mkdir()
    compiler = developer / 'Toolchains/XcodeDefault.xctoolchain/usr/bin/clang'
    assert compiler.is_file(), str(compiler)
    config = records / 'compiler-config.json'
    config.write_text(json.dumps(dict(compiler=str(compiler), records=str(records)), indent=2))
    wrapper = tools / 'clang'
    source = Path(__file__).resolve()
    wrapper.write_text('#!' + sys.executable + ' -B' + chr(10) +
        'import runpy, sys' + chr(10) +
        'sys.argv = [' + repr(str(source)) + ', "--record-compiler", ' + repr(str(config)) + '] + sys.argv[1:]' + chr(10) +
        'runpy.run_path(' + repr(str(source)) + ', run_name="__main__")' + chr(10))
    wrapper.chmod(0o755)
    text = xcrun.read_text()
    prefix = 'export XNU_TOOLCHAIN_BIN="'
    assert text.count(prefix) == 1
    original = sha(xcrun)
    xcrun.write_text(text.replace(prefix, prefix + str(tools) + ' ', 1))
    manifest['trees']['xcrun_wrapper_sha256'] = sha(xcrun)
    manifest['v144_compile_recording'] = dict(source=str(source), source_sha256=sha(source),
        wrapper=str(wrapper), wrapper_sha256=sha(wrapper), original_xcrun_sha256=original,
        records=str(records), compiler_arguments_changed=False, runtime_gates_changed=False)
    manifest_path.write_text(json.dumps(manifest, sort_keys=True, indent=2) + chr(10))
    return manifest['v144_compile_recording']


def record(config_path, arguments):
    config = json.loads(config_path.read_text())
    compiler = config['compiler']
    sources = target_sources(arguments)
    if len(sources) != 1 or '-c' not in arguments:
        os.execv(compiler, [compiler, *arguments])
    command = [compiler, *arguments]
    output = (Path(arguments[arguments.index('-o') + 1]) if '-o' in arguments
              else Path(Path(sources[0]).stem + '.o')).resolve()
    result = subprocess.run(command)
    info = dict(directory=os.getcwd(), arguments=command, file=str(Path(sources[0]).resolve()),
        source_argument=sources[0],
        output=str(output), compiler_returncode=result.returncode,
        object_sha256=sha(output) if result.returncode == 0 and output.is_file() else None)
    label = output.stem + '-' + str(os.getpid())
    root = Path(config['records'])
    pp = []
    i = 0
    while i < len(command):
        token = command[i]
        if token in ('-o', '-MF', '-MT', '-MQ', '-dependency-file', '-serialize-diagnostics'):
            i += 2
            continue
        if token not in ('-c', '-MD', '-MMD', '-MP'):
            pp.append(token)
        i += 1
    pp.extend(('-E', '-dD'))
    if result.returncode == 0:
        preprocessed = root / (label + '.i')
        errors = root / (label + '.preprocess.stderr')
        with preprocessed.open('x') as out, errors.open('x') as err:
            preparation = subprocess.run(pp, stdout=out, stderr=err)
        info['preprocessor'] = dict(argv=pp, returncode=preparation.returncode,
            source=str(preprocessed), source_sha256=sha(preprocessed), stderr=str(errors))
    with (root / (label + '.json')).open('x') as stream:
        json.dump(info, stream, indent=2)
        stream.write(chr(10))
    return result.returncode


def main():
    if len(sys.argv) > 2 and sys.argv[1] == '--record-compiler':
        return record(Path(sys.argv[2]), sys.argv[3:])
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--inputs-root', type=Path, required=True)
    parser.add_argument('--developer-dir', type=Path, required=True)
    parser.add_argument('--records', type=Path, required=True)
    args = parser.parse_args()
    installed = install(args.inputs_root, args.developer_dir, args.records)
    xcrun = json.loads((args.inputs_root / "native-inputs-manifest.json").read_text())["paths"]["xcrun_wrapper"]
    selection = subprocess.run([xcrun, "-find", "clang"], capture_output=True, text=True)
    receipt = dict(argv=[xcrun, "-find", "clang"], returncode=selection.returncode,
                   stdout=selection.stdout, stderr=selection.stderr)
    (args.records / "compiler-selection.json").write_text(json.dumps(receipt, indent=2) + chr(10))
    if selection.returncode or selection.stdout.strip() != installed["wrapper"]:
        raise SystemExit("XNU clang selection did not resolve the recording wrapper")
    print(json.dumps(installed, indent=2))
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
