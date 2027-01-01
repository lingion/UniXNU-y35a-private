#!/usr/bin/env python3
"""Require the exact closed v28 archive for versioned v143 native builds."""
import argparse
import hashlib
import json
from pathlib import Path

ARCHIVE = 'ci/aux-libs/libY35aAux-v28.a'
DIGEST = '6015e56a34f8923c4a6cb020c5437b1f0667928eafb2a9b2dfc81f85527a4eb7'


def validate(root, manifest_path, archive, digest):
    version = 'v144' if manifest_path.name in (
        'native-build-manifest.r208-ios12-bringup-v144-phase1.json',
        'native-build-manifest.r208-ios12-bringup-v144-unified.json',
        'native-build-manifest.r208-ios12-bringup-v144-dry-run.json') else 'v143'
    if manifest_path.name not in (
            'native-build-manifest.r208-ios12-bringup-v143-phase1.json',
            'native-build-manifest.r208-ios12-bringup-v143-unified.json',
            'native-build-manifest.r208-ios12-bringup-v143-dry-run.json') and version != 'v144':
        return {'ok': True, 'applicable': False}
    count = 167
    if version == 'v144':
        import verify_v144_live51_bindings as live51
        result = live51.verify(root)
        if result['status'] != 'PASS':
            raise ValueError('v144 live-51 binding mismatch: ' + '; '.join(result['errors']))
        count = live51.COUNT
    m = json.loads(manifest_path.read_text())
    pp = root / m['source_provenance']
    p = json.loads(pp.read_text())
    expected = dict(aux_lib_archive=ARCHIVE, aux_lib_archive_sha256=DIGEST)
    if archive != ARCHIVE or digest != DIGEST:
        raise ValueError('v143 dispatch must explicitly select the bound closed v28 archive and full digest')
    if any(x != expected for x in (m['goal5_stage3']['workflow_inputs'],
                                  p['goal5_stage3']['workflow_inputs'], p['workflow_inputs'])):
        raise ValueError('v143 manifest/provenance aux binding copies disagree')
    if hashlib.sha256((root / archive).read_bytes()).hexdigest() != DIGEST:
        raise ValueError('v143 archive bytes differ from the closed v28 pin')
    if hashlib.sha256(pp.read_bytes()).hexdigest() != m['source_provenance_sha256']:
        raise ValueError('v143 provenance digest mismatch')
    if (m['patches'] != p['patches'] or
            [x['order'] for x in m['patches']] != list(range(count)) or
            m['m7_bringup']['patch_count'] != len(m['patches'])):
        raise ValueError('v143 ordered patch stack mismatch')
    if manifest_path.name.endswith('-dry-run.json'):
        gate = m.get('pshold_gate', {})
        patch = m['patches'][143]
        if (gate != p.get('pshold_gate') or gate.get('profile') != 'closed-v28-pshold-dry-run'
                or gate.get('patch') != patch['path']
                or gate.get('patch_sha256') != patch['sha256']
                or hashlib.sha256((root / patch['path']).read_bytes()).hexdigest() != patch['sha256']):
            raise ValueError('v143 dry-run patch binding mismatch')
        return {'ok': True, 'applicable': True, 'archive_sha256': DIGEST,
                'device_run_allowed': False, 'profile': gate['profile']}
    return {'ok': True, 'applicable': True, 'archive_sha256': DIGEST,
            'device_run_allowed': False, 'profile': 'closed-v28; no kernel dry-run exclusion claim'}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--manifest', type=Path, required=True)
    parser.add_argument('--repo-root', type=Path, default=Path.cwd())
    parser.add_argument('--aux-lib-archive', default='')
    parser.add_argument('--aux-lib-sha256', default='')
    args = parser.parse_args()
    print(json.dumps(validate(args.repo_root, args.manifest, args.aux_lib_archive, args.aux_lib_sha256), indent=2))


if __name__ == '__main__':
    main()
