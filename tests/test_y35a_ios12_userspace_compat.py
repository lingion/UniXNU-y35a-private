"""W5-5 host contract: iOS 12.4.1 (16G102) launchd hw.targettype blocker + P0 patches.

Repo-relative: the XNU patch and make_adt.py are resolved from this clone
(W6-1 integration: make-adt-ios12-target-type-v1 is already applied in-tree).
Skip guards: patched XNU tree (exp47+M4+M5, W55_XNU) and the mounted 16G102
rootfs (W55_ROOTFS) are optional on CI.
"""
import os, re, subprocess, pathlib, pytest

HERE = pathlib.Path(__file__).resolve().parent
REPO = HERE.parent
XNU_PATCH = REPO / 'patches' / 'xnu' / 'native-y35a-ios12-targettype-fallback-v1.patch'
MAKE_ADT = REPO / 'scripts' / 'y35a' / 'make_adt.py'
XNU = pathlib.Path(os.environ.get('W55_XNU', '/nonexistent-w55-xnu'))
ROOTFS = pathlib.Path(os.environ.get('W55_ROOTFS', '/tmp/w5-2-dmg'))
LAUNCHD = ROOTFS / 'sbin/launchd'
LAUNCHD_SHA = 'aaa52613e60d30cbec3ccf1d36c97b6d5d21d411d4dbe583417e934863b51294'
TMARK_OK = set(range(0xE9, 0xF0))


def _added(p):
    return [l[1:] for l in p.read_text().splitlines() if l.startswith('+') and not l.startswith('+++')]


def test_xnu_patch_scope_and_guard():
    t = XNU_PATCH.read_text()
    files = re.findall(r'^\+\+\+ b/(\S+)', t, re.M)
    assert files == ['iokit/Kernel/IOPMrootDomain.cpp']
    add = '\n'.join(_added(XNU_PATCH))
    assert '#if defined(XNU_Y35A_A53) && XNU_Y35A_A53 && !defined(__ARM_16K_PG__)' in add
    assert '#define Y35A_TARGETTYPE_FALLBACK "J81"' in add
    assert "if (tt[0] == '\\0')" in add
    assert 'strlcpy(tt, Y35A_TARGETTYPE_FALLBACK, sizeof(tt));' in add
    # no lines removed: pure additive, behaviour unchanged when DT has target-type
    assert not [l for l in t.splitlines() if l.startswith('-') and not l.startswith('---')]


def test_tmark_slots_owned():
    slots = {int(m, 16) for m in re.findall(r'TMARK\(0x([0-9A-Fa-f]+)\)', '\n'.join(_added(XNU_PATCH)))}
    assert slots == {0xE9}
    assert slots <= TMARK_OK


def test_make_adt_emits_root_target_type():
    assert "('target-type',b'J81\\0')" in MAKE_ADT.read_text()


def _git_check(tree, patch):
    if not (tree / '.git').exists():
        pytest.skip(f'no tree at {tree}')
    r = subprocess.run(['git', '-C', str(tree), 'apply', '--check', str(patch)], capture_output=True, text=True)
    assert r.returncode == 0, r.stderr


def test_xnu_patch_applies_exp47_m4_m5():
    _git_check(XNU, XNU_PATCH)


def test_xnu_tree_has_unpatched_contract():
    f = XNU / 'iokit/Kernel/IOPMrootDomain.cpp'
    if not f.exists():
        pytest.skip('no xnu tree')
    s = f.read_text()
    assert 'sysctl_targettype SYSCTL_HANDLER_ARGS' in s
    assert 'root->copyProperty(gIODTTargetTypeKey)' in s
    assert 'sysctl_register_oid(&sysctl__hw_targettype);' in s


def test_make_adt_target_type_in_emitted_tree():
    import sys
    sys.path.insert(0, str(REPO / 'scripts' / 'y35a')); sys.path.insert(0, str(REPO / 'scripts'))
    import make_adt
    assert b'target-type' in make_adt.make_tree(random_seed=bytes(64))
    assert b'J81\0' in make_adt.make_tree(random_seed=bytes(64))


def test_build_defines_guard():
    b = REPO / 'scripts/build-xnu-4903-native.py'
    if not b.exists():
        pytest.skip('no package repo')
    assert '-DXNU_Y35A_A53=1' in b.read_text()


@pytest.fixture(scope='module')
def launchd_bytes():
    if not LAUNCHD.exists():
        pytest.skip('16G102 rootfs not mounted')
    return LAUNCHD.read_bytes()


def test_launchd_identity(launchd_bytes):
    import hashlib
    assert hashlib.sha256(launchd_bytes).hexdigest() == LAUNCHD_SHA


def test_launchd_fatal_targettype_strings(launchd_bytes):
    for s in (b'hw.targettype\0', b'sysctl hw.targettype was not set\0',
              b'/System/Library/LaunchDaemons/com.apple.jetsamproperties\0',
              b'%s.%s.plist\0', b'JetsamProperties plist is malformed - missing Version4 dictionary\0',
              b'_abort_with_reason'):
        assert s in launchd_bytes, s


def test_fallback_target_has_jetsam_plist():
    p = ROOTFS / 'System/Library/LaunchDaemons/com.apple.jetsamproperties.J81.plist'
    if not ROOTFS.exists():
        pytest.skip('rootfs not mounted')
    assert p.exists()
    assert not (ROOTFS / 'System/Library/LaunchDaemons/com.apple.jetsamproperties.NonUI.plist').exists()
