#!/usr/bin/env python3
"""Regenerate patches/xnu/native-y35a-hfs-root-v1.patch from pinned sources.

The patch is derived, not hand-maintained (exp-31 slice 2, design doc
docs/board/exp30-integration-plan.md section 2). Chain position: the
patch is not yet on the fallback-v3 chain; it joins at exp-31 as order
37, after the exp-30 instrumentation patch (order 35, already on the
chain) and the minicrypto patch (order 36). Its context hunks are
byte-identical whether or not the minicrypto patch is applied first
(minicrypto touches libkern/conf/files + osfmk/arm/arm_init.c only), so
--source-tree accepts the post-chain tree at order 35 or 36. Sources:
  - hfs-407.30.1 core/*.c (38 files) + core/*.h (30 files) +
    hfs_encodings/hfs_encodings.h, APSL-2.0, pinned commit
    HFS_SOURCE_COMMIT below; extracted byte-exact via
    `git -C <source> show <commit>:<path>`. 13 core files carry MacRoman
    bytes in comments, so the diff payload is emitted as latin-1
    round-trip bytes, never re-encoded.
  - recorded source edit 3: core/hfs_readwrite.c shims ubc_create_upl
    onto ubc_create_upl_kernel(…, VM_KERN_MEMORY_FILE) after the first
    sys/ubc.h include (second CI compile run 48368013658).
  - recorded source edit 2: core/hfs_journal.c swaps userspace
    sysctlbyname for in-kernel kernel_sysctlbyname (extern added after
    the sys/sysctl.h include; first CI compile run 48357298701).
  - recorded source edit 1: core/hfs_iokit.h swaps its
    <AppleKeyStore/AppleKeyStoreFSServices.h> include (closed kext header,
    absent from the 4903 public drop) for the local y35a_aks_stub.h.
  - glue + AKS type stub: scripts/ci/templates/y35a_hfs_glue.c and
    y35a_aks_stub.h, reviewed in-tree.

Edits to the chain (all against the post-chain tree, orders 0-35 applied):
  - bsd/conf/files: register the 38 core .c files plus the glue as
    `standard` (guarded inside the glue by XNU_NATIVE_HFS).
  - bsd/conf/Makefile.template: per-file flags for every HFS object
    (makedefs/MakeInc.rule C_RULE_1A expands ${$@_CFLAGS_ADD}):
    CONFIG_PROTECT=0 CONFIG_HFS_STD=0 HFS_COMPRESSION=1
    HFS_CONFIG_KEY_ROLL=0 TARGET_OS_EMBEDDED=1. The kernel build itself
    keeps CONFIG_PROTECT/NAMEDSTREAMS/QUOTA enabled (MASTER.arm64
    FILESYS_DEV); only the vendored kext-generation sources are trimmed,
    and every trimmed macro touches only HFS-private structs.
    HFS_COMPRESSION stays 1 (kernel-wide default): hfs_vfsutils.c:3753
    (check_for_dataless_file) and hfs_vnops.c:5704 (readdirattr
    UF_COMPRESSED) reach VTOCMP()/c_decmp/hfs_file_is_compressed without
    any HFS_COMPRESSION guard, and those only exist under
    HFS_COMPRESSION (hfs_cnode.h:350); turning it off breaks the
    compile (guard-stack scan, 2026-12-09). Every decmpfs KPI it needs
    exists in 4903 (bsd/sys/decmpfs.h + bsd/kern/decmpfs.c, `standard`
    in bsd/conf/files:189), so =1 compiles with zero extra source edits.
    -Wno-error keeps the -Weverything kernel flags from failing on
    2016-era kext style; first CI compile decides if more is needed.
  - bsd/kern/bsd_init.c: declare + call y35a_hfs_register() between
    Y35A_TMARK(0x38) and the vfs_mountroot() loop, guarded by
    XNU_NATIVE_HFS.

Usage:
  vendor_hfs_core.py [--source DIR] --source-tree DIR [--check] [--out PATH]
--check regenerates in memory and compares against the checked-in patch.
"""
import argparse
import difflib
import hashlib
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
HFS_SOURCE_COMMIT = "8739f992afd296878117b2ba93490e72c26d4b47"
DEFAULT_SOURCE = Path("/Users/lingion_k/unixnu-ref-hfs-407.30.1")
PATCH_PATH = ROOT / "patches/xnu/native-y35a-hfs-root-v1.patch"
GLUE_TEMPLATE = ROOT / "scripts/ci/templates/y35a_hfs_glue.c"
AKS_TEMPLATE = ROOT / "scripts/ci/templates/y35a_aks_stub.h"

GLUE_TARGET = "bsd/hfs/y35a_hfs_glue.c"
AKS_TARGET = "bsd/hfs/y35a_aks_stub.h"

# Recorded source edit 1 (design 2.2: every adaptation recorded).
IOKIT_INCLUDE_OLD = "#include <AppleKeyStore/AppleKeyStoreFSServices.h>"
IOKIT_INCLUDE_NEW = '#include "y35a_aks_stub.h"'

# Recorded source edit 2 (first CI compile, run 48357298701, 1 error):
# hfs_journal.c size_up_tbuffer calls userspace sysctlbyname("hw.memsize");
# in-kernel 4903 only exports kernel_sysctlbyname (kern_newsysctl.c:1847,
# declared locally at :128, not in sys/sysctl.h). Add the extern after the
# sysctl.h include and swap the single call site.
JOURNAL_SYSCTL_INCLUDE_ANCHOR = "#include <sys/sysctl.h>\n"
JOURNAL_SYSCTL_EXTERN = (
    "/* Y35A-EXP31 adaptation: in-kernel equivalent of sysctlbyname;\n"
    " * declared locally in kern_newsysctl.c, not exported via sysctl.h. */\n"
    "extern int kernel_sysctlbyname(const char *name, void *oldp,\n"
    "    size_t *oldlenp, void *newp, size_t newlen);\n")
JOURNAL_CALL_OLD = '\tsysctlbyname("hw.memsize", &memsize, &l, NULL, 0);'
JOURNAL_CALL_NEW = '\tkernel_sysctlbyname("hw.memsize", &memsize, &l, NULL, 0);'

# Recorded source edit 3 (second CI compile, run 48368013658, 2 errors):
# hfs_readwrite.c calls ubc_create_upl, which 4903 sys/ubc.h declares only
# under !XNU_KERNEL_PRIVATE (:135-137) and no .c defines; the KERNEL_PRIVATE
# equivalent is ubc_create_upl_kernel with an explicit vm_tag (in-tree
# precedent decmpfs.c:1501 uses VM_KERN_MEMORY_FILE). A KPI-name shim after
# the first ubc.h include keeps both compiled call sites byte-exact; the
# third site sits inside #if CONFIG_PROTECT (=0 in the trim flags).
READWRITE_UBC_INCLUDE_ANCHOR = "#include <sys/ubc.h>\n"
READWRITE_UPL_SHIM = (
    "/* Y35A-EXP31 adaptation: 4903 hides ubc_create_upl behind\n"
    " * !XNU_KERNEL_PRIVATE and defines only ubc_create_upl_kernel;\n"
    " * route the KPI name onto it with the decmpfs.c file tag. */\n"
    "#define ubc_create_upl(vp, off, size, uplp, plp, flags) \\\n"
    "\tubc_create_upl_kernel((vp), (off), (size), (uplp), (plp), \\\n"
    "\t    (flags), VM_KERN_MEMORY_FILE)\n")

# Per-file compile flags for every vendored object (see module docstring).
HFS_OBJECT_FLAGS = (
    "-DCONFIG_PROTECT=0 -DCONFIG_HFS_STD=0 -DHFS_COMPRESSION=1 "
    "-DHFS_CONFIG_KEY_ROLL=0 -DTARGET_OS_EMBEDDED=1 -Wno-error"
)

CONF_FILES_ANCHOR = "bsd/kern/kern_backtrace.c\t\tstandard"
TEMPLATE_ANCHOR = (
    "pthread_support.o_CFLAGS_ADD\t\t+= -Wno-unused-parameter -Wno-missing-prototypes"
)
BSD_INCLUDE_ANCHOR = "extern void IOSecureBSDRoot(const char * rootName);"
BSD_CALL_ANCHOR = "\t\tY35A_TMARK(0x38);"


def sha256(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def git_show(source: Path, rel: str) -> bytes:
    result = subprocess.run(
        ["git", "-C", str(source), "show", f"{HFS_SOURCE_COMMIT}:{rel}"],
        capture_output=True)
    if result.returncode:
        raise SystemExit(
            f"cannot extract {rel} at pin {HFS_SOURCE_COMMIT} from {source}: "
            f"{result.stderr.decode(errors='replace')}")
    return result.stdout


def vendor_files(source: Path) -> dict:
    """target relpath -> bytes. Core .c/.h lists come from the pinned tree."""
    listing = subprocess.run(
        ["git", "-C", str(source), "ls-tree", "--name-only",
         HFS_SOURCE_COMMIT, "core/"],
        capture_output=True, check=True).stdout.decode().split("\n")
    core = sorted(p for p in listing if p.endswith((".c", ".h")))
    cs = [p for p in core if p.endswith(".c")]
    hs = [p for p in core if p.endswith(".h")]
    if len(cs) != 38 or len(hs) != 30:
        raise SystemExit(f"pin core inventory drift: {len(cs)} .c / {len(hs)} .h")
    out = {}
    for rel in core:
        data = git_show(source, rel)
        name = rel[len("core/"):]
        if name == "hfs_iokit.h":
            text = data.decode("latin-1")
            if text.count(IOKIT_INCLUDE_OLD) != 1:
                raise SystemExit("hfs_iokit.h AppleKeyStore include anchor drift")
            data = text.replace(IOKIT_INCLUDE_OLD, IOKIT_INCLUDE_NEW).encode("latin-1")
        if name == "hfs_readwrite.c":
            text = data.decode("latin-1")
            if text.count(READWRITE_UBC_INCLUDE_ANCHOR) != 2:
                raise SystemExit("hfs_readwrite.c ubc.h include anchor drift")
            text = text.replace(
                READWRITE_UBC_INCLUDE_ANCHOR,
                READWRITE_UBC_INCLUDE_ANCHOR + READWRITE_UPL_SHIM, 1)
            data = text.encode("latin-1")
        if name == "hfs_journal.c":
            text = data.decode("latin-1")
            if text.count(JOURNAL_SYSCTL_INCLUDE_ANCHOR) != 1:
                raise SystemExit("hfs_journal.c sysctl.h include anchor drift")
            if text.count(JOURNAL_CALL_OLD) != 1:
                raise SystemExit("hfs_journal.c sysctlbyname call anchor drift")
            text = text.replace(
                JOURNAL_SYSCTL_INCLUDE_ANCHOR,
                JOURNAL_SYSCTL_INCLUDE_ANCHOR + JOURNAL_SYSCTL_EXTERN)
            text = text.replace(JOURNAL_CALL_OLD, JOURNAL_CALL_NEW)
            data = text.encode("latin-1")
        out[f"bsd/hfs/{name}"] = data
    out["bsd/hfs_encodings/hfs_encodings.h"] = git_show(
        source, "hfs_encodings/hfs_encodings.h")
    out[AKS_TARGET] = AKS_TEMPLATE.read_bytes()
    out[GLUE_TARGET] = GLUE_TEMPLATE.read_bytes()
    return out, cs


def added_file_diff(rel: str, data: bytes) -> bytes:
    text = data.decode("latin-1")
    lines = text.split("\n")
    if lines and lines[-1] == "":
        lines.pop()
    else:
        raise SystemExit(f"{rel}: source does not end with a newline")
    parts = [f"--- /dev/null\n+++ b/{rel}\n@@ -0,0 +1,{len(lines)} @@\n"]
    parts.extend("+" + l + "\n" for l in lines)
    return "".join(parts).encode("latin-1")


def context_hunk(rel: str, lines: list, anchor_idx: int, added: list,
                 trailing_anchor: str) -> str:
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
            body.extend("+" + l + "\n" for l in added)
    return (f"--- a/{rel}\n+++ b/{rel}\n"
            f"@@ -{start + 1},{old_count} +{start + 1},{new_count} @@\n"
            + "".join(body))


def one_anchor(lines: list, anchor: str, label: str) -> int:
    idx = [i for i, l in enumerate(lines) if l == anchor]
    if len(idx) != 1:
        raise SystemExit(f"{label} anchor hits: {len(idx)} (need exactly 1)")
    return idx[0]


def edit_hunks(source_tree: Path, core_cs: list) -> bytes:
    out = []
    cf = (source_tree / "bsd/conf/files").read_text().split("\n")
    i = one_anchor(cf, CONF_FILES_ANCHOR, "bsd/conf/files")
    add = [""] + [f"bsd/hfs/{Path(p).name}\t\t\tstandard" for p in core_cs]
    add.append(f"{GLUE_TARGET}\t\t\tstandard")
    out.append(context_hunk("bsd/conf/files", cf, i, add,
                            "bsd/kern/kern_clock.c\t\t\tstandard"))

    mt = (source_tree / "bsd/conf/Makefile.template").read_text().split("\n")
    i = one_anchor(mt, TEMPLATE_ANCHOR, "Makefile.template")
    objects = [Path(p).stem + ".o" for p in core_cs] + ["y35a_hfs_glue.o"]
    add = ["", "# Vendored hfs-407.30.1 (exp-31 slice 2): kext-generation sources",
           "# compiled against the 4903 kernel with the HFS-private feature",
           "# macros trimmed; kernel-wide CONFIG_PROTECT stays untouched."]
    add += [f"{obj}_CFLAGS_ADD\t+= {HFS_OBJECT_FLAGS}" for obj in objects]
    out.append(context_hunk("bsd/conf/Makefile.template", mt, i, add,
                            "OBJS_NO_SIGN_COMPARE =\t\t\\"))

    bi = (source_tree / "bsd/kern/bsd_init.c").read_text().split("\n")
    i = one_anchor(bi, BSD_INCLUDE_ANCHOR, "bsd_init include")
    out.append(context_hunk("bsd/kern/bsd_init.c", bi, i, [
        "#if defined(XNU_NATIVE_HFS) && XNU_NATIVE_HFS",
        "extern void y35a_hfs_register(void);",
        "#endif",
    ], "extern kern_return_t IOKitBSDInit(void );"))
    i = one_anchor(bi, BSD_CALL_ANCHOR, "bsd_init call")
    out.append(context_hunk("bsd/kern/bsd_init.c", bi, i, [
        "#if defined(XNU_NATIVE_HFS) && XNU_NATIVE_HFS",
        "\t\ty35a_hfs_register();",
        "#endif",
    ], "#endif"))
    return "".join(out).encode("latin-1")


def generate(source: Path, source_tree: Path) -> bytes:
    files, core_cs = vendor_files(source)
    parts = [added_file_diff(rel, data) for rel, data in files.items()]
    parts.append(edit_hunks(source_tree, core_cs))
    return b"".join(parts)


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--source", type=Path, default=DEFAULT_SOURCE)
    ap.add_argument("--source-tree", type=Path, required=True,
                    help="XNU 4903 tree with chain orders 0-35 applied "
                         "(minicrypto order 36 optional, disjoint files)")
    ap.add_argument("--check", action="store_true",
                    help="compare regenerated bytes against checked-in patch")
    ap.add_argument("--out", type=Path, default=PATCH_PATH)
    args = ap.parse_args()

    data = generate(args.source, args.source_tree)
    if args.check:
        current = args.out.read_bytes()
        if current == data:
            print(f"hfs vendor check: byte-identical, sha256 {sha256(data)}")
            return 0
        sys.stdout.writelines(difflib.unified_diff(
            current.decode("latin-1").splitlines(keepends=True),
            data.decode("latin-1").splitlines(keepends=True),
            fromfile="checked-in", tofile="regenerated"))
        print("hfs vendor check: MISMATCH")
        return 1
    args.out.write_bytes(data)
    print(f"wrote {args.out} ({len(data)} bytes, sha256 {sha256(data)})")
    files, _ = vendor_files(args.source)
    print(f"  vendored files: {len(files)}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())