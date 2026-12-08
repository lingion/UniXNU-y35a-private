# CURRENT — UniXNU Y35A

派生摘要。权威来源是 `LIVE-TARGET.md`、`STATE.md` 和
`docs/coordination/claude-codex-sync/LOG.md`。更新时间：
2026-12-08T12:23:00+08:00。

## 任务状态

D1、D2、D3 均 `NOT_MET`。已上机二十七次，全部 RAM-only，零持久写。`exp-27`
已独立裁决为 `PASS-WITH-CAVEATS`（`CONFIRMED_PPI19_MASKED`，提交
`310feb0`）。`exp-28`（`ac3bd64`）已完成 CI 构建（`47981698450`）、
`LINKED-GATE` 反汇编与 `y35a-ci-package`（`47982949362`，29/29 `OK`），当前
`Y35A-EXP-20261208-28-run-plan.md` 已 `BOUND`（`device_run_allowed=true`，仅授权
一次 RAM-only 启动）。

## exp-28 变更与产物摘要

- order 33 `patches/xnu/native-y35a-armcpu-gicv2-phys-timer-v1.patch`（SHA-256
  `823d39cbea6735a3901b78d48566e6c0a22b058325f9681da8be8c1e91f20a43`）：在
  `GicV2.h`/`ArmCpu.cpp` 使能 GICv2 NS 物理定时器 PPI 19 并拆分内联汇编分号。
- 内核 `kernel.macho`：`12,903,728` B，SHA-256 `4a36da46c57d80601d16f6db4fba6d83e7386f2ec83a090979b633a73166a35e`。
- 包体 `boot3.img`：`56,137,728` B，SHA-256 `ffecba60122c337e937ffd2c1648dab644bfe5708b7d312462b9e2808977758f`。

## 下一动作

提交推送 `exp-28` `BOUND` 运行计划、门禁与脚本后执行一次 RAM-only 启动、捕获、
解码并由独立子代理裁决。

## 仍然有效的环境规则

- Xcode 固定在 `/Applications/Xcode.app`（13 GiB，内置盘），禁止迁移、软链到
  外盘，也禁止把模拟器、SDK 或任何本地编译依赖搬到外盘。
- 内盘只做本机工作树和临时件；产物一生成就放
  `/Volumes/Mobile/UniXNU-build/artifacts/`。
- 本机编译结果不能替代 GitHub Actions 的正式证据。
