# exp40(order-40 S7 重生成版)raw 对比预案

写于 2026-12-12 17:28 CST。作者:儿子会话(03a8d8)。前置:exp30b-firstboot-compare-plan.md(基线重算口径全继承)。
用途:order-40 S7 重生成包(round-mountroot-order40-s7-20261212-1725,编排方 17:25 重派)交回、exp40 实验清单/binding/门禁链建成、真机页回传后,按本预案钉 H1。

## 0. 身份与基线(派发前逐项核)

- 基链:8c9411fa 钉定 blob 派生 exp40 清单(39 枚+order-40 条目),不混 order-39(miniamfi)。收到清单先实算 sha 对 8c9411face6119e7… 判等,再核 order-40 条目补丁 sha 对重生成包 hashes.json。
- baseline:exp-31 候选页 526471c4(HFS 在链形态,与 exp40 同基链族)。exp-30/30B 页只作旁证,不作 baseline。
- 页口径全继承:MARKER_BASE=0xF000,u64 LE/槽,19.2MHz 时基(24MHz 是错误时基),header Y35ACIN2,69632B。
- 解码命令:python3 -I scripts/y35a/decode_y35a_page.py <exp31页> <exp40页> --expect-kernel-prefix <exp40 binding 钉定值>(prefix 以 exp40 binding 为准,禁沿用 30B 的 9d63edf8)。

## 1. 裁决后槽语义(与 v1 包的差异,判读前必读)

- **S7/0xCC 阶梯值(A1 裁决,我方实物核验 ronly 守卫成立)**:0=未达 hfs_mountfs 成功尾;1=进尾但只读跳过 flush;2=flush(HFS_FVH_WAIT) 已调用未返回;3=flush 返回完成。
- **S3/S4 bit0 已醒标记(A2 追认)**:0xC8 的 bp 指针 bit0=已醒标记(zalloc 8B 对齐 bit0 恒 0,buf_hdr_zone zinit 实证 :2199),解码剥 bit0 恢复 bp;规格原文 bit63 是恒空操作,禁按 bit63 判读。
- **0xCA 完成计数全覆盖(A3 裁决)**:mdevstrategy 正常出口+ENXIO 早退(:261 区域)+EOF/越界早退(:278 区域)三处 buf_biodone 前均计数(高 32 位同型 RMW+1),M3-b 丢唤醒判别无早退盲区;v1 包的「done 低估」限定条款作废。
- S6/0xCB=5 写点维持 journal if 谓词求值前读法(A4 维持),journal-free 控制变量下无歧义。
- hunk 数以重生成包如实登记为准(S7 三写点+memdev 两早退笔,v1 27 基础上如实计),收包先对 slot-self-check 实数,禁按 28 硬核。

## 2. H1 判别分支(阶梯版,替代 v1 三型细分的 S7 缺席分支)

| exp40 形态 | 解读 | 下一步 |
|---|---|---|
| 0xCC=2 终值 + 0xC8 bit0=0(未醒) + 0xCA 停止递增 | **H1 直接证据钉死**:buf_biowait 无限 msleep,flush 的同步写 I/O 永不完成 | 挂点定位闭案,转修复方案(超时/完成路径) |
| 0xCC=2 + 0xCA 仍递增 | I/O 在完成但唤醒丢失(M3-b 丢唤醒) | 查 wakeup 路径,非 H1 原形 |
| 0xCC=3 + 0x67/0x68 双 0 | flush 已完成仍不返回,挂点在成功尾之后 | 焦点转 hfs_mountroot 后续/launchd 前链 |
| 0xCC=1 | root 只读挂载,flush 未执行 | 查挂载 flags 来源,单变量核对 ramdisk 读写属性 |
| 0xCC=0 | 未达成功尾,挂点在 hfs_mountfs 内部更早处 | 按 S1-S6(0xC5/C6/C7/C8/CA/CB)阶梯定位最后到达槽 |
| 0x68=ENODEV 复现 | 与 exp-31 不同型,查 exp40 清单与 fallback-v3 链差 | 禁双变量归因(30B 教训) |
| INCONCLUSIVE-* | 按标签补样或修仪器 | 禁读成 H1 证实 |

## 3. 执行步骤(页回传后)

1. 身份四验:sha 对 binding、prefix 判等、header、69632B。
2. 统一解码器跑(命令见 §0),我方独立 struct 重算关键槽判等,不等即停查仪器。
3. 按 §2 分支表定位;0xC8 剥 bit0 后再与 0xC7 入口基值配对;rate 用 rate_window 口径不用裸快照差(混叠警戒继承)。
4. 报告落本目录,呈编排方定入库;派发与设备动作全归编排方 bound 链,本预案纯离线。

## 4. 纪律

零设备动作;12 线工作树只读;单变量(exp40 对 exp-31 只差 order-40 仪器);S7 阶梯 2 终值是 H1 必要非充分——须与 0xC8 未醒+0xCA 停滞联合判读;一切未列形态 INCONCLUSIVE-UNLISTED 登记。