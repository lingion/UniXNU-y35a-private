#!/usr/bin/env python3
"""Bind the opt-in live51 profile to its unchanged v144 dry-run parent."""
import argparse
import copy
import hashlib
import json
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
import validate_v143_native_inputs as parent

BASE = "ci/native-build-manifest.r208-ios12-bringup-v144-dry-run.json"
MANIFEST = "ci/native-build-manifest.r208-ios12-bringup-v144-live51-dry-run.json"
PROVENANCE = "ci/native-source-provenance.r208-ios12-bringup-v144-live51-dry-run.json"
PATCH = "patches/xnu/native-y35a-live51-boot-consumer-v144.patch"
PATCH_SHA = "df057e48cbf9a7a69b8af20c959380d20968ebcc7fa6822c3adc9f3126f41bd9"
FG_PATCH = "patches/xnu/native-y35a-earlylog-smp-line-and-panic-finalize-v144.patch"
FG_PATCH_SHA = "4d1f82959a696c8da230996a1d99c9e22514c623764d29db2c99d2983dadff47"
FP_PATCH = "patches/xnu/native-y35a-earlylog-per-line-crc-and-smp-v144.patch"
FP_PATCH_SHA = "f1f193f0b4b39c0f688add71cfc47f76b363e9754a9791e5cc26dfeb84df8cc5"
HEADER_SHA = "65aa32ec99d335fae1258497f2c7fcd08d915d0108d9060c56b00a70db8e00e5"

EXTENSIONS = (
    dict(order=169, target_tree="xnu-source", path=PATCH, sha256=PATCH_SHA),
    dict(order=170, target_tree="xnu-source", path=FG_PATCH, sha256=FG_PATCH_SHA),
    dict(order=171, target_tree="xnu-source", path=FP_PATCH, sha256=FP_PATCH_SHA),
)
EXTENSION_COUNT = 169 + len(EXTENSIONS)


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def validate(root, manifest, archive, digest, earlylog_default_on):
    root = root.resolve(strict=True)
    if manifest.resolve() != (root / MANIFEST).resolve() or earlylog_default_on != 1:
        raise ValueError("live51 kernel requires its exact versioned manifest and earlylog_default_on=1")
    result = parent.validate(root, root / BASE, archive, digest)
    original = json.loads((root / BASE).read_text())
    for extension in EXTENSIONS:
        if sha(root / extension["path"]) != extension["sha256"]:
            raise ValueError("live51 extension patch digest mismatch: " + extension["path"])
    for kind, output in (("native-source-provenance", PROVENANCE), ("native-build-manifest", MANIFEST)):
        source = BASE if kind == "native-build-manifest" else original["source_provenance"]
        wanted = copy.deepcopy(json.loads((root / source).read_text()))
        wanted["source_provenance"] = PROVENANCE
        wanted["_v144_preparation"]["earlylog_default_on"] = 1
        wanted["_v144_preparation"]["base_manifest"] = BASE
        wanted["m7_bringup"].update(base="r208-ios12-bringup-v144-dry-run", name="r208-ios12-bringup-v144-live51-dry-run", patch_count=EXTENSION_COUNT)
        wanted["patches"].extend(copy.deepcopy(list(EXTENSIONS)))
        wanted["m7_bringup"]["adds"].extend(copy.deepcopy(list(EXTENSIONS)))
        if "candidate" in wanted:
            wanted["candidate"] = "r208-ios12-bringup-v144-live51-dry-run"
        wanted["live51_ro"] = dict(patch=PATCH, patch_sha256=PATCH_SHA, header_sha256=HEADER_SHA,
            required_earlylog_default_on=1, compile_gate="Y35A_LIVE51_RO_PROBES_V144_ENABLE=1",
            runtime_token="y35a_live51_ro=1", read_transports="not-bound; each probe reports NO_CALLBACK",
            device_run_allowed=False)
        if kind == "native-build-manifest":
            wanted["source_provenance_sha256"] = sha(root / PROVENANCE)
        actual = json.loads((root / output).read_text())
        if actual != wanted:
            raise ValueError(output + ": differs from the frozen parent plus the live51 extensions")
    return dict(result, patch_count=EXTENSION_COUNT, earlylog_default_on=1, live51_read_transports="not-bound")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--repo-root", type=Path, default=Path.cwd())
    parser.add_argument("--manifest", type=Path, required=True)
    parser.add_argument("--aux-lib-archive", required=True)
    parser.add_argument("--aux-lib-sha256", required=True)
    parser.add_argument("--earlylog-default-on", type=int, choices=(0, 1), default=0)
    args = parser.parse_args()
    print(json.dumps(validate(args.repo_root, args.manifest, args.aux_lib_archive,
                              args.aux_lib_sha256, args.earlylog_default_on), indent=2))


if __name__ == "__main__":
    main()
