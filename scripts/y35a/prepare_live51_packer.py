#!/usr/bin/env python3
"""Prepare a hash-bound live-51 packer copy without importing or running it.

The original v143 offline packer is an external input, not a repository tool.
Its reference copy under tests/fixtures is for contract checks only. Existing
inputs and output directories are never overwritten. The prepared script
retains the original dependencies and CI/ramdisk receipt requirements.
"""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess

ROOT = Path(__file__).resolve().parents[2]


def sha(data):
    return hashlib.sha256(data).hexdigest()


def prepare(base_packer, output_directory, repo_root=ROOT):
    registration = json.loads((repo_root / 'ci/v144-live51-packer-patch.json').read_text())
    base = Path(base_packer).read_bytes()
    if sha(base) != registration['base_sha256']:
        raise ValueError('PACKER: base SHA-256 differs from the audited v143 input')
    patch = repo_root / registration['patch']
    if sha(patch.read_bytes()) != registration['patch_sha256']:
        raise ValueError('PACKER: registered patch SHA-256 mismatch')
    output = Path(output_directory).absolute()
    output.mkdir(parents=True, exist_ok=False)
    target = output / registration['target_name']
    with target.open('xb') as stream:
        stream.write(base)
    for args in (['--check'], []):
        subprocess.run(['git', 'apply', *args, str(patch.resolve())],
                       cwd=output, capture_output=True, text=True, check=True)
    digest = sha(target.read_bytes())
    if digest != registration['result_sha256']:
        raise ValueError('PACKER: prepared script SHA-256 mismatch')
    return dict(status='PASS', path=str(target), sha256=digest,
                packer_executed=False, device_run_allowed=False,
                external_dependencies_required=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--base-packer', type=Path, required=True)
    parser.add_argument('--output-directory', type=Path, required=True)
    args = parser.parse_args()
    print(json.dumps(prepare(args.base_packer, args.output_directory), indent=2))


if __name__ == '__main__':
    main()
