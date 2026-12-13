#!/usr/bin/env python3
"""exp-41 PROBE-GATE synthetic page matrix generator (landed).

Derived from tests/fixtures/exp40-probe-pages/gen_probe_pages.py (repo
HEAD 183193d, read-only). Repository stays read-only; reads the real
exp-40 candidate capture as the byte template (DESIGN device contract:
freshness baseline sha 76649042c6a32a36540f1ec28e24bef4c8a483ee6ffa89a8
e8670550ed56453c) and writes only into the staging output directory.

Layout (matches scripts/y35a/decode_y35a_page.py):
  PAGE_SIZE=69632, MARKER_BASE=0xF000, slot '<Q' at MARKER_BASE+8*s,
  Y35ACIN2@0x100, Y35ATL06@0xF000, Y35AXNU2@0x10000,
  PREFIX_OFFSET=0x10008, 19.2 MHz.

Criteria true source: evidence/device-runs/Y35A-EXP-20261213-41/DESIGN.md
(pre-registered nine-row table + three cursor errata notes; every
expected branch below is derived row-by-row from that table, never
invented). exp40 preserved-family pages keep the exp40 criteria text
(m0-m6-criteria.md v2 + compare-plan §2) via the mother classify().
classify41() is an independent transcription of the DESIGN table plus
the frozen value/pairing sets of the order-40 patch; --check regenerates
every page in memory and compares the declared expectation against
classify41() plus mechanical write-order hygiene, so an arithmetic
mistake fails loudly instead of producing a wrong page.

Prefix discipline: exp41 has no draft sentinel. The decoder constant
EXP41_KERNEL_PREFIX=468a4f48f01ea4e2 is the measured CI native backfill
(run 49086810539); pages land final on first generation. Reusing the
30B 9d63edf8680cdc46 or exp40 6e4dc340cd2e8f48 values as the matrix
prefix is forbidden.

Usage:
  python3 -I gen_probe_pages_exp41.py            # generate (final prefix)
  python3 -I gen_probe_pages_exp41.py --check    # verify only, 0 failures = pass
"""

import argparse
import hashlib
import importlib.util
import json
import os
import pathlib
import struct
import sys

# Real repo stays read-only down to bytecode caches: importing the
# mother generator must not leave a fresh .pyc inside the repo.
sys.dont_write_bytecode = True

HERE = pathlib.Path(__file__).resolve().parent
REPO = pathlib.Path(os.environ.get(
    "EXP41_REPO", str(HERE.parents[2])))
BASE = REPO / "evidence/device-runs/Y35A-EXP-20261212-40/captures/candidate-page.bin"
BASE_SHA = "76649042c6a32a36540f1ec28e24bef4c8a483ee6ffa89a8e8670550ed56453c"
MOTHER = REPO / "tests/fixtures/exp40-probe-pages/gen_probe_pages.py"
OUT = HERE

PAGE_SIZE = 69632
MARKER_BASE = 0xF000
PREFIX_OFFSET = 0x10008
TIMER_FREQ_HZ = 19_200_000

PREFIX_EXP30 = "eb1c6a3fe29ec73c"       # real, exp-30 candidate (old gen)
PREFIX_EXP41 = "468a4f48f01ea4e2"       # measured CI native backfill, exp41
PREFIX_EXP40 = "6e4dc340cd2e8f48"       # real, exp40 (wrong-prefix control)
PREFIX_UNMAPPED = "1122334455667788"    # outside every contract table

NEW_SLOTS = (0xC5, 0xC6, 0xC7, 0xC8, 0xCA, 0xCB, 0xCC, 0xCD)
EXP41_SLOTS = (0xCE, 0xCF, 0xD0, 0xD1)
EXP30B_SLOTS = (0x25, 0x26, 0x4D, 0x4E, 0x4F, 0x83, 0x84, 0x85,
                0x87, 0xBC, 0xBD, 0xBE, 0xBF, 0xC1, 0xC3, 0xC4)

BP = 0xFFFFFFE007123450   # 8-byte aligned kernel heap VA (exp40 A2/D1 window)
OIDP = 0xFFFFFFF0079AB120  # kernel-image VA (exp41 gates fixture anchor)
RET = 0x8000000000000000   # walk return mark on 0xCE
FAR_TICKS = 72_576_000
CNTPCT_AT_EXIT = 321144439000


def ca(sub, done):
    return (done << 32) | sub


def ov(b, o):
    d = dict(b)
    d.update(o)
    return d


# Chain-consistent base: exp30b 16-slot geometry (same values as the
# exp40 fixture generator base40) + bsd anchors + exp40 eight slots
# zero + exp41 four new slots zero. Template bytes come from the exp40
# candidate capture; every payload slot is overwritten on render.
def base41(over=None):
    p = {
        0x25: 2, 0x26: 321144419963,
        0x4D: 1, 0x4E: 1, 0x4F: 1,
        0x83: 50, 0x84: 900, 0x85: 50,
        0x86: 50016, 0x87: 50001,
        0x69: 50000, 0x6A: 50006,
        0xC3: 17, 0xC4: 17,
        0xBC: 50001, 0xBD: 1,
        0xBE: 321144439214 + FAR_TICKS,
        0xBF: CNTPCT_AT_EXIT + FAR_TICKS,
        0xC1: CNTPCT_AT_EXIT,
        0x5E: 0, 0x66: 0x66, 0x67: 0, 0x68: 0,
        0x6E: 0x6E, 0x6F: 0x6F, 0xBA: 1, 0xBB: 0,
        0xA2: 1, 0x61: 0, 0x63: 0,
        0x89: 321144419963, 0x88: 321125219981, 0x8E: 321144439214,
        0x6B: 72618586, 0x62: 50016, 0x64: 1,
        0xC0: 0,
        0xC5: 0, 0xC6: 0, 0xC7: 0, 0xC8: 0,
        0xCA: 0, 0xCB: 0, 0xCC: 0, 0xCD: 0,
        0xCE: 0, 0xCF: 0, 0xD0: 0, 0xD1: 0,
    }
    p.update(over or {})
    return p


# H1 first-scene base (exp40 preserved family), identical to mother H1.
H1 = {0xC5: 4, 0xC6: 0x11F, 0xC7: 3, 0xC8: BP,
      0xCA: ca(12, 9), 0xCB: 6, 0xCC: 2, 0xCD: 0}
# Post-flush base (exp40 preserved family), identical to mother POST.
POST = {0xC5: 4, 0xC6: 0x120, 0xC7: 3, 0xC8: BP | 1,
        0xCA: ca(12, 12), 0xCB: 7, 0xCC: 3, 0xCD: 0}

# Registration complete under the exp41 instrument: walk all 8 returned
# (0xCE return-mark 8), last register_oid stage cursor 5, resolved oidp
# written. Same geometry as the exp41 gates Exp40FamilyPreserved base.
REGDONE = {0xCE: RET | 9, 0xCF: OIDP, 0xD0: 5, 0xD1: OIDP}
# Early registration terminal state before the walk entered any oid:
# __sysctl_set left 0xD0=5 (erratum note 3), walk index still 0.
EARLY = {0xCE: 0, 0xCF: 0, 0xD0: 5, 0xD1: OIDP}


def sr(ce, d0, cf=OIDP, d1=OIDP, c5=3, extra=None):
    """SR scene: registration hang inside hfs_sysctl_register (0xC5=3,
    0xC6=0), walk at oid index ce with stage cursor d0."""
    p = base41({0xC5: c5, 0xCE: ce, 0xCF: cf, 0xD0: d0, 0xD1: d1})
    p.update(extra or {})
    return p


PAGES = []


def page(name, payload, rc, branch, note=""):
    PAGES.append({"name": name, "payload": payload, "rc": rc,
                  "branch": branch, "note": note})


# ---- DESIGN table rows 1-7: the exp41 experiment question (0xC5=3) ------
page("01-sr-insert-spin-k3", sr(3, 3), 0, "SR-INSERT-SPIN",
     "DESIGN 行1:C5=3 D0=3 CE=3(无返回标记),第 3 个 oid 停在插入定位 scan,H-SR 核心形态;CF/D1 钉死对象")
page("02-sr-maxscan-spin-k2", sr(2, 2), 0, "SR-MAXSCAN-SPIN",
     "DESIGN 行2:C5=3 D0=2 CE=2,OID_AUTO max-scan 自旋,与 early 全注册预期矛盾,先离线审 early 段")
page("03-sr-lock-wait-k1", sr(1, 1), 0, "SR-LOCK-WAIT",
     "DESIGN 行3:C5=3 D0=1 CE=1,已过版本检查/MALLOC 段,写锁等待实证(H-LOCK),锁持有者另查")
page("04-sr-pre-stage1-k4", sr(4, 5), 0, "SR-PRE-STAGE1",
     "DESIGN 行4/勘误注2:C5=3 D0=5 CE=4,k=4 已进入未达阶段1 store,残值 5 系第 3 个 oid 终值,禁单槽归因")
page("05-sr-pre-stage1-k1-early", sr(1, 5), 0, "SR-PRE-STAGE1",
     "DESIGN 行4/勘误注3:C5=3 D0=5 CE=1,k=1 残值 5 系 early __sysctl_set 注册终值,两态同判 SR-PRE-STAGE1")
page("06-sr-unlock-hang-k6", sr(6, 4), 0, "SR-UNLOCK-HANG",
     "DESIGN 行5:C5=3 D0=4 CE=6(无返回标记),插入已完成,挂在解锁段;离线审 lck_rw_unlock 路径")
page("07-sr-walk-gap-k3", sr(RET | 3, 5), 0, "SR-WALK-GAP",
     "DESIGN 行6:C5=3 D0=5 CE=0x8000...|3,第 3 个已返回,挂在第 4 个进入前(仪器缝隙)或 e->next 损坏")
page("08-sr-walk-tail-all-returned", sr(RET | 9, 5), 0, "SR-WALK-TAIL",
     "DESIGN 行7/勘误注5:C5=3 D0=5 CE=0x8000...|9,walk 9 个全返回但 C5 未写 4,挂在 walk 返回到 S1 写 4 之间")

# ---- DESIGN table row 8 + row 9 + row 10 ---------------------------------
page("09-registration-passed", base41(ov({0xC5: 4}, REGDONE)), 0,
     "REGISTRATION-PASSED",
     "DESIGN 行8:C5=4 注册全过,exp40 M1 表 C5=4 行=M1-GAP-SEGMENT-A 映射 REGISTRATION-PASSED;禁归因观测本身(R6)")
page("10-sr-row9-d0-zero-defensive", sr(2, 0), 0, "INCONCLUSIVE-UNLISTED",
     "DESIGN 行9/勘误注3:D0=0 且 C5=3 结构性不可达(early 已写 5),防御条目判 INCONCLUSIVE-UNLISTED;先怀疑页代混读或仪器缺陷")
page("11-sr-chain-empty", sr(0, 5), 0, "SR-CHAIN-EMPTY",
     "DESIGN 行9 等价证据:D0=5(early 终值)且 CE=0,从未进首个 oid,构造器链空/首指针损坏;与 SR-PRE-STAGE1 以 CE 区分")
page("12-sr-unlisted-ce0-d03", sr(0, 3), 0, "INCONCLUSIVE-UNLISTED",
     "DESIGN 行10:M0 合法但未列组合(CE=0 walk 未进入而 D0=3 阶段游标在 register 中段),禁现场发明解释")

# ---- exp40 preserved family under the exp41 key (0xC5 != 3) -------------
# Registration-complete geometry REGDONE for every c5=4 scene; c5 in
# {0,1,2,0xE5} scenes carry EARLY (D0=5 D1 written, CE=0 CF=0).
page("20-m1-register-hang-1", base41(ov({0xC5: 1}, EARLY)), 0,
     "M1-REGISTER-HANG",
     "exp40 M1 保留:C5=1 且 C6=0,挂在 vfs_fsadd 调用内;walk 未进入,D0=5 系 early 终值")
page("21-m1-register-hang-2", base41(ov({0xC5: 2}, EARLY)), 0,
     "M1-REGISTER-HANG",
     "exp40 M1 保留:C5=2 且 C6=0,挂在 hfs_init_zones 调用内;D0=5 系 early 终值")
page("22-m1-fsadd-failed", base41(ov({0xC5: 0xE5, 0x68: 0xEF000006}, EARLY)), 0,
     "M1-FSADD-FAILED",
     "exp40 M1 保留:C5=0xE0|ret vfs_fsadd 失败但循环继续,0x68 已写 ENODEV")
page("23-h1-pinned", base41(ov(H1, REGDONE)), 0, "H1-PINNED",
     "exp40 §2 行1 保留:CC=2 + C8 未醒 + CA 停滞(sub-done=3>=2)三条件联合;注册全过几何 REGDONE")
page("24-post-flush-hang", base41(ov(POST, REGDONE)), 0, "POST-FLUSH-HANG",
     "exp40 §2 行3 保留:CC=3 + 0x67/0x68 双 0,flush 已完成仍不返回;注册全过几何 REGDONE")

# ---- instrument not effective (DESIGN 不可判定节,scope pinned C5=3) ----
page("30-neg-sr-not-effective", base41({0xC5: 3}), 3, "-",
     "DESIGN 不可判定节:四新槽全零而 C5=3,仪器未生效(SR-NOT-EFFECTIVE),先审 patch 是否进链/宏是否编译;rc3 无第二枪")

# ---- M0-exp41 six locks (rc3, value sets + pairing from frozen patch) ----
page("40-neg-ce-illegal", sr(10, 3), 3, "-",
     "M0-exp41 锁1:CE=10 越出 {0..9}∪{0x8000...|k,k∈1..9}(勘误注5:9 已合法,负例边界移 10)")
page("41-neg-d0-illegal", sr(2, 6), 3, "-",
     "M0-exp41 锁2:D0=6 越出阶段游标 {0..5}")
page("42-neg-cf-va-out", sr(2, 3, cf=0x1234), 3, "-",
     "M0-exp41 锁3:CF=0x1234 不在内核映像 VA 窗口(oid 指针硬合法集,非 exp40 sanity 软标注)")
page("43-neg-ret-mark-no-d0-5", sr(RET | 2, 2), 3, "-",
     "M0-exp41 锁4:CE 已打返回标记而 D0=2!=5,register 已返回必过解锁写 5")
page("44-neg-ce-no-cf", sr(2, 3, cf=0), 3, "-",
     "M0-exp41 锁5:CE=2 非零而 CF=0,walk 索引在场而 oid 指针缺失")
page("45-neg-d0-no-d1", sr(2, 3, d1=0), 3, "-",
     "M0-exp41 锁6:D0=3 非零而 D1=0,阶段 1 已写而 new_oidp 缺失")

# ---- reserved / structural negatives -------------------------------------
page("60-neg-canary-c0", base41(ov(sr(3, 3), {0xC0: 0xDEAD})), 2,
     "RESERVED_SLOT_VIOLATION", "金丝雀 0xC0 被写,rc2 先于一切判读")
page("61-neg-bad-size", sr(3, 3), 1, "-", "69631 字节,长度校验拒绝")
page("62-neg-tail-magic", sr(3, 3), 1, "-", "尾标 Y35ATL06 破坏")
page("63-neg-xnu-magic", sr(3, 3), 1, "-", "xnu 标 Y35AXNU2 破坏")
page("64-neg-wrong-prefix-exp40", sr(3, 3), 1, "-",
     "页前缀 exp40 6e4dc340cd2e8f48,与 --expect-kernel-prefix 给出的 exp41 前缀不等")
page("65-neg-unmapped-prefix", sr(3, 3), 1, "-",
     "页前缀 1122334455667788 在契约表外,即使与期望前缀一致也无条件 rc1 fail-closed")
_old = {s: 0 for s in EXP30B_SLOTS}
_old.update({0x83: 40000, 0x62: 50016, 0x64: 1, 0x69: 39195, 0x6A: 50006,
             0x86: 50016, 0x88: 321125219981, 0x8E: 321144439214,
             0x66: 0x66, 0x6E: 0x6E, 0x6F: 0x6F, 0xBA: 1, 0xA2: 1,
             0x68: 0xEF000013, 0x89: 321144419963, 0x6B: 72618586})
page("66-neg-old-contract-0x83", _old, 2, "RESERVED_SLOT_VIOLATION",
     "旧页代 exp-30 前缀下 0x83 仍是保留槽,非零即 rc2(保留集按页代作用域)")


# ---------------------------------------------------------------------------
# Independent criteria transcription. DESIGN.md pre-registered table for
# the 0xC5=3 family + the frozen order-40 patch value/pairing sets; the
# exp40 preserved family delegates to the mother generator's classify()
# (criteria-text transcription, m0-m6-criteria.md v2 + compare-plan §2).
# Written from the criteria text, not from the decoder implementation;
# the --check comparison is the cross-verification between the two.
# ---------------------------------------------------------------------------
def slot(p, s):
    return p.get(s, 0)


def load_mother():
    spec = importlib.util.spec_from_file_location("gpp40_mother", MOTHER)
    mod = importlib.util.module_from_spec(spec)
    sys.modules["gpp40_mother"] = mod
    spec.loader.exec_module(mod)
    return mod


def ce_legal(v):
    if 0 <= v <= 9:
        return True
    return (v & RET) != 0 and 1 <= (v & 0x7FFFFFFFFFFFFFFF) <= 9 \
        and (v >> 32) == 0x80000000


def ptr_legal(v):
    # oid structs live in the kernel image (__sysctl_set linker set /
    # static tables), hard value set from the frozen contract, not the
    # exp40 M0-8 soft sanity annotation.
    return v == 0 or 0xFFFFFFF000000000 <= v <= 0xFFFFFFF0FFFFFFFF


def m0_exp41_failures(p):
    f = []
    ce, cf, d0, d1 = (slot(p, s) for s in EXP41_SLOTS)
    if not ce_legal(ce):
        f.append("M0-exp41 CE")
    if d0 not in (0, 1, 2, 3, 4, 5):
        f.append("M0-exp41 D0")
    if not ptr_legal(cf):
        f.append("M0-exp41 CF")
    if not ptr_legal(d1):
        f.append("M0-exp41 D1")
    if (ce & RET) != 0 and d0 != 5:
        f.append("M0-exp41 ret-mark needs D0=5")
    if ce != 0 and cf == 0:
        f.append("M0-exp41 CE implies CF")
    if d0 != 0 and d1 == 0:
        f.append("M0-exp41 D0 implies D1")
    return f


def classify41(p, mother):
    """Return (rc, token) from the DESIGN table text alone. Structural /
    reserved / old-generation negatives are asserted by the CLI layer
    and skipped by the caller, same discipline as the mother."""
    c5 = slot(p, 0xC5)
    ce, cf, d0, d1 = (slot(p, s) for s in EXP41_SLOTS)
    # DESIGN 不可判定节: scope pinned to C5=3, all four new slots zero.
    if c5 == 3 and ce == 0 and cf == 0 and d0 == 0 and d1 == 0:
        return 3, "SR-NOT-EFFECTIVE"
    if m0_exp41_failures(p):
        return 3, "INCONCLUSIVE-INSTRUMENT"
    if c5 == 3:
        k = ce & 0x7FFFFFFFFFFFFFFF
        ret_marked = (ce & RET) != 0
        if not ret_marked and 1 <= k <= 9:
            if d0 == 3:
                return 0, "SR-INSERT-SPIN"      # DESIGN 行1
            if d0 == 2:
                return 0, "SR-MAXSCAN-SPIN"     # DESIGN 行2
            if d0 == 1:
                return 0, "SR-LOCK-WAIT"        # DESIGN 行3
            if d0 == 5:
                return 0, "SR-PRE-STAGE1"       # DESIGN 行4(勘误注2/3)
            if d0 == 0:
                return 0, "INCONCLUSIVE-UNLISTED"  # DESIGN 行9 防御条目
        if d0 == 4:
            return 0, "SR-UNLOCK-HANG"          # DESIGN 行5
        if ret_marked and d0 == 5:
            if 1 <= k <= 8:
                return 0, "SR-WALK-GAP"         # DESIGN 行6
            if k == 9:
                return 0, "SR-WALK-TAIL"        # DESIGN 行7
        if ce == 0 and d0 == 5:
            return 0, "SR-CHAIN-EMPTY"          # DESIGN 行9 等价证据
        return 0, "INCONCLUSIVE-UNLISTED"       # DESIGN 行10
    # Every other C5 (incl. 4): exp40 adjudication verbatim; exp40 M0/M6
    # failures pass through as rc3. DESIGN 行8: c5=4 landing on the
    # exp40 M1-GAP-SEGMENT-A row maps to REGISTRATION-PASSED.
    rc, token = mother.classify(p)
    if rc == 0 and c5 == 4 and token == "M1-GAP-SEGMENT-A":
        return 0, "REGISTRATION-PASSED"
    return rc, token


# Mechanical write-order hygiene for the four new slots, derived from
# the frozen patch store order (:4392/:4393/:4396 walk, :206/:207 and
# :212/:239/:257/:262/:263 register stages) + DESIGN errata notes.
# F1-F4 duplicate the M0 pairing locks (same discipline as mother
# E1/E5/E6); F5/F6 add walk-vs-register sequencing; F7 registers the
# structurally-unreachable defensive page (erratum note 3).
def hygiene41_violations(p):
    v = []
    c5 = slot(p, 0xC5)
    ce, cf, d0, d1 = (slot(p, s) for s in EXP41_SLOTS)
    if ce != 0 and cf == 0:
        v.append("F1: CE!=0 requires CF!=0 (walk entry stores both)")
    if d0 != 0 and d1 == 0:
        v.append("F2: D0!=0 requires D1!=0 (stage1 stores both)")
    if (ce & RET) != 0 and d0 != 5:
        v.append("F3: return mark requires D0==5 (unlock precedes return)")
    if not ce_legal(ce) or d0 not in (0, 1, 2, 3, 4, 5) \
            or not ptr_legal(cf) or not ptr_legal(d1):
        v.append("F4: value sets")
    if c5 == 4 and d0 != 5:
        v.append("F5: C5==4 implies last register_oid completed (D0==5)")
    if (ce & RET) != 0 and c5 not in (3, 4):
        v.append("F6: return mark requires walk entered (C5 in {3,4})")
    if c5 == 3 and d0 == 0 and not (ce == 0 and cf == 0 and d1 == 0):
        v.append("F7: D0==0 with C5==3 structurally unreachable "
                 "(early registration wrote 5, erratum note 3)")
    return v


IMPOSSIBLE_REGISTERED = {"10-sr-row9-d0-zero-defensive"}
STRUCTURAL_PREFIXES = ("61-", "62-", "63-", "64-", "65-", "66-")


def render(entry, prefix, raw_base):
    payload = entry["payload"]
    name = entry["name"]
    buf = bytearray(raw_base)
    for s, val in payload.items():
        struct.pack_into("<Q", buf, MARKER_BASE + 8 * s, val)
    pr = prefix
    if name.startswith("64-"):
        pr = PREFIX_EXP40
    elif name.startswith("65-"):
        pr = PREFIX_UNMAPPED
    elif name.startswith("66-"):
        pr = PREFIX_EXP30
    buf[PREFIX_OFFSET:PREFIX_OFFSET + 8] = bytes.fromhex(pr)
    if name.startswith("62-"):
        buf[MARKER_BASE:MARKER_BASE + 8] = b"Y35ATL0X"
    if name.startswith("63-"):
        buf[0x10000:0x10008] = b"Y35AXNUX"
    if name.startswith("61-"):
        buf = buf[:-1]
    return bytes(buf)


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--prefix", default=PREFIX_EXP41,
                    help="exp41 kernel prefix; defaults to the measured "
                         "CI native constant (no draft sentinel exists)")
    ap.add_argument("--check", action="store_true",
                    help="regenerate in memory and verify only")
    ap.add_argument("--out", default=str(OUT))
    args = ap.parse_args()
    prefix = args.prefix.lower()
    if len(prefix) != 16 or any(ch not in "0123456789abcdef" for ch in prefix):
        print(f"prefix must be 16 hex chars, got {args.prefix!r}", file=sys.stderr)
        return 1
    if prefix in ("9d63edf8680cdc46", "6e4dc340cd2e8f48"):
        print("refusing the 30B/exp40 prefix for exp41 (DESIGN device "
              "contract, generation discrimination)", file=sys.stderr)
        return 1
    out = pathlib.Path(args.out)

    raw = BASE.read_bytes()
    if len(raw) != PAGE_SIZE:
        print(f"base is {len(raw)} bytes, expected {PAGE_SIZE}", file=sys.stderr)
        return 1
    if hashlib.sha256(raw).hexdigest() != BASE_SHA:
        print("base template sha mismatch (frozen exp-40 candidate)", file=sys.stderr)
        return 1
    mother = load_mother()

    failures = 0
    rows = []
    state = "final" if prefix == PREFIX_EXP41 else "custom"
    for entry in PAGES:
        p = entry["payload"]
        name = entry["name"]
        data = render(entry, prefix, raw)
        if name.startswith(STRUCTURAL_PREFIXES):
            pass
        elif name.startswith("60-"):
            if slot(p, 0xC0) == 0:
                failures += 1
                print(f"CANARY FAIL {name}: canary page must pollute 0xC0")
        else:
            rc, token = classify41(p, mother)
            if rc != entry["rc"] or (entry["branch"] != "-" and token != entry["branch"]):
                failures += 1
                print(f"CLASSIFY FAIL {name}: declared rc={entry['rc']} "
                      f"branch={entry['branch']} got rc={rc} token={token}")
            if entry["rc"] == 0:
                hv = list(mother.hygiene_violations(p))
                hv += hygiene41_violations(p)
                if name in IMPOSSIBLE_REGISTERED:
                    if not hv:
                        failures += 1
                        print(f"HYGIENE FAIL {name}: registered impossible "
                              "page no longer violates")
                elif hv:
                    failures += 1
                    print(f"HYGIENE FAIL {name}: {hv}")
        sha = hashlib.sha256(data).hexdigest()
        if not args.check:
            out.mkdir(parents=True, exist_ok=True)
            (out / f"{name}.bin").write_bytes(data)
        rows.append({"page": name, "rc": entry["rc"], "branch": entry["branch"],
                     "sha256": sha, "size": len(data),
                     "page_prefix": data[PREFIX_OFFSET:PREFIX_OFFSET + 8].hex()
                     if len(data) >= PREFIX_OFFSET + 8 else "",
                     "note": entry["note"], "prefix_state": state})

    if not args.check:
        out.mkdir(parents=True, exist_ok=True)
        with (out / "expected.tsv").open("w") as fh:
            fh.write("page\texp_rc\tprimary_token\taux_or_note\tprefix_state\n")
            for r in rows:
                fh.write(f"{r['page']}\t{r['rc']}\t{r['branch']}\t"
                         f"{r['note']}\t{r['prefix_state']}\n")
        with (out / "SHA256SUMS").open("w") as fh:
            for r in rows:
                fh.write(f"{r['sha256']}  {r['page']}.bin\n")
        with (out / "probe-matrix.tsv").open("w") as fh:
            cols = ["page", "rc", "branch", "prefix_state", "sha256", "size",
                    "page_prefix", "note"]
            fh.write("\t".join(cols) + "\n")
            for r in rows:
                fh.write("\t".join(str(r[c]) for c in cols) + "\n")
        (out / "probe-matrix.json").write_text(json.dumps(rows, indent=1))
        print(f"wrote {len(rows)} pages, prefix={prefix} ({state})")
    print(f"predicate failures: {failures}")
    return 1 if failures else 0


if __name__ == "__main__":
    raise SystemExit(main())