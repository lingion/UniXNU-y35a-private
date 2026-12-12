"""exp40 binding backfill contract (G3, run 48968635211).

Shape follows tests/test_y35a_exp30b_boot_capture.py PACKAGE_PINS (30B
backfill batch 6908aef): the binding's 21 CI keys must carry the values
measured from the real Actions API records plus the downloaded physical
package, never guesses. The physical package lives outside the repository
(/Volumes/Mobile/UniXNU-build/artifacts/48968635211/ramboot-unpacked), so
CI locks the pins and local-only tests re-verify the real files when the
volume is present.

RED-first: before the binding lands under evidence/device-runs/ these
locks fail on the missing file; a draft-shaped binding with null CI keys
fails the pin lock key-by-key.

Boot-entry refusal gates are NOT here yet: exp40_boot.py has not been
derived (separate batch). When it lands, its batch adds the synthetic-blob
refusal lock against the real boot_args_sha256 pin below.
"""
import hashlib
import json
import pathlib
import re
import subprocess

import pytest

ROOT = pathlib.Path(__file__).resolve().parents[1]
# Full literal paths kept in-source: test_y35a_workflow_path_coverage.py
# GATE_INPUTS requires the gate text to reference each declared input.
BINDING = ROOT / "evidence/device-runs/Y35A-EXP-20261212-40/exp40-binding.json"
EV30B_BINDING = ROOT / "evidence/device-runs/Y35A-EXP-20261210-30B/exp30b-binding.json"

# Measured evidence (2026-12-12 G2/G3 receipts), not guesses:
#   native run 48967280079 (head d3ebcc5, artifact 16613634345 API record)
#   package run 48968635211 (pin branch ci-pin/exp40-d3ebcc5, same head,
#   artifact 16614357751, zip digest download-verified sha256 equal)
PACKAGE_PINS = {
    "native_run_id": 48967280079,
    "native_head_sha": "d3ebcc5f9cb834e4e71b3e0f572cc9bec154558a",
    "native_artifact_id": 16613634345,
    "native_artifact_digest":
        "sha256:b18074dbf9e8194e4b82bbd1bd63cf9af1f812ed5bbf2d6d50d6bab42dba9a48",
    "native_artifact_zip_size": 4860535,
    "kernel_artifact_sha256":
        "d5148bf07b97caa31bb8d41b9f867844dc62512848e22cf7492cbab87faf2d61",
    "build_provenance_sha256":
        "b5c949d2da34066ae1487f4272071f0f1b3b0b05c84ea16ba107b6ebc37dd8a0",
    "package_run_id": 48968635211,
    "package_head_sha": "d3ebcc5f9cb834e4e71b3e0f572cc9bec154558a",
    "package_artifact_id": 16614357751,
    "package_artifact_digest":
        "sha256:1e73d373c7bc54a929f7c7e70ddbd9b8ab182c381f9710467ea28375a633e743",
    "package_manifest_sha256":
        "be4322a99f20281c333df46e17f5c0917865baca01039ed3572786d697733400",
    "package_provenance_sha256":
        "0e089ffb5c6348fc6e33397077684b71ca9b699a9e3e367023b2720f77e91734",
    "img_size": 56670208,
    "img_sha":
        "2ed8d2f0d85ad6329b1c023ac06e8fd3b3ffa25fed62c79159a2c6b85aef4001",
    "kernel_size": 13434992,
    "kernel_sha":
        "6e4dc340cd2e8f48386b2aa9402de063f7fc46b5f4433acc191df271fc5a0639",
    "kernel_prefix": "6e4dc340cd2e8f48",
    "boot_args_sha256":
        "c27f36b9c30f52d5b60539bf0e025d6c0d4b2ce2ef6a4fe9623ab621e09751c8",
}
UNPACKED = pathlib.Path(
    "/Volumes/Mobile/UniXNU-build/artifacts/48968635211/ramboot-unpacked")
ARGS_STRING = b"-v serial=3 cpus=1 debug=0x8 rd=md0"
FORBIDDEN_30B_PREFIX = "9d63edf8680cdc46"

# The 21 keys that were null=PENDING-CI in the offline draft; after this
# backfill none of them may be null and the pending_ci_backfill block must
# be retired (30B precedent: the block disappears once values are real).
BACKFILL_KEYS = (
    "native_run_id", "native_head_sha", "native_artifact_id",
    "native_artifact_digest", "native_artifact_zip_size",
    "kernel_artifact_sha256", "build_provenance_sha256",
    "package_run_id", "package_head_sha", "package_artifact_id",
    "package_artifact_digest", "package_manifest_sha256",
    "package_provenance_sha256",
    "img", "img_size", "img_sha", "kernel", "kernel_size", "kernel_sha",
    "kernel_prefix", "boot_args_sha256",
)


def _binding():
    return json.loads(BINDING.read_text(encoding="utf-8"))


def _head_blob(rel):
    r = subprocess.run(["git", "-C", str(ROOT), "show", "HEAD:" + rel],
                       capture_output=True)
    return r.stdout if r.returncode == 0 else None


def test_binding_package_values_pinned():
    b = _binding()
    for key, want in PACKAGE_PINS.items():
        assert b[key] == want, key
    assert b["img"] == str(UNPACKED / "boot3.img")
    assert b["kernel"] == str(UNPACKED / "kernel.macho")
    assert b["boot_args_expected_bytes"] == ARGS_STRING.decode()
    # package source must pair with the native pin head (same-SHA gate)
    assert b["package_head_sha"] == b["native_head_sha"]
    # kernel_prefix is the first 16 hex of the measured kernel sha, never
    # the 30B value (instrumentation layout differs, kernel bytes differ)
    assert b["kernel_prefix"] == b["kernel_sha"][:16]
    assert b["kernel_prefix"] != FORBIDDEN_30B_PREFIX
    # the 30B value may appear ONLY inside the prefix_derivation forbidden
    # registry, never in a value-bearing pin (compare-plan §0 ban)
    stripped = BINDING.read_text(encoding="utf-8")
    pd = b["prefix_derivation"]
    for frag in (pd["forbidden_note"], *pd["forbidden_values"]):
        stripped = stripped.replace(frag, "")
    assert FORBIDDEN_30B_PREFIX not in stripped
    # BOUND flip contract (30B precedent, both directions): bound must
    # equal the emptiness of bound_blockers. This batch retires only the
    # three CI blockers; decoder/entry/run-plan/LINKED/READY blockers stay.
    assert b["bound"] == (len(b["bound_blockers"]) == 0)
    assert b["bound"] is False
    assert b["device_run_allowed"] is False


def test_pending_ci_backfill_block_retired():
    b = _binding()
    assert "pending_ci_backfill" not in b, (
        "block must be retired once all 21 keys carry measured values")
    for key in BACKFILL_KEYS:
        assert b[key] is not None, key
    assert b["kernel_prefix_status"] == "measured-ci-backfill"
    assert b["prefix_derivation"]["status"] == "measured-ci-backfill"
    assert b["prefix_derivation"]["forbidden_values"] == [FORBIDDEN_30B_PREFIX]


def test_landed_ci_variant_repin():
    """Draft shas pinned draft bytes; the landed batch must re-pin to the
    committed variant pair (64ed6ade/ecbbbf80), not carry the draft pins."""
    b = _binding()
    for key, rel in (
            ("experiment_manifest_sha256", b["experiment_manifest"]),
            ("experiment_source_provenance_sha256",
             b["experiment_source_provenance"])):
        blob = _head_blob(rel)
        assert blob is not None, rel
        assert b[key] == hashlib.sha256(blob).hexdigest(), key
    assert b["experiment_manifest_sha256"] == (
        "64ed6ade25800650191a676edd654121263ae98152be4e6a5a0fb9c3122fd93e")
    assert b["experiment_source_provenance_sha256"] == (
        "ecbbbf800add71955953cfdec5c155d0cf15ccaa1c01560e66bb1a43487cf557")
    assert b["experiment_manifest_status"] == "landed"
    assert b["order39_patch_landing_status"] == "landed"
    # draft-era pointer keys retire with the landing
    assert "experiment_manifest_draft_path" not in b
    assert "experiment_source_provenance_draft_path" not in b


# Frozen identity of the base-chain manifest pin, measured from the full
# local history (git show 29b5737:... blob sha256). CI checkouts are shallow
# (fetch-depth: 2), so the pinned historical commit is unreachable there —
# same constraint the exp40 variant contract documents for FROZEN_BASE_CHAIN.
MANIFEST_PIN_COMMIT = "29b5737073866b1f39e900a9b95046b3dff30ab5"
MANIFEST_PIN_SHA256 = (
    "8c9411face6119e7e78bc25e1c062e33a9d5929f640e679c65d77a3c6c7449a5")


def test_binding_doc_pins_equal_head_blobs():
    """Anti-staleness lock (30B precedent): decoder pin and the frozen
    base-chain manifest pin must track committed blobs, never stale or
    working-tree values.

    Shallow-checkout degradation (variant-contract precedent): when the
    pinned historical commit is unreachable (CI fetch-depth: 2, git show
    rc!=0), the manifest pin is checked against the frozen literal pair
    instead; on a full-history clone the git blob comparison still runs
    and is the stronger lock. The literal pin below is asserted in BOTH
    paths, so drift fails on CI too."""
    b = _binding()
    blob = _head_blob(b["decoder"])
    assert blob is not None
    assert b["decoder_sha256"] == hashlib.sha256(blob).hexdigest()
    assert b["manifest_pin_commit"] == MANIFEST_PIN_COMMIT
    assert b["manifest_sha256"] == MANIFEST_PIN_SHA256
    r = subprocess.run(
        ["git", "-C", str(ROOT), "show",
         b["manifest_pin_commit"] + ":" + b["manifest"]],
        capture_output=True)
    if r.returncode == 0:
        # full history available: re-derive the frozen literal from the
        # actual pinned blob, never trust the literal alone
        assert hashlib.sha256(r.stdout).hexdigest() == MANIFEST_PIN_SHA256
    # main-chain source provenance pin must equal the current HEAD blob
    blob = _head_blob(b["source_provenance"])
    assert blob is not None
    assert b["source_provenance_sha256"] == hashlib.sha256(blob).hexdigest()


def test_ci_blockers_retired_others_stay():
    b = _binding()
    joined = " ".join(b["bound_blockers"])
    # the three G3 blockers stay retired
    assert "草案落库" not in joined
    assert "native CI 构建未跑" not in joined
    assert "kernel_prefix PENDING-CI" not in joined
    # G4 landing retired two more (decoder page contract + probe matrix);
    # the retired wording must not reappear
    assert "页代契约未实现" not in joined
    assert "PROBE-GATE 未生成" not in joined
    # entry landing batch (2026-12-13) retired the entry-script blocker:
    # exp40_boot/capture derived from the 30b template pins, hashes
    # backfilled into entry_scripts; the retired wording must not reappear
    assert "入口脚本未派生" not in joined
    # G5 landing batch (2026-12-13) retired the LINKED-GATE blocker:
    # formal Actions run 49020933297 rc0 on head fefb9ee, success artifact
    # digest/SHA256SUMS/stripped three-way verified, closure evidence in
    # notes.linked_gate_closure; the retired wording must not reappear
    assert "LINKED-GATE" not in joined
    # gates that have NOT run must keep their blockers registered
    assert "run-plan" in joined
    assert "READY" in joined
    assert len(b["bound_blockers"]) == 2


def test_decode_command_template_prefix_backfilled():
    b = _binding()
    tmpl = b["decode_command_template"]
    assert "PENDING" not in tmpl
    assert "--expect-kernel-prefix " + PACKAGE_PINS["kernel_prefix"] in tmpl
    assert "--reserved-slots" not in tmpl


@pytest.mark.skipif(not (UNPACKED / "boot3.img").exists(),
                    reason="physical experiment package volume not mounted")
def test_real_package_objects_match_pins():
    """Local-only positive control: the physical files must hash to the
    pinned values, and the img embeds the prefix as 8 raw little-endian
    bytes (packer package_native.py :122-125 writes int.from_bytes(...,
    'little') immediates, NOT hex ASCII — measured-form correction from
    the G3 receipt)."""
    for name, key in (("boot3.img", "img_sha"),
                      ("kernel.macho", "kernel_sha"),
                      ("boot-args.bin", "boot_args_sha256"),
                      ("package-manifest.json", "package_manifest_sha256"),
                      ("package-provenance.json", "package_provenance_sha256"),
                      ("native-kernel-artifact.json", "kernel_artifact_sha256"),
                      ("native-build-provenance.json", "build_provenance_sha256")):
        raw = (UNPACKED / name).read_bytes()
        assert hashlib.sha256(raw).hexdigest() == PACKAGE_PINS[key], name
    assert (UNPACKED / "boot3.img").stat().st_size == PACKAGE_PINS["img_size"]
    assert (UNPACKED / "kernel.macho").stat().st_size == PACKAGE_PINS["kernel_size"]
    img = (UNPACKED / "boot3.img").read_bytes()
    assert img[0xa68:0xa70] == b"Y35AXNU1"
    assert img[0xa70:0xa78] == bytes.fromhex(PACKAGE_PINS["kernel_prefix"])
    args = (UNPACKED / "boot-args.bin").read_bytes()
    assert len(args) == 384
    # C string NUL-terminated at 0x6c, equal to the manifest boot_arguments
    end = args.index(b"\x00", 0x6c)
    assert args[0x6c:end] == ARGS_STRING
    man = json.loads((UNPACKED / "package-manifest.json").read_text())
    assert man["boot_arguments"] == ARGS_STRING.decode()


@pytest.mark.skipif(not (UNPACKED / "package-provenance.json").exists(),
                    reason="physical experiment package volume not mounted")
def test_real_package_cross_identity():
    """The package provenance must name the same native run/head/artifact
    the binding pins, and the kernel artifact json must carry the measured
    kernel identity (five-way closure from the G2/G3 receipts)."""
    b = _binding()
    prov = json.loads((UNPACKED / "package-provenance.json").read_text())
    api = prov["native_kernel_artifact_api"]
    assert api["id"] == b["native_artifact_id"]
    assert api["digest"] == b["native_artifact_digest"]
    assert str(api["run_id"]) == str(b["native_run_id"])
    assert api["head_sha"] == b["native_head_sha"]
    assert api["manifest_sha256"] == b["experiment_manifest_sha256"]
    nka = json.loads((UNPACKED / "native-kernel-artifact.json").read_text())
    assert nka["kernel_sha256"] == b["kernel_sha"]
    assert nka["kernel_size"] == b["kernel_size"]
    assert nka["head_sha"] == b["native_head_sha"]
    assert nka["build_provenance_sha256"] == b["build_provenance_sha256"]
    qual = prov["qualification"]
    assert qual["device_run_allowed"] is False
    assert qual["runtime_qualified"] is False


def test_binding_manifest_count_pair_stays_green():
    """This batch adds one focused-list line; the 30B binding count must
    be bumped in the SAME commit (45->46, a66926c/57b4014 pair precedent).
    Committed-pair contract, same shape as the 30B lock."""
    wf = _head_blob(".github/workflows/unixnu-validation.yml")
    assert wf is not None
    wf = wf.decode("utf-8")
    step = wf[wf.index("Run focused verifier tests"):]
    files = re.findall(r"tests/test_[A-Za-z0-9_]+\.py", step)
    assert "tests/test_y35a_exp40_binding_backfill.py" in files
    b = json.loads(_head_blob(
        "evidence/device-runs/Y35A-EXP-20261210-30B/exp30b-binding.json"))
    assert b["probe_gate"]["validation_pytest_manifest_files"] == len(files), (
        len(files), b["probe_gate"]["validation_pytest_manifest_files"])