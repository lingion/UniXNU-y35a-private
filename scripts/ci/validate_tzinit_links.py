"""Read-only preflight for a rootfs plus its /private/var overlay.

Exit 0 means the static zoneinfo/localtime contract passes; exit 2 means a
layout/ownership/target error. This cannot certify runtime initialization.
"""
import argparse
import json

from guestfs import GuestFS

ZONEINFO = '/var/db/timezone/zoneinfo'
DEFAULT = '/usr/share/zoneinfo.default'
LOCALTIME = '/var/db/timezone/localtime'


def validate(fs, uid=0, gid=0):
    issues, notes = [], []

    def issue(code, path, **details):
        issues.append(dict(code=code, path=path, **details))

    def owner(node, path):
        if node['ok'] and (node['uid'], node['gid']) != (uid, gid):
            issue('WRONG_OWNER', path, actual=[node['uid'], node['gid']], expected=[uid, gid])

    for parent in ['/var', '/private', '/private/var', '/var/db', '/var/db/timezone']:
        node = fs.resolve(parent, follow_leaf=False)
        if not node['ok']:
            issue('PATH_ERROR', parent, errno=node['errno'])
        else:
            owner(node, parent)
            if node['flags'] & 0x00060006:
                issue('IMMUTABLE_OR_APPEND', parent, flags=node['flags'])
    node = fs.resolve(ZONEINFO, follow_leaf=False)
    if not node['ok']:
        issue('MISSING_LINK' if node['errno'] == 2 else 'PATH_ERROR', ZONEINFO, errno=node['errno'])
    else:
        owner(node, ZONEINFO)
        if node['kind'] != 'symlink' or node.get('target') != DEFAULT:
            issue('EEXIST_CONFLICT', ZONEINFO, kind=node['kind'], actual_target=node.get('target'), expected_target=DEFAULT)
        if node['flags'] & 0x00060006:
            issue('IMMUTABLE_OR_APPEND', ZONEINFO, flags=node['flags'])
    target = fs.resolve(DEFAULT)
    if not target['ok']:
        issue('DANGLING_TARGET', DEFAULT, errno=target['errno'])
    elif target['kind'] != 'directory':
        issue('TARGET_TYPE', DEFAULT, actual=target['kind'])
    else:
        owner(target, DEFAULT)
    local = fs.resolve(LOCALTIME, follow_leaf=False)
    if not local['ok']:
        issue('MISSING_LOCALTIME', LOCALTIME, errno=local['errno'])
    elif local['kind'] != 'symlink':
        issue('EEXIST_CONFLICT', LOCALTIME, kind=local['kind'])
    else:
        owner(local, LOCALTIME)
        if not local['target'].startswith(ZONEINFO+'/'):
            issue('LOCALTIME_TARGET', LOCALTIME, actual_target=local['target'])
        resolved = fs.resolve(LOCALTIME)
        if not resolved['ok']:
            issue('DANGLING_TARGET', LOCALTIME, errno=resolved['errno'])
        elif resolved['kind'] != 'file':
            issue('TARGET_TYPE', LOCALTIME, actual=resolved['kind'])
    icu = fs.resolve('/var/db/timezone/icutz', follow_leaf=False)
    if not icu['ok'] and icu['errno'] == 2:
        notes.append(dict(code='ICUTZ_NOT_INITIALIZED', path='/var/db/timezone/icutz', detail='absence alone does not prove the observed zoneinfo failure'))
    elif not icu['ok']:
        issue('PATH_ERROR', '/var/db/timezone/icutz', errno=icu['errno'])
    else:
        owner(icu, '/var/db/timezone/icutz')
        resolved = fs.resolve('/var/db/timezone/icutz')
        if not resolved['ok']:
            issue('DANGLING_TARGET', '/var/db/timezone/icutz', errno=resolved['errno'])
    return dict(static_contract_pass=not issues, runtime_init_verified=False,
                issues=issues, notes=notes, writes_attempted=False)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--root', required=True)
    parser.add_argument('--var')
    parser.add_argument('--uid', type=int, default=0)
    parser.add_argument('--gid', type=int, default=0)
    args = parser.parse_args()
    result = validate(GuestFS(args.root, args.var), args.uid, args.gid)
    print(json.dumps(result, ensure_ascii=False, indent=2))
    return 0 if result['static_contract_pass'] else 2


if __name__ == '__main__':
    raise SystemExit(main())
