# exp-30b 纯观测候选设计(Y35A-EXP-20261210-30B)

状态:DESIGN rev5(rev5 吸收 purity 镜头 BLOCK 级发现:package CI 两道硬门参数化预注册(§2)、DEC_HOSTS 证据绑定改「0x6B 两镜像都在+三桶候选独有」、cold-path __LINE__ 豁免扩为基线 disasm 枚举证据绑定、P 口径改「截至最后 tick」、0x63 前提校验落 binding 层+页内见证、实验 provenance 配对文件入清单;协作 rev4 复核两 MINOR 同笔落:锚点统一 arm64/ 前缀、CTL disable 路补 gic-v1 补丁实证行号。rev4 三实质改动协作已签字;rev3 四边界已签字。semantics 镜头待回收,回收后无实质改动即冻结,再产 run plan DRAFT)。
编制:主线程,2026-12-10 12:10 CST;rev2 12:25;rev3 12:32;rev4 12:41;rev5 12:47 CST(reachability/purity 两镜头实物抽查后吸收)。真源:四路侦察报告(/tmp/exp30b-design-recon/)+ 主线程碰撞裁决(mainthread-collision-adjudication.md,覆盖 hosts.md 第 6 节错误分配)+ 源码实读抽查 + 协作评审实物复演(合成页 rc=0 静默通道、夹具行号、line 255 混叠口径均主线程实测确认)。
上游裁决:exp-30 INCONCLUSIVE(LOG 10:46),仪器可达性缺口定性;风暴逐 tick 复现 exp-29,方向指向 past-deadline 自重装家族;exp-31 补遗(efa7996 版 RESULT)证实早期强度几乎不变、持续期缩短、尾部低频持续 26.26 s。

## 1. 目标与假设

观测目标:判定 50 kHz 定时器风暴的驱动源。唯一差异 = 一枚纯观测补丁(order 38),不改任何行为代码、不动 15 处分号修复、不改 DECREMENTER_MIN/ICFGR。

- 主假设 H-EXP30B-PD:timer_call 过期入队分支(timer_call.c:638 队列路 / :736 量子路)把 deadline 改写为 now+192 ticks(PAST_DEADLINE_TIMER_ADJUSTMENT_NS=10µs,:183/:217),加约 192 ticks 处理往返,恰合实测 384 ticks 周期签名。
- 竞争 H-A1 字面:非 past-deadline 来源的纯 MIN 环(已被频率算术弱化:MIN=10 ticks 理论上限 1.92 MHz 对实测 50 kHz 差 38 倍,须解释周期)。
- 竞争 H-A2 复活:投递层电平滞留(exp-30 排水证据反对,新仪器若证 DEC/P 均低则复活)。
- 成功定义(与 exp-30 模板最大差异,run plan Rulings 显式登记):仪器齐全 + 判据矩阵命中 C1/C2/C3/C4 之一(驱动源判定完成);rate 高低本身不是成败轴。

## 2. 单变量纪律与链组织

- 新补丁独立文件 `patches/xnu/native-y35a-exp30b-instrumentation-v1.patch`,order 38 append 进 ci/native-build-manifest.r208-fallback-v3.json 与 ci/native-source-provenance.r208-fallback-v3.json 两处(逐字节同值,改后重算 provenance 哈希回写 manifest)。wiring 侦察实证:verify_r208_fallback_v3_source.py 无 order 上限硬编码,该脚本零改动;但 package workflow 两道硬门必须参数化(rev5 purity blocker,见下「package 门参数化」条),「全 CI 零改动」声明作废。38 号只碰 rtclock.c/arm_timer.c/locks.c(+宏),与 36(minicrypto)/37(HFS)文件集不相交,两种树上均干净应用。
- 构建链段截取(方案 A,run plan Rulings 定死):上机镜像以 exp-30 pin head 925773a 的 manifest blob(sha 0d00c595...,链 0..35,flags 三项 --y35a-a53/--phase-a-amfi/--y35a-storage-fallback)为基,另立实验专用 manifest 变体 append 本观测补丁(实验链内 order 36),不含 minicrypto/HFS;同时另立配对实验 provenance JSON(链 0..35+36,契约节照抄 pin blob),先落 provenance 再重算其 sha 回写实验 manifest.source_provenance_sha256(verify_r208_fallback_v3_source.py:140-160 要求存在+哈希闭包+patches 四元组全等,实读证实)。对照基线 = exp-30 候选页 0fdeb572...(白名单),历史参照 exp-29 页 ba90a523...。不重新上机采 baseline。
- package 门参数化(rev5,purity 镜头 blocker 修订,预注册接线变更项):方案 A 的实验 manifest 按现状过不了 package CI 两道硬门,主线程实读证实——①y35a-ci-package.yml:561-571 manifest 白名单 case 只收 r208/fallback-v2/fallback-v3 三路径,其余 exit 1;②:1321-1345 payload 校验硬编码 fallback-v3 传 validate_native_artifact(build_y35a_ci_package.py:257-261 plan.manifest_sha256 判等+269-278 patches 全等),实验链内核必红。修法(入 run plan Rulings「package 门参数化」):白名单 append 实验 manifest 路径一项;payload 校验步改用 steps.native_manifest.outputs.path(所选 manifest)作绑定真源,不再硬编码;该 workflow 改动进契约测试(所选 manifest 与 plan/provenance 三方判等的正负用例)与 workflow paths 覆盖核对。替代路线(实验链临时写回 fallback-v3 文件)违反 order 0..37 字节不动红线,不采纳。unixnu-native-build.yml dispatch inputs.manifest 接受任意仓内路径(实读),native 环零改动。
- workflow paths:y35a-ci-package.yml 与 r208-tf-validation.yml 两段(push/pull_request)append 新补丁与新测试路径;unixnu-validation.yml 通配天然覆盖;test_y35a_workflow_path_coverage.py 强制核对。
- 全部新增写入 gPanicBase 守卫、纯 store/比较、零控制流改动;全部新增 mrs 读回单指令单 __asm__ volatile 语句,禁分号串接(15 处截断事故同型防线)。

## 3. 槽位分配(rev4 共 14 槽:原 13 槽 + 0xC1 CNTPCT 同点读回;主线程全链碰撞扫描 + exp-30 页实读全零后冻结候选)

碰撞口径:38 枚补丁只扫加号行,全部写入宏家族含 ARMDT_TMARK 三目双槽参与 y35a_win 直写;hosts.md 原建议 0x17..0x22 与 order-16 armdt 补丁碰撞,作废。rev4 新增 0xC1 与顺延金丝雀 0xC2 已重扫:全链 38 补丁加号行零写入者、解码器零标签、exp-30 页 struct 实读双零(python3 -I 实测 NONE)。

```
0xF000 槽域(exp-30b 新增/改判读,其余既有槽不动)
+------+------+------+------+------+------+------+------+
| 0x25 | 0x26 | 0x4D | 0x4E | 0x4F | 0x83 | 0x84 | 0x85 |
|CTL+1 | 末程 | 进入数| 69窗 | 6A窗 | N_MIN| N_LT | N_GE |
+------+------+------+------+------+------+------+------+
| 0x87 | 0xBC | 0xBD | 0xBE | 0xBF | 0xC1 | 0xC0 |
| P+1  | RQ+1 | RQn+1| rtcPop| CVAL | CNTPCT| 金丝雀(保留,零写入,rev3 已签不动) |
+------+------+------+------+------+------+
时钟域标注: 0xBE/0x26/0x8E/0x88/0x89/0x69/0x6A = abstime 域(mach_absolute_time)
            0xBF/0xC1 = CNTPCT 域(裸 mrs);跨域差分禁入判据(rev4 M1)
既有锚点(语义不变): 0x69/0x6A 全 boot write-once 快照 | 0x6B DEC 末值
                      0x86 tick 计数 | 0x88/0x89 末窗起点/deadline | 0x8E 末 tick 时刻
```

| 槽 | 语义 | 写入语义 | 宿主(引脚树实读行号) |
| --- | --- | --- | --- |
| 0x4D | 受保护等待进入次数 W(非「窗数」:同一 ENODEV 轮 storage-fallback 可 arm 两次,arm 后未必进睡眠;判据只依赖 W>=2/W==1,不依赖具体数值,无预期值预注册) | 递增,每次守卫通过的 wait 进入恰一次 | locks.c:1028,0x88 同点同守卫(四条件守卫逐字相同) |
| 0x4E | 0x69 快照归属窗号 | 与 0x69 同拍 write-once | Y35A_EXP30_WINDOW 宏内,0x69 写入同分支 |
| 0x4F | 0x6A 快照归属窗号 | 与 0x6A 同拍 write-once | 同上,0x6A 分支 |
| 0x83 | N_MIN:DEC 返回==0xA | 累计 | Y35A_EXP30_DEC 语句表达式内,0x6B 存储后 |
| 0x84 | N_LT:0xA<v<1920 | 累计 | 同上 |
| 0x85 | N_GE:v>=1920 | 累计 | 同上 |
| 0x87 | past_deadline_timers 镜像,+1 偏置 | 每 tick 覆盖(必达宿主) | rtclock_intr 入口 0x8E 后;extern uint64_t past_deadline_timers(timer_call.c:179,无头文件 extern,补丁自带) |
| 0xBC | RQ 队列到期路重装计数,+1 偏置 | timer_intr 入口见 0 写 1 布防;expire 分支内递增 | arm_timer.c:102 timer_queue_expire 调用分支(主线程实读判等) |
| 0xBD | RQn 量子到期路重装计数,+1 偏置 | 同上 | arm_timer.c:111 quantum_timer_expire 分支(主线程实读判等) |
| 0xBE | 停止点 cdp->rtcPop(abstime 域) | 每 tick 覆盖 | rtclock_intr 入口(此时 rtcPop 仍是上 tick 编程值) |
| 0xBF | 停止点 CNTP_CVAL_EL0(CNTPCT 域) | 每 tick 覆盖,独立单指令 mrs | 同上 |
| 0x25 | 停止点 CNTP_CTL_EL0,+1 偏置(rev4:合法 CTL=0 与缺失消歧) | 每 tick 覆盖存 CTL+1,独立单指令 mrs 后加常量 | 同上 |
| 0x26 | 最后一次 resync 编程 deadline 实参(abstime 域) | 覆盖 | arm_timer.c:193 setPop 调用后(全链零触及文件,干净 hunk) |
| 0xC1 | 停止点 CNTPCT_EL0(CNTPCT 域,rev4 新增第 14 槽) | 每 tick 覆盖,独立单指令 mrs | 同上;金丝雀保持 0xC0 不动(协作已签),0xC1/0xC2 均全链零写入者+页实读零,取 0xC1 |

关键语义裁决:
1. 0x69/0x6A 保持 exp-30 全 boot write-once 原语义(三页同槽直接可比),只加窗号伴随;第 2 秒速率 (0x6A−0x69) 仅当 0x4E==0x4F 时有定义(辅助观察量,§6);0x4E/0x4F < W 终值即证快照来自早期窗(跨窗混叠显式化)。
2. +1 偏置统一消零值歧义:读回 0=仪器缺失(rc=3);1=已布防/真零计数(合法观测,否定对应机制);>=2 减 1 即真计数。P 用必达宿主镜像(rtclock_intr),不依赖递增分支是否走过。rev4 扩展:0x25(CTL)同法 +1 偏置——CNTP_CTL 在 stock 树有第二写入者 _enable_virtual_timer(osfmk/arm64/machine_routines.c:1827-1833,fiq_context_init 调用,写 ENABLE=1);disable 路在链上补丁:native-y35a-armcpu-gic-v1.patch 的 ArmCpu::enableCPUTimeBase 写 enabled?1:2(补丁行 :752-753),quiesceCPU 调 false(:760),即 IMASK=1|ENABLE=0。CTL 采样点可合法读 0(复位态/初始化时序,ENABLE=0 且 IMASK=0),是合法观测而非缺失,裸「非零」齐全性判据会把合法零判 rc=3(0x61 事故同型);偏置后读回 1=真 CTL=0,归 C6 终态分支。
3. 0x61/0x63 采方案乙:内核零新增写入,沿用已合入的 49a6148 条件豁免(0x61 页自证 gGicV2=1、0x63 恒豁免);run plan 冻结条款登记豁免前提(gGicV2=1、cpus=1、无 self-ipi),改配置须同步收紧。前提校验执行位置(rev5,purity minor-6):cpus=1 与无 self-ipi 不在页内,由 binding/boot-args.bin 哈希闭包在 boot 前强制(exp-30 先例机制);解码器侧 0x63 豁免收紧为页内见证条件 0x98==1(boot-only 见证)可选加固,gGicV2 前提已由 0xA2 页内自证。两层各落 run plan 仪器节,不留悬空「校验」。布防值 3 方案登记为后续仪器层专项。
4. 三桶互斥完备:N_MIN=(v==0xA)、N_LT=(v!=0xA && v<1920)、N_GE=(v>=1920);sum>0 判 DEC 仪器活着,单桶零合法;sum 与独立调用计数无硬断言(SetIdlePop/ClearIdlePop 也调 DEC),但 sum==0 而 0x86>0 为仪器故障。
5. DEFAULT_RESERVED 迁 (0xC0,)(八保留槽全占用后金丝雀顺延,0xC0 全链零写入者+页实读零,rev3 协作已签不动);rev4 新增 0xC1 取未登记空洞(全链零写入者+页实读零+解码器零标签,实测 NONE),0xC2 留作下一金丝雀候补。保留槽违约 exit 2 语义不降级。
6. 时钟域纪律(rev4 M1):0x8E 存 mach_absolute_time = CNTPCT + cpu_base_timebase(osfmk/arm64/machine_routines.c:1611-1614),0xBF/0xC1 是 CNTPCT 裸域;cpu_base_timebase 冷启动为 0 但唤醒路径非零(osfmk/arm64/cpu.c:679/:684),不得作无登记前提。停止点硬件余量判读一律用同域对 0xBF−0xC1(exp-27 探针 0xB4−0xB5 成对采样先例);0xBE/0x26/0x8E 之间差分才属 abstime 域。跨域差分(如 0xBF−0x8E)禁入判据;若需域偏移旁证,用 0xC1 对 0x8E 同点差(即 cpu_base_timebase 实测值)显式输出,非零时登记而非隐式假设。

## 4. 可达性登记表(每槽宿主在本 run 冻结配置下必达或有哨兵)

| 槽 | 可达性论证 |
| --- | --- |
| 0x4D/0x4E/0x4F | 与 0x88/0x69/0x6A 同点同守卫,exp-30 页四槽非零实证 |
| 0x83/0x84/0x85 | 与 0x6B 同宿主同守卫,exp-30 页 0x6B=72618586 实证;sum>0 判活 |
| 0x87/0xBE/0xBF/0x25/0xC1 | 与 0x86/0x8E 同点(rtclock_intr 入口),exp-30 页 0x86=50016 实证每 tick 必达;0x25 偏置后任意 CTL 值(含真 0)均合法,0xBE rtcPop 全部赋值点非零(osfmk/arm64/cpu.c:542 EndOfAllTime 初始化或 delay+current_time,current_time>0;本板 arm64 构建,arm/cpu.c:331 为 32 位对应点,锚点以 arm64 为准) |
| 0xBC/0xBD | 宿主 timer_intr 每 tick 必达(0x86 实证);布防写在入口(必达),递增在条件分支;+1 偏置区分未布防与未到期 |
| 0x26 | timer_resync_deadlines 由 timer_intr:117 每 tick 尾调用;setPop 分支条件(:189-190)风暴期必中;若全 boot 未编程则读回 0 判 missing(与 0x8D=190216 编程实证矛盾即仪器故障) |
| 0x61/0x63 | 设计性不可达(裁决已闭环),条件豁免+冻结前提登记 |

LINKED-GATE 扩展(gen_linked_gate_30b.py 复制改锚,draft 5.4 采纳并适配 14 槽):
1. 基线换轨 exp-30 候选镜像(eb1c6a3f...):15 处修复位点 POSITIVE 双绿(30b 候选+exp-30 基线),NEGATIVE 保留 exp-29/28/27。
2. NEW_SLOTS 拆两组:exp-30 七槽「两镜像都在」(继承仪器);30b 十四槽「候选独有、exp-30 基线零命中」。
3. INSTR_FUNCS 增补(rev5 确定句):新增 _lck_mtx_sleep_deadline 进豁免集(gen_linked_gate.py:94-106 实读现值不含,证据绑定=0x4D/0x4E/0x4F 候选独有);rtclock_intr 已在集;arm_timer.c timer_intr 与 timer_resync_deadlines 宿主新增(证据绑定=0xBC/0xBD/0x26 候选独有)。DEC_HOSTS 证据绑定改口径(rev5,purity major-2):原断言「0x6B candidate-only、基线零命中」对 exp-30 新基线为假(三 DEC 宿主已含 0x6B,gen_linked_gate.py:642-649 实读),照抄必红;改为「0x6B 两镜像都在(继承仪器)且三桶槽 0x83/0x84/0x85 候选独有、exp-30 基线零命中」,与 NEW_SLOTS 拆两组同口径,normalize 测试新增用例锁该拆分语义。
4. cold-path __LINE__ 豁免(rev5 扩写,purity major-4):现行机制只豁免 _rtclock_intr.cold.N 单符号正则(gen_linked_gate.py:677)+恰一个 mov 立即数差等于文件净增行数(:419-433);locks.c :1028 之后 27 处 assert/panic(主线程 grep 实测),插入 N 行后其后全部函数的 cold 符号 __LINE__ 平移 N,现机制覆盖不住。修法:制作时从 exp-30 基线 disasm 枚举 locks.c/arm_timer.c 插入点之后受影响 cold 符号清单(连同各自预期 delta),清单与 ORDER38_SHA 一起证据绑定进 gen_linked_gate_30b.py,normalize 测试逐符号锁;若基线 disasm 实测零 cold 分裂则以零命中登记后豁免可免——先实测再写死,禁赌编译形态。rtclock.c 侧沿用 exp-30 累计 delta 先例(exp-30 +37 加本枚净增,制作时实测)。既有 ORDER35 用例不动,新增 30b 对应用例。
5. SHARED 归一化:30b 候选对 exp-30 基线,豁免集外全部函数指令流逐条相等——唯一差异一枚观测补丁的最强离线证明。
6. 宿主可达性静态检查(新增门,missing-slots-analysis D.5):每个新槽枚举写入宿主与 bl 调用者链,对冻结配置求值;0x61/0x63 登记「设计性不可达+条件豁免」并验证豁免前提槽 0xA2 写入点存在。

PROBE-GATE 扩展(gen_probe_gate_30b.py 照抄改锚,14 槽适配):POSITIVE=合成齐全页(14 新槽+七旧槽+0x61/0x63 零+0xA2=1)rc=0,C1/C2/C3/C4 各一条合成页命中分支标签;NEGATIVE=wrong-prefix/bad-size/尾 magic 破坏 rc=1、0xC0 非零 rc=2、旧契约下 0x83 非零仍 rc=2(保留集版本隔离)、新槽缺失 rc=3、0x87=0 rc=3、三桶全零而 0x6B 非零 rc=3、W=0 而 0x88 非零 rc=3、exp-30b prefix+新槽全零 rc=3(§5.8);BOUNDARY=rate_storm 5000/5001、带宽 0.8/1.25/0.1/0.2 闭区间边界、混合带 INCONCLUSIVE 标签、C5 双条件两分支(mixed 低+storm 高=持续期缩短;双低=风暴消失)、SHORT-BOOT 双零页 INCONCLUSIVE 标签;真实页回归=exp-29 页旧契约 rc=3、exp-30 页旧契约 amended rc=0、exp-31 页旧契约 rc=0,历史页禁用 30b 契约重判。

## 5. 解码器契约改动(TDD,先红后绿)

1. SLOT_LABELS 新增 14 条(含 0xC1);DEFAULT_RESERVED=(0xC0,)。
2. EXP30B_INSTRUMENTATION_SLOTS 齐全性判据:0x4D>=1;sum(0x83,0x84,0x85)>0;0x87>=1;0xBC>=1 且 0xBD>=1(布防保证);0xBE/0xBF/0xC1 非零且与 0x86 交叉核对;0x25>=1(+1 偏置,真 CTL=0 读回 1 合法,读回 0=缺失);0x26 非零;0x4E/0x4F 在对应秒界达到时非零且 <=0x4D。缺任一 rc=3。
3. 窗归属性输出:打印 0x4E/0x4F 对 W 的归属;0x4E!=0x4F 时显式抑制第 2 秒速率辅助行。
4. 偏置解码输出:P=0x87−1、RQ=0xBC−1、RQn=0xBD−1、CTL=0x25−1(读回 0 已判 missing,不会减出负值)。
5. 时钟域输出(rev4):停止点硬件余量=0xBF−0xC1(同 CNTPCT 域);域偏移旁证=0x8E−0xC1 同点差(≈cpu_base_timebase+入口延迟),非零大值(>量子级)时显式标注「abstime/CNTPCT 域偏移在场」,禁任何跨域差分入判据。
6. 负测试(每条独立用例):0xC0 非零 exit 2;0x87 读回 0 判 missing;三桶全零而 0x6B 非零判仪器故障;0x4D=0 判 missing;0xBC=0(未布防)判 missing 对 0xBC=1(布防未到期)合法;0x25=0 判 missing 对 0x25=1(真 CTL=0)合法归 C6;窗号>W 判仪器自洽失败;exp-30 真页在新契约下仍按旧七槽口径判(向后兼容,页代判别见第 8 条)。
7. 解码器新版本哈希在 run plan 显式引脚;历史 exp30-decode.txt 与 exp-29/30 页不可变。
8. 页代判别条款(协作评审 MAJOR-1 修订):页代钉死为 run plan 引脚的期望 KERNEL_PREFIX(16 hex,--expect-kernel-prefix 传入),新槽存在性完全退出页代判别。依据:主线程合成页复演(13 新槽全零+旧七槽正常+gGicV2=1,prefix eb1c6a3f...)现行解码器实跑 rc=0,若以新槽存在性判代,仪器全丢的 exp-30b 页会被当旧代页放行,绕过齐全性判据。实现:prefix→判据代映射表在 run plan Identity 显式列出并冻结(exp-30 prefix eb1c6a3fe29ec73c→旧七槽口径;exp-30b 新内核 prefix→EXP30B 齐全性判据),解码器按映射选判据、零启发式;exp-30b prefix 命中后新槽全零走本节第 2 条 rc=3。负测试补一条:合成「exp-30b prefix+新槽全零」页必须 rc=3,不得 rc=0。
9. 既有夹具迁移(协作评审 MINOR-3):tests/test_y35a_page_decoder.py:156 test_reserved_slot_nonzero_exits_2 现用 0x83:0xDEAD 夹具,新契约下 0x83 是合法 N_MIN,该用例迁 0xC0:0xDEAD,随本次解码器改动一并落地并跑红绿。

## 6. 判据预注册(采 criteria.md 第四节,RQ/RQn/P 一律用减偏置后真值;带宽 BOUND 冻结后不得调)

测量量:S=0x86(截至最后一次 rtclock tick 的全程计数);P=0x87−1(截至最后一次 tick 的 past_deadline_timers 累计值——镜像每 tick 覆盖,最后 tick 之后的入队事件不可见,rev5 purity minor-5 口径修正;S 同截断,P/S 分子分母同窗,比值判据不受影响);N_MIN/N_LT/N_GE=0x83/0x84/0x85,N_DEC=三桶和(DEC 宏内累计,含最后 tick 后调用,与 S 截断点不同——差异远小于带宽,登记);RQ=0xBC−1;RQn=0xBD−1(timer_intr 内累计,同 S 截断);W=0x4D。比值统一累计对,分窗快照只用于归窗。计数交错登记:cpus=1 下 rtclock_intr 读全局与入队路径 ++ 非原子交错最坏错 1,远小于 0.8/1.25 带宽,可忽略但预注册在案。

rate 定义条款(协作评审 MAJOR-2 修订,判据中的 rate 一律指此定义):
- 风暴判据速率 rate_storm = 0x69 / (1 s) = 0x69 Hz(同源快照速率:0x69 是首秒 write-once 计数,分子分母同窗,write-once 窗口定义即 1 秒)。C1/C3/C4 的 rate>5000 与 C5 的 rate<=5000 全部用 rate_storm。(rev3 删除原「严格式」句:实数代入 39195/((50006−39195)/19200000)=69609101.8 Hz 量纲错配,且两 write-once 锚点恰隔 19200000 ticks,任何严格式退化为平凡差值,无信息增量。)
- 辅助观察量(不入 C1-C7 任何判据):同窗第 2 秒速率 = (0x6A−0x69) Hz,仅 0x4E==0x4F 时有定义(exp-30 真页实算 10811 Hz);用于衰减形态描述,与 rate_storm 并列输出。
- 解码器现行 effective_rate = 0x86/((0x8E−0x88)/19200000)(line 255)是全程计数对末窗跨度的混叠口径:仅 W==1(0x4D==1)时可作判据;W>=2 时只作「全期平均」标注输出,禁入任何判据分支。误判路径实例:扰动使风暴持续期缩短(满强度约 1.5 s+低频尾巴 26 s)时混合 rate 约 2900 Hz,而 0x69 约 3.9 万证明首秒满强度——exp-31 实测正是此形态(0x69=38853,停点在 deadline 后 26.26 s)。
- C5 双条件:风暴消失 = rate_mixed<=5000 且 rate_storm<=5000 同时成立(W>=2 时 rate_mixed 仅作辅助观察量)。仅 rate_mixed<=5000 而 rate_storm>5000 → 不是风暴消失,是「持续期缩短/衰减提前」,归 C5 之外的归因分支(按 exp-31 补遗口径处理,登记形态对比后进 ADJUDICATION,不得记风暴消失)。

- C1 队列 past-deadline 自重装证实:0.8<=P/S<=1.25 且 N_LT/N_DEC>=0.8 且 RQ/S∈[0.8,1.25] 且 rate_storm>5000 Hz 且周期约 384 ticks → 驱动源=队列过期回调自重装环;H-A1 字面/H-A2 证伪,H-EXP30-ASM 证伪补全 → ADJUDICATION+LEARN,exp-30c 单行为变量对准成环回调(不改 MIN/ICFGR)。
- C2 量子路证实:0.8<=P/S<=1.25 且 RQn/S∈[0.8,1.25] 且 RQ/S<=0.2 → 成环点=thread_quantum_expire 经 priority.c:236 重入队;与 0x8D 约 10 ms 量子编程对 20 µs 实际间隔的矛盾联合判读 → exp-30c 对准量子编程路径。
- C3 H-A1 字面方向成立:N_MIN/S>=0.8 且 P/S<=0.1 且 rate_storm>5000 Hz → 非 past-deadline 贴 MIN 重编程;须解释 384 ticks 周期 → 先离线枚举 setPop 上游置过期路径,不足再议观测。
- C4 H-A2 复活:N_DEC/S<=0.1 且 P/S<=0.1 而 S 约 5 万、rate_storm>5000 Hz → 回投递层观测(EOI 后 ISPENDR/ISACTIVER 逐 tick),不改 ICFGR。
- C5 风暴消失(仪器齐全+进度不倒退+双条件:rate_mixed<=5000 且 rate_storm<=5000,定义见本节 rate 条款):定级 INCONCLUSIVE-ATTRIBUTION;行为中性复核(LINKED-GATE 归一化重查),查出行为差异按失败分支;扰动敏感则登记「仪器开销即变量」教训,更轻观测再上机。仅 rate_mixed<=5000 而 rate_storm>5000 不命中 C5,按 rate 条款归「持续期缩短」归因分支。
- C6 停止点终态(辅助,rev4 时钟域修正):abstime 域判读=0x26−0x8E 与 0x6B 末值同量级(软件编程远期);CNTPCT 域判读=0xBF−0xC1(硬件余量)远期、CTL=0x25−1 的 enable=1 且 imask=0 且 istatus=0 → 远期编程长睡证实;CTL imask=1 或 istatus=1 或 CTL==0(读回 1)或 0xBF−0xC1 贴脸/负余量 → 终态非长睡,D 节结论修订。禁 0xBF−0x8E 跨域差分(§3 裁决 6)。0x26 与 0xBE 差分(同 abstime 域)区分 tick 内编程 vs tick 后 idle 编程。
- C7 窗归属(辅助):W>=2 且 0x4E/0x4F<W → 跨窗混叠重建证实,(0x6A−0x69) 判读式作废入 LEARN;W=1 → 单窗衰减真实,修订裁决 D 节并通告协作;窗号>W → 仪器缺陷入 INCONCLUSIVE。
- INCONCLUSIVE 清单(预注册):缺必备槽 rc=3 / prefix 不匹配 / 无新鲜页 / fastboot 超时 / 0xC0 非零 rc=2;混合带 P/S∈(0.1,0.8) 或无桶占比>=0.8 且两路均不占优;S<5000 且 rate 边界附近;自洽失败(三桶和矛盾/窗号>W);0x69/0x6A 双零而 0x8E 非零:短 boot(首个等待窗不足 1 s)时两 write-once 快照合法为零,归 INCONCLUSIVE-SHORT-BOOT(rate_storm 无定义,判据矩阵不可用),不是仪器故障——区别于「三桶全零而 0x6B 非零」的真仪器故障;C5 扰动不可排除;矩阵未覆盖组合=INCONCLUSIVE-UNLISTED,禁现场发明解释。全部不重试 boot,device_run_allowed=false,进 ADJUDICATION。
- 带宽依据:exp-29/30 逐 tick 复现噪声约 0.004%,带宽 0.8/1.25/0.1/0.2 远大于噪声、远小于机制间数量级差(38 倍);DRAFT 评审可改,BOUND 冻结。

## 7. run plan 与门禁要点

- Identity:parent=Y35A-EXP-20261209-30(内核 eb1c6a3f...,INCONCLUSIVE);唯一变量=观测补丁;baseline 白名单 0fdeb572...(主,唯一单变量对照)+ba90a523...(历史参照);adjudicator 独立性声明。Identity 增列(协作评审附带要求):实验 manifest 变体文件名与其 sha256、观测补丁 sha256 显式引脚;prefix→判据代映射表(§5.8)在此冻结;新内核 KERNEL_PREFIX 由 CI 产物哈希闭包回填。
- 变体链纪律(协作评审附带要求):实验 manifest 变体是独立新文件,主链 ci/native-build-manifest.r208-fallback-v3.json 与 provenance 的 order 36(minicrypto)/37(HFS)条目零改动;order 38 append 只加观测补丁条目。观测补丁在变体 manifest(实验链内 order 36)与主链 manifest(order 38)两处的 sha256 逐字节同值,作为跨文件锚,binding 离线复演核对两文件同值。双 order 口径(全链 38/实验链段 36)在 Identity 与 binding 显式双登记防混淆。
- binding 字段(照 exp30-binding.json 结构扩展):kernel_sha/kernel_prefix/kernel_size/img_sha/img_size/kernel_artifact_sha256/native_run_id/native_artifact_digest/package_run_id/package_artifact_digest/manifest_sha256/source_provenance_sha256/order38_patch/order38_sha256;变体另列 experiment_manifest_sha256/experiment_chain_order 两字段。provenance 完整绑定沿用 exp-30 §3.1(IPSW 全量、BuildManifest、解压 cache、三组 r208 JSON、全部补丁 SHA、XnuPrelink revision、CI run/artifact 身份、最终 kernel/boot3.img SHA,构建时 CI 写全)。
- pre-image 双口径核验:观测补丁在链 0..35(实验变体基)与链 0..37(主链)两种树上 git apply --check 均须过(38 号文件集 rtclock.c/arm_timer.c/locks.c 与 36/37 不相交,wiring 侦察逐枚 +++ 头实测);vendor provenance 排除法合成树自动纳入 38 号,本补丁不碰 vendor 五文件,零冲突。
- Device operations/Forbidden/G0/锁协议/usb_watch/capture 参数逐字沿用 exp-30 模板(一次 boot、27 s watchdog、180 s capture、最多 3 attempt、finally 删锁、失败即 false),仅一处按事实更新:pre-boot 新鲜性基线(baseline_allowed 单条目)由 exp-29 页 ba90a523... 换为 exp-31 候选页 526471c47decd36e...(主线程实物 sha 判等,上一次上机是 exp-31,设备当前页应判等它防外来启动)。baseline 双角色显式分离(design-draft D7 采纳):新鲜性基线=exp-31 页;裁决对照基线=exp-30 页 0fdeb572...(唯一单变量对,风暴在场),exp-29 页作第三历史参照;exp-31 是双变量 run(minicrypto+HFS 同入链),不得充当单变量对照。
- BOUND 条件:pin head 推送(永久批准覆盖)+三 CI run API success+哈希闭包+双门禁 rc=0+binding 离线复演+PROBE-GATE 负测试覆盖矩阵每分支合成页(含混合带/自洽失败/哨兵/C5 低 rate 页)。
- HACK 登记:补丁内每插入点带 HACK(Y35A-EXP30B) 注释(契约测试锁字样),run plan HACK 节逐槽退役计划:DEC 三桶 0x83/0x84/0x85 与 P 导出 0x87 驱动源裁决后随 exp-30c 移除(C4 投递层命中则保留至投递层裁决完成);窗号 0x4D/0x4E/0x4F 随 order-27/28/29 等待探针被真实 IOBSD provider 替换时退役;RQ/RQn 0xBC/0xBD 成环点归属裁决闭环后移除;停止点 0xBE/0xBF/0x25/0x26 停止机制裁决闭环后移除(C6 屏蔽/滞留终态命中则保留至归因完成)。退役纪律:移除走新观测补丁或链段重排,不改本枚已绑定字节;历史证据与已裁决页永久保留原契约解码口径。
- 协调项(协作会话):判据矩阵过目(四条边界:快照同源/分母口径/单变量纪律/上界实算);实验 manifest 变体与 exp-31 链 36/37 的 order 空间隔离方案确认。

## 8. 观测扰动登记

每 tick 新增约 7 次 store+3 次 mrs(rev4 含 0xC1 CNTPCT);DEC 每次调用新增 3 比较+1 store。先验:exp-30 加七槽仪器后风暴逐 tick 复现 exp-29(计数差 2),扰动可忽略;本枚密度更高,若 C5 触发按预注册处理,不事后解释。