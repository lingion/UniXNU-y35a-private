"""exp41 binding backfill contract (G3, run 49089541462).

Shape follows tests/test_y35a_exp40_binding_backfill.py (the exp40
backfill mother, which itself follows the 30B PACKAGE_PINS precedent):
the binding's 21 CI keys must carry the values measured from the real
Actions API records plus the downloaded physical package, never guesses.
The physical package lives outside the repository
(/Volumes/Mobile/UniXNU-build/artifacts/49089541462/ramboot-unpacked), so
CI locks the pins and local-only tests re-verify the real files when the
volume is present.

exp41 reanchor differences from the exp40 mother:
  * the binding landed with ALL CI keys already measured (native run
    49086810539 / package run 49089541462, same head 02b9340), so the
    landed-variant repin locks the exp41 manifest/provenance pair
    2396245d/d03c0450 and the order40 patch landing.
  * blockers are the two remaining DRAFT blockers P5/P7 (full literal
    pin; P4 closed 2026-12-13 22:08 CST by the double read-only staging
    probe, evidence in EV41 captures/);
    the bound==empty-blockers biconditional stays, the unbound leg
    expects exactly three entries containing READY.
  * criteria truth source is the pre-registered DESIGN.md table (no
    <criteria-verbatim> markers in the exp41 run-plan): the verbatim
    lock is replaced by a line-anchored DESIGN table-region inclusion
    lock (12 lines, region sha pinned, region must appear byte-equal
    inside the run-plan); compare_plan (exp40 file) stays sha+size
    pinned.
  * exp41 binding has no linked_gate_closure / g8_registration /
    probe_gate_count_5x note keys; those oracles are replaced by the
    notes.count_pair full-string oracle. The G8-window predicate and
    conditional-lock family are inherited verbatim (stage semantics,
    not state pins).
  * run-plan is the 158-line LANDED-DRAFT file; the five line-face pins
    are reanchored to exp41 lines 3/32/60/105/137, the G6 whitelist
    anchor is the bare phrase 恰三键 diff (the exp41 draft carries no
    parenthesized whitelist enumeration), and the three frozen control
    segments are :37-51 / :131-147 / :105.

RED-first: before the binding lands under evidence/device-runs/ these
locks fail on the missing file; HEAD-blob pins (count-pair, doc pins,
landed repin) are green only after the paired landing commit.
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
BINDING = ROOT / "evidence/device-runs/Y35A-EXP-20261213-41/exp41-binding.json"
EV30B_BINDING = ROOT / "evidence/device-runs/Y35A-EXP-20261210-30B/exp30b-binding.json"
# Binding-mediated HEAD-blob inputs (read via b[key] in the doc-pin and
# landed-repin locks below; full literal paths kept here because
# test_y35a_workflow_path_coverage.py GATE_INPUTS requires the gate text
# to reference each declared input):
#   ci/native-build-manifest.r208-exp41-v1.json      (experiment_manifest)
#   ci/native-source-provenance.r208-exp41-v1.json   (experiment_source_provenance)
#   ci/native-build-manifest.r208-fallback-v3.json   (manifest, pinned commit 29b5737)
#   ci/native-source-provenance.r208-fallback-v3.json (source_provenance)
#   scripts/y35a/decode_y35a_page.py                 (decoder)

# Measured evidence (2026-12-13 G2/G3 receipts), not guesses:
#   native run 49086810539 (head 02b9340, artifact 16664987815 API record)
#   package run 49089541462 (same head, artifact 16666053101,
#   zip digest download-verified sha256 equal)
PACKAGE_PINS = {
    "native_run_id": 49086810539,
    "native_head_sha": "02b9340026b6c6559f9f55aac6349f94d3def39b",
    "native_artifact_id": 16664987815,
    "native_artifact_digest":
        "sha256:fce5aeeaab89e71dc5e7bf24e9eb87e46721b3e9c86a7911b90252583374b03d",
    "native_artifact_zip_size": 4861197,
    "kernel_artifact_sha256":
        "42495de7a4d877a98f60533e0bd98101108add59c908c50e83f504379614515e",
    "build_provenance_sha256":
        "c97630f3bf6edb72ee1a042d86a969152f51e75e8ab0a353f1c05b34b59a1341",
    "package_run_id": 49089541462,
    "package_head_sha": "02b9340026b6c6559f9f55aac6349f94d3def39b",
    "package_artifact_id": 16666053101,
    "package_artifact_digest":
        "sha256:17265b95b6caa61973fa22b68accf8f3a44995ce5b52a642df76fc66a97073d8",
    "package_manifest_sha256":
        "eb06ce8fc2312fed5abd4ddc27d94c48c4809c8adb0d0c7a23e7c27fc7e7c2ad",
    "package_provenance_sha256":
        "18cfe78f2099c852cca89d83b09375306f5389c865fb082edf0f0ae79b406862",
    "img_size": 56670208,
    "img_sha":
        "06a6bf9fcbd98e6b27be873a4b725833d42229830413fcb7282d5add77538b83",
    "kernel_size": 13434992,
    "kernel_sha":
        "468a4f48f01ea4e22e2c87dbf33fea20661640fd6b167b6c7c3d2b151b954d36",
    "kernel_prefix": "468a4f48f01ea4e2",
    "boot_args_sha256":
        "c27f36b9c30f52d5b60539bf0e025d6c0d4b2ce2ef6a4fe9623ab621e09751c8",
}
UNPACKED = pathlib.Path(
    "/Volumes/Mobile/UniXNU-build/artifacts/49089541462/ramboot-unpacked")
ARGS_STRING = b"-v serial=3 cpus=1 debug=0x8 rd=md0"
FORBIDDEN_EXP40_PREFIX = "6e4dc340cd2e8f48"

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


def _no_duplicate_keys(pairs):
    """object_pairs_hook: any duplicate key at any nesting level raises,
    so a last-wins duplicate (e.g. a second authorization key) can never
    silently override the pinned null."""
    d = {}
    for key, value in pairs:
        if key in d:
            raise ValueError("JSON 重复键拒判(object_pairs_hook): " + key)
        d[key] = value
    return d


def _binding():
    return json.loads(BINDING.read_text(encoding="utf-8"),
                      object_pairs_hook=_no_duplicate_keys)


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
    # the exp40 value (instrumentation layout differs, kernel bytes differ)
    assert b["kernel_prefix"] == b["kernel_sha"][:16]
    assert b["kernel_prefix"] != FORBIDDEN_EXP40_PREFIX
    # the exp40 value may appear ONLY inside the prefix_derivation forbidden
    # registry, never in a value-bearing pin (compare-plan §0 ban)
    stripped = BINDING.read_text(encoding="utf-8")
    pd = b["prefix_derivation"]
    for frag in (pd["forbidden_note"], *pd["forbidden_values"]):
        stripped = stripped.replace(frag, "")
    assert FORBIDDEN_EXP40_PREFIX not in stripped
    # BOUND flip contract (30B precedent, both directions): bound must
    # equal the emptiness of bound_blockers. The exp41 binding landed with
    # all CI values measured; the two remaining DRAFT blockers P5/P7 stay
    # registered until the device-day gates close with real artifacts.
    assert b["bound"] == (len(b["bound_blockers"]) == 0)
    if b["bound"]:
        # G6 翻转态:BOUND+blockers 空;dra 翻 true 归 G8 注册批另钉
        assert b["bound_blockers"] == []
    else:
        assert b["bound"] is False
    # G8 注册批阶段化(2026-12-13):原无条件恒 False 钉改单向蕴含——
    # dra=true 仅在 BOUND 态合法且 authorization 非 null(G8 窗口);
    # BOUND+dra=false 是合法收口态,不设限。
    if b["device_run_allowed"] is True:
        assert b["bound"] is True, (
            "device_run_allowed=true 仅在 BOUND 态合法(单向蕴含,G8 窗口)")
        assert b.get("authorization") is not None, (
            "伪授权态:dra=true 蕴含 authorization 非 null(G8 注册批)")


def test_pending_ci_backfill_block_retired():
    b = _binding()
    assert "pending_ci_backfill" not in b, (
        "block must be retired once all 21 keys carry measured values")
    for key in BACKFILL_KEYS:
        assert b[key] is not None, key
    assert b["kernel_prefix_status"] == "measured-ci-backfill"
    assert b["prefix_derivation"]["status"] == "measured-ci-backfill"
    assert b["prefix_derivation"]["forbidden_values"] == [FORBIDDEN_EXP40_PREFIX]


def test_landed_ci_variant_repin():
    """Draft shas pinned draft bytes; the landed batch must re-pin to the
    committed variant pair (2396245d/d03c0450), not carry the draft pins."""
    b = _binding()
    for key, rel in (
            ("experiment_manifest_sha256", b["experiment_manifest"]),
            ("experiment_source_provenance_sha256",
             b["experiment_source_provenance"])):
        blob = _head_blob(rel)
        assert blob is not None, rel
        assert b[key] == hashlib.sha256(blob).hexdigest(), key
    assert b["experiment_manifest_sha256"] == (
        "2396245d8c38971e3ebf972ffeecc1c5c4458a91812bac0d2f7c2e32744f1162")
    assert b["experiment_source_provenance_sha256"] == (
        "d03c04504489134b33ee94d36b636e9613bb5a98f1b846b890d42bac2f8e37db")
    assert b["experiment_manifest_status"] == "landed"
    assert b["order40_patch_landing_status"] == "landed"
    # draft-era pointer keys retire with the landing
    assert "experiment_manifest_draft_path" not in b
    assert "experiment_source_provenance_draft_path" not in b


# Frozen identity of the base-chain manifest pin, measured from the full
# local history (git show 29b5737:... blob sha256). CI checkouts are shallow
# (fetch-depth: 2), so the pinned historical commit is unreachable there —
# same constraint the exp41 variant contract documents for FROZEN_BASE_CHAIN.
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
    # exp41_boot/capture derived from the exp40 template pins, hashes
    # backfilled into entry_scripts; the retired wording must not reappear
    assert "入口脚本未派生" not in joined
    # G5 landing batch (2026-12-13) retired the LINKED-GATE blocker:
    # formal Actions run 49020933297 rc0 on head fefb9ee, success artifact
    # digest/SHA256SUMS/stripped three-way verified, closure evidence in
    # notes.linked_gate_closure; the retired wording must not reappear
    assert "LINKED-GATE" not in joined
    # G7 landing batch (2026-12-13) retires the run-plan blocker: the
    # run-plan landed as LANDED-DRAFT under evidence/run-plans/ with the
    # criteria verbatim region byte-equal; the retired wording must not
    # reappear (G5 retirement assertion above already landed)
    assert "run-plan 未建" not in joined
    # gates that have NOT run must keep their blockers registered
    if b["bound"]:
        # G6 翻转态:三方 READY 收讫,blockers 清空
        assert b["bound_blockers"] == []
    else:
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
    man = json.loads((UNPACKED / "package-manifest.json").read_text(),
                     object_pairs_hook=_no_duplicate_keys)
    assert man["boot_arguments"] == ARGS_STRING.decode()


@pytest.mark.skipif(not (UNPACKED / "package-provenance.json").exists(),
                    reason="physical experiment package volume not mounted")
def test_real_package_cross_identity():
    """The package provenance must name the same native run/head/artifact
    the binding pins, and the kernel artifact json must carry the measured
    kernel identity (five-way closure from the G2/G3 receipts)."""
    b = _binding()
    prov = json.loads((UNPACKED / "package-provenance.json").read_text(),
                      object_pairs_hook=_no_duplicate_keys)
    api = prov["native_kernel_artifact_api"]
    assert api["id"] == b["native_artifact_id"]
    assert api["digest"] == b["native_artifact_digest"]
    assert str(api["run_id"]) == str(b["native_run_id"])
    assert api["head_sha"] == b["native_head_sha"]
    assert api["manifest_sha256"] == b["experiment_manifest_sha256"]
    nka = json.loads((UNPACKED / "native-kernel-artifact.json").read_text(),
                     object_pairs_hook=_no_duplicate_keys)
    assert nka["kernel_sha256"] == b["kernel_sha"]
    assert nka["kernel_size"] == b["kernel_size"]
    assert nka["head_sha"] == b["native_head_sha"]
    assert nka["build_provenance_sha256"] == b["build_provenance_sha256"]
    qual = prov["qualification"]
    assert qual["device_run_allowed"] is False
    assert qual["runtime_qualified"] is False


def test_binding_manifest_count_pair_stays_green():
    """This batch adds two focused-list lines; the 30B binding count must
    be bumped in the SAME commit (59->60, count_pair note precedent).
    Committed-pair contract, same shape as the 30B lock."""
    wf = _head_blob(".github/workflows/unixnu-validation.yml")
    assert wf is not None
    wf = wf.decode("utf-8")
    step = wf[wf.index("Run focused verifier tests"):]
    files = re.findall(r"tests/test_[A-Za-z0-9_]+\.py", step)
    assert "tests/test_y35a_exp41_binding_backfill.py" in files
    b = json.loads(_head_blob(
        "evidence/device-runs/Y35A-EXP-20261210-30B/exp30b-binding.json"),
        object_pairs_hook=_no_duplicate_keys)
    assert b["probe_gate"]["validation_pytest_manifest_files"] == len(files), (
        len(files), b["probe_gate"]["validation_pytest_manifest_files"])


# --- G7 run-plan landing segment (exp41 reanchor: the run-plan landed as
# LANDED-DRAFT at derivation time; the criteria truth source is the
# pre-registered DESIGN.md, compare_plan inherits the exp40 file) ---------

RUN_PLAN_REL = "evidence/run-plans/Y35A-EXP-20261213-41-run-plan.md"
CRITERIA_REL = "evidence/device-runs/Y35A-EXP-20261213-41/DESIGN.md"
COMPARE_REL = ("evidence/device-runs/Y35A-EXP-20261212-40/criteria/"
               "exp40-compare-plan.md")
# joined literal for GATE_INPUTS coverage:
# evidence/device-runs/Y35A-EXP-20261212-40/criteria/exp40-compare-plan.md

_STATUS_RE = re.compile(
    r"LANDED-(?:DRAFT|BOUND) (\S+?)\(sha256=([0-9a-f]{64})")


def _run_plan_status_fields():
    status = _binding()["run_plan_status"]
    m = _STATUS_RE.search(status)
    assert m is not None, (
        "run_plan_status 缺 LANDED-DRAFT/BOUND 路径或内嵌 sha256 字段,无法提取: "
        + status)
    return m.group(1), m.group(2)


def _sha256_file(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def test_run_plan_status_landed_draft_path_exists():
    b = _binding()
    status = b["run_plan_status"]
    if b["bound"]:
        assert "LANDED-BOUND" in status, (
            "BOUND 态 run_plan_status 未含 LANDED-BOUND:G6 翻转批状态键未改写")
        assert "LANDED-DRAFT" not in status, (
            "BOUND 态 run_plan_status 仍含 LANDED-DRAFT:G6 翻转批必须退役草案措辞")
    else:
        assert "LANDED-DRAFT" in status, (
            "run_plan_status 未含 LANDED-DRAFT:run-plan 尚未落库或状态行未改")
    assert "PENDING-DRAFT" not in status, (
        "run_plan_status 仍含 PENDING-DRAFT:落库批必须退役草案措辞")
    rel, _ = _run_plan_status_fields()
    assert not rel.startswith("/"), (
        "run_plan_status 内嵌路径不是仓内相对路径: " + rel)
    assert rel == RUN_PLAN_REL, (
        "run_plan_status 内嵌路径偏离落库件钉定路径: " + rel)
    assert b["run_plan"] == rel, (
        "binding run_plan 键与 run_plan_status 内嵌路径不一致")
    assert (ROOT / rel).is_file(), (
        "run-plan 落库件不存在: " + rel)


def test_run_plan_file_sha_equals_status_embedded_sha():
    _, embedded = _run_plan_status_fields()
    actual = _sha256_file(ROOT / RUN_PLAN_REL)
    assert actual == embedded, (
        "run-plan sha 判等失败:文件实算 " + actual
        + " != run_plan_status 内嵌 " + embedded)


def test_criteria_paths_repo_relative_sha_fresh():
    b = _binding()
    for key, rel in (("criteria_source", CRITERIA_REL),
                     ("compare_plan", COMPARE_REL)):
        p = b[key]["path"]
        assert not p.startswith("/"), (
            key + ".path 仍为外置绝对路径,落库批须重钉仓内相对路径: " + p)
        assert p == rel, (key + ".path 偏离钉定仓内路径: " + p)
        f = ROOT / p
        assert f.is_file(), (key + ".path 指向的仓内文件不存在: " + p)
        actual = _sha256_file(f)
        assert actual == b[key]["sha256"], (
            key + " sha 判等失败:仓内实物实算 " + actual
            + " != binding 钉值 " + b[key]["sha256"])
    assert b["compare_plan"]["size"] == (ROOT / COMPARE_REL).stat().st_size


def test_design_criteria_sha_pins():
    b = _binding()
    assert b["design_doc"] == CRITERIA_REL
    assert b["design_doc_sha256"] == b["criteria_source"]["sha256"], (
        "design_doc_sha256 与 criteria_source.sha256 不一致:判据真源双键漂移")
    actual = _sha256_file(ROOT / CRITERIA_REL)
    assert actual == b["design_doc_sha256"], (
        "DESIGN.md 实算 sha 偏离 binding 钉值:判据真源被改动: " + actual)
    assert b["criteria_source"]["path"] == CRITERIA_REL


def test_run_plan_contains_design_table_region():
    # exp41 reanchor: no <criteria-verbatim> markers exist in the exp41
    # run-plan. The pre-registered DESIGN judgment table (12 lines,
    # dl[70:82] of the 117-line DESIGN.md) must appear byte-equal inside
    # the run-plan; the region sha is pinned so silent edits on either
    # side fail with a readable symptom. The DESIGN annotation prose
    # below the table is a condensed rewrite, deliberately not locked
    # verbatim (erratum batch precedent).
    rp = (ROOT / RUN_PLAN_REL).read_text(encoding="utf-8")
    dl = (ROOT / CRITERIA_REL).read_text(encoding="utf-8").split("\n")
    assert len(dl) == 121, (
        "DESIGN.md 行数偏离 121:判读表行号锚失效,先核对行面漂移: 实读 "
        + str(len(dl)))
    region = "\n".join(dl[70:82])
    assert hashlib.sha256(region.encode("utf-8")).hexdigest() == (
        "0ff93643ab2e1893ea4283ebfecc4e4122a87a48bea02255337dc7b22550e857"), "DESIGN 判读表区字节漂移:预注册判据面被增删改"
    assert region in rp, (
        "run-plan 未逐字收录 DESIGN 预注册判读表:判据真源收录被破坏")


def test_run_plan_draft_unbound_discipline_stays():
    b = _binding()
    if b["bound"]:
        assert "BOUND" in b["run_plan_status"], (
            "BOUND 态 run_plan_status 缺 BOUND 限定:G6 翻转批状态键未改写")
        assert "DRAFT/UNBOUND" not in b["run_plan_status"], (
            "BOUND 态 run_plan_status 仍含 DRAFT/UNBOUND:草案措辞须随 G6 退役"
            "(run-plan :3 历史原文保留不影响本键)")
    else:
        assert "DRAFT/UNBOUND" in b["run_plan_status"], (
            "run_plan_status 缺 DRAFT/UNBOUND 限定:落库即草案态,升 BOUND 归 G6")
        assert b["bound"] is False
    # G8 注册批阶段化(2026-12-13):同上单向蕴含,G8 窗口 dra=true 合法。
    if b["device_run_allowed"] is True:
        assert b["bound"] is True, (
            "device_run_allowed=true 仅在 BOUND 态合法(单向蕴含,G8 窗口)")
        assert b.get("authorization") is not None, (
            "伪授权态:dra=true 蕴含 authorization 非 null(G8 注册批)")

# --- 持久契约锁 A 域(exp41 reanchor):count_pair oracle/主 binding 拒键/
# blocker 全字面/status 整串锚定/授权 null+note 钉定/整文件 sha 契约/
# run-plan dra 纪律逐字锚。全部真值常量由落库实物程序化提取,禁凭转述抄写。

# 整文件 sha 契约常量:只随注册批更新(与 binding/run-plan 注册批同笔重钉),
# 任何非注册批的字节改动都必须在此 RED。
RUN_PLAN_SHA256_PIN = (
    "e4b0f66f1c9a5da2df9c9c9cf69032f1fa62ed2b5ee4acb85212094c7cb40d1d")
# 2026-12-23 12:50 CST 成对笔再补钉(M7 v52 前缀注册批连锁):
# decoder_sha256 3bbeee05->d9180443(M7_KERNEL_PREFIXES 注册实测 v52
# 内核前缀 80fe5764f6372922)改变 binding 字节,BINDING_SHA256_PIN 同笔
# 重钉为实测值;旧值系 exp43 IRQ 上界勘正批时点真值。该 3bbeee05 自
# 42a5ad2 起即为陈旧值(那次解码器改动未连锁重钉,红 run
# 51211808465/51242059869 即此锁族),本批一并复原。
BINDING_SHA256_PIN = (
    "7bf7e6b27a35f6d86080d5b9b950dd7b6a2ab0910eb62feeb5bd6afeb930c425")
# 2026-12-15 14:25 CST 成对笔再补钉(EXP30B-126-EXP43-IRQ-BOUND-001
# 修复批连锁,守护 126 批 P1): decoder_sha256 5775ba00->af8cc446
# (exp43 行7 改 DESIGN 双上界 100000 Hz/1000000 count,旧代 5000 Hz
# 分支零触碰)+decoder_note 追加修复段+hist 追加(exp42 无 hist 键,
# note 追加即登记)改变 binding 字节,BINDING_SHA256_PIN 同笔重钉为
# 实测值 0a9bc05f…;旧值 ceadb58d… 系exp43 B2 勘正批时点真值;
# RUN_PLAN_SHA256_PIN/其余控制段钉全部不动(相关文件本批零改动);
# focused 71 成员零变化,exp43 用例数 +1(五子例边界锁)。
# 2026-12-15 10:51 CST 成对笔再补钉(exp43 B2 勘正批连锁,
# RULING-EXP43-ROW5-REACHABILITY): decoder_sha256 87018b86->5775ba00
# (adjudicate_exp43 fails41 分支 PTH-KEXT-REQUIRED 页级特判+caller
# status 特判+EXP43_BRANCH_TOKENS 注释可达口径)+decoder_note 追加勘正段
# +hist 追加(exp42 无 hist 键,note 追加)改变 binding 字节,
# BINDING_SHA256_PIN 同笔重钉为实测值 ceadb58d…;旧值 4d4f3677… 系
# exp43 LINKED-GATE 建件批时点真值;RUN_PLAN_SHA256_PIN/其余控制段钉全部不动
# (相关文件本批零改动);focused 71 成员零变化,用例数 +3。
# 2026-12-15 08:31 CST 成对笔再补钉(exp43 LINKED-GATE 建件批连锁):
# probe_gate count 69->71+notes.count_pair 换新改变 binding 字节,
# BINDING_SHA256_PIN 同笔重钉为实测值 4d4f3677…;旧值 fb4e5a19… 系
# exp43 第七键批时点真值;PROBE_GATE_FILE_SHA256_PIN/
# RUN_PLAN_SHA256_PIN/控制段钉全部不动(相关文件本批零改动)。
# 2026-12-15 06:58 CST 成对笔再补钉(exp43 第七键批连锁):
# decoder_sha256 9db12296->87018b86+decoder_note 追加第七键段+hist 第六条
# +probe_gate count 68->69+notes.count_pair 换新+probe_gate test_sha256
# a87a9100->2fc8e914(exp41_gates 六键断言升七键)改变 binding 字节,
# BINDING_SHA256_PIN 同笔重钉为实测值 fb4e5a19…;旧值 cbed5fea… 系
# exp43 patch 落地批时点真值;PROBE_GATE_FILE_SHA256_PIN 同笔重钉
# (exp41_gates 本批改字节);RUN_PLAN_SHA256_PIN/控制段钉不动。
# 2026-12-15 05:50 CST 成对笔再补钉(exp43 patch 落地批 13f0e85f 连锁):
# probe_gate count 67->68+notes.count_pair 登记改写改变 binding 字节,
# BINDING_SHA256_PIN 同笔重钉为实测值 cbed5fea…;旧值 3f57068e… 系
# M6 盲区勘正批时点真值;RUN_PLAN_SHA256_PIN/控制段钉/
# PROBE_GATE_FILE_SHA256_PIN 全部不动(相关文件本批零改动)。
# 2026-12-15 04:19 CST 成对笔再补钉(M6 盲区勘正批连锁,RULING-M6-RONLY-ERRATUM):
# decoder_sha256 f0155f3a->9db12296+decoder_note 追加勘正段+hist 第五条
# 改变 binding 字节,BINDING_SHA256_PIN 同笔重钉为实测值 3f57068e…;
# 旧值 aa32b3da… 系 M0-7 勘正批时点真值;RUN_PLAN_SHA256_PIN 与
# PROBE_GATE_FILE_SHA256_PIN 不动(exp41_gates 本批零改动,exp40 M6 豁免
# 经 adjudicate_exp41 复用 exp40 自动传导)。
# 2026-12-15 03:20 CST 成对笔再补钉(M0-7 勘正批连锁,RULING-M0-7-ERRATUM):
# decoder_sha256 b5d6dfaa->f0155f3a+decoder_note 追加勘正段+hist 第四条
# 改变 binding 字节,BINDING_SHA256_PIN 同笔重钉为实测值 aa32b3da…;
# 旧值 560c4ea3… 系 linked-gate 批时点真值;RUN_PLAN_SHA256_PIN 与
# PROBE_GATE_FILE_SHA256_PIN 不动(exp41_gates 本批零改动,exp41 判读经
# adjudicate_exp41 复用 exp40 自动传导)。
# 2026-12-14 12:55 CST 成对笔再补钉(exp42 linked-gate 落库批连锁):
# probe_gate count 64->66+notes.count_pair 登记改写改变 binding 字节,
# BINDING_SHA256_PIN 同笔重钉为实测值 232e60c5…;旧值 05227795… 系
# 第六键 m42 勘正批时点真值;RUN_PLAN_SHA256_PIN 与
# PROBE_GATE_FILE_SHA256_PIN 不动(两文件零改动)。
# 2026-12-14 09:00 CST 成对笔再补钉(exp42 第六键 m42 勘正批连锁):
# decoder_sha256 重钉 ef6ac809->b5d6dfaa+decoder_note 追加勘正段改变
# binding 字节,BINDING_SHA256_PIN 同笔重钉为实测值 05227795…;旧值
# 09f454ba… 系第六键批时点真值;RUN_PLAN_SHA256_PIN 与
# PROBE_GATE_FILE_SHA256_PIN 不动(exp41_gates 本批零改动)。
# 候选第二层(exp41 reanchor):probe_gate 判读门契约文件外层整文件 sha 钉
# (exp40 disasm_pins S5 同款)。binding probe_gate.test_sha256 同值;
# 任何未来协调改动必须显式重钉、留 diff 痕;只随注册批更新。
PROBE_GATE_FILE_SHA256_PIN = (
    "e682a656afa139cd749e82926fc4e6bd774ff0a9f0cd9a87c59342df0993e6be")

# notes.count_pair 全字符串 oracle(自 binding 实读钉定,整删/改一字均 RED)
COUNT_PAIR_NOTE = (
    '本批 focused 清单 71->72(+tests/test_y35a_m7_decoder_key.py),exp30b/exp40/exp41/exp42 四侧 binding count 同值 72,M7 判读键批成对笔同 commit')

# blocker 全字面数组(自 binding 实读钉定):换任意文本均 RED。
# P4 收尾批(2026-12-13 22:08 CST)收 P4 条目:双次只读探针判等 exp40 页。
BLOCKERS_PIN = []

# run_plan_status 整字符串锚(替代非锚定 search 弱锁):加前缀/改一字均 RED
RUN_PLAN_STATUS_PIN = (
    'LANDED-BOUND evidence/run-plans/Y35A-EXP-20261213-41-run-plan.md(sha256=e4b0f66f1c9a5da2df9c9c9cf69032f1fa62ed2b5ee4acb85212094c7cb40d1d;BOUND/G8-REGISTERED,dra=true(注册态,已收口)/authorization 日窗口凭证链已登记(12-14 函 a0a64825+确认件 0fc1fdaf),恰一次 boot 收口立即回写 dra=false;POSTBOOT 2026-12-14 04:00 CST dra=false 回写同笔互锁重钉(boot OKAY wall=2026-12-13T19:58:14Z,判读 INCONCLUSIVE-INSTRUMENT,ADJUDICATION 定案 9-oid 链/SR-INSERT-SPIN,禁同候选重试;两处字符串残留 dra=true 全称字面同笔退役为缩写,JSON 键自 RUN 回写起恒 false,历史注册语义保留))')

# 授权口径钉定:UNBOUND 现态 authorization 恒 null,note 全字符串判等
AUTHORIZATION_NOTE_PIN = (
    'G8 日窗口登记(2026-12-14):授权凭据两层=用户 standing approval(2026-12-10 09:47 永久批准+2026-12-13 设备线指令)+主线日窗口授权函 a0a64825/5334 B+核验方确认件 0fc1fdaf/4247 B(附录 A 随件);当日候选队列上限 100,一日一函;每候选恰一次 boot,boot 收口立即 device_run_allowed=false 回写(authorization 记录保留);失败即下一候选,禁同候选自动重试;机械门禁与 Forbidden 全保留')

# dra 纪律逐字锚(自 exp41 run-plan 落库件实读钉定,行号为 158 行落库件实测行)。
# exp41 草案只携带裸串「恰三键 diff」(白名单枚举归 G6 翻转批注册);
# device_run_allowed 永不在白名单内,UNBOUND 态恒 False。
RUN_PLAN_STATUS_LINE_PIN = (  # 行 3
    '状态:BOUND/G8-REGISTERED+POSTBOOT(POSTBOOT-WRITEBACK 2026-12-14 04:00 CST:恰一次 boot 已执行并收口(boot OKAY wall=2026-12-13T19:58:14Z,capture attempt 1 取页,候选页 sha256=55c11b52d0854e505270d9b7519629b36c5e8a08ced82726b7c931b5f1ede218,decode rc=3,判读 INCONCLUSIVE-INSTRUMENT(M0-exp41:0xCE=0x9 越预注册合法值集 {0..8},仪器值集缺陷;根因定案见 ADJUDICATION.md:二进制实证链=9 oid,walk 第 9=allocated 静态基座,0xCF==0xD1=0xfffffff0077980c8 精确判等,修正值集下形态=SR-INSERT-SPIN(H-SR),历史判读不改写);device_run_allowed=false 立即回写,authorization 日窗口记录保留;本候选恰一次合同已消费,禁同候选重试;预注册下一步=exp42 值集勘正+audit 枚举补 allocated+hfs_sysctl_register 幂等化,新候选+新计划+全门禁+G0 才可重开))历史原文:状态:BOUND/G8-REGISTERED(2026-12-14 03:22 CST G8 注册批落库:日窗口授权凭证链登记(用户 standing approval 2026-12-10 09:47 永久批准+2026-12-13 设备线指令+主线 12-14 日窗口函 a0a64825f0dbfde04f95b02d36628f79b870bc1bc7187763d83365d86889110c/5334 B+核验方确认件 0fc1fdaf0e797d35ba946f5a966f8de9b7f4f98784e949c4abc1eb237f17ad5c/4247 B(附录 A 随件),当日候选队列上限 100,一日一函);同笔两写 device_run_allowed=true+authorization 非 null(exp41 双入口 authorization 闸批三已内建,双脚本零触碰,异于 exp40 三写先例 872de210),受影响契约引脚同笔重钉;恰一次 boot 合同不变,boot 收口立即步骤 4 回写 device_run_allowed=false,authorization 记录保留;失败即下一候选禁同候选重试;G0-a..f 不预填,由唯一入口在注册两写后boot 前 fresh 逐项执行;本行不内嵌 binding sha(单向互锁);历史 G6/DRAFT/UNBOUND 记录依下文原样保留)历史原文:状态:BOUND(2026-12-13 23:53 CST G6 翻转批落库:三方 READY 齐——编排 /Volumes/Mobile/unixnu-evidence-ledger/signoffs/FINAL-signoff-exp41-g6-20261213-2230.md sha256=f3a5c839775c5f3639db13df6ae7080ccc43f695c3f442042801eea6eb2fbda9/3771 B;核验 /Volumes/Mobile/unixnu-evidence-ledger/signoffs/READY-58622-exp41-g6-20261213-2252.md sha256=0a9ffe5f2dee8755eaac922ff6880a5ddd94c695f6987ca628bb9dd7c40d3694/6651 B;审计 /Volumes/Mobile/unixnu-evidence-ledger/signoffs/audit-ready-exp41-g6-20261213.md sha256=f1f11ac195c22d7c9b773f79f00b75d291df19d70be0be405bf568f1334f02c6/3537 B;恰三键 diff(bound/bound_blockers/notes.bound,照 exp40/30B 先例)+run_plan_status 互锁重钉键共四叶键,device_run_allowed=false/authorization=null 零触碰;本行不内嵌 binding sha(单向互锁);恰一次 boot 合同不变,boot 收口立即回写 device_run_allowed=false;升 BOUND 不构成设备授权,G8 当日函另出;历史 DRAFT/UNBOUND 记录依下文原样保留)历史原文:状态:DRAFT/UNBOUND(2026-12-13 20:45 CST 离线备产;device_run_allowed=false,bound=false。升 BOUND 归主线:LINKED-GATE 正式 Actions 绿+binding 派生复演全 MATCH+负控制恰 1 FAIL+G6 三方 READY+G8 日窗口授权登记后按恰三键 diff 执行,本件不自行升格)。')
RUN_PLAN_AUTH_LINE_PIN = (  # 行 32
    '- 授权: G8 日窗口凭证链已登记(2026-12-14 日窗口:主线函 a0a64825/5334 B+核验方确认件 0fc1fdaf/4247 B(附录 A)+用户 standing approval 引用,全文见 binding authorization 键,wording normalized;一日一函,当日候选队列上限 100);device_run_allowed=true 仅在 G8 窗口合法,boot 收口立即回写 false(authorization 记录保留);G0 fresh 六项齐备前设备零动作。历史原文:- 授权: exp41 尚无独立授权登记(binding 未派生;G8 日窗口授权函一日一函,exp40 函 951ed0b6 只覆盖其登记天当日语义,本候选上机前须当日函+候选队列登记,P5);用户 standing approval(2026-12-10 09:47 永久批准+2026-12-13 08:37/11:47/12:11 设备线指令)为四层引用底座;device_run_allowed=false 期间禁止任何真机操作。')
RUN_PLAN_FAIL_LINE_PIN = (  # 行 60
    '- 失败定义: boot 后无回读/看门狗复位且页不可解析;或判读 INCONCLUSIVE-UNLISTED。失败即置 dra=false,进入 ADJUDICATION/LEARN,禁同候选重试。')
RUN_PLAN_TWO_GATE_LINE_PIN = (  # 行 105
    '4. 本草案不单独构成设备授权;升 BOUND 与上机授权分离(G6/G8 两闸)。')
RUN_PLAN_DRA_WRITEBACK_PIN = (  # 行 137
    '4. boot 收口立即回写 device_run_allowed=false(authorization 记录保留;原子落盘=临时文件+fsync+os.replace,成功收口与 post-boot 异常两路径均回写,boot_consumed 记录 run_id/wall/boot_sent 恒 true/result 三态 OKAY|FAIL|UNKNOWN+lock_started 锁代际键,post-boot 异常路回写失败落 writeback-failure.txt 后原异常裸传播,成功收口路回写失败 fail-closed 非零退出,capture 准入=回写后状态+锁代际一致,result 非准入前置,条件三加固批五修正令 67.180 契约锁);decode rc=0 后按判读表评估;失败/INCONCLUSIVE 进 ADJUDICATION/LEARN。')
G6_FLIP_WHITELIST_PIN = '恰三键 diff(bound/bound_blockers/notes.bound,照 exp40/30B 先例)'


def test_count_pair_note_oracle():
    b = _binding()
    note = b["notes"].get("count_pair")
    assert note == COUNT_PAIR_NOTE, (
        "notes.count_pair 与钉定全文不判等:成对笔登记被整删或改写")
    for fact in ("71->72", "m7_decoder_key"):
        assert fact in note, ("count_pair 成对笔关键事实缺失: " + fact)
    assert b["probe_gate"]["validation_pytest_manifest_files"] == 72, (
        "probe_gate.validation_pytest_manifest_files 偏离 71:与成对笔登记值失配")


def test_main_binding_carries_no_runtime_qualified_key():
    def walk(node, path):
        if isinstance(node, dict):
            for k, v in node.items():
                assert k != "runtime_qualified", (
                    "主 binding 任何层级禁出现 runtime_qualified 键"
                    "(qualification 真源在包 provenance): " + path + "." + k)
                walk(v, path + "." + k)
        elif isinstance(node, list):
            for i, v in enumerate(node):
                walk(v, path + "[" + str(i) + "]")
    walk(_binding(), "$")


def test_bound_blockers_full_literal():
    b = _binding()
    assert b["bound_blockers"] == BLOCKERS_PIN, (
        "bound_blockers 偏离全字面钉定数组:换文本/增删条目均 RED,实际="
        + repr(b["bound_blockers"]))


def test_run_plan_status_exact_anchored():
    status = _binding()["run_plan_status"]
    assert status == RUN_PLAN_STATUS_PIN, (
        "run_plan_status 与整字符串钉定值不判等:加前缀/改一字均 RED,实际="
        + status)
    _, embedded = _run_plan_status_fields()
    assert embedded == RUN_PLAN_SHA256_PIN, (
        "run_plan_status 内嵌 sha 偏离整文件契约常量: " + embedded)


def test_binding_authorization_null_and_note_pinned():
    # 批A2域三条件化:UNBOUND 现态下原钉原样保留;BOUND 态切换为阶段化
    # 不变量。authorization 是 G8 设备执行授权记录,非 BOUND 注册要件;
    # 非空强制时点=dra 翻 true 前。BOUND+dra=false(G6 过渡)不设限。
    b = _binding()
    bound = b.get("bound")
    assert type(bound) is bool, (
        "bound 缺键或非严格 bool:阶段化授权锁无法判定阶段;"
        " bound=%r (type=%s)" % (bound, type(bound).__name__))
    if bound is False:
        assert b["authorization"] is None, (
            "authorization 必须保持 null:exp41 尚无独立授权登记,伪造字符串在此 RED")
        assert b["authorization_note"] == AUTHORIZATION_NOTE_PIN, (
            "authorization_note 偏离全字符串钉定值:授权措辞被改写")
        return
    assert "device_run_allowed" in b, (
        "device_run_allowed 缺键:阶段化 dra 纪律要求该键永远显式存在")
    dra = b["device_run_allowed"]
    assert type(dra) is bool, (
        "device_run_allowed 非严格 bool:0/1/null/字符串在此 RED;"
        " device_run_allowed=%r (type=%s)" % (dra, type(dra).__name__))
    if dra is True:
        assert b.get("authorization") is not None, (
            "伪授权态:dra=true 蕴含 authorization 非 null(G8 设备执行授权"
            "记录,强制时点=dra 翻 true 前); authorization=%r"
            % (b.get("authorization"),))


def test_duplicate_json_keys_rejected_recursively():
    with pytest.raises(ValueError, match="重复键"):
        json.loads('{"authorization": null, "authorization": "forged"}',
                   object_pairs_hook=_no_duplicate_keys)
    with pytest.raises(ValueError, match="重复键"):
        json.loads('{"notes": {"bound": "a", "bound": "b"}}',
                   object_pairs_hook=_no_duplicate_keys)


def test_binding_loader_rejects_duplicate_keys(monkeypatch, tmp_path):
    import sys
    mod = sys.modules[__name__]
    bad = tmp_path / "dup-binding.json"
    bad.write_text('{"authorization": null, "authorization": "forged"}',
                   encoding="utf-8")
    monkeypatch.setattr(mod, "BINDING", bad)
    with pytest.raises(ValueError, match="重复键"):
        mod._binding()


def test_whole_file_sha256_contract_pins():
    actual_rp = _sha256_file(ROOT / RUN_PLAN_REL)
    assert actual_rp == RUN_PLAN_SHA256_PIN, (
        "run-plan 整文件 sha 偏离契约常量(只随注册批更新):实算 " + actual_rp)
    actual_b = _sha256_file(BINDING)
    assert actual_b == BINDING_SHA256_PIN, (
        "binding 整文件 sha 偏离契约常量(只随注册批更新):实算 " + actual_b)


def test_probe_gate_contract_file_sha256_pinned():
    actual = _sha256_file(ROOT / "tests/test_y35a_exp41_gates.py")
    assert actual == PROBE_GATE_FILE_SHA256_PIN, (
        "probe_gate 判读门契约整文件 sha 偏离外层钉(只随注册批显式重钉):实算 "
        + actual)
    assert actual == _binding()["probe_gate"]["test_sha256"], (
        "外层钉与 binding probe_gate.test_sha256 不一致:双钉漂移")


def test_run_plan_dra_discipline_verbatim():
    rp = (ROOT / RUN_PLAN_REL).read_text(encoding="utf-8")
    for label, pin in (
            ("状态行恰三键条款", RUN_PLAN_STATUS_LINE_PIN),
            ("Identity 授权行", RUN_PLAN_AUTH_LINE_PIN),
            ("失败定义与禁重试", RUN_PLAN_FAIL_LINE_PIN),
            ("G6/G8 两闸分离行", RUN_PLAN_TWO_GATE_LINE_PIN),
            ("恰一次 boot 后立即回写 false", RUN_PLAN_DRA_WRITEBACK_PIN)):
        assert rp.count(pin) == 1, (
            "run-plan dra 纪律句被删改或不唯一: " + label)
    assert rp.count(G6_FLIP_WHITELIST_PIN) == 1, (
        "恰三键翻转条款被改写:白名单枚举归 G6 翻转批注册,"
        "device_run_allowed 永不在内")
    # 批A2域三条件化:原尾部恒 False 断言无 bound 前提,G8 合法窗口
    # (bound=true+dra=true+authorization 非 null)被误拒。改为阶段化:
    # UNBOUND 蕴含 dra=false;dra=true 蕴含 bound=true 且 authorization
    # 非 null;BOUND+dra=false 是合法 G6 过渡态,不设限。
    # device_run_allowed 仍永不在 G6 恰三键翻转白名单内。
    b = _binding()
    bound = b.get("bound")
    assert type(bound) is bool, (
        "bound 缺键或非严格 bool:阶段化 dra 纪律无法判定阶段;"
        " bound=%r (type=%s)" % (bound, type(bound).__name__))
    assert "device_run_allowed" in b, (
        "device_run_allowed 缺键:阶段化 dra 纪律要求该键永远显式存在")
    dra = b["device_run_allowed"]
    assert type(dra) is bool, (
        "device_run_allowed 非严格 bool:0/1/null/字符串在此 RED;"
        " device_run_allowed=%r (type=%s)" % (dra, type(dra).__name__))
    if bound is False:
        assert dra is False, (
            "UNBOUND 态 device_run_allowed 必须为 false(单向蕴含,阶段化"
            " dra 纪律); device_run_allowed=%r" % (dra,))
    if dra is True:
        assert bound is True, (
            "device_run_allowed=true 仅在 BOUND 态合法(单向蕴含):"
            "dra=true 而 bound=%r 违反阶段化 dra 纪律" % (bound,))
        assert b.get("authorization") is not None, (
            "伪授权态:dra=true 蕴含 authorization 非 null;"
            " authorization=%r 而 device_run_allowed=true 是伪授权"
            % (b.get("authorization"),))


# 控制段独立冻结锁(exp41 reanchor):run-plan 三段各一段 sha256 常量
# (程序化提取自 158 行落库件,行区间含首尾行,段文本=区间行以 \n 连接、无尾换行)。
# 与整文件 sha 契约锁互补:任何一段漂移在此给出可读定位(哪一段 RED),
# 整文件锁同时兜底段外漂移。段边界以落库件实读为准:
#   段1 :37-51   控制变量冻结+偏差处置
#   段2 :131-147 Device operations+Forbidden 段
#   段3 :105     G6/G8 两闸分离行(恰一行)
RUN_PLAN_CONTROL_SEGMENTS = (
    ("控制变量冻结+偏差处置", 37, 51,
     'dffe0f76a721e9ab59198b37ac12ffa04fb520483cc8d7d1d02d22adc130d5b2'),
    ("Device operations+Forbidden", 131, 147,
     '467c45f0ca8fc1e242524370f57b69e5dff4222b7546a63ef5469ca038bc5112'),
    ("G6/G8 两闸分离行", 105, 105,
     '5a4fa96c6da7b215a4895a1a54b2d816cc26ee06364bc3f37c4802f0917a44bb'),
)


def test_run_plan_control_segments_frozen():
    rp_lines = (ROOT / RUN_PLAN_REL).read_text(encoding="utf-8").split("\n")
    assert len(rp_lines) == 158, (
        "run-plan 行数偏离 158:控制段行号锚失效,先核对行面漂移: 实读 "
        + str(len(rp_lines)))
    for label, a, z, want in RUN_PLAN_CONTROL_SEGMENTS:
        segment = "\n".join(rp_lines[a-1:z]).encode("utf-8")
        actual = hashlib.sha256(segment).hexdigest()
        assert actual == want, (
            "run-plan 控制段冻结锁 RED:段「" + label + "」(:" + str(a)
            + "-" + str(z) + ") 字节漂移,实算 " + actual + " != 钉值 " + want)
# --- 批A2域三(2026-12-13 离线草案):backfill 契约三组补锁。
# 缺口1:两处无 bound 前提的恒钉(本文件授权 null+note 锁与 dra 纪律尾部
# 断言)已同笔条件化——UNBOUND 现态断言原样,BOUND 态切换为阶段化不变量。
# 缺口2:四个 JSON 加载路径(manifest/provenance/nka/head-blob)各补一个
# 专属重复键负例,喂该路径真实加载函数。
# 缺口3:bound/device_run_allowed 双键严格 bool 类型锁(type(x) is bool,
# 拒 0/1/null/字符串/缺键),咬合证明照 boot_capture 域先例
# test_binding_bound_and_dra_strict_bool_lock_bites_non_bools。
# 现态钉(blockers 全字面/run_plan_status 整串/整文件 sha/控制段/闭包
# oracle 等)一律零触碰;BOUND 模拟撞现态钉属注册批显式重钉性质。

def _g6_flip_binding():
    """恰三键 BOUND 翻转态(G6):bound/bound_blockers/notes.bound 改,
    dra 仍 false,authorization 仍 null。合法过渡态,阶段化锁必须 GREEN。"""
    b = dict(_binding())
    b["bound"] = True
    b["bound_blockers"] = []
    b["notes"] = dict(b["notes"])
    b["notes"]["bound"] = "G6 翻转:协作方全量 READY 收讫"
    # 前提合成显式:dra/authorization 不继承真实 binding 现态——G8 窗口后
    # 回写 dra=false 但 authorization 留非 null 时,继承值会使伪授权负控
    # 变合法 G8 窗口态而 DID NOT RAISE。
    b["device_run_allowed"] = False
    b["authorization"] = None
    return b


def _g8_window_binding():
    """G8 合法窗口:bound=true+dra=true+authorization 非 null。
    阶段化锁必须 GREEN;现态钉拒判属注册批显式重钉性质。"""
    b = _g6_flip_binding()
    b["device_run_allowed"] = True
    b["authorization"] = "G8-ref"
    return b


def _assert_backfill_dra_stage_consistent(b):
    """阶段化 dra 纪律谓词(与 boot_capture 域同语义,backfill 域独立锁):

    UNBOUND(bound=false)蕴含 dra=false;dra=true 蕴含 bound=true 且
    authorization 非 null;BOUND+dra=false 是合法 G6 过渡态,不设限。
    authorization 是 G8 设备执行授权记录,非 BOUND 注册要件;非空强制
    时点=dra 翻 true 前。缺键/非 bool 一律给语义症状句,拒 KeyError。
    """
    bound = b.get("bound")
    if type(bound) is not bool:
        raise AssertionError(
            "bound 缺键或非严格 bool:0/1/null/字符串/缺键在此 RED;"
            " bound=%r (type=%s)" % (bound, type(bound).__name__))
    if "device_run_allowed" not in b:
        raise AssertionError(
            "device_run_allowed 缺键:阶段化 dra 纪律要求该键永远显式存在"
            "且为严格 bool 类型")
    dra = b["device_run_allowed"]
    if type(dra) is not bool:
        raise AssertionError(
            "device_run_allowed 非严格 bool:0/1/null/字符串在此 RED;"
            " device_run_allowed=%r (type=%s)"
            % (dra, type(dra).__name__))
    if bound is False and dra is not False:
        raise AssertionError(
            "UNBOUND 态 device_run_allowed 必须为 false(单向蕴含,阶段化"
            " dra 纪律); device_run_allowed=%r" % (dra,))
    if dra is True:
        if bound is not True:
            raise AssertionError(
                "device_run_allowed=true 仅在 BOUND 态合法(单向蕴含):"
                "dra=true 而 bound=%r 违反阶段化 dra 纪律" % (bound,))
        if b.get("authorization") is None:
            raise AssertionError(
                "伪授权态:dra=true 蕴含 authorization 非 null;"
                " authorization=%r 而 device_run_allowed=true 是伪授权"
                % (b.get("authorization"),))
    # BOUND + dra=false 合法(G6 翻转过渡态),不设额外约束。


def test_backfill_dra_stage_predicate_matrix():
    # 正控:真实 binding(false/false)、恰三键 G6 翻转态、G8 合法窗口
    # 三态必须全部通过谓词。
    _assert_backfill_dra_stage_consistent(_binding())
    _assert_backfill_dra_stage_consistent(_g6_flip_binding())
    _assert_backfill_dra_stage_consistent(_g8_window_binding())
    # RED 腿:UNBOUND+dra=true 违反单向蕴含。
    leg = dict(_binding())
    # bound 显式 False:负控前提合成,不继承真实 binding 现态——否则 G6
    # 翻转后(bound=true)本腿变伪授权态,症状句错配成预置红窗。
    leg["bound"] = False
    leg["device_run_allowed"] = True
    with pytest.raises(AssertionError, match="UNBOUND"):
        _assert_backfill_dra_stage_consistent(leg)
    # RED 腿:BOUND+dra=true+authorization=null 是伪授权态。
    leg = _g6_flip_binding()
    leg["device_run_allowed"] = True
    with pytest.raises(AssertionError, match="伪授权"):
        _assert_backfill_dra_stage_consistent(leg)
    # RED 腿:bound=true+blockers=[] 下 dra 五变异(1/0/null/"true"/缺键)。
    for mutation in (1, 0, None, "true"):
        leg = _g6_flip_binding()
        leg["device_run_allowed"] = mutation
        with pytest.raises(AssertionError, match="严格 bool"):
            _assert_backfill_dra_stage_consistent(leg)
    leg = _g6_flip_binding()
    del leg["device_run_allowed"]
    with pytest.raises(AssertionError, match="缺键"):
        _assert_backfill_dra_stage_consistent(leg)
    # RED 腿:bound=1/0 与缺键,== 判等会放行 1==True/0==False,必须咬。
    for mutation in (1, 0):
        leg = dict(_binding())
        leg["bound"] = mutation
        leg["bound_blockers"] = []
        leg["device_run_allowed"] = False
        with pytest.raises(AssertionError, match="严格 bool"):
            _assert_backfill_dra_stage_consistent(leg)
    leg = dict(_binding())
    del leg["bound"]
    with pytest.raises(AssertionError, match="严格 bool"):
        _assert_backfill_dra_stage_consistent(leg)


def _patch_binding(monkeypatch, b):
    import sys
    monkeypatch.setattr(sys.modules[__name__], "_binding", lambda: b)


def test_backfill_conditional_locks_accept_g6_flip(monkeypatch):
    # 恰三键 BOUND 翻转态下,两处条件化锁与谓词必须 GREEN(现态钉在此态
    # 的拒判属注册批显式重钉性质,不在本锁范围)。
    _patch_binding(monkeypatch, _g6_flip_binding())
    test_binding_authorization_null_and_note_pinned()
    test_run_plan_dra_discipline_verbatim()
    _assert_backfill_dra_stage_consistent(_binding())


def test_backfill_conditional_locks_accept_g8_window(monkeypatch):
    # G8 合法窗口(bound=true+dra=true+authorization 非 null)必须被两处
    # 条件化锁与谓词接受;修前的无前提恒钉会在此误拒(RED 取证见红绿路1)。
    _patch_binding(monkeypatch, _g8_window_binding())
    test_binding_authorization_null_and_note_pinned()
    test_run_plan_dra_discipline_verbatim()
    _assert_backfill_dra_stage_consistent(_binding())


def test_backfill_conditional_locks_reject_unbound_dra_true(monkeypatch):
    # UNBOUND+dra=true:条件化 dra 纪律锁与谓词都必须给语义症状句 RED。
    leg = dict(_binding())
    # bound 显式 False:负控前提合成,不继承真实 binding 现态(同矩阵腿)。
    leg["bound"] = False
    leg["device_run_allowed"] = True
    _patch_binding(monkeypatch, leg)
    with pytest.raises(AssertionError, match="UNBOUND"):
        test_run_plan_dra_discipline_verbatim()
    with pytest.raises(AssertionError, match="UNBOUND"):
        _assert_backfill_dra_stage_consistent(leg)


def test_backfill_conditional_locks_reject_pseudo_authorization(monkeypatch):
    # BOUND+dra=true+authorization=null:伪授权症状句,三处一致 RED。
    leg = _g6_flip_binding()
    leg["device_run_allowed"] = True
    _patch_binding(monkeypatch, leg)
    with pytest.raises(AssertionError, match="伪授权"):
        test_binding_authorization_null_and_note_pinned()
    with pytest.raises(AssertionError, match="伪授权"):
        test_run_plan_dra_discipline_verbatim()
    with pytest.raises(AssertionError, match="伪授权"):
        _assert_backfill_dra_stage_consistent(leg)


def test_backfill_binding_bound_and_dra_are_strict_bools():
    # 严格 bool 类型锁(type(x) is bool,非 isinstance,==/is 判等放行
    # 1==True/0==False 的既存弱点在此封死);真实 binding false/false GREEN。
    b = _binding()
    for key in ("bound", "device_run_allowed"):
        assert type(b.get(key)) is bool, (
            "bound/device_run_allowed 必须严格 bool:0/1/null/字符串/缺键"
            "在此 RED; %s=%r (type=%s)"
            % (key, b.get(key), type(b.get(key)).__name__))


def test_backfill_strict_bool_lock_bites_non_bools(monkeypatch):
    # 咬合证明照 boot_capture 域先例:锁本体对真实 binding 写(正控 GREEN),
    # 咬合用 monkeypatch 喂非 bool 变异。bound=1/0 与 dra 五变异
    # (1/0/null/"true"/缺键)全部必须落在语义症状句上,拒 KeyError。
    real = _binding()
    for key in ("bound", "device_run_allowed"):
        for mutation in (1, 0, None, "true"):
            bad = dict(real)
            bad[key] = mutation
            _patch_binding(monkeypatch, bad)
            with pytest.raises(AssertionError, match="严格 bool"):
                test_backfill_binding_bound_and_dra_are_strict_bools()
        bad = dict(real)
        del bad[key]
        _patch_binding(monkeypatch, bad)
        with pytest.raises(AssertionError, match="严格 bool"):
            test_backfill_binding_bound_and_dra_are_strict_bools()
    # BOUND 态(blockers=[])下 dra 五变异对谓词同样必须咬(缺口3主证)。
    # 先复原真实 binding:上面的缺键变异仍在 monkeypatch 内,_g6_flip_binding
    # 基于 _binding() 构造,不复原会缺键。
    _patch_binding(monkeypatch, dict(real))
    for mutation in (1, 0, None, "true"):
        leg = _g6_flip_binding()
        leg["device_run_allowed"] = mutation
        with pytest.raises(AssertionError, match="严格 bool"):
            _assert_backfill_dra_stage_consistent(leg)
    leg = _g6_flip_binding()
    del leg["device_run_allowed"]
    with pytest.raises(AssertionError, match="缺键"):
        _assert_backfill_dra_stage_consistent(leg)
    # bound=1/0 既存弱点:== 空判放行,严格类型守卫必须咬。
    for mutation in (1, 0):
        leg = dict(real)
        leg["bound"] = mutation
        leg["bound_blockers"] = []
        leg["device_run_allowed"] = False
        with pytest.raises(AssertionError, match="严格 bool"):
            _assert_backfill_dra_stage_consistent(leg)
    # 正控:真实 binding 复原后锁与谓词 GREEN。
    _patch_binding(monkeypatch, dict(real))
    test_backfill_binding_bound_and_dra_are_strict_bools()
    _assert_backfill_dra_stage_consistent(_binding())


# 四 JSON 加载路径专属重复键负例(照 test_binding_loader_rejects_duplicate_keys
# 型):每路径构造含重复键的 JSON 喂该路径真实加载函数,重复键名取路径文件名
# 本身,使 _no_duplicate_keys 症状句自带路径标识。monkeypatch 内存态/临时目录,
# evidence 实物零字节改动。

def test_package_manifest_loader_rejects_duplicate_keys(monkeypatch, tmp_path):
    # 路径:test_real_package_objects_match_pins 尾部 package-manifest.json
    # 加载(原 :279)。前置 sha/尺寸/嵌入判等全部用临时伪造件程序化满足,
    # 使执行真实抵达 manifest json.loads 行并被重复键 hook 拒判。
    import sys
    mod = sys.modules[__name__]
    prefix = PACKAGE_PINS["kernel_prefix"]
    img = (b"\x00" * 0xa68 + b"Y35AXNU1" + bytes.fromhex(prefix)
           + b"\x00" * 8)
    kernel = b"fake-kernel-bytes"
    args = (b"\x00" * 0x6c + ARGS_STRING
            + b"\x00" * (384 - 0x6c - len(ARGS_STRING)))
    dup_manifest = ('{"package-manifest.json": 1, '
                    '"package-manifest.json": 2}')
    files = {
        "boot3.img": img,
        "kernel.macho": kernel,
        "boot-args.bin": args,
        "package-manifest.json": dup_manifest.encode("utf-8"),
        "package-provenance.json": b"{}",
        "native-kernel-artifact.json": b"{}",
        "native-build-provenance.json": b"{}",
    }
    for name, raw in files.items():
        (tmp_path / name).write_bytes(raw)
    fake_pins = {
        "img_sha": hashlib.sha256(img).hexdigest(),
        "kernel_sha": hashlib.sha256(kernel).hexdigest(),
        "boot_args_sha256": hashlib.sha256(args).hexdigest(),
        "package_manifest_sha256":
            hashlib.sha256(files["package-manifest.json"]).hexdigest(),
        "package_provenance_sha256": hashlib.sha256(b"{}").hexdigest(),
        "kernel_artifact_sha256": hashlib.sha256(b"{}").hexdigest(),
        "build_provenance_sha256": hashlib.sha256(b"{}").hexdigest(),
        "img_size": len(img),
        "kernel_size": len(kernel),
        "kernel_prefix": prefix,
    }
    monkeypatch.setattr(mod, "UNPACKED", tmp_path)
    monkeypatch.setattr(mod, "PACKAGE_PINS", fake_pins)
    with pytest.raises(ValueError, match="重复键.*package-manifest.json"):
        mod.test_real_package_objects_match_pins()


def test_package_provenance_loader_rejects_duplicate_keys(monkeypatch, tmp_path):
    # 路径:test_real_package_cross_identity 首个加载(原 :291)。
    # provenance 是该测试读的第一个包文件,重复键即刻被 hook 拒判。
    import sys
    mod = sys.modules[__name__]
    (tmp_path / "package-provenance.json").write_text(
        '{"package-provenance.json": 1, "package-provenance.json": 2}',
        encoding="utf-8")
    monkeypatch.setattr(mod, "UNPACKED", tmp_path)
    with pytest.raises(ValueError, match="重复键.*package-provenance.json"):
        mod.test_real_package_cross_identity()


def test_native_kernel_artifact_loader_rejects_duplicate_keys(
        monkeypatch, tmp_path):
    # 路径:test_real_package_cross_identity 第二加载(原 :299)。
    # 先以真实 binding 钉值程序化构造合法 provenance 使 api 五项判等通过,
    # 执行真实抵达 nka json.loads 行并被重复键 hook 拒判。
    import sys
    mod = sys.modules[__name__]
    b = _binding()
    prov = {"native_kernel_artifact_api": {
        "id": b["native_artifact_id"],
        "digest": b["native_artifact_digest"],
        "run_id": b["native_run_id"],
        "head_sha": b["native_head_sha"],
        "manifest_sha256": b["experiment_manifest_sha256"],
    }}
    (tmp_path / "package-provenance.json").write_text(
        json.dumps(prov), encoding="utf-8")
    (tmp_path / "native-kernel-artifact.json").write_text(
        '{"native-kernel-artifact.json": 1, '
        '"native-kernel-artifact.json": 2}', encoding="utf-8")
    monkeypatch.setattr(mod, "UNPACKED", tmp_path)
    with pytest.raises(ValueError,
                       match="重复键.*native-kernel-artifact.json"):
        mod.test_real_package_cross_identity()


def test_head_blob_binding_loader_rejects_duplicate_keys(monkeypatch):
    # 路径:test_binding_manifest_count_pair_stays_green 的 head-blob
    # 加载(原 :320,git show HEAD:exp30b-binding)。workflow blob 供真字节
    # 使清单判等先行通过,exp30b-binding blob 换重复键字节,真实抵达
    # json.loads(_head_blob(...)) 行并被 hook 拒判。
    import sys
    mod = sys.modules[__name__]
    real_head_blob = mod._head_blob
    wf = real_head_blob(".github/workflows/unixnu-validation.yml")
    assert wf is not None
    dup = b'{"exp30b-binding.json": 1, "exp30b-binding.json": 2}'

    def fake_head_blob(rel):
        if rel.endswith("exp30b-binding.json"):
            return dup
        return wf

    monkeypatch.setattr(mod, "_head_blob", fake_head_blob)
    with pytest.raises(ValueError, match="重复键.*exp30b-binding.json"):
        mod.test_binding_manifest_count_pair_stays_green()


# --- exp41 reanchor note: the exp40 mother's notes.g8_registration oracle
# has no counterpart key in the exp41 draft binding (the G8 window has not
# opened yet, P5). The G8-window stage semantics stay locked above by the
# predicate matrix and the conditional-lock family; when the G8
# registration batch lands, its note oracle must be added in that batch.
