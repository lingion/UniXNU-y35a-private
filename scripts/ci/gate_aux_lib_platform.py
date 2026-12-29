#!/usr/bin/env python3
"""Check the Y35a auxiliary archive before linking the native kernel."""

import argparse
import re
import subprocess
import tempfile
from pathlib import Path


def gate(archive: Path) -> None:
    listing = subprocess.check_output(["ar", "-t", archive], text=True)
    members = [name for name in listing.splitlines() if name.endswith(".o")]
    if not members:
        raise ValueError("archive contains no .o members")
    # ar -p selects by name and cannot reliably distinguish duplicate entries.
    if len(set(members)) != len(members):
        raise ValueError("duplicate .o member names make ar -p ambiguous")

    errors = []
    with tempfile.TemporaryDirectory() as directory:
        obj = Path(directory) / "member.o"
        for member in members:
            try:
                obj.write_bytes(subprocess.check_output(["ar", "-p", archive, member]))
                loads = subprocess.check_output(["otool", "-lv", obj], text=True)
                symbols = subprocess.check_output(["nm", "-j", obj], text=True)
            except (OSError, subprocess.CalledProcessError) as exc:
                errors.append(f"{member}: {exc}")
                continue

            platforms = re.findall(r"^[ \t]*platform[ \t]+(\S+)[ \t]*$", loads, re.MULTILINE)
            if not platforms or any(platform != "IOS" for platform in platforms):
                actual = ", ".join(platforms) or "missing"
                errors.append(f"{member}: expected platform IOS, got platform {actual}")
            for symbol in symbols.splitlines():
                if "__ZNSt" in symbol or "__ZSt" in symbol:
                    errors.append(f"{member}: STL symbol leak: {symbol}")

    if errors:
        raise ValueError("\n".join(errors))
    print(f"{archive}: {len(members)} objects, platform IOS, STL symbols=0")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("archive", type=Path, help="path to libY35aAux.a")
    args = parser.parse_args()
    try:
        gate(args.archive.resolve())
    except (OSError, ValueError, subprocess.CalledProcessError) as exc:
        parser.exit(1, f"{args.archive}: {exc}\n")
