#!/usr/bin/env python3
"""Verify the versioned live-51 extension without changing v143 inputs."""
import argparse
import copy
import hashlib
import json
from pathlib import Path

import verify_v144_ci_rebind as legacy

EXTENSIONS = (
    dict(order=167, target_tree='xnu-source',
         path='patches/xnu/native-y35a-earlylog-crc-crossing-v144.patch',
         sha256='3a5fed792d8c6f084dc703e68783cc48e0658f119fce94420afdc26e7e2db9ed'),
    dict(order=168, target_tree='xnu-source',
         path='patches/xnu/native-y35a-earlylog-default-v144.patch',
         sha256='fa9d786fd0cc2685fa7fce45071f2f80f8db8a7d25f7ef0800275523c2de4695'),
)
COUNT = legacy.COUNT + len(EXTENSIONS)
VARIANTS = legacy.VARIANTS
KINDS = legacy.KINDS


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def relative(kind, version, variant):
    return 'ci/' + kind + '.r208-ios12-bringup-' + version + '-' + variant + '.json'


def expected(parent, kind, variant):
    doc = copy.deepcopy(parent)
    doc['source_provenance'] = relative('native-source-provenance', 'v144', variant)
    doc['m7_bringup']['base'] = 'r208-ios12-bringup-v143-' + variant
    doc['m7_bringup']['name'] = 'r208-ios12-bringup-v144-' + variant
    doc['m7_bringup']['patch_count'] = COUNT
    doc['patches'].extend(copy.deepcopy(EXTENSIONS))
    doc['m7_bringup']['adds'].extend(copy.deepcopy(EXTENSIONS))
    if 'candidate' in doc:
        doc['candidate'] = 'r208-ios12-bringup-v144-' + variant
    doc['_v144_preparation'] = dict(
        status='SOURCE_BOUND_CANDIDATE', device_run_allowed=False,
        native_kernel_built=False, earlylog_default_on=0,
        base_manifest=relative('native-build-manifest', 'v143', variant),
        ordered_extensions=copy.deepcopy(list(EXTENSIONS)))
    if kind == 'native-source-provenance':
        doc.pop('source_provenance_sha256', None)
    return doc


def verify(root):
    root = Path(root).resolve(strict=True)
    errors = []
    records = []
    old = legacy.verify(root)
    errors.extend('v143: ' + error for error in old['errors'])
    for variant in VARIANTS:
        provenance = root / relative('native-source-provenance', 'v144', variant)
        for kind in KINDS:
            rel = relative(kind, 'v144', variant)
            try:
                doc = legacy.load(root / rel)
                parent = legacy.load(root / relative(kind, 'v143', variant))
                wanted = expected(parent, kind, variant)
                if kind == 'native-build-manifest':
                    wanted['source_provenance_sha256'] = sha(provenance)
                if doc != wanted:
                    errors.append(rel + ': versioned extension differs from the frozen parent contract')
                patches = doc['patches']
                if (type(doc['m7_bringup']['patch_count']) is not int or
                        doc['m7_bringup']['patch_count'] != len(patches) or
                        len(patches) != COUNT or
                        [entry['order'] for entry in patches] != list(range(COUNT))):
                    errors.append(rel + ': patch_count, length or ordered stack mismatch')
                checked = 0
                for entry in patches:
                    path = (root / entry['path']).resolve()
                    if not path.is_relative_to(root) or sha(path) != entry['sha256']:
                        errors.append(rel + ': patch hash mismatch at order ' + str(entry['order']))
                    else:
                        checked += 1
                records.append(dict(file=rel, patch_count=doc['m7_bringup']['patch_count'],
                                    patches_length=len(patches), patch_file_hashes_checked=checked))
            except (OSError, KeyError, ValueError, TypeError, AttributeError) as error:
                errors.append(rel + ': ' + str(error))
    return dict(status='FAIL' if errors else 'PASS', expected_patch_count=COUNT,
                v143_status=old['status'], files=records, errors=errors)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--root', type=Path, required=True)
    result = verify(parser.parse_args().root)
    print(json.dumps(result, indent=2))
    return int(result['status'] != 'PASS')


if __name__ == '__main__':
    raise SystemExit(main())
