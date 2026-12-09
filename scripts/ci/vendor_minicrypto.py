#!/usr/bin/env python3
"""Regenerate patches/xnu/native-y35a-minicrypto-v1.patch from pinned sources.

The patch is derived, not hand-maintained (audit wheel-reinvention class 2
anti-pattern avoidance). Sources:
  - algorithm bodies + header: hakios-xnu-kernel crypto/{mc_digests.c,mc_aes.c,
    minicrypto.h}, MIT, pinned commit MINICRYPTO_SOURCE_COMMIT below; extracted
    byte-exact via `git -C <source> show <commit>:crypto/<file>`.
  - 4903 registration shell: scripts/ci/templates/y35a_minicrypto_4903.c,
    reviewed in-tree (drops the 16 Darwin-27-only fields, adds 17 refusal
    stubs, explicit y35a_minicrypto_init instead of STARTUP/cckprng).

Edits to the chain:
  - libkern/conf/files: register the three vendored files as `standard`
    (the T7001 DEVELOPMENT config enables `crypto` only through VPN/IPSEC;
    standard avoids depending on that and is guarded inside each file).
  - osfmk/arm/arm_init.c: declare + call y35a_minicrypto_init() between
    Y35A_TMARK(0x07) and machine_startup(), guarded by XNU_NATIVE_MINICRYPTO.

Usage:
  vendor_minicrypto.py [--source DIR] [--check] [--out PATH]
--check regenerates in memory and compares against the checked-in patch.
"""
import argparse
import difflib
import hashlib
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
MINICRYPTO_SOURCE_COMMIT = "e72c3edd61e1fde30a1588fabdfb6c00b97b861e"
DEFAULT_SOURCE = Path("/Users/lingion_k/unixnu-external-refs/hakios-xnu-kernel")
PATCH_PATH = ROOT / "patches/xnu/native-y35a-minicrypto-v1.patch"
SHELL_TEMPLATE = ROOT / "scripts/ci/templates/y35a_minicrypto_4903.c"

VENDOR_FILES = [
    ("crypto/mc_digests.c", "libkern/minicrypto/mc_digests.c"),
    ("crypto/mc_aes.c", "libkern/minicrypto/mc_aes.c"),
    ("crypto/minicrypto.h", "libkern/minicrypto/minicrypto.h"),
]
SHELL_TARGET = "libkern/minicrypto/y35a_minicrypto_4903.c"

# Recorded adaptation 1 (first CI compile, run 48357298701, 5 errors):
# hakios mc_digests.c calls value-style cc_load/cc_store helpers from a
# newer corecrypto; 4903 cc_priv.h only ships the statement-style
# CC_LOAD/CC_STORE macro family. Bridge the five names used, nothing else.
DIGEST_EXTERN_ANCHOR = (
    "extern void ccdigest_final_64be(const struct ccdigest_info *di, "
    "ccdigest_ctx_t ctx, unsigned char *digest);")
# Recorded adaptation 2 (second CI compile, run 48368013658, 1 error):
# mc_aes.c uses bool (mc_aes_keyed) but 4903 corecrypto headers never pull
# stdbool.h; add the include after string.h (in-tree precedent ubc_subr.c).
AES_STRING_INCLUDE_ANCHOR = "#include <string.h>\n"
AES_STDBOOL_BLOCK = (
    "/* Y35A-EXP31 adaptation: bool for mc_aes_keyed; 4903 corecrypto\n"
    " * headers do not pull stdbool.h (in-tree precedent ubc_subr.c). */\n"
    "#include <stdbool.h>\n")

DIGEST_BRIDGE_BLOCK = (
    "\n"
    "/* Y35A-EXP31 adaptation: 4903 cc_priv.h provides only the\n"
    " * statement-style CC_LOAD/CC_STORE macro family; hakios targets a\n"
    " * newer corecrypto with value-style cc_load/cc_store helpers.\n"
    " * Bridge the five names used below onto the 4903 macros. */\n"
    "static inline uint32_t cc_load32_le(const void *p)\n"
    "{ uint32_t v; CC_LOAD32_LE(v, p); return v; }\n"
    "static inline void cc_store32_le(uint32_t v, void *p)\n"
    "{ CC_STORE32_LE(v, p); }\n"
    "static inline uint32_t cc_load32_be(const void *p)\n"
    "{ uint32_t v; CC_LOAD32_BE(v, p); return v; }\n"
    "static inline uint64_t cc_load64_be(const void *p)\n"
    "{ uint64_t v; CC_LOAD64_BE(v, p); return v; }\n"
    "static inline void cc_store64_be(uint64_t v, void *p)\n"
    "{ CC_STORE64_BE(v, p); }\n")

# (anchor line verbatim, added lines, position)
CONF_FILES_ANCHOR = "libkern/crypto/corecrypto_chacha20poly1305.c\toptional\tcrypto"
CONF_FILES_ADD = [
    "",
    "libkern/minicrypto/mc_digests.c\t\t\tstandard",
    "libkern/minicrypto/mc_aes.c\t\t\tstandard",
    "libkern/minicrypto/y35a_minicrypto_4903.c\tstandard",
]
ARM_INCLUDE_ANCHOR = "#include <arm/y35a_diag.h>"
ARM_INCLUDE_ADD = [
    "",
    "#if defined(XNU_NATIVE_MINICRYPTO) && XNU_NATIVE_MINICRYPTO",
    "extern void y35a_minicrypto_init(void);",
    "#endif",
]
ARM_CALL_ANCHOR = "\tY35A_TMARK(0x07);"
ARM_CALL_ADD = [
    "#if defined(XNU_NATIVE_MINICRYPTO) && XNU_NATIVE_MINICRYPTO",
    "\ty35a_minicrypto_init();",
    "#endif",
]


def sha256(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def extract_sources(source: Path) -> dict:
    """Return target relpath -> bytes, byte-exact from the pinned commit."""
    out = {}
    for src_rel, dst_rel in VENDOR_FILES:
        result = subprocess.run(
            ["git", "-C", str(source), "show",
             f"{MINICRYPTO_SOURCE_COMMIT}:{src_rel}"],
            capture_output=True)
        if result.returncode:
            raise SystemExit(
                f"cannot extract {src_rel} at pin {MINICRYPTO_SOURCE_COMMIT} "
                f"from {source}: {result.stderr.decode(errors='replace')}")
        payload = result.stdout
        if dst_rel == "libkern/minicrypto/mc_digests.c":
            text = payload.decode("utf-8")
            anchor = DIGEST_EXTERN_ANCHOR + "\n"
            if text.count(anchor) != 1:
                raise SystemExit(
                    "mc_digests.c: ccdigest_final_64be extern anchor hits "
                    f"{text.count(anchor)} (need exactly 1)")
            text = text.replace(anchor, anchor + DIGEST_BRIDGE_BLOCK)
            payload = text.encode("utf-8")
        if dst_rel == "libkern/minicrypto/mc_aes.c":
            text = payload.decode("utf-8")
            if text.count(AES_STRING_INCLUDE_ANCHOR) != 1:
                raise SystemExit(
                    "mc_aes.c: string.h include anchor hits "
                    f"{text.count(AES_STRING_INCLUDE_ANCHOR)} (need exactly 1)")
            text = text.replace(
                AES_STRING_INCLUDE_ANCHOR,
                AES_STRING_INCLUDE_ANCHOR + AES_STDBOOL_BLOCK)
            payload = text.encode("utf-8")
        out[dst_rel] = payload
    out[SHELL_TARGET] = SHELL_TEMPLATE.read_bytes()
    return out


def added_file_diff(rel: str, data: bytes) -> str:
    text = data.decode("utf-8")
    lines = text.split("\n")
    if lines and lines[-1] == "":
        lines.pop()
    else:
        raise SystemExit(f"{rel}: source does not end with a newline")
    parts = [f"--- /dev/null\n+++ b/{rel}\n@@ -0,0 +1,{len(lines)} @@\n"]
    parts.extend("+" + l + "\n" for l in lines)
    return "".join(parts)


def context_hunk(rel: str, lines: list, anchor_idx: int, added: list,
                 trailing_anchor: str) -> str:
    """One hunk: 3 context lines before anchor_idx, inserted lines after the
    anchor line, 3 context lines after. Lines are without newline."""
    start = anchor_idx - 3
    end = anchor_idx + 4  # exclusive: anchor + 3 following context lines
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


def edit_hunks(source_tree: Path) -> str:
    """Hunks against the post-chain tree (the fallback-v3 chain already applied).

    The minicrypto patch is not on the fallback-v3 chain: it joins at exp-31
    (order 36 after the exp-30 instrumentation patch at order 35).
    """
    out = []
    cf = (source_tree / "libkern/conf/files").read_text().split("\n")
    idx = [i for i, l in enumerate(cf) if l == CONF_FILES_ANCHOR]
    if len(idx) != 1:
        raise SystemExit(f"conf/files anchor hits: {len(idx)} (need exactly 1)")
    out.append(context_hunk("libkern/conf/files", cf, idx[0], CONF_FILES_ADD,
                            "libkern/img4/interface.c \t\tstandard"))
    ai = (source_tree / "osfmk/arm/arm_init.c").read_text().split("\n")
    idx = [i for i, l in enumerate(ai) if l == ARM_INCLUDE_ANCHOR]
    if len(idx) != 1:
        raise SystemExit(f"arm_init include anchor hits: {len(idx)}")
    out.append(context_hunk("osfmk/arm/arm_init.c", ai, idx[0], ARM_INCLUDE_ADD,
                            "extern vm_offset_t intstack_top;"))
    idx = [i for i, l in enumerate(ai) if l == ARM_CALL_ANCHOR]
    if len(idx) != 1:
        raise SystemExit(f"arm_init call anchor hits: {len(idx)}")
    out.append(context_hunk("osfmk/arm/arm_init.c", ai, idx[0], ARM_CALL_ADD,
                            "\tmachine_startup(args);"))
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
                    help="XNU 4903 tree with the fallback-v3 chain already applied")
    ap.add_argument("--check", action="store_true",
                    help="compare regenerated bytes against checked-in patch")
    ap.add_argument("--out", type=Path, default=PATCH_PATH)
    args = ap.parse_args()

    data = generate(args.source, args.source_tree)
    if args.check:
        current = args.out.read_bytes()
        if current == data:
            print(f"minicrypto vendor check: byte-identical, sha256 {sha256(data)}")
            return 0
        sys.stdout.writelines(difflib.unified_diff(
            current.decode().splitlines(keepends=True),
            data.decode().splitlines(keepends=True),
            fromfile="checked-in", tofile="regenerated"))
        print("minicrypto vendor check: MISMATCH")
        return 1
    args.out.write_bytes(data)
    print(f"wrote {args.out} ({len(data)} bytes, sha256 {sha256(data)})")
    for rel, payload in extract_sources(args.source).items():
        print(f"  {rel}: sha256 {sha256(payload)}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())