# UniXNU 实时目标

更新时间：2026-12-08T12:44:00+08:00。唯一目标仍是让 iOS 12.4.1 在 vivo
Y35A 真机启动并可交互。D1、D2、D3 均 NOT_MET。

## 当前阶段：exp-29 内置核心摘要（SHA-256 / SHA-1）回退补丁进入 CI 构建

`exp-28`（`ac3bd64` / `d02a157` / `28a42a4`，独立裁决 `PASS-WITH-CAVEATS`）
证实 GICv2 物理定时器 PPI 19 已正常触发 `rtclock_intr=43`，并将系统推进至
`_IOConfigThread::main -> NativeSdcc::start` 成功读取 eMMC 扇区 0 后在
`SHA256_Init+0x24` 因 `_g_crypto_funcs == NULL` 崩溃。

经核查 XNU `osfmk/conf/files`、`libkern/crypto/corecrypto_sha{1,2}.c` 与实际链接
产物 `mach.development.t7001.unstripped`，内核已自带并链接 `_ccsha256_di`、
`_ccsha1_eay_di`、`_ccdigest_init`、`_ccdigest_update` 与 `_ccdigest_final_64be`；
而在单 Mach-O 启动阶段没有预链接 `com.apple.kec.corecrypto`，不仅
`NativeSdcc::start`，后续代码签名路径（`ubc_subr.c` 的 `cs_hash_sha256` /
`cs_hash_sha1`）与 `IOPlatformExpert.cpp` 均依赖这两个摘要封装。

为此编制 order 34 补丁
`patches/xnu/native-y35a-corecrypto-digest-fallback-v1.patch`（SHA-256
`4ee48876d3e24e968edcd318bb725585530e90f9ba3c2218b23cffc6f052a1d9`）并固定至
`ci/native-source-provenance.r208-fallback-v3.json`（`86f1dd9d...`）及
`ci/native-build-manifest.r208-fallback-v3.json`（`ef172aa0...`）：
- `libkern/crypto/corecrypto_sha2.c`: `g_crypto_funcs == NULL` 时启用真实内置
  `ccsha256_di()` + `ccdigest_{init,update,final}` 并在槽 `0xBA` 计数。
- `libkern/crypto/corecrypto_sha1.c`: `g_crypto_funcs == NULL` 时启用真实内置
  `&ccsha1_eay_di` + `ccdigest_{init,update,final}` 并在槽 `0xBB` 计数。
- 槽 `0xBC..0xBF` 继续保留为 `0`；若未来注册了 `corecrypto` kext 仍优先走
  `g_crypto_funcs`。

在 GitHub Actions 验证、`unixnu-native-build`、`y35a-ci-package`、
`LINKED-GATE`、`PACKAGE-GATE`、`PROBE-GATE`（含 `KNUF` 页与负对照）及
`BOUND` 计划推送前，保持 `device_run_allowed=false`。

## 前序实验摘要（exp-24 .. exp-27）

- `exp-24`（`bd535d06`）：`T0`，整机启动期间 `0x86=0`。
- `exp-25`（`d4460983`）：`ROUTE_NOT_REACHED`，`0x90..0x95` 全 0。
- `exp-26`（`094b1c50`）：`GIC_INIT_OK_NO_IRQ_DISPATCH`（`PASS-WITH-CAVEATS`）。
- `exp-27`（`ac070b22`）：`CONFIRMED_PPI19_MASKED`（`PASS-WITH-CAVEATS`），证实
  `CNTP` PPI 19 已挂起在 `GICD_ISPENDR0=0x80000` 并被 `GICD_ISENABLER0` 位 19
  屏蔽且保持边沿触发。
