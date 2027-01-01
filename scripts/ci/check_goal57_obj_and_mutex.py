#!/usr/bin/env python3
"""Static gate for goal57: PSHOLD dry-run writer exclusion and cache mutex.

Pure standard library. Reads the cache sources, the PSHOLD patch text and the
symbol tables of object files (through nm). It writes only the optional JSON
report and never touches a device.
"""

import argparse
import hashlib
import json
import os
import re
import subprocess
import sys

DEFAULT_SOURCE_ROOT = (
    "/Users/lingion_k/unixnu-offline-scratch/m7-v115-prep/"
    "v143-xc-goal7-exit-coord-producer/base-b5d64301"
)
DEFAULT_PSHOLD_PATCH = (
    "/Users/lingion_k/unixnu-offline-scratch/m7-v115-prep/"
    "v143-xc-goal7-exit-coord-producer/integration/patches/xnu/"
    "native-y35a-pshold-v4-goal7-dry-run-isolate.patch"
)
SUBDEV_HEADER = "drivers/QcomSdcc/y35a_sdcc_cache_subdev_v1.h"
NATIVE_SDCC = "drivers/QcomSdcc/NativeSdcc.cpp"
MOUNT_SIGNATURE = "bool mount(const CacheMountRecord &record"
TRIAL_ACTIVE_SIGNATURE = "bool NativeSdcc::trialActive() {"
REQUEST_SIGNATURE = "TrialMode requestedTrial() {"
TRIAL_LINE_CALL = "y35a_sdcc_cache_trial_line("
RW_TOKENS = ("y35a_cache_rw", "y35a_sdcc_cache_rw_requested")
DRY_RUN_GUARD = "#if CONFIG_Y35A_GOAL7_EXIT_DRY_RUN == 0"
LEGACY_STORE = "*(volatile uint32_t *)va = 0u;"
DRY_RUN_FORBIDDEN = (
    "volatile",
    LEGACY_STORE,
    "__atomic_compare_exchange_n",
    "y35a_pshold_clean_request(",
    "y35a_pshold_pmic_ready(",
)
LEGACY_WRITER_SYMBOLS = ("y35a_try_pshold", "_y35a_try_pshold")
KERNEL_OBJECT_PREFIX = "machine_routines"
NM_DEFINED = re.compile(r"^[0-9a-fA-F]+\s+([A-Za-z])\s+(\S+)$")
NM_UNDEFINED = re.compile(r"^\s+U\s+(\S+)$")

PASS = "PASS"
FAIL = "FAIL"
UNVERIFIED = "UNVERIFIED"
EXIT_CODES = {PASS: 0, FAIL: 1, UNVERIFIED: 3}


class InputError(Exception):
    pass


def read_text(path):
    if not os.path.isfile(path):
        raise InputError("missing input file: %s" % path)
    with open(path, encoding="utf-8", errors="replace") as handle:
        return handle.read()


def sha256_of(path):
    digest = hashlib.sha256()
    with open(path, "rb") as handle:
        for chunk in iter(lambda: handle.read(65536), b""):
            digest.update(chunk)
    return digest.hexdigest()


def line_number(text, needle):
    index = text.find(needle)
    if index < 0:
        return 0
    return text.count("\n", 0, index) + 1


def function_body(text, signature):
    start = text.find(signature)
    if start < 0:
        return None
    brace = text.find("{", start)
    if brace < 0:
        return None
    depth = 0
    for index in range(brace, len(text)):
        if text[index] == "{":
            depth += 1
        elif text[index] == "}":
            depth -= 1
            if depth == 0:
                return text[brace:index + 1]
    return None


def locate(path, text, needle):
    return {"file": path, "line": line_number(text, needle), "match": needle}


def make_check(check_id, name, problems, evidence, note=""):
    return {
        "id": check_id,
        "name": name,
        "status": FAIL if problems else PASS,
        "problems": problems,
        "evidence": evidence,
        "note": note,
    }


def rejects_rw(request):
    lines = request.splitlines()
    for index, line in enumerate(lines):
        if any(token in line for token in RW_TOKENS):
            window = " ".join(lines[index:index + 2])
            if "TrialMode::Off" in window:
                return True
    return False


def check_mutex(source_root):
    header_path = os.path.join(source_root, SUBDEV_HEADER)
    native_path = os.path.join(source_root, NATIVE_SDCC)
    header = read_text(header_path)
    native = read_text(native_path)
    problems = []
    evidence = []

    mount = function_body(header, MOUNT_SIGNATURE)
    if mount is None or TRIAL_LINE_CALL not in mount:
        problems.append("cache mount gate does not reject boot-line trial words")
    else:
        evidence.append(locate(SUBDEV_HEADER, header, TRIAL_LINE_CALL))

    trial_active = function_body(native, TRIAL_ACTIVE_SIGNATURE)
    if trial_active is None or TRIAL_LINE_CALL not in trial_active:
        problems.append("NativeSdcc::trialActive does not feed boot-line trial words to the mount")
    else:
        evidence.append(locate(NATIVE_SDCC, native, TRIAL_LINE_CALL))

    request = function_body(native, REQUEST_SIGNATURE)
    if request is None:
        problems.append("requestedTrial not found in NativeSdcc.cpp")
    elif not rejects_rw(request):
        problems.append("trial parser (requestedTrial) does not reject y35a_cache_rw=1 sharing the boot line")
    else:
        evidence.append(locate(NATIVE_SDCC, native, REQUEST_SIGNATURE))

    return make_check(
        "mutex-bidirectional",
        "Cache mutex: rw and trial exclusive in both directions",
        problems,
        evidence,
        note="The mount gate rejects trial words. The trial parser must also reject the rw word.",
    )


def check_pshold_patch(patch_path):
    text = read_text(patch_path)
    added = [
        (number, line[1:])
        for number, line in enumerate(text.splitlines(), 1)
        if line.startswith("+")
    ]
    name = "PSHOLD dry-run: legacy hardware writer excluded"
    guard = next((i for i, (_, body) in enumerate(added) if body.strip() == DRY_RUN_GUARD), None)
    if guard is None:
        return make_check("pshold-dry-run-writer-absent", name, ["dry-run guard line not found"], [])
    else_index = next(
        (i for i in range(guard + 1, len(added)) if added[i][1].strip() == "#else"), None
    )
    if else_index is None:
        return make_check("pshold-dry-run-writer-absent", name, ["no #else for the dry-run guard"], [])
    end_index = next(
        (i for i in range(else_index + 1, len(added)) if added[i][1].strip() == "#endif"), None
    )
    if end_index is None:
        return make_check("pshold-dry-run-writer-absent", name, ["no #endif closing the dry-run guard"], [])

    legacy = added[guard + 1:else_index]
    dry_run = added[else_index + 1:end_index]
    store_lines = [number for number, body in added if LEGACY_STORE in body]
    legacy_store = [number for number, body in legacy if LEGACY_STORE in body]
    problems = []
    if len(store_lines) != 1 or not legacy_store:
        problems.append("legacy hardware store is not confined to the non-dry-run branch")
    dry_text = "\n".join(body for _, body in dry_run)
    for token in DRY_RUN_FORBIDDEN:
        if token in dry_text:
            problems.append("dry-run branch still contains '%s'" % token)
    if "(void)reboot;" not in dry_text:
        problems.append("dry-run writer is not the no-op stub")

    evidence = [
        {"file": patch_path, "line": added[guard][0], "match": DRY_RUN_GUARD},
        {"file": patch_path, "line": added[else_index][0], "match": "#else"},
    ]
    if store_lines:
        evidence.append({"file": patch_path, "line": store_lines[0], "match": LEGACY_STORE})
    return make_check(
        "pshold-dry-run-writer-absent",
        name,
        problems,
        evidence,
        note="Checks the patch text. The compiled object is checked by the objects step.",
    )


def parse_nm(output):
    defined = set()
    undefined = set()
    for line in output.splitlines():
        match = NM_DEFINED.match(line.rstrip())
        if match:
            defined.add(match.group(2))
            continue
        match = NM_UNDEFINED.match(line.rstrip())
        if match:
            undefined.add(match.group(1))
    return {"defined": defined, "undefined": undefined}


def read_symbols(path):
    nm = "/usr/bin/nm" if os.path.exists("/usr/bin/nm") else "nm"
    result = subprocess.run([nm, path], capture_output=True, text=True, check=False)
    if result.returncode != 0:
        raise InputError("nm failed on %s: %s" % (path, result.stderr.strip()))
    return parse_nm(result.stdout)


def check_objects(object_paths, symbol_reader):
    name = "Objects: no legacy PSHOLD writer symbol defined"
    if not object_paths:
        return {
            "id": "legacy-writer-absent-objects",
            "name": name,
            "status": UNVERIFIED,
            "problems": [],
            "evidence": [],
            "note": "No object supplied. The nm check did not run.",
        }
    problems = []
    evidence = []
    kernel_seen = False
    for path in object_paths:
        if not os.path.isfile(path):
            raise InputError("missing object file: %s" % path)
        symbols = symbol_reader(path)
        base = os.path.basename(path)
        for symbol in LEGACY_WRITER_SYMBOLS:
            defined = symbol in symbols["defined"]
            evidence.append({"file": path, "symbol": symbol, "defined": defined})
            if defined:
                problems.append("%s defines %s" % (base, symbol))
        if base.startswith(KERNEL_OBJECT_PREFIX):
            kernel_seen = True
    if problems:
        status = FAIL
        note = ""
    elif not kernel_seen:
        status = UNVERIFIED
        note = (
            "No machine_routines object supplied. The legacy writer lives in "
            "machine_routines.c, so its absence is not proven at object level."
        )
    else:
        status = PASS
        note = ""
    return {
        "id": "legacy-writer-absent-objects",
        "name": name,
        "status": status,
        "problems": problems,
        "evidence": evidence,
        "note": note,
    }


def run_checks(source_root, pshold_patch, object_paths, symbol_reader=read_symbols):
    checks = [
        check_mutex(source_root),
        check_pshold_patch(pshold_patch),
        check_objects(object_paths, symbol_reader),
    ]
    statuses = [check["status"] for check in checks]
    if FAIL in statuses:
        overall = FAIL
    elif UNVERIFIED in statuses:
        overall = UNVERIFIED
    else:
        overall = PASS
    inputs = [
        os.path.join(source_root, SUBDEV_HEADER),
        os.path.join(source_root, NATIVE_SDCC),
        pshold_patch,
    ] + list(object_paths)
    return {
        "gate": "goal57-obj-mutex",
        "overall": overall,
        "checks": checks,
        "inputs": [{"path": path, "sha256": sha256_of(path)} for path in inputs],
    }


def main(argv=None):
    parser = argparse.ArgumentParser(
        description="Static gate: PSHOLD dry-run writer exclusion and cache rw/trial mutex."
    )
    parser.add_argument("--source-root", default=DEFAULT_SOURCE_ROOT,
                        help="source snapshot root (default: base-b5d64301)")
    parser.add_argument("--pshold-patch", default=DEFAULT_PSHOLD_PATCH,
                        help="PSHOLD v4 dry-run patch text")
    parser.add_argument("--object", action="append", default=[], dest="objects",
                        help="object file whose nm symbols are checked; repeatable")
    parser.add_argument("--report-json", default="",
                        help="write the JSON report to this path")
    args = parser.parse_args(argv)
    try:
        report = run_checks(args.source_root, args.pshold_patch, args.objects)
    except InputError as error:
        print("input error: %s" % error, file=sys.stderr)
        return 2
    text = json.dumps(report, indent=2, ensure_ascii=False, sort_keys=True)
    if args.report_json:
        with open(args.report_json, "w", encoding="utf-8") as handle:
            handle.write(text + "\n")
    print("overall: %s" % report["overall"])
    for check in report["checks"]:
        print("%s %s" % (check["status"], check["name"]))
    return EXIT_CODES[report["overall"]]


if __name__ == "__main__":
    sys.exit(main())
