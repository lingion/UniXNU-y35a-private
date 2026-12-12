#!/usr/bin/env python3
"""Regenerate patches/xnu/native-y35a-miniamfi-v1.patch from pinned sources.

The patch is derived, not hand-maintained (minicrypto precedent). Sources:
  - entitlement query body: hakios-xnu-kernel security/amfi/
    miniamfi_entitlements.cpp, APSL-2.0 (NOTICE.md security/ entry), pinned
    commit MINIAMFI_SOURCE_COMMIT below; extracted byte-exact via
    `git -C <source> show <commit>:security/amfi/miniamfi_entitlements.cpp`
    with exactly two recorded adaptations (the compat-bridge include after
    string.h; the explicit (OSString **)NULL cast on the OSUnserializeXML
    call, disambiguating the 4903 overload pair at OSUnserialize.h:67/:93).
  - 4903 registration shell: scripts/ci/templates/y35a_miniamfi_4903.c,
    reviewed in-tree (rewrite of the kern_minimac.c AMFI half onto the
    4903 nine-argument mpo_vnode_check_signature_t; the amfi_t table has
    no 4903 consumer and is not vendored).
  - compat bridge header: repo-original, four defines mapping the 12377
    zalloc/return-code API onto 4903 (KERN_NOT_FOUND, kalloc_data,
    kfree_data, Z_WAITOK), guarded by XNU_NATIVE_MINIAMFI.

Edits to the chain (order 39, applied after orders 0-38):
  - bsd/kern/kern_phase_a_amfi.c: in-place whole-body swap of the order-6
    48-line PID1 stub. The filename, the y35a_phase_a_amfi_init symbol, the
    order-6 bsd/conf/files line and the startup.c callsite stay untouched
    (the order-37 hfs patch uses that conf line as context).
  - libkern/conf/files: register the vendored cpp as `standard` (bsd side
    has no .cpp precedent; the file self-guards on XNU_NATIVE_MINIAMFI).

Usage:
  vendor_miniamfi.py [--source DIR] --source-tree DIR [--check] [--out PATH]
--check regenerates in memory and compares against the checked-in patch.
"""
import argparse
import difflib
import hashlib
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
MINIAMFI_SOURCE_COMMIT = "e72c3edd61e1fde30a1588fabdfb6c00b97b861e"
DEFAULT_SOURCE = Path("/Users/lingion_k/unixnu-external-refs/hakios-xnu-kernel")
PATCH_PATH = ROOT / "patches/xnu/native-y35a-miniamfi-v1.patch"
SHELL_TEMPLATE = ROOT / "scripts/ci/templates/y35a_miniamfi_4903.c"
ORDER6_PATCH = ROOT / "patches/xnu/native-y35a-phase-a-amfi-pid1.patch"

CPP_SOURCE = "security/amfi/miniamfi_entitlements.cpp"
CPP_TARGET = "libkern/amfi/miniamfi_entitlements.cpp"
COMPAT_TARGET = "libkern/amfi/y35a_amfi_compat_4903.h"
SHELL_TARGET = "bsd/kern/kern_phase_a_amfi.c"

# Recorded adaptation 1 of 2: 4903 lacks KERN_NOT_FOUND and the
# kalloc_data/kfree_data/Z_WAITOK zalloc API. The compat header is included
# right after string.h (minicrypto AES_STDBOOL_BLOCK insertion precedent).
COMPAT_INCLUDE_ANCHOR = "#include <string.h>\n"
COMPAT_INCLUDE_BLOCK = (
    "/* Y35A miniamfi adaptation: 4903 lacks KERN_NOT_FOUND and the\n"
    " * kalloc_data/kfree_data/Z_WAITOK zalloc API; bridge them onto the\n"
    " * 4903 kalloc/kfree KPI (vendored body below stays byte-exact). */\n"
    '#include "y35a_amfi_compat_4903.h"\n')

# Recorded adaptation 2 of 2: 4903 OSUnserialize.h declares two
# OSUnserializeXML overloads (:67 (const char*, OSString**) and :93
# (const char*, size_t, OSString**)); a bare NULL second argument
# converts to both and the call is ambiguous (native run 48955496806
# compile failure at miniamfi_entitlements.cpp:61). The explicit
# (OSString **)NULL cast selects the two-argument overload; the call
# semantics (errorString = NULL) stay identical to upstream.
UNSERIALIZE_CALL_ANCHOR = "OSUnserializeXML(text, NULL)"
UNSERIALIZE_CALL_FIXED = "OSUnserializeXML(text, (OSString **)NULL)"

# Repo-original bridge. 4903 kern_return.h has no KERN_NOT_FOUND (12377
# addition); the vendored body only compares against KERN_SUCCESS, so
# KERN_FAILURE is semantically safe. kalloc(size) blocks (canblock TRUE),
# matching Z_WAITOK; the flags argument is swallowed.
COMPAT_HEADER = (
    "/* Y35A miniamfi compat bridge (repo-original, not vendored).\n"
    " *\n"
    " * Maps the four xnu-12377 APIs used by the vendored\n"
    " * miniamfi_entitlements.cpp onto their 4903 equivalents:\n"
    " *   KERN_NOT_FOUND  -> KERN_FAILURE (12377-only return code; the body\n"
    " *                      only compares against KERN_SUCCESS)\n"
    " *   kalloc_data     -> kalloc (4903 kalloc blocks, matching Z_WAITOK)\n"
    " *   kfree_data      -> kfree\n"
    " *   Z_WAITOK        -> 0 (4903 kalloc has no flags system; swallowed)\n"
    " */\n"
    "#ifndef _Y35A_AMFI_COMPAT_4903_H_\n"
    "#define _Y35A_AMFI_COMPAT_4903_H_\n"
    "#if defined(XNU_NATIVE_MINIAMFI) && XNU_NATIVE_MINIAMFI\n"
    "\n"
    "#include <mach/kern_return.h>\n"
    "#include <kern/kalloc.h>\n"
    "\n"
    "#define KERN_NOT_FOUND KERN_FAILURE\n"
    "#define kalloc_data(size, flags) kalloc(size)\n"
    "#define kfree_data(addr, size) kfree(addr, size)\n"
    "#define Z_WAITOK 0\n"
    "\n"
    "#endif /* XNU_NATIVE_MINIAMFI */\n"
    "#endif /* _Y35A_AMFI_COMPAT_4903_H_ */\n")

# libkern/conf/files registration: anchor on the minicrypto shell line
# added at order 36; trailing context is the img4 line (note the space
# before the tabs, verbatim from the pristine file).
CONF_FILES_ANCHOR = "libkern/minicrypto/y35a_minicrypto_4903.c\tstandard"
CONF_FILES_ADD = [
    "",
    "libkern/amfi/miniamfi_entitlements.cpp\tstandard",
]
CONF_FILES_TRAILING = "libkern/img4/interface.c \t\tstandard"


def sha256(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def extract_sources(source: Path) -> dict:
    """Return target relpath -> bytes; cpp byte-exact from the pinned commit."""
    result = subprocess.run(
        ["git", "-C", str(source), "show",
         f"{MINIAMFI_SOURCE_COMMIT}:{CPP_SOURCE}"],
        capture_output=True)
    if result.returncode:
        raise SystemExit(
            f"cannot extract {CPP_SOURCE} at pin {MINIAMFI_SOURCE_COMMIT} "
            f"from {source}: {result.stderr.decode(errors='replace')}")
    text = result.stdout.decode("utf-8")
    if text.count(COMPAT_INCLUDE_ANCHOR) != 1:
        raise SystemExit(
            "miniamfi_entitlements.cpp: string.h include anchor hits "
            f"{text.count(COMPAT_INCLUDE_ANCHOR)} (need exactly 1)")
    text = text.replace(
        COMPAT_INCLUDE_ANCHOR, COMPAT_INCLUDE_ANCHOR + COMPAT_INCLUDE_BLOCK)
    if text.count(UNSERIALIZE_CALL_ANCHOR) != 1:
        raise SystemExit(
            "miniamfi_entitlements.cpp: bare-NULL OSUnserializeXML call "
            f"anchor hits {text.count(UNSERIALIZE_CALL_ANCHOR)} "
            "(need exactly 1)")
    text = text.replace(UNSERIALIZE_CALL_ANCHOR, UNSERIALIZE_CALL_FIXED)
    return {
        CPP_TARGET: text.encode("utf-8"),
        COMPAT_TARGET: COMPAT_HEADER.encode("utf-8"),
    }


def added_file_diff(rel: str, data: bytes) -> str:
    text = data.decode("utf-8")
    lines = text.split("\n")
    if lines and lines[-1] == "":
        lines.pop()
    else:
        raise SystemExit(f"{rel}: source does not end with a newline")
    parts = [f"--- /dev/null\n+++ b/{rel}\n@@ -0,0 +1,{len(lines)} @@\n"]
    parts.extend("+" + line + "\n" for line in lines)
    return "".join(parts)


def order6_stub_lines() -> list:
    """The 48-line order-6 stub body: the pre-image of the in-place swap."""
    text = ORDER6_PATCH.read_text()
    segment = text.split(f"+++ b/{SHELL_TARGET}", 1)[1]
    lines = [line[1:] for line in segment.split("\n") if line.startswith("+")]
    if len(lines) != 48:
        raise SystemExit(
            f"order-6 stub has {len(lines)} lines (expected 48); "
            "the swap pre-image drifted")
    return lines


def swap_hunk(new_text: bytes) -> str:
    """Whole-file replacement hunk @@ -1,48 +1,N @@ (no context: every
    line of the stub is removed, every line of the shell is added)."""
    old_lines = order6_stub_lines()
    new_lines = new_text.decode("utf-8").split("\n")
    if new_lines and new_lines[-1] == "":
        new_lines.pop()
    else:
        raise SystemExit("shell template does not end with a newline")
    parts = [f"--- a/{SHELL_TARGET}\n+++ b/{SHELL_TARGET}\n"
             f"@@ -1,{len(old_lines)} +1,{len(new_lines)} @@\n"]
    parts.extend("-" + line + "\n" for line in old_lines)
    parts.extend("+" + line + "\n" for line in new_lines)
    return "".join(parts)


def context_hunk(rel: str, lines: list, anchor_idx: int, added: list,
                 trailing_anchor: str) -> str:
    """One hunk: 3 context lines before the anchor, inserted lines after
    the anchor line, 3 context lines after (minicrypto recipe)."""
    start = anchor_idx - 3
    end = anchor_idx + 4
    old_count = end - start
    new_count = old_count + len(added)
    if trailing_anchor not in lines[start:end]:
        raise SystemExit(f"{rel}: trailing anchor {trailing_anchor!r} outside hunk")
    body = []
    for i in range(start, end):
        body.append(" " + lines[i] + "\n")
        if i == anchor_idx:
            body.extend("+" + line + "\n" for line in added)
    return (f"--- a/{rel}\n+++ b/{rel}\n"
            f"@@ -{start + 1},{old_count} +{start + 1},{new_count} @@\n"
            + "".join(body))


def edit_hunks(source_tree: Path) -> str:
    """Hunks against the post-chain tree (orders 0-38 already applied)."""
    out = []
    stub = (source_tree / SHELL_TARGET).read_text()
    expected_stub = "\n".join(order6_stub_lines()) + "\n"
    if stub != expected_stub:
        raise SystemExit(
            "post-chain kern_phase_a_amfi.c differs from the order-6 stub; "
            "another chain patch touched the swap pre-image")
    out.append(swap_hunk(SHELL_TEMPLATE.read_bytes()))
    cf = (source_tree / "libkern/conf/files").read_text().split("\n")
    idx = [i for i, line in enumerate(cf) if line == CONF_FILES_ANCHOR]
    if len(idx) != 1:
        raise SystemExit(f"conf/files anchor hits: {len(idx)} (need exactly 1)")
    out.append(context_hunk("libkern/conf/files", cf, idx[0], CONF_FILES_ADD,
                            CONF_FILES_TRAILING))
    return "".join(out)


def generate(source: Path, source_tree: Path) -> bytes:
    files = extract_sources(source)
    parts = [added_file_diff(rel, data) for rel, data in files.items()]
    parts.append(edit_hunks(source_tree))
    return "".join(parts).encode("utf-8")


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--source", type=Path, default=DEFAULT_SOURCE)
    ap.add_argument("--source-tree", type=Path, required=True,
                    help="XNU 4903 tree with chain orders 0-38 already applied")
    ap.add_argument("--check", action="store_true",
                    help="compare regenerated bytes against checked-in patch")
    ap.add_argument("--out", type=Path, default=PATCH_PATH)
    args = ap.parse_args()

    data = generate(args.source, args.source_tree)
    if args.check:
        current = args.out.read_bytes()
        if current == data:
            print(f"miniamfi vendor check: byte-identical, sha256 {sha256(data)}")
            return 0
        sys.stdout.writelines(difflib.unified_diff(
            current.decode().splitlines(keepends=True),
            data.decode().splitlines(keepends=True),
            fromfile="checked-in", tofile="regenerated"))
        print("miniamfi vendor check: MISMATCH")
        return 1
    args.out.write_bytes(data)
    print(f"wrote {args.out} ({len(data)} bytes, sha256 {sha256(data)})")
    for rel, payload in extract_sources(args.source).items():
        print(f"  {rel}: sha256 {sha256(payload)}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())