"""All fixtures are exclusive-created and retained; no cleanup/deletion occurs."""
import errno
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

SCRIPTS = Path(__file__).resolve().parents[1] / 'scripts/ci'
sys.path.insert(0, str(SCRIPTS))
try:
    from guestfs import GuestFS
    from validate_tzinit_links import DEFAULT, ZONEINFO, validate
finally:
    sys.path.pop(0)


class TimezoneContractTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.fixtures = Path(tempfile.mkdtemp(prefix='tzinit-links-'))
        print('RETAINED_FIXTURES '+str(cls.fixtures), flush=True)

    def fixture(self, name, conflict=None, dangling=False, overlay=False):
        work = self.fixtures/name
        work.mkdir()
        root = work/'root'
        root.mkdir()
        (root/'private/var').mkdir(parents=True)
        var = work/'var' if overlay else root/'private/var'
        if overlay:
            var.mkdir()
        (var/'db/timezone').mkdir(parents=True)
        (root/'usr/share').mkdir(parents=True)
        os.symlink('private/var', root/'var')
        default = root/'usr/share/zoneinfo.default'
        if not dangling:
            (default/'US').mkdir(parents=True)
            with (default/'US/Pacific').open('xb') as f:
                f.write(b'TZif synthetic fixture')
        zone = var/'db/timezone/zoneinfo'
        if conflict == 'directory':
            zone.mkdir()
        elif conflict == 'file':
            with zone.open('xb') as f:
                f.write(b'preserve this conflict')
        elif conflict == 'wrong-link':
            os.symlink('/unexpected/target', zone)
        else:
            os.symlink(DEFAULT, zone)
        os.symlink(ZONEINFO+'/US/Pacific', var/'db/timezone/localtime')
        return root, var if overlay else None

    def result(self, *args, **kwargs):
        root, var = self.fixture(*args, **kwargs)
        return validate(GuestFS(root, var), os.getuid(), os.getgid())

    def test_correct_absolute_link_resolves_inside_guest(self):
        result = self.result('correct')
        self.assertTrue(result['static_contract_pass'], result)
        self.assertFalse(result['runtime_init_verified'])

    def test_directory_conflict_is_rejected_and_preserved(self):
        root, var = self.fixture('directory', conflict='directory')
        zone = root/'private/var/db/timezone/zoneinfo'
        inode = zone.lstat().st_ino
        result = validate(GuestFS(root, var), os.getuid(), os.getgid())
        self.assertIn('EEXIST_CONFLICT', [i['code'] for i in result['issues']])
        self.assertEqual(inode, zone.lstat().st_ino)
        self.assertTrue(zone.is_dir())

    def test_regular_file_conflict_is_rejected_and_preserved(self):
        root, var = self.fixture('file', conflict='file')
        zone = root/'private/var/db/timezone/zoneinfo'
        original = zone.read_bytes()
        result = validate(GuestFS(root, var), os.getuid(), os.getgid())
        self.assertIn('EEXIST_CONFLICT', [i['code'] for i in result['issues']])
        self.assertEqual(original, zone.read_bytes())

    def test_wrong_symlink_is_rejected(self):
        result = self.result('wrong-link', conflict='wrong-link')
        self.assertIn('EEXIST_CONFLICT', [i['code'] for i in result['issues']])

    def test_correct_string_with_dangling_target_is_rejected(self):
        result = self.result('dangling', dangling=True)
        self.assertIn('DANGLING_TARGET', [i['code'] for i in result['issues']])
        self.assertFalse(result['static_contract_pass'])

    def test_wrong_owner_is_rejected_without_chown(self):
        root, var = self.fixture('owner')
        result = validate(GuestFS(root, var), os.getuid()+1, os.getgid())
        self.assertIn('WRONG_OWNER', [i['code'] for i in result['issues']])
        self.assertTrue(any(i['code'] == 'WRONG_OWNER' and i['path'] == ZONEINFO for i in result['issues']))
        self.assertFalse(result['static_contract_pass'])

    def test_var_overlay_uses_overlay_target(self):
        result = self.result('overlay', overlay=True)
        self.assertTrue(result['static_contract_pass'], result)

    def test_symlink_loop_fails_bounded_resolution(self):
        root, var = self.fixture('loop')
        os.symlink('/loop-b', root/'loop-a')
        os.symlink('/loop-a', root/'loop-b')
        result = GuestFS(root, var).resolve('/loop-a')
        self.assertFalse(result['ok'])
        self.assertEqual(errno.ELOOP, result['errno'])

    def test_absolute_host_path_is_not_a_guest_target(self):
        root, var = self.fixture('host-escape')
        sentinel = self.fixtures/'host-sentinel'
        with sentinel.open('xb') as f:
            f.write(b'host only')
        os.symlink(str(sentinel), root/'escape')
        result = GuestFS(root, var).resolve('/escape')
        self.assertFalse(result['ok'])
        self.assertEqual(errno.ENOENT, result['errno'])

    def test_cli_red_then_green_and_all_fixtures_retained(self):
        runs = []
        for name, conflict, expected in [('red', 'directory', 2), ('green', None, 0)]:
            root, var = self.fixture('cli-'+name, conflict=conflict)
            argv = [sys.executable, '-B', str(SCRIPTS/'validate_tzinit_links.py'), '--root', str(root), '--uid', str(os.getuid()), '--gid', str(os.getgid())]
            result = subprocess.run(argv, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
            with (self.fixtures/('cli-'+name+'.json')).open('xb') as f:
                f.write(result.stdout)
            runs.append(dict(name=name, expected_exit=expected, actual_exit=result.returncode))
            self.assertEqual(expected, result.returncode, result.stderr.decode())
            self.assertEqual(not conflict, json.loads(result.stdout)['static_contract_pass'])
        print('RED_GREEN '+json.dumps(runs), flush=True)


if __name__ == '__main__':
    unittest.main(verbosity=2)
