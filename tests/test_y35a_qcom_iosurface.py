"""W10-3: QcomIOSurface (IOCoreSurfaceRoot, TMARK 0xED) integration contract."""
import re
import shutil
import subprocess
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[1]
SURF = ROOT / 'drivers/QcomIOSurface'
ROOT_CPP = (SURF / 'NativeIOSurfaceRoot.cpp').read_text()
DISPLAY_DIR = ROOT / 'drivers/QcomDisplay'
P0009 = ROOT / 'patches/arm-driver-4903/0009-qcom-iosurface-personality.patch'


def test_display_has_no_iosurface_include_coupling():
    for f in DISPLAY_DIR.rglob('*'):
        if f.suffix in ('.cpp', '.h', '.hpp'):
            text = f.read_text()
            assert not re.search(r'#\s*include\s*[<"][^>"]*(QcomIOSurface|IOSurfaceCore|NativeIOSurfaceRoot)', text), f


def test_resolver_bridge_is_weak_and_registered_in_start_stop():
    assert 'native_display_set_surface_resolver' in ROOT_CPP
    assert '__attribute__((weak_import))' in ROOT_CPP
    assert ROOT_CPP.count('registerDisplayResolver(') >= 3  # def + start + stop
    assert 'registerDisplayResolver(nullptr);' in ROOT_CPP
    assert 'registerDisplayResolver(this);' in ROOT_CPP


def test_personality_patch_0009():
    text = P0009.read_text()
    assert 'XNU_NATIVE_IOSURFACE' in text
    assert "'IOClass'         = QcomIOSurfaceRoot;" in text
    assert "'IOMatchCategory' = IOCoreSurfaceRoot;" in text


def test_started_symbol_exported():
    assert 'volatile uint32_t native_iosurface_started' in ROOT_CPP


def test_w34_selectors_dispatched():
    for sel in ('kSelSetYCbCrMatrix', 'kSelIsTiled', 'kSelSetBulkAttachments'):
        assert f'case {sel}' in ROOT_CPP, sel
    assert 'a->scalarOutput[0] = 0;' in ROOT_CPP


def test_setvalues_handles_osarray_payload():
    body = ROOT_CPP.split('QcomIOSurfaceRoot::setValuesLocked', 1)[1].split('copyValuesLocked', 1)[0]
    assert 'OSDynamicCast(OSArray, o)' in body
    assert 'OSDynamicCast(OSString, arr->getObject(0))' in body
    assert 'OSDynamicCast(OSDictionary, arr->getObject(0))' in body
    assert 'count == 2' in body and 'count == 1' in body
    assert 'OSDynamicCast(OSDictionary, o)' in body  # legacy dictionary path kept


def test_reject_log_distinguishes_selector_from_shape():
    assert 'ErrSelector ? "selector" : "shape"' in ROOT_CPP
    assert 'reason=%s' in ROOT_CPP


def test_sel_0x21_kernel_owned_lookup_fallback():
    # sel 0x21: strict idFromPort first; on failure fall back to raw id only when
    # a live kernel-owned surface has exactly that id (backboardd default layer).
    body = ROOT_CPP.split('case kSelLookupFromMachPort', 1)[1].split('case kSelLock', 1)[0]
    assert 'idFromPort(tok, &id)' in body
    assert 'isKernelOwned(tok)' in body
    assert 'return toIOReturn(e);' in body  # non-kernel-owned failures stay strict
    assert 'id = tok;' in body  # kernel-owned raw-id acceptance


def test_is_kernel_owned_declared_strict_cpp11():
    header = (SURF / 'IOSurfaceCore.h').read_text()
    assert 'bool isKernelOwned(uint32_t id) const' in header
    assert 's && s->kernelOwned' in header
    # idFromPort stays strict: only issued tokens (port match) resolve.
    assert 's->port != tok' in header and 'return ErrUnknown;' in header


def test_pid_logged_on_new_user_client_and_selectors():
    assert '#include <sys/proc.h>' in ROOT_CPP
    assert 'proc_selfpid' in ROOT_CPP
    assert 'Y35A-IOSURF: newUserClient type=%u pid=%d rc=0' in ROOT_CPP
    assert 'Y35A-IOSURF: sel=0x%x in0=%u rc=0x%x out=%u pid=%d' in ROOT_CPP
    assert 'Y35A-IOSURF: reject sel=0x%x' in ROOT_CPP
    # pid reads happen after the gate unlock, matching NativeDisplay's pattern.
    assert ROOT_CPP.count('proc_selfpid()') >= 4
    pid_read = ROOT_CPP.index('const int pid = proc_selfpid();')
    assert ROOT_CPP.index('IOLockUnlock(owner_->gate());') < pid_read


@pytest.mark.parametrize('std', ['c++11', 'c++14', 'c++17'])
def test_iosurface_host_runs(std, tmp_path):
    cxx = shutil.which('clang++')
    if not cxx:
        pytest.skip('clang++ unavailable')
    exe = tmp_path / 'iosurface_host'
    subprocess.run([cxx, f'-std={std}', '-Wall', '-Wextra', '-Werror', '-pthread',
                    '-I', str(ROOT / 'drivers/QcomQupI2c/Test'),
                    str(SURF / 'Test/iosurface_host.cpp'), '-o', str(exe)], check=True)
    r = subprocess.run([str(exe)], capture_output=True, text=True)
    assert r.returncode == 0 and ' 0 failed' in r.stdout, r.stdout + r.stderr
