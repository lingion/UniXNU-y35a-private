# Y35A-EXP-20261210-30B 首跑裁决（ADJUDICATION）

记录时间：2026-12-12T17:05:00+08:00。裁决依据：EV30B RESULT.md 事实层
+ 编排独立对比报告（exp30b-firstboot-compare-report.md，本目录入库
副本=源件 16:59 更正版字节判等，sha
efd88107cece2640f2affb40e0d29d1a406382e212691eaba8e471d508f70839，
61 行；初版 9d78e646/62 行在入库前已被其 §4 更正取代——改基建议撤回，
两版 §0-§3 事实与链差结论一致，全部数值编排从 raw 页 struct 亲手
重算）+ 我方对链差结论的实物复核。

## 裁决

1. **status = INCONCLUSIVE-ATTRIBUTION 维持**。解码器自带分支与编排
   独立重算一致；按 run plan 纪律不读成 H1 证实。
2. **链差定性采纳（我方实物复核判等）**：30B 是 exp-30 基线的仪器版，
   不是 exp-31 的仪器版。复核证据：
   - ci/native-build-manifest.r208-exp30b-v1.json 全文递归扫描
     minicrypto/hfs 零命中（python 实测，grep rc=1 同证）；
   - exp-31 时代 fallback-v3 清单含 --native-minicrypto/--native-hfs
     各 1 命中（git show HEAD blob 实读，order-39 落库前该文件与
     exp-31 构建配方同代）；
   - 行为三重印证：0x68=0xef000013 ENODEV 复现（exp-30 同型）、
     0xBA=1 SHA256 走 fallback（minicrypto 不在链）、deadline 后
     余量 19267 ticks≈1.003ms 即静止（exp-30 同型；exp-31 为
     504264776 ticks≈26.264s 活跃）。
   **ENODEV 复现是预期行为，非回归非新缺陷**。预案「ENODEV 复现→
   查链差禁双变量归因」分支命中并闭案。
3. **H1（buf_biowait 无限 msleep）在本页不成立也不被检验**：
   mountroot ENODEV 即返，未走到 buf I/O 无限等待。H1 检验场是
   exp-31 形态（HFS 在链），归 order-40 发。
4. **本页新增有效信息（重试环量化，exp-30 时代不可见）**：W=6 次
   受保护等待进入；快照窗（第 1 窗）内速率 35844 Hz；DEC 桶
   N_GE≈2×N_LT（99892/50002）；RQ=50013/RQn=1。0x4E=1/0x4F=2
   跨窗混叠在场，快照差分不读作终窗序列。
5. **数值口径澄清**：decode 全文「停止点硬件余量 0xBF-0xC1=
   115565593」与对比报告「deadline 后余量 0x8E-0x89=19267」是两个
   不同量（前者 CNTPCT 域出口贴脸量，后者 abstime 域 deadline 后
   存活 ticks），并存不矛盾；判读以各自域标注为准。
6. **首跑合同合规**：恰一次 boot、RAM-only 零持久写、G0 全过、
   双锁代际删除、device_run_allowed=false 立即回写，全部实证在
   RESULT.md；D1/D2/D3 均 NOT_MET 不变。

## order-40 派发裁决（决定归主线）

- **基链**：采纳编排更正（其报告 §4 16:59 自更正+17:03 通报，撤回
  改基建议）——order-40 备产包
  基链 pin 8c9411fa…（39 枚 order 0..38，minicrypto+HFS 已在链内）
  经我方复核=f8d4d27 时 HEAD fallback-v3 blob 实算判等，无需
  rebase。**代际披露**：order-39 已于 17:00 落库（2528b1f/a66926c），
  HEAD fallback-v3 现为 977044de（40 枚含 miniamfi）。order-40 派发
  按单变量纪律走独立实验清单（从 8c9411fa 钉定 blob 派生
  r208-exp40-v1 系清单+order-40 条目），不混入 order-39；
  baseline=exp-31 页 526471c4。
- **A1 裁决：改锚优于撤销，且改锚必须带阶段判别**。实物复核：
  规格 S7 锚串（flushvolumeheader→privatedir_init×2→remove_orphans
  →recording_init→changefs）全部位于 MNT_UPDATE rw 升级分支
  （base-snap hfs_vfsops.c :429-:476），root 初次 mount 走
  else :489→hfs_mountfs，结构性不可达实证成立。候选锚 :1967
  `(void) hfs_flushvolumeheader(hfsmp, HFS_FVH_WAIT)` 在
  hfs_mountfs 成功尾，但受 `if (ronly == 0)` 守卫——若 root 以
  只读挂载则该写同样不执行，单点落码会复现恒 0 死槽歧义。
  **裁决：S7/0xCC 改锚 hfs_mountfs 成功尾，采用阶梯值语义**：
  进入成功尾（ronly 判断前）写 1；ronly==0 且 flush 调用前写 2；
  flush 返回后写 3。0=未达成功尾，1=达尾但只读跳过 flush，
  2=flush 已调用未返回（H1 第一现场直接证据），3=flush 完成。
  单槽单变量不破坏，恒 0 歧义消除。槽号 0xCC 保留不变。
- 备产方按本裁决重生成 S7 hunk+更新 slot-self-check/m0-m6 判据
  （S7 阶梯语义），重跑 27+1 hunk 自检与槽位碰撞复扫后交回；
  实验清单/binding/门禁链随后按 exp30b 同型流程建。CI 构建派发
  与上机仍分两道闸，上机需完整门禁+G0+恰一次合同。

## 入库决定

编排对比报告全文入库为本目录 exp30b-firstboot-compare-report.md
（源件字节判等副本）；其 §4 若后续再修订以 ERRATUM 附页处理，
不回改本副本。