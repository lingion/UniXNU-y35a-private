# Y35A exp-42 linked gate（离线派生,2026-12-14T0202Z）

本目录是 exp41 母本 linked-gate 的 exp42 派生三件套 + 本机实测证据。离线派生完成后随成对笔首次落库;push/dispatch 按 SOP 闸门另行执行。work/ 整体 untracked(照母门模式),负控与基线 raw 大件不入库。

## 派生谱系

- 母本: `evidence/gates/2026-12-13T0902Z-exp41/gen_linked_gate_exp41.py`
  (sha256 `d79dcca9f301e0ddc1cf90c17c6d4d6c9b2321e7d1b2d345345990ab5900d7b2`, 191124 B, 3970 行, 只读)。
- 派生: `gen_linked_gate_exp42.py` — 整体结构照抄母本(解析三层钉、raw/b4/b4x/island/data-shift/mov-line 判等机、fired==pinned 纪律、identity header、selftest、argv[3] 强制基线 macho),所有 exp41 钉值换成 exp42 实测值。orders 0..41 的继承补丁字节相等沿用;唯一实验变量 = idempotent guard patch。**门终稿 sha256 `44dc88d8d7ced69ae7069029e073753010f9aa50e7b7c6044ec8c724690be9b7`**(scatter/island 重钉后定稿,契约 GATE_SHA256 同值钉定)。
- workflow: `.github/workflows/y35a-linked-gate-exp42.yml`(279 行,本批落库,母本 workflow 未动)。
- 比较基线变更: exp42 的 comparison baseline = **exp41 candidate**(run 49086810539, disasm sha `35dde762a84d354a71d069a4938d61c3c98c618ffa249c0a42d1a6181d8a3324`)。CI checkout 下 raw `.disasm` 被 gitignore,门禁在 `work/exp41-baseline.disasm` 缺失时从母本已入库 xz(`../2026-12-13T0902Z-exp41/exp41-candidate-stripped.disasm.xz`, sha `246939ffed1197c555769a9aa4a03d696483797f589765b7981e0409375db53f`, 9769164 B;解压 98355430 B)派生,xz sha+size 与解压 sha+size 四重钉,fail-closed。exp31-baseline 保留为五键 manifest 中的字节相等历史档案锚,不是第六钉。

## exp42 实测钉值(已实算部分)

- candidate native run **49185493956**, head `9de279096d33eea9890d6a1efebcece3161da3ab`;artifact `unixnu-kernel-49185493956` id `16706740961` digest `sha256:0dbe6efd70548421c534531867f0f2040f5a0025e42d54f4f59294f6b3e7b689`(expired=false,gh api 实测)。
- candidate kernel macho sha256 `7566d8da7f2f9c0321cc9f48bc2ab801a9871d2f709b3e45c8a67b0edd427cf7`(13434992 B),`EXP41_KERNEL_PREFIX` 合同名保留,exp42 前缀 `7566d8da7f2f9c03`。
- baseline macho sha256 `468a4f48f01ea4e22e2c87dbf33fea20661640fd6b167b6c7c3d2b151b954d36`(13434992 B);artifact digest `sha256:fce5aeeaab89e71dc5e7bf24e9eb87e46721b3e9c86a7911b90252583374b03d`。
- package crossref: **PENDING**。exp42 PACKAGE run 尚未 dispatch;run 49190472498 为 plan-only(validate success、package 全 skipped、artifact total_count=0),禁止引用。LINKED-GATE CI 绿后于新尖重建 native、dispatch package,G3 收讫后回填 binding crossref 三元。
- idempotent patch: `patches/xnu/native-y35a-sysctl-idempotent-v1.patch` sha `8bbba3e647421acb33e39a938c63f1f656e467f2f517246d9b7963352b612d1c`(1069 B,25 行);单文件 `bsd/hfs/hfs_vfsutils.c` 单 hunk `@@ -4391,7 +4391,20 @@`(净 +13 行);hunk shift set `{0,13}`。
- guard 位点实测(measure-exp42-prep2.json): `_hfs_sysctl_register` 40 -> 46 insns(+6 = +0x18 B),函数基址不变 `0xfffffff00757024c`;`ldr x0,[x19]` 后插 `ldr w8,[x0,#16]`(oid_number)+ `cmn w8,#1`(OID_AUTO==-1)+ `b.eq 0x5702d0`;非 AUTO 路径 `cbnz x8,0x5702dc` 或 `b 0x570288`。`_sysctl_register_oid` 116 -> 116 normalized_equal True,基址 `0x5bcf44` -> `0x5bcf5c`(+0x18)。
- parse pins: baseline 27655 funcs / 1668182 insns(母门 exp41 candidate 钉直接继承,selftest 实证);candidate 27655 / 1668188(baseline+6 guard 指令机械推导,**census-exp42.json 已收讫确认为 measurement of record**);empty 符号集双侧 `(_ResetHandlerData, _SleepToken)`。负控三钉不变(exp29 26862/1583615;exp28 26872/1587605;exp27 26872/1587541)。

## PINS-exp42.json 每键来源

| 键 | 角色 | uncompressed sha256 (size) | xz sha256 (size) | 来源 |
|---|---|---|---|---|
| exp29-27132c2-kernel.disasm.xz | 负例 | `cd313a41dcc7ae46…`(93533148) | `47cd5bdd9854275a…`(9361264) | 母本共享 disasm-pins blob,字节相等继承 |
| exp28-ac3bd64-kernel.disasm.xz | 负例 | `6b2c1d0f9679a629…`(77108050) | `80067e82df68e182…`(8266884) | 同上 |
| exp27-c77051a-kernel.disasm.xz | 负例 | `899aef6fb0ccecaa…`(77104988) | `c966155e0c56375d…`(8274420) | 同上 |
| exp31-baseline.disasm.xz | exp31 历史档案锚(非比较基线) | `04d2dd5c55436098…`(98323385) | `7d5dca5965af4775…`(9737396) | exp-31 package kernel.macho(run 48378178888),与 exp41 母本 blob 字节相等验证 |
| exp42-candidate-stripped.disasm.xz | exp42 candidate(去路径行) | `2af47fdff31d2b03…`(98355874) | `2c50786384c95469…`(9753352) | run 49185493956 macho,本机 xcrun objdump -d(Apple LLVM 14.0.3 著作方言)实算;xz 本机 lzma FORMAT_XZ preset 6 生成,往返判等 |

完整 sha 见 `PINS-exp42.json`。xz 方言诚实标注: exp42 xz 为**本机方言生成**;方言探针沿用母本实测结论(preset 6 能把母本 exp31 raw 压回字节相等的母本 xz)。

## 28 槽 census(exp41->exp42 重测,census-exp42.json 为 measurement of record)

真源: `scripts/y35a/decode_y35a_page.py` 的 `EXP41_INSTRUMENTATION_SLOTS`(合同名保留;门禁以 AST 字面量提取做集合相等交叉核验,不 import 不执行;当前文件 sha `b5d6dfaa4e7b41a431f35fa7882182a33de8768ec229fba8f2df7720fe4d20f6`,sha 不钉、集合钉)+ `evidence/device-runs/Y35A-EXP-20261214-42/DESIGN.md`。

- 合同槽集 = exp40 的 24(16 个 30b 槽 NEW_SLOTS + 8 个 exp40 槽 EXP40_INHERITED_SLOTS)+ EXP41_NEW 4: `0xCE/0xCF -> _hfs_sysctl_register`,`0xD0/0xD1 -> _sysctl_register_oid`,共 28。7 个继承槽 INHERITED_SLOTS(0x61/62/63/64/69/6A/6B)另行双侧判定,不计入 28 合同槽。
- **方向变更**: exp42 零新 store,28 槽全部 BOTH_SIDES。EXP41_NEW 四槽在 exp41 baseline 映像已 present(exp41 candidate 即 exp42 baseline),candidate-only 方向断言改为双侧(镜像级+宿主级双查)。
- census 已收讫: `work/census-exp42.json`(75107 B / 3843 换行 / sha256 `0584753767021f829798db83eb99cf1b221554c8f1f6e2de43232369a02498d0`)。实测: slot_census candidate_present==baseline_present 同 28 槽集合,candidate_only/baseline_only/双侧 absent 全空,0xC0 双侧 False;closure added/deleted 空(exempt_count 40);cold_uniform={};segment_delta 全零;parse_pins candidate 27655/1668188、baseline 27655/1668182;guard_host `_hfs_sysctl_register` 40->46;checked 27613;unclassified 唯一 `_sha1_compress::raw: non-uniform address drift {0, 32}`(与 scatter 重钉 +0x20 交叉一致);mother/stripped/baseline 三 sha 与本 README 钉值判等。

## 与母本的差异表(已实测项)

| 项 | 母本 exp41 | exp42 派生 | 依据 |
|---|---|---|---|
| 比较基线 | exp40 candidate | exp41 candidate(母门 xz 派生,fail-closed) | 任务钉值 |
| 实验补丁绑定 | order-41 register-probe(6b49ec7b,两文件三/五 hunk) | idempotent guard(8bbba3e6,单文件单 hunk {0,13}) | patch 字节 shasum 实测 |
| 槽方向 | EXP41_NEW 四槽 candidate-only | 28 槽全 BOTH_SIDES(镜像级+宿主级) | exp41 baseline 已带四槽 |
| cold 表 | order-41 hunk 集 {0,19,26},3 符号各 +19 | idempotent hunk 集 {0,13},**实测空表**: 三 cold 符号 __LINE__ 2106/2132/3548/3549 全部位于 guard hunk 旧起始行 4391 之前,+13 不波及,census cold_uniform={} 确认;HFS_VFSUTILS_COLD_13=() 空表,fired==pinned 空表纪律保留 | census-exp42.json + 第四跑 |
| DIALECT17_WHITELIST | exp41 19 条 | 14 条非 smc 锚点原位判等(word 匹配+op14 unknown);5 条 d4000003 smc 全部 +0x20 重锚: 0076bc5b4->5d4、6b4->6d4、8e0->900、998->9b8、9b8->9d8(9b8 在新旧两集合都在,五条全换非四条) | measure-exp42-prep2.json |
| PARSE_PINS candidate | 1668182 | 1668188(baseline+6,census 已确认) | census-exp42.json |
| ISLAND/RAW_SCATTER 钉 | 母门 2 行 island(_bsd_init 637/638 +0x100)/5 行 scatter(_sha1_compress) | **已按 fired 实测重钉**: scatter 5 行 candidate 目标各 +0x20(1039 eacc->eaec、1123 e9cc->e9ec、1163 ea18->ea38、1174 e8f4->e914、1178 eafc->eb1c,全 0xfffffff00766exxx);island 637 760214->760234、638 75fa78->75fa98。baseline 目标==母门 candidate 目标(身份等式);guard +0x18 文本增长跨 32 字节对齐边界,drift {0,0x20} 与 census unclassified {0,32} 交叉一致 | 第二/三跑红样本 fired + census |
| identity header | order41 单行 | idempotent 单行;gicv1/sgi/order33/order35 绑定保留 | 结构派生 |
| 解码器合同 | AST 提取 EXP41_INSTRUMENTATION_SLOTS | 同一合同名同一集合,selftest 28 槽 set-equal 已实证 | 本机 selftest 第四跑全绿 |

## PENDING-CI(本机禁伪绿)

1. **LLVM-17 stripped 判等**: workflow 里 re-disassemble(Xcode 16.4, macos-15-intel)后与冻结 stripped 钉的逐字节比较,只能 CI 收口。本机 objdump 是 Apple LLVM 14.0.3(著作方言),本机 gate 全绿不构成 CI 方言判等。
2. **DIALECT17_WHITELIST 5 条 smc 重锚**: exp42 地址已按本机实测换入(+0x20),LLVM-17 在这些地址的实际渲染需 CI failure-sample 复核(PENDING-CI-reanchor);不命中即 fail-closed,凭样本重著,禁盲放宽。
3. **LLVM-17 -t `.hidden` 前缀剥离**: 母本规则继承,runner 样本上传后裁决。
4. **workflow 全链**(artifact digest 解析、五钉布置、binding json、上传): 未 dispatch,全部 PENDING-CI。
5. **package crossref 回填**: exp42 PACKAGE G3 收讫后以独立笔回填 workflow binding 行与契约测试第 11 测。

## 本机验证入口

- selftest: `python3 -I gen_linked_gate_exp42.py --selftest`(第四跑全绿:负控三镜像 15/15 sites 拒+35 槽全缺;order33-delegation OK;exp41-baseline-sha 35dde762 pinned;双侧 parse 27655/1668188 与 27655/1668182/2 empty;exp31-archive OK;idempotent-line-deltas {'bsd/hfs/hfs_vfsutils.c': 13};cold-shift-exempt 空表;decoder-contract 28 槽 set-equal)。
- 正式门禁(本机著作方言): `python3 -I gen_linked_gate_exp42.py <prep>/exp42-candidate.macho <out> <prep>/exp41-baseline.macho`(argv[3] 强制)。**第四跑正式路径 rc=0 全绿**(scatter/island 重钉后定稿;28 槽双侧、closure 27655/27655+40 exempt、untouched 27628、CHECKPOINT 158/158、b4 268 函数 319 行 {0x18:250,0x20:69}、b4x/mov-line/data-shift 全 0)。第二跑 scatter 红、第三跑 island 红即重钉依据,历史红样本不改写。
- census/measure 驱动与结果: `/Users/lingion_k/unixnu-offline-scratch/exp42-linked-scripts/census_exp42.py`、`measure_exp42_prep2.py`;两件结果已复制进本目录 work/ 且 sha 判等: `measure-exp42-prep2.json`(11259 B/658 换行/sha `ec6300741ab3907f81daed7e8d51626306f84732031b5b865679b0529e8ac39d`)、`census-exp42.json`(75107 B/3843 换行/sha `0584753767021f829798db83eb99cf1b221554c8f1f6e2de43232369a02498d0`)。work/ 整体 untracked,照母门模式。

## 契约测试本机实测

- `tests/test_y35a_linked_gate_exp42_normalize.py`: 417 passed(GATE_SHA256 钉 44dc88d8;红绿循环收口:宿主缺失臂方向修正、exp40 残留措辞对门实测句重锚、PARSE_PINS 双侧、whitelist 五 smc +0x20、EXP42_WORKTREE 环境名)。
- `tests/test_y35a_linked_gate_exp42_workflow.py`: 11 passed + 7 subtests(crossref PENDING 行锁,G3 收讫后独立笔回填)。

## 解码器 sha 漂移备注

母本时代记录的 decoder sha(`8680e523…`)与当前 tracked 文件实测 sha(`b5d6dfaa…`)不同 — decoder 独立演进(exp42 变体第六键批已合并)。门禁按设计不钉 decoder sha,只钉槽集合合同;集合相等交叉核验在 selftest 与正式路径各跑一次。