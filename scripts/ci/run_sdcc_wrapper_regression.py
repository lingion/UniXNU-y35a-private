#!/usr/bin/env python3
"""Compile the exact production readSectors body with the verified host boundary."""
from pathlib import Path
import argparse
import subprocess

def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--cxx', default='clang++')
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[2]
    tests = root / 'drivers/QcomSdcc/Test'
    source = (root / 'drivers/QcomSdcc/NativeSdcc.cpp').read_text()
    start = source.index('IOReturn NativeSdcc::readSectors(')
    end = source.index(chr(10) + 'IOReturn NativeSdcc::doAsyncReadWrite(', start)
    args.output.mkdir(parents=True, exist_ok=False)
    unit = args.output / 'native_wrapper.cpp'
    unit.write_text((tests / 'native_read_wrapper_prefix.cpp').read_text() + source[start:end] + (tests / 'native_read_wrapper_suffix.cpp').read_text())
    binary = args.output / 'native_wrapper'
    subprocess.run([args.cxx, '-std=c++17', '-Wall', '-Wextra', '-Werror', '-pedantic', '-fsanitize=address,undefined', '-fno-sanitize-recover=all', str(unit), '-o', str(binary)], check=True)
    subprocess.run([str(binary)], check=True)

if __name__ == '__main__':
    main()
