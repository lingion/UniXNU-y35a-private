# CURRENT — UniXNU Y35A

派生摘要。权威来源是 `LIVE-TARGET.md`、`STATE.md` 和
`docs/coordination/claude-codex-sync/LOG.md`。更新时间：
2026-12-08T11:44:00+08:00。

## 任务状态

D1、D2、D3 均 `NOT_MET`。已上机二十七次，全部 RAM-only，零持久写。`exp-27`
已独立裁决为 `PASS-WITH-CAVEATS`（`CONFIRMED_PPI19_MASKED`，提交
`310feb0`）。当前进入 `exp-28`（`device_run_allowed=false`）：以 order 33
补丁修复 Y35A GICv2 对 NS 物理定时器 PPI 19 的配置、使能与分发。

## exp-28 变更摘要

- `patches/xnu/native-y35a-armcpu-gicv2-phys-timer-v1.patch`（order 33，
  `823d39cb...`）：在 `GicV2.h` 新增 `armcpuPhysicalTimerInterrupt` 解析
  `cells[3..5]`（PPI 19）；在 `ArmCpu::mapGic()` 对 `gGicV2=true` 选用物理
  定时器 PPI 19 使 `initialize()` 设电平触发、`enable()` 写 `(1U << 19) | 1U`
  且 `interrupt()` 分发至 `rtclock_intr(0)`；同步拆分 `counter()`、
  `ArmCpuMmio::barrier()` 与 `ArmCpu::enableCPUTimeBase()` 中的 `;` 内联汇编。
- `ci/native-source-provenance.r208-fallback-v3.json`（`90d60350...`）
- `ci/native-build-manifest.r208-fallback-v3.json`（`597fc71e...`）

## 下一动作

提交推送 `exp-28` 源码至 `codex/unixnu-ci-package-v2`，运行 Actions 验证、
`unixnu-native-build` 与 `y35a-ci-package`，完成 `LINKED-GATE` 与
`PACKAGE-GATE` 后生成 `BOUND` 运行计划。

## 仍然有效的环境规则

- Xcode 固定在 `/Applications/Xcode.app`（13 GiB，内置盘），禁止迁移、软链到
  外盘，也禁止把模拟器、SDK 或任何本地编译依赖搬到外盘。
- 内盘只做本机工作树和临时件；产物一生成就放
  `/Volumes/Mobile/UniXNU-build/artifacts/`。
- 本机编译结果不能替代 GitHub Actions 的正式证据。
