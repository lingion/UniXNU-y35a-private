# UniXNU 实时目标

更新时间：2026-12-08T11:44:00+08:00。唯一目标仍是让 iOS 12.4.1 在 vivo
Y35A 真机启动并可交互。D1、D2、D3 均 NOT_MET。

## 当前阶段：exp-28 GICv2 非安全物理定时器 PPI 19 修复进入 CI 构建

`exp-27` 已由只读子代理 `1e0a3723` 独立裁决为 `PASS-WITH-CAVEATS`（确认
`CONFIRMED_PPI19_MASKED`，提交 `310feb0` 已推送）。

基于 `exp-27` 实测证据（`gGicV2=1`、`armcpu_timer_intid=20`、
`GICD_ISENABLER0=0x100001` 屏蔽位 19、`GICD_ICFGR1=0xfffffdff` 保持位 19
边沿触发、`GICD_ISPENDR0=0x80000` 证实 `CNTP` PPI 19 已在分发器挂起但无法送达
`GICC_HPPIR`），`exp-28` 新增 order 33 单一语义修复补丁
`patches/xnu/native-y35a-armcpu-gicv2-phys-timer-v1.patch`（SHA-256
`823d39cbea6735a3901b78d48566e6c0a22b058325f9681da8be8c1e91f20a43`）：

1. 在 `iokit/Kernel/GicV2.h` 提取通用 `/timer` 三元组解析辅助
   `armcpuTimerInterruptAt`，保留 `armcpuVirtualTimerInterrupt` 并新增
   `armcpuPhysicalTimerInterrupt` 解析非安全物理定时器（`cells[3..5]`，在
   Y35A `board.adt` 为 `16 + 3 = 19`）。
2. 在 `iokit/Kernel/ArmCpu.cpp` `ArmCpu::mapGic()` 对 GICv2 平台（`gGicV2=true`）
   将 `armcpu_timer_intid` 切为物理定时器 `physSelected`（`19`），保留
   GICv3 使用 `virtSelected`（`27`），从而由 `ArmCpuGicV2::initialize()` 在
   `GICD_ICFGR1` 清除 PPI 19 边沿位（位 7）设为电平触发、`ArmCpuGicV2::enable()`
   在 `GICD_ISENABLER0` 开启 `(1U << 19) | 1U`（`0x80001`），并由
   `ArmCpu::interrupt()` 对 INTID 19 触发 `rtclock_intr(0)`；保留 slots
   `0x80..0xB9` 观测以直接对比验证中断触发、dispatch、ticks 与等待唤醒。
3. 同步拆分 `counter()`、`ArmCpuMmio::barrier()` 与 `ArmCpu::enableCPUTimeBase()`
   中受 Apple Clang 分号注释截断的 `; isb` / `; mrs` 内联汇编，保证 `dsb sy`
   与 `msr cntp_ctl_el0` 后明确生成 `isb`。

已更新 `ci/native-source-provenance.r208-fallback-v3.json`（SHA-256
`90d6035033e0be72e03c0905a7d4835525fd58155e41412236468d8ab0928fdd`）与
`ci/native-build-manifest.r208-fallback-v3.json`（SHA-256
`597fc71e88bb4c359e486aaaa257dc27c41aa6648bd8feb624c103d753d583d4`）。在 GitHub
Actions 验证、native build、package、`LINKED-GATE` 反汇编与 `BOUND` 计划推送
全部完成前，保持 `device_run_allowed=false`。

## 前序实验摘要（exp-24 .. exp-27）

- `exp-24`（`bd535d06`）：`T0`，整机启动期间 `0x86=0`。
- `exp-25`（`d4460983`）：`ROUTE_NOT_REACHED`，`0x90..0x95` 全 0。
- `exp-26`（`094b1c50`）：`GIC_INIT_OK_NO_IRQ_DISPATCH`（`PASS-WITH-CAVEATS`）。
- `exp-27`（`ac070b22`）：`CONFIRMED_PPI19_MASKED`（`PASS-WITH-CAVEATS`），证实
  `CNTP` PPI 19 已挂起在 `GICD_ISPENDR0=0x80000` 并被 `GICD_ISENABLER0` 位 19
  屏蔽且保持边沿触发。
