# UniXNU Y35A 状态

更新时间：2026-12-08T12:35:00+08:00。`device_run_allowed=false`；已上机
二十八次（`Y35A-EXP-20261208-28` 已完成捕获、解码、锁释放与独立裁决），
零持久写。D1、D2、D3 均 `NOT_MET`。

## 环境事实（已实测）

- 一切编译、单测、源码应用与静态检查均在 GitHub Actions 执行；本机仅存放
  工作树与 `/Volumes/Mobile/UniXNU-build/artifacts/` 产物。
- 连接设备 `efff9d92` 处于 `fastboot`（`lk2nd-msm8916`），`.device.lock`
  已清除。

## exp-28 裁决（`PASS-WITH-CAVEATS`，`47d9f505`）

- GICv2 物理定时器 PPI 19 链路已贯通：`0xA1=19`、`0xA7=0x80001`、
  `0xAD=0xffffff7f`、`0xAB=43`（`dispatch`）、`0x90=43`（`interrupt`）、
  `0x92=43`（INTID 19 命中）、`0x86=43`（`rtclock_intr`）。
- 调度推进至 `NativeSdcc::start`，完成 `card.resume`/`gptCheck`/`readSectors(0, 512)`
  后于 `SHA256_Init+0x24`（`_g_crypto_funcs == NULL`，`far=0x30`）触发
  `Kernel data abort`（`H5 LATER_PANIC`）。
- 附带说明：XNU 原生 `KNUF` paniclog 覆写 `0x100` 使绑定 `exp28_analyze.py`
  退出码为 `1`（`magic mismatch`）；`0xF000`、`0x10000`（`4a36da46c57d8060`）
  与保留槽 `0` 均经独立核验。

## 下一动作

1. 提交并推送 `exp-28` 结果、`SHA256SUMS`、裁决与 `LEARN`。
2. 基于已编译内核符号 `_ccsha256_di`/`_ccdigest_*` 与 `_g_crypto_funcs` 缺失机制
   设计 `exp-29`（`REFERENCE` -> `DESIGN` -> CI 构建与门禁）。

## 禁止
flash、erase、GPT、RPMB、eFuse、relock、adb 数据操作、第二次 boot、
`oem debug readq >= 0xa0000000`、覆盖备份/LKG/账本。
