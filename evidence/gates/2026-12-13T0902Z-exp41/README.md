# Y35A exp-41 linked gate（离线派生,2026-12-13T0902Z）

本目录是 exp40 母本 linked-gate 的 exp41 派生三件套 + 本机实测证据。全部离线产出:未 commit、未 push、未 dispatch、未触碰任何已 tracked 文件。

## 派生谱系

- 母本: `evidence/gates/2026-12-13T0125Z-exp40/gen_linked_gate_exp40.py`
  (sha256 `c0d8d6acc8e8601631ebb6b699e3f70e1c53c0fdf8bfe1806bc71e4cc77bee73`, 187234 B, 3899 行, 只读)。
- 派生: `gen_linked_gate_exp41.py` — 整体结构照抄母本(解析三层钉、raw/b4/b4x/island/data-shift/mov-line 判等机、fired==pinned 纪律、identity header、selftest、argv[3] 强制基线 macho),所有 exp40 钉值换成 exp41 实测值。
- workflow: `.github/workflows/y35a-linked-gate-exp41.yml`(280 行,新建 untracked,母本 workflow 未动)。
- 比较基线变更: exp41 的 comparison baseline = **exp40 candidate**(run 48967280079, disasm sha `2f0f3e37d696736b0d8a814871e71684623024dc69df224ae6432f1c8dc4c727`)。CI checkout 下 raw `.disasm` 被 gitignore,门禁在 `work/exp40-baseline.disasm` 缺失时从母本已入库 xz(`../2026-12-13T0125Z-exp40/exp40-candidate-stripped.disasm.xz`, sha `d9a7e9f20fbae616da597eab00db63269b68be1c3c5c9ff10f9a9d1c2362bee2`)解压派生,xz sha+size 与解压 sha+size 四重钉,fail-closed。exp31-baseline 保留为五键 manifest 中的字节相等历史档案锚,不是第六钉。

## exp41 实测钉值(全部实算)

- candidate native run **49086810539**, head `02b9340`;artifact `unixnu-kernel-49086810539` digest `sha256:fce5aeeaab89e71dc5e7bf24e9eb87e46721b3e9c86a7911b90252583374b03d`。
- candidate kernel macho sha256 `468a4f48f01ea4e22e2c87dbf33fea20661640fd6b167b6c7c3d2b151b954d36`(13434992 B),`EXP41_KERNEL_PREFIX=468a4f48f01ea4e2`。
- baseline macho sha256 `6e4dc340cd2e8f48386b2aa9402de063f7fc46b5f4433acc191df271fc5a0639`(13434992 B);artifact digest `sha256:b18074dbf9e8194e4b82bbd1bd63cf9af1f812ed5bbf2d6d50d6bab42dba9a48`。
- package crossref: run **49089541462** success,ramboot artifact **16666053101** digest `sha256:17265b95b6caa61973fa22b68accf8f3a44995ce5b52a642df76fc66a97073d8`;kernel.macho ≡ native macho,receipt `round-exp41-native-build-20261213-1640`。
- order-41 patch: `patches/xnu/native-y35a-sysctl-register-probe-v1.patch` sha `6b49ec7b1fd9eb3b3cc0abb9b30d85c4866f9b5c269c4bf556a5ecdb47e30939`(3611 B);hunk shift sets 实测: `bsd/hfs/hfs_vfsutils.c {0,19,26}`,`bsd/kern/kern_newsysctl.c {0,19,25,28,33}`。

## PINS-exp41.json 每键来源

| 键 | 角色 | uncompressed sha256 (size) | xz sha256 (size) | 来源 |
|---|---|---|---|---|
| exp29-27132c2-kernel.disasm.xz | 负例 | `cd313a41dcc7ae46…`(93533148) | `47cd5bdd9854275a…`(9361264) | 母本共享 disasm-pins blob,字节相等继承 |
| exp28-ac3bd64-kernel.disasm.xz | 负例 | `6b2c1d0f9679a629…`(77108050) | `80067e82df68e182…`(8266884) | 同上 |
| exp27-c77051a-kernel.disasm.xz | 负例 | `899aef6fb0ccecaa…`(77104988) | `c966155e0c56375d…`(8274420) | 同上 |
| exp31-baseline.disasm.xz | exp31 历史档案锚(非比较基线) | `04d2dd5c55436098…`(98323385) | `7d5dca5965af4775…`(9737396) | exp-31 package kernel.macho(run 48378178888),与母本 blob 字节相等验证 |
| exp41-candidate-stripped.disasm.xz | exp41 candidate(去路径行) | `35dde762a84d354a…`(98355430) | `246939ffed1197c5…`(9769164) | run 49086810539 macho,本机 xcrun objdump -d(Apple LLVM 14.0.3 著作方言)实算;xz 本机 lzma FORMAT_XZ preset 6 生成 |

完整 sha 见 `PINS-exp41.json`。xz 方言诚实标注: exp41 xz 为**本机方言生成**;方言探针实测 preset 6 能把母本 exp31 raw 压回字节相等的母本 xz(`7d5dca59…` EQ),即本机与母本压缩方言一致。

## 28 槽 census(exp40->exp41 重测,非沿用)

真源: `scripts/y35a/decode_y35a_page.py` 的 `EXP41_INSTRUMENTATION_SLOTS`(门禁以 AST 字面量提取做集合相等交叉核验,不 import 不执行;当前文件 sha `8680e523669dd079556ed663b14dffa0ac1f03efe229c23d05c826ab0bc7b4c9`,sha 不钉、集合钉)+ `evidence/device-runs/Y35A-EXP-20261213-41/DESIGN.md`。

- 合同槽集 = exp40 的 24(16 个 30b 槽 NEW_SLOTS + 8 个 exp40 槽 EXP40_INHERITED_SLOTS)+ exp41 新增 4: `0xCE/0xCF -> _hfs_sysctl_register`,`0xD0/0xD1 -> _sysctl_register_oid`,共 28。7 个继承槽 INHERITED_SLOTS(0x61/62/63/64/69/6A/6B)另行双侧判定,不计入 28 合同槽。
- census(`work/census-exp41.json`,checked 27613): candidate 28 槽全present;baseline 24 present;candidate-only 恰为 `{0xCE,0xCF,0xD0,0xD1}`;baseline-only 空;`0xC0` 双侧 absent;新槽在指定宿主 candidate-only,baseline 宿主零命中。
- parse pins 双侧: candidate 27655 funcs / 1668182 insns,baseline 27655 / 1668114,empty 符号集双侧 `(_ResetHandlerData, _SleepToken)`。

## 与母本的差异表(全部有实测依据)

| 项 | 母本 exp40 | exp41 派生 | 依据 |
|---|---|---|---|
| 比较基线 | exp31-baseline | exp40 candidate(母本 xz 派生,fail-closed) | 任务钉值 |
| 段位移 | +0x4000 data-shift 机械全量 | 15 段 vmaddr/vmsize/fileoff/filesize 全部 delta=0;data-shift/b4x/mov-line/b2 钉空集,fired==pinned 机械保留 | `work/measure-exp41-anchor.json` |
| CHECKPOINT udf 豁免 | 157 vs 158,豁免 fired | 158/158 相等,豁免调用点删除(udf_padding_equal 函数留作机械文档);任何 CHECKPOINT 分歧直接 fail | 本机实测 |
| raw-identical 非均匀漂移 | 无此类 | 新类 `_sha1_compress` 5 行 scatter(drift {0,0x100}),b4 逐行 target 证明,RAW_SCATTER_ROWS_PINNED 钉死 | measure 实测 5 行全 b4 |
| cold 表 | order38+order40 联合 hunk 集 | order-41 单补丁,3 符号 `_GetLogicalBlockSize.cold.1/.cold.2/_hfs_end_transaction.cold.1` 各 +19,hfs_vfsutils.c hunk 集绑定 | census cold_uniform |
| DEC 宿主 | buckets candidate-only | 0x6B AND buckets 0x83/84/85 双侧;_ClearIdlePop 双侧 16-insn stub 委托 _setPop;_rtclock_intr 双侧无 0x6B | 双侧实测 |
| island 行 | exp40 钉表 | 2 行 `_bsd_init` 637/638(+0x100 gap,pure-code closure 56/517 words) | measure 实测 |
| identity header | 13/14 行,order38+order40 两行 | 12/13 行,order41 单行;gicv1/sgi/order33/order35 绑定保留 | 结构派生 |
| DIALECT17_WHITELIST | exp40 19 条 | 14 条非 smc 组地址原样继承(exp41 映像逐条复核字节一致);5 条 d4000003 smc 地址重锚 exp41 实测位置 | 本机著作方言复核 |
| 负例槽严格集 | exp40 集 | 7 继承 + 28 合同 = 35 槽,三负例全拒,fired==pinned 空 | negative_slots 重写 |
| 解码器合同 | exp40 槽集 | AST 提取 EXP41_INSTRUMENTATION_SLOTS 集合相等交叉核验 | 新增 _decoder_exp41_slots |

## 草稿 disasm 差异发现(如实记录)

`work/exp41-candidate.disasm`(外部备份盘草稿,98355587 B, sha `02aee2738e931782…`)与本机 fresh disasm(98355572 B, sha `28ff3126a79f98ce…`)行数相等(1724918),唯一差异是 line 1 的 macho 路径头(草稿为 `/Volumes/Mobile/unixnu-evidence-backup/round-exp41-native-build-20261213-1640/unpacked-candidate/…`,fresh 为本地路径,长度差 15 B);自 `Disassembly` 行起 body 字节相等;草稿去 line 1 后 == 冻结 stripped 钉 `35dde762…` EQ。早先"多一空行"假设经探针证伪,已弃。草稿文件保持未动。

## PENDING-CI(本机禁伪绿)

1. **LLVM-17 stripped 判等**: workflow 里 re-disassemble(Xcode 16.4, macos-15-intel)后与冻结 stripped 钉的逐字节比较,只能 CI 收口。本机 objdump 是 Apple LLVM 14.0.3(著作方言),本机 gate 全绿不构成 CI 方言判等。
2. **DIALECT17_WHITELIST 5 条 smc 重锚**: exp41 地址已按本机实测换入,LLVM-17 在这些地址的实际渲染需 CI failure-sample 复核(PENDING-CI-reanchor);不命中即 fail-closed,凭样本重著,禁盲放宽。
3. **LLVM-17 -t `.hidden` 前缀剥离**: 母本规则继承,runner 样本上传后裁决。
4. **workflow 全链**(artifact digest 解析、五钉布置、binding json、上传): 未 dispatch,全部 PENDING-CI。

## 本机验证入口

- selftest: `python3 -I gen_linked_gate_exp41.py --selftest`(真实 rc/输出见 `work/selftest-exp41.log` 与交付报告)。
- 正式门禁(本机著作方言): `python3 -I gen_linked_gate_exp41.py work/machos/exp41-candidate.macho work/linked-gate-output.txt work/machos/exp40-baseline.macho`(argv[3] 强制)。
- census/measure 驱动与结果: `work/census_exp41.py`、`work/census-exp41.json`、`work/measure_exp41_anchor.py`、`work/measure-exp41-anchor.json`。

## 解码器 sha 漂移备注

母本时代记录的 decoder sha 与当前 tracked 文件实测 sha(`8680e523…`)不同 — decoder 独立演进。门禁按设计不钉 decoder sha,只钉槽集合合同;集合相等交叉核验在 selftest 与正式路径各跑一次。