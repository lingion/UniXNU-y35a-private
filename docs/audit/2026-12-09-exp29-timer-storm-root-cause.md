# exp-29 定时器中断风暴根因分析（只读静态审计）

任务：为 exp-29（Y35A，1.0010 秒内 50,014 次 rtclock_intr，约 50 kHz，随后静默至 35.6 秒看门狗复位）给出根因假设排序与证据链。分析基线为 exp-29 构建时的补丁内容（commit 27132c2，分号截断仍在），内核源码参照 /Users/lingion_k/exp25-scratch/xnu，实测数据参照 evidence/device-runs/Y35A-EXP-20261208-29/exp29-analyze.txt。本报告为静态分析产物，全程只读，未执行编译与设备操作。

## 0. 结论先行

最可能根因（假设 1）：past-deadline timer_call 自重装环。定时器周期数值签名 384 ticks 精确等于 PAST_DEADLINE_TIMER_ADJUSTMENT（10 微秒 = 192 ticks）加约 192 ticks 的中断往返与处理开销；首选成环点是 thread_quantum_expire 的无条件重装路径在 quantum_remaining 为 0 或异常小时形成零间隔重装。风暴窗口与 IOKitBSDInit 的 1 秒有界等待精确重合。

第二根因（假设 2，解释静默段）：等待结束后全员阻塞，最后一次 setPop 把 CNTP_TVAL 编到 DECREMENTER_MAX（0x7FFFFFFF，约 111.85 秒，大于 35.6 秒看门狗），或 quiesce/睡眠路径掩掉 CNTP_CTL 与 GICC_CTLR；且 timer_resync_deadlines 在全零 deadline 时跳过 setPop，导致维护节拍心跳无法重新编程硬件，wfi 长睡无唤醒源。

第三结论（假设 3，排除项）：分号截断在 exp-29 的 GICv2 活路径上基本无罪。ack/EOI 全为 MMIO 读写，无内联汇编；活路径仅有的三处汇编问题（counter、barrier、enableCPUTimeBase）已在补丁 33 修复；其余截断伤亡全部位于 gGicV2=1 时不执行的 GICv3 诊断路径。因此 exp-30 的 15 处分号拆分不足以解释风暴，预期 exp-30 构建后风暴依旧，需要独立修复。

### 已证实（实测数据加代码交叉验证）

1. 风暴频率：19,200,000 / 50,014 = 383.89 ticks/次，约等于 2 x 192 ticks（exp29-analyze.txt 槽 0x86 = 50014；CNTFRQ = 19.2 MHz）。
2. 风暴窗口等于等待窗口：槽 0x88 wait entry = 211888646457，0x89 deadline = 211907846447（差恰为 19,200,000 = 1 秒），0x8E 最后一次 rtclock = 211907865694 = deadline + 19,247 ticks（约 1.002 毫秒）。风暴随 1 秒等待结束而终止。
3. 每次风暴都是真实新定时器事件而非 GIC 重入：槽 0xB8 ISACTIVER0 = 0、0xB7 HPPIR = 1023、0xB9 RPR = 0xf0（空闲优先级）、0x91 latest INTID = 1023（正常 spurious 退出）、0x94 unexpected IRQ = 0。EOI/去激活序列工作正常。
4. 中断投递环境健康：槽 0xB2/0xB3 DAIF = 0x200（仅 D 掩蔽，IRQ 开）、0x8B CNTP_CTL = 1（使能未掩蔽）、0xA8/0xA9 GICC/GICD CTLR = 1、0xA7 ISENABLER0 = 0x80001（SGI0 + PPI19）、0xAD ICFGR1 bit7 = 0（PPI19 电平触发，对架构定时器正确）。
5. 采样瞬间 TVAL 在量子量级：槽 0xB4 CNTP_CVAL = 211888836763，减 entry 得 190,306 ticks 约 9.9 毫秒，匹配运行线程 10 毫秒 quantum_end（std_quantum = 192,000 ticks，DEFAULT_PREEMPTION_RATE = 100，sched_prim.c:146）；0x8D CNTP_TVAL = 190229 一致。
6. GICv2 ack/EOI 为纯 MMIO：补丁 30（native-y35a-armcpu-gic-v1.patch，27132c2 版）interrupt() 排水循环经 gicV2().acknowledge()（读 cpu+0x0c）与 gicV2().end(id)（barrier + write32(cpu+0x10) + barrier），EOImodeNS = 0 时 EOI 同时去激活。分号截断触及不到这段活路径。
7. 良性干扰项排除：0xAA PMR 写 0xff 读回 0xf0 是 MSM8916 GICv2 4 位优先级硬件截断；0xB6 ISPENDR0 = 0x20000000 为 PPI29（安全物理定时器）pending 但 ISENABLER0 未使能，属固件遗留，不投递；解码行 ppi19_cfg=0x1 读的是 ICFGR1 的 RES0/模型位而非触发位，该打印有误导性但配置本身正确。
8. 1 秒等待确实完成：里程碑 0x74 至 0x7A waitForMatchingService 全路径、0x80/0x81/0x82 sleep 标记齐全，0x8A assert_wait 返回 -1（THREAD_WAITING）为正常阻塞语义。静默发生在等待完成之后的阶段。

### 待 CI 或上机证实

1. 成环的具体触发源：quantum_remaining 为 0（实时线程 computation 未初始化或被 failsafe 降级路径污染）还是某个 timer_call 回调以零剩余时间自重装。需 past_deadline_timers 导出与 timer_intr 分队列计数判别。
2. 静默的具体路径：TVAL 编到 DECREMENTER_MAX、还是 quiesce/sleep 掩蔽、还是两者叠加。需静默起点处的 TVAL/CNTP_CTL/GICC_CTLR 快照。
3. exp-30 拆分后风暴是否依旧（本报告预测依旧，约 50 kHz）。

## 1. 分号截断逐条审计（补丁 30 至 33 加外部 0002/0004）

Apple Mach-O ARM64 汇编器把内联汇编字符串中的分号当注释起点，分号后的指令被静默丢弃（exp-27 已实证吞掉 mrs cntpct_el0）。以 27132c2 版补丁为准逐条判定：

补丁 30（native-y35a-armcpu-gic-v1.patch）分号位置 426、443、611、635、686、699、700、710、713、722、728、731、747、764：
- 686 至 747 全部位于 armcpu_sgi_selfprobe，该函数在 gGicV2=1 时提前返回，整段不执行。
- v3 分支的 msr icc_eoir1_el1 后 isb 被吞、counter() 的 isb; mrs cntvct_el0 中 mrs 被吞、wakeRedistributor 屏障、icc_sgi1r 相关：均为 GICv3-only 路径，gGicV2=1（槽 0xA2 实证）时不执行。
- enableCPUTimeBase 的 msr cntp_ctl_el0, %0; isb 中 isb 被吞：这是活路径伤亡，但补丁 33 已拆分为独立 asm 语句修复；且缺 isb 只影响写后立读的同步窗口，CNTP_CTL 写入本身已到达硬件（槽 0x8B = 1 实证）。
- 活路径的 ml_set_decrementer（machine_routines.c 约 1582 行）为单条 msr CNTP_TVAL_EL0，无分号；ml_get_hwclock 用换行分隔 isb 与 mrs CNTPCT_EL0，完整。

补丁 33 残余 4 处分号、外部 0002 第 241 行、0004 第 9 行：均属 v3 诊断或上下文行，不在 v2 活路径上。残余风险仅为屏障缺 isb 的弱内存序，在单核 bring-up 加 device 内存强序的 MMIO 场景下无法制造每秒 5 万次真实定时器事件。

判定：分号截断解释不了 50 kHz 风暴。数值签名（384 ticks）指向内核定时器层的到期重装逻辑，而非中断控制器层的重复投递（后者已被第 0 节已证实第 3 条排除）。

## 2. 50 kHz 数值签名与内核定时器栈机制

调用链（每次中断）：ArmCpu interrupt()（补丁 30，MMIO ack cpu+0x0c）→ rtclock_intr（rtclock.c）→ timer_intr（osfmk/arm/arm_timer.c:67）→ 队列到期 timer_queue_expire 加量子到期 quantum_timer_expire → rtcPop = EndOfAllTime → timer_resync_deadlines（arm_timer.c:160）→ setPop → deadline_to_decrementer（rtclock.c 约 361 行）→ ml_set_decrementer（machine_routines.c 约 1582 行）→ msr CNTP_TVAL_EL0 → EOI（MMIO 写 cpu+0x10，EOImodeNS=0 同时去激活）。

常量核对（rtclock.h:43-45，timer_call.c）：
- DECREMENTER_MIN = 0xA（10 ticks）。deadline_to_decrementer 对 deadline <= now 一律编 10 ticks，这给出 1.92 MHz 的理论上限环，与实测 50 kHz 不符，故排除纯 MIN 环。
- DECREMENTER_MAX = 0x7FFFFFFF = 2,147,483,647 ticks，19.2 MHz 下约 111.85 秒，大于 35.6 秒看门狗。
- EndOfAllTime = UINT64_MAX，空队列到期值。
- PAST_DEADLINE_TIMER_ADJUSTMENT_NS = 10,000（timer_call.c:183），换算 192 ticks（timer_call.c:217）。past_deadline_timer_handle（timer_call.c:536）把任何 deadline < ctime 的入队改写为 ctime + 192 ticks，并累加全局计数 past_deadline_timers（timer_call.c:540）。入队入口 timer_call_enter_internal 在 timer_call.c:638-641、量子入口 timer_call_quantum_timer_enter 在 timer_call.c:736-738 应用同一改写。

数值匹配：实测周期 383.89 ticks 约等于 192（past-deadline 改写量）加约 192（IRQ 进入到 handler 读 mach_absolute_time 的往返加处理开销，约 10 微秒，与本平台已测中断延迟量级一致）。即：回调触发 → 回调以已过期或零剩余 deadline 重新入队 → 被改写为 now + 10 微秒 → 硬件 10 微秒后再触发 → 循环。每秒约 5 万次，直到回调停止重装。这个签名是 past-deadline 自重装环的指纹，其他机制（GIC 电平重触发、MIN 环、EOI 失败）的周期都对不上。

### 首选成环点：thread_quantum_expire 无条件重装（priority.c）

thread_quantum_expire（priority.c 约 100-244 行）每次量子到期无条件执行：
- priority.c:193 thread_quantum_init(thread) 重置 quantum_remaining；
- priority.c:209 processor->quantum_end = ctime + thread->quantum_remaining；
- priority.c:236-237 timer_call_quantum_timer_enter(&processor->quantum_timer, thread, processor->quantum_end, ctime)。

thread_quantum_init（sched_prim.c:3329-3336）：TH_MODE_REALTIME 时 quantum_remaining = thread->realtime.computation；否则 SCHED(initial_quantum_size)（sched_timeshare_initial_quantum_size，sched_prim.c:3339-3346，返回 std_quantum 或 bg_quantum）。

成环条件：若当前线程处于 TH_MODE_REALTIME 且 realtime.computation 为 0 或异常小（policy 未完整初始化、或被 priority.c:157-172 的 failsafe 降级路径在 computation_epoch 异常时污染），则 quantum_end = ctime + 0，入队瞬间 deadline <= ctime，timer_call.c:736-738 改写为 ctime + 192 ticks，约 20 微秒后再次量子到期，无限循环。此路径没有任何「remaining 为 0 就停装」的保护，重装是无条件的。timeshare 线程 std_quantum = 192,000 ticks（10 毫秒）本身健康，与槽 0xB4 采到的 9.9 毫秒 CVAL 一致——说明风暴期间既有正常量子编程也有高频环，或采样恰落在正常量子上；分队列计数探针可判别。

风暴为何随 1 秒等待结束而停：若成环线程正是等待窗口的参与者（例如等待期间被唤醒的实时优先级内核线程），等待完成、线程阻塞后量子定时器被取消（sched_prim.c:2319/3135 取消点），环自然断开——与槽 0x8E = deadline + 1 毫秒精确吻合。

## 3. 维护节拍线（sched_prim.c）完整发现

这条线是协调方点名要查的，结论：维护节拍不是风暴的自重装源，但它是静默段的受害者兼可能的共犯。

1. sched_maintenance_deadline 定义于 sched_prim.c:5204（volatile uint64_t），由 sched_timeshare_consider_maintenance（sched_prim.c:5334）维护：ctime >= deadline 时（5340），若当前线程即维护线程则直接返回（5341-5343，防自唤醒环），否则 CAS 把 deadline 推进到 ctime + sched_tick_interval（5346-5348），成功才 thread_wakeup 维护线程（5349）并计数 sched_maintenance_wakeups（5350）。sched_tick_interval 在 sched_prim.c:468 初始化（10 Hz 量级）。
2. 关键结构性事实：这个函数只唤醒线程，从不编程硬件定时器。它的调用点是量子到期路径（sched_prim.c:2412）与空闲路径（sched_prim.c:5057，processor_idle 循环内）。注释（5323-5331）明说依赖量子定时器与上下文切换驱动。也就是说维护心跳完全寄生在量子定时器上：量子环风暴时它每秒被检查 5 万次，但 CAS 保证每 sched_tick_interval 只唤醒一次维护线程，本身放大不了中断频率——排除它作为 50 kHz 源。
3. sched_timeshare_maintenance_continue（sched_prim.c:5217-5319）做完记账后 assert_wait + thread_block 自身（5316-5317），无自定时重装；late_time 折算 sched_tick_delta 并夹在 1 与 SCHED_TICK_MAX_DELTA 之间（5235-5248），长静默后醒来只会补有限个伪 tick，不会风暴。
4. 静默段共犯机制：若风暴断开后所有线程阻塞、处理器进 processor_idle → machine_idle（wfi），维护 deadline 到期需要有人在 consider_maintenance 里检查才能唤醒维护线程；而空闲循环的检查发生在每次 machine_idle 返回之后。若此时硬件 TVAL 被编到 DECREMENTER_MAX（约 111.85 秒）或 resync 因全零 deadline 跳过 setPop（arm_timer.c setPop 条件：deadline == EndOfAllTime 或 deadline > 0 且 rtcPop != deadline；全零时无编程动作），wfi 就没有近期唤醒源，维护线程永远等不到唤醒，系统静默直到 35.6 秒看门狗。这与实测「风暴停止即永久静默」形态一致。

## 4. 静默段机制细化（假设 2）

候选路径按可能性排序：
1. 全员阻塞加 TVAL 长编：等待完成后 root 挂载失败路径（vfs_mount err = 0xef000013 即 ENODEV，槽 0x68；bsd_init.c:1035-1090 while(TRUE) 重试环，IOKitBSDInit.cpp:620-700 重试时 IOSleep(5*1000)）让所有线程进入 sleep。最后一次 timer_resync_deadlines 若只剩远期 deadline（如 5 秒 IOSleep 之外还有更长者）或空队列折算，setPop 可能编出接近 DECREMENTER_MAX 的值。但注意 5 秒 IOSleep 本身应产生 5 秒后的唤醒，35.6 秒看门狗前应有约 6 次重试心跳——实测零心跳，说明连 5 秒定时都没投递，单纯「编远了」解释力不完整。
2. quiesce/sleep 掩蔽（解释力更强的补充）：IOCPU.cpp PE_cpu_halt → haltCPU（约 369 行）、PE_cpu_machine_quiesce → quiesceCPU（约 425 行）、IOPM 睡眠路径 halt boot CPU（约 555 行）会 enableCPUTimeBase(false)（CNTP_CTL 掩蔽，补丁 30 quiesceCPU 序列）并把 GICC_CTLR 写 0。若挂载失败触发了某条电源管理/ halt 路径，定时器与 CPU 接口双双关闭，任何 deadline 都不再投递，静默是绝对的。槽 0x8B CNTP_CTL = 1 是风暴期采样，静默期状态未知——这正是需要新探针的地方。
3. resync 全零跳过 setPop：timer_intr 尾部 rtcPop = EndOfAllTime 后 resync，若 idle_timer_deadline、队列 deadline、quantum deadline 全为 0，setPop 条件不满足，TVAL 保持旧值自然倒数到 0 后 CNTP_CTL.IMASK 置位但不再重装，此后无中断。与候选 1/2 可叠加。

三个候选共享同一判别探针（见第 7 节 P4）：静默起点抓 DAIF、CNTP_CTL、CNTP_TVAL、GICC_CTLR、ISENABLER0 五元组即可一锤定音。

## 5. 与官方 ArmCpu.cpp 及 kenzo 补丁的差距

参照 /Users/lingion_k/unixnu-upstream-20261208/drivers/ArmCpu/ArmCpu.cpp（commit 7620b65）与 /Users/lingion_k/unixnu-external-refs/UniXNU-kenzo/patches/armcpu-gicv2.patch：

1. 风暴限速器缺失：官方 sleepAcknowledge（约 1108 行）带 ARMCPU_SLEEP_STORM_LIMIT，睡眠确认路径检测中断风暴并限流；本地补丁 30 无对应机制。这不是根因，但若移植可把 50 kHz 风暴降级为可观测的受限事件，给静默段诊断留活口。
2. quiesce 定时器掩码序列：官方 quiesce 用 CNTP_CTL 值 2（约 1075/1098 行，使能位清、IMASK 置）显式掩蔽；本地 enableCPUTimeBase(false) 语义等价但缺 isb（33 号已修）。官方 EOImode 0（约 543 行）与本地一致。
3. 定时器 PPI 选择差异：kenzo 用虚拟定时器 PPI（gVirtualTimerPpi，通常 27，使能掩码 0xffff | (1<<gVirtualTimerPpi)），本地补丁 33 选非安全物理 PPI19。两者对 XNU 都可行（XNU 写 CNTP_TVAL_EL0 物理定时器），PPI19 与 ml_set_decrementer 的 CNTP 写配套是自洽的，此差异不构成根因；但 kenzo 的 EOI 尾随 dsb/isb 屏障比本地纯 MMIO barrier 更保守，属弱内存序余量差异。
4. timerTaken（官方约 291 行）与本地 timer 分支同构：ack → rtclock_intr → EOI，无优先级抬升/下降额外序列。本地 PMR=0xff（读回 0xf0）与 kenzo 一致，优先级路径无缺口。

结论：与官方/kenzo 的差距集中在风暴限速与诊断韧性，未发现能制造 50 kHz 真实定时器事件的缺失序列。

## 6. 与 exp-30 汇编语义恢复候选的关系判断

明确判断：15 处分号拆分不足以解释风暴，需要独立修复。理由：
1. exp-29 构建里活路径（GICv2 ack/EOI/TVAL 编程/CNTPCT 读取）要么纯 MMIO 要么已被 33 号修复，剩余分号伤亡全在 gGicV2=1 时不执行的代码（第 1 节逐条）。
2. 实测排除中断控制器层重复投递（ISACTIVER0=0、HPPIR=1023、unexpected=0），而分号截断只能伤汇编序列，伤不到内核 C 层的 deadline 重装逻辑。
3. 384 ticks 签名落在 timer_call.c 的 past-deadline 改写上，与汇编语义无关。
预测（可证伪）：exp-30 仅做分号拆分后上机，rtclock_intr 频率仍约 50 kHz、静默形态不变。若 exp-30 实测风暴消失，则本报告假设 1 被证伪，应回头重查 33 号 barrier/isb 修复对 mmio 时序的副作用。exp-30 拆分仍值得做（消除 v3 路径隐患与诊断失真），但它与风暴修复是两条独立工作线。

## 7. 可验证下一步（CI 断言优先，全部可在 CI 静态/构建层落地）

P1（判别成环源，CI 可断言）：在 timer_intr（arm_timer.c:67）加两个独立计数槽——队列到期次数与量子到期次数，另导出 timer_call.c:540 的 past_deadline_timers 与 past_deadline_longest。CI 断言：构建产物探针表含这三个新槽且槽号无冲突（沿用 0xA0-0xB9 之后的空位）。上机判据（待设备许可后执行）：风暴期 past_deadline_timers 增速约等于 rtclock_intr 增速则假设 1 成立；量子计数占主则成环点在 priority.c:236，队列计数占主则回调源另查（waitq.c:2946 wait_timer 与 IOKit 定时器为次选）。
P2（抓重装参数，CI 可断言）：thread_quantum_expire 在 priority.c:209 后加槽记录 quantum_remaining 与 thread->sched_mode 的最后值。CI 断言：补丁应用后 grep 确认该槽写入存在且位于 thread_quantum_init 之后、timer_call_quantum_timer_enter 之前。上机判据：quantum_remaining = 0 且 sched_mode = TH_MODE_REALTIME 即坐实 realtime.computation 污染路径。
P3（TVAL 编程审计，CI 可断言）：setPop/ml_set_decrementer 路径记录最后一次编程的 TVAL 值与编程时 CNTPCT。CI 断言：新槽不与既有 0x8D/0xB4 冲突。上机判据：风暴期 TVAL 序列若集中在 192 至 400 ticks 区间即 past-deadline 环实锤；若出现 0x7FFFFFFF 即长假设成立。
P4（静默五元组，CI 可断言）：在 IOSleep 入口与 processor_idle 进入 wfi 前各加一次 DAIF/CNTP_CTL/CNTP_TVAL/GICC_CTLR/ISENABLER0 快照（复用 32 号补丁的 armcpu_y35a_read_gicd/gicc 助手，全部独立 asm 语句，无分号）。CI 断言：快照点存在且助手符号可解析。上机判据：静默起点 CNTP_CTL.IMASK=1 或 GICC_CTLR=0 即 quiesce/sleep 掩蔽路径；TVAL 巨大而 CTLR 正常即长假设；TVAL 已倒数过零且未重装即 resync 跳过假设。
P5（防回归护栏，CI 可断言，立即可做）：给 CI 加静态检查——对 patches/ 目录所有内联汇编字符串扫描分号，命中即 fail（本次 15 处拆分完成后应为零命中）；同时加数值断言测试：以 19.2 MHz 换算 PAST_DEADLINE_TIMER_ADJUSTMENT_NS 必等于 192 ticks、DECREMENTER_MAX 换算秒数必大于看门狗 35.6 秒，把本报告的两个关键数值锁进回归。
P6（可选韧性移植，CI 可断言）：移植官方 ARMCPU_SLEEP_STORM_LIMIT 限速器到补丁链，CI 断言限速阈值符号存在。它把未来同类风暴从「刷满 1 秒」变成「受限加告警」，提高后续实验的可观测性。

## 8. 假设排序总表

| 排名 | 假设 | 关键证据 | 判别探针 |
| --- | --- | --- | --- |
| 1 | past-deadline timer_call 自重装环，首选 thread_quantum_expire 零 remaining 无条件重装 | 384 ticks = 192 + 约 192；timer_call.c:183/536/638/736；priority.c:193/209/236；sched_prim.c:3331；风暴窗口 = 等待窗口（0x88/0x89/0x8E） | P1 P2 P3 |
| 2 | 静默 = 全员阻塞后 TVAL 编到 DECREMENTER_MAX（111.85 秒大于看门狗）或 quiesce/sleep 掩蔽 CNTP_CTL/GICC_CTLR，resync 全零跳过 setPop 为共犯 | rtclock.h:44；arm_timer.c:160 起 setPop 条件；IOCPU.cpp:369/425/555；零心跳排除单纯 5 秒 IOSleep 编远 | P4 |
| 3 | 分号截断对 v2 活路径基本无罪（排除项）；exp-30 拆分与风暴修复相互独立 | ack/EOI 纯 MMIO；33 号已修三处活路径；残余全在 v3 诊断；ISACTIVER0=0/HPPIR=1023 排除 GIC 重入 | P5 加 exp-30 对照运行 |
| 4 | 维护节拍线自身成环（已排除为风暴源，保留为静默共犯） | sched_prim.c:5341 防自唤醒、5348 CAS 每 interval 一次、5316 阻塞式续体；寄生于量子定时器（2412/5057） | P1 P4 顺带覆盖 |

（完）
