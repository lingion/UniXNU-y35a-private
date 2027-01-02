"""Swap-owner reclaim in NativeDisplay when one of several clients closes.

clientGone(), clientClose() and the gated statements of dispatchCall() are
extracted verbatim from the driver source and compiled into
y35a_display_owner_reclaim_host.cpp against the real DisplayCore.h.
"""
from pathlib import Path
import os
import shutil
import subprocess

import pytest

ROOT = Path(__file__).resolve().parents[1]
DRV = ROOT / 'drivers/QcomDisplay'


def function_body(source, signature):
    assert source.count(signature) == 1, signature
    start = source.index(signature)
    depth = 0
    for end in range(source.index('{', start), len(source)):
        if source[end] == '{':
            depth += 1
        elif source[end] == '}':
            depth -= 1
            if not depth:
                return source[start:end + 1] + '\n'
    raise AssertionError('unbalanced braces after ' + signature)


def gated_dispatch(source):
    start = '  IOLockLock(gate);\n  if (isSwapWait)'
    stop = '  // W36B-2: the SwapEnd blit'
    assert source.count(start) == 1 and source.count(stop) == 1
    body = source[source.index(start):source.index(stop)]
    return ('uint32_t NativeDisplay::gateDispatch(const displaycore::Call &call) {\n'
            '  const bool isSwapWait = false;\n  uint64_t waitStartVsync = 0;\n'
            + body + '  IOLockUnlock(gate);\n  return rc;\n}\n')


def test_dead_swap_owner_is_reclaimed(tmp_path):
    compiler = shutil.which('clang++')
    if compiler is None:
        pytest.skip('clang++ unavailable')
    source = (DRV / 'NativeDisplay.cpp').read_text()
    (tmp_path / 'display_extracted.inc').write_text(
        function_body(source, 'void NativeDisplay::clientGone(')
        + function_body(source, 'IOReturn IOMobileFramebufferUserClient::clientClose()')
        + gated_dispatch(source))
    out = tmp_path / 'display_owner_reclaim'
    # The extracted statements declare locals that only the rest of
    # dispatchCall() reads, and not every mock is used by every revision.
    build = subprocess.run([compiler, '-std=c++17', '-Wall', '-Wextra', '-Werror',
                            '-Wno-unused-variable', '-Wno-unused-but-set-variable',
                            '-Wno-unused-function',
                            '-fsanitize=address,undefined', '-fno-sanitize-recover=all',
                            '-I' + str(tmp_path), '-I' + str(DRV),
                            str(ROOT / 'tests/y35a_display_owner_reclaim_host.cpp'),
                            '-o', str(out)], capture_output=True, text=True, check=False)
    assert build.returncode == 0, build.stdout + build.stderr
    env = dict(os.environ, ASAN_OPTIONS='detect_leaks=0:halt_on_error=1')
    result = subprocess.run([str(out)], env=env, capture_output=True, text=True, check=False)
    assert result.returncode == 0, result.stdout + result.stderr
