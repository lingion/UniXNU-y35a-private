# UniXNU 实时目标

更新时间：2026-12-08T11:00:00+08:00。唯一目标仍是让 iOS 12.4.1 在 vivo
Y35A 真机启动并可交互。D1、D2、D3 均 NOT_MET。

## 当前阶段：exp-27 修正 0xB5 内联汇编缺陷后重新进入 CI 构建

`exp-27` 首版在 `47973365994`（提交 `2fb7f26`）构建成功（内核 SHA
`2ea8b2ed…`），但在 `LINKED-GATE` 反汇编检查中发现 `_lck_mtx_sleep_deadline`
的 `"isb; mrs %0, cntpct_el0"` 因 Apple Mach-O ARM64 汇编器将分号视为注释而
丢失 `mrs cntpct_el0`（`0xB5` 会读入 `x8` 残留值）。已立即取消打包 run
`47974521937`，将该探针拆为两条独立 `__asm__ volatile` 语句，重新更新 order
32 补丁 `patches/xnu/native-y35a-armcpu-exp27-irq-probe-v1.patch`（SHA-256
`01d94f6e4fb05bd710bb127de17510bd4e2e1f56ba0b7e95494671f716f33e7a`）以及
`provenance`（SHA-256
`7091605e2431e7538e6364cfa5c45df655173f20e5aece6e31e0d192363dd15c`）与
`manifest`。继续保持 `device_run_allowed=false`。

exp-26 已独立裁决为 `GIC_INIT_OK_NO_IRQ_DISPATCH`（`PASS-WITH-CAVEATS`），
`device_run_allowed=false`，`.device.lock` 已释放。离线参考检索与 `exp-26` 反汇编
复核已排除早先关于 `GICv3 GICR` 的猜测，确认以下事实：
`board.adt` `/arm-io/intc` 使用 `qcom,msm-qgic2`，`gGicV2=1`，`prepareGic()` 与
`enableGic()` 实际走 GICv2 分支并提前返回，因此 `0x9C=0`、`0x9D=0`、`0x95=0`
是未进入 GICv3 分支所致；`XNU 4903` 内核与 `ArmCpu::enableCPUTimeBase()` 使用
`CNTP_CTL_EL0`/`CNTP_TVAL_EL0`（非安全物理定时器 PPI 3，对应 INTID 19），而
`GicV2.h` 的 `armcpuVirtualTimerInterrupt()` 读取 `/timer` 的第 3 组 virtual
timer 描述符（PPI 4，INTID 20），`lk2nd` 在 `GICD_ICFGR1` 中将所有 PPI
预设为边沿触发，`GicV2::enable()` 只开启 `(1U<<20)|1U` 而未开启 INTID 19，且
`ArmCpu::interrupt()` 只分发 `armcpu_timer_intid`（20）与 `30`；XNU 中
`IOCPUInterruptController::handleInterrupt` 通过 `sleh_irq` 投递，`cpu_idle()`
在 `DAIF.I=1,F=1` 下 `wfi`，唤醒后于 `machine_idle()` 解除屏蔽。

按照 `LIVE-TARGET` 与 `STATE` 先观测、不改驱动语义的要求，`exp-27` 新增 order
32 补丁 `patches/xnu/native-y35a-armcpu-exp27-irq-probe-v1.patch`（SHA-256
`dce8c9db05e55a7052f7540c3ee772fc14de410135388a2b7bebf93adb5b803b`），使用
完全未占用的 `0xA0..0xB9` 槽观测：`armcpu_timer_intid`、`gGicV2`、`prepareGic`
与 `enableGic` 后的 `GICD_ISENABLER0`、`GICD_CTLR`、`GICC_CTLR`、`GICC_PMR`、
`GICD_IGROUPR0`、`GICD_ICFGR1`、`GICD_IPRIORITYR4/5`、`GICD_ITARGETSR4/5`、
`DAIF`，以及等待点处（与 `0x8B..0x8D` 同步）实时读取 `DAIF`、`CNTP_CVAL_EL0`、
`CNTPCT_EL0`、`GICD_ISPENDR0`、`GICC_HPPIR`、`GICD_ISACTIVER0`、`GICC_RPR` 与
`ArmCpu::dispatch()` 计数，用于一次性实证区分各候选假设。

已更新 `ci/native-build-manifest.r208-fallback-v3.json` 与
`ci/native-source-provenance.r208-fallback-v3.json`（`source_provenance_sha256`
为 `6cb62742905c792355d8ad76853bc58c2cd613f0f22129b25c990ca9ada29367`）。在
GitHub Actions `unixnu-native-build` 与 `y35a-ci-package` 通过、产出完成静态
与反汇编验证并提交推送 `BOUND` 运行计划前，继续保持 `device_run_allowed=false`。

## exp-26 已完成记录

exp-24 已完成 BOUND 计划授权的一次 `G0+download+boot`。候选页
`e57dc198c8fc51b0c05819046a1e3481dbd3879fd6f941392e80585c61084ff5` 的内核前缀
`bd535d06165e8d72` 与绑定镜像一致；保留槽全空，页面无 panic。`0x86` 为 0，
判定 `T0`：整机启动期间 `rtclock_intr()` 从未执行。`0x80`、`0x81` 落，
`0x8A=-1`（`THREAD_WAITING`），`0x82` 与 `0x7F` 空；停点收窄为线程已进入
解锁/`thread_block()` 等待路径并永久睡眠，唤醒依赖的通用定时器中断未投递。
`device_run_allowed=false`；`.device.lock` 已释放。

exp-25 的早期路由控制流假设已被 exp-26 排除。exp-26 已确认
`0x8B=5`、`0x8C=0`、`0x8D=4294692004`、`0x8F=5`，反汇编存在四条目标
`mrs`；analyzer 缺陷已修正并纳入最终 evidence closure。

## exp-25 BOUND 镜像（已完成）

绑定 native run `47879446244`（artifact id `16086729498`）与 package run
`47883658838`（artifact id `16089487246`），两者 head
`5926b80b40acfb2627fd77690efa27a307d01c83`，conclusion `success`。
`boot3.img` 56,137,728 B `514285ae…`，`kernel.macho` 12,903,472 B
`d446098345e9011198…`，`KERNEL_PREFIX=d446098345e90111`。BOUND 计划在 boot
之前提交并推送。

## exp-24 历史结论

绑定 native run `47828253307`（artifact id `16063054193`，digest
`sha256:3ffed0ab…`）与 package run `47830306968`（artifact id `16064409987`），
两者 head 均为 `d9474215bf3b3b226e0efc60c7f060c3200287cc`，conclusion
`success`。zip SHA-256 `c9f7db9e…` 与 CI digest 逐字节一致，解包 29/29 `OK`。
`boot3.img` 56,111,104 B `d0f9d2d622739edd…`，`kernel.macho` 12,876,224 B
`bd535d06165e8d72…`，`KERNEL_PREFIX=bd535d06165e8d72`，内核逐字节内嵌于
`boot3.img+0xe270`。30 补丁链末位 order 29 `8058fa29…`，三处 provenance SHA
实测一致。BOUND 计划在 boot 之前提交并推送。

exp-24 候选页 `e57dc198…`，`0x86=0`，判定 T0：`rtclock_intr()` 从未执行。
exp-23 候选页 `9b5b12d7`；`0x7B` 落，`0x7C..0x7F` 全空。两级探针把停点收窄到
永久等待且定时器中断未投递。exp-25 的新路由控制流更早停住。

order 29 定义了标记槽 `0x80/0x81/0x82`、寄存器槽 `0x8B/0x8C/0x8D/0x8F`、
入口值槽 `0x88/0x89/0x8A`、arming 值槽 `0x8F` 和无守卫 tick 槽 `0x86/0x8E`。
实际命中固定优先级最高项 T0。`0x8B/0x8C/0x8D/0x8F` 是探针缺陷值，不参与
T0 判决。

## 禁止

flash、erase、GPT、RPMB、eFuse、relock、adb 数据操作、第二次 boot、
`oem debug readq >= 0xa0000000`、删除或覆盖备份/LKG/账本。
