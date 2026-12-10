# exp-30b 纯观测候选设计(Y35A-EXP-20261210-30B)

状态:DESIGN(待 workflow 对抗验证回收与协作会话判据过目后定稿冻结,再产 run plan DRAFT)。
编制:主线程,2026-12-10 12:10 CST。真源:四路侦察报告(/tmp/exp30b-design-recon/)+ 主线程碰撞裁决(mainthread-collision-adjudication.md,覆盖 hosts.md 第 6 节错误分配)+ 源码实读抽查。
上游裁决:exp-30 INCONCLUSIVE(LOG 10:46),仪器可达性缺口定性;风暴逐 tick 复现 exp-29,方向指向 past-deadline 自重装家族;exp-31 补遗(efa7996 版 RESULT)证实早期强度几乎不变、持续期缩短、尾部低频持续 26.26 s。

## 1. 目标与假设

观测目标:判定 50 kHz 定时器风暴的驱动源。唯一差异 = 一枚纯观测补丁(order 38),不改任何行为代码、不动 15 处分号修复、不改 DECREMENTER_MIN/ICFGR。

- 主假设 H-EXP30B-PD:timer_call 过期入队分支(timer_call.c:638 队列路 / :736 量子路)把 deadline 改写为 now+192 ticks(PAST_DEADLINE_TIMER_ADJUSTMENT_NS=10µs,:183/:217),加约 192 ticks 处理往返,恰合实测 384 ticks 周期签名。
- 竞争 H-A1 字面:非 past-deadline 来源的纯 MIN 环(已被频率算术弱化:MIN=10 ticks 理论上限 1.92 MHz 对实测 50 kHz 差 38 倍,须解释周期)。
- 竞争 H-A2 复活:投递层电平滞留(exp-30 排水证据反对,新仪器若证 DEC/P 均低则复活)。
- 成功定义(与 exp-30 模板最大差异,run plan Rulings 显式登记):仪器齐全 + 判据矩阵命中 C1/C2/C3/C4 之一(驱动源判定完成);rate 高低本身不是成败轴。

## 2. 单变量纪律与链组织

- 新补丁独立文件 `patches/xnu/native-y35a-exp30b-instrumentation-v1.patch`,order 38 append 进 ci/native-build-manifest.r208-fallback-v3.json 与 ci/native-source-provenance.r208-fallback-v3.json 两处(逐字节同值,改后重算 provenance 哈希回写 manifest)。wiring 侦察实证:verify_r208_fallback_v3_source.py 无 order 上限硬编码,零脚本改动;38 号只碰 rtclock.c/arm_timer.c/locks.c(+宏),与 36(minicrypto)/37(HFS)文件集不相交,两种树上均干净应用。
- 构建链段截取(方案 A,run plan Rulings 定死):上机镜像以 exp-30 pin head 925773a 的 manifest blob(sha 0d00c595...,链 0..35,flags 三项 --y35a-a53/--phase-a-amfi/--y35a-storage-fallback)为基,另立实验专用 manifest 变体 append 本观测补丁(实验链内 order 36),不含 minicrypto/HFS。对照基线 = exp-30 候选页 0fdeb572...(白名单),第二对照 exp-29 页 ba90a523...。不重新上机采 baseline。
- workflow paths:y35a-ci-package.yml 与 r208-tf-validation.yml 两段(push/pull_request)append 新补丁与新测试路径;unixnu-validation.yml 通配天然覆盖;test_y35a_workflow_path_coverage.py 强制核对。
- 全部新增写入 gPanicBase 守卫、纯 store/比较、零控制流改动;全部新增 mrs 读回单指令单 __asm__ volatile 语句,禁分号串接(15 处截断事故同型防线)。

## 3. 槽位分配(13 槽,主线程全链碰撞扫描 + exp-30 页实读全零后冻结候选)

碰撞口径:38 枚补丁只扫加号行,全部写入宏家族含 ARMDT_TMARK 三目双槽参与 y35a_win 直写;hosts.md 原建议 0x17..0x22 与 order-16 armdt 补丁碰撞,作废。

```
0xF000 槽域(exp-30b 新增/改判读,其余既有槽不动)
+------+------+------+------+------+------+------+------+
| 0x25 | 0x26 | 0x4D | 0x4E | 0x4F | 0x83 | 0x84 | 0x85 |
| CTL  | 末程 | 窗号 | 69窗 | 6A窗 | N_MIN| N_LT | N_GE |
+------+------+------+------+------+------+------+------+
| 0x87 | 0xBC | 0xBD | 0xBE | 0xBF | 0xC0 |
| P+1  | RQ+1 | RQn+1| rtcPop| CVAL | 金丝雀(保留,零写入) |
+------+------+------+------+------+------+
既有锚点(语义不变): 0x69/0x6A 全 boot write-once 快照 | 0x6B DEC 末值
                      0x86 tick 计数 | 0x88/0x89 末窗起点/deadline | 0x8E 末 tick 时刻
```

| 槽 | 语义 | 写入语义 | 宿主(引脚树实读行号) |
| --- | --- | --- | --- |
| 0x4D | 等待窗序号 W | 递增,每 wait 进入恰一次 | locks.c:1028,0x88 同点同守卫(四条件守卫逐字相同) |
| 0x4E | 0x69 快照归属窗号 | 与 0x69 同拍 write-once | Y35A_EXP30_WINDOW 宏内,0x69 写入同分支 |
| 0x4F | 0x6A 快照归属窗号 | 与 0x6A 同拍 write-once | 同上,0x6A 分支 |
| 0x83 | N_MIN:DEC 返回==0xA | 累计 | Y35A_EXP30_DEC 语句表达式内,0x6B 存储后 |
| 0x84 | N_LT:0xA<v<1920 | 累计 | 同上 |
| 0x85 | N_GE:v>=1920 | 累计 | 同上 |
| 0x87 | past_deadline_timers 镜像,+1 偏置 | 每 tick 覆盖(必达宿主) | rtclock_intr 入口 0x8E 后;extern uint64_t past_deadline_timers(timer_call.c:179,无头文件 extern,补丁自带) |
| 0xBC | RQ 队列到期路重装计数,+1 偏置 | timer_intr 入口见 0 写 1 布防;expire 分支内递增 | arm_timer.c:102 timer_queue_expire 调用分支 |
| 0xBD | RQn 量子到期路重装计数,+1 偏置 | 同上 | arm_timer.c:111 quantum_timer_expire 分支 |
| 0xBE | 停止点 cdp->rtcPop | 每 tick 覆盖 | rtclock_intr 入口(此时 rtcPop 仍是上 tick 编程值) |
| 0xBF | 停止点 CNTP_CVAL_EL0 | 每 tick 覆盖,独立单指令 mrs | 同上 |
| 0x25 | 停止点 CNTP_CTL_EL0 | 每 tick 覆盖,独立单指令 mrs | 同上 |
| 0x26 | 最后一次 resync 编程 deadline 实参 | 覆盖 | arm_timer.c:193 setPop 调用后(全链零触及文件,干净 hunk) |

关键语义裁决:
1. 0x69/0x6A 保持 exp-30 全 boot write-once 原语义(三页同槽直接可比),只加窗号伴随;判读式 (0x6A−0x69)/19200000 仅当 0x4E==0x4F 时有定义;0x4E/0x4F < W 终值即证快照来自早期窗(跨窗混叠显式化)。
2. +1 偏置统一消零值歧义:读回 0=仪器缺失(rc=3);1=已布防/真零计数(合法观测,否定对应机制);>=2 减 1 即真计数。P 用必达宿主镜像(rtclock_intr),不依赖递增分支是否走过。
3. 0x61/0x63 采方案乙:内核零新增写入,沿用已合入的 49a6148 条件豁免(0x61 页自证 gGicV2=1、0x63 恒豁免);run plan 冻结条款登记豁免前提(gGicV2=1、cpus=1、无 self-ipi),改配置须同步收紧。布防值 3 方案登记为后续仪器层专项。
4. 三桶互斥完备:N_MIN=(v==0xA)、N_LT=(v!=0xA && v<1920)、N_GE=(v>=1920);sum>0 判 DEC 仪器活着,单桶零合法;sum 与独立调用计数无硬断言(SetIdlePop/ClearIdlePop 也调 DEC),但 sum==0 而 0x86>0 为仪器故障。
5. DEFAULT_RESERVED 迁 (0xC0,)(八保留槽全占用后金丝雀顺延,0xC0 全链零写入者+页实读零);保留槽违约 exit 2 语义不降级。

## 4. 可达性登记表(每槽宿主在本 run 冻结配置下必达或有哨兵)

| 槽 | 可达性论证 |
| --- | --- |
| 0x4D/0x4E/0x4F | 与 0x88/0x69/0x6A 同点同守卫,exp-30 页四槽非零实证 |
| 0x83/0x84/0x85 | 与 0x6B 同宿主同守卫,exp-30 页 0x6B=72618586 实证;sum>0 判活 |
| 0x87/0xBE/0xBF/0x25 | 与 0x86/0x8E 同点(rtclock_intr 入口),exp-30 页 0x86=50016 实证每 tick 必达 |
| 0xBC/0xBD | 宿主 timer_intr 每 tick 必达(0x86 实证);布防写在入口(必达),递增在条件分支;+1 偏置区分未布防与未到期 |
| 0x26 | timer_resync_deadlines 由 timer_intr:117 每 tick 尾调用;setPop 分支条件(:189-190)风暴期必中;若全 boot 未编程则读回 0 判 missing(与 0x8D=190216 编程实证矛盾即仪器故障) |
| 0x61/0x63 | 设计性不可达(裁决已闭环),条件豁免+冻结前提登记 |

LINKED-GATE 扩展:新增写入点沿用指令连续性检查,并增加宿主可达性静态检查(写入点调用者集合对冻结 boot args 与板型求值,missing-slots-analysis 建议 5);exp-30 七槽与既有共享槽写入点字节级一致(baseline 口径)。

## 5. 解码器契约改动(TDD,先红后绿)

1. SLOT_LABELS 新增 13 条;DEFAULT_RESERVED=(0xC0,)。
2. EXP30B_INSTRUMENTATION_SLOTS 齐全性判据:0x4D>=1;sum(0x83,0x84,0x85)>0;0x87>=1;0xBC>=1 且 0xBD>=1(布防保证);0xBE/0xBF/0x25 非零且与 0x86 交叉核对;0x26 非零;0x4E/0x4F 在对应秒界达到时非零且 <=0x4D。缺任一 rc=3。
3. 窗归属性输出:打印 0x4E/0x4F 对 W 的归属;0x4E!=0x4F 时显式抑制 (0x6A−0x69) 判读式。
4. 偏置解码输出:P=0x87−1、RQ=0xBC−1、RQn=0xBD−1(读回 0 已判 missing,不会减出负值)。
5. 负测试(每条独立用例):0xC0 非零 exit 2;0x87 读回 0 判 missing;三桶全零而 0x6B 非零判仪器故障;0x4D=0 判 missing;0xBC=0(未布防)判 missing 对 0xBC=1(布防未到期)合法;窗号>W 判仪器自洽失败;exp-30 真页在新契约下仍按旧七槽口径判(向后兼容:exp-30b 判据仅对新页启用,以 KERNEL_PREFIX/新槽存在性区分页代)。
6. 解码器新版本哈希在 run plan 显式引脚;历史 exp30-decode.txt 与 exp-29/30 页不可变。

## 6. 判据预注册(采 criteria.md 第四节,RQ/RQn/P 一律用减偏置后真值;带宽 BOUND 冻结后不得调)

测量量:S=0x86(全程);P=0x87−1;N_MIN/N_LT/N_GE=0x83/0x84/0x85,N_DEC=三桶和;RQ=0xBC−1;RQn=0xBD−1;W=0x4D。比值统一全程累计对,分窗快照只用于归窗。

- C1 队列 past-deadline 自重装证实:0.8<=P/S<=1.25 且 N_LT/N_DEC>=0.8 且 RQ/S∈[0.8,1.25] 且 rate>5000 Hz 且周期约 384 ticks → 驱动源=队列过期回调自重装环;H-A1 字面/H-A2 证伪,H-EXP30-ASM 证伪补全 → ADJUDICATION+LEARN,exp-30c 单行为变量对准成环回调(不改 MIN/ICFGR)。
- C2 量子路证实:0.8<=P/S<=1.25 且 RQn/S∈[0.8,1.25] 且 RQ/S<=0.2 → 成环点=thread_quantum_expire 经 priority.c:236 重入队;与 0x8D 约 10 ms 量子编程对 20 µs 实际间隔的矛盾联合判读 → exp-30c 对准量子编程路径。
- C3 H-A1 字面方向成立:N_MIN/S>=0.8 且 P/S<=0.1 且 rate>5000 Hz → 非 past-deadline 贴 MIN 重编程;须解释 384 ticks 周期 → 先离线枚举 setPop 上游置过期路径,不足再议观测。
- C4 H-A2 复活:N_DEC/S<=0.1 且 P/S<=0.1 而 S 约 5 万、rate>5000 Hz → 回投递层观测(EOI 后 ISPENDR/ISACTIVER 逐 tick),不改 ICFGR。
- C5 风暴消失(仪器齐全+进度不倒退+rate<=5000):定级 INCONCLUSIVE-ATTRIBUTION;行为中性复核(LINKED-GATE 归一化重查),查出行为差异按失败分支;扰动敏感则登记「仪器开销即变量」教训,更轻观测再上机。
- C6 停止点终态(辅助):0x26−0x8E 与 0x6B 末值同量级、0xBF(CVAL)远期、0x25(CTL)enable=1 且 imask=0 → 远期编程长睡证实;0x25 imask=1 或 istatus=1 或 CVAL 贴脸 → 终态非长睡,D 节结论修订。0x26 与 0xBE 差分区分 tick 内编程 vs tick 后 idle 编程。
- C7 窗归属(辅助):W>=2 且 0x4E/0x4F<W → 跨窗混叠重建证实,(0x6A−0x69) 判读式作废入 LEARN;W=1 → 单窗衰减真实,修订裁决 D 节并通告协作;窗号>W → 仪器缺陷入 INCONCLUSIVE。
- INCONCLUSIVE 清单(预注册):缺必备槽 rc=3 / prefix 不匹配 / 无新鲜页 / fastboot 超时 / 0xC0 非零 rc=2;混合带 P/S∈(0.1,0.8) 或无桶占比>=0.8 且两路均不占优;S<5000 且 rate 边界附近;自洽失败(三桶和矛盾/窗号矛盾/快照全零而 0x8E 非零);C5 扰动不可排除;矩阵未覆盖组合=INCONCLUSIVE-UNLISTED,禁现场发明解释。全部不重试 boot,device_run_allowed=false,进 ADJUDICATION。
- 带宽依据:exp-29/30 逐 tick 复现噪声约 0.004%,带宽 0.8/1.25/0.1/0.2 远大于噪声、远小于机制间数量级差(38 倍);DRAFT 评审可改,BOUND 冻结。

## 7. run plan 与门禁要点

- Identity:parent=Y35A-EXP-20261209-30(内核 eb1c6a3f...,INCONCLUSIVE);唯一变量=观测补丁;baseline 白名单 0fdeb572...(主)+ba90a523...(第二对照);adjudicator 独立性声明。
- Device operations/Forbidden/G0/锁协议/usb_watch/capture 参数逐字沿用 exp-30 模板(一次 boot、27 s watchdog、180 s capture、最多 3 attempt、finally 删锁、失败即 false)。
- BOUND 条件:pin head 推送(永久批准覆盖)+三 CI run API success+哈希闭包+双门禁 rc=0+binding 离线复演+PROBE-GATE 负测试覆盖矩阵每分支合成页(含混合带/自洽失败/哨兵/C5 低 rate 页)。
- HACK 登记:本观测补丁 13 槽全部登记,replacement plan=驱动源裁决后随 exp-30c 移除或逐槽登记去留。
- 协调项(协作会话):判据矩阵过目(四条边界:快照同源/分母口径/单变量纪律/上界实算);实验 manifest 变体与 exp-31 链 36/37 的 order 空间隔离方案确认。

## 8. 观测扰动登记

每 tick 新增约 6 次 store+2 次 mrs;DEC 每次调用新增 3 比较+1 store。先验:exp-30 加七槽仪器后风暴逐 tick 复现 exp-29(计数差 2),扰动可忽略;本枚密度更高,若 C5 触发按预注册处理,不事后解释。