import pathlib, subprocess, sys, types
import pytest

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[1] / 'scripts' / 'y35a'))
import run_y35a_sequence as r

PFX = '9ee02454d6addbd3'


def img(tmp_path, magic=b'ANDROID!', pfx=PFX, name='boot3.img'):
    p = tmp_path / name
    p.write_bytes(magic + b'\0' * 100 + b'Y35AXNU1' + bytes.fromhex(pfx) + b'\0' * 50)
    return p


def args(tmp_path, **kw):
    d = dict(serial='efff9d92', image=img(tmp_path), expect_kernel_prefix=PFX, window=20, poll=5)
    d.update(kw)
    return types.SimpleNamespace(**d)


OK = lambda b, c: subprocess.CompletedProcess([], 0, 'ok', '')


def go(tmp_path, t, a=None, dec=OK):
    return r.run_sequence(t, a or args(tmp_path), tmp_path / 'ev', lambda m: None, sleep=lambda s: None, decoder=dec)


def test_happy_path_order_and_evidence(tmp_path):
    t = r.MockTransport()
    rec = go(tmp_path, t)
    verbs = [c[0] if c[0] != 'oem' else 'oem' for c in t.calls]
    assert verbs[:3] == ['getvar'] * 3
    assert t.calls[3] == ['oem', 'y35a', 'panic'] and t.calls[4][0] == 'get_staged'
    assert [c[0] for c in t.calls].count('boot') == 1
    assert t.calls.index(['getvar', 'product']) < [c[0] for c in t.calls].index('boot')
    assert t.calls[-2] == ['oem', 'y35a', 'panic'] and t.calls[-1][0] == 'get_staged'
    sums = (tmp_path / 'ev' / 'SHA256SUMS').read_text()
    for n in ('baseline.bin', 'candidate.bin', 'decode.txt', 'run.json'):
        assert n in sums
    assert rec['persistent_writes'] is False


@pytest.mark.parametrize('kw', [dict(product='msm8916'), dict(product='QUSB_BULK'),
                                dict(product=None), dict(unlocked='no'), dict(serial='other')])
def test_gate_refuses_before_any_action(tmp_path, kw):
    t = r.MockTransport(**kw)
    with pytest.raises(r.SafetyError):
        go(tmp_path, t)
    assert all(c[0] == 'getvar' for c in t.calls)


def test_panic_fail_never_reads_stale_page(tmp_path):
    t = r.MockTransport(panic_ok=False)
    with pytest.raises(r.SafetyError):
        go(tmp_path, t)
    assert not any(c[0] in ('get_staged', 'boot') for c in t.calls)


def test_short_page_fails_closed(tmp_path):
    t = r.MockTransport(baseline=b'x' * 10)
    with pytest.raises(r.SafetyError):
        go(tmp_path, t)
    assert not any(c[0] == 'boot' for c in t.calls)


def test_window_timeout(tmp_path):
    t = r.MockTransport(offline_polls=100)
    with pytest.raises(r.SafetyError, match='did not return'):
        go(tmp_path, t)


def test_post_boot_wrong_mode_fails(tmp_path):
    t = r.MockTransport()
    orig = t.run
    def run(argv, timeout=None):
        if t.booted and argv == ['getvar', 'product']:
            t.vars['product'] = 'edl'
        return orig(argv, timeout)
    t.run = run
    with pytest.raises(r.SafetyError):
        go(tmp_path, t)
    assert [c[0] for c in t.calls].count('get_staged') == 1


def test_decoder_reject_fails(tmp_path):
    with pytest.raises(r.SafetyError, match='decoder'):
        go(tmp_path, r.MockTransport(), dec=lambda b, c: subprocess.CompletedProcess([], 1, '', 'bad'))
    assert (tmp_path / 'ev' / 'SHA256SUMS').exists()


@pytest.mark.parametrize('magic,pfx', [(b'NOTANDRO', PFX), (b'ANDROID!', '0' * 16)])
def test_image_checks_before_device(tmp_path, magic, pfx):
    t = r.MockTransport()
    with pytest.raises(r.SafetyError):
        go(tmp_path, t, args(tmp_path, image=img(tmp_path, magic, pfx, 'bad.img')))
    assert t.calls == []


def test_bad_prefix_format(tmp_path):
    with pytest.raises(r.SafetyError):
        go(tmp_path, r.MockTransport(), args(tmp_path, expect_kernel_prefix='XYZ'))


@pytest.mark.parametrize('argv', [['flash', 'boot', 'x'], ['erase', 'boot'], ['format', 'userdata'],
    ['oem', 'debug', 'writeq', '0', '0'], ['reboot'], ['continue'], ['boot', 'flash'],
    ['oem', 'reboot-edl'], ['getvar', 'a', 'b'], [], ['flashing', 'unlock']])
def test_forbidden_commands(argv):
    with pytest.raises(r.SafetyError):
        r.check_command(argv)


def test_real_transport_refuses_without_spawning(monkeypatch):
    monkeypatch.setattr(subprocess, 'run', lambda *a, **k: pytest.fail('spawned'))
    with pytest.raises(r.SafetyError):
        r.FastbootTransport('efff9d92').run(['flash', 'boot', 'x'])


def test_evidence_dir_must_be_fresh(tmp_path):
    (tmp_path / 'ev').mkdir()
    with pytest.raises(FileExistsError):
        go(tmp_path, r.MockTransport())


def test_cli_dry_run(tmp_path):
    rc = r.main(['--serial', 'efff9d92', '--image', str(img(tmp_path)), '--expect-kernel-prefix', PFX,
                 '--evidence', str(tmp_path / 'ev'), '--dry-run'])
    assert rc == 0 and (tmp_path / 'ev' / 'runner.log').exists()


def test_cli_dry_run_fail_closed_rc2(tmp_path):
    rc = r.main(['--serial', 'efff9d92', '--image', str(img(tmp_path, b'BADMAGIC')),
                 '--expect-kernel-prefix', PFX, '--evidence', str(tmp_path / 'ev'), '--dry-run'])
    assert rc == 2
