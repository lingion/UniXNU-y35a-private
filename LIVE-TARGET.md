# UniXNU 实时目标

更新时间：2026-12-08T12:23:00+08:00。唯一目标仍是让 iOS 12.4.1 在 vivo
Y35A 真机启动并可交互。D1、D2、D3 均 NOT_MET。

## 当前阶段：exp-28 已完成 CI、LINKED-GATE 与 PACKAGE-GATE，运行计划已 BOUND

`exp-27` 已由只读子代理 `1e0a3723` 独立裁决为 `PASS-WITH-CAVEATS`（确认
`CONFIRMED_PPI19_MASKED`，提交 `310feb0` 已推送）。

`exp-28`（`ac3bd64`）已完成全部离线构建、静态门禁与打包闭环：
- push 验证（`47981426025`、`47981426031`、`47981426268`）全绿。
- `unixnu-native-build`（`47981698450`，产物 `unixnu-kernel-47981698450`）成功，
  产出 `kernel/mach.development.t7001.unstripped`（`12,903,728` B，SHA-256
  `4a36da46c57d80601d16f6db4fba6d83e7386f2ec83a090979b633a73166a35e`）。
- `LINKED-GATE`（`/private/tmp/exp28-ac3bd64-kernel.disasm`）确认 `ArmCpu::mapGic()`
  在 `gGicV2 != 0` 时选入物理定时器、`enableCPUTimeBase()` 明确发出 `isb`、GICv2
  屏障存在、槽 `0xA0..0xB9` 各自出现一次且负对照拒绝 `c77051a` 与 `2fb7f26`。
- `y35a-ci-package`（`47982949362`，产物 `y35a-ramboot-47982949362`）成功，本机
  `SHA256SUMS` 29/29 通过，`boot3.img`（`56,137,728` B，SHA-256
  `ffecba60122c337e937ffd2c1648dab644bfe5708b7d312462b9e2808977758f`）内嵌前缀
  `4a36da46c57d8060` 已校验。

已绑定 `evidence/run-plans/Y35A-EXP-20261208-28-run-plan.md`（`Status: BOUND`，
`device_run_allowed=true` 仅授权一次 RAM-only 启动），正在提交推送后上机执行
`exp28_boot.py`、`exp28_capture.py` 与 `exp28_analyze.py` 并进行独立裁决。

## 前序实验摘要（exp-24 .. exp-27）

- `exp-24`（`bd535d06`）：`T0`，整机启动期间 `0x86=0`。
- `exp-25`（`d4460983`）：`ROUTE_NOT_REACHED`，`0x90..0x95` 全 0。
- `exp-26`（`094b1c50`）：`GIC_INIT_OK_NO_IRQ_DISPATCH`（`PASS-WITH-CAVEATS`）。
- `exp-27`（`ac070b22`）：`CONFIRMED_PPI19_MASKED`（`PASS-WITH-CAVEATS`），证实
  `CNTP` PPI 19 已挂起在 `GICD_ISPENDR0=0x80000` 并被 `GICD_ISENABLER0` 位 19
  屏蔽且保持边沿触发。
