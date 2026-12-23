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

Boot-entry refusal gates landed in the entry batch (2026-12-13):
exp40_boot.py/exp40_capture.py are derived from the 30b template pins
(36579e88/fcd53c07) and pinned in binding entry_scripts; the synthetic-blob
refusal lock against the real boot_args_sha256 pin below lives in
tests/test_y35a_exp40_boot_capture.py, not in this file.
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
    # equal the emptiness of bound_blockers. The G3 batch retired the
    # three CI blockers; decoder/entry/run-plan/LINKED blockers have since
    # retired with their landing batches, only the READY blocker remains.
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
        assert len(b["bound_blockers"]) == 1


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
        "evidence/device-runs/Y35A-EXP-20261210-30B/exp30b-binding.json"),
        object_pairs_hook=_no_duplicate_keys)
    assert b["probe_gate"]["validation_pytest_manifest_files"] == len(files), (
        len(files), b["probe_gate"]["validation_pytest_manifest_files"])


# --- G7 run-plan landing segment (append anchor: end of
# tests/test_y35a_exp40_binding_backfill.py, after
# test_binding_manifest_count_pair_stays_green; in the append form ROOT,
# BINDING, _binding and the four imports above already exist in the host
# file and are not duplicated) -------------------------------------------

RUN_PLAN_REL = "evidence/run-plans/Y35A-EXP-20261212-40-run-plan.md"
CRITERIA_REL = ("evidence/device-runs/Y35A-EXP-20261212-40/criteria/"
                "m0-m6-criteria.md")
COMPARE_REL = ("evidence/device-runs/Y35A-EXP-20261212-40/criteria/"
               "exp40-compare-plan.md")
CRITERIA_DIR_REL = "evidence/device-runs/Y35A-EXP-20261212-40/criteria"

# Five-file sha pin table, transcribed from CRITERIA-REPIN-LIST.md
# (round-exp40-g7-landing-prep-20261213-0130), fresh shasum-verified against
# the in-repo physical files at draft time.
CRITERIA_PINS = {
    "m0-m6-criteria.md":
        "ef1db696ee6015ae3039e344e2aeefb0e83864eb02ffa3017c73f2deca3af423",
    "exp40-compare-plan.md":
        "7bc2fce0f85c0bd44ee1e4c57190530d4aa367e318792a5007c56a8fb7ff26bc",
    "RULING-V2.md":
        "2bfdb0835071ca14431ef05e2fcaadee35838063f692b675972c621b33dbc78b",
    "measured-facts.json":
        "7bcb0d66834f72054c7ccb347cdfa41741ebeba631b5a7be0ec44cf0142d3e12",
    "cpio-facts.json":
        "1a518fae51217770756648af87406f7c7270dcff833d374b4cf9c92c9f56363c",
}

# Verbatim region boundary markers, read from the run-plan draft itself
# (line 91 / line 211 of the 303-line, 55098 B landed copy); each
# marker occurs exactly once. Never guess these strings.
VERBATIM_BEGIN = "<criteria-verbatim-begin>"
VERBATIM_END = "<criteria-verbatim-end>"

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


def test_criteria_five_file_sha_pins():
    d = ROOT / CRITERIA_DIR_REL
    for name, want in CRITERIA_PINS.items():
        f = d / name
        assert f.is_file(), ("criteria 钉表件缺失: " + name)
        actual = _sha256_file(f)
        assert actual == want, (
            "criteria 钉表判等失败: " + name + " 实算 " + actual
            + " != 钉表 " + want)


def test_run_plan_verbatim_contains_criteria_full_text():
    rp = (ROOT / RUN_PLAN_REL).read_text(encoding="utf-8")
    assert rp.count(VERBATIM_BEGIN) == 1 and rp.count(VERBATIM_END) == 1, (
        "判据 verbatim 边界标记缺失或不唯一:程序化切片无法定位")
    i = rp.index(VERBATIM_BEGIN)
    j = rp.index(VERBATIM_END)
    assert i < j, "判据 verbatim 边界标记顺序颠倒"
    region = rp[i + len(VERBATIM_BEGIN):j]
    criteria = (ROOT / CRITERIA_REL).read_text(encoding="utf-8")
    assert criteria in region, (
        "判据 verbatim 区未全文包含 m0-m6-criteria.md:预注册逐字收录被破坏")
    # stronger face: the region is exactly the criteria text plus the
    # framing newlines, so no silent edits hide around the inclusion
    assert region.strip("\n") == criteria.strip("\n"), (
        "判据 verbatim 区与 m0-m6-criteria.md 全文不逐字判等:区内容被增删改")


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

# --- 持久契约锁批 A 域 1(2026-12-13 离线草案):闭包 oracle/主 binding 拒键/
# blocker 全字面/status 整串锚定/授权 null+note 钉定/整文件 sha 契约/
# run-plan dra 纪律逐字锚。全部真值常量由落库实物程序化提取,禁凭转述抄写。

# 整文件 sha 契约常量:只随注册批更新(与 binding/run-plan 注册批同笔重钉),
# 任何非注册批的字节改动都必须在此 RED。
RUN_PLAN_SHA256_PIN = (
    "b16d5c4cf28eca00334cfa9e001ab5c14aa9f4162149cba4ad50e87e2cb02afa")
BINDING_SHA256_PIN = (
    "8f267b7c2230578e5dbf80a07f167ce6b4f38a9f224d099bb36ac18b469b8869")
# 2026-12-23 12:15 CST 成对笔再补钉(M7 v52 前缀注册批连锁):
# decoder_sha256 3bbeee05->d9180443(M7_KERNEL_PREFIXES 注册实测 v52
# 内核前缀 80fe5764f6372922)改变 binding 字节,BINDING_SHA256_PIN 同笔
# 重钉为实测值 5c2f2710…;旧值 df267299… 系exp43 IRQ 上界勘正批时点真值。
# 该 3bbeee05 自 42a5ad2 起即为陈旧值(那次解码器改动未连锁重钉,
# 红 run 51211808465/51242059869 即此锁族),本批一并复原。
# RUN_PLAN_SHA256_PIN/DISASM_PINS_SHA256_PIN 不动(两文件零改动)。
# 2026-12-15 14:25 CST 成对笔再补钉(EXP30B-126-EXP43-IRQ-BOUND-001
# 修复批连锁,守护 126 批 P1): decoder_sha256 5775ba00->af8cc446
# (exp43 行7 改 DESIGN 双上界 100000 Hz/1000000 count,旧代 5000 Hz
# 分支零触碰)+decoder_note 追加修复段+hist 追加(exp42 无 hist 键,
# note 追加即登记)改变 binding 字节,BINDING_SHA256_PIN 同笔重钉为
# 实测值 4621f792…;旧值 b0f19294… 系exp40 gates C2 批时点真值;
# RUN_PLAN_SHA256_PIN/其余控制段钉全部不动(相关文件本批零改动);
# focused 71 成员零变化,exp43 用例数 +1(五子例边界锁)。
# 2026-12-15 11:40 CST 成对笔再补钉(exp40 gates C2 批连锁,
# 审计线第三件活 P2+P3): probe_gate.test_sha256 c774709e->ee13d155
# (exp40_gates 新增 StructuralReasonAnchors 四负页 stderr 理由锚
# +MatrixPages 文档串 50/57 口径勘正)+pin_rebackfill_history 第十条
# 改变 binding 字节,BINDING_SHA256_PIN 同笔重钉为实测值 b0f19294…;
# 旧值 17f5a847… 系 exp43 B2 勘正批时点真值;RUN_PLAN_SHA256_PIN/
# DISASM_PINS_SHA256_PIN 不动(两文件零改动);六处 count==71 断言不动
# (focused 71 成员零变化);本批解码器/生成器/夹具零字节改动。
# 2026-12-15 10:51 CST 成对笔再补钉(exp43 B2 勘正批连锁,
# RULING-EXP43-ROW5-REACHABILITY): decoder_sha256 87018b86->5775ba00
# (adjudicate_exp43 fails41 分支 PTH-KEXT-REQUIRED 页级特判+caller
# status 特判+EXP43_BRANCH_TOKENS 注释可达口径)+decoder_note 追加勘正段
# +hist 追加(exp42 无 hist 键,note 追加)改变 binding 字节,
# BINDING_SHA256_PIN 同笔重钉为实测值 17f5a847…;旧值 993247e4… 系
# exp43 LINKED-GATE 建件批时点真值;RUN_PLAN_SHA256_PIN/其余控制段钉全部不动
# (相关文件本批零改动);focused 71 成员零变化,用例数 +3。
# 2026-12-15 08:31 CST 成对笔再补钉(exp43 LINKED-GATE 建件批连锁):
# probe_gate count 69->71+notes.probe_gate_count_71 登记改变 binding 字节,
# BINDING_SHA256_PIN 同笔重钉为实测值 993247e4…;旧值 aa7e78e7… 系
# exp43 第七键批时点真值;RUN_PLAN_SHA256_PIN/DISASM_PINS_SHA256_PIN
# 不动(两文件零改动);六处现值断言 69->71 同笔;本批解码器零改动。
# 2026-12-15 06:58 CST 成对笔再补钉(exp43 第七键批连锁):
# decoder_sha256 9db12296->87018b86+probe_gate count 68->69+
# notes.probe_gate_count_69 登记+probe_gate test_sha256 eff8647e->c774709e
# (exp40_gates 六键断言升七键)+hist 第八条改变 binding 字节,
# BINDING_SHA256_PIN 同笔重钉为实测值 aa7e78e7…;旧值 76de7b99… 系
# 守护五十二批 P2 ronly 勘正批时点真值;RUN_PLAN_SHA256_PIN/
# DISASM_PINS_SHA256_PIN 不动(两文件零改动);六处现值断言 68->69 同笔。
# 2026-12-15 06:15 CST 成对笔再补钉(守护五十二批 P2 ronly 方向漏改勘正连锁,
# RULING-M0-7-ERRATUM 补笔):probe_pages.generator_sha256 71f7db82->c03567c9
# +expected_tsv_sha256 6e0a31f2->af231528+probe_gate.test_sha256
# c99208ca->eff8647e(exp40_gates 新增 RonlyDirectionErratumLock 两测)
# +notes.ronly_direction_erratum 登记改变 binding 字节,BINDING_SHA256_PIN
# 同笔重钉为实测值 76de7b99…;旧值 cdf0d31b… 系 CI 双红修复批时点真值;
# RUN_PLAN_SHA256_PIN/DISASM_PINS_SHA256_PIN 不动(两文件零改动);
# main_matrix_sha256sums_file_sha256 2841b41c 不动(57 bin 与主阵 SUMS
# 零字节变化);run-plan :224 同句属 BOUND 冻结件照先例零触碰。

# 2026-12-15 05:50 CST 成对笔再补钉(exp43 patch 落地批 13f0e85f 连锁):
# probe_gate count 67->68+notes.probe_gate_count_68 登记改变 binding 字节,
# BINDING_SHA256_PIN 同笔重钉为实测值 cdf0d31b…;旧值 b41e7e58… 系
# M6 盲区勘正批时点真值;RUN_PLAN_SHA256_PIN/DISASM_PINS_SHA256_PIN
# 不动(两文件零改动);六处现值断言 67->68 同笔。
# 2026-12-15 04:19 CST 成对笔再补钉(M6 盲区勘正批连锁,RULING-M6-RONLY-ERRATUM):
# decoder_sha256 f0155f3a->9db12296+probe_gate test_sha256 a5e411e2->c99208ca
# (exp40_gates 新契约 test_m6_ronly_exemption_cc1cb7_c6_5_6_7)+
# probe_pages generator_sha256 d2c11b76->71f7db82+decoder_note 追加勘正段
# +hist 第 7 条改变 binding 字节,BINDING_SHA256_PIN 同笔重钉为实测值
# b41e7e58…;旧值 41fc7083… 系 M0-7 勘正批时点真值;expected_tsv_sha256
# 6e0a31f2 不动(expected.tsv 零字节变化);main_matrix_sha256sums_file_sha256
# 2841b41c 不动(57 bin 与主阵 SUMS 零字节变化);RUN_PLAN_SHA256_PIN/
# DISASM_PINS_SHA256_PIN 不动(两文件零改动)。
# 2026-12-15 03:20 CST 成对笔再补钉(M0-7 勘正批连锁,RULING-M0-7-ERRATUM):
# decoder_sha256 b5d6dfaa->f0155f3a+probe_gate test_sha256 34940dcf->a5e411e2+
# probe_pages expected_tsv/generator 重钉+convention 32/12->33/11+decoder_note
# 追加勘正段改变 binding 字节,BINDING_SHA256_PIN 同笔重钉为实测值 41fc7083…;
# 旧值 3f5b62c6… 系 linked-gate 批时点真值,事件登记于
# binding.pin_rebackfill_history;RUN_PLAN_SHA256_PIN/DISASM_PINS_SHA256_PIN
# 不动(两文件零改动);main_matrix_sha256sums_file_sha256 2841b41c 不动
# (SUMS 文件零字节变化,57 bin 零改动)。
# 2026-12-14 12:55 CST 成对笔再补钉(exp42 linked-gate 落库批连锁):
# probe_gate count 64->66+notes.probe_gate_count_66 登记改变 binding 字节,
# BINDING_SHA256_PIN 同笔重钉为实测值 e8291931…;旧值 b5203839… 系
# 第六键 m42 勘正批时点真值;RUN_PLAN_SHA256_PIN/DISASM_PINS_SHA256_PIN
# 不动(两文件零改动)。
# 2026-12-13 18:02 CST 成对笔补钉(exp41 解码器批 6fa03ba 连锁):
# decoder_sha256/probe_gate test_sha256 重钉改变 binding 字节,本常量同笔
# 重钉为实测值;旧值 a9b7d77d… 系 P3-ERRATUM 批时点真值,事件登记于
# binding.pin_rebackfill_history;红 run 49095107396 即此锁族。
# 2026-12-14 09:00 CST 成对笔再补钉(exp42 第六键 m42 勘正批连锁):
# decoder_sha256 重钉 ef6ac809->b5d6dfaa 改变 binding 字节,
# BINDING_SHA256_PIN 同笔重钉为实测值 b5203839…;旧值 e10063a2… 系
# 第六键批时点真值,事件登记于 binding.pin_rebackfill_history;
# RUN_PLAN_SHA256_PIN/DISASM_PINS_SHA256_PIN 不动(两文件零改动)。
# 2026-12-13 21:45 CST 成对笔再补钉(exp41 P1/P8 双契约落库批连锁):
# probe_gate count 57->59+notes.probe_gate_count_59 登记改变 binding 字节,
# BINDING_SHA256_PIN 同笔重钉为实测值 383e279c…;旧值 09beae04… 系
# exp41 解码器批时点真值;RUN_PLAN_SHA256_PIN 不动(exp40 run-plan 零改动)。
# 候选 24 第二层(2026-12-13):disasm_pins 契约文件外层整文件 sha 钉(S5 同款)。
# 键集入口锁的预期表读自该文件自身,外层钉使任何未来协调改动必须显式重钉、
# 留 diff 痕;只随注册批更新。G6 复演脚本第 60 项契约引脚与本常量同值演进。
DISASM_PINS_SHA256_PIN = (
    "110f96baea82500746baba9ae4cdf70584decf61d29914677507d3f7acad444a")

# notes.linked_gate_closure 全字符串 oracle(自 binding 实读钉定,整删/改一字均 RED)
LINKED_GATE_CLOSURE = (
    'LINKED-GATE blocker closed 2026-12-13 04:30 CST by Actions run 49020933297 (head fefb9eeef64139133779f4077247c68cb388a9e7, gate sha c0d8d6acc8e8601631ebb6b699e3f70e1c53c0fdf8bfe1806bc71e4cc77bee73, 187234 B): all steps success including the stripped-pin comparison (failure-sample upload skipped as designed on success); success artifact 16637680455 digest sha256:542c7ef96cd8009808c1d8dea6b7d3226922c9ecbc3ea68d35d5910eba6adbf1 download-verified (zip shasum equals API digest, 16848912 B), SHA256SUMS 4/4 OK; linked-gate-output.txt sha256 8ee3b849657bf525be55c2bb30e5fe0f324357040e2ed15c55999a433515be11 (14437 B, equals run.log via tee 2>&1); fresh stripped reconstruction from the artifact candidate disasm equals the frozen stripped pin and the run-log verdict three-way byte-equal sha256 2f0f3e37d696736b0d8a814871e71684623024dc69df224ae6432f1c8dc4c727 (98351853 B uncompressed); candidate disasm sha256 01b699080736b9b9f1a36ee013f3e391c99291513327aa5f4d613bede00cf0cb (98351957 B) equals the mainline dialect-verify normalized archive; symtab 166261 rows sha256 dc61abce880b9e88097ac46edd39bec51715fe4e86282e6ee72cff90bd9cf97c; selftest log 2341 B byte-equal to the landed mainline selftest archive; dialect rebase acceptance per the agreed dual criterion (byte-equal except the line-2 file-format header path, plus parse_rich instruction-stream equality, 27655 funcs / 1668114 insns), 58622 re-signed the landed gate in ledger 67.105 (P7 pin 1 repinned to c0d8d6ac, a3436e39 retired) and the orchestrator registered the acceptance criteria; evidence bundle round-exp40-g5-linked-gate-rc0-20261213-0430 HASH_MANIFEST 9/9 OK; the previous blocker wording is retired here, bound stays false until the remaining blockers close with real artifacts')

# 闭包关键事实逐项判等面:让 RED 症状可读(每项必须逐字在场)
LINKED_GATE_CLOSURE_FACTS = (
    ('actions-run',
     'Actions run 49020933297'),
    ('head',
     'head fefb9eeef64139133779f4077247c68cb388a9e7'),
    ('artifact',
     'success artifact 16637680455'),
    ('digest',
     'digest sha256:542c7ef96cd8009808c1d8dea6b7d3226922c9ecbc3ea68d35d5910eba6adbf1'),
    ('zip-size',
     '16848912 B'),
    ('output',
     'linked-gate-output.txt sha256 8ee3b849657bf525be55c2bb30e5fe0f324357040e2ed15c55999a433515be11 (14437 B'),
    ('stripped',
     '2f0f3e37d696736b0d8a814871e71684623024dc69df224ae6432f1c8dc4c727 (98351853 B uncompressed)'),
    ('candidate',
     '01b699080736b9b9f1a36ee013f3e391c99291513327aa5f4d613bede00cf0cb (98351957 B)'),
    ('symtab',
     'symtab 166261 rows sha256 dc61abce880b9e88097ac46edd39bec51715fe4e86282e6ee72cff90bd9cf97c'),
    ('selftest',
     'selftest log 2341 B'),
)

# blocker 全字面数组(自 binding 实读钉定):换任意文本均 RED
BLOCKERS_PIN = []

# run_plan_status 整字符串锚(替代非锚定 search 弱锁):加前缀/改一字均 RED
RUN_PLAN_STATUS_PIN = (
    'LANDED-BOUND evidence/run-plans/Y35A-EXP-20261212-40-run-plan.md(sha256=b16d5c4cf28eca00334cfa9e001ab5c14aa9f4162149cba4ad50e87e2cb02afa;BOUND/G8-REGISTERED,dra=true(注册态,已收口)/authorization 日窗口凭证链已登记,恰一次 boot 收口立即回写 dra=false);BASELINE-ERRATUM 2026-12-13 13:16 CST 双冻结条目勘误同笔互锁重钉;POSTBOOT 2026-12-13 13:24 CST dra=false 回写同笔互锁重钉;STATUS-ERRATUM 2026-12-13 13:55 CST 两处字符串残留 dra=true 全称字面退役为缩写(JSON 键自 POSTBOOT 起恒 false,历史注册语义保留;门禁文本扫描 offender 修复,显式后继批不倒改历史 commit);RESULT-PTR+P11-ERRATUM 2026-12-13 14:09 CST 拒跑账指向与 P11 裁决范围勘误同笔互锁重钉;RESULT-QUALIFIER 2026-12-13 14:15 CST 仓库内限定语+1306 归档件同指;LINE29-ERRATUM 2026-12-13 14:22 CST 历史参照行与双白名单矛盾勘误同笔互锁重钉;NOAUTO-MASK+SUMS-ERRATUM 2026-12-13 14:52 CST 审计脚本掩码勘误+EV40 清单补齐同笔互锁重钉;COUNTER+BRANCH-ERRATUM 2026-12-13 15:07 CST 脚本实计计数器+判读四分支补齐同笔互锁重钉;P3-ERRATUM 2026-12-13 16:35 CST run-plan P3 行 boot 脚本 sha/size 按 BASELINE-ERRATUM 后实物重钉勘误(78aec0e4/33650 B 系 G8 时点值,93a376e 后实物 10e7799c/34681 B,binding entry_scripts 当时已钉对,仅 P3 行漏勘)同笔互锁重钉')

# 授权口径钉定:authorization 恒 null,note 全字符串判等
AUTHORIZATION_NOTE_PIN = (
    'G8 日窗口登记(2026-12-13):授权凭据两层=用户 standing approval(2026-12-10 09:47 永久批准+2026-12-13 08:37/11:47/12:11 设备线指令)+主线日窗口授权函+核验方确认件 fffbb91f/附录 A 2c5db095;当日候选队列上限 100,一日一函;每候选恰一次 boot,boot 收口立即 device_run_allowed=false 回写(authorization 记录保留);失败即下一候选,禁同候选自动重试;机械门禁与 Forbidden 全保留')

# dra 纪律逐字锚(自 run-plan 落库件实读钉定,行号为 305 行落库件实测行,G8 措辞注册批后)。
# G6 翻转白名单=bound/bound_blockers/notes.bound 恰三键;
# device_run_allowed 永不在白名单内,恒 False 独立于 bound 态。
RUN_PLAN_STATUS_LINE_PIN = (  # 行 3
    '状态:BOUND/G8-REGISTERED+BASELINE-ERRATUM+POSTBOOT(POSTBOOT-WRITEBACK 2026-12-13 13:24 CST:恰一次 boot 已执行并收口(boot OKAY wall=2026-12-13T05:20:26Z,capture attempt 1 取页,候选页 sha256=76649042c6a32a36540f1ec28e24bef4c8a483ee6ffa89a8e8670550ed56453c,decode rc=0,判读 M1-REGISTER-HANG(0xC5=3 且 0xC6==0,挂在 hfs_sysctl_register 调用内);device_run_allowed=false 立即回写,authorization 日窗口记录保留;本候选恰一次合同已消费,禁同候选重试;预注册下一步=只对 hfs_sysctl_register 加细粒度游标或离线审其分配/锁路径,新候选+新计划才可重开))历史原文:状态:BOUND/G8-REGISTERED+BASELINE-ERRATUM(2026-12-13 13:16 CST 仪器勘误 2026-12-13 13:16 CST:exp40 首跑 pre-boot guard 拒跑(boot_sent 未置位,恰一次合同未消费);设备当前页 sha256=7a2184ea3a11556d8c6b953a43b0cef31bac3df38d8de5f276fd60929e49ca8f 与冻结 exp30B 候选页逐字节判等(双次只读 staging 探针一致,本线最后一次真实 boot=exp30B 2026-12-12 16:45 CST LOG 8206,exp31 为 2026-12-10 更早线,其页从未在本设备落驻);baseline_allowed 勘误为双冻结条目(exp31 页+exp30B 页),guard 改白名单成员判定,任何白名单外页仍拒跑,防外来启动语义不变;恰一次合同未消费,本勘误批后按 :273 重开首跑)历史原文:状态:BOUND/G8-REGISTERED(2026-12-13 12:54 CST G8 注册批落库:日窗口授权凭证链登记(用户 standing approval 2026-12-10/08:37/11:47/12:11+主线日窗口函 951ed0b65b173249ed8015082d8dadbbd377eaac9b806ee57db805e64a1f2c42/5138 B+核验方 fffbb91f/3866 B+附录 A 2c5db095/1509 B,当日候选队列上限 100,一日一函);同笔三写 device_run_allowed=true+authorization 非 null+两入口 AUTH_GATE_HUNK 纯插入(post-hunk boot 78aec0e4/33650 B+capture 620c88c9/22441 B),受影响契约引脚同笔重钉;恰一次 boot 合同不变,boot 收口立即步骤 4 回写 device_run_allowed=false,authorization 记录保留;失败即下一候选禁同候选重试;G0-e 仍由唯一入口在三写后 boot 前 fresh 执行;本行不内嵌 binding sha,单向互锁不变;历史 G6/DRAFT/UNBOUND 记录依下文原样保留)历史原文:状态:BOUND(2026-12-13 10:19 CST G6 翻转批落库:三方 READY 齐——编排终轮签核函 FINAL-signoff-device-line-20261213-0822.md sha256=7cd3c6ddb2a9d6b4bdfdfba606b41eb7188438bf05fe6c420876a9ea65a13a55/2450 B(归档 round-exp40-orchestrator-final-signoff-20261213-0833 SHA256SUMS 22/22 OK;条件式 READY 合同语义裁决+时序独立实证支持,LOG 29294a4)+58622 全量 READY 含 G8 措辞批(67.133-part1.md sha256=bef292cab989ad2d6f5aacf1be9236b45f5ff0ea6042aeba62f6a1f0aaadd3ef/3524 B 本地归档,全量台账 67.133 终值 3d92194e 前缀锚/725659 B 对方通报;两裁收讫登记+排批确认 67.143,台账前缀锚 abad1b8e/764030 B 判等)+17415 条件式 READY 函 conditional-ready-20261213-0947.md sha256=23f259c1e5c8ac1df004cd0ae5181477d355104a8b59cd21bf30c235ef89790e/3643 B/31 行(四条件齐:冻结对象 a3a7344 面现在签+落库后当轮冻结复核承诺绑定 commit/parent/tree/blob 七项判据+ADJUDICATION 回退预注册+函面明示不构成设备授权;编排独立核验 11/11 PASS);G0-e 死锁两行勘误(:270/:281)同批落地;binding 四叶键 diff(三核心键+run_plan_status 互锁重钉),device_run_allowed=false/authorization=null 零触碰;本行不内嵌 binding sha(binding.run_plan_status 内嵌本文件 sha,单向互锁,双向互嵌=循环依赖);恰一次 boot 合同不变,boot 收口立即回写 device_run_allowed=false;历史 DRAFT/UNBOUND 记录依下文原样保留)历史原文:状态:DRAFT/UNBOUND(2026-12-12 23:45 CST 离线备产,2026-12-13 01:35 CST 落库备产副本按陈旧项更新表手术,原草案冻结零写入;device_run_allowed=false,bound=false。升 BOUND 归主线 G6 三方 READY+binding 复演全 MATCH+负控制恰 1 FAIL 后按恰三键 diff 执行,本件不自行升格;RULING-V2 明文「本裁决不单独构成设备授权」)。')
RUN_PLAN_AUTH_LINE_PIN = (  # 行 31
    '- 授权: G8 日窗口授权已登记(binding authorization 非 null+authorization_note;2026-12-13 12:54 CST 注册批)。凭据两层:用户 standing approval(2026-12-10 09:47 永久批准+2026-12-13 08:37/11:47/12:11 设备线指令)+主线日窗口授权函 951ed0b65b173249ed8015082d8dadbbd377eaac9b806ee57db805e64a1f2c42/5138 B+核验方确认件 fffbb91f/3866 B+附录 A 2c5db095/1509 B;当日候选队列上限 100,一日一函,每候选独立 run-plan 短表+sha 钉+G0;device_run_allowed=false 期间禁止任何真机操作;历史授权行原文:exp40 尚无独立授权登记(binding authorization=null+authorization_note);30B standing approval 只覆盖该实验自身;exp40 上机须编排方按 BOUND run-plan+全门禁链另行确认;device_run_allowed=false 期间禁止任何真机操作')
RUN_PLAN_DRA_PREMISE_PIN = (  # 行 268
    '授权前提:G8 日窗口授权已登记(2026-12-13 12:54 CST 注册批,binding authorization 非 null;凭据链=用户 standing approval+主线日窗口函+核验方确认件,见 :31);device_run_allowed=false 期间禁止任何真机操作,窗口态 dra=true 仅在注册批三写后至恰一次 boot 收口回写前存在;历史原文:授权前提:exp40 无独立 standing approval(binding authorization_note),上机须编排方按 BOUND run-plan+全门禁链另行确认;device_run_allowed=false 期间(G1..G7 全程)禁止任何真机操作。本草案态(DRAFT/UNBOUND)下本节全部条目为预注册文本,零执行。')
RUN_PLAN_DRA_WRITEBACK_PIN = (  # 行 283
    '4. 立即 device_run_allowed=false 写回 STATE.md(恰一次 boot 后无论成败;失败无重试,新候选+新计划才可重开)。运行契约解码器: `python3 -I scripts/y35a/decode_y35a_page.py <exp31页> <exp40页> --expect-kernel-prefix 6e4dc340cd2e8f48`(baseline=exp-31 页 526471c4,candidate=新页,输出 exp40-decode.txt 记录退出码;命令模板 binding decode_command_template 同文)。旗标纪律(N4 继承写死):本命令不带 `--reserved-slots`,缺省不传旗标是唯一默认入口(exp40 页代保留集 (0xC0,) 由页代映射自动生效);空串/空白/畸形列表一律参数层 rc1 拒判,任何以空串关闭保留槽检查的写法禁止进入脚本与文档。身份四验(sha 对 binding/prefix 判等/header Y35ACIN2/69632 B)→统一解码器+独立 struct 重算关键槽判等(不等即停查仪器)→按判读分支表(compare-plan §2 逐字收录于上)定位→M0 任一失败=INCONCLUSIVE 仪器缺陷,不上第二枪。写 RESULT.md 与 SHA256SUMS,交独立只读裁决,ADJUDICATION+LEARN 后才设计下一枚。历史 exp29/30/30b/31 页与解码输出不可变。')
RUN_PLAN_DRA_RETRY_PIN = (  # 行 285
    '最长等待/次数/重试(汇总,全部继承 binding entry_scripts.template_pins.note 设备协议常量):boot watchdog 27 s;capture fastboot 等待 180 s;upload 最多 3 次、间隔 10 s、每次 69632 B;usb_watch 240 s;boot 次数=1(恰一次合同);重试规则=禁(boot 自动重试禁止,失败无重试,失败后唯一动作=立即 device_run_allowed=false+离线 ADJUDICATION)。')
G6_FLIP_WHITELIST_PIN = '恰三键 diff(bound/bound_blockers/notes.bound,照 30B 先例)'


def test_linked_gate_closure_oracle():
    b = _binding()
    closure = b["notes"].get("linked_gate_closure")
    assert closure == LINKED_GATE_CLOSURE, (
        "notes.linked_gate_closure 与钉定全文不判等:闭包 oracle 被整删或改写")
    for label, fact in LINKED_GATE_CLOSURE_FACTS:
        assert fact in closure, (
            "闭包关键事实缺失或改写: " + label + " -> " + fact)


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
            "authorization 必须保持 null:exp40 尚无独立授权登记,伪造字符串在此 RED")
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


def test_disasm_pins_contract_file_sha256_pinned():
    actual = _sha256_file(ROOT / "tests/test_y35a_disasm_pins_exp40.py")
    assert actual == DISASM_PINS_SHA256_PIN, (
        "disasm_pins 契约整文件 sha 偏离外层钉(候选24第二层,只随注册批"
        "显式重钉):实算 " + actual)


def test_run_plan_dra_discipline_verbatim():
    rp = (ROOT / RUN_PLAN_REL).read_text(encoding="utf-8")
    for label, pin in (
            ("状态行恰三键条款", RUN_PLAN_STATUS_LINE_PIN),
            ("Identity 授权行", RUN_PLAN_AUTH_LINE_PIN),
            ("Device operations 授权前提", RUN_PLAN_DRA_PREMISE_PIN),
            ("恰一次 boot 后立即回写 false", RUN_PLAN_DRA_WRITEBACK_PIN),
            ("失败重试纪律", RUN_PLAN_DRA_RETRY_PIN)):
        assert rp.count(pin) == 1, (
            "run-plan dra 纪律句被删改或不唯一: " + label)
    assert rp.count(G6_FLIP_WHITELIST_PIN) == 1, (
        "恰三键翻转白名单条款被改写:白名单只许 bound/bound_blockers/notes.bound,"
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


# --- 批 B 注册批(2026-12-13 run-plan 回填注册批)新增锁:
# probe_gate_count_52 note 全字符串 oracle + 第 15 项控制段独立冻结锁。
# 三常量(RUN_PLAN_SHA256_PIN/BINDING_SHA256_PIN/RUN_PLAN_STATUS_PIN)已随本
# 注册批重钉为改后实测值;批 A 其余锁与 DISASM_PINS_SHA256_PIN 零触碰。

# notes.probe_gate_count_52 全字符串 oracle(自改后 binding 实读钉定,
# 整删/改一字均 RED;文风照 probe_gate_count_51 成对笔登记)
PROBE_GATE_COUNT_52_NOTE = (
    '2026-12-13 04:53 CST 成对笔登记(P3 覆盖强度批 28cc5e7 同笔落库, 2026-12-13 04:53:57 +08:00): probe_gate.validation_pytest_manifest_files 51->52, 配对对象是同笔 workflow focused 清单新增一行 tests/test_y35a_exp40_gates_p3_coverage.py(exp40 gates P3 覆盖强度伴生契约, 7 用例, import 复用真实 CLI 基建, 母本 gates 零触碰)+test_y35a_workflow_path_coverage.py GATE_INPUTS 伴生输入接线同笔; 照 28cc5e7 成对笔实测, focused 清单行数/exp30b-binding 与 exp40-binding 双侧 count 同值 52, 其余键零改动;本键为批 B 注册批补登记, 成对笔当时未落 notes。')


def test_probe_gate_count_52_note_oracle():
    b = _binding()
    note = b["notes"].get("probe_gate_count_52")
    assert note == PROBE_GATE_COUNT_52_NOTE, (
        "notes.probe_gate_count_52 与钉定全文不判等:成对笔登记被整删或改写")
    assert "51->52" in note and "28cc5e7" in note, (
        "probe_gate_count_52 成对笔关键事实缺失:51->52/28cc5e7")
    # 现值断言随成对批显式重钉(批 B 先例):count_52 note 是历史登记,
    # 全文锁不变;现值由最新成对笔(exp41-binding notes.count_pair)承载,
    # 57->59 归 exp41 P1/P8 双契约落库批(2026-12-13 21:45 CST 成对笔)。
    assert b["probe_gate"]["validation_pytest_manifest_files"] == 72, (
        "probe_gate.validation_pytest_manifest_files 偏离 71:与最新成对笔登记值失配")


# notes.probe_gate_count_53 全字符串 oracle(exp41 SOURCE 批成对同笔落库,
# 自改后 binding 实读钉定,整删/改一字均 RED;文风照 probe_gate_count_52)
PROBE_GATE_COUNT_53_NOTE = (
    '2026-12-13 15:40 CST 成对笔登记(exp41 SOURCE 批同笔落库): probe_gate.validation_pytest_manifest_files 52->53, 配对对象是同笔 workflow focused 清单新增一行 tests/test_y35a_exp41_variant_contract.py(exp41 sysctl register probe 变体契约, 四类 27 用例, 派生自 exp40 变体契约蓝本); 照 28cc5e7/probe_gate_count_52 成对笔先例, focused 清单行数/exp30b-binding 与 exp40-binding 双侧 count 同值 53, 其余键零改动。')


def test_probe_gate_count_53_note_oracle():
    b = _binding()
    note = b["notes"].get("probe_gate_count_53")
    assert note == PROBE_GATE_COUNT_53_NOTE, (
        "notes.probe_gate_count_53 与钉定全文不判等:成对笔登记被整删或改写")
    assert "52->53" in note and "exp41" in note, (
        "probe_gate_count_53 成对笔关键事实缺失:52->53/exp41")
    assert b["probe_gate"]["validation_pytest_manifest_files"] == 72, (
        "probe_gate.validation_pytest_manifest_files 偏离 71:与 note 登记值失配")


# notes.probe_gate_count_54 全字符串 oracle(storage P2 接线批成对同笔落库,
# 自改后 binding 实读钉定,整删/改一字均 RED;文风照 probe_gate_count_53)
PROBE_GATE_COUNT_54_NOTE = (
    '2026-12-13 18:55 CST 成对笔登记(storage P2 接线批同笔落库): probe_gate.validation_pytest_manifest_files 53->54, 配对对象是同笔 workflow focused 清单新增一行 tests/test_y35a_exp41_gates.py(exp41 sysctl register probe 判读门契约, 33 用例, DESIGN 预注册判读表逐行锁, 6fa03ba 落库时未接线 focused 清单, 本批补接)+test_y35a_workflow_path_coverage.py GATE_INPUTS 伴生输入接线同笔; 照 28cc5e7/probe_gate_count_52 成对笔先例, focused 清单行数/exp30b-binding 与 exp40-binding 双侧 count 同值 54, 其余键零改动。')


def test_probe_gate_count_54_note_oracle():
    b = _binding()
    note = b["notes"].get("probe_gate_count_54")
    assert note == PROBE_GATE_COUNT_54_NOTE, (
        "notes.probe_gate_count_54 与钉定全文不判等:成对笔登记被整删或改写")
    assert "53->54" in note and "exp41_gates" in note, (
        "probe_gate_count_54 成对笔关键事实缺失:53->54/exp41_gates")
    assert b["probe_gate"]["validation_pytest_manifest_files"] == 72, (
        "probe_gate.validation_pytest_manifest_files 偏离 71:与 note 登记值失配")


# notes.probe_gate_count_55 全字符串 oracle(C5=3 前置闸修复批成对同笔落库,
# 自改后 binding 实读钉定,整删/改一字均 RED;文风照 probe_gate_count_54)
PROBE_GATE_COUNT_55_NOTE = (
    '2026-12-13 19:55 CST 成对笔登记(C5=3 前置闸修复批同笔落库): probe_gate.validation_pytest_manifest_files 54->55, 配对对象是同笔 workflow focused 清单新增一行 tests/test_y35a_exp41_c5_illegal_rc3.py(c5==3 非法现场 rc3 回归锁, 六用例=交付五用例+范围锁一例, exp40 M0/M6 完备性先于 SR-* 阶梯, DESIGN :69 前置条款)+test_y35a_workflow_path_coverage.py GATE_INPUTS 伴生输入接线同笔+解码器七行前置闸(decode_y35a_page.py :557 阶梯入口, 核验方交付 patch sha256=f7b4e0d48255b81c92e4884ae210468245ae6137a65b38ff235f1b926385cb3e/797 B 主线沙盒红绿复演原件 4F1P/补丁 5P 后采纳); 照 28cc5e7/probe_gate_count_52 成对笔先例, focused 清单行数/exp30b-binding 与 exp40-binding 双侧 count 同值 55, 其余键零改动(decoder_sha256 双侧重钉与 pin_rebackfill_history 登记属同批解码器连锁, 非 count 配对对象)。')


def test_probe_gate_count_55_note_oracle():
    b = _binding()
    note = b["notes"].get("probe_gate_count_55")
    assert note == PROBE_GATE_COUNT_55_NOTE, (
        "notes.probe_gate_count_55 与钉定全文不判等:成对笔登记被整删或改写")
    assert "54->55" in note and "c5_illegal_rc3" in note, (
        "probe_gate_count_55 成对笔关键事实缺失:54->55/c5_illegal_rc3")
    assert b["probe_gate"]["validation_pytest_manifest_files"] == 72, (
        "probe_gate.validation_pytest_manifest_files 偏离 71:与 note 登记值失配")


# notes.probe_gate_count_56 全字符串 oracle(exp41 probe 矩阵集成批成对同笔落库,
# 自改后 binding 实读钉定,整删/改一字均 RED;文风照 probe_gate_count_55)
PROBE_GATE_COUNT_56_NOTE = (
    '2026-12-13 20:18 CST 成对笔登记(exp41 probe 矩阵集成批同笔落库): probe_gate.validation_pytest_manifest_files 55->56, 配对对象是同笔 workflow focused 清单新增一行 tests/test_y35a_exp41_probe_contract.py(exp41 PROBE-GATE 31 页矩阵契约, staging 草案落库重钉: PAGES=tests/fixtures/exp41-probe-pages, GEN=页阵目录内 gen_probe_pages_exp41.py, REPO=__file__.parents[1], 新增 31 页 git-tracked 锁照 exp40 test_all_57_bins_are_git_tracked 先例, GREEN 39 passed/124 subtests, RED 锚 EXP41_DECODER=修前副本 58 failed/17 passed 行为红无 ImportError)+tests/fixtures/exp41-probe-pages/ 36 件落仓(31 bin+expected.tsv+probe-matrix.json+probe-matrix.tsv+SHA256SUMS+README.md+gen, SUMS 逐件判等零 FAIL, 与 staging 逐字节相等)+.gitignore 白名单 !tests/fixtures/exp41-probe-pages/*.bin(exp40 57 页被吞根因修复同型)+test_y35a_workflow_path_coverage.py GATE_INPUTS 伴生五输入接线同笔+y35a-ci-package.yml 两事件 paths 各增契约行与 fixtures 目录 glob; 照 28cc5e7/probe_gate_count_52 与 5899347/probe_gate_count_55 成对笔先例, focused 清单行数/exp30b-binding 与 exp40-binding 双侧 count 同值 56, 本批解码器零改动, decoder_sha256 双侧不动, 其余键零改动。')


def test_probe_gate_count_56_note_oracle():
    b = _binding()
    note = b["notes"].get("probe_gate_count_56")
    assert note == PROBE_GATE_COUNT_56_NOTE, (
        "notes.probe_gate_count_56 与钉定全文不判等:成对笔登记被整删或改写")
    assert "55->56" in note and "exp41_probe_contract" in note, (
        "probe_gate_count_56 成对笔关键事实缺失:55->56/exp41_probe_contract")
    assert b["probe_gate"]["validation_pytest_manifest_files"] == 72, (
        "probe_gate.validation_pytest_manifest_files 偏离 71:与 note 登记值失配")


# notes.probe_gate_count_57 全字符串 oracle(exp41 linked-gate 落库批成对同笔落库,
# 自改后 binding 实读钉定,整删/改一字均 RED;文风照 probe_gate_count_56)
PROBE_GATE_COUNT_57_NOTE = (
    '2026-12-13 20:32 CST 成对笔登记(exp41 linked-gate 落库批同笔): probe_gate.validation_pytest_manifest_files 56->57, 配对对象是同笔 workflow focused 清单新增一行 tests/test_y35a_linked_gate_exp41_workflow.py(exp41 LINKED-GATE 正式 Actions workflow 契约锁, 照 exp40 workflow 契约十用例派生: 双 macho artifact API digest 判等 49086810539/48967280079 +五钉布置+strip 第二行规则+EXP41_WORKTREE 锚+offline-only binding+failure-sample, 10 passed/7 subtests 实测)+test_y35a_workflow_path_coverage.py GATE_INPUTS 伴生两输入接线同笔+y35a-ci-package.yml 两事件 paths 各增 exp41 workflow 行/gate 目录 glob/契约行; 照 28cc5e7/probe_gate_count_52 与 4f86737/probe_gate_count_56 成对笔先例, focused 清单行数/exp30b-binding 与 exp40-binding 双侧 count 同值 57, 本批解码器零改动, decoder_sha256 双侧不动, 其余键零改动。normalize 等值契约(exp40 5131 行先例)列后续批挂账, 非静默降标。')


def test_probe_gate_count_57_note_oracle():
    b = _binding()
    note = b["notes"].get("probe_gate_count_57")
    assert note == PROBE_GATE_COUNT_57_NOTE, (
        "notes.probe_gate_count_57 与钉定全文不判等:成对笔登记被整删或改写")
    assert "56->57" in note and "exp41_workflow" in note, (
        "probe_gate_count_57 成对笔关键事实缺失:56->57/exp41_workflow")
    assert b["probe_gate"]["validation_pytest_manifest_files"] == 72, (
        "probe_gate.validation_pytest_manifest_files 偏离 71:与 note 登记值失配")


# 第 15 项控制段独立冻结锁:run-plan 三段各一段 sha256 常量(程序化提取自
# 改后 305 行落库件,行区间含首尾行,段文本=区间行以 \n 连接、无尾换行)。
# 与整文件 sha 契约锁互补:任何一段漂移在此给出可读定位(哪一段 RED),
# 整文件锁同时兜底段外漂移。段边界以改后文件实读为准,行号不变前提:
#   段1 :34-58  控制变量冻结+偏差处置(V1..V4)
#   段2 :242    Rulings 5 恰一次合同行(恰一行)
#   段3 :266-288 Device operations+Forbidden(G8 注册步两行插入后)
RUN_PLAN_CONTROL_SEGMENTS = (
    ("控制变量冻结+偏差处置", 34, 58,
     '2e60e7dd2b4ce640029936f1b2526f9526b46db1c1b44a4abc5af88cef370e0c'),
    ("Rulings 5 恰一次合同行", 242, 242,
     'dd5946eeddb5e14b4473966dc8cb5c9f67a5b89a505105a191832e3d0d6e984c'),
    ("Device operations+Forbidden", 266, 288,
     '6e8226a09ddf40b07d82ba7bdf917acc8e0271393dc0bf85f9748c34ccf700d6'),
)


def test_run_plan_control_segments_frozen():
    rp_lines = (ROOT / RUN_PLAN_REL).read_text(encoding="utf-8").split("\n")
    assert len(rp_lines) == 305, (
        "run-plan 行数偏离 305:控制段行号锚失效,先核对行面漂移: 实读 "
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


# --- G8 注册批(2026-12-13 落库)新增锁:notes.g8_registration 全字符串 oracle。
# 本批 binding diff=dra/authorization/authorization_note/entry_scripts 两键/
# run_plan_status/notes.g8_registration;G6 恰三键白名单不适用 G8 注册批
# (G8 三写合同 run-plan :270 为据)。整删/改一字均 RED。
G8_REGISTRATION_NOTE = (
    'G8 注册批登记(2026-12-13 12:54 CST 落库):G0-a..d 物料门禁 16/16 fresh MATCH+主线日窗口授权函 951ed0b6+核验方确认件 fffbb91f/附录 A 2c5db095 收讫后,同笔三写:dra=true+authorization 登记日窗口凭证链(见 authorization 键)+两入口 verify_bound 增 AUTH_GATE_HUNK(authorization 非 null 检查,dra 门后纯插入,post-hunk boot 78aec0e4/33650 B+capture 620c88c9/22441 B 三方判等);同笔重钉全部受影响契约引脚(TF DRAFT 两常数+15 夹具显式 auth+三新 AUTH_GATE 锁;backfill 整文件双 PIN+status 整串+授权 note+四行面 PIN+控制段3 sha;run-plan :3/:31/:268/:270/P3/P4/P8/P12b 行内改写保持 305 行);复演 G8 派生版 16c6839c 第 63 项阶段化(母本 dfa26cab 与 cb02a71f 冻结零触碰);30B 残锁 sidecar KEEP 正式裁决随函附录落 LOG;17415 七项判据回执降异步追认(附录 A C1);恰一次 boot 合同不变,boot 收口立即步骤 4 回写 device_run_allowed=false(bound 保持 true,authorization 记录保留)')


def test_g8_registration_note_oracle():
    b = _binding()
    note = b["notes"].get("g8_registration")
    assert note == G8_REGISTRATION_NOTE, (
        "notes.g8_registration 与钉定全文不判等:G8 注册批登记被整删或改写")
    for fact in ("同笔三写", "AUTH_GATE_HUNK", "78aec0e4", "620c88c9",
                 "fffbb91f", "2c5db095", "16c6839c", "KEEP"):
        assert fact in note, ("G8 注册批登记关键事实缺失: " + fact)
    # G8 窗口/收口两态的阶段化一致性(与谓词矩阵同语义,本锁独立)
    assert b["bound"] is True
    if b["device_run_allowed"] is True:
        assert b.get("authorization") is not None
