# UniXNU Y35A 状态

更新时间：2026-12-08T11:44:00+08:00。`device_run_allowed=false`；已上机
二十七次，`.device.lock` 已释放，零持久写。D1、D2、D3 均 `NOT_MET`。

## 环境事实（已实测）

- 一切编译、单测、源码应用与静态检查均在 GitHub Actions 执行；本机仅存放
  工作树与 `/Volumes/Mobile/UniXNU-build/artifacts/` 产物。
- 连接设备 `efff9d92` 处于 `fastboot`（`lk2nd-msm8916`）。

## exp-27 与 exp-28 当前阶段

- exp-27（`ac070b22`，`310feb0`）独立裁决 `PASS-WITH-CAVEATS`，证实
  `CONFIRMED_PPI19_MASKED`。
- exp-28 新增 order 33 补丁
  `patches/xnu/native-y35a-armcpu-gicv2-phys-timer-v1.patch`（`823d39cb...`）与
  `provenance`（`90d60350...`）、`manifest`（`597fc71e...`）：在 GICv2 启用
  NS 物理定时器 PPI 19（`ICFGR1` 电平触发、`ISENABLER0` 位 19 与 `interrupt`
  分发）并拆分 `barrier`/`enableCPUTimeBase`/`counter` 内联汇编分号。

## 下一动作

1. 提交推送 order 33 变更至 `codex/unixnu-ci-package-v2` 并确认 push 验证全绿。
2. 触发 `unixnu-native-build` 与 `y35a-ci-package`，完成 `LINKED-GATE`
   反汇编（含 `isb`、`armcpuPhysicalTimerInterrupt` 路径与槽 0xA0..0xB9）及
   `PACKAGE-GATE`。
3. 提交 `BOUND` 运行计划后执行一次 RAM-only 启动与独立裁决，验证定时器与唤醒。

## 禁止
flash、erase、GPT、RPMB、eFuse、relock、adb 数据操作、第二次 boot、
`oem debug readq >= 0xa0000000`、覆盖备份/LKG/账本。
