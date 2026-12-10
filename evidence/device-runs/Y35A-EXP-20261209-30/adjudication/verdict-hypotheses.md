# Y35A-EXP-20261209-30 独立裁决：假设层裁定（verdict-hypotheses）

- 裁决者：独立只读 subagent，未参与本实验的计划、补丁、镜像、脚本或捕获产出。
- 裁决时间：2026-12-10T10:41+08:00（证据核验与独立二进制解析完成于 10:11 至 10:37）。
- 裁决方式：只读落盘证据；两页二进制以 python3 -I 独立解析并复算全部时间算术；
  关键代码语义以 pin head `925773a151084628125edb1b143ae980414aaa4b` 的 git blob
  与引脚源码树 `/Users/lingion_k/exp25-scratch/xnu`（HEAD 实测
  `494ffe1c29d37ca720c37328feb83069c9641b67`，判等 run plan source pin）为准。
  全程未操作设备、未运行任何构建、未修改任何既有文件。

## 正式定级

**INCONCLUSIVE（统一解码器 rc=3，契约成立）。**
H-EXP30-ASM、H-A1、H-A2 三个假设在本 run 均不可正式裁定；
「有裁决价值的证伪」分支因仪器不齐全而不可援引（详见 A 节）。
本报告的 B 至 F 节是在 INCONCLUSIVE 定级之下给出的证据方向性评估与设计建议，
全部不构成契约层裁定。

## 输入文件清单与实测 SHA-256

工作树相对路径（根 `/Users/lingion_k/unixnu-ci-package-worktree`），
全部 shasum -a 256 实测：

必读输入：
1. evidence/run-plans/Y35A-EXP-20261209-30-run-plan.md
   `32617c407632410970d5b509418d6adf0abb7a12fb0f0ffbbf560747cb42c38c`
2. evidence/device-runs/Y35A-EXP-20261209-30/exp30-decode.txt
   `c75919eb3d09738f10f25dc9b4344c48860002d943dbefc058c0109c101415ed`
3. evidence/device-runs/Y35A-EXP-20261209-30/exp30-run-transcript.txt
   `4f9985f9477f2850d94b06509a56a4c5aeba36c053294786e37255efd7de711d`
4. evidence/device-runs/Y35A-EXP-20261209-30/exp30-capture-transcript.txt
   `683385e357abec9ef22a34aa31d4e9ce72fee730a7f033bf0816cbe70f6c2b9e`
5. evidence/device-runs/Y35A-EXP-20261209-30/usb-watch.log
   `c11379693e65ea00b9d7bad81d5e03ae3e5e97471ec2f0e858a3e0d206d971db`
6. evidence/device-runs/Y35A-EXP-20261209-30/usb-watch-stderr.log（0 字节）
   `e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855`
7. evidence/device-runs/Y35A-EXP-20261209-30/device-lock.txt
   `518a77f55b43b2350d0bad5dd1507b1088db4498e283e18ce79d50a024a95df6`
8. evidence/device-runs/Y35A-EXP-20261209-30/RESULT.md
   `cac6d83d10344148c5847e70468a71b81226ed8e68f12542af9e061f791ceb3f`
9. evidence/device-runs/Y35A-EXP-20261209-30/SHA256SUMS
   `696a372c78598c6d515a3251e86f4e66e27caec651a79bbf359fa079f663c37c`
10. evidence/device-runs/Y35A-EXP-20261209-30/exp30-binding.json
    `b6a0ca66bc02854d593523d44af62bcc950e9aea7ec271cef13946e744f69d93`（判等 run plan 引脚）
11. evidence/device-runs/Y35A-EXP-20261209-30/captures/candidate-page.bin
    `0fdeb572f2300b4848f3b8beb817814815673c30a0a11891a1dbf6070096bfab`（判等任务给定值）
12. evidence/device-runs/Y35A-EXP-20261209-30/captures/baseline-page.bin
    `ba90a52316fa3131a98f9ff30e332b032d299668e7d9105e2f9e2b3c3a87c38c`
13. evidence/device-runs/Y35A-EXP-20261208-29/captures/candidate-page.bin
    `ba90a52316fa3131a98f9ff30e332b032d299668e7d9105e2f9e2b3c3a87c38c`（判等任务给定值；
    与上条 baseline 副本逐字节相等，python3 -I 实测）
14. patches/xnu/native-y35a-exp30-instrumentation-v1.patch（工作树）
    `2ca1e726d9fd42abed79ec21ae7a396d79f3ab4dbc5dba5bc330549d734cad41`
    （pin head blob 同值，判等 run plan 引脚）
15. scripts/y35a/decode_y35a_page.py（工作树）
    `dd54bc5523b694fd2582859a88a6a330aad6c06f32a0e86d848a8e9602651493`（pin head blob 同值）
16. evidence/device-runs/Y35A-EXP-20261208-29/exp29-analyze.txt
    `f9a98955290d9cde24750cc715d75112d2b8374c10217996a70a4a997330cc09`
17. evidence/device-runs/Y35A-EXP-20261208-29/RESULT.md
    `ec8ddcae33f2f3ad34f36da8f5ca67dffb49d29987a4d4527018da25b1d04730`

pin head blob 口径（git show 925773a:<path> 后 shasum 实测）：
18. patches/xnu/native-y35a-armcpu-gic-v1.patch
    `65be074ef72c650c0ff62755b7314249df64ea26ec8c3337f8bf7ce74db0a69b`（判等 run plan 修复后引脚；
    工作树现值同）
19. patches/arm-driver-4903/0004-armcpu-sgi-probe-constraints.patch
    `0896df12ba768d67fc45baed73eb2c0bbe7664bdca5ca8b70dcbe011dbe64de8`（判等引脚；工作树现值同）
20. patches/xnu/native-y35a-armcpu-gicv2-phys-timer-v1.patch（order 33）
    `823d39cbea6735a3901b78d48566e6c0a22b058325f9681da8be8c1e91f20a43`
21. patches/xnu/native-y35a-giobsd-wait-inner-probe-v1.patch（order 27）
    `66d5105d50e47c4c49194add64e00e79a2f661309649e47a9e4cbcf9098e3398`
22. patches/xnu/native-y35a-timer-wait-probe-v1.patch（order 29）
    `2fab0d4aa4cfe248e6d20ad39ab1171681085236be63846c3dc49a0f0f2d7372`
23. patches/xnu/native-y35a-iolock-sleep-return-probe-v1.patch（order 28）
    `0fa886ca928474561d0a6e5154e86fd2c3ceaf701c16b238adead1cb822851f0`
24. patches/xnu/native-y35a-root-mount-probe-v1.patch（order 24）
    `74e1f15ef65d575ef146f604adcb7dd25647ff02325020628ff4da3b44ba4469`
25. patches/xnu/native-y35a-giobsd-return-probe-v1.patch（order 26）
    `d1b9394d1f23a9de888ec9d44e5a7cc92a5182f3f92d8d475934fa3f7af3e09b`
26. patches/xnu/native-y35a-armcpu-init-probe-v1.patch（order 31）
    `18a4270ade9db53c755555834b288b044e93ca31992d72b7e0f701bed6c6f918`
27. ci/native-build-manifest.r208-fallback-v3.json
    `0d00c59573869e151d05263c559b05ae6b03130c17f4a24ccca1f5d562b51640`（判等 run plan 引脚）

背景（只读参考，不作为裁决真源）：
28. docs/audit/2026-12-09-wheel-reinvention-and-rigor-audit.md
    `2d9cde058dcd0eb51d65b2e74712fb67b432ef9d72900fb4e7ae8c93a452daf5`
29. docs/audit/2026-12-09-exp29-timer-storm-root-cause.md
    `d831a8be78dd71fc7b2fe90a415ad763431613c58a8bfe7006fb23840f8b38fa`
30. docs/board/exp30-reference-and-design.md
    `b19178ee3380046671334eab2c17c2313c0a3b1196b12c999f60826460d1e13b`

引脚源码参照（只读，HEAD 判等 source pin）：
/Users/lingion_k/exp25-scratch/xnu 下 osfmk/arm/rtclock.c、osfmk/arm/rtclock.h、
osfmk/kern/kern_types.h、bsd/kern/bsd_init.c、iokit/Kernel/IOService.cpp、
iokit/bsddev/IOKitBSDInit.cpp。

## 独立复核的事实基线（python3 -I 解析两页原始二进制）

以下全部由本裁决者直接从页字节复算，与 exp30-decode.txt 逐项一致：
- 两页各 69632 B；0xF000 magic `Y35ATL06`、0x10000 magic `Y35AXNU2`、
  0x100 magic `Y35ACIN2`；panic=False；保留槽 0x83/0x84/0x85/0x87/0xBC..0xBF 全零。
- exp-30 页 0x10008 prefix = `eb1c6a3fe29ec73c`（判等 boot3.img 内嵌 KERNEL_PREFIX
  与 kernel SHA-256 前 16 hex）；exp-29 页 prefix = `b255bce64ed01fef`。
- exp-30：0x61=0、0x63=0（从未写入）；0x62=50016、0x64=1、0x69=39195、
  0x6A=50006、0x6B=72618586（0x454125a）；0x86=50016、0x90=0xAB=50017、
  0x92=50016、0x91=1023；0x88=321125219981、0x89=321144419963、
  0x8E=321144439214、0x8A=0xffffffffffffffff、0x8B=0x8F=1、0x8C=0、
  0x8D=190216、0xB4=321125410278、0xB5=321125220068、0xB6=0x20000000、
  0xB7=1023、0xBA=1、0x66=102、0x6E=110、0x6F=111、0x68=0xef000013。
- exp-29：0x86=50014、0x90=0xAB=50015、0x92=50014；0x88=211888646457、
  0x89=211907846447、0x8E=211907865694、0x8D=190229、0xB4−0xB5=190223；
  七个 exp-30 槽全零（该内核无此仪器）。
- 复算：exp-30 elapsed = 0x8E−0x88 = 19219233 ticks = 1.00100172 s，
  wait_span = 0x89−0x88 = 19199982 ticks = 0.99999906 s，
  rate = 50016/1.00100172 = 49965.9 Hz（判等解码器输出）；
  exp-29 elapsed = 19219237 ticks = 1.00100193 s，span = 19199990 ticks，
  rate = 50014/1.00100193 = 49963.9 Hz（与 run plan Identity 节记载一致；
  任务提示中的「约 50014 次/秒」是计数而非速率，见 E 节口径澄清）。
- 0x8E−0x89：exp-30 = 19251 ticks（约 1002.66 微秒），exp-29 = 19247 ticks
  （约 1002.45 微秒）。两 run 最后一次 rtclock 都停在各自 0x89 之后约 1.002 毫秒。
- 0xB4−0xB5（等待编程的 CNTP_CVAL 相对当时计数）：exp-30 = 190210 ticks
  （约 9.907 毫秒），exp-29 = 190223 ticks（约 9.907 毫秒）；0x8D TVAL 与之一致。
  两 run 在等待入口编程的都是约 10 毫秒的调度量子，不是 1 秒等待 deadline。
- 差分：0x69=39195（第 1 秒末计数）、0x6A−0x69=10811、0x86−0x6A=10。
- 0x6B = 72618586 ticks = 3.782218 s（19.2 MHz 定频换算）。

## 关键仪器语义核定（以补丁源码为准，非文档转述）

1. 0x6B 是覆盖语义（最近一次值），不是 write-once。order-35 补丁
   `Y35A_EXP30_DEC(v)` 展开为 `Y35A_RTC_SLOT(0x6B, y35a_dec)`，而
   `Y35A_RTC_SLOT` 是无条件存储（timer-wait-probe-v1.patch 第 80 至 85 行：
   `*(volatile uint64_t *)(gPanicBase+0xF000+8*slot) = value`）。
   write-once 守卫（槽值为 0 才写）只存在于 0x69/0x6A 的 WINDOW 宏。
   run plan 仪器节明文「最近一次返回值，两条 return 路径全覆盖」，两者一致。
2. 0x69/0x6A 的原点 0x88 不是全程只写一次。0x88 由 order-29/31 的
   `Y35A_TIMER_SLOT(0x88, mach_absolute_time())` 在每次受保护的
   `lck_mtx_sleep_deadline` 入口覆盖写入；守卫为
   `y35a_wait_probe_armed && y35a_iolock_sleep_active && 线程匹配`。
   arming 点全链仅一处（order-27 补丁，IOKitBSDInit.cpp 内围绕
   IOFindBSDRoot 的 1 秒 waitForMatchingService）；`y35a_iolock_sleep_active`
   仅在 IORecursiveLockSleepDeadline（order-28）置 1。而 setconf() 每轮都调
   IOFindBSDRoot（bsd_init.c 第 1236 至 1244 行），bsd_init 的
   `while (TRUE)` 挂载重试环在 ENODEV 后回到 setconf（第 1039 至 1083 行，
   0x65/0x66 每轮重写）。因此 0x88/0x89/0x8E 的最终值属于最后一次进入的
   等待窗，0x86/0x90/0x92/0x62 是无守卫的全程累计计数。
   run plan 把 0x88 称作「等待起点 witness」没有登记这一覆盖语义，
   这是本裁决发现的口径缺陷（影响 D、E 的解读，不影响 A 的定级）。
3. 0x61 写入点在修复版 counter()（gic-v1 补丁 static uint64_t counter）内。
   counter() 的全部调用者是 waitClear()；waitClear 的全部调用点是
   initDistributor、wakeRedistributor、armcpu_spi_attach 的非 GICv2 分支
   （gic-v1 补丁第 351/353/383/394/806 行；init-probe 补丁只改写这些行、
   不新增调用者；exp27-irq-probe 与 0004 无 counter/waitClear 调用）。
   本页 0xA2（gGicV2）=1、0x95=0、0x9A/0x9C/0x9D=0，实证走的是
   `prepareGic → gicV2().initialize()` 分支（gic-v1 补丁第 397 至 406 行），
   上述 waitClear 调用点全部位于不执行的 GICv3 分支。
   结论：0x61=0 与「counter() 在本 boot 从未被调用」完全一致，
   属于仪器可达性设计缺口，而非计数器卡死或写入路径故障的证据。
4. 0x63 写入点在 signalCPU() 的 GICv2/GICv3 两路（order-35 补丁）。
   signalCPU 的自发送仅在 boot arg `armcpu-self-ipi=1` 时发生
   （gSelfIpi，gic-v1 补丁第 541 行）；本 run boot args 为
   `-v serial=3 cpus=1 debug=0x8 rd=md0`，无该参数；单核 cpus=1、
   远端 signalCPU 直接 panic 而页 panic=False，且 0x90−0x92=1 与
   0x93=0、0x94=0 表明除定时器外仅 1 次 spurious 退出、无任何 SGI 投递。
   0x63=0 与「signalCPU 从未被请求」一致，同属可达性缺口。
5. 0x62 的计数语句在 EOI 寄存器写之前（order-35 补丁：
   `y35aGicCount(0x62); if (gGicV2) { gicV2().end(id); }`），
   严格语义是「EOI 路径到达数」。EOI 实写由 GicV2::end 完成
   （MMIO 写 cpu+0x10，前后 barrier；order-33 已把 barrier 的
   `dsb sy; isb` 拆分修复），EOImodeNS=0（gic-v1 补丁 enable()：
   `write32(cpu,1)`）下 EOIR 同时去激活。
6. 0x8A=0xffffffffffffffff 即 THREAD_WAITING=-1（kern_types.h 第 76 行），
   是 assert_wait_deadline 的正常阻塞语义；0x7F/0x7C/0x7D/0x7E 齐全
   证明 thread_block 返回、最后一窗正常走完。
7. 0xB6=0x20000000 是 PPI29（bit 29）pending，不是 PPI19（bit 19=0x80000）；
   0xA7 ISENABLER0=0x80001 只使能 SGI0 与 PPI19，PPI29 未使能不投递。
   等待采样瞬间 PPI19 无 pending（0xB6 bit19=0）、GICC_HPPIR=1023、
   0x91 最终 INTID=1023（spurious 排水退出）。

## A. 正式定级与「有裁决价值的证伪」分支可否援引

**结论：正式定级 INCONCLUSIVE 成立；证伪分支不可援引。置信度：高（契约条文与实测直接对应）。**

推理与证据：
- run plan「成功、失败、不可判定」节明文：INCONCLUSIVE（解码器 exit 3）
  = 缺任一 exp-30 仪器槽、prefix 不匹配、无新鲜页、fastboot 超时。
  解码器源码 EXP30_INSTRUMENTATION_SLOTS=(0x61,0x62,0x63,0x64,0x69,0x6A,0x6B)，
  任一槽值为 0 即 missing、rc=3。实测 0x61=0、0x63=0，
  exp30-decode.txt 判定行 `missing slots: 0x61, 0x63` /
  `status: INCONCLUSIVE (exp-30 instrumentation slots missing)`，rc=3。
  契约条件逐项满足。
- 「有裁决价值的证伪」分支的前置条件是「仪器齐全但 rate 仍 > 5000 Hz，
  0x69/0x6A/0x6B 把失败明确归到 H-A1 或 H-A2」。本 run 仪器不齐全
  （7 缺 2），且 0x69/0x6A/0x6B 的实测组合并不满足 H-A1 判据
  （0x6B 长期等于 0xA）也不满足 H-A2 判据的完整形态（见 B、C），
  无法「明确归到」任一竞争假设。两个前置条件都不成立，该分支不可援引。
- 「失败」分支同样不可援引：它要求「启动进度倒退且仪器完整」；
  实测进度复现 exp-29（0x66/0x6E/0x6F/0xBA=1/0x68=0xef000013），
  无倒退、无 panic，且仪器不完整。
- 契约后果已由执行侧履行（RESULT.md：不重试 boot、device_run_allowed=false
  已写回、进入 ADJUDICATION）；本报告即该 ADJUDICATION 的假设层裁定。
- 需要登记的设计缺陷（不改变定级）：0x61/0x63 的缺失可以由页内其他槽位
  与补丁源码先验解释为「宿主函数在本配置下不可达」（见语义核定 3、4），
  即这两槽在 gGicV2=1、cpus=1、无 self-ipi 的本实验配置下按设计就写不出来。
  契约把「缺任一槽」一律判 INCONCLUSIVE 是 fail-closed 的正确保守行为，
  但仪器设计没有做可达性预检，导致本 run 在花掉一次上机机会后必然 rc=3。
  这一教训应写入 LEARN：新增仪器槽必须先证明其宿主在本 run 配置下可达，
  或为不可达情形定义显式哨兵值。

## B. 0x6B=72618586 对 H-A1（DECREMENTER_MIN=0xA 高频重编程）的作用

**结论：方向性弱化 H-A1 作为风暴主机制的地位，但既不构成证伪也不是无关；
且必须按覆盖语义解读，末值大不等于风暴期间未返回过 0xA。置信度：中。**

推理与证据：
- 语义前提（已核定）：0x6B 是覆盖语义的「最近一次返回值」。因此
  0x6B=72618586（约 3.78 秒）只证明最后一次 deadline_to_decrementer 调用
  （来自 setPop/SetIdlePop/ClearIdlePop 之一，LINKED-GATE 登记的三个宿主）
  返回了一个远期值；它对风暴期间成千上万次调用的返回值分布没有直接约束。
  把末值直接当作「风暴期间从不返回 MIN」是误读，本裁决不采用。
- 但 H-A1 的机制主张可以与仪器无关地被频率算术削弱：
  DECREMENTER_MIN=0xA=10 ticks，19.2 MHz 下周期约 0.52 微秒，
  纯 MIN 重编程环的理论频率上限约 1.92 MHz。实测两 run 平均每次中断间隔
  约 384 ticks（19200000/50016≈383.9），是 MIN 周期的约 38 倍。
  即使把中断进出与处理开销计入，0.52 微秒的硬件重装也无法解释
  稳定的约 20 微秒周期。若风暴由「deadline 已过或极近」驱动，
  经 PAST_DEADLINE_TIMER_ADJUSTMENT（10 微秒=192 ticks，引脚源
  timer_call.c）改写后的 192 ticks 加约 192 ticks 往返开销恰合 384 ticks
  签名——那属于「past-deadline 自重装」家族，其判别量不是 0x6B 末值，
  而是重写计数与回调身份，本 run 没有这两个仪器。
- H-A1 判据的其余两条在本 run 无法成立地评估：判据要求
  「0x62/0x63 正常增长」——0x63 缺失；「0x69/0x6A 显示第 2/3 秒计数仍线性
  暴涨」——实测第 2 秒增量 10811，仅为第 1 秒 39195 的约 28%，是衰减而非
  线性暴涨（且该差分受 D 节所述多窗口口径污染）。判据三条件没有任何一条
  被正面满足。
- 0x6B=3.78 秒远期值与「风暴停止后系统把定时器编到远期然后长睡」的
  终态图像一致（0x8E 之后再无任何 rtclock 写入），这支持「风暴结束后
  存在一次远期编程」，与 H-A1 主张的「持续 MIN 高频重编程」终态不符，
  构成对 H-A1 的末态反证，但仅此一次采样。
- 综合：证据方向不利于 H-A1 的字面机制（纯 MIN 环），利于
  「past-deadline 调整环或调度量子/定时器队列层自重装」方向；
  但因 0x6B 无分布信息、无 past_deadline_timers 计数导出，
  不能在本 run 宣判 H-A1 证伪。契约上它仍是未裁定竞争假设。

## C. 0x62=0x86=0x92=50016 三者同步对 H-A2（PPI19 电平未清重复投递）的作用

**结论：同步本身是中性结构事实；结合同页的排水与 pending 证据，
整体方向反对 H-A2 的「EOI 后源仍 assert 导致 GIC 层重复投递」机制。
置信度：中高（对 GIC 层重复投递的反对）；对「定时器条件被反复重新满足」
的替代解释保持开放。**

推理与证据：
- 三计数同步是控制流结构决定的：interrupt() 每次真实 INTID 命中走
  `0x92++ → rtclock_intr(0)（0x86++）→ 0x62++ → EOI` 的同一循环体
  （gic-v1 补丁第 549 至 612 行 + order-35 插入点）。无论风暴根因在
  定时器层还是 GIC 层，只要每次投递都完整走完处理循环，三者必然同步。
  因此「同步」不能区分 H-A2 与其他假设，单独看是中性证据。
- EOI 每次都执行意味着什么：0x62=50016 证明 EOI 路径每次都到达；
  EOI 实写是纯 MMIO（GicV2::end 写 cpu+0x10，前后 dsb sy+isb，
  order-33 修复后屏障完整），EOImodeNS=0 下该写同时完成优先级下降与
  去激活。若 H-A2 成立（电平源在 EOI 后仍 assert），GIC 会立即重新
  投递同一 INTID，排水循环将在一次 interrupt() 内连续命中成百上千次，
  0x91（最近 INTID）大概率停在 19 而非 1023。实测 0x91=1023、
  0x90−0x92=1（全程仅 1 次排水空转退出）、0xAB=0x90=50017
  （每次 dispatch 平均只处理约 1 个真实中断），说明绝大多数投递是
  「一次进入、一次命中、一次 spurious 退出」的独立事件序列，
  不是同一电平的连环重投递。
- 等待入口快照进一步反对电平滞留：0xB6 ISPENDR0 bit19=0（PPI19 无
  pending）、0xB7 HPPIR=1023、0xB9 RPR=0xf0（空闲优先级）。
  0xB6 的 0x20000000 是未使能的 PPI29 固件遗留，与 PPI19 无关。
  exp-29 同位置证据一致（其 0xB8 ISACTIVER0=0）。
- 0xAD ICFGR1=0xffffff7f：PPI19 对应 bit7=0，即电平触发配置——这对
  架构定时器是正确配置（定时器条件电平在 CVAL 重编程后自然解除），
  本身不是缺陷证据。
- 保留的替代解释：架构定时器电平在每次 EOI 后被「新的到期条件」重新
  assert（CVAL/TVAL 被高频重编程到约 20 微秒后），在 GIC 视角同样是
  5 万次真实投递、EOI 全部正常。这与全部实测一致，且把根因指回
  定时器重编程层而非 GIC 投递层。H-A2 的字面机制（源未清、EOI 无效）
  被反对；「电平触发 + 高频重新到期」不属于 H-A2 的归责范围。
- 局限登记：0x62 计数在 EOI 写之前，理论上「计数到达而写未生效」无法
  由 0x62 本身排除；但 EOI 写是 MMIO 且 0x91=1023/HPPIR=1023/RPR=0xf0
  证明优先级与激活状态确已回落，间接证实 EOI 实写生效。

## D. 风暴衰减模式与 0x8E 停点的含义

**结论：风暴已自然停止，不是持续到捕获时刻；但「39195→10811→停止」
不是单窗内的衰减曲线，0x69/0x6A/0x86 的口径混叠必须先剥除。
置信度：停止判定为高；衰减叙事的否定为中高。**

推理与证据：
- 停止判定：0x8E（最后一次 rtclock_intr 时间戳）=0x89+19251 ticks，
  即最后一窗 deadline 后约 1.0026 毫秒；此后到 fastboot 重枚举
  （usb-watch.log：1.9 s 移除、35.8 s 回来，约 33.9 秒断开窗）期间
  0x86/0x8E 无任何更新（exp-29 裁决已用同一时间界证明过同构事实，
  本 run 数值同构：+19251 对 +19247 ticks）。0x6B=3.78 秒远期编程与
  长睡终态一致。风暴不是被捕获动作打断的：捕获发生在 boot 后约
  60 秒（device-lock.txt 02:02:30Z 至 02:03:31Z，capture attempt 1 即
  69632 B 成功），远在最后一次 tick 之后。
- 口径混叠（本裁决新登记，源码实证）：0x88/0x89/0x8E 属最后一窗
  （覆盖语义，见语义核定 2），0x86 是全程累计；0x69/0x6A 以「当时的
  0x88」为原点 write-once。setconf 在 ENODEV 重试环里每轮重进
  IOFindBSDRoot 并重新 arm 探针，故本 boot 存在至少两个 1 秒等待窗。
  自洽的时间线重建：第一窗（风暴主窗）内 0x69 在其第 2 秒界捕获
  39195；第一窗结束后 ENODEV 重试、第二窗开启并重写 0x88；0x6A 的
  「≥38400000 ticks」条件相对第二窗原点在第一窗结束后不久即满足
  （两窗合计跨度超过 2 秒），捕获 50006；第二窗自身只再产生约 10 次
  tick（0x86−0x6A=10）即随 deadline 终止。据此：
  「第 1 秒 39195」大体可信为第一窗首秒的风暴强度；
  「第 2→3 秒差分 10811」不是任何单窗的第 2 秒速率，而是跨窗残量；
  「其后停在 50016」主要是第二窗几乎无风暴加上此后系统静止。
  10811 这个数不能用作「风暴自然衰减到 10.8 kHz」的证据。
- 与 wait 窗口结束的关系：最后一窗的 tick 停止点 = 该窗 deadline+约
  1 毫秒，且该窗编程的 TVAL 是约 9.9 毫秒量子（0x8D/0xB4−0xB5），
  1 秒 deadline 由 thread_setrun/wakeup 路径兑现（0x7F/0x7C 齐全证明
  等待正常返回）。风暴与「有 runnable 线程 + 定时器队列活跃」的时段
  重合，等待结束、挂载重试耗尽路径进入静止后风暴消失。这支持
  「风暴依附于调度/定时器队列活动」而非「硬件层无差别持续风暴」。
- 对 run plan 判读式的修正建议（供 LEARN，不改本 run 证据）：
  `(0x6A−0x69)/19200000` 作为「第 2→3 秒平均中断率」只在单窗 boot 成立；
  多窗 boot 下必须先证明 0x88 只写过一次（例如给 0x88 加 write-once
  或加窗口序号槽），否则该式无定义。

## E. 15 处分号修复（H-EXP30-ASM）可否判「不是风暴根因」；exp-29 对 exp-30 的对照有效性

**结论：契约层不可判（INCONCLUSIVE）；证据层强烈支持「分号截断不是
本风暴的根因」，方向置信度高。两 run 的 rate 对比在澄清口径后是有效
对照，且结论比表面数字更强：风暴逐 tick 复现。**

推理与证据：
- 契约层：成功判据要求仪器齐全且 irq_storm=False；证伪判据要求仪器
  齐全。两者都缺 0x61/0x63，故 H-EXP30-ASM 在本 run 既不能判成立也不能
  判证伪，这正是 A 节定级。以下是不受契约约束的证据评估。
- 口径澄清：exp-29 的 50014 是计数不是速率；统一口径复算
  exp-29 rate=49963.9 Hz、exp-30 rate=49965.9 Hz，差约 2 Hz（0.004%）。
  两 run 的 elapsed 都是约 1.001002 秒、span 都是约 0.999999 秒，
  分母口径一致（同为 0x8E−0x88、19.2 MHz 定频），不存在测量口径差异
  导致的不可比。任务提示中「约 50014 次/秒」的说法应更正为
  「约 49963.9 Hz、计数 50014」。
- 更强的对照事实（逐 tick 级）：两 run 的计数差 2（50016 对 50014）、
  elapsed 差 4 ticks、最后 tick 相对 deadline 的偏移差 4 ticks
  （19251 对 19247）、等待入口量子编程差 13 ticks（190210 对 190223）。
  在包含 15 处指令语义修复 + 新增 7 槽仪器（每 tick 多执行 WINDOW 宏
  与多次 dsb sy）的情况下，风暴的总量、周期签名（约 384 ticks）、
  起止几何全部在噪声级复现。若分号截断是根因，修复后应当出现数量级
  变化（判据阈值 5000 Hz），实测无任何方向性变化。
- 机制层佐证（引脚源码）：gGicV2=1 时活路径的 ack/EOI 是纯 MMIO；
  order-33 在 exp-29 之前已修复活路径上的 counter/barrier/
  enableCPUTimeBase 三处；本次 15 处修复的位点绝大多数位于
  gGicV2=1 下不执行的 GICv3/诊断分支（与背景审计
  2026-12-09-exp29-timer-storm-root-cause.md 第 1 节的逐条判定一致，
  本裁决独立抽查了 counter 调用图与 enable 路径后认可该判定）。
  即被修复的指令多数本来就不在风暴路径上，风暴不变是预期结果。
- 保留的不确定性：仪器不齐全意味着不能排除「某处修复未真正生效」的
  残余可能（LINKED-GATE 已在离线层证明 15 处位点指令连续存在，
  该风险很小）；以及 0x61 缺失使「修复版 counter 读回有效性」无直接
  运行时证据（但 counter 不在活路径，见语义核定 3）。
- 综合：可以负责任地写「证据强烈指示 15 处分号修复与本风暴无因果
  关系，风暴根因在定时器/调度层的重编程逻辑」，但按契约这句话只能
  作为 LEARN 与下一实验的设计输入，不能替代 exp-30b 的正式裁定。

## F. 下一候选建议：exp-30b 方向与最小单变量设计草案（只建议，不实施）

**结论：证据最支持「仪器可达性修复与风暴根因判别合并为一枚 exp-30b
候选」，其中根因判别是主目标；单纯补 0x61/0x63 的仪器修复不值得单独
花一次上机。理由：0x61/0x63 缺失的原因已经由源码与页内旁证查明
（宿主不可达，见语义核定 3、4），不存在待查的未知故障；而风暴根因
仍缺三个判别量。置信度：中高。**

设计草案（最小单变量，行为零变更，全部为观测仪器）：
1. 处理变量唯一化：exp-30b 相对 exp-30 的唯一差异是一枚纯观测补丁
   （order 36 或按链序登记），不动 15 处修复、不动任何行为代码。
   0x61/0x63 两槽按可达性结论处置：要么移到本配置可达的宿主
   （如 GicV2 活路径的等价读回点），要么在 run plan 里显式登记
   「本配置不可达、以哨兵值写入」并由解码器接受哨兵；禁止再让
   设计性不可达触发 rc=3。
2. 新增判别仪器（回答 B/C/D 留下的三个问题）：
   a. 0x88 窗口序号槽 + 每窗独立的首秒计数快照（write-once 按窗），
      消除 D 节口径混叠，使「风暴是否单窗、是否衰减」可判。
   b. deadline_to_decrementer 返回值分布桶：至少三桶计数
      （==DECREMENTER_MIN、<1920 ticks、>=1920 ticks），
      替代单点覆盖的 0x6B，直接裁决 H-A1 字面机制。
   c. past_deadline_timers 全局计数导出槽（timer_call.c 已有该计数，
      只加读出）+ timer 队列到期与量子到期两路各自的重装计数
      （timer_queue_expire 与 quantum 到期路径各一槽），
      判别「past-deadline 自重装环」的成环点。
   d. 风暴停止点快照：最后一次 rtclock 后的 CNTP_TVAL/CNTP_CTL/
      GICC_CTLR 一次性捕获（write-once），验证「远期编程长睡」
      终态假设（0x6B=3.78 s 的机制归属）。
3. 判据预注册（写入 run plan，防事后解释）：
   - 若 MIN 桶计数与 0x86 同量级 → H-A1 字面机制成立方向；
   - 若 past_deadline 桶与 0x86 同量级且重装计数集中在量子路 →
     past-deadline/quantum 自重装环成立方向，H-A1/H-A2 均证伪；
   - 若三桶都低而 0x86 仍 5 万 → 回到投递层重查（H-A2 复活条件）。
   - 仪器齐全性以可达性登记后的槽清单为准，缺失仍 rc=3。
4. 运行规程沿用 exp-30 全部闸门（一次 boot、锁、G0、白名单、
   INCONCLUSIVE 不重试），baseline 继续复用已裁决页，不重新上机。
5. 不建议的方向：直接改 DECREMENTER_MIN 或改 ICFGR 触发模式做
   「根因修复实验」——当前证据不足以选中单一行为变量，先判别后修复
   才符合单变量纪律；也不建议跳过 exp-30b 直接进 exp-31 挂载
   （设计文档 Ruling 明文：不得带未解释的 50 kHz 风暴进入挂载实验）。

## 用户原话 vs 实现行为（逐条对照，任务原文为中性转述）

- 「按 run plan 契约正式定级」→ A 节：INCONCLUSIVE，rc=3 实测判等。
- 「缺 0x61/0x63 能否援引证伪分支」→ A 节：不能，前置「仪器齐全」不满足。
- 「0x6B 是 write-once 还是覆盖，以补丁为准」→ 语义核定 1：覆盖语义，
  源码逐行核对，B 节据此解读。
- 「三计数同步对 H-A2 是支持/反对/中性」→ C 节：同步中性，
  合并排水证据后反对 H-A2 字面机制。
- 「风暴持续还是自然停止、与 wait 窗关系」→ D 节：已自然停止；
  衰减差分受多窗口口径污染，不能按单窗衰减解读。
- 「15 处修复可否判非根因、对照是否有效」→ E 节：契约不可判、
  证据强支持非根因；对照有效且逐 tick 复现。
- 「exp-30b 还是直接根因实验」→ F 节：合并式 exp-30b，判别优先。
- 「只写 verdict-hypotheses.md、只读其余、禁设备禁构建、python3 -I、
  不引用对话原话、朴素语言」→ 全部遵守；本报告为唯一写入物。

## 执行摘要

正式定级 INCONCLUSIVE（解码器 rc=3）成立：0x61/0x63 从未写入，仪器不齐全，
「有裁决价值的证伪」分支不可援引，H-EXP30-ASM/H-A1/H-A2 均不可正式裁定。
缺槽原因已查明：两槽宿主 counter()/signalCPU 在 gGicV2=1、cpus=1、无
self-ipi 配置下不可达，属仪器设计缺口而非运行时故障。0x6B 为覆盖语义，
末值 3.78 秒只证终态远期编程；纯 MIN 环频率上限 1.92 MHz 与实测约 50 kHz
（周期约 384 ticks）不符，H-A1 字面机制被方向性弱化。0x62=0x86=0x92=50016
同步是控制流结构事实，叠加 0x91=1023、排水比 1:1、PPI19 无 pending，
反对 H-A2 电平滞留机制。风暴已自然停止（最后 tick 停在末窗 deadline 后约
1 毫秒，此后约 33 秒静默）；0x88 每轮 setconf 重试被覆盖，39195→10811
差分跨窗混叠，不构成单窗衰减证据。exp-29 对 exp-30 统一口径复算
49963.9 对 49965.9 Hz、计数差 2、几何差 4 ticks，风暴逐 tick 复现，
强烈指示分号截断非根因，根因指向定时器/调度层 past-deadline 自重装方向。
建议下一枚 exp-30b 为纯观测单变量：修仪器可达性 + 窗口序号 + DEC 返回值
分布桶 + past_deadline 计数导出 + 停止点快照，预注册判据后再谈修复。