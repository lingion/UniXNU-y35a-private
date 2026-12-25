"""exp42 binding backfill contract (G3, run 49229907388).

Shape follows tests/test_y35a_exp41_binding_backfill.py (the exp41
backfill mother): the binding's 21 CI keys must carry the values measured
from the real Actions API records plus the downloaded physical package,
never guesses. The physical package lives outside the repository
(/Users/lingion_k/unixnu-offline-scratch/exp42-package-49229907388/unpacked,
G3 unpacked 2026-12-14 15:31 CST), so CI locks the pins and local-only
tests re-verify the real files when the directory is present.

exp42 reanchor differences from the exp41 mother:
  * the binding landed DRAFT/UNBOUND with the 21 keys backfilled by the
    G3 paired batch 0a44731 (native run 49185493956 / package run
    49229907388, same head 9de27909); the landed-variant repin locks the
    exp42 manifest/provenance pair 892f22cf/ff677cc9 and the order41
    patch landing.
  * blockers are the three remaining DRAFT blockers P6/P7/P5 (full
    literal pin; P3 closed by the G3 receipt 2026-12-14 15:31 CST);
    the bound==empty-blockers biconditional stays, the unbound leg
    expects exactly three entries containing READY.
  * kernel_prefix_status carries a measured sentence (prefix
    "measured-native-m42-package-verified;..."), prefix_derivation.status
    is the bare status token; the forbidden registry holds three values
    (pre-rebind f32de9db + exp41 468a4f48 + exp40 6e4dc340), stripped
    before the value-bearing ban check.
  * criteria truth source is the pre-registered exp42 DESIGN.md table:
    the run-plan reflows the table (compressed join, declared in its
    section header), so the inclusion lock is whitespace-normalized
    equality plus both region shas pinned (DESIGN dl[75:85] and run-plan
    lines 78-82); compare_plan (exp40 file) stays sha+size pinned.
  * run-plan is the 148-element LANDED-DRAFT file (147 newlines, no
    trailing newline); the five line-face pins reanchor to lines
    3/30/55/94/127 plus the Forbidden line 137, the G6 whitelist anchor
    is the bare phrase 恰三键 diff, and the three frozen control segments
    are :33-47 / :121-137 / :94.

RED-first: the mother's exp41 pins fail on the exp42 binding before this
reanchor; HEAD-blob pins (count-pair, doc pins, landed repin) are green
only after the paired landing commit.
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
BINDING = ROOT / "evidence/device-runs/Y35A-EXP-20261214-42/exp42-binding.json"
EV30B_BINDING = ROOT / "evidence/device-runs/Y35A-EXP-20261210-30B/exp30b-binding.json"
# Binding-mediated HEAD-blob inputs (read via b[key] in the doc-pin and
# landed-repin locks below; full literal paths kept here because
# test_y35a_workflow_path_coverage.py GATE_INPUTS requires the gate text
# to reference each declared input):
#   ci/native-build-manifest.r208-exp42-v1.json      (experiment_manifest)
#   ci/native-source-provenance.r208-exp42-v1.json   (experiment_source_provenance)
#   ci/native-build-manifest.r208-fallback-v3.json   (manifest, pinned commit 29b5737)
#   ci/native-source-provenance.r208-fallback-v3.json (source_provenance)
#   scripts/y35a/decode_y35a_page.py                 (decoder)

# Measured evidence (2026-12-14 G3 receipts), not guesses:
#   native run 49185493956 (head 9de27909, artifact 16706740961 API record)
#   package run 49229907388 (same head, artifact 16724174363,
#   zip digest download-verified sha256 equal)
PACKAGE_PINS = {
    "native_run_id": 49185493956,
    "native_head_sha": "9de279096d33eea9890d6a1efebcece3161da3ab",
    "native_artifact_id": 16706740961,
    "native_artifact_digest":
        "sha256:0dbe6efd70548421c534531867f0f2040f5a0025e42d54f4f59294f6b3e7b689",
    "native_artifact_zip_size": 4861518,
    "kernel_artifact_sha256":
        "92801709d00b6cd391e635703836a0e8415f5baad38f29716c6843b9ce36bc1d",
    "build_provenance_sha256":
        "69d7d142586fea429b40b04e49b7b0ac49801e58f9ec27f3ee4ea621b8d2a43e",
    "package_run_id": 49229907388,
    "package_head_sha": "9de279096d33eea9890d6a1efebcece3161da3ab",
    "package_artifact_id": 16724174363,
    "package_artifact_digest":
        "sha256:910e77cd56a7990b30f14e9468650594ff41086a71c56d015d20926dcc2c3a7a",
    "package_manifest_sha256":
        "3ff261918b50bbec78dc4a7a710e4fd9799572caf9165d232d5d0b4311135797",
    "package_provenance_sha256":
        "8fa4216896c845cdec16d2a8c23107f309bf29c6eecac29bbe129d1ae5af8193",
    "img_size": 56670208,
    "img_sha":
        "a61f2df06dd10d2f957e531abc8963ba45a504254810ba82a295ba6aacea1698",
    "kernel_size": 13434992,
    "kernel_sha":
        "7566d8da7f2f9c0321cc9f48bc2ab801a9871d2f709b3e45c8a67b0edd427cf7",
    "kernel_prefix": "7566d8da7f2f9c03",
    "boot_args_sha256":
        "c27f36b9c30f52d5b60539bf0e025d6c0d4b2ce2ef6a4fe9623ab621e09751c8",
}
UNPACKED = pathlib.Path(
    "/Users/lingion_k/unixnu-offline-scratch/exp42-package-49229907388/unpacked")
ARGS_STRING = b"-v serial=3 cpus=1 debug=0x8 rd=md0"
FORBIDDEN_PREFIXES = (
    "f32de9dbc3a9f201",  # pre-rebind run 49174127143, retired
    "468a4f48f01ea4e2",  # exp41 prefix
    "6e4dc340cd2e8f48",  # exp40 prefix
)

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
    for frag in FORBIDDEN_PREFIXES:
        assert b["kernel_prefix"] != frag
    # forbidden values may appear ONLY inside the prefix_derivation
    # forbidden registry, never in a value-bearing pin (compare-plan §0
    # ban, three-value registry: pre-rebind + exp41 + exp40)
    stripped = BINDING.read_text(encoding="utf-8")
    pd = b["prefix_derivation"]
    for frag in (pd["forbidden_note"], *pd["forbidden_values"]):
        stripped = stripped.replace(frag, "")
    for frag in FORBIDDEN_PREFIXES:
        assert frag not in stripped
    # BOUND flip contract (30B precedent, both directions): bound must
    # equal the emptiness of bound_blockers. The exp42 binding landed with
    # all CI values measured; the three remaining DRAFT blockers P6/P7/P5
    # stay registered until the device-day gates close with real artifacts.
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
    assert b["kernel_prefix_status"].startswith(
        "measured-native-m42-package-verified"), (
        "kernel_prefix_status 未翻实测态:G3 回填批必须携带 measured 前缀")
    assert b["prefix_derivation"]["status"] == (
        "measured-native-m42-package-verified")
    assert b["prefix_derivation"]["forbidden_values"] == list(FORBIDDEN_PREFIXES)


def test_landed_ci_variant_repin():
    """Draft shas pinned draft bytes; the landed batch must re-pin to the
    committed variant pair (892f22cf/ff677cc9), not carry the draft pins."""
    b = _binding()
    for key, rel in (
            ("experiment_manifest_sha256", b["experiment_manifest"]),
            ("experiment_source_provenance_sha256",
             b["experiment_source_provenance"])):
        blob = _head_blob(rel)
        assert blob is not None, rel
        assert b[key] == hashlib.sha256(blob).hexdigest(), key
    assert b["experiment_manifest_sha256"] == (
        "892f22cf1cde3be23acbc37c058b1e83853d140ee336ce724d9342e4926077d0")
    assert b["experiment_source_provenance_sha256"] == (
        "ff677cc9bb28e9ea7c7e0bea2b682d102074f37538a0521cfb3897143c057ea2")
    assert b["experiment_manifest_status"] == "landed"
    assert b["order41_patch_landing_status"] == "landed"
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
    # P6 closure batch (2026-12-14 17:1x CST, 58622 three-receipt signoff,
    # independent re-run 28/28 MATCH rc=0): the P6 blocker is retired; the
    # retired wording must not reappear (evidence: EV42 p6-closure-record.md)
    assert "块级审计未跑" not in joined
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
    """This batch adds one focused-list line; the binding count must
    be bumped in the SAME commit (68->69, count_pair note precedent).
    Committed-pair contract, same shape as the 30B lock."""
    wf = _head_blob(".github/workflows/unixnu-validation.yml")
    assert wf is not None
    wf = wf.decode("utf-8")
    step = wf[wf.index("Run focused verifier tests"):]
    files = re.findall(r"tests/test_[A-Za-z0-9_]+\.py", step)
    assert "tests/test_y35a_exp42_binding_backfill.py" in files
    b = json.loads(_head_blob(
        "evidence/device-runs/Y35A-EXP-20261210-30B/exp30b-binding.json"),
        object_pairs_hook=_no_duplicate_keys)
    assert b["probe_gate"]["validation_pytest_manifest_files"] == len(files), (
        len(files), b["probe_gate"]["validation_pytest_manifest_files"])


# --- G7 run-plan landing segment (exp41 reanchor: the run-plan landed as
# LANDED-DRAFT at derivation time; the criteria truth source is the
# pre-registered DESIGN.md, compare_plan inherits the exp40 file) ---------

RUN_PLAN_REL = "evidence/run-plans/Y35A-EXP-20261214-42-run-plan.md"
CRITERIA_REL = "evidence/device-runs/Y35A-EXP-20261214-42/DESIGN.md"
COMPARE_REL = ("evidence/device-runs/Y35A-EXP-20261212-40/criteria/"
               "exp40-compare-plan.md")
# joined literal for GATE_INPUTS coverage:
# evidence/device-runs/Y35A-EXP-20261212-40/criteria/exp40-compare-plan.md

# exp42 reanchor: DRAFT 态状态键携带 LANDED-DRAFT/UNBOUND 限定
# (exp41 母本注册态只有裸 LANDED-BOUND),正则容纳可选 /UNBOUND 后缀。
_STATUS_RE = re.compile(
    r"LANDED-(?:DRAFT(?:/UNBOUND)?|BOUND) (\S+?)\(sha256=([0-9a-f]{64})")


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
    # exp42 reanchor: the pre-registered DESIGN judgment table (10 lines,
    # dl[75:85] of the 138-element DESIGN.md) is reflowed inside the
    # run-plan (:78-82, compressed join declared in the section header).
    # Unlike the exp41 mother's byte-equal inclusion lock, equality here
    # is whitespace-normalized (re.sub(r"\s+", "", s)); BOTH region shas
    # are pinned so silent edits on either side fail with a readable
    # symptom. The success/failure-condition region below the table is
    # a condensed rewrite on the run-plan side (normalized-unequal,
    # measured) and is deliberately not locked.
    rl = (ROOT / RUN_PLAN_REL).read_text(encoding="utf-8").split("\n")
    dl = (ROOT / CRITERIA_REL).read_text(encoding="utf-8").split("\n")
    assert len(dl) == 138, (
        "DESIGN.md 行数偏离 138:判读表行号锚失效,先核对行面漂移: 实读 "
        + str(len(dl)))
    region = "\n".join(dl[75:85])
    assert hashlib.sha256(region.encode("utf-8")).hexdigest() == (
        "b4946a5e61bf89f393ac1f51fd9f32b6ac664341519a3049fc94d781872b8ad8"), \
        "DESIGN 判读表区字节漂移:预注册判据面被增删改"
    rp_region = "\n".join(rl[77:82])
    assert hashlib.sha256(rp_region.encode("utf-8")).hexdigest() == (
        "b520604eeb09e6f2864030da85663e97dbb4ac876b0a73ded4fc424e93953806"), \
        "run-plan 判读表收录段字节漂移:重排版收录面被增删改"
    assert re.sub(r"\s+", "", region) == re.sub(r"\s+", "", rp_region), (
        "run-plan 未按规范化判等收录 DESIGN 预注册判读表:判据真源收录被破坏")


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

# --- 持久契约锁 A 域(exp42 reanchor):count_pair oracle/主 binding 拒键/
# blocker 全字面/status 整串锚定/授权 null+note 钉定/整文件 sha 契约/
# run-plan dra 纪律逐字锚。全部真值常量由落库实物程序化提取,禁凭转述抄写。

# 整文件 sha 契约常量:只随注册批更新(与 binding/run-plan 注册批同笔重钉),
# 任何非注册批的字节改动都必须在此 RED。
RUN_PLAN_SHA256_PIN = (
    "0d0b41a6717d5abc6f6136993dd6f79d10d4311e378df2ad74df34bd715b49f8")
# 2026-12-23 12:50 CST 成对笔再补钉(M7 v52 前缀注册批连锁):
# decoder_sha256 3bbeee05->d9180443(M7_KERNEL_PREFIXES 注册实测 v52
# 内核前缀 80fe5764f6372922)改变 binding 字节,BINDING_SHA256_PIN 同笔
# 重钉为实测值;旧值系 exp43 IRQ 上界勘正批时点真值。该 3bbeee05 自
# 42a5ad2 起即为陈旧值(那次解码器改动未连锁重钉,红 run
# 51211808465/51242059869 即此锁族),本批一并复原。
BINDING_SHA256_PIN = (
    "faeea415d3831a3c4310708283c8272d21b3d7708439737da69430d15b5b68f5")
# 2026-12-15 14:25 CST 成对笔再补钉(EXP30B-126-EXP43-IRQ-BOUND-001
# 修复批连锁,守护 126 批 P1): decoder_sha256 5775ba00->af8cc446
# (exp43 行7 改 DESIGN 双上界 100000 Hz/1000000 count,旧代 5000 Hz
# 分支零触碰)+decoder_note 追加修复段+hist 追加(exp42 无 hist 键,
# note 追加即登记)改变 binding 字节,BINDING_SHA256_PIN 同笔重钉为
# 实测值 ec21943e…;旧值 2575bfaa… 系exp43 B2 勘正批时点真值;
# RUN_PLAN_SHA256_PIN/其余控制段钉全部不动(相关文件本批零改动);
# focused 71 成员零变化,exp43 用例数 +1(五子例边界锁)。
# 2026-12-15 10:51 CST 成对笔再补钉(exp43 B2 勘正批连锁,
# RULING-EXP43-ROW5-REACHABILITY): decoder_sha256 87018b86->5775ba00
# (adjudicate_exp43 fails41 分支 PTH-KEXT-REQUIRED 页级特判+caller
# status 特判+EXP43_BRANCH_TOKENS 注释可达口径)+decoder_note 追加勘正段
# +hist 追加(exp42 无 hist 键,note 追加)改变 binding 字节,
# BINDING_SHA256_PIN 同笔重钉为实测值 2575bfaa…;旧值 5e6c49da… 系
# exp43 LINKED-GATE 建件批时点真值;RUN_PLAN_SHA256_PIN/其余控制段钉全部不动
# (相关文件本批零改动);focused 71 成员零变化,用例数 +3。
# 2026-12-15 08:31 CST 成对笔再补钉(exp43 LINKED-GATE 建件批连锁):
# probe_gate count 69->71+notes.count_pair 换新改变 binding 字节,
# BINDING_SHA256_PIN 同笔重钉为实测值 5e6c49da…;旧值 c2adc0c6… 系
# exp43 第七键批时点真值;PROBE_GATE_FILE_SHA256_PIN/
# RUN_PLAN_SHA256_PIN/控制段三钉全部不动(相关文件本批零改动)。
# 2026-12-15 06:58 CST 成对笔再补钉(exp43 第七键批连锁):
# decoder_sha256 9db12296->87018b86+decoder_note 追加第七键段+
# probe_gate count 68->69+notes.count_pair 换新+probe_gate test_sha256
# a87a9100->2fc8e914(exp41_gates 六键断言升七键)改变 binding 字节,
# BINDING_SHA256_PIN 同笔重钉为实测值 c2adc0c6…;旧值 5f5a0783… 系
# exp43 patch 落地批时点真值;PROBE_GATE_FILE_SHA256_PIN 同笔重钉
# (exp41_gates 本批改字节);RUN_PLAN_SHA256_PIN/控制段三钉不动。
# 2026-12-15 05:50 CST 成对笔再补钉(exp43 patch 落地批 13f0e85f 连锁):
# probe_gate count 67->68+notes.count_pair 登记改写改变 binding 字节,
# BINDING_SHA256_PIN 同笔重钉为实测值 5f5a0783…;旧值 d8ab2b9a… 系
# M6 盲区勘正批时点真值;RUN_PLAN_SHA256_PIN/控制段钉/
# PROBE_GATE_FILE_SHA256_PIN 全部不动(相关文件本批零改动)。
# 2026-12-15 04:19 CST M6 盲区勘正批连锁(RULING-M6-RONLY-ERRATUM,58622 裁决):
# decoder_sha256 f0155f3a->9db12296+decoder_note 追加勘正段(M6 m5-implies
# 锁豁免 cc==1 且 cb==7,exp42 历史页与 decode 输出零触碰)改变 binding
# 字节,BINDING_SHA256_PIN 同笔重钉为实测值 d8ab2b9a…;旧值 4dfab1ab…
# 系 P2 修正批时点真值;重钉历史续 EV41 hist 第五条;RUN_PLAN_SHA256_PIN/
# 控制段三钉/PROBE_GATE_FILE_SHA256_PIN 全部不动(rp 与 exp41_gates
# 本批零改动)。
# 2026-12-15 04:05 CST P2 修正批(核验线代际勘正函+守护三十五批
# EXP30B-35-BINDING-PREMATURE-P5-CLOSURE-001):binding notes.pending
# append-only 追加 P5 语义勘正句(闭合限定 G8 registration 面,483c4543
# 时点设备执行开放,现已正式闭案 boot 已消费),BINDING_SHA256_PIN 同笔
# 重钉为实测值 4dfab1ab…;旧值 931ce407… 系验收勘正批时点真值。
# 本文件批二段基线注释与注释块批二项再勘正:483c4543 直接父=a89a40eb
# (核验线 139th,03:30 勘正曾误写 23f4ee17 系曾祖父),其余三处父指
# 实测无误零触碰;ADJUDICATION 追加勘正注记三(历史正文零改写)+
# EV42 SUMS binding/ADJ 两行重钉(34 行保持);RUN_PLAN_SHA256_PIN/
# 控制段三钉/PROBE_GATE_FILE_SHA256_PIN 全部不动(rp 与 exp41_gates
# 本批零改动)。
# 2026-12-15 03:30 CST 验收勘正批(58622 验收函+守护三十三批两项 P2 扩展自查):
# notes.g8_registration 八处行面勘正为七处 [3,30,116,118,134,145,147](:136
# 两版均空串,G0 记录系批二才落)改变 binding 字节,BINDING_SHA256_PIN 同笔
# 重钉为实测值 931ce407…;旧值 f78be1dc… 系 M0-7 勘正批时点真值;本文件
# 注释块四处基线尖同笔勘正为 git 实测直接父(G6 批 0598ae11/批一 23f4ee17/
# 批二 a89a40eb——04:05 再勘正,03:30 曾误写 23f4ee17 系曾祖/收口 0b03276a,
# 原误标均系祖父或曾祖);ADJUDICATION 追加勘正注记二
# (一.2 括注非冻结文原文撤销+两项 P2 采纳,历史正文零改写)+EV42 SUMS 两行
# 重钉(34 行保持);RUN_PLAN_SHA256_PIN/控制段三钉/PROBE_GATE_FILE_SHA256_PIN
# 全部不动(rp 与 exp41_gates 本批零改动)。
# 2026-12-15 03:20 CST M0-7 勘正批(58622 三问裁决回收,RULING-M0-7-ERRATUM):
# decoder_sha256 b5d6dfaa->f0155f3a+decoder_note 追加勘正段+notes.pending
# 追加裁决回收句改变 binding 字节,BINDING_SHA256_PIN 同笔重钉为实测值
# f78be1dc…;旧值 8f87a7c2… 系 RUN 收口批时点真值;M0-7 系解码器转录缺陷
# 误判(cb!=6 偏离冻结文 :49 cb<6,CB=7/CC=1 为 ronly 合法终态),M0-2 panic
# 拦仍真;ADJUDICATION.md 追加勘正注记节(历史正文零改写)+EV42 SUMS 两行
# 重钉(34 行保持);RUN_PLAN_SHA256_PIN/控制段三钉/PROBE_GATE_FILE_SHA256_PIN
# 全部不动(rp 与 exp41_gates 本批零改动)。基线尖 e7e86b91970a0ebbb215dea2893343d69cb562d9。
# 2026-12-15 02:25 CST RUN 收口批(照 exp41 b56e4b5 先例):恰一次 boot OKAY wall=2026-12-14T18:08:26Z,
# capture 取页 9a7ce7a3c68a360f,decode rc=3 机器判读 INCONCLUSIVE-INSTRUMENT(M0-2+M0-7),
# 主线事实判读=注册面全过+mountroot 成功+其后真实 data abort,裁决归核验方
# (RESULT.md/ADJUDICATION.md 入库);rp :3 POSTBOOT 前插+:116/:145/:148 余量闭
# (148 行保持,控制段三段零触碰);binding run_plan_status 互锁新 rp sha+
# notes.pending+notes.postboot_writeback+注册串 dra=true 全称字面退役;
# bf42 四钉重钉(STATUS 整串/RUN_PLAN_SHA256/BINDING_SHA256/STATUS_LINE);
# EV42 SUMS 23->34(十一件 RUN 证据入库);.gitignore EV42 usb 双 log 白名单。
# 基线尖 0b03276afe062e7c9d026bf3467df4969d140df8(勘正 2026-12-15 03:30:
# git 实测 e7e86b91 直接父=0b03276a 核验线 144th;原误标 483c4543 系祖父,
# EXP30B-33-TEST-STALE-BASELINE-COMMENT-001 扩展自查,见 ADJUDICATION 勘正注记二)。
# 2026-12-15 02:03 CST G8 批二(上机时点批,58622 C5):恰三叶键(dra=true/run_plan_status/
# notes.pending);rp :3 dra 子句改写+:136 空槽落 G0-FRESH-PASS 唯一记录行
# (plan_sha256 两遍构造,148 行保持,段1/段3 零触碰,段2 重钉);
# G0-a..d/f fresh PASS 实测 at=2026-12-14T18:02:25Z,G0-e 入口内 boot 前 fresh;
# SUMS binding 行重钉(23 保持);落库推送 CI 绿后才 boot。
# 基线尖 a89a40eba6816289db7f5ffe83f12e20e8415bbd(勘正 2026-12-15 04:05:
# git log -1 --format=%P 483c4543 实测直接父=a89a40eb 核验线 139th LOG 笔,
# 02:00:26 落链,夹在批一 8fc542c0 与批二 483c4543 之间;03:30 勘正曾误写
# 23f4ee17 系曾祖父(8fc542c0 直接父),原初误标 8fc542c0 系祖父,
# EXP30B-35-BINDING-PREMATURE-P5-CLOSURE-001 同批父指再勘正,
# 见 ADJUDICATION 勘正注记三;本批 rp 变化恰 [3,136] 两行实测,:136 G0 记录系本批才落)。
# 2026-12-15 01:50 CST G8 注册批(双凭证:12-15 日函 aaf3ca42+确认件 c2edbd2f,附录 A):六叶键
# (dra/authorization/authorization_note/run_plan_status/notes.pending/
# notes.g8_registration);rp 七处行面 [3,30,116,118,134,145,147](148 行保持,
# 段1/段3 零触碰,段2 重钉=:134 两写勘正;:136 本批留空待批二——勘正
# 2026-12-15 03:30:逐行判等恰七行,:136 两版均空串,G0 记录系批二才落,
# EXP30B-33-TEST-EMPTY-G0-SLOT-CHANGE-CLAIM-001,原误记八处含 :136);
# 日函+确认件入 EV42(SUMS 21->23);
# d2_d3 REGISTERED_BINDINGS 三注册+path_coverage GATE_INPUTS 登记;
# AUTHORIZATION_NOTE_PIN 留历史 UNBOUND 记载零触碰(bound true 不消费)。
# 基线尖 23f4ee171dcf0329491f1c46d95d0ce7b99df79d(勘正 2026-12-15 03:30:
# git 实测 8fc542c0 直接父=23f4ee17 核验线 138th;原误标 af8dcda1 系祖父,
# EXP30B-33-TEST-STALE-BASELINE-COMMENT-001)。
# 2026-12-15 01:18 CST G6 翻转批(三件齐:编排+58622+用户裁定替代第三签,审计线不签署立场照录):恰三键 diff
# (bound/bound_blockers/notes.bound)+run_plan_status 互锁重钉共四叶键;
# rp 只动 :3 单行(148 行保持,三控制段零漂移),三签署件入 EV42(SUMS 18->21);
# 六 PIN 同笔重钉(RUN_PLAN_SHA256/BINDING_SHA256/BLOCKERS=[]/STATUS/
# STATUS_LINE/WHITELIST 枚举);dra=false/authorization=null 零触碰,
# G8 注册批另落。基线尖 0598ae1126bf44cb4b1857e50d638f6ee7adcd20(勘正
# 2026-12-15 03:30:git 实测 4ffd6f22 直接父=0598ae11 核验线 133th;
# 原误标 6efb0cb3 系祖父,同 P2 扩展自查;本批 rp 变化恰 [3] 一行实测无误)。
# 2026-12-14 17:3x CST 回执勘正批: notes.pending/derivation「三次回执」勘正
# 为四次(17:12 第四次正式签署件),签署件入库 EV42+SUMS 增行(17->18),
# binding 字节变,BINDING_SHA256_PIN 同笔重钉为改后实测值;
# run-plan 本批零字节改动,RUN_PLAN_SHA256_PIN/控制段三钉全部不动。
# 2026-12-14 17:1x CST P6 闭案成对批(58622 四次回执判闭,独立复核全 PASS):
# bound_blockers 收 P6 条+notes.pending 更新+notes.derivation 追加闭案句
# 改变 binding 字节,BINDING_SHA256_PIN 同笔重钉为改后实测值;
# P6 证据六件同批入 EV42 目录+SUMS 增行;run-plan 本批零字节改动,
# RUN_PLAN_SHA256_PIN/控制段三钉/PROBE_GATE_FILE_SHA256_PIN 全部不动。
# 2026-12-14 15:5x CST 成对笔(exp42 backfill 契约新件连锁,focused 66->67):
# probe_gate count 66->67+notes.count_pair 登记改写+notes.pending 更新
# 改变 binding 字节,BINDING_SHA256_PIN 同笔重钉为改后实测值;
# RUN_PLAN_SHA256_PIN 不动(run-plan 本批零改动,:23 focused=66 是历史
# 记载不更新,照 exp41 rp :25 仍写 59 先例);PROBE_GATE_FILE_SHA256_PIN
# 不动(exp41_gates 本批零改动,exp42 判读走同表零新行)。
# 候选第二层(exp42 reanchor):probe_gate 判读门契约文件外层整文件 sha 钉
# (exp40 disasm_pins S5 同款)。binding probe_gate.test_sha256 同值;
# 任何未来协调改动必须显式重钉、留 diff 痕;只随注册批更新。
PROBE_GATE_FILE_SHA256_PIN = (
    "e682a656afa139cd749e82926fc4e6bd774ff0a9f0cd9a87c59342df0993e6be")

# notes.count_pair 全字符串 oracle(自 binding 实读钉定,整删/改一字均 RED)
COUNT_PAIR_NOTE = (
    '本批 focused 清单 71->72(+tests/test_y35a_m7_decoder_key.py),exp30b/exp40/exp41/exp42 四侧 binding count 同值 72,M7 判读键批成对笔同 commit')

# blocker 全字面数组(自 binding 实读钉定):换任意文本均 RED。
# G3 回填成对批(2026-12-14 15:31 CST)收 P3 条目(PACKAGE 回收判等);
# P6 闭案成对批(2026-12-14 17:1x CST,58622 四次回执判闭,17:3x 勘正)收
# P6 条目,证据六件+第四次正式签署件入 EV42(p6-closure-record.md 等);
# 余 P7/P5 两条原样在册。
BLOCKERS_PIN = []

# run_plan_status 整字符串锚(替代非锚定 search 弱锁):加前缀/改一字均 RED
RUN_PLAN_STATUS_PIN = (
    'LANDED-BOUND evidence/run-plans/Y35A-EXP-20261214-42-run-plan.md(sha256=0d0b41a6717d5abc6f6136993dd6f79d10d4311e378df2ad74df34bd715b49f8;BOUND/G8-REGISTERED,dra=true(注册态,已收口)/authorization 日窗口凭证链已登记(12-15 函 aaf3ca42+确认件 c2edbd2f,批一落库),G0-FRESH-PASS 记录已落 :136(G0-a..d/f fresh PASS 实测 at=2026-12-14T18:02:25Z,G0-e 入口内 boot 前 fresh),恰一次 boot 收口立即回写 dra=false;POSTBOOT 2026-12-15 02:25 CST dra=false 回写同笔互锁重钉(boot OKAY wall=2026-12-14T18:08:26Z,机器判读 INCONCLUSIVE-INSTRUMENT(M0-2+M0-7),主线事实判读=注册面全过+mountroot 成功+其后真实 data abort(pc=0xfffffff00751d188 far=0x40),裁决归核验方见 ADJUDICATION.md,禁同候选重试;注册字符串残留 dra=true 全称字面同笔退役为缩写,JSON 键自 RUN 回写起恒 false,历史注册语义保留))')

# 授权口径钉定:UNBOUND 现态 authorization 恒 null,note 全字符串判等
AUTHORIZATION_NOTE_PIN = (
    'exp42 尚无独立授权登记;G8 日窗口授权函一日一函,12-14 函 a0a64825/5334 B+确认件 0fc1fdaf/4247 B 已出且当日队列已用 1/100(exp41);exp42 上机日按一日一函核对候选队列覆盖或新函;用户 standing approval(2026-12-10 09:47 永久批准,RAM-only fastboot boot 范围)为引用底座;device_run_allowed=false 期间禁止任何真机操作')

# dra 纪律逐字锚(自 exp42 run-plan 落库件实读钉定,行号为 148 行落库件实测行)。
# exp42 草案只携带裸串「恰三键 diff」恰 1 次(:3),无括号枚举
# (白名单枚举归 G6 翻转批注册,照 exp41 draft 先例);
# device_run_allowed 永不在白名单内,UNBOUND 态恒 False。
RUN_PLAN_STATUS_LINE_PIN = (  # 行 3
    '状态:BOUND/G8-REGISTERED+POSTBOOT(POSTBOOT-WRITEBACK 2026-12-15 02:25 CST:恰一次 boot 已执行并收口(boot OKAY wall=2026-12-14T18:08:26Z,capture attempt 1 取页,候选页 sha256=9a7ce7a3c68a360fa1f125718801094d7bf10bcd2a408e0aa480fed32b91fd93,decode rc=3,机器判读 INCONCLUSIVE-INSTRUMENT(M0-2 panic 页+M0-7 0xCC=1 而 0xCB=7 阶梯矛盾);主线事实判读=注册面全过(0xC5=4/0xCE=RET|9)+mountroot 成功(0xC6=8/0x67 真)+其后真实 Kernel data abort(pc=0xfffffff00751d188 far=0x40),判读与值集缺口裁决归核验方,见 ADJUDICATION.md,历史判读不改写);dra=false 立即回写,authorization 日窗口记录保留;本候选恰一次合同已消费,禁同候选重试;下一步=panic 符号化(CI 侧 UUID 配对)+ronly 挂载 flags 溯源,新候选+新计划+全门禁+G0 才可重开))历史原文:状态:BOUND/G8-REGISTERED(2026-12-15 01:50 CST G8 注册批落库:日窗口授权凭证链登记(用户 standing approval 2026-12-10 09:47 永久批准+设备线指令与日百次上机令(wording normalized)+用户 2026-12-15 00:48 问框授权 12-15 日窗沿 12-14 函条款+主线 12-15 日窗口函 G8-day-window-authorization-20261215.md sha256=aaf3ca423e09f27159a6b2fef01e70780ea8a97a2020f16b05b58b084a778f03/6688 B+核验方确认件 G8-verifier-confirmation-20261215-0131.md sha256=c2edbd2f872280c9e16741c2ceb600e04aa8ad7cc774c0cf1140ccb5f23433db/6968 B(附录 A 随件),当日候选队列上限 100 已用 0,一日一函);批二落库(2026-12-15 02:03 CST):G0-a..d/f fresh PASS 实测后 :136 槽已落唯一一行 G0-FRESH-PASS 结构化记录(plan_sha256 两遍构造),同笔 device_run_allowed=true(authorization 批一已登记),G0-e 由唯一入口 boot 前 fresh 执行,落库推送 CI 绿后才 boot(58622 C5 两笔裁定)(exp42 authorization 闸已内建 exp42_boot.py :79-80,双脚本零触碰,异于 exp40 三写先例 872de210);G0-a..d/f fresh PASS 后 :136 槽落唯一一行 G0-FRESH-PASS 结构化记录(plan_sha256 两遍构造),G0-e 由唯一入口 boot 前 fresh 执行(死锁勘误先例);受影响契约引脚同笔重钉;恰一次 boot 合同不变,boot 收口立即回写 device_run_allowed=false,authorization 记录保留;失败即下一候选禁同候选重试;本行不内嵌 binding sha(单向互锁);历史 G6 与草案记录依下文原样保留)历史原文:状态:BOUND(2026-12-15 01:18 CST G6 翻转批落库:三签齐(编排+58622+用户裁定替代第三签,审计线只存证不签署立场照录)——编排 SIGNOFF-orchestrator-exp42-G6-READY-20261214-1741.md sha256=0d0e1694875664246ba866def81c376b2d6d71c82c725374b9c8d37af38cb9a4/1703 B;核验 58622 SIGNOFF-58622-exp42-G6-READY-20261214-1742.md sha256=f1dc153923e52aa5687110ceca23837d4196fe05071e83c3b06a6a9d093331d7/3604 B;用户裁定(第三签替代,审计线不签署立场照录) ADJUDICATION-user-exp42-G6-direct-approval-20261215-0116.md sha256=c5b51b311b94307ec27583158fd71b3901e06ac2ffbf74d1fec71edaae2c5ade/2125 B(三件随批入库 evidence/device-runs/Y35A-EXP-20261214-42/;58622 签签署对象尖 8f5745e1a633cf40807510814cf4563cd260e5b7,翻转批基线尖 6efb0cb37a31361527e57575da53b530e7bbac0f,双 sha 如实登记);恰三键 diff(bound/bound_blockers/notes.bound,照 exp41/40 先例)+run_plan_status 互锁重钉键共四叶键,device_run_allowed=false/authorization=null 零触碰;本行不内嵌 binding sha(单向互锁);恰一次 boot 合同不变,boot 收口立即回写 device_run_allowed=false;升 BOUND 不构成设备授权,G8 注册批+G0 fresh 另闸;历史 DRAFT/UNBOUND 记录依下文原样保留)历史原文:状态:DRAFT/UNBOUND(2026-12-14 14:56 CST 离线备产;device_run_allowed=false,bound=false。升 BOUND 归主线:LINKED-GATE 正式 Actions 绿(已收讫,见 Identity)+PACKAGE G3 回收判等+binding 派生复演全 MATCH+负控制恰 1 FAIL+G6 三方 READY+G8 日窗口授权登记后按恰三键 diff 执行,本件不自行升格)。')
RUN_PLAN_AUTH_LINE_PIN = (  # 行 30
    '- 授权: G8 日窗口凭证链已登记(2026-12-15 日窗口:主线函 aaf3ca42/6688 B+核验方确认件 c2edbd2f/6968 B(附录 A)+用户 standing approval 引用,全文见 binding authorization 键,wording normalized;一日一函,当日候选队列上限 100 已用 0);device_run_allowed=true 仅在 G8 窗口合法,boot 收口立即回写 false(authorization 记录保留);G0 fresh 六项齐备前设备零动作。历史原文:- 授权: exp42 尚无独立授权登记(G8 日窗口授权函一日一函;12-14 日函 a0a64825/5334 B+确认件 0fc1fdaf/4247 B 已出且当日队列已用 1/100(exp41),exp42 若当日上机须核对该函候选队列覆盖,跨日须新日函;用户 standing approval 2026-12-10 09:47 永久批准为引用底座);device_run_allowed=false 期间禁止任何真机操作。')
RUN_PLAN_FAIL_LINE_PIN = (  # 行 55
    '- 失败定义: 0xC5=3 落任一 SR 行(幂等化不足或另有挂点),按该行分支进入 ADJUDICATION;禁同候选重试。boot 后无回读/看门狗复位且页不可解析同判失败,置 dra=false。')
RUN_PLAN_TWO_GATE_LINE_PIN = (  # 行 94
    '5. 本草案不单独构成设备授权;升 BOUND 与上机授权分离(G6/G8 两闸)。')
RUN_PLAN_DRA_WRITEBACK_PIN = (  # 行 127
    '4. boot 收口立即回写 device_run_allowed=false(authorization 记录保留;原子落盘=临时文件+fsync+os.replace,成功收口与 post-boot 异常两路径均回写,boot_consumed 记录 run_id/wall/boot_sent 恒 true/result 三态 OKAY|FAIL|UNKNOWN+lock_started 锁代际键,post-boot 异常路回写失败落 writeback-failure.txt 后原异常裸传播,成功收口路回写失败 fail-closed 非零退出);decode rc=0 后按判读表评估;失败/INCONCLUSIVE 进 ADJUDICATION/LEARN。')
RUN_PLAN_FORBIDDEN_LINE_PIN = (  # 行 137
    'Forbidden(全保留,不因 standing approval 解禁):flash/erase/GPT 写/RPMB/eFuse/relock/adb 数据写/第二次 boot/boot 自动重试/`oem debug read readq >= 0xa0000000`/修改或删除备份 LKG 账本。可读窗口 0x859e0000..0x9fffffff 之外一律禁读。')
G6_FLIP_WHITELIST_PIN = '恰三键 diff(bound/bound_blockers/notes.bound,照 exp41/40 先例)+run_plan_status 互锁重钉键共四叶键'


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
            "authorization 必须保持 null:exp42 尚无独立授权登记,伪造字符串在此 RED")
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
            ("恰一次 boot 后立即回写 false", RUN_PLAN_DRA_WRITEBACK_PIN),
            ("Forbidden 全保留行", RUN_PLAN_FORBIDDEN_LINE_PIN)):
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


# 控制段独立冻结锁(exp42 reanchor):run-plan 三段各一段 sha256 常量
# (程序化提取自 148 行落库件,行区间含首尾行,段文本=区间行以 \n 连接、无尾换行)。
# 与整文件 sha 契约锁互补:任何一段漂移在此给出可读定位(哪一段 RED),
# 整文件锁同时兜底段外漂移。段边界以落库件实读为准:
#   段1 :33-47   控制变量冻结+偏差处置
#   段2 :121-137 Device operations+G0+Forbidden 段
#   段3 :94      G6/G8 两闸分离行(恰一行)
RUN_PLAN_CONTROL_SEGMENTS = (
    ("控制变量冻结+偏差处置", 33, 47,
     'c972d4fe446c1f8366c05b7f5a50c93e30cd19941957ff0ecfc47ede411cc43f'),
    ("Device operations+G0+Forbidden", 121, 137,
     '1c89043e276bca911277035439aab9a14f912fab97905c85b53e346b2aa8f721'),
    ("G6/G8 两闸分离行", 94, 94,
     'dbf947f35ae32d1dc8bfb7431cfdfe511de5077876c1182c5f46c33a27a23d68'),
)


def test_run_plan_control_segments_frozen():
    rp_lines = (ROOT / RUN_PLAN_REL).read_text(encoding="utf-8").split("\n")
    assert len(rp_lines) == 148, (
        "run-plan 行数偏离 148:控制段行号锚失效,先核对行面漂移: 实读 "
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
