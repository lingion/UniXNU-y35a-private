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
BS_PATCH = "patches/xnu/native-y35a-earlylog-bsd-sysctl-export-v144.patch"
BS_PATCH_SHA = "3fbb808817d1eb162abd2d3f2dc79788184204330e3b29682838a2716022c56b"
ECMUDP_PATCH = "patches/xnu/native-y35a-earlylog-ecm-udp-ro-v144.patch"
ECMUDP_PATCH_SHA = "761eb36da373b70dd058897a3bdcd99f453818ef003efe4c881c9f93c7381ceb"
CLKGATE_PATCH = "patches/xnu/native-y35a-order174-msm8916-clkgate-l51-v144.patch"
CLKGATE_PATCH_SHA = "598271e78dcdf2caad9503e531cfb90fe7ce143acbef815e3dcac90733204f5d"
HEADSET_PATCH = "patches/xnu/native-y35a-earlylog-head-spmi-batt-v144.patch"
HEADSET_PATCH_SHA = "f514deaa30d2ea981800096ee907d14fc5560d4efb155d4239d48d3333a9ec49"
QUP46_PATCH = "patches/xnu/native-y35a-order176-live54-qup46-ro-v144.patch"
QUP46_PATCH_SHA = "dfac600bb4294f83c8db2365f382a18a20f3d7933e811c29810f8cb44219be87"
HEADER_SHA = "65aa32ec99d335fae1258497f2c7fcd08d915d0108d9060c56b00a70db8e00e5"

EXTENSIONS = (
    dict(order=169, target_tree="xnu-source", path=PATCH, sha256=PATCH_SHA),
    dict(order=170, target_tree="xnu-source", path=FG_PATCH, sha256=FG_PATCH_SHA),
    dict(order=171, target_tree="xnu-source", path=FP_PATCH, sha256=FP_PATCH_SHA),
    dict(order=172, target_tree="xnu-source", path=BS_PATCH, sha256=BS_PATCH_SHA),
    dict(order=173, target_tree="xnu-source", path=ECMUDP_PATCH, sha256=ECMUDP_PATCH_SHA),
    dict(order=174, target_tree="xnu-source", path=CLKGATE_PATCH, sha256=CLKGATE_PATCH_SHA),
    dict(order=175, target_tree="xnu-source", path=HEADSET_PATCH, sha256=HEADSET_PATCH_SHA),
    dict(order=176, target_tree="xnu-source", path=QUP46_PATCH, sha256=QUP46_PATCH_SHA),
)
EXTENSION_COUNT = 169 + len(EXTENSIONS)
# Order 174 binds live51 callbacks at boot: GPIO38 only, and only on request.
LIVE51_READ_TRANSPORTS = (
    "order174-v6: GPIO38 load bound only by y35a_l53 bit 0x01; SPMI observer compiled out; "
    "i2c unbound; unbound probes report NO_CALLBACK")

LIVE52_REBIND_VERSION = "live52-pin-rebind-v1"
LIVE52_REBIND_HEAD = "d8e2b96c54f16668f090826edb07388ed7c7b913"
LIVE52_REBIND_BRANCH = "feat/v144-live52-silicon-bringup"
LIVE52_REBIND = {
    "audio": dict(
        run_id=53242456015, name="r208-audio-bundle-53242456015", artifact_id=18443726187,
        artifact_zip_digest="sha256:c5900e1a89f3a8520697ab46d022eae067e09d62ef36ff9d7d25b734f14fd679",
        artifact_size_bytes=52489, created_at="2027-01-02T03:35:54Z", workflow_name="R208 audio validation",
        archive=dict(name="libQcomAudio.a", sha256="a712b1ae45aeea097c48d94ca5dbb3e96ba9c1253021ae493def7ed662878597", size=136376),
        bundle_manifest=dict(path="driver-bundle.json", sha256="125421cf8eafa954bcae4d1bda316f50cd976aca9305b32c3d110255736ef8a1", size=16079),
    ),
    "battery": dict(
        run_id=53242455912, name="r208-battery-bundle-53242455912", artifact_id=18443880022,
        artifact_zip_digest="sha256:3b8fc9716a4406f57f9ac94cc346e1c4ef16a3b8447be96fbc3ef350be6f345a",
        artifact_size_bytes=20396, created_at="2027-01-02T03:35:47Z", workflow_name="R208 battery validation",
        archive=dict(name="libQcomBattery.a", sha256="51f6083480ab35843c9897ce045765891f28ca5111981fbd60cc9eb55608315d", size=45128),
        bundle_manifest=dict(path="driver-bundle.json", sha256="a2b4fbf4c8bb68bf2362d2f7d7d6f3a4222436da5f24c1af26ed31bb7b5202bf", size=14778),
    ),
}


# live52c supersedes single live52 pins. Each channel names its own producer head
# because the green runs come from separate verification branches.
LIVE52C_REBIND_VERSION = "live52c-pin-rebind-v1"
LIVE52C_REBIND = {
    "battery": dict(
        head_sha="1240691c03772d51dae67528f321d6ed641c8c3b", head_branch="feat/v144-batt-t1-xnu-verify",
        run_id=53262685909, name="r208-battery-bundle-53262685909", artifact_id=18450928753,
        artifact_zip_digest="sha256:e5aebfafb08bc1610863a1eaf4de07d7003e7e0f1210c91a81478d2824231194",
        artifact_size_bytes=20548, created_at="2027-01-02T06:55:20Z", workflow_name="R208 battery validation",
        archive=dict(name="libQcomBattery.a", sha256="333e23efbe157571237057267922fa70970a3769761734f3e5ce6953522aa238", size=45352),
        bundle_manifest=dict(path="driver-bundle.json", sha256="66d1152045a2924d4e4bd783e50b02adc7e0fdb3c7042633f021536da6312f69", size=15023),
    ),
    "input": dict(
        head_sha="5948f3aff47d7adc0d15453c1e5e178db2dd900f", head_branch="feat/v144-input-unified-ci-verify",
        run_id=53277300983, name="r208-input-bundle-53277300983", artifact_id=18457826706,
        artifact_zip_digest="sha256:3a72d77f8ec34ad7fdc28508414ed81a30334c8359298090d66d4929a0c669d4",
        artifact_size_bytes=75760, created_at="2027-01-02T09:20:47Z", workflow_name="R208 input validation",
        archive=dict(name="libQcomInput.a", sha256="4dc87aa35a45c80a34d6c2e585913259eaeff7ea215ff88360b5e62d9d6853d7", size=184928),
        bundle_manifest=dict(path="driver-bundle.json", sha256="f18125bedf4bbbe21d7e34b38cc73c636feb40f2a54075ef87bea0e74fa7d45e", size=9045),
    ),
    "display": dict(
        head_sha="bdb918dddc7f3495342d0f550dcc5f854c996b2a", head_branch="feat/v144-ccnc-fix-ci-verify",
        run_id=53275266587, name="r208-display-bundle-53275266587", artifact_id=18456464155,
        artifact_zip_digest="sha256:7b4055735d2df444d9fbc937aebb84cd7ff32c9e41b3bae39845c3324cb5696a",
        artifact_size_bytes=79909, created_at="2027-01-02T09:03:45Z", workflow_name="R208 display validation",
        archive=dict(name="libQcomDisplay.a", sha256="2f9f52f4d06adffd39ac944bae8d06e5abf1ce26b10c19d8484de44a26aaccb8", size=190680),
        bundle_manifest=dict(path="driver-bundle.json", sha256="9fb5f602cc634f9ee0561ba61346c3f1271f4344cba7abad92b66560c90d0da4", size=4535),
    ),
}


# live52d supersedes only the channels it names; the other live52c pins stand.
LIVE52D_REBIND_VERSION = "live52d-pin-rebind-v1"
LIVE52D_REBIND = {
    "display": dict(
        head_sha="eaf089d70e8b4ef3ca036b4d4eb12f010930e129", head_branch="feat/v144-display-unified-ci-verify",
        run_id=53284592268, name="r208-display-bundle-53284592268", artifact_id=18459589360,
        artifact_zip_digest="sha256:1e1985e0529667f455720520c735d87a599cb1e99b0eca732571e080d5d122e2",
        artifact_size_bytes=79950, created_at="2027-01-02T10:30:31Z", workflow_name="R208 display validation",
        archive=dict(name="libQcomDisplay.a", sha256="74435057e6f005c6d5027a44fc41dd55f12417a56f60331f22d7a77b13e24e56", size=190728),
        bundle_manifest=dict(path="driver-bundle.json", sha256="f41dcd5ed537321ae7b5e3d7c736a0309b92f672473f6d96bb1f690a0d6a2d4d", size=4535),
    ),
}


# live55 supersedes Display (SPMI wait-for-DONE) and Battery (SMB358 sampling).
# Both bundles were produced from one commit of the live55 branch; the Battery
# sources of that commit also stand on feat/v144-batt-smb358-xnu-verify.
LIVE55_REBIND_VERSION = "live55-pin-rebind-v1"
LIVE55_HEAD = "e048f8ae77299d8235ed6d41d344c8986cca9bbf"
LIVE55_BRANCH = "feat/v144-live55-batt-spmi-ci"
LIVE55_REBIND = {
    "battery": dict(
        head_sha=LIVE55_HEAD, head_branch=LIVE55_BRANCH,
        run_id=53298809075, name="r208-battery-bundle-53298809075", artifact_id=18466022787,
        artifact_zip_digest="sha256:776ad3d4bea675725cdefe60ef58650e3d125b24ef9750f3ddc1b4b8b9eff5a3",
        artifact_size_bytes=26695, created_at="2027-01-02T12:46:54Z", workflow_name="R208 battery validation",
        archive=dict(name="libQcomBattery.a", sha256="9c2ab0bb6531408cf09aa2b380e5b79950d283ea0054808eca8cc9cf9dbd2442", size=56512),
        bundle_manifest=dict(path="driver-bundle.json", sha256="6c8d5107e69252d7037840052c9190a26fc4705a1235de597576108accb820d0", size=15725),
    ),
    "display": dict(
        head_sha=LIVE55_HEAD, head_branch=LIVE55_BRANCH,
        run_id=53298809158, name="r208-display-bundle-53298809158", artifact_id=18465764877,
        artifact_zip_digest="sha256:326bd74918b8ffeaa9a158a33a27456be2299bcd8c160e05d3203c0d2cace95e",
        artifact_size_bytes=80767, created_at="2027-01-02T12:44:13Z", workflow_name="R208 display validation",
        archive=dict(name="libQcomDisplay.a", sha256="61ed31adcdbe00e9401c3dd9d5bf4c3deea779a489429ff3e1c82c39e1b4b0a2", size=192960),
        bundle_manifest=dict(path="driver-bundle.json", sha256="f79967d1718844a4ffe4ac79529009c9ca7971bb7c861da7e78719b7bb72a1d9", size=4535),
    ),
}


def rebind_channel(rebound, channel, pin, head_sha, head_branch):
    artifact = copy.deepcopy(rebound[channel + "_driver_artifact"])
    artifact.update(run_id=pin["run_id"], name=pin["name"], artifact_name=pin["name"],
        artifact_id=pin["artifact_id"], artifact_zip_digest=pin["artifact_zip_digest"],
        artifact_size_bytes=pin["artifact_size_bytes"], head_sha=head_sha,
        source_sha=head_sha, head_branch=head_branch, created_at=pin["created_at"],
        workflow_name=pin["workflow_name"], archive=copy.deepcopy(pin["archive"]),
        bundle_manifest=copy.deepcopy(pin["bundle_manifest"]))
    rebound[channel + "_driver_artifact"] = artifact
    rebound["m7_bringup"]["driver_pins"][channel + "_commit"] = head_sha
    rebound["m7_bringup"]["driver_pins"][channel + "_run_id"] = pin["run_id"]


def live52_rebind(document):
    rebound = copy.deepcopy(document)
    for channel, pin in LIVE52_REBIND.items():
        rebind_channel(rebound, channel, pin, LIVE52_REBIND_HEAD, LIVE52_REBIND_BRANCH)
    return rebound


def live52c_rebind(document):
    rebound = copy.deepcopy(document)
    for channel, pin in LIVE52C_REBIND.items():
        rebind_channel(rebound, channel, pin, pin["head_sha"], pin["head_branch"])
    return rebound


def live52d_rebind(document):
    rebound = copy.deepcopy(document)
    for channel, pin in LIVE52D_REBIND.items():
        rebind_channel(rebound, channel, pin, pin["head_sha"], pin["head_branch"])
    return rebound


def live55_rebind(document):
    rebound = copy.deepcopy(document)
    for channel, pin in LIVE55_REBIND.items():
        rebind_channel(rebound, channel, pin, pin["head_sha"], pin["head_branch"])
    return rebound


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
            runtime_token="y35a_live51_ro=1", read_transports=LIVE51_READ_TRANSPORTS,
            device_run_allowed=False)
        wanted = live55_rebind(live52d_rebind(live52c_rebind(live52_rebind(wanted))))
        if kind == "native-build-manifest":
            wanted["source_provenance_sha256"] = sha(root / PROVENANCE)
        actual = json.loads((root / output).read_text())
        if actual != wanted:
            raise ValueError(output + ": differs from the frozen parent plus the live51 extensions")
    return dict(result, patch_count=EXTENSION_COUNT, earlylog_default_on=1, live51_read_transports=LIVE51_READ_TRANSPORTS,
        live52_pin_rebind=LIVE52_REBIND_VERSION, live52c_pin_rebind=LIVE52C_REBIND_VERSION,
        live52d_pin_rebind=LIVE52D_REBIND_VERSION, live55_pin_rebind=LIVE55_REBIND_VERSION)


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
