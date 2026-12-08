# UniXNU 实时目标

更新时间：2026-12-08T11:28:00+08:00。唯一目标仍是让 iOS 12.4.1 在 vivo
Y35A 真机启动并可交互。D1、D2、D3 均 NOT_MET。

## 当前阶段：exp-27 RUN-PLAN 已 BOUND，准备提交推送并执行单次 RAM 启动

`exp-27` 修正提交 `c77051a3453f05b0cb532c2c0e90ba672f98911b` 已全部通过 CI
构建、打包、静态门禁、`LINKED-GATE` 反汇编与 `PACKAGE-GATE` 核验：

- push 校验（`c77051a`）：`Y35A CI RAM-boot package`（`47975664500`）、
  `UniXNU validation`（`47975664562`）、`R208 TF validation`（`47975664468`）均
  `success`。
- `UniXNU native build`（`47975703174`）：`success`；`unixnu-kernel-47975703174`
  id `16130097738`，`kernel/mach.development.t7001.unstripped` `12,903,728` B，
  SHA-256 `ac070b22c2df2616883103fcbe52c5dcaa7ea89cc7174148ab8536d968a08b9e`。
- `LINKED-GATE`：槽 `0xA0..0xB9` 在预期拥有者函数中各出现 1 次，`0xBA..0xBF`
  为 0 次，`_lck_mtx_sleep_deadline` 包含独立 `mrs DAIF`、`mrs CNTP_CVAL_EL0`、
  `isb` 与 `mrs CNTPCT_EL0` 及 `_armcpu_y35a_read_gicd`/`_armcpu_y35a_read_gicc`
  调用，且负对照脚本确认拒绝旧版 `2fb7f26` 与乱序写槽。
- `Y35A CI RAM-boot package`（`47977353978`）：`success`；`y35a-ramboot-47977353978`
  id `16131306312`，解包至 `/Volumes/Mobile/UniXNU-build/artifacts/47977353978/`，
  `SHA256SUMS` 29/29 `OK`。`boot3.img` `56,137,728` B SHA-256
  `259d915e3e6e777a2799d8fb0ea5e0ca6a067449de6a85d127c4484e6da3cd1d`，
  `KERNEL_PREFIX=ac070b22c2df2616` 与 `boot3.img` `Y35AXNU1@0xa68+8` 一致。

已生成 `evidence/gates/2026-12-08T0326Z-exp27/GATES.md`、
`evidence/device-runs/Y35A-EXP-20261208-27/{exp27-binding.json,exp27_boot.py,exp27_capture.py,exp27_analyze.py}`
与 `evidence/run-plans/Y35A-EXP-20261208-27-run-plan.md`（`Status: BOUND`），
授权在提交并推送至 `origin/codex/unixnu-ci-package-v2` 后执行唯一一次 RAM-only
`G0+download+boot` 与独立抓取；`exp-27` 为纯观测实验，不改驱动语义，获得实测证据后进入
`exp-28` 修复。

## 前序实验摘要（exp-24 .. exp-26）

- `exp-24`（`bd535d06`）：`T0`，整机启动期间 `0x86=0`（`rtclock_intr()` 从未执行），
  `0x80`/`0x81` 落值，`0x8A=-1`（`THREAD_WAITING`）。
- `exp-25`（`d4460983`）：`ROUTE_NOT_REACHED`，`0x90..0x95` 全 0。
- `exp-26`（`094b1c50`，候选页 `315223cc...`）：独立裁决 `GIC_INIT_OK_NO_IRQ_DISPATCH`
  （`PASS-WITH-CAVEATS`），初始化链 `0x96..0x9F` 全通过且 `CNTP_CTL_EL0=5`、
  `CNTP_TVAL_EL0=4294692004`，仍无 IRQ dispatch。离线参考排查定位 Y35A 走 GICv2
  （`gGicV2=1`）而 `GicV2.h` 启用 PPI 20（`CNTV`）而非 XNU 使用的 PPI 19（`CNTP`）。
