#!/usr/bin/env python3
"""Require same-run object, preprocessing, PSHOLD and kernel hash evidence."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import shutil
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
from validate_v144_kernel_inputs import (EXTENSIONS, FP_PATCH, HEADER_SHA, LIVE51_READ_TRANSPORTS,
                                         MANIFEST, PATCH_SHA)


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def require(condition, message):
    if not condition:
        raise ValueError(message)


def compile_evidence(records, name):
    matches = []
    for path in records.glob("*.json"):
        record = json.loads(path.read_text())
        if Path(record.get("output", "")).name == name and "arguments" in record:
            matches.append((path, record))
    require(len(matches) == 1, name + ": missing or ambiguous actual compiler record")
    path, record = matches[0]
    obj = Path(record["output"])
    pp = record.get("preprocessor", {})
    preprocessed = Path(pp.get("source", "missing"))
    require(record.get("compiler_returncode") == 0 and obj.is_file()
            and record.get("object_sha256") == sha(obj), name + ": compiler/object binding mismatch")
    require(pp.get("returncode") == 0 and preprocessed.is_file()
            and pp.get("source_sha256") == sha(preprocessed), name + ": preprocessor binding mismatch")
    arguments = record["arguments"]
    require(arguments.count("-DY35A_EARLYLOG_DEFAULT_ON_V144=1") == 1,
            name + ": actual compile did not explicitly define earlylog default 1 exactly once")
    text = preprocessed.read_text()
    require(re.findall(r"^#define Y35A_EARLYLOG_DEFAULT_ON_V144\s+(.+)$", text, re.M) == ["1"],
            name + ": preprocessed earlylog default is not exactly 1")
    return dict(record_path=str(path), record_sha256=sha(path), object_path=str(obj),
                object_sha256=sha(obj), preprocessor_path=str(preprocessed),
                preprocessor_sha256=sha(preprocessed)), text


def require_crc_call_sites(doc, debug_pp):
    per_line = any(patch.get("order") == 171 and patch.get("path") == FP_PATCH
                   for patch in doc["patches"])
    if per_line:
        require(len(re.findall(r"y35a_earlylog_refresh_due\s*\(", debug_pp)) >= 2,
                "CRC byte-ring refresh call sites absent from actual debug compile")
        require(len(re.findall(r"y35a_route_line_refresh_crcs\s*\(", debug_pp)) >= 3,
                "per-line CRC refresh call sites absent from actual debug compile")
    else:
        require(len(re.findall(r"y35a_earlylog_refresh_due\s*\(", debug_pp)) >= 4,
                "CRC crossing helper/call sites absent from actual debug compile")
    return per_line


def build_receipt(run_root, records, evidence, manifest, earlylog_default_on, run_id, head_sha):
    require(earlylog_default_on == 1, "receipt requires explicit earlylog_default_on=1")
    require(manifest.as_posix().endswith(MANIFEST), "unexpected live51 manifest")
    doc = json.loads(manifest.read_text())
    for extension in EXTENSIONS:
        matches = [patch for patch in doc["patches"]
                   if patch.get("order") == extension["order"]
                   or patch.get("path") == extension["path"]]
        kind = "consumer" if extension["order"] == 169 else "extension"
        require(matches == [extension],
                "live51 " + kind + " patch is not bound: " + extension["path"])
    require(doc["pshold_gate"]["profile"] == "closed-v28-pshold-dry-run", "PSHOLD dry-run is mandatory")
    provenance = json.loads((run_root / "build-provenance.json").read_text())
    kernel = run_root / "obj/DEVELOPMENT_ARM64_T7001/mach.development.t7001.unstripped"
    require(provenance.get("status") == "complete", "native build is incomplete")
    require(provenance.get("kernel_static_verification", {}).get("status") == "passed", "native static gate did not pass")
    require(provenance.get("kernel_artifact", {}).get("sha256") == sha(kernel), "kernel/provenance hash mismatch")
    collection = json.loads((evidence / "collection.json").read_text())
    require(collection.get("publication_allowed") is True, "original object evidence gate refused publication")
    object_gate = json.loads((evidence / "pshold-object.json").read_text())
    linked_gate = json.loads((evidence / "pshold-linked.json").read_text())
    require(object_gate.get("status") == "PASS" and linked_gate.get("status") == "PASS"
            and linked_gate.get("kernel", {}).get("sha256") == sha(kernel), "PSHOLD gate did not PASS for this kernel")
    debug, debug_pp = compile_evidence(records, "debug.o")
    boot, boot_pp = compile_evidence(records, "bsd_init.o")
    reserve = re.findall(r"^#define Y35A_DIAG_RESERVE\s+(.+)$", debug_pp, re.M)
    require(reserve == ["0x1000U"], "Y35A_DIAG_RESERVE must be exactly 0x1000U in actual debug compile")
    per_line_crc = require_crc_call_sites(doc, debug_pp)
    require(re.findall(r"^#define Y35A_LIVE51_RO_PROBES_V144_ENABLE\s+(.+)$", boot_pp, re.M) == ["1"],
            "live51 probe compile gate was not opened")
    require(len(re.findall(r"y35a_live51_boot_v144\s*\(", boot_pp)) >= 2
            and re.search(r"y35a_live51_ro_v144_run\s*\(", boot_pp) is not None,
            "live51 producer or boot call site absent from actual compile")
    header = run_root / "src/bsd/kern/y35a_live51_ro_probes_v144.h"
    require(sha(header) == HEADER_SHA, "live51 compiled header differs from the audited source")
    undefined = subprocess.run(["xcrun", "nm", "-u", str(kernel)], capture_output=True, text=True)
    (evidence / "kernel-undefined-symbols.stdout").write_text(undefined.stdout)
    (evidence / "kernel-undefined-symbols.stderr").write_text(undefined.stderr)
    require(undefined.returncode == 0 and not undefined.stdout.strip() and not undefined.stderr.strip(),
            "kernel must have zero undefined symbols and no nm diagnostics")
    retained = evidence / "live51-source"
    retained.mkdir(exist_ok=False)
    for record in (debug, boot):
        shutil.copyfile(record["object_path"], retained / Path(record["object_path"]).name)
        shutil.copyfile(record["preprocessor_path"], retained / Path(record["preprocessor_path"]).name)
    shutil.copyfile(header, retained / header.name)
    receipt = dict(schema="y35a-v144-live51-kernel-receipt-v1", status="PASS",
        Y35A_EARLYLOG_DEFAULT_ON_V144=1, kernel_sha256=sha(kernel), kernel_size=kernel.stat().st_size,
        run_id=int(run_id), head_sha=head_sha, manifest_path=MANIFEST, manifest_sha256=sha(manifest),
        Y35A_DIAG_RESERVE="0x1000U", undefined_symbol_count=0,
        option_b_crc_crossing=True, crc_boundary_bytes=4096, option_b_per_line_crc=per_line_crc,
        live51_compile_gate=1, live51_runtime_token="y35a_live51_ro=1",
        live51_read_transports=LIVE51_READ_TRANSPORTS, hardware_verified=False,
        device_run_allowed=False, debug_compile=debug, boot_compile=boot,
        pshold_object_status=object_gate["status"], pshold_linked_status=linked_gate["status"],
        collection_sha256=sha(evidence / "collection.json"),
        pshold_object_sha256=sha(evidence / "pshold-object.json"),
        pshold_linked_sha256=sha(evidence / "pshold-linked.json"))
    return receipt


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("run-root", "records", "evidence", "manifest", "output"):
        parser.add_argument("--" + name, type=Path, required=True)
    parser.add_argument("--earlylog-default-on", type=int, choices=(0, 1), required=True)
    parser.add_argument("--run-id", required=True)
    parser.add_argument("--head-sha", required=True)
    args = parser.parse_args()
    receipt = build_receipt(args.run_root, args.records, args.evidence, args.manifest,
                            args.earlylog_default_on, args.run_id, args.head_sha)
    with args.output.open("x") as stream:
        json.dump(receipt, stream, indent=2)
        stream.write(chr(10))
    print(json.dumps(receipt, indent=2))


if __name__ == "__main__":
    main()
