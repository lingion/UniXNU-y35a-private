#!/usr/bin/env python3
# Read-only contract for the four original CI JSON files plus the EL dry-run pair.
from __future__ import annotations
import argparse
import hashlib
import json
from pathlib import Path
import sys

COUNT = 167
PATCH_PATH = 'patches/xnu/native-y35a-earlylog-optionb-12k40k-v143.patch'
OLD_SHA = '78abb7195504b8649a0ed96f577a0e490ad44d53a1fc0bab35c95213bbc19143'
NEW_SHA = '933199b4e70210c443af96c12ba625ca41eb9f3721d0b65ae3500f659c9c4943'
VARIANTS = ('phase1', 'unified', 'dry-run')
KINDS = ('native-build-manifest', 'native-source-provenance')
FILES = tuple('ci/' + k + '.r208-ios12-bringup-v143-' + v + '.json'
              for v in VARIANTS for k in KINDS)


def digest(data):
    return hashlib.sha256(data).hexdigest()


def unique_object(pairs):
    result = {}
    for key, value in pairs:
        if key in result:
            raise ValueError('duplicate JSON key: ' + key)
        result[key] = value
    return result


def load(path):
    return json.loads(path.read_text(), object_pairs_hook=unique_object)


def structure_errors(doc, label):
    errors = []
    patches = doc.get('patches')
    m7 = doc.get('m7_bringup', {})
    if not isinstance(patches, list):
        return [label + ': patches must be an array']
    count = m7.get('patch_count')
    if type(count) is not int or count != len(patches) or count != COUNT:
        errors.append(label + ': patch_count == len(patches) == 167 failed')
    orders = [p.get('order') if isinstance(p, dict) else None for p in patches]
    if any(type(o) is not int for o in orders) or orders != list(range(COUNT)):
        errors.append(label + ': patch orders must be exactly 0..166 in array order')
    paths = [p.get('path') if isinstance(p, dict) else None for p in patches]
    if any(not isinstance(p, str) for p in paths) or len(set(paths)) != len(paths):
        errors.append(label + ': patch paths must be unique strings')
    expected = dict(order=166, target_tree='xnu-source', path=PATCH_PATH, sha256=NEW_SHA)
    if len(patches) <= 166 or patches[166] != expected:
        errors.append(label + ': /patches/166 does not bind the v144 L51 patch')
    adds = m7.get('adds')
    if not isinstance(adds, list):
        return errors + [label + ': m7_bringup.adds must be an array']
    matches = [a for a in adds if isinstance(a, dict) and
               (a.get('order') == 166 or a.get('path') == PATCH_PATH)]
    if matches != [expected]:
        errors.append(label + ': adds must bind order166 exactly once with the new SHA')
    for a in adds:
        if not isinstance(a, dict):
            errors.append(label + ': invalid adds entry')
            continue
        order = a.get('order')
        if type(order) is not int or not 0 <= order < len(patches) or patches[order] != a:
            errors.append(label + ': adds entry differs from ordered patches')
    return errors


def verify(root):
    root = root.resolve(strict=True)
    errors, records, docs = [], [], {}
    for rel in FILES:
        path = root / rel
        try:
            doc = load(path)
            docs[rel] = doc
            errors.extend(structure_errors(doc, rel))
            if OLD_SHA in path.read_text():
                errors.append(rel + ': stale order166 SHA remains')
            checked = 0
            for entry in doc['patches']:
                relative = Path(entry['path'])
                p = (root / relative).resolve()
                if relative.is_absolute() or not p.is_relative_to(root):
                    errors.append(rel + ': patch path escapes root')
                elif not p.is_file() or digest(p.read_bytes()) != entry['sha256']:
                    errors.append(rel + ': patch bytes mismatch at order ' + str(entry['order']))
                else:
                    checked += 1
            records.append(dict(file=rel, patch_count=doc['m7_bringup']['patch_count'],
                                patches_length=len(doc['patches']),
                                patch_file_hashes_checked=checked))
        except (OSError, ValueError, KeyError, TypeError, AttributeError) as exc:
            errors.append(rel + ': ' + str(exc))
    chains = []
    for variant in VARIANTS:
        manifest_rel = 'ci/native-build-manifest.r208-ios12-bringup-v143-' + variant + '.json'
        provenance_rel = 'ci/native-source-provenance.r208-ios12-bringup-v143-' + variant + '.json'
        if manifest_rel not in docs or provenance_rel not in docs:
            continue
        manifest, provenance = docs[manifest_rel], docs[provenance_rel]
        actual = digest((root / provenance_rel).read_bytes())
        ok = (manifest.get('source_provenance') == provenance_rel and
              provenance.get('source_provenance') == provenance_rel and
              manifest.get('source_provenance_sha256') == actual)
        if not ok:
            errors.append(manifest_rel + ': source_provenance_sha256 chain mismatch')
        if manifest.get('patches') != provenance.get('patches'):
            errors.append(manifest_rel + ': manifest/provenance ordered patches differ')
        if manifest.get('m7_bringup') != provenance.get('m7_bringup'):
            errors.append(manifest_rel + ': manifest/provenance m7_bringup differs')
        chains.append(dict(variant=variant, sha256=actual, matches=ok))
    return dict(status='FAIL' if errors else 'PASS', root=str(root),
                expected_patch_count=COUNT, direct_order166_bindings=12,
                files=records, provenance_chains=chains, errors=errors)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--root', type=Path, required=True)
    args = parser.parse_args()
    result = verify(args.root)
    print(json.dumps(result, ensure_ascii=False, indent=2))
    return 0 if result['status'] == 'PASS' else 1


if __name__ == '__main__':
    sys.exit(main())
