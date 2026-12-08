# CURRENT — UniXNU Y35A

派生摘要。权威来源是 `LIVE-TARGET.md`、`STATE.md` 和
`docs/coordination/claude-codex-sync/LOG.md`。更新时间：
2026-12-08T11:00:00+08:00。

## 任务状态

D1、D2、D3 均 `NOT_MET`。已上机二十六次，全部 RAM-only，零持久写。当前
`exp-27` 已修正 `0xB5` `CNTPCT_EL0` 内联汇编分号截断缺陷（`01d94f6e…`），
准备推送并重走 Actions 构建与打包（`device_run_allowed=false`）。

## exp-26 结论与 exp-27 设计重点

exp-26（`ea91a847…`）已确认初始化链完整并给出 `GIC_INIT_OK_NO_IRQ_DISPATCH`。
随后对照 `board.adt`、`xnu-ios12`、`lk2nd` 与 `exp-26` 反汇编确认：Y35A
使用 `GICv2`（非 GICv3），`XNU` 物理定时器对应 PPI 3（INTID 19），而当前
`GicV2.h` 解析并启用虚拟定时器 PPI 4（INTID 20）。

按阶段要求，`exp-27` 先不改驱动语义，已编写只观测探针补丁 order 32
`patches/xnu/native-y35a-armcpu-exp27-irq-probe-v1.patch`（`dce8c9db…`），
覆盖槽位 `0xA0..0xB9`，同时在 `enableGic()` 与 `lck_mtx_sleep_deadline()`
实测 GICv2 寄存器、`DAIF`、`CNTP_CVAL_EL0`/`CNTPCT_EL0` 与 live
`ISPENDR0`/`GICC_HPPIR`。

## 下一动作

提交推送 `exp-27` 源码变更至 `codex/unixnu-ci-package-v2` 并执行 GitHub
Actions native/package 构建；完成后核对反汇编与 hash 闭包再生成 BOUND 计划。

## 仍然有效的环境规则

- Xcode 固定在 `/Applications/Xcode.app`（13 GiB，内置盘），禁止迁移、软链到
  外盘，也禁止把模拟器、SDK 或任何本地编译依赖搬到外盘。
- 内盘只做本机工作树和临时件；产物一生成就放
  `/Volumes/Mobile/UniXNU-build/artifacts/`。
- 本机编译结果不能替代 GitHub Actions 的正式证据。
