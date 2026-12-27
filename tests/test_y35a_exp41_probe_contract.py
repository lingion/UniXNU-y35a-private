#!/usr/bin/env python3
"""exp-41 PROBE-GATE page-matrix contract test (landed).

Landed from staging draft (main-line re-pin): PAGES defaults to
tests/fixtures/exp41-probe-pages, GEN is the landed generator inside
that directory, REPO is Path(__file__).parents[1]. Git-tracked lock
follows the exp40 gates test_all_57_bins_are_git_tracked precedent;
.gitignore whitelist !tests/fixtures/exp41-probe-pages/*.bin is the
paired root-cause fix (exp40 57-page swallow incident).

Structure follows tests/test_y35a_exp40_gates.py (table-driven, every
case a reject control plus a green positive anchor; rc/token always
from the real decoder CLI subprocess, never internal-function
approximation). Truth source for every expected row:
evidence/device-runs/Y35A-EXP-20261213-41/DESIGN.md pre-registered
nine-row table + three cursor errata notes; exp40 preserved-family rows
keep m0-m6-criteria.md v2 + compare-plan §2.

Env overrides: EXP41_PAGES / EXP41_DECODER / EXP41_REPO.
RED anchor: EXP41_DECODER=<pre-exp41 decoder copy> must fail by behavior
(unmapped prefix rc1), never ImportError.

Run:
  python3 -I -m pytest <this file> -p no:cacheprovider -q
"""
from __future__ import annotations

import hashlib
import importlib.util
import json
import os
import pathlib
import struct
import subprocess
import sys
import tempfile
import unittest

# Real repo stays read-only down to bytecode caches: importing the
# decoder/generator from the repo must not write .pyc into it.
sys.dont_write_bytecode = True

HERE = pathlib.Path(__file__).resolve().parent
REPO = pathlib.Path(os.environ.get("EXP41_REPO", str(HERE.parent)))
PAGES = pathlib.Path(os.environ.get(
    "EXP41_PAGES", str(REPO / "tests/fixtures/exp41-probe-pages")))
DECODER = pathlib.Path(os.environ.get(
    "EXP41_DECODER", str(REPO / "scripts/y35a/decode_y35a_page.py")))
GEN = PAGES / "gen_probe_pages_exp41.py"
# Fixture text inputs read by this gate (GATE_INPUTS declaration):
#   tests/fixtures/exp41-probe-pages/expected.tsv
#   tests/fixtures/exp41-probe-pages/probe-matrix.json
#   tests/fixtures/exp41-probe-pages/gen_probe_pages_exp41.py
BASELINE = REPO / "evidence/device-runs/Y35A-EXP-20261212-40/captures/candidate-page.bin"

spec = importlib.util.spec_from_file_location("decode_y35a_page", DECODER)
dec = importlib.util.module_from_spec(spec)
sys.modules["decode_y35a_page"] = dec
spec.loader.exec_module(dec)

# Measured CI native backfill anchor (run 49086810539 receipt); the
# matrix prefix must equal the decoder single-point constant.
MEASURED_PREFIX = "468a4f48f01ea4e2"
# getattr fallback keeps module import alive under the RED-anchor
# pre-exp41 decoder copy: RED must be behavioral assertion failures,
# never a collection-time AttributeError (exp40 gates discipline).
EXP41_PREFIX = os.environ.get(
    "EXP41_EXPECT_PREFIX",
    getattr(dec, "EXP41_KERNEL_PREFIX", MEASURED_PREFIX)).lower()
BP = 0xFFFFFFE007123450
OIDP = 0xFFFFFFF0079AB120
RET = 0x8000000000000000
PAGE_COUNT = 31


def raw_of(name: str) -> bytes:
    return (PAGES / f"{name}.bin").read_bytes()


def patch(raw: bytes, slots: dict) -> bytes:
    buf = bytearray(raw)
    for s, v in slots.items():
        if isinstance(s, str):
            s = int(s, 16)
        off = dec.MARKER_BASE + 8 * s
        buf[off:off + 8] = int(v).to_bytes(8, "little")
    return bytes(buf)


def page_prefix(path: pathlib.Path) -> str:
    return path.read_bytes()[0x10008:0x10010].hex()


def evaluate_cli(path: pathlib.Path, expect_prefix: str = "",
                 extra=()) -> tuple[int, str]:
    expect_prefix = expect_prefix or page_prefix(path)
    proc = subprocess.run(
        [sys.executable, "-I", str(DECODER), str(BASELINE), str(path),
         "--expect-kernel-prefix", expect_prefix, *extra],
        capture_output=True, text=True)
    return proc.returncode, proc.stdout + proc.stderr


def evaluate_bytes_cli(raw: bytes, expect_prefix: str = "",
                       extra=()) -> tuple[int, str]:
    with tempfile.NamedTemporaryFile(suffix=".bin", delete=False) as fh:
        fh.write(raw)
        tmp = pathlib.Path(fh.name)
    try:
        return evaluate_cli(tmp, expect_prefix or raw[0x10008:0x10010].hex(),
                            extra)
    finally:
        tmp.unlink()


def last_status(log: str) -> str:
    token = ""
    for line in log.splitlines():
        if line.startswith("status: "):
            token = line.split(":", 1)[1].strip()
    return token


def expected_rows() -> dict[str, dict]:
    rows = {}
    lines = (PAGES / "expected.tsv").read_text().splitlines()
    assert lines[0].split("\t") == ["page", "exp_rc", "primary_token",
                                    "aux_or_note", "prefix_state"]
    for line in lines[1:]:
        page, rc, primary, note, state = line.split("\t")
        rows[page] = {"rc": int(rc),
                      "primary": "" if primary == "-" else primary,
                      "note": note, "state": state}
    return rows


EXPECTED = expected_rows()
MATRIX = {r["page"]: r for r in
          json.loads((PAGES / "probe-matrix.json").read_text())}


def exp41_expect_prefix(name: str) -> str:
    """契约表前缀调用:结构拒判页按 exp41 期望前缀调用才能测到
    「前缀与契约不符」这条;未映射/旧页代页按其自身契约前缀调用。"""
    if name.startswith("65-"):
        return "1122334455667788"
    if name.startswith("66-"):
        return "eb1c6a3fe29ec73c"
    return EXP41_PREFIX


class ContractExports(unittest.TestCase):
    """封闭键纪律:恰七键(exp42 追加槽集逐字继承 exp41,exp43 追加独立
    36 槽行),exp41 键经 EXP41_KERNEL_PREFIX 常量单点定义。"""

    def test_exp41_exports(self):
        for name in ("EXP41_KERNEL_PREFIX", "EXP41_NEW_SLOTS",
                     "EXP41_INSTRUMENTATION_SLOTS", "EXP41_BRANCH_TOKENS",
                     "adjudicate_exp41"):
            self.assertTrue(hasattr(dec, name),
                            f"decoder must export {name} (exp41)")
        self.assertEqual(tuple(dec.EXP41_NEW_SLOTS), (0xCE, 0xCF, 0xD0, 0xD1))
        self.assertEqual(len(dec.EXP41_INSTRUMENTATION_SLOTS), 28)
        self.assertEqual(set(dec.EXP41_INSTRUMENTATION_SLOTS),
                         set(dec.EXP40_INSTRUMENTATION_SLOTS)
                         | set(dec.EXP41_NEW_SLOTS))

    def test_prefix_is_measured_not_copied(self):
        prefix = getattr(dec, "EXP41_KERNEL_PREFIX", None)
        self.assertEqual(prefix, MEASURED_PREFIX)
        self.assertNotEqual(prefix, "9d63edf8680cdc46")
        self.assertNotEqual(prefix, "6e4dc340cd2e8f48")

    def test_page_contracts_hold_exactly_seven_keys(self):
        contracts = dec.PAGE_CONTRACTS
        # exp rows are the original seven keys; the M7 ios12 bringup
        # group is a separate measured set appended after them, one key
        # per measured generation. Exact equality on the whole table,
        # never a subset assertion.
        exp_keys = set(contracts) - set(dec.M7_KERNEL_PREFIXES) - set(dec.M7_CPU1_RO_PROBE_PREFIXES)
        self.assertEqual(exp_keys,
                         {"eb1c6a3fe29ec73c", "787732273eaf8d99",
                          dec.EXP30B_KERNEL_PREFIX, dec.EXP40_KERNEL_PREFIX,
                          MEASURED_PREFIX, dec.EXP42_KERNEL_PREFIX,
                          dec.EXP43_KERNEL_PREFIX})
        self.assertEqual(set(contracts), exp_keys | set(dec.M7_KERNEL_PREFIXES) | set(dec.M7_CPU1_RO_PROBE_PREFIXES),
                         "the table is exactly the seven exp keys plus the "
                         "measured M7 generation keys, nothing else")
        slots41, res41 = contracts[MEASURED_PREFIX]
        self.assertEqual(set(slots41), set(dec.EXP41_INSTRUMENTATION_SLOTS))
        self.assertEqual(tuple(res41), (0xC0,))
        slots42, res42 = contracts[dec.EXP42_KERNEL_PREFIX]
        self.assertEqual(tuple(slots42), tuple(dec.EXP41_INSTRUMENTATION_SLOTS))
        self.assertEqual(tuple(res42), (0xC0,))
        slots43, res43 = contracts[dec.EXP43_KERNEL_PREFIX]
        self.assertEqual(tuple(slots43), tuple(dec.EXP43_INSTRUMENTATION_SLOTS))
        self.assertEqual(tuple(res43), (0xC0,))
        self.assertNotEqual(dec.EXP42_KERNEL_PREFIX, MEASURED_PREFIX)
        self.assertNotEqual(dec.EXP43_KERNEL_PREFIX, dec.EXP42_KERNEL_PREFIX)
        self.assertNotEqual(dec.EXP43_KERNEL_PREFIX, MEASURED_PREFIX)

    def test_all_new_slots_have_labels(self):
        missing = [hex(s) for s in dec.EXP41_NEW_SLOTS
                   if s not in dec.SLOT_LABELS]
        self.assertEqual(missing, [])


class StructureRejections(unittest.TestCase):
    """rc1:页长/尾 magic/xnu magic/前缀不符/未映射前缀(双锚)。"""

    def test_matrix_structural_rejections(self):
        for name, row in EXPECTED.items():
            if row["rc"] != 1:
                continue
            with self.subTest(page=name):
                rc, log = evaluate_cli(PAGES / f"{name}.bin",
                                       exp41_expect_prefix(name))
                self.assertEqual(rc, 1, f"{name}: {log[-400:]}")

    def test_unmapped_prefix_control_and_positive(self):
        rc, log = evaluate_cli(PAGES / "65-neg-unmapped-prefix.bin",
                               "1122334455667788")
        self.assertEqual(rc, 1)
        self.assertIn("not in PAGE_CONTRACTS", log)
        # 正例:同载荷换 exp41 前缀必须绿(SR-INSERT-SPIN)
        buf = bytearray(raw_of("65-neg-unmapped-prefix"))
        buf[0x10008:0x10010] = bytes.fromhex(EXP41_PREFIX)
        rc, log = evaluate_bytes_cli(bytes(buf), EXP41_PREFIX)
        self.assertEqual(rc, 0, log[-400:])
        self.assertEqual(last_status(log), "SR-INSERT-SPIN")

    def test_truncated_page(self):
        rc, _log = evaluate_bytes_cli(raw_of("01-sr-insert-spin-k3")[:-8])
        self.assertEqual(rc, 1)

    def test_tail_magic(self):
        raw = bytearray(raw_of("01-sr-insert-spin-k3"))
        raw[0xF000:0xF008] = b"XXXXXXXX"
        rc, _log = evaluate_bytes_cli(bytes(raw))
        self.assertEqual(rc, 1)

    def test_xnu_magic(self):
        raw = bytearray(raw_of("01-sr-insert-spin-k3"))
        raw[0x10000:0x10008] = b"XXXXXXXX"
        rc, _log = evaluate_bytes_cli(bytes(raw))
        self.assertEqual(rc, 1)

    def test_prefix_mismatch(self):
        # 页内 exp41 前缀,期望前缀给 exp40:validate 层拒
        rc, log = evaluate_cli(PAGES / "01-sr-insert-spin-k3.bin",
                               "6e4dc340cd2e8f48")
        self.assertEqual(rc, 1)
        self.assertIn("prefix", log)


class ReservedSlots(unittest.TestCase):
    def test_canary_control_and_positive(self):
        rc, log = evaluate_cli(PAGES / "60-neg-canary-c0.bin")
        self.assertEqual((rc, last_status(log)),
                         (2, "RESERVED_SLOT_VIOLATION"))
        raw = patch(raw_of("60-neg-canary-c0"), {0xC0: 0})
        rc, log = evaluate_bytes_cli(raw)
        self.assertEqual(rc, 0)
        self.assertEqual(last_status(log), "SR-INSERT-SPIN")

    def test_old_generation_reserved_scoped(self):
        rc, log = evaluate_cli(PAGES / "66-neg-old-contract-0x83.bin",
                               exp41_expect_prefix("66-neg-old-contract-0x83"))
        self.assertEqual((rc, last_status(log)),
                         (2, "RESERVED_SLOT_VIOLATION"))
        rc, log = evaluate_cli(PAGES / "01-sr-insert-spin-k3.bin")
        self.assertEqual(rc, 0)
        self.assertNotIn("RESERVED_SLOT_VIOLATION", log)

    def test_empty_reserved_flag_cannot_launder_canary(self):
        # N4 继承:显式空串/空白/畸形列表参数层 rc1 拒,单行 stderr。
        path = PAGES / "60-neg-canary-c0.bin"
        base = subprocess.run(
            [sys.executable, "-I", str(DECODER), str(BASELINE), str(path),
             "--expect-kernel-prefix", EXP41_PREFIX],
            capture_output=True, text=True)
        self.assertEqual(base.returncode, 2)
        self.assertIn("status: RESERVED_SLOT_VIOLATION", base.stdout)
        for bad, expected in (("", "empty --reserved-slots list"),
                              ("   ", "empty --reserved-slots list"),
                              (",", "malformed slot entry: ''")):
            with self.subTest(flag=bad):
                r = subprocess.run(
                    [sys.executable, "-I", str(DECODER), str(BASELINE),
                     str(path), "--expect-kernel-prefix", EXP41_PREFIX,
                     "--reserved-slots", bad],
                    capture_output=True, text=True)
                self.assertEqual(r.returncode, 1)
                self.assertNotIn("status:", r.stdout)
                self.assertNotIn("branch:", r.stdout)
                self.assertIn(expected, r.stderr)
                lines = [l for l in r.stderr.splitlines() if l.strip()]
                self.assertEqual(len(lines), 1)


class MatrixPages(unittest.TestCase):
    """31 页逐页锁 rc 与 primary token(真实 CLI)+计数锁。"""

    def test_count_locks(self):
        self.assertEqual(len(EXPECTED), PAGE_COUNT)
        self.assertEqual(set(EXPECTED), set(MATRIX))
        bins = {p.stem for p in PAGES.glob("*.bin")}
        self.assertEqual(bins, set(EXPECTED),
                         "盘上页集合必须与 expected.tsv 逐一相等,禁缺页假绿")

    def test_rc_and_primary_token(self):
        for name, row in EXPECTED.items():
            if row["rc"] == 1 or row["primary"] == "":
                continue
            with self.subTest(page=name):
                rc, log = evaluate_cli(PAGES / f"{name}.bin",
                                       exp41_expect_prefix(name))
                self.assertEqual(rc, row["rc"], f"{name}: {log[-400:]}")
                token = last_status(log)
                if row["rc"] == 3:
                    self.assertTrue(token.startswith("INCONCLUSIVE"), token)
                    self.assertIn("completeness/contradiction failure:", log)
                elif row["rc"] == 2:
                    self.assertEqual(token, "RESERVED_SLOT_VIOLATION")
                else:
                    self.assertEqual(token, row["primary"],
                                     f"{name}: {log[-400:]}")

    def test_rc3_pages_lock_real_cli_exit(self):
        for name, row in EXPECTED.items():
            if row["rc"] != 3:
                continue
            with self.subTest(page=name):
                rc, log = evaluate_cli(PAGES / f"{name}.bin",
                                       exp41_expect_prefix(name))
                self.assertEqual(rc, 3)
                self.assertTrue(last_status(log).startswith("INCONCLUSIVE"))
                self.assertIn("no second boot shot", log)


class SrBranchRows(unittest.TestCase):
    """DESIGN 预注册判读表逐行,评估顺序固定,逐分支双锚。"""

    def test_row1_insert_spin(self):
        rc, log = evaluate_cli(PAGES / "01-sr-insert-spin-k3.bin")
        self.assertEqual((rc, last_status(log)), (0, "SR-INSERT-SPIN"))
        self.assertIn("插入定位 scan", log)
        # 控制组:同页 D0=2 → 行2,不是行1(阶段粒度细分)
        raw = patch(raw_of("01-sr-insert-spin-k3"), {0xD0: 2})
        rc, log = evaluate_bytes_cli(raw)
        self.assertEqual((rc, last_status(log)), (0, "SR-MAXSCAN-SPIN"))

    def test_row2_maxscan_spin(self):
        rc, log = evaluate_cli(PAGES / "02-sr-maxscan-spin-k2.bin")
        self.assertEqual((rc, last_status(log)), (0, "SR-MAXSCAN-SPIN"))
        self.assertIn("early", log)

    def test_row3_lock_wait(self):
        rc, log = evaluate_cli(PAGES / "03-sr-lock-wait-k1.bin")
        self.assertEqual((rc, last_status(log)), (0, "SR-LOCK-WAIT"))
        self.assertIn("H-LOCK", log)

    def test_row4_pre_stage1_two_residue_provenances(self):
        rc, log = evaluate_cli(PAGES / "04-sr-pre-stage1-k4.bin")
        self.assertEqual((rc, last_status(log)), (0, "SR-PRE-STAGE1"))
        self.assertIn("第 3 个 oid 终值", log)   # k>1 残值(勘误注2)
        rc, log = evaluate_cli(PAGES / "05-sr-pre-stage1-k1-early.bin")
        self.assertEqual((rc, last_status(log)), (0, "SR-PRE-STAGE1"))
        self.assertIn("early", log)              # k=1 残值(勘误注3)

    def test_row5_unlock_hang(self):
        rc, log = evaluate_cli(PAGES / "06-sr-unlock-hang-k6.bin")
        self.assertEqual((rc, last_status(log)), (0, "SR-UNLOCK-HANG"))

    def test_row6_walk_gap(self):
        rc, log = evaluate_cli(PAGES / "07-sr-walk-gap-k3.bin")
        self.assertEqual((rc, last_status(log)), (0, "SR-WALK-GAP"))
        self.assertIn("第 4", log)

    def test_row7_walk_tail(self):
        rc, log = evaluate_cli(PAGES / "08-sr-walk-tail-all-returned.bin")
        self.assertEqual((rc, last_status(log)), (0, "SR-WALK-TAIL"))

    def test_row8_registration_passed(self):
        rc, log = evaluate_cli(PAGES / "09-registration-passed.bin")
        self.assertEqual((rc, last_status(log)), (0, "REGISTRATION-PASSED"))
        self.assertIn("M1-GAP-SEGMENT-A", log)

    def test_row9_defensive_vs_chain_empty_distinguished_by_ce(self):
        rc, log = evaluate_cli(PAGES / "10-sr-row9-d0-zero-defensive.bin")
        self.assertEqual((rc, last_status(log)), (0, "INCONCLUSIVE-UNLISTED"))
        self.assertIn("结构性不可达", log)
        rc, log = evaluate_cli(PAGES / "11-sr-chain-empty.bin")
        self.assertEqual((rc, last_status(log)), (0, "SR-CHAIN-EMPTY"))

    def test_row10_unlisted_never_invented(self):
        rc, log = evaluate_cli(PAGES / "12-sr-unlisted-ce0-d03.bin")
        self.assertEqual((rc, last_status(log)), (0, "INCONCLUSIVE-UNLISTED"))


class InstrumentNotEffective(unittest.TestCase):
    def test_four_new_zero_with_c5_3_is_rc3_defect(self):
        rc, log = evaluate_cli(PAGES / "30-neg-sr-not-effective.bin")
        self.assertEqual(rc, 3)
        self.assertIn("defect-branch: SR-NOT-EFFECTIVE", log)
        self.assertIn("仪器未生效", log)

    def test_c5_4_four_zero_is_row8_not_defect(self):
        # DESIGN 不可判定节只列 C5=3;行8 对 C5=4 无条件按 exp40 表处理。
        raw = patch(raw_of("09-registration-passed"),
                    {0xCE: 0, 0xCF: 0, 0xD0: 0, 0xD1: 0})
        rc, log = evaluate_bytes_cli(raw)
        self.assertEqual(rc, 0, log[-400:])
        self.assertEqual(last_status(log), "REGISTRATION-PASSED")
        self.assertNotIn("SR-NOT-EFFECTIVE", log)


class M0FourSlotLegality(unittest.TestCase):
    """M0-exp41 六锁逐条:红页 rc3 + 明细行,修复孪生页转绿。"""

    def test_each_lock_negative_and_positive_twin(self):
        twins = {
            "40-neg-ce-illegal": ({0xCE: 3}, "SR-INSERT-SPIN"),
            "41-neg-d0-illegal": ({0xD0: 2}, "SR-MAXSCAN-SPIN"),
            "42-neg-cf-va-out": ({0xCF: OIDP}, "SR-INSERT-SPIN"),
            "43-neg-ret-mark-no-d0-5": ({0xD0: 5}, "SR-WALK-GAP"),
            "44-neg-ce-no-cf": ({0xCF: OIDP}, "SR-INSERT-SPIN"),
            "45-neg-d0-no-d1": ({0xD1: OIDP}, "SR-INSERT-SPIN"),
        }
        for name, (fix, token) in twins.items():
            with self.subTest(page=name):
                rc, log = evaluate_cli(PAGES / f"{name}.bin")
                self.assertEqual(rc, 3, log[-400:])
                self.assertIn("M0-exp41", log)
                self.assertNotIn(f"branch: {token}", log)
                raw = patch(raw_of(name), fix)
                rc, log = evaluate_bytes_cli(raw)
                self.assertEqual(rc, 0, f"{name} twin: {log[-400:]}")
                self.assertEqual(last_status(log), token)

    def test_exp40_m0_locks_survive_under_exp41_key(self):
        # exp40 M0-5 配对锁在 exp41 键下仍须 firing(23-h1-pinned 破坏配对)
        raw = patch(raw_of("23-h1-pinned"), {0xC7: 2, 0xC8: 0})
        rc, log = evaluate_bytes_cli(raw)
        self.assertEqual(rc, 3)
        self.assertIn("M0-5", log)


class Exp40FamilyPreserved(unittest.TestCase):
    """exp40 判读族在 exp41 键下除 C5=3 细分外逐字保留。"""

    def test_preserved_tokens(self):
        cases = {
            "20-m1-register-hang-1": "M1-REGISTER-HANG",
            "21-m1-register-hang-2": "M1-REGISTER-HANG",
            "22-m1-fsadd-failed": "M1-FSADD-FAILED",
            "23-h1-pinned": "H1-PINNED",
            "24-post-flush-hang": "POST-FLUSH-HANG",
        }
        for name, token in cases.items():
            with self.subTest(page=name):
                rc, log = evaluate_cli(PAGES / f"{name}.bin")
                self.assertEqual((rc, last_status(log)), (0, token),
                                 log[-400:])

    def test_h1_needs_three_conditions_joint(self):
        # 控制组1:CA 仍递增(done=sub)→ M3-b,非 H1 原形
        raw = patch(raw_of("23-h1-pinned"), {0xCA: (12 << 32) | 12})
        rc, log = evaluate_bytes_cli(raw)
        self.assertEqual((rc, last_status(log)), (0, "M3-B-LOST-WAKEUP"))
        # 控制组2:末次等待已醒 → 三条件不联合,未列形态
        raw = patch(raw_of("23-h1-pinned"),
                    {0xC8: BP | 1, 0xCA: (6 << 32) | 6})
        rc, log = evaluate_bytes_cli(raw)
        self.assertEqual((rc, last_status(log)), (0, "INCONCLUSIVE-UNLISTED"))


class HygieneAndFixtureIntegrity(unittest.TestCase):
    """生成器卫生检查器与落盘夹具一致性 + SHA256SUMS 逐件实算判等。"""

    @classmethod
    def setUpClass(cls):
        spec = importlib.util.spec_from_file_location("gpp41", GEN)
        cls.gpp = importlib.util.module_from_spec(spec)
        sys.modules["gpp41"] = cls.gpp
        spec.loader.exec_module(cls.gpp)

    def test_every_rc0_page_passes_hygiene_or_registered(self):
        checked = 0
        for entry in self.gpp.PAGES:
            if entry["rc"] != 0 or entry["name"].startswith(
                    self.gpp.STRUCTURAL_PREFIXES):
                continue
            with self.subTest(page=entry["name"]):
                v = list(self.gpp.load_mother().hygiene_violations(
                    entry["payload"]))
                v += self.gpp.hygiene41_violations(entry["payload"])
                if entry["name"] in self.gpp.IMPOSSIBLE_REGISTERED:
                    self.assertTrue(v, "registered impossible page must violate")
                else:
                    self.assertEqual(v, [], f"{entry['name']}: {v}")
            checked += 1
        self.assertGreaterEqual(checked, 15)

    def test_impossible_set_is_exactly_registered(self):
        mother = self.gpp.load_mother()
        violators = set()
        for entry in self.gpp.PAGES:
            if entry["rc"] != 0 or entry["name"].startswith(
                    self.gpp.STRUCTURAL_PREFIXES):
                continue
            v = list(mother.hygiene_violations(entry["payload"]))
            v += self.gpp.hygiene41_violations(entry["payload"])
            if v:
                violators.add(entry["name"])
        self.assertEqual(violators, self.gpp.IMPOSSIBLE_REGISTERED)

    def test_landed_bins_match_generator_payloads(self):
        for entry in self.gpp.PAGES:
            path = PAGES / f"{entry['name']}.bin"
            self.assertTrue(path.exists(), f"夹具页缺失: {path}")
            raw = path.read_bytes()
            for s, want in entry["payload"].items():
                got = struct.unpack_from("<Q", raw, dec.MARKER_BASE + 8 * s)[0]
                self.assertEqual(got, want, f"{entry['name']} slot {hex(s)}")

    def test_sha256sums_bind_every_bin_with_real_digests(self):
        sums = {}
        for line in (PAGES / "SHA256SUMS").read_text().splitlines():
            sha, name = line.split()
            sums[name] = sha
        self.assertEqual(set(sums), {f"{n}.bin" for n in EXPECTED})
        for name, sha in sums.items():
            with self.subTest(page=name):
                raw = (PAGES / name).read_bytes()
                self.assertEqual(hashlib.sha256(raw).hexdigest(), sha)
                row = MATRIX[name[:-4]]
                self.assertEqual(row["sha256"], sha)
                self.assertEqual(row["size"], len(raw))


    def test_all_31_bins_are_git_tracked(self):
        """exp40 test_all_57_bins_are_git_tracked 同型:.gitignore *.bin
        曾吞掉 exp40 57 页致 CI fresh checkout FileNotFoundError。本锁
        钉 31 页全部被 git 跟踪;白名单
        !tests/fixtures/exp41-probe-pages/*.bin 是配套根因修复。
        红=任一页未跟踪,禁空集假绿。"""
        rel = "tests/fixtures/exp41-probe-pages"
        r = subprocess.run(
            ["git", "-C", str(REPO), "ls-files", "--", rel],
            capture_output=True, text=True)
        self.assertEqual(r.returncode, 0, r.stderr)
        tracked = {line for line in r.stdout.splitlines()
                   if line.endswith(".bin")}
        want = {f"{rel}/{name}.bin" for name in EXPECTED}
        self.assertEqual(len(want), PAGE_COUNT)
        missing = sorted(want - tracked)
        self.assertEqual(missing, [], f"未跟踪的夹具页: {missing}")


class PrefixGate(unittest.TestCase):
    """exp41 无草案哨兵:实测回填前缀,期望表生而全 final。"""

    def test_all_expected_rows_have_final_prefix(self):
        states = sorted({row["state"] for row in EXPECTED.values()})
        self.assertEqual(states, ["final"],
                         f"expected.tsv 含非 final 前缀状态 {states}")

    def test_matrix_prefixes_match_measured_constant(self):
        for name, row in MATRIX.items():
            with self.subTest(page=name):
                if name.startswith("64-"):
                    self.assertEqual(row["page_prefix"], "6e4dc340cd2e8f48")
                elif name.startswith("65-"):
                    self.assertEqual(row["page_prefix"], "1122334455667788")
                elif name.startswith("66-"):
                    self.assertEqual(row["page_prefix"], "eb1c6a3fe29ec73c")
                else:
                    self.assertEqual(row["page_prefix"], MEASURED_PREFIX)


if __name__ == "__main__":
    unittest.main(verbosity=2)