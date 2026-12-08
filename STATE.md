# UniXNU Y35A 状态

更新时间：2026-12-08T12:44:00+08:00。`device_run_allowed=false`；已上机
二十八次（`exp-28` 已独立裁决 `PASS-WITH-CAVEATS`），零持久写，`.device.lock`
未持有。D1、D2、D3 均 `NOT_MET`。

## 环境事实（已实测）

- 一切编译、单测、源码应用与静态检查均在 GitHub Actions 执行；本机仅存放
  工作树与 `/Volumes/Mobile/UniXNU-build/artifacts/` 产物。
- 连接设备 `efff9d92` 处于 `fastboot`（`lk2nd-msm8916`）。

## exp-29 当前阶段（`SOURCE` -> CI 构建）

- 新增 order 34 补丁 `patches/xnu/native-y35a-corecrypto-digest-fallback-v1.patch`
  （`4ee48876...`），固定至 `provenance`（`86f1dd9d...`）与 `manifest`（`ef172aa0...`）：
  - 在 `libkern/crypto/corecrypto_sha2.c` 与 `corecrypto_sha1.c` 中，当
    `g_crypto_funcs == NULL` 时回退至内核已编译的 `ccsha256_di()` /
    `ccsha1_eay_di` 与 `ccdigest_init`/`update`/`final`，并在槽 `0xBA` /
    `0xBB` 记录真实回退命中次数；若外部 provider 注册仍优先走 `g_crypto_funcs`。

## 下一动作

1. 提交并推送 order 34 至 `codex/unixnu-ci-package-v2` 并确认 push 验证全绿。
2. 触发 `unixnu-native-build` 与 `y35a-ci-package`，完成 `LINKED-GATE`
   反汇编（核查 `SHA256_*`、`SHA1*` 与槽 `0xBA..0xBB` 及 `0xBC..0xBF` 保留 0）
   和 `PACKAGE-GATE`。
3. 构建并验证支持 `KNUF` panic 页与 `PROBE-GATE` 负对照的 `exp29_analyze.py`，
   生成 `BOUND` 计划后再上机一次验证后续推进。

## 禁止
flash、erase、GPT、RPMB、eFuse、relock、adb 数据操作、第二次 boot、
`oem debug readq >= 0xa0000000`、覆盖备份/LKG/账本。
