# Y35A exp-43 linked gate（离线派生,2026-12-14T2341Z）

本目录是 exp42 母本 linked-gate 的 exp43 派生三件套 + 本机实测证据。离线派生完成后随成对笔首次落库;push/dispatch 按 SOP 闸门另行执行。work/ 整体 untracked(照母门模式),负控与基线 raw 大件不入库。

## 派生谱系

- 母本: `evidence/gates/2026-12-14T0202Z-exp42/gen_linked_gate_exp42.py`
  (sha256 `44dc88d8d7ced69ae7069029e073753010f9aa50e7b7c6044ec8c724690be9b7`, 193080 B, 3993 行, 只读)。
- 派生: `gen_linked_gate_exp43.py` — 整体结构照抄母本(解析三层钉、raw/b4/b4x/island/data-shift/mov-line 判等机、fired==pinned 纪律、identity header、selftest、argv[3] 强制基线 macho),所有 exp42 钉值换成 exp43 实测值。orders 0..41 的继承补丁字节相等沿用;实验变量 = **双补丁**: order-42 pthread-shim-null-guard(行为变更)+ order-43 launchd-window-probe(纯 store 观测)。**门终稿 sha256 `a78b10110a619b96de07108009a908bcf94583645fb808f712bacfb0009829bb`**(2026-12-15 09:24 shasum 实测,census/measure 全部收口后定稿;契约 GATE_SHA256 同笔同值钉定)。
- workflow: `.github/workflows/y35a-linked-gate-exp43.yml`(295 行,本批落库,母本 workflow 未动)。
- 比较基线变更: exp43 的 comparison baseline = **exp42 candidate**(run 49185493956, disasm sha `2af47fdff31d2b03531f902d82fb66058c2e1cb7f3c4d4dbea41aaef36720382`)。CI checkout 下 raw `.disasm` 被 gitignore,门禁在 `work/exp42-baseline.disasm` 缺失时从母本已入库 xz(`../2026-12-14T0202Z-exp42/exp42-candidate-stripped.disasm.xz`, sha `2c50786384c954691379972148582ba73ca7f98883dffc7dc160ab5c9eae573b`, 9753352 B;解压 98355874 B)派生,xz sha+size 与解压 sha+size 四重钉,fail-closed。exp31-baseline 保留为五键 manifest 中的字节相等历史档案锚,不是第六钉。

## exp43 实测钉值(已实算部分)

- candidate native run **49407581796**, head `d21c2ef31301ae7dedbbf6dd88867ff837139501`;artifact **`unixnu-native-kernel-candidate-49407581796`** id `16816323368` digest `sha256:f18e1551239b18f2d62c153b154b8aec2303b2c3eaab552ee4b3da4210b24a8f`(expired=false,gh api 实测)。**同 run 双产物警示**: 同 run 另有 `unixnu-kernel-49407581796`(id `16816368313`)系不同产物,禁止混淆;workflow 以精确名 select,契约以 assertNotIn 锁 sibling 名。
- candidate kernel macho sha256 `db3d6604aae35aeaa7897b4b62355113a588e5b8127677f570172065faeaa5db`(13435000 B);解码器第七键合同 `EXP43_KERNEL_PREFIX` = `db3d6604aae35aea`。**zip 布局实测**(unzip -l 2026-12-15): candidate macho 在 zip 根,无 kernel/ 子目录;baseline zip 嵌套 kernel/(exp42 workflow 实跑先例)。workflow 双路径分开写,契约双向路径锁。
- baseline macho sha256 `7566d8da7f2f9c0321cc9f48bc2ab801a9871d2f709b3e45c8a67b0edd427cf7`(13434992 B);artifact `unixnu-kernel-49185493956` id `16706740961` digest `sha256:0dbe6efd70548421c534531867f0f2040f5a0025e42d54f4f59294f6b3e7b689`。
- candidate stripped disasm: raw 98357881 B(剥 line 1 路径行保 line 0 空行)→ stripped 98357812 B sha `4eefbdcede886422ea2dafd1e36e214317ffcf8a3d2151d483f3da674b5eae01`;xz 9746124 B sha `475731bd1a8c1656c5aa50507ea62bb00e56d436987631d84964dbdfbe90ee07`。
- package crossref: **BACKFILLED**(与 `.github/workflows/y35a-linked-gate-exp43.yml:251` package_crossref 同值): exp43 PACKAGE run **49466460236**, ramboot artifact id `16845427006` digest `sha256:0a4225a98f5cea3e08014d9091d95e2650073a406b7c9c5c5bc066782a479888`;包内 kernel.macho 与 native candidate macho byte-equal(sha `db3d6604aae35aeaa7897b4b62355113a588e5b8127677f570172065faeaa5db`;G3 收讫 2026-12-15 13:42 CST: zip sha 等于 API digest,包内 SUMS 29/29,boot3.img 于 offset 57952 全长嵌入该 macho byte-equal)。exp42 package receipt(run 49229907388, artifact 16724174363)与 exp41 package 身份仍禁止引为 exp43 receipt;本分支 plan-only/validate-only PACKAGE run 零产物,禁止引为 receipt。
- 双实验补丁(manifest `ci/native-build-manifest.r208-exp43-v1.json` 实读,共 44 补丁):
  - order-42 `patches/xnu/native-y35a-pthread-shim-null-guard-v1.patch` sha `5523bd57f8d5a92b1c597e8dd370f99e4e7d3ef1749d16ae4daa6d93ad7fc4ad`: 单文件 `bsd/pthread/pthread_shims.c` 单 hunk `@@ -349,12 +349,36 @@` 净 +24 行;hunk shift set `{0,24}`。
  - order-43 `patches/xnu/native-y35a-launchd-window-probe-v1.patch` sha `e4c64bfb573327111d300af1d51f97a1dad33d2299fa0f6f0e7859de77fb5334`: `bsd/kern/bsd_init.c` 两 hunk `@@ -1158,6 +1158,28 @@`(+22)与 `@@ -1286,6 +1308,26 @@`(+20),净 +42 行;hunk shift set `{0,22,42}`。  - 两文件不相交,combined_hunk_shift_sets 按文件查表;outlined union = `{0,22,24,42}`。函数级预演全 PASS(experiment_line_deltas={'bsd/pthread/pthread_shims.c':24,'bsd/kern/bsd_init.c':42})。
- parse pins: baseline 27655 funcs / 1668188 insns(母门 exp42 candidate 钉直接继承);candidate **27655 funcs / 1668225 insns**(census-exp43.json parse_pins 实测,orders 42/43 四实验宿主净 +37 条指令,funcs 不变);empty 符号集双侧 `(_ResetHandlerData, _SleepToken)`。负控三钉不变(exp29 26862/1583615;exp28 26872/1587605;exp27 26872/1587541)。

## PINS-exp43.json 每键来源

| 键 | 角色 | 来源 |
|---|---|---|
| exp29-27132c2-kernel.disasm.xz | 负例 | 母本共享 disasm-pins blob,字节相等继承 |
| exp28-ac3bd64-kernel.disasm.xz | 负例 | 同上 |
| exp27-c77051a-kernel.disasm.xz | 负例 | 同上 |
| exp31-baseline.disasm.xz | exp31 历史档案锚(非比较基线) | 与 exp42 母本 blob 字节相等验证(xz sha `7d5dca5965af4775…`, 9737396 B) |
| exp43-candidate-stripped.disasm.xz | exp43 candidate(去路径行) | run 49407581796 macho,本机 xcrun objdump -d(Apple LLVM 14.0.3 著作方言)实算;xz 本机 lzma FORMAT_XZ preset 6 生成,往返判等 |

完整 sha 见 `PINS-exp43.json`(3452 B,五键)。xz 方言诚实标注: exp43 xz 为**本机方言生成**;方言探针沿用母本实测结论(preset 6 能把母本 exp31 raw 压回字节相等的母本 xz)。

## 36 槽合同(exp42->exp43 重测)

真源: `scripts/y35a/decode_y35a_page.py` 的 `EXP43_INSTRUMENTATION_SLOTS`(第七键合同,当前文件 sha `5775ba00…`(2026-12-15 B2 勘正批 RULING-EXP43-ROW5-REACHABILITY 后实测,旧值 87018b86… 系第七键批时点),sha 不钉、集合钉;门禁以 AST 字面量提取做集合相等交叉核验,不 import 不执行)+ `evidence/device-runs/Y35A-EXP-20261215-43/DESIGN.md`。

- 合同槽集 = 16 个 30b 槽 NEW_SLOTS + 8 个 exp40 槽 EXP40_INHERITED_SLOTS + 4 个 order-41 槽 EXP42_NEW_SLOTS(组名保留)+ 8 个 orders-42/43 槽 EXP43_NEW_SLOTS,共 **36**。7 个继承槽 INHERITED_SLOTS(0x61/62/63/64/69/6A/6B)另行双侧判定,负控 strict = 7 + 36 = **43**。
- EXP43_NEW 八槽宿主表: `0xC2 -> _pth_proc_hashinit`,`0xC9 -> _pth_proc_hashdelete`,`0xD2/0xD4/0xD5 -> _bsd_init`,`0xD3/0xD6/0xD7 -> _bsd_utaskbootstrap`。
- **方向**: 28 继承槽 BOTH_SIDES(exp42 baseline 已带);8 新槽 **CANDIDATE-ONLY**(照 exp41 EXP41_NEW 先例: baseline 四宿主存在但流空——宿主级双侧存在断言 + 槽级 baseline 缺失断言)。0xC0 双侧 absent。
- census **已收讫**(census-exp43.json,103262 B,sha256 `48af096d278a2f1034d577c8410696ff2d25b6317bf99cfc6bf45297cca3ca18`;measure-exp43.json,16283 B,sha256 `e171515e413238e8600da7f8335f899879465f0350df3535400e3c05a8d9c33b`;两件已复制入 work/ 双侧 sha 判等):slot_census 28 继承槽双侧 present 且宿主零 mismatch,8 新槽 candidate-only 全 present、baseline 侧全缺,0xC0 双侧 absent,baseline_only 空;closure added/deleted 均空(exempt 40,checked 27609,udf_padded 空);cold_uniform 恰一条 `_bsdthread_register.cold.1` delta 24 寄存器 w1;segment_delta 唯 __LINKEDIT filesize +8 B(5259376->5259384),15 段 vmaddr/vmsize/fileoff 全部零移;unclassified 5 = 四实验宿主 ::structure(门禁 INSTR_FUNCS 豁免在测量工具中的显影)+ `_sha1_compress::raw` 非均匀漂移 {0,160}。

## 与母本的差异表(已实测项)

| 项 | 母本 exp42 | exp43 派生 | 依据 |
|---|---|---|---|
| 比较基线 | exp41 candidate | exp42 candidate(母门 xz 四重钉派生,fail-closed) | 任务钉值 |
| 实验补丁绑定 | idempotent guard 单补丁(8bbba3e6,单文件单 hunk {0,13}) | **双补丁**: order-42 pthread-shim-null-guard(5523bd57,{0,24})+ order-43 launchd-window-probe(e4c64bfb,{0,22,42});identity header 双行 14 行(带基线 macho) | patch 字节 shasum 实测 + manifest |
| 槽合同 | 28 槽全 BOTH_SIDES | 36 槽 = 28 BOTH_SIDES + 8 CANDIDATE-ONLY;负控 strict 43 | 解码器第七键 + DESIGN |
| cold 表/FILE_OF/ISLAND/DATA/MOV_LINE/B4X/SCATTER/whitelist | 母本实测钉 | **全部重测重钉收口**: cold 表恰一条 `PTHREAD_SHIMS_COLD_24=("_bsdthread_register.cold.1",)` delta 24(FILE_OF->pthread_shims.c,FRESH-TRACED 0xfffffff00709bf7d);ISLAND/MOV_LINE/B4X/DATA 实测 EMPTY(_bsd_init 在 INSTR_FUNCS 豁免集,母本 island 两行不可迁移);SCATTER 五行 candidate +0xa0 重钉({0,160});whitelist 19 条中五 d4000003 smc 行 +0xa0 重锚(0076bc674/774/9a0/a58/a78,smc_d4000003_unknown_addrs 全普查闭合),14 非 smc 条 word_matches 全 true | census-exp43.json + measure-exp43.json 实测 |
| PARSE_PINS | baseline 1668182 / candidate 1668188 | baseline 1668188(母 candidate 钉继承)/ candidate **1668225**(净 +37,funcs 27655 不变) | census-exp43.json parse_pins |
| 解码器合同 | AST 提取 EXP42_INSTRUMENTATION_SLOTS 28 槽 | AST 提取 EXP43_INSTRUMENTATION_SLOTS 36 槽(Name+BinOp Add 递归,其余 fail-closed);函数级预演 set-equal PASS | 解码器第七键批已合并 |
| identity header | idempotent 单行 13 行 | order42/order43 双行,13 行(无基线 macho)/14 行(有);gicv1/sgi/order33/order35 绑定保留 | 结构派生 |
| candidate artifact | unixnu-kernel-49185493956 单产物 | 同 run 双产物,精确名 unixnu-native-kernel-candidate-49407581796 + sibling assertNotIn 锁 | gh api 实测 |
| zip 布局 | kernel/ 嵌套 | candidate 根布局 / baseline kernel/ 嵌套,契约双向锁 | unzip -l 实测 |

## PENDING-CI(本机禁伪绿)

1. **LLVM-17 stripped 判等**: workflow 里 re-disassemble(Xcode 16.4, macos-15-intel)后与冻结 stripped 钉的逐字节比较,只能 CI 收口。本机 objdump 是 Apple LLVM 14.0.3(著作方言),本机 gate 全绿不构成 CI 方言判等。
2. **DIALECT17_WHITELIST 重锚**: exp43 锚点候 measure-exp43.json 实测换入(order-42/43 插行后 smc 行位移禁盲继承);LLVM-17 在这些地址的实际渲染需 CI failure-sample 复核(PENDING-CI-reanchor);不命中即 fail-closed,凭样本重著,禁盲放宽。
3. **LLVM-17 -t `.hidden` 前缀剥离**: 母本规则继承,runner 样本上传后裁决。
4. **workflow 全链**(artifact digest 解析、五钉布置、binding json、上传): 未 dispatch,全部 PENDING-CI。
5. **package crossref 回填**: exp43 PACKAGE G3 收讫后以成对笔回填 workflow binding 行与契约测试第 10 测(PENDING 锁同笔翻转为回填三元锁)。

## G 门 checklist(成对连锁纪律,采纳核验线建议)

- **focused 行数与四 binding count 同笔配对**: 三件套两契约落库使 focused 清单 69 -> 71,同一笔内必须同步四 binding json 的 count(69 -> 71)、GATE_INPUTS、package 双 paths、四目录 SHA256SUMS、backfill PIN/oracle 连锁;契约侧以「focused 清单行数 == binding count」配对断言锁死,禁止只改一侧。
- notes.pending PIN/签署件存在性断言: G6/G8 签署件与 run-plan BOUND 引用在 RUN 前逐项存在性核验(核验线第二条建议,挂账至 RUN-PLAN 建件批)。
- 任何解码器/被钉测试/workflow focused 清单改动 = 成对笔: 同笔重钉全部 HEAD-tracking binding 钉值 + 整文件 sha 外层锁 + 目录 SHA256SUMS,本机验证在 commit 后复跑。

## 本机验证入口

- selftest: `python3 -I gen_linked_gate_exp43.py --selftest`(**终稿 a78b1011 时点 2026-12-15 09:32 复跑 rc=0**:负控三镜像 15/15 sites 拒+43 槽 image-wide 全缺(7 继承+36 合同=16 30b+8 exp40+4 order-41+8 orders-42/43);exp42-baseline-sha 2af47fdf pinned;双侧 parse baseline 27655/1668188/2 empty;exp31-archive OK;experiment-line-deltas {'bsd/pthread/pthread_shims.c':24,'bsd/kern/bsd_init.c':42};cold-shift-exempt 1 measured symbol;decoder-contract 36 槽 set-equal;exp43 pins 0 island/0 b4x/0 mov-line/0 data-shift(digest 4f53cda18c2b)/5 raw-scatter)。raw 大件经 RAM 盘承载(work/ 内符号链接指向 /Volumes/exp43ram,600MB HFS+,负例/exp31/baseline 全部按 PINS 四重钉自 tracked xz 重新派生,内置盘零新落)。
- 正式门禁(本机著作方言): `python3 -I gen_linked_gate_exp43.py <prep>/exp43-candidate.macho <out> <prep>/exp42-baseline.macho`(argv[3] 强制;**终稿 2026-12-15 09:32-09:38 本机跑 rc=0**:identity gate sha=a78b1011,candidate disasm 47b47f64,closure 双向闭合 27655/27655 exempt 45,CHECKPOINT 158/158,b4 393 函数 527 行 hist 0x50:61/0x94:397/0xa0:69,scatter fired==pinned 5 行,island/mov-line/b4x/data-shift 全 fired==pinned empty。报告 work/exp43-formal-final-report.txt sha256 `1aac492132b616b2df717392b234099b2f8e0b70a39f1504c8256a688272f8a3`,与 draft5 报告除 identity sha 行与三处叙述勘正行外逐行判等)。
- 正式路径红样本迭代史(TDD 证据,报告留档 prep/exp43-formal-draft1..5.txt):draft1 candidate parse PLACEHOLDER 红->1668225 钉;draft2 cold row2 mov w1 #375->#399 unclassified 红->PTHREAD_SHIMS_COLD_24 表+FILE_OF+24 证据绑定;draft3 scatter 五行 candidate +0xa0 红->重钉五行;draft4 island fired [] vs pinned 两行红->根因 _bsd_init 在 INSTR_FUNCS 豁免集,ISLAND 空表;draft5 GREEN。五份 draft candidate disasm 输出 sha 全部判等(47b47f64,证明红全部来自钉值区而非测量面)。
- census/measure 驱动与结果: `/Users/lingion_k/unixnu-offline-scratch/exp43-linked-scripts/census_exp43.py`、`measure_exp43.py`;两件结果已复制进本目录 work/ 且双侧 sha 判等登记(见 36 槽合同节)。work/ 整体 untracked,照母门模式。

## 契约测试本机实测

- `tests/test_y35a_linked_gate_exp43_normalize.py`: **425 passed**(2026-12-15 09:37 终稿实测,0 skipped;GATE_SHA256 钉终稿 a78b1011)。红绿两轮:第一轮建件 RED 11 红(8 枚换 exp43 实测钉+2 枚草稿自伤+3 枚合成重锚)修至 423 passed 2 skipped;第二轮 census 收讫同笔重钉 RED 11 失败(cold 表一条/parse candidate 1668225/island 空表/scatter +0xa0 五行/whitelist 五 smc 新址+两条目参数化),内容锁全部按实测换新后 GREEN——cold 锁改实测一条表断言+红臂 monkeypatch 换 PTHREAD_SHIMS_COLD_24 语义,whitelist 钉名改 EXP43 前缀(19 条数不变),section 19/20 头叙述同步勘正。
- `tests/test_y35a_linked_gate_exp43_workflow.py`: **15 passed + 12 subtests**(crossref PENDING 行锁 + sibling 防混淆锁 + 双布局路径锁 + GATE_RUNTIME_INPUTS 五条 push paths 覆盖锁,G3 收讫后成对笔回填)。

## 解码器 sha 漂移备注

母本时代记录的 decoder sha(`b5d6dfaa…`)与当前 tracked 文件实测 sha(`5775ba00…`)不同 — decoder 独立演进(exp43 变体第七键批已合并,ca9e8ab4/51708f29 成对批;B2 勘正批 RULING-EXP43-ROW5-REACHABILITY 再演进,行5a PTH-KEXT-REQUIRED 页级可达)。门禁按设计不钉 decoder sha,只钉槽集合合同;集合相等交叉核验在 selftest 与正式路径各跑一次。