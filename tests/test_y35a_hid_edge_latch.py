"""Edge-latch bookkeeping in HidShimEventService::dispatchDigitizerEvent.

The function body is extracted verbatim from the driver source and compiled
into y35a_hid_edge_dispatch_host.cpp against the real HidEventCore.h and
HidEventWire12.h.  IOKit types and the lock are mocked.
"""
from pathlib import Path
import os
import shutil
import subprocess

import pytest

ROOT = Path(__file__).resolve().parents[1]
DRV = ROOT / 'drivers/HidShim4903'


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


def test_every_changed_child_reaches_the_edge_latch(tmp_path):
    compiler = shutil.which('clang++')
    if compiler is None:
        pytest.skip('clang++ unavailable')
    source = (DRV / 'HidShimEventService.cpp').read_text()
    (tmp_path / 'dispatch_extracted.inc').write_text(function_body(
        source, 'IOReturn HidShimEventService::dispatchDigitizerEvent('))
    out = tmp_path / 'hid_edge_dispatch'
    build = subprocess.run([compiler, '-std=c++17', '-Wall', '-Wextra', '-Werror',
                            '-fsanitize=address,undefined', '-fno-sanitize-recover=all',
                            '-I' + str(tmp_path), '-I' + str(DRV),
                            str(ROOT / 'tests/y35a_hid_edge_dispatch_host.cpp'),
                            '-o', str(out)], capture_output=True, text=True, check=False)
    assert build.returncode == 0, build.stdout + build.stderr
    env = dict(os.environ, ASAN_OPTIONS='detect_leaks=0:halt_on_error=1')
    result = subprocess.run([str(out)], env=env, capture_output=True, text=True, check=False)
    assert result.returncode == 0, result.stdout + result.stderr
