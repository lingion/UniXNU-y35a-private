# exp-30 缺失仪器槽 0x61 与 0x63 独立裁决分析报告

分析者身份：exp-30 缺失槽问题独立只读分析者，未参与 exp-30 补丁编写、镜像产出、上机脚本或捕获产出。本报告仅依据源码引脚、落盘证据与候选镜像只读反汇编推理。
分析时间：2026-12-10 10:10 至 10:35（CST）。
操作边界：全程只读既有文件；未操作设备；未运行任何构建；未修改任何源；唯一写入是本报告文件。python 调用一律带 -I。

## 输入清单与 sha256

工作树现值文件（shasum -a 256 实测）：

| 文件 | sha256 |
| --- | --- |
| patches/xnu/native-y35a-exp30-instrumentation-v1.patch | 2ca1e726d9fd42abed79ec21ae7a396d79f3ab4dbc5dba5bc330549d734cad41 |
| evidence/run-plans/Y35A-EXP-20261209-30-run-plan.md | 32617c407632410970d5b509418d6adf0abb7a12fb0f0ffbbf560747cb42c38c |
| evidence/device-runs/Y35A-EXP-20261209-30/exp30-decode.txt | c75919eb3d09738f10f25dc9b4344c48860002d943dbefc058c0109c101415ed |
| evidence/device-runs/Y35A-EXP-20261209-30/captures/candidate-page.bin | 0fdeb572f2300b4848f3b8beb817814815673c30a0a11891a1dbf6070096bfab |
| evidence/gates/2026-12-10T0015Z-exp30/linked-gate.txt | 1281e9cf64216e905265ad26783c44e9cea0a2e444af96513e4b83fe69aade1c |
| evidence/gates/2026-12-10T0015Z-exp30/linked-gate-candidate.disasm | 71c7849af13f860aebc6a64324d18d2796f9faed08d67916b181aeb3c699e7f2 |
| /Volumes/Mobile/UniXNU-build/artifacts/48355389425/ramboot-unpacked/kernel.macho | eb1c6a3fe29ec73c94ba63a676636f34d875dc36da6c7a2a278c714a8dabd08c |
| /Volumes/Mobile/UniXNU-build/artifacts/48355389425/ramboot-unpacked/boot-args.bin | 8f1c6cb706f7a78fcb426106e90bf9e342ef3634bb929783adc8fbdae1ba2d08 |

pin head `925773a` blob 口径（git show 925773a:path 后 shasum -a 256 实测）：

| blob | sha256 |
| --- | --- |
| patches/xnu/native-y35a-armcpu-gic-v1.patch | 65be074ef72c650c0ff62755b7314249df64ea26ec8c3337f8bf7ce74db0a69b |
| patches/xnu/native-y35a-armcpu-init-probe-v1.patch | 18a4270ade9db53c755555834b288b044e93ca31992d72b7e0f701bed6c6f918 |
| patches/xnu/native-y35a-armcpu-exp27-irq-probe-v1.patch | 01d94f6e4fb05bd710bb127de17510bd4e2e1f56ba0b7e95494671f716f33e7a |
| patches/xnu/native-y35a-armcpu-gicv2-phys-timer-v1.patch | 823d39cbea6735a3901b78d48566e6c0a22b058325f9681da8be8c1e91f20a43 |
| patches/arm-driver-4903/0004-armcpu-sgi-probe-constraints.patch | 0896df12ba768d67fc45baed73eb2c0bbe7664bdca5ca8b70dcbe011dbe64de8 |
| patches/xnu/native-y35a-exp30-instrumentation-v1.patch | 2ca1e726d9fd42abed79ec21ae7a396d79f3ab4dbc5dba5bc330549d734cad41（判等工作树现值） |
| ci/native-build-manifest.r208-fallback-v3.json | 0d00c59573869e151d05263c559b05ae6b03130c17f4a24ccca1f5d562b51640 |
| ci/native-source-provenance.r208-fallback-v3.json | 804b7a4e437e35011cb74d30cb429d66092f382404433f5fcca68469920c950d |

参考源（证据边界见下节）：/Volumes/Mobile/UniXNU-build/local-archive/xnu-localbuild-src-20261206.tar，整包 sha256 574bb0c4ae8c5e88f133724ed02909e3e3f9afed6e10f5cec5591272fbe45b61，读取其中 xnu-src/osfmk/arm/cpu_common.c、xnu-src/osfmk/arm64/machine_routines.c、xnu-src/osfmk/kern/sched_prim.c、xnu-src/iokit/Kernel/IOCPU.cpp（tar -xO 只读流出，未解包落盘到仓库）。

候选 kernel.macho 实物 sha256 与 run plan 登记的内核哈希逐字判等，boot-args.bin 内容实测为 `-v serial=3 cpus=1 debug=0x8 rd=md0`，与 run plan 冻结条款一致。

## 证据边界

1. ArmCpu.cpp 不是外部 fetch 件：gic-v1 补丁（order 30）以 `--- /dev/null` 新建 iokit/Kernel/ArmCpu.cpp 全文（832 行），随后 order 31/32/33/35 逐枚叠加。因此链上 ArmCpu.cpp 的真实内容可由 pin head 补丁序列完全重建，本报告的行级引用以 pin head blob 的补丁文件行号为准，并用候选镜像反汇编逐点核对，无外部仓依赖。
2. rtclock.c、cpu_common.c、machine_routines.c、sched_prim.c、IOCPU.cpp 的 pinned 源是 apple-oss-distributions/xnu tag xnu-4903.270.47（commit 494ffe1c29d37ca720c37328feb83069c9641b67，provenance blob source 节实测）。本机没有该 commit 的直接 checkout；上述四文件的调用图以本地 xnu-localbuild-src-20261206.tar 内 xnu-src 树为参考，其版本标记未核实与 494ffe1c 判等。为消除该边界，本报告对参考源得出的每一条调用图结论都用候选镜像反汇编独立复核（见 C 节），且 LINKED-GATE 已证明 26846 个未触碰函数与 exp-29 归一化一致、exp-30 链上没有任何补丁触及 cpu_common.c、arm64/machine_routines.c、sched_prim.c、IOCPU.cpp（对 pin head 全部 36 枚补丁逐枚 grep 实测，唯一命中 armdt-platform-builtin 补丁的文件头是 ArmDTPlatform.cpp 与 iokit/conf/files，与 IPI 调用图无关）。参考源版本差异不影响结论。
3. linked-gate-candidate.disasm 是 93 MB 生成物、不入库口径的本地实物。为排除该中间产物陈旧或错位，本报告用 xcrun llvm-objdump 对 kernel.macho 实物的 0x61 与 0x63 写入点做了两段抽查反汇编（0xfffffff007658c6c 起与 0xfffffff00765a094 起），指令字节与中间产物逐字一致。中间产物可信。

## 事实基座（全部已证实）

以下每条都有落盘证据，后文假设排序直接引用。

F1. 七槽写入指令确实编入候选镜像。linked-gate.txt 第 19 至 25 行：0x61、0x62、0x63、0x64、0x69、0x6A、0x6B 全部 POSITIVE present；第 26 行 exp-29 全镜像无任一槽。第 1 至 15 行 15 处汇编分号修复位点连续存在。
F2. 本次上机页新鲜且属于候选镜像。exp30-decode.txt 第 3 行 prefix=eb1c6a3fe29ec73c，与候选内核 sha 前缀判等；header=Y35ACIN2-clean，panic=False。
F3. 守卫 gPanicBase 在运行期为非零。同一守卫（y35aGicMark/y35aGicCount 内 `if (gPanicBase != 0)`，gic-v1 补丁第 26 至 40 行）下的其他槽大量写入成功：0x96=1（decode 第 114 行，ArmCpu::start 入口即写，init-probe 补丁 @@ -459 hunk）、0x62=50016（第 73 行）、0x64=1（第 74 行）、0x69/0x6A/0x6B（第 78 至 80 行）。0x96 的写入时刻早于 prepareGic，0x62 的写入贯穿整个等待窗，故守卫在 0x61/0x63 宿主可能执行的全部时段均为非零。
F4. 本板走 GICv2 路径。decode 第 120 行 0xA2（gGicV2 flag）=1；第 119 行 0xA1=19（物理 PPI 19）；第 121 至 138 行全部是 GICC/GICD 形态的寄存器回读。反汇编 prepareGic（0xfffffff007658fa0）在 +0x44 处 `ldrb w8,[x8,#1768]`（gGicV2）`cmp w8,#1; b.ne +0x19c`，只有不等分支才 `bl initDistributor`（0xfffffff007659140）与 `bl wakeRedistributor`（0xfffffff007659150）。全镜像仅此一处对这两个函数的 bl（grep 实测）。
F5. 单核、无 secondary、无 self-ipi 请求。boot args 实物无 armcpu-self-ipi、无 armcpu-spi-ipi、无 sheng-smp；decode 第 114 行 0x96=1（start 仅一次）、第 115 行 0x98=1（validateBootCPU 通过，boot-only 策略要求 cpus=1）、0x99 读回 0（skipGic=false，init-probe 补丁 @@ -471 hunk 写入语义）、0x9E=1（IOCPU::start 成功）。gSelfIpi 由 `PE_parse_boot_argn("armcpu-self-ipi",...)` 决定（gic-v1 补丁第 477 至 478 行），缺省 false。
F6. 中断路径大量执行。0x90=50017（interrupt 入口计数）、0xAB=50017（dispatch 计数）、0x92=50016（timer INTID 命中）、0x86=50016（rtclock_intr）、0x62=50016（EOI 尾路径），decode 第 103、111 至 113、126、73 行。EOI 修复位点在镜像内连续存在（F1）。风暴仍在：第 150 行 effective_rate_hz=49965.9，irq_storm=True。
F7. 0x61 与 0x63 读回 0，且槽语义下 0 不可能由写入产生。0x61 只写 1 或 2（exp30 补丁第 11 行三目表达式）；0x63 是自增计数，一旦执行至少为 1。decode 第 154 行 missing slots: 0x61, 0x63，第 155 行 status: INCONCLUSIVE。

## A. 0x61 缺失根因排序

写入点位置：exp30 补丁第 4 至 13 行，hunk @@ -159,6 +159,10，写在 counter() 函数内、`mrs cntvct_el0` 读回之后、`return value` 之前，无任何附加分支条件（除 y35aGicMark 自身的 gPanicBase 守卫）。注意：写入点并不在「读回值非零/零判断」的某个分支里，1 或 2 的三目只决定写入值，两条取值都会写。因此「分支本身不进入」的说法要修正为「函数本身不被调用」。

counter() 的完整调用图（pin head gic-v1 补丁）：counter() 定义于第 152 至 157 行（order-33 补丁 @@ -157 hunk 已把截断的 `"isb; mrs"` 改为两条独立 __asm__）。全文件仅 waitClear()（第 159 至 170 行）调用 counter()，两处：第 163 行取起点、第 165 行轮询超时判断。waitClear() 的调用者共五处：

1. initDistributor()，第 351、353 行（GICD_CTLR RWP 等待）。
2. wakeRedistributor()，第 383、394 行（GICR_WAKER 等待）。
3. armcpu_spi_attach()，第 806 行，且位于 `if (gGicV2) {...configureSpi...} else {...waitClear...}` 的 else 分支，即仅 GICv3 路径。

候选镜像核对：0x61 槽字节偏移 62216（0xF000 + 8 乘 0x61 = 62216）。全镜像 `mov w?, #62216` 共 10 处，全部落在三个函数体内：initDistributor（0xfffffff007658a7c，写入 0x658ad4、0x658b24、0x658b64、0x658bb4）、独立外联的 waitClear（0xfffffff007658c6c，写入 0x658c98、0x658cec）、wakeRedistributor（0xfffffff007658d04，四处）。counter() 被内联进全部宿主，没有第四个宿主。waitClear 外联体的唯一 bl 调用者是 armcpu_spi_attach（0xfffffff00765aa80），且该调用点位于 gGicV2 判断（0x65aa0c `cmp w8,#1; b.ne 0x65aa68`）的不等分支之后，GICv2 时走 configureSpi（bl 0xfffffff00765abec），不经过 waitClear。

假设排序：

A-1（已证实，根因）：路径未执行。GICv2 板（F4）上 prepareGic 走 gicV2().initialize() 分支（gic-v1 补丁第 400 至 405 行：`if (gGicV2) {...initialize...} else if (!initDistributor() || !wakeRedistributor(true))`），initDistributor 与 wakeRedistributor 根本不被调用；armcpu_spi_attach 的 waitClear 在 GICv3 专属分支。因此 counter() 的五条潜在到达路径在本配置下全部断开，0x61 从未写入。设备页独立佐证：init-probe 补丁给 initDistributor 入口写 0x9C=0x100、给 wakeRedistributor 入口写 0x9D=0x100（@@ -338,26 与 @@ -375 hunk），入口哨兵是非零值、只有成功出口才覆写为 0；若函数曾进入，或者留下非零哨兵，或者其内部 waitClear 必然已把 0x61 写成 1 或 2（入口到首个 waitClear 之间是直线代码，且守卫已由 F3 证明非零）。实测 decode 全文 0x9C、0x9D 均无非零记录且 0x61=0，两种进入痕迹都不存在。结论闭环。
A-2（已排除）：守卫不满足。F3 直接排除。
A-3（已排除）：写入被截断或优化。0x61 写入点用的是 y35aGicMark，纯 C++ volatile 存储加独立 `__asm__ volatile ("dsb sy")`，不是曾出事故的多指令分号内联汇编形态；15 处分号事故全部在裸 asm 字符串（gic-v1 十四处、0004 一处），与槽写入宏无关。反汇编实测写入序列完整：`ldr x11,[x9]`（gPanicBase）、`cbz` 跳过、`cmp w8,#0; mov w12,#1; cinc x12,x12,eq`（三目）、`mov w13,#62216; str x12,[x11,x13]; dsb sy`（waitClear 0x658c80 至 0x658c9c，kernel.macho 实物抽查逐字一致）。volatile 语义下不存在被优化删除的可能。
A-4（已排除）：写入后被清零或页错位。0x61 语义只写 1 或 2，全镜像偏移 62216 的写入者仅上述 10 处，无清零写入者；页 prefix 匹配候选（F2），非陈旧页。

## B. 0x63 缺失根因排序

写入点位置：exp30 补丁第 25 至 41 行，hunk @@ -712,11 +719,16，两处均在 ArmCpu::signalCPU() 内：GICv2 路径在 `sendSelfSgi` 成功、`armcpu_ipi_sent` 自增之后（补丁第 31 行）；GICv3 路径在 sgi 编码与 ipi_sent 自增之后、spiIpiSend 或 ICC_SGI1R 发送之前（第 38 行）。镜像内对应 signalCPU（0xfffffff00765a004）的 0x65a0ac 至 0x65a0bc（v2）与 0x65a0e4 至 0x65a0f4（v3），偏移 62232，全镜像仅此两处（grep 实测），自检函数 armcpu_ipi_selftest 与 armcpu_sgi_selfprobe 均不含该槽，与 Ruling 3「仅 signalCPU 两路径、不含 selftest」一致。

signalCPU 在 cpus=1 下有无调用者会走到（调用图逐层核对）：

1. 直接调用：全镜像没有任何 `bl signalCPU`（grep 实测为零）。它是 IOCPU 虚函数，唯一常规入口是 PE_cpu_signal（IOCPU.cpp 参考源第 373 至 378 行 `sourceCPU->signalCPU(targetCPU)`；镜像 0xfffffff00765ff14）。
2. PE_cpu_signal 的唯一 bl 调用者是 _cpu_signal_internal（0xfffffff00723f1e0，全镜像 grep 实测唯一）。_cpu_signal 的 bl 调用者共四处：_machine_signal_idle、_cause_ast_check、_DebuggerXCallEnter、_kperf_mp_broadcast_other_running（反汇编定位实测）。
3. 单核下这四个上游全部到不了 PE_cpu_signal：cause_ast_check 先判 `current_processor() != processor`（参考源 arm64/machine_routines.c 第 1130 至 1137 行；镜像 0xfffffff00725a114 至 0x725a118 `cmp x0,x19; b.eq` 直接返回，实测一致）；调度器 sched_ipi_type 对 `current_processor() == dst` 返回 SCHED_IPI_NONE（sched_prim.c 参考源第 3676 行区域）；machine_signal_idle 的各调用点都排除当前处理器（第 747 行 `processor != current_processor()`、第 6002 行 needs_exit_idle_mask 组装时排除 self、第 6041 行 self 改走 ast_on）；广播 xcall 循环 `target_cpu_datap == cpu_data_ptr` 时 continue（cpu_common.c 参考源第 251 至 253 行）。cpus=1 时唯一处理器就是当前处理器，所有目标过滤后集合为空。DebuggerXCallEnter 需要调试器介入，kperf 广播需要 kperf 采样开启，本次 boot args debug=0x8 不含两者且无任何触发证据。
4. 驱动内唯一自发调用点是 initCPU 尾部 `if (gSelfIpi) { signalCPU(this); }`（gic-v1 补丁第 541 行）。boot args 无 armcpu-self-ipi（F5），gSelfIpi=false。镜像核对：initCPU（0xfffffff007659b30）尾部 0x659c50 至 0x659c5c 读 gSelfIpi 字节 `cmp w8,#1; b.ne` 跳过虚调用尾分支，实测该分支未取。

假设排序：

B-1（已证实，根因）：cpus=1、无 self-ipi、无调试器/kperf 的启动路径上，signalCPU 没有任何可达调用者，0x63 从未写入。补充一条反证性质的结构事实：在本配置下 signalCPU 若真被调用，结局只有两种——要么走到 v2 计数点写 0x63（sendSelfSgi 对 self 且 bootTarget 有效时成功，本板 0xB0=0x1010101 表明目标掩码有效），要么在 target 不等于 this、peer 非法或 sendSelfSgi 失败时 panic（gic-v1 补丁第 617、621、627 行）。页面无 panic（F2）且 0x63=0，两种结局都没发生，故函数从未进入。
B-2（已排除）：守卫不满足，同 F3。
B-3（已排除）：写入截断或优化。两处写入均为 y35aGicCount 的 C++ volatile 读改写加独立 dsb asm，非分号事故形态；反汇编序列完整（`ldr x8,[x8,#2432]; cbz; mov w9,#62232; ldr x10,[x8,x9]; add x10,x10,#1; str x10,[x8,x9]; dsb sy`，kernel.macho 实物抽查逐字一致）。0004 修复的那一处截断位于 armcpu_sgi_selfprobe 的计时 asm（0004 补丁第 9 行），是独立诊断路径，不在 signalCPU 内，与 0x63 无关。
B-4（已排除）：页错位或清零，同 A-4，偏移 62232 仅两处写入者且均为自增。

## C. 「指令编入但路径未执行」与「写入点自身缺陷」能否区分

能区分，且本分析已用纯离线手段完成区分，结论是前者。判别链如下，每一步都是只读：

1. 指令存在性：LINKED-GATE 七槽 present（F1）排除了「没编进去」。但正如任务所指，这只证明指令存在，不证明路径执行。
2. 写入点自身完整性：对候选 kernel.macho 用 xcrun llvm-objdump 按地址窗口反汇编 0x61（waitClear 宿主 0xfffffff007658c6c 起）与 0x63（signalCPU 0xfffffff00765a094 起）写入点上下文，与 LINKED-GATE 中间产物逐字一致；写入序列（守卫装载、条件跳过、槽偏移立即数、volatile 存储、dsb）完整无截断。写入点自身缺陷假设在此被否定。
3. 宿主可达性：全镜像枚举槽偏移立即数（62216 与 62232）锁定全部写入宿主；再枚举宿主的 bl 调用者与虚函数分发链（signalCPU 无直接 bl、PE_cpu_signal 唯一上游 cpu_signal_internal、其四个上游的 self 过滤守卫在镜像内逐条可见）。GICv2 分支选择（prepareGic +0x44）与 gSelfIpi 分支（initCPU +0x120）在镜像内可直接读出。
4. 运行期分支取向的设备页证据：0xA2=1 锁定 GICv2 分支；0x9C/0x9D 入口哨兵缺失锁定 initDistributor/wakeRedistributor 未进入；0x96=1、0x98=1、0x99=0、0x9E=1 锁定单次 boot-only start 成功；boot-args.bin 实物锁定无 self-ipi。守卫非零由同守卫他槽写入证明（F3）。

因此不需要任何上机或构建即可完成裁决。若还要再收紧一步（可选，未执行）：对 0x61 的另外两个宿主 initDistributor、wakeRedistributor 的完整函数体做同样的实物反汇编窗口核对（本分析已核对其全部四处与四处写入偏移及唯一调用点，函数体逐指令核对仅抽查了 waitClear 段），以及对 cpu_signal_internal 的 self 分支做逐指令核对。现有证据已足以支撑「已证实」定级，这些只是冗余加固。

## D. 仪器设计缺陷定性与对定级、exp-30b 的影响

定性：根因是仪器设计缺陷，不是内核缺陷。0x61 的槽语义（counter() 读回有效性）隐含假设 counter() 会被执行，但 counter() 在本链上只服务于 GICv3 的 RWP/WAKER 轮询等待；本板是 GICv2（0xA2=1），EOI 走 gicV2().end() 的 MMIO 写（gic-v1 补丁 GicV2.h 段 end()），全程不经过 CNTVCT 轮询。换言之，即使 15 处修复全部生效，0x61 在该板上也永远无法提供「修复版 counter() 读回有效」的证据——它测的是一段本配置下不存在的路径。0x63 同理：槽语义假设 signalCPU 有流量，而 cpus=1 加缺省 boot args 下其调用集为空。这两槽在 exp-30 的冻结变量组合下是结构性恒零，与修复成败无关。

对 INCONCLUSIVE 定级的影响：解码器 rc=3 与 run plan 第 82 至 85 行的 INCONCLUSIVE 条款（缺任一 exp-30 仪器槽即不可判定）在机械执行上是正确的，本报告不推翻该定级，也不建议追溯改判。但裁决记录应明确：本次 INCONCLUSIVE 的成因是仪器可达性设计缺陷，不是镜像绑定失败、不是捕获失败、不是内核回归、更不是修复本身失败。启动进度未倒退（0x66=102、0x6F=111 均复现，decode 第 76、84 行），保留槽全零，prefix 匹配。同时应登记一条有证据支持但未达正式证伪门槛的观察：EOI 修复位点已验编入（F1）而风暴仍在（F6，约 49966 Hz），H-EXP30-ASM 的预期效果没有出现的迹象很强；但 run plan 把「有裁决价值的证伪」定义为仪器齐全前提下的归因（第 77 至 79 行），0x61/0x63 缺失使该门槛未满足，故正式证伪留给 exp-30b。另两条供 30b 参考的观察（有证据支持，非结论）：0x6B 终值 72618586 不等于 DECREMENTER_MIN=0xA，不支持 H-A1 的「长期贴最小值」形态（单点终值不能排除瞬态）；0x8D（assert 后 CNTP_TVAL=190216，约 9.9 毫秒）与实际约 20 微秒的中断间隔严重不符，方向上更贴近 H-A2 的电平未清或定时器重编程未生效，需要 30b 仪器区分。0x69=39195、0x6A=50006 为写一次快照，差值 10811 表示某个更早等待窗第 2 至 3 秒区间的平均率约 10.8 kHz（0x88 被后续等待窗覆写，当前窗仅 1.001 秒，快照必来自更早的更长窗），说明风暴率随启动阶段变化，30b 判读时须注意快照与终窗不同源。

exp-30b 仪器改造建议（只建议，不实施）：

1. 给每个槽显式声明执行前置条件，并把「已布防但路径未执行」与「从未布防」区分开。具体做法：在 enableGic 成功尾部（本配置必达点）给 0x61 写一个第三语义值（例如 3 表示仪器已布防、counter 路径未走到），counter() 内仍写 1/2 覆盖之。解码器把 3 判读为 PATH_NOT_EXERCISED 而非缺失。0x63 同理在 initCPU 尾部布防写 3。
2. 0x61 若仍要验证 CNTVCT 读回有效性，把采样点移到本配置必达的路径上，例如 interrupt() 入口或 rtclock_intr 内（后者已有 Y35A_RTC_SLOT 基建），或直接在 waitClear 之外增加一处一次性 CNTVCT 自检读回；保留 counter() 内写入以兼容 GICv3 板。
3. 0x63 在 cpus=1 实验里改为断言型槽：解码器依据 boot args（无 armcpu-self-ipi）与 0xA2、0x96 推导该槽的应然值为「布防值」，读到布防值即 PASS，读到自增值反而提示意外 IPI 流量。若 30b 需要主动验证 SGI 路径，用独立诊断入口（armcpu_ipi_selftest 已有独立计数）显式触发一次，而不是依赖不存在的自然流量。
4. 解码器 missing_instr 规则从「七槽一律必须在」改为按槽位可达性表判定，可达性表由 LINKED-GATE 阶段静态生成（宿主函数的调用者集合对冻结 boot args 与板型求值），并把该表纳入 run plan 附录，使仪器齐全性判据与仪器可达性设计在绑定阶段就闭环。
5. LINKED-GATE 增加一条静态检查：每个新槽至少存在一条在目标配置下可达的写入路径，不可达槽必须在 run plan 中显式登记为断言型并给出布防写入点。本缺陷（指令存在但宿主不可达）恰好落在现有「只在候选镜像存在」检查的盲区，这条检查能以纯离线方式在绑定前拦截同类问题。
6. 风暴归因仪器保留 0x62/0x86/0x69/0x6A/0x6B 并考虑给 0x6B 增加最小值命中计数（而非仅终值），给等待窗增加逐窗编号，解决快照与终窗不同源的判读歧义。

## 结论定级汇总

| 命题 | 定级 |
| --- | --- |
| 0x61 缺失根因是 GICv2 板上 counter()/waitClear 宿主路径不执行 | 已证实 |
| 0x63 缺失根因是 cpus=1 且无 self-ipi 时 signalCPU 无可达调用者 | 已证实 |
| 写入点自身缺陷（截断、优化、守卫、清零）诸假设 | 已排除（逐条见 A、B 节） |
| H-EXP30-ASM 预期效果未出现（修复编入而风暴仍在） | 有证据支持（正式证伪待 30b 仪器齐全） |
| 风暴方向更贴近 H-A2 而非 H-A1 | 有证据支持（0x6B 终值与 0x8D/中断间隔矛盾；单点证据不足以下结论） |
| 本地参考 xnu 源与 pin 494ffe1c 逐字一致 | 证据不足（版本未核实；关键调用图已用候选镜像反汇编独立复核，不影响结论） |

## 执行摘要

0x61 与 0x63 的写入指令确实编入候选镜像（LINKED-GATE 七槽 present，实物反汇编序列完整），缺失原因是宿主路径在本配置下结构性不执行。
0x61 只在 counter() 内写，counter() 仅被 waitClear() 调用，waitClear 的五个调用点全部属于 GICv3 路径；本板 gGicV2=1（0xA2），prepareGic 走 v2 分支，设备页 0x9C/0x9D 入口哨兵缺失佐证宿主从未进入。
0x63 只在 signalCPU 两路径写；全镜像无直接调用者，虚分发唯一上游链在 cpus=1 下被 self 过滤守卫全部截断，boot args 无 armcpu-self-ipi，gSelfIpi 分支未取。
守卫 gPanicBase 非零由同守卫他槽大量写入证明；两槽写入均为 C++ volatile 存储而非分号事故汇编形态，截断与优化假设排除。
两类假设已被纯离线手段区分：指令存在性用闸门，写入完整性用 kernel.macho 反汇编，路径取向用镜像分支加设备页哨兵，无需上机或构建。
定性为仪器设计缺陷而非内核缺陷；解码器 INCONCLUSIVE rc=3 机械正确，维持定级，但成因应登记为仪器可达性缺陷。
风暴仍在（约 49966 Hz）且 EOI 修复已验编入，H-EXP30-ASM 失效迹象强，正式证伪待 exp-30b。
exp-30b 建议：槽位布防值区分未执行与未布防、采样点移到必达路径、0x63 改断言型、解码器按可达性表判缺失、LINKED-GATE 增加可达性静态检查。

报告路径：/Users/lingion_k/unixnu-ci-package-worktree/evidence/device-runs/Y35A-EXP-20261209-30/adjudication/missing-slots-analysis.md