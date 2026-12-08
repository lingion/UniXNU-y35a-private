# UniXNU 实时目标

更新时间：2026-12-08T11:31:00+08:00。唯一目标仍是让 iOS 12.4.1 在 vivo
Y35A 真机启动并可交互。D1、D2、D3 均 NOT_MET。

## 当前阶段：exp-27 独立裁决 PASS-WITH-CAVEATS，进入 exp-28 GICv2 PPI 19 修复设计

`exp-27`（BOUND plan `829eb70`，native `47975703174`，package `47977353978`，
`KERNEL_PREFIX=ac070b22c2df2616`）已完成单次 RAM-only `G0+download+boot`
与独立抓页，并由只读子代理 `1e0a3723` 独立裁决为 `PASS-WITH-CAVEATS`（确认
`CONFIRMED_PPI19_MASKED`）。`.device.lock` 已于 `2026-12-08T03:30:26Z` 释放，
`device_run_allowed=false`，零持久写。

核心实测证据如下。
1. candidate 页 `1584628b681a3e75739761acc1bce0ab3b95e96f196de2e9c63f119c4a59e910`
   （`69,632` B）无 `panic(` 或 `Kernel data abort`，全部保留槽（`0x83/84/85/87`、
   `0xBA..0xBF`）为 0，`0x10008` 读到绑定内核前缀 `ac070b22c2df2616`，
   `0xA0=0x27000002`。
2. 硬件与 GICv2 配置确凿无疑：`gGicV2=1`（`0xA2=1`），`armcpu_timer_intid=20`
   （`0xA1`），`GICD_ISENABLER0=0x100001`（`0xA7`，`ppi19_enabled=0`、
   `ppi20_enabled=1`），`GICD_ICFGR1=0xfffffdff`（`0xAD`，`ppi20_cfg=0x1`、
   `ppi19_cfg=0x3` 仍为边沿触发）。
3. 中断使能路径已打开：`GICD_CTLR=1`、`GICC_CTLR=1`、`GICC_PMR=0xf0`、
   `IPRIORITYR4=0x80808080`、`ITARGETSR4=0x01010101`，`enableGic()` 与等待点
   处 `DAIF=0x200`（`I=0, F=0`）。
4. 定时器硬件正在触发中断并滞留分发器：等待点 `CNTP_CVAL_EL0=213570221158`
   （`0xB4`），`CNTPCT_EL0=213570498799`（`0xB5`，`delta=+277641`），
   `CNTP_TVAL_EL0=-277631`（`0x8D=0xfffbc381`），`GICD_ISPENDR0=0x80000`
   （`0xB6`，**PPI 19 已在分发器置起 pending**），而 `GICC_HPPIR=0x3ff`
   （`0xB7`，因位 19 被屏蔽无法送达 CPU 接口），因此 `ArmCpu::dispatch=0`
   （`0xAB`）、`ArmCpu::interrupt=0`（`0x90`）、`rtclock_intr=0`（`0x86`）。

结论：`CONFIRMED_PPI19_MASKED`。下一步在独立裁决与 `LEARN` 归档后，立即进入
`exp-28`，在 `GicV2.h` 与 `ArmCpu.cpp` 修复非安全物理定时器 PPI（INTID 19）
配置、电平模式、`ISENABLER0` 使能与分发逻辑。

## 前序实验摘要（exp-24 .. exp-27）

- `exp-24`（`bd535d06`）：`T0`，整机启动期间 `0x86=0`。
- `exp-25`（`d4460983`）：`ROUTE_NOT_REACHED`，`0x90..0x95` 全 0。
- `exp-26`（`094b1c50`）：`GIC_INIT_OK_NO_IRQ_DISPATCH`（`PASS-WITH-CAVEATS`）。
- `exp-27`（`ac070b22`）：`CONFIRMED_PPI19_MASKED`，证实 `CNTP` PPI 19 已在
  `GICD_ISPENDR0` 挂起但被 `GICD_ISENABLER0` 位 19 屏蔽且保持边沿触发。
