# exp-30b 纯观测候选设计(Y35A-EXP-20261210-30B)

状态:DESIGN rev6(rev6 一次吸收四路回收:协作 rev5 MAJOR——package 门三件套重定位(§2)、PACKAGE_SOURCE_FILES 闭包 MINOR、C5 进度锚可执行断言组(§6);semantics 镜头 BLOCK——C6 入口快照语义矛盾重写+P/S 上界显式分支+rate 负分母预注册分支;打下手可达性审计——0x26 刷新语义、RQn 结构性零合法分支、0x8D 量纲纠错;打下手落点缺口——run plan 量定义/夹具迁移/红绿闭包/裁决分叉全文同步。停止点五槽(0xBE/0xBF/0x25/0xC1/0x87)宿主从 rtclock_intr 入口迁到出口(timer_intr 调用返回后,源码 :358-359 实读),14 槽集合不变,入口锚 0x86/0x8E 字节不动。rev5 purity 全吸收、rev4 三实质改动与 rev3 四边界协作已签字。冻结条件:协作对 rev6 最终 diff 核对+本报告全部实物核验(已完成,见编制行),通过后冻结并升 run plan BOUND)。
编制:主线程,2026-12-10 12:10 CST;rev2 12:25;rev3 12:32;rev4 12:41;rev5 12:47;rev6 13:10 CST。真源:四路侦察报告与三镜头验证(/tmp/exp30b-design-recon/ 含 verify-semantics.md)+ 主线程碰撞裁决(mainthread-collision-adjudication.md,覆盖 hosts.md 第 6 节错误分配)+ 打下手三份审计(/tmp/exp30b-helper/arm-timer-reachability.md、cold-symbols.md、ci-test-coverage-gap.md)+ storage audit C5 进度锚(两页槽值主线程 python3 -I struct 复算判等)+ 协作评审实物复演。rev6 全部指认经主线程实物核验后吸收:ALLOWED_NATIVE_MANIFESTS(:51-55)/resolve_native_manifest(:463-471)/调用点(:1013)/needs 先例(:1004/:737)/prelink-diagnostic job 头(:1216-1218)逐处实读;arm_timer.c:189-193、rtclock.c:367-368/:390、timer_call.c:747/:777、priority.c:236、sched_prim.c:2319/:2354/:3130/:3135 逐处实读;0x8D 标签实读为 "CNTP_TVAL_EL0 after assert"(exp27 探针,exp-30 页 0x2E708=190216 ticks≈9.9 ms),非编程计数。
上游裁决:exp-30 INCONCLUSIVE(LOG 10:46),仪器可达性缺口定性;风暴逐 tick 复现 exp-29,方向指向 past-deadline 自重装家族;exp-31 补遗(efa7996 版 RESULT)证实早期强度几乎不变、持续期缩短、尾部低频持续 26.26 s。

## 1. 目标与假设

观测目标:判定 50 kHz 定时器风暴的驱动源。唯一差异 = 一枚纯观测补丁(order 38),不改任何行为代码、不动 15 处分号修复、不改 DECREMENTER_MIN/ICFGR。

- 主假设 H-EXP30B-PD:timer_call 过期入队分支(timer_call.c:639 队列路 / :737 量子路,调用语句行;:638/:736 是 if 条件行,semantics 发现 8 纠正)把 deadline 改写为 now+192 ticks(PAST_DEADLINE_TIMER_ADJUSTMENT_NS=10µs,:183/:217),加约 192 ticks 处理往返,恰合实测 384 ticks 周期签名。
- 竞争 H-A1 字面:非 past-deadline 来源的纯 MIN 环(已被频率算术弱化:MIN=10 ticks 理论上限 1.92 MHz 对实测 50 kHz 差 38 倍,须解释周期)。
- 竞争 H-A2 复活:投递层电平滞留(exp-30 排水证据反对,新仪器若证 DEC/P 均低则复活)。
- 成功定义(与 exp-30 模板最大差异,run plan Rulings 显式登记):仪器齐全 + 判据矩阵命中 C1/C2/C3/C4 之一(驱动源判定完成);rate 高低本身不是成败轴。

## 2. 单变量纪律与链组织

- 新补丁独立文件 `patches/xnu/native-y35a-exp30b-instrumentation-v1.patch`,order 38 append 进 ci/native-build-manifest.r208-fallback-v3.json 与 ci/native-source-provenance.r208-fallback-v3.json 两处(逐字节同值,改后重算 provenance 哈希回写 manifest)。wiring 侦察实证:verify_r208_fallback_v3_source.py 无 order 上限硬编码,该脚本零改动;但 package 侧硬门必须参数化(rev5 purity blocker、rev6 协作 MAJOR 重定位,见下「package 门参数化」条),「全 CI 零改动」声明作废。38 号只碰 rtclock.c/arm_timer.c/locks.c(+宏),与 36(minicrypto)/37(HFS)文件集不相交,两种树上均干净应用。
- 构建链段截取(方案 A,run plan Rulings 定死):上机镜像以 exp-30 pin head 925773a 的 manifest blob(sha 0d00c595...,链 0..35,flags 三项 --y35a-a53/--phase-a-amfi/--y35a-storage-fallback)为基,另立实验专用 manifest 变体 append 本观测补丁(实验链内 order 36),不含 minicrypto/HFS;同时另立配对实验 provenance JSON(链 0..35+36,契约节照抄 pin blob),先落 provenance 再重算其 sha 回写实验 manifest.source_provenance_sha256(verify_r208_fallback_v3_source.py:140-160 要求存在+哈希闭包+patches 四元组全等,实读证实)。变体契约节 flags 必须取 pin blob 三项(--y35a-a53/--phase-a-amfi/--y35a-storage-fallback),禁止从工作树主链 manifest(现值五项,含 --native-minicrypto/--native-hfs)抄 flags——带 36/37 flag 与「实验链不含 36/37」自相矛盾(rev6 协作提示,run plan 控制变量节同口径)。对照基线 = exp-30 候选页 0fdeb572...(白名单),历史参照 exp-29 页 ba90a523...。不重新上机采 baseline。
- package 门参数化(rev6 重定位,协作 MAJOR 实物核验后三件套,预注册接线变更项):方案 A 的实验 manifest 按现状过不了 package CI 硬门,主线程逐处实读证实——①workflow 白名单:y35a-ci-package.yml:561-571 manifest case 只收 r208/fallback-v2/fallback-v3 三路径,其余 exit 1;②脚本白名单(真正拦 package job 的门,rev5 漏列):build_y35a_ci_package.py:51-55 ALLOWED_NATIVE_MANIFESTS 常量只收同三路径,resolve_native_manifest(:463-471)对集外路径 raise ValueError,主构建路径 build_package 在 :1013 调用,实验 manifest 直接抛错;③rev5 原列的「:1321-1345 payload 校验硬编码 fallback-v3」实归属 prelink-diagnostic job(:1216 起,if 条件 inputs.native_manifest_path=='prelink-diagnostic',:1218 实读),实验 run 走真实 manifest 路径该 job 根本不执行,不是拦截点。package job 构建步已参数化:env NATIVE_BUILD_MANIFEST_PATH=needs.validate.outputs.native_manifest_path(:1004)传 --native-manifest(:1096);validate_native_artifact 本身以 native_manifest_path 形参绑定(:257-261 plan.manifest_sha256 判等+:269-278 patches 全等),白名单放行后零改动。修法三件套(入 run plan Rulings):①workflow :561-571 case append 实验 manifest 路径;②ALLOWED_NATIVE_MANIFESTS append 同路径+契约测试正负用例(tests/test_ci_y35a_package.py:1001 test_candidate_native_manifest_is_selectable_but_external_paths_are_not 现成模板,正例=实验路径可选、负例=集外/仓外路径必拒);③prelink-diagnostic :1321 硬编码顺手参数化为 needs.validate.outputs.native_manifest_path(可选项,消除同类硬编码)。跨 job 引用一律走 needs.validate.outputs.native_manifest_path(:333 已导出,:1004/:737 现成先例),禁写 steps.native_manifest.outputs.path(package job 内跨 job 不可达)。MINOR 同笔(协作):实验 manifest+配对 provenance 两新文件 append 进 PACKAGE_SOURCE_FILES(build_y35a_ci_package.py:56 起,package_source.files 哈希闭包 :1241-1243 实读),membership 测试(test_local_packaging_helpers_are_bound_into_provenance,:975 起)同步加两断言。workflow 改动进契约测试与 paths 覆盖核对。替代路线(实验链临时写回 fallback-v3 文件)违反 order 0..37 字节不动红线,不采纳。unixnu-native-build.yml dispatch inputs.manifest 接受任意仓内路径(实读),native 环零改动。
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
| 0x87 | past_deadline_timers 镜像,+1 偏置 | 每 tick 覆盖(必达宿主) | rtclock_intr 出口,timer_intr(user_mode, pc) 调用返回后(rtclock.c:358-359,rev6 semantics blocker 修订:出口采样含末 tick 自身入队事件,残余损失仅停后线程侧);extern uint64_t past_deadline_timers(timer_call.c:179,无头文件 extern,补丁自带) |
| 0xBC | RQ 队列到期路重装计数,+1 偏置 | timer_intr 入口见 0 写 1 布防;expire 分支内递增 | arm_timer.c:102 timer_queue_expire 调用分支(主线程实读判等) |
| 0xBD | RQn 量子到期路重装计数,+1 偏置 | 同上 | arm_timer.c:111 quantum_timer_expire 分支(主线程实读判等) |
| 0xBE | 停止点 cdp->rtcPop(abstime 域) | 每 tick 覆盖 | rtclock_intr 出口,timer_intr 返回后(rev6:此时 rtcPop 是本 tick resync 后的编程值,末 tick 若编远期即长睡终态直接可见) |
| 0xBF | 停止点 CNTP_CVAL_EL0(CNTPCT 域) | 每 tick 覆盖,独立单指令 mrs | 同上出口点 |
| 0x25 | 停止点 CNTP_CTL_EL0,+1 偏置(rev4:合法 CTL=0 与缺失消歧) | 每 tick 覆盖存 CTL+1,独立单指令 mrs 后加常量 | 同上出口点 |
| 0x26 | 最后一次真正重编程的 deadline 实参(abstime 域) | 覆盖(仅 setPop 实际执行时刷新,rev6 可达性审计 F4:同 deadline 重装与三 deadline 全清空成批跳过) | arm_timer.c:193 setPop 调用后(全链零触及文件,干净 hunk) |
| 0xC1 | 停止点 CNTPCT_EL0(CNTPCT 域,rev4 新增第 14 槽) | 每 tick 覆盖,独立单指令 mrs | 同上出口点,与 0xBF 同拍;金丝雀保持 0xC0 不动(协作已签),0xC1/0xC2 均全链零写入者+页实读零,取 0xC1 |

出口采样纪律(rev6,semantics 镜头 blocker 修订):0xBE/0xBF/0x25/0xC1/0x87 五槽宿主=rtclock_intr 出口(rtclock.c:358 timer_intr(user_mode, pc) 调用之后、函数返回前)。理由:入口快照拍的是「引发本次中断的到期值」——CNTPCT>=CVAL 电平 assert 才会进中断,重编程全在 splclock 关中断上下文(timer_resync_deadlines 入口 splclock,arm_timer.c:163-164;ml_set_decrementer 断言关中断),入口时刻 0xBF−0xC1 恒为零附近或负值,「远期长睡」分支按入口语义不可达、「贴脸/负余量」对正常自然停止恒触发。出口采样拍到本 tick 处理完毕后的终态,自然停止的末 tick 编远期即直接见证。入口锚 0x86(Y35A_RTC_TICK)/0x8E(0x8E 槽)字节不动,单变量纪律不破坏。残余盲区显式登记:末 tick 之后 idle 路/线程侧再编程不可见(无下一次 tick 覆盖),该段由 0x26(最后真正重编程)与 0x6B 间接推断,判读降级为间接证据;「末 tick=风暴停止 tick」是经验先验非结构保证(exp-30 页 0x8E 停后静止 33 s 实证),见证方式=0x8E 对捕获时刻静止间隔+0x86 终值对 0x6A 残量,重合不成立时停止点读的是停后状态,判读降级(semantics 发现 7)。

行号口径条款(rev6.1,打下手 insertion-anchors.md+主线程两树独立复核判等):本表「引脚树实读行号」是 pin 源码树(494ffe1c 干净态语义)锚,制作 hunk 一律以建链后真树实测锚为准——已实测两处漂移:locks.c 0x88 写入点 pin 树 :1028→建链后 :1011(−17,exp25-scratch 脏树 wait 探针文本与链上补丁不同份,脏树行号在链上必然错位);rtclock.c timer_intr(user_mode, pc) 调用 pin 树 :358→建链后 :395(+37=exp-30 补丁净增);arm_timer.c :102/:111/:117/:193 零漂移(exp-30 补丁未触及)。tree35/tree37 三宿主文件 sha256 同值(pre-image 单态),行号两树通用。逐槽建链后锚:0x4D 在 locks.c:1011 后(复用 Y35A_TIMER_SLOT 宏,四条件守卫自动逐字相同;读改写实参在守卫内求值,安全);0x4E/0x4F 在 rtclock.c:116/:119 各分支内用 y35a_win[0x4D] 读窗号;0x83/0x84/0x85 在 Y35A_EXP30_DEC(:124-125)0x6B 写后三分支读改写,返回值仍 y35a_dec;0x87/0xBE/0xBF/0x25/0xC1 在 :395 后 :396 前;0xBC/0xBD 布防在 timer_intr 入口(:74 后同点 write-once),递增在 :102/:111 分支体内;0x26 在 :193 后。0x4D 读改写写法系宏展开推导未编译验证(uncertain 登记),编译报错则改专用宏复制四条件守卫,语义不变。

关键语义裁决:
1. 0x69/0x6A 保持 exp-30 全 boot write-once 原语义(三页同槽直接可比),只加窗号伴随;第 2 秒速率 (0x6A−0x69) 仅当 0x4E==0x4F 时有定义(辅助观察量,§6);0x4E/0x4F < W 终值即证快照来自早期窗(跨窗混叠显式化)。
2. +1 偏置统一消零值歧义:读回 0=仪器缺失(rc=3);1=已布防/真零计数(合法观测,否定对应机制);>=2 减 1 即真计数。P 用必达宿主镜像(rtclock_intr 出口,rev6),不依赖递增分支是否走过。rev4 扩展:0x25(CTL)同法 +1 偏置——CNTP_CTL 在 stock 树有第二写入者 _enable_virtual_timer(osfmk/arm64/machine_routines.c:1827-1833,fiq_context_init 调用,写 ENABLE=1);disable 路在链上补丁:native-y35a-armcpu-gic-v1.patch 的 ArmCpu::enableCPUTimeBase 写 enabled?1:2(补丁行 :752-753),quiesceCPU 调 false(:760),即 IMASK=1|ENABLE=0。CTL 采样点可合法读 0(复位态/初始化时序,ENABLE=0 且 IMASK=0),是合法观测而非缺失,裸「非零」齐全性判据会把合法零判 rc=3(0x61 事故同型);偏置后读回 1=真 CTL=0,归 C6 终态分支。
3. 0x61/0x63 采方案乙:内核零新增写入,沿用已合入的 49a6148 条件豁免(0x61 页自证 gGicV2=1、0x63 恒豁免);run plan 冻结条款登记豁免前提(gGicV2=1、cpus=1、无 self-ipi),改配置须同步收紧。前提校验执行位置(rev5,purity minor-6):cpus=1 与无 self-ipi 不在页内,由 binding/boot-args.bin 哈希闭包在 boot 前强制(exp-30 先例机制);解码器侧 0x63 豁免收紧为页内见证条件 0x98==1(boot-only 见证)可选加固,gGicV2 前提已由 0xA2 页内自证。两层各落 run plan 仪器节,不留悬空「校验」。布防值 3 方案登记为后续仪器层专项。
4. 三桶互斥完备:N_MIN=(v==0xA)、N_LT=(v!=0xA && v<1920)、N_GE=(v>=1920);sum>0 判 DEC 仪器活着,单桶零合法;sum 与独立调用计数无硬断言(SetIdlePop/ClearIdlePop 也调 DEC),但 sum==0 而 0x86>0 为仪器故障。
5. DEFAULT_RESERVED 迁 (0xC0,)(八保留槽全占用后金丝雀顺延,0xC0 全链零写入者+页实读零,rev3 协作已签不动);rev4 新增 0xC1 取未登记空洞(全链零写入者+页实读零+解码器零标签,实测 NONE),0xC2 留作下一金丝雀候补。保留槽违约 exit 2 语义不降级。
6. 时钟域纪律(rev4 M1):0x8E 存 mach_absolute_time = CNTPCT + cpu_base_timebase(osfmk/arm64/machine_routines.c:1611-1614),0xBF/0xC1 是 CNTPCT 裸域;cpu_base_timebase 冷启动为 0 但唤醒路径非零(osfmk/arm64/cpu.c:679/:684),不得作无登记前提。停止点硬件余量判读一律用同域对 0xBF−0xC1(exp-27 探针 0xB4−0xB5 成对采样先例);0xBE/0x26/0x8E 之间差分才属 abstime 域。跨域差分(如 0xBF−0x8E)禁入判据;若需域偏移旁证,用 0xC1 对 0x8E 同点差(即 cpu_base_timebase 实测值)显式输出,非零时登记而非隐式假设。

## 4. 可达性登记表(每槽宿主在本 run 冻结配置下必达或有哨兵)

| 槽 | 可达性论证 |
| --- | --- |
| 0x4D/0x4E/0x4F | 与 0x88/0x69/0x6A 同点同守卫,exp-30 页四槽非零实证 |
| 0x83/0x84/0x85 | 与 0x6B 同宿主同守卫,exp-30 页 0x6B=72618586 实证;sum>0 判活 |
| 0x87/0xBE/0xBF/0x25/0xC1 | rtclock_intr 出口(rev6),与入口 0x86/0x8E 同函数直线代码,timer_intr 三段 if 无 return/goto(arm_timer.c:95-117 实读,打下手审计确认),入口必达即出口必达,exp-30 页 0x86=50016 实证;0x25 偏置后任意 CTL 值(含真 0)均合法;0xBE rtcPop 出口值:timer_intr:115 先置 EndOfAllTime(非零),resync 走 setPop 则 delay+current_time(current_time>0),跳过则保持 EndOfAllTime,全部赋值点非零(osfmk/arm64/cpu.c:542 初始化同;本板 arm64 构建,arm/cpu.c:331 为 32 位对应点,锚点以 arm64 为准);0xC1 出口 CNTPCT>0 恒成立 |
| 0xBC/0xBD | 宿主 timer_intr 每 tick 必达(0x86 实证);布防写在入口(必达),递增在条件分支;+1 偏置区分未布防与未到期。rev6 可达性审计 F5:0xBD 递增分支(:109-111)需 quantum_deadline>0 且到期,布防唯一路径 quantum_timer_set_deadline(arm_timer.c:142-152),调用者仅 timer_call.c:747(enter)/:777(cancel),上游 priority.c:236、sched_prim.c:2354/:3130(enter)与 :2319/:3135(cancel),全部实读;cpus=1 且无 timesharing 线程时该分支可全程不进,RQn 真零(读回 1)是合法观测,C2 判「不适用」非证伪(§6)。F6:两分支不互斥(同 tick 可都进/都不进),RQ+RQn 不必等于 S,无此断言 |
| 0x26 | timer_resync_deadlines 由 timer_intr:117 每 tick 尾调用,但 setPop 分支条件(:189-190,实读 (deadline==EndOfAllTime)||((deadline>0)&&(rtcPop!=deadline)))非每 tick 必中:同 deadline 连续重装(setPop 内 rtcPop=delay+current_time,rtclock.c:390;deadline<=now 恒返 DECREMENTER_MIN,:367-368)与三 deadline 全清空两种情形跳过 :193(rev6 F4)。语义=风暴期首次布防必中、同 deadline 重装成批跳过,0x26 记「最后一次真正重编程」非「每 tick 刷新」。全 boot 未编程读回 0 判 missing;编程在场旁证=0x8D(exp-30 页 0x2E708=190216 ticks≈9.9 ms 的 CNTP_TVAL after-assert 快照,exp27 探针,非编程计数——rev5 表述「0x8D=190216 编程实证」量纲误用,rev6 纠正)+0x86=50016 tick 流本身 |
| 0x61/0x63 | 设计性不可达(裁决已闭环),条件豁免+冻结前提登记 |

LINKED-GATE 扩展(gen_linked_gate_30b.py 复制改锚,母本全路径 evidence/gates/2026-12-10T0015Z-exp30/gen_linked_gate.py,不在 scripts/ci/,draft 5.4 采纳并适配 14 槽;下文 gen_linked_gate.py 行号均指该母本):
1. 基线换轨 exp-30 候选镜像(eb1c6a3f...):15 处修复位点 POSITIVE 双绿(30b 候选+exp-30 基线),NEGATIVE 保留 exp-29/28/27。
2. NEW_SLOTS 拆两组:exp-30 七槽「两镜像都在」(继承仪器);30b 十四槽「候选独有、exp-30 基线零命中」。
3. INSTR_FUNCS 增补(rev5 确定句):新增 _lck_mtx_sleep_deadline 进豁免集(gen_linked_gate.py:94-106 实读现值不含,证据绑定=0x4D/0x4E/0x4F 候选独有);rtclock_intr 已在集;arm_timer.c timer_intr 与 timer_resync_deadlines 宿主新增(证据绑定=0xBC/0xBD/0x26 候选独有)。DEC_HOSTS 证据绑定改口径(rev5,purity major-2):原断言「0x6B candidate-only、基线零命中」对 exp-30 新基线为假(三 DEC 宿主已含 0x6B,gen_linked_gate.py:642-649 实读),照抄必红;改为「0x6B 两镜像都在(继承仪器)且三桶槽 0x83/0x84/0x85 候选独有、exp-30 基线零命中」,与 NEW_SLOTS 拆两组同口径,normalize 测试新增用例锁该拆分语义。
4. cold-path __LINE__ 豁免(rev5 扩写、rev6 打下手基线 disasm 实测落数):现行机制只豁免 _rtclock_intr.cold.N 单符号正则(gen_linked_gate.py:677)+恰一个 mov 立即数差等于文件净增行数(:419-433),覆盖不住多符号平移。基线实测(/tmp/exp30b-helper/cold-symbols.md,基线 disasm 93,533,148 B,cold 符号 7643 条,基线/候选名单多重集相等):locks.c 名下 cold 27 条;:1028 宿主 lck_mtx_sleep_deadline(1003-1119)本体零 cold;插入点后 assert/panic 27 处落 10 函数,但受影响 cold 符号 25 条(lck_grp_init.cold.1 :344 与 lck_grp_lckcnt_decr.cold.1 :466 在插入点之前,不受平移)。arm_timer.c 名下 4 条(timer_intr.cold.1/2、timer_resync_deadlines.cold.1、quantum_timer_set_deadline.cold.1),文件归属靠架构推理(arm64 镜像排除 i386 同名),标 uncertain,制作时以链接 map/dSYM DW_AT_decl_file 或 __cstring xref 定归属。修法:受影响 cold 清单(locks.c 25 条为基线实测下界+arm_timer.c 4 条待定归属)连同各自预期 delta(按补丁实际插入行位置逐函数算,制作时回填,基线报告无调试段不产出行号映射)与 ORDER38_SHA 一起证据绑定进 gen_linked_gate_30b.py,normalize 测试逐符号锁;先实测再写死,禁赌编译形态。rtclock.c 侧沿用 exp-30 累计 delta 先例(exp-30 +37 加本枚净增,制作时实测;出口五槽插入点在 :358-359,:365 起的 DEC hunk 与 cold 分裂点相对位置制作时重算)。既有 ORDER35 用例不动,新增 30b 对应用例。
4a. normalize 契约测试接线(rev6,打下手 CI 缺口审计):tests/test_y35a_linked_gate_normalize.py 在全部 11 个 workflow 零命中(唯一属 exp-30 判据面且完全未接线的测试文件),锁 normalize_rich 的地址生成语义/页注解漂移/adrp+add lo12/等价形判等与调用目标/opcode/立即数变化判不等——30b LINKED-GATE 直接依赖它,必须与 gen_linked_gate_30b.py、tests/test_y35a_exp30b_instrumentation.py、改版 tests/test_y35a_page_decoder.py 同批登记进 unixnu-validation.yml pytest 清单。GATE_INPUTS 是声明驱动非自动发现(现仅 2 条),新 gate 必须手工登记才被 paths 断言管到,evidence/ 不在两套 paths 目录通配内——gen_linked_gate_30b.py 若落 evidence/gates/ 须显式登记,否则输入漂移无人拦。49 个未进 CI 测试文件中 19 个已由其他 workflow 执行、C 类 29 个引用的 r138-r261 补丁三处 ABSENT 禁整批绑入(setUpClass read_text 直接报错),本批只绑上述判据面文件,不做全量补线(范围纪律)。
5. SHARED 归一化:30b 候选对 exp-30 基线,豁免集外全部函数指令流逐条相等——唯一差异一枚观测补丁的最强离线证明。
6. 宿主可达性静态检查(新增门,missing-slots-analysis D.5):每个新槽枚举写入宿主与 bl 调用者链,对冻结配置求值;0x61/0x63 登记「设计性不可达+条件豁免」并验证豁免前提槽 0xA2 写入点存在。

PROBE-GATE 扩展(gen_probe_gate_30b.py 照抄改锚,14 槽适配):POSITIVE=合成齐全页(14 新槽+七旧槽+0x61/0x63 零+0xA2=1)rc=0,C1/C2/C3/C4 各一条合成页命中分支标签;NEGATIVE=wrong-prefix/bad-size/尾 magic 破坏 rc=1、0xC0 非零 rc=2、旧契约下 0x83 非零仍 rc=2(保留集版本隔离)、新槽缺失 rc=3、0x87=0 rc=3、三桶全零而 0x6B 非零 rc=3、W=0 而 0x88 非零 rc=3、exp-30b prefix+新槽全零 rc=3(§5.8);BOUNDARY=rate_storm 5000/5001、带宽 0.8/1.25/0.1/0.2 闭区间边界、混合带 INCONCLUSIVE 标签、C1-M 上界外分支(P/S>1.25 命中标签非 UNLISTED)、C2 不适用分支(0xBD=1)、负分母页(0x8E<0x88,rate_mixed 无定义单条件退化)、C4 S=5000 边界、C5 双条件两分支(mixed 低+storm 高=持续期缩短;双低=风暴消失)、C5 进度锚偏离页(0x68=0 或 0xBA=0 必判失败分支)、出口贴脸页(0xBF−0xC1 小值命中非长睡)、SHORT-BOOT 双零页 INCONCLUSIVE 标签;真实页回归=exp-29 页旧契约 rc=3、exp-30 页旧契约 amended rc=0、exp-31 页旧契约 rc=0,历史页禁用 30b 契约重判。

## 5. 解码器契约改动(TDD,先红后绿)

1. SLOT_LABELS 新增 14 条(含 0xC1);DEFAULT_RESERVED=(0xC0,)。
2. EXP30B_INSTRUMENTATION_SLOTS 齐全性判据:0x4D>=1;sum(0x83,0x84,0x85)>0;0x87>=1;0xBC>=1 且 0xBD>=1(布防保证);0xBE/0xBF/0xC1 非零且与 0x86 交叉核对;0x25>=1(+1 偏置,真 CTL=0 读回 1 合法,读回 0=缺失);0x26 非零;0x4E/0x4F 在对应秒界达到时非零且 <=0x4D。缺任一 rc=3。
3. 窗归属性输出:打印 0x4E/0x4F 对 W 的归属;0x4E!=0x4F 时显式抑制第 2 秒速率辅助行。
4. 偏置解码输出:P=0x87−1、RQ=0xBC−1、RQn=0xBD−1、CTL=0x25−1(读回 0 已判 missing,不会减出负值)。
5. 时钟域输出(rev4;rev6 采样点修正):停止点硬件余量=0xBF−0xC1(同 CNTPCT 域,出口同拍);域偏移旁证=0x8E−0xC1 差(0x8E 入口、0xC1 出口,≈cpu_base_timebase+单次 tick 处理时长,冷 boot 零偏移先验由 exp-30 页 0xB5−0x88=87 ticks 入口延迟量级实证),远超量子级时显式标注「abstime/CNTPCT 域偏移在场或 tick 处理超长」,禁任何跨域差分入判据。
6. 负测试(每条独立用例):0xC0 非零 exit 2;0x87 读回 0 判 missing;三桶全零而 0x6B 非零判仪器故障;0x4D=0 判 missing;0xBC=0(未布防)判 missing 对 0xBC=1(布防未到期)合法;0x25=0 判 missing 对 0x25=1(真 CTL=0)合法归 C6;窗号>W 判仪器自洽失败;exp-30 真页在新契约下仍按旧七槽口径判(向后兼容,页代判别见第 8 条)。
7. 解码器新版本哈希在 run plan 显式引脚;历史 exp30-decode.txt 与 exp-29/30 页不可变。
8. 页代判别条款(协作评审 MAJOR-1 修订):页代钉死为 run plan 引脚的期望 KERNEL_PREFIX(16 hex,--expect-kernel-prefix 传入),新槽存在性完全退出页代判别。依据:主线程合成页复演(13 新槽全零+旧七槽正常+gGicV2=1,prefix eb1c6a3f...)现行解码器实跑 rc=0,若以新槽存在性判代,仪器全丢的 exp-30b 页会被当旧代页放行,绕过齐全性判据。实现:prefix→判据代映射表在 run plan Identity 显式列出并冻结(exp-30 prefix eb1c6a3fe29ec73c→旧七槽口径;exp-30b 新内核 prefix→EXP30B 齐全性判据),解码器按映射选判据、零启发式;exp-30b prefix 命中后新槽全零走本节第 2 条 rc=3。负测试补一条:合成「exp-30b prefix+新槽全零」页必须 rc=3,不得 rc=0。
9. 既有夹具迁移(协作评审 MINOR-3):tests/test_y35a_page_decoder.py:156 test_reserved_slot_nonzero_exits_2 现用 0x83:0xDEAD 夹具,新契约下 0x83 是合法 N_MIN,该用例迁 0xC0:0xDEAD,随本次解码器改动一并落地并跑红绿。

## 6. 判据预注册(采 criteria.md 第四节,RQ/RQn/P 一律用减偏置后真值;带宽 BOUND 冻结后不得调)

测量量(run plan 逐字同步,禁压缩):S=0x86(截至最后一次 rtclock tick 的全程计数);P=0x87−1(截至最后一次 tick 出口的 past_deadline_timers 累计值——镜像每 tick 出口覆盖,rev6 出口采样含末 tick 自身入队事件,残余不可见段仅停后线程侧事件,量级 O(1)-O(几);S 同截断口径,P/S 分子分母同窗);N_MIN/N_LT/N_GE=0x83/0x84/0x85,N_DEC=三桶和(DEC 宏内累计,含最后 tick 后调用,与 S 截断点不同——差异远小于带宽,登记);RQ=0xBC−1;RQn=0xBD−1(timer_intr 内累计,同 S 截断);W=0x4D。比值统一累计对,分窗快照只用于归窗。RQ+RQn 与 S 无恒等断言(rev6 F6:两分支不互斥,同 tick 可双进/双不进)。计数交错登记:cpus=1 下 rtclock_intr 读全局与入队路径 ++ 非原子交错最坏错 1,远小于 0.8/1.25 带宽,可忽略但预注册在案。

rate 定义条款(协作评审 MAJOR-2 修订,判据中的 rate 一律指此定义):
- 风暴判据速率 rate_storm = 0x69 / (1 s) = 0x69 Hz(同源快照速率:0x69 是首秒 write-once 计数,分子分母同窗,write-once 窗口定义即 1 秒)。C1/C3/C4 的 rate>5000 与 C5 的 rate<=5000 全部用 rate_storm。(rev3 删除原「严格式」句:实数代入 39195/((50006−39195)/19200000)=69609101.8 Hz 量纲错配,且两 write-once 锚点恰隔 19200000 ticks,任何严格式退化为平凡差值,无信息增量。)
- 辅助观察量(不入 C1-C7 任何判据):同窗第 2 秒速率 = (0x6A−0x69) Hz,仅 0x4E==0x4F 时有定义(exp-30 真页实算 10811 Hz);用于衰减形态描述,与 rate_storm 并列输出。
- 解码器现行 effective_rate = 0x86/((0x8E−0x88)/19200000)(line 255)是全程计数对末窗跨度的混叠口径:仅 W==1(0x4D==1)时可作判据;W>=2 时只作「全期平均」标注输出,禁入任何判据分支。误判路径实例:扰动使风暴持续期缩短(满强度约 1.5 s+低频尾巴 26 s)时混合 rate 约 2900 Hz,而 0x69 约 3.9 万证明首秒满强度——exp-31 实测正是此形态(0x69=38853,停点在 deadline 后 26.26 s)。
- 负分母/无 rate 预注册分支(rev6,semantics 发现 2):0x8E<0x88(末窗零 tick,风暴归属早窗,合法几何——exp-30 裁决 D 节末窗仅约 10 次 tick)或 0x8E==0x88(elapsed=0)时,现行解码器跳过 rate 行(:252 守卫实读),rate_mixed 无定义。此分支不落 UNLISTED:风暴在场性一律由 rate_storm=0x69 判(与末窗几何无关);C5 双条件退化为单条件 rate_storm<=5000(rate_mixed 无定义时以 rate_storm 为准并显式输出「末窗无 tick,混合口径不可用」);C1/C2/C3/C4 的 rate 门槛全部用 rate_storm,不受影响。窗归属按 0x4E/0x4F 对 W 联立判读(C7)。
- C5 双条件:风暴消失 = rate_mixed<=5000 且 rate_storm<=5000 同时成立(W>=2 时 rate_mixed 仅作辅助观察量)。仅 rate_mixed<=5000 而 rate_storm>5000 → 不是风暴消失,是「持续期缩短/衰减提前」,归 C5 之外的归因分支(按 exp-31 补遗口径处理,登记形态对比后进 ADJUDICATION,不得记风暴消失)。

- C1 队列 past-deadline 自重装证实:0.8<=P/S<=1.25 且 N_LT/N_DEC>=0.8 且 RQ/S∈[0.8,1.25] 且 rate_storm>5000 Hz 且周期约 384 ticks → 驱动源=队列过期回调自重装环;H-A1 字面/H-A2 证伪,H-EXP30-ASM 证伪补全 → ADJUDICATION+LEARN,exp-30c 单行为变量对准成环回调(不改 MIN/ICFGR)。
- C1-M 每 tick 多事件分支(rev6,semantics 发现 3):P/S>1.25 且 N_LT/N_DEC>=0.8 且 RQ/S>=0.8 且 rate_storm>5000 Hz → past-deadline 家族证实方向不变,但一个 tick 内多次过期入队(timer_queue_expire 逐条目到期/回调内再入队,P 语义上每 tick 可>1,自增点唯一 timer_call.c:540 而两入口一 tick 可多次走到);成环结构待细分,ADJUDICATION+LEARN 后 exp-30c 加逐条目观测,不落 UNLISTED、不当仪器故障。P/S 上界 1.25 仅约束「每 tick 单事件」形态,不是家族证伪线。量子路多事件(P/S>1.25 且 RQn/S>=0.8 且 RQ/S<=0.2)归 C2 同型处理:量子家族证实方向、成环结构待细分,同样不落 UNLISTED。RQn/S>1.25(量子路一 tick 多到期,quantum_timer_expire 单调用但 P 可多事件)时以 RQn/S>=0.8 作家族门槛、上界仅作形态标注,与 P/S 上界同口径。
- C2 量子路证实:0.8<=P/S<=1.25 且 0.8<=RQn/S<=1.25 且 RQ/S<=0.2 → 成环点=thread_quantum_expire 经 priority.c:236 timer_call_quantum_timer_enter 重入队 → exp-30c 对准量子编程路径。前置(rev6 F5):RQn==0(0xBD 读回 1)时 C2 判「不适用(量子定时器未布防或全程未到期)」,不是量子路证伪——布防依赖调度器主动 enter,cpus=1 且无 timesharing 线程时结构性为零(可达性表 0xBC/0xBD 行)。辅助判读量 0x8D 是 CNTP_TVAL after-assert 快照(exp-30 页 190216 ticks≈9.9 ms),非量子编程计数,只作「等待入口硬件已编约 10 ms 而实际中断间隔 20 µs」的矛盾旁证,不入 C2 条件。
- C3 H-A1 字面方向成立:N_MIN/S>=0.8 且 P/S<=0.1 且 rate_storm>5000 Hz → 非 past-deadline 贴 MIN 重编程;须解释 384 ticks 周期 → 先离线枚举 setPop 上游置过期路径,不足再议观测。
- C4 H-A2 复活:N_DEC/S<=0.1 且 P/S<=0.1 且 S>=5000(rev6 semantics 发现 6:「约 5 万」改可机械判定边界,与 C5 样本量口径统一;exp-29/30 实测 S≈50016 远大于界)且 rate_storm>5000 Hz → 回投递层观测(EOI 后 ISPENDR/ISACTIVER 逐 tick),不改 ICFGR。
- C5 风暴消失(仪器齐全+进度锚断言组+双条件:rate_mixed<=5000 且 rate_storm<=5000,rate_mixed 无定义时按负分母分支单条件,定义见本节 rate 条款):定级 INCONCLUSIVE-ATTRIBUTION;行为中性复核(LINKED-GATE 归一化重查),查出行为差异按失败分支;扰动敏感则登记「仪器开销即变量」教训,更轻观测再上机。仅 rate_mixed<=5000 而 rate_storm>5000 不命中 C5,按 rate 条款归「持续期缩短」归因分支。进度锚断言组(rev6,storage audit MAJOR+协作复算,「进度不倒退」由悬空谓词改可执行断言):exp-30b 回截 order 36/37 后存储形态应回到 exp-30 失败形态——0x66==0x66 且 0x6E==0x6E 且 0x6F==0x6F(setconf/md0/IOFindBSDRoot 链达)、0x67==0 且 0x68==0xef000013(vfs ENODEV 失败形态)、0x5E==0(load_init 未达)、0xBA>=1(minicrypto 不在链,SHA256 fallback 必须在场);0x74..0x82 等待链槽同型在场作辅助(两基线页同值判等)。任一断言对 exp-30 形态偏离=仪器改变了存储路径,按行为中性复核失败分支处理,不得归普通扰动。两页槽值主线程 struct 复算判等(exp-31 页 0x68=0/0xBA=0 是双变量形态,禁作 30b 期望值)。
- C6 停止点终态(辅助,rev6 出口采样语义重写):五槽为末 tick 出口终态。远期编程长睡证实=CNTPCT 域 0xBF−0xC1 远期(与 0x6B 末值同量级,3.78 s 级)且 abstime 域 0xBE−0x8E 远期且 CTL=0x25−1 的 enable=1/imask=0/istatus=0。终态非长睡=CTL imask=1 或 istatus=1 或 CTL==0(读回 1),或出口 0xBF−0xC1 仍贴脸/负余量(末 tick 出口未编远,真异常:入口贴脸是正常预期,出口贴脸才是异常——rev6 semantics blocker 的核心区分)→ D 节结论修订。0x26−0x8E(abstime 域)辅助:0x26 是最后真正重编程的 deadline,与出口 rtcPop(0xBE)差分区分「末 tick resync 编程」vs「更早编程后成批跳过」;0x26 明显早于 0x8E 而 0xBE 远期=末 tick 未重编程但 rtcPop 已远(EndOfAllTime 形态),归长睡旁证。禁 0xBF−0x8E 跨域差分(§3 裁决 6)。末 tick 后 idle 路再编程不可见,由 0x6B 间接推断并标注间接证据(§3 出口采样纪律)。
- C7 窗归属(辅助):W>=2 且 0x4E/0x4F<W → 跨窗混叠重建证实,(0x6A−0x69) 判读式作废入 LEARN;W=1 → 单窗衰减真实,修订裁决 D 节并通告协作;窗号>W → 仪器缺陷入 INCONCLUSIVE。
- INCONCLUSIVE 清单(预注册):缺必备槽 rc=3 / prefix 不匹配 / 无新鲜页 / fastboot 超时 / 0xC0 非零 rc=2;混合带 P/S∈(0.1,0.8) 或无桶占比>=0.8 且两路均不占优;S<5000 且 rate 边界附近;自洽失败(三桶和矛盾/窗号>W);0x69/0x6A 双零而 0x8E 非零:短 boot(首个等待窗不足 1 s)时两 write-once 快照合法为零,归 INCONCLUSIVE-SHORT-BOOT(rate_storm 无定义,判据矩阵不可用),不是仪器故障——区别于「三桶全零而 0x6B 非零」的真仪器故障;C5 扰动不可排除;矩阵未覆盖组合=INCONCLUSIVE-UNLISTED,禁现场发明解释。全部不重试 boot,device_run_allowed=false,进 ADJUDICATION。
- 带宽依据:exp-29/30 逐 tick 复现噪声约 0.004%,带宽 0.8/1.25/0.1/0.2 远大于噪声、远小于机制间数量级差(38 倍);DRAFT 评审可改,BOUND 冻结。

## 7. run plan 与门禁要点

- Identity:parent=Y35A-EXP-20261209-30(内核 eb1c6a3f...,INCONCLUSIVE);唯一变量=观测补丁;baseline 白名单 0fdeb572...(主,唯一单变量对照)+ba90a523...(历史参照);adjudicator 独立性声明。Identity 增列(协作评审附带要求):实验 manifest 变体文件名与其 sha256、观测补丁 sha256 显式引脚;prefix→判据代映射表(§5.8)在此冻结;新内核 KERNEL_PREFIX 由 CI 产物哈希闭包回填。
- 变体链纪律(协作评审附带要求):实验 manifest 变体是独立新文件,主链 ci/native-build-manifest.r208-fallback-v3.json 与 provenance 的 order 36(minicrypto)/37(HFS)条目零改动;order 38 append 只加观测补丁条目。观测补丁在变体 manifest(实验链内 order 36)与主链 manifest(order 38)两处的 sha256 逐字节同值,作为跨文件锚,binding 离线复演核对两文件同值。双 order 口径(全链 38/实验链段 36)在 Identity 与 binding 显式双登记防混淆。
- binding 字段(照 exp30-binding.json 结构扩展):kernel_sha/kernel_prefix/kernel_size/img_sha/img_size/kernel_artifact_sha256/native_run_id/native_artifact_digest/package_run_id/package_artifact_digest/manifest_sha256/source_provenance_sha256/order38_patch/order38_sha256;变体另列 experiment_manifest_sha256/experiment_chain_order 两字段。provenance 完整绑定沿用 exp-30 §3.1(IPSW 全量、BuildManifest、解压 cache、三组 r208 JSON、全部补丁 SHA、XnuPrelink revision、CI run/artifact 身份、最终 kernel/boot3.img SHA,构建时 CI 写全)。
- pre-image 双口径核验:观测补丁在链 0..35(实验变体基)与链 0..37(主链)两种树上 git apply --check 均须过(38 号文件集 rtclock.c/arm_timer.c/locks.c 与 36/37 不相交,wiring 侦察逐枚 +++ 头实测);vendor provenance 排除法合成树自动纳入 38 号,本补丁不碰 vendor 五文件,零冲突。rev6 双树预检已完成(打下手产出+协作独立断言验收):tree35 36/36、tree37 38/38 全 rc=0 零 offset 零 fuzz,五关键宿主文件(ArmCpu.cpp/rtclock.c/arm_timer.c/locks.c/timer_call.c)两树 sha256 SAME,pre-image 单态成立;基线锚 HEAD 干净态(exp25-scratch 树 28 条未提交改动禁作基)。预检只证单态,补丁落地后仍须重跑真实 apply --check 回填。制作注意:本基线 osfmk/kern/lock_rw.c/lck_grp.c/lck_grp_lckcnt.c 不存在,rwlock/lck_grp 族本体在 locks.c,锚点禁按新代 XNU 文件布局写;order 37 hfs 补丁第 8 行 trailing whitespace 警告(rc=0)仅登记,已绑定字节不动。
- Device operations/Forbidden/G0/锁协议/usb_watch/capture 参数逐字沿用 exp-30 模板(一次 boot、27 s watchdog、180 s capture、最多 3 attempt、finally 删锁、失败即 false),仅一处按事实更新:pre-boot 新鲜性基线(baseline_allowed 单条目)由 exp-29 页 ba90a523... 换为 exp-31 候选页 526471c47decd36e...(主线程实物 sha 判等,上一次上机是 exp-31,设备当前页应判等它防外来启动)。baseline 双角色显式分离(design-draft D7 采纳):新鲜性基线=exp-31 页;裁决对照基线=exp-30 页 0fdeb572...(唯一单变量对,风暴在场),exp-29 页作第三历史参照;exp-31 是双变量 run(minicrypto+HFS 同入链),不得充当单变量对照。
- BOUND 条件:pin head 推送(永久批准覆盖)+三 CI run API success+哈希闭包+双门禁 rc=0+binding 离线复演+PROBE-GATE 负测试覆盖矩阵每分支合成页(含混合带/自洽失败/哨兵/C5 低 rate 页/C1-M/C2 不适用/负分母/进度锚偏离/出口贴脸)+解码器契约测试红绿显式闭包(rev6 打下手落点缺口:先红后绿逐用例记录,不只靠 CI 兜底;夹具迁移 test_y35a_page_decoder.py:156 的 0x83:0xDEAD→0xC0:0xDEAD 必须在同批,否则 30b 页 0x83 非零被现契约当场判 RESERVED_SLOT_VIOLATION 整枚观测作废)+test_y35a_linked_gate_normalize.py 接线(§4.4a)。
- HACK 登记:补丁内每插入点带 HACK(Y35A-EXP30B) 注释(契约测试锁字样),run plan HACK 节逐槽退役计划:DEC 三桶 0x83/0x84/0x85 与 P 导出 0x87 驱动源裁决后随 exp-30c 移除(C4 投递层命中则保留至投递层裁决完成);窗号 0x4D/0x4E/0x4F 随 order-27/28/29 等待探针被真实 IOBSD provider 替换时退役;RQ/RQn 0xBC/0xBD 成环点归属裁决闭环后移除;停止点 0xBE/0xBF/0x25/0x26 停止机制裁决闭环后移除(C6 屏蔽/滞留终态命中则保留至归因完成)。退役纪律:移除走新观测补丁或链段重排,不改本枚已绑定字节;历史证据与已裁决页永久保留原契约解码口径。
- 协调项(协作会话):判据矩阵过目(四条边界:快照同源/分母口径/单变量纪律/上界实算);实验 manifest 变体与 exp-31 链 36/37 的 order 空间隔离方案确认。

## 8. 观测扰动登记

每 tick 新增约 7 次 store+3 次 mrs(rev4 含 0xC1 CNTPCT;rev6 五槽宿主迁出口,数量不变,出口 store 位于 timer_intr 返回后、中断返回前,仍在关中断上下文);DEC 每次调用新增 3 比较+1 store;0x26 仅真正重编程时写(F4,风暴期同 deadline 重装成批跳过,开销低于每 tick 假设)。先验:exp-30 加七槽仪器后风暴逐 tick 复现 exp-29(计数差 2),扰动可忽略;本枚密度更高,若 C5 触发按预注册处理(进度锚断言组区分存储路径变化与普通扰动),不事后解释。