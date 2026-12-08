# UniXNU 实时目标

更新时间：2026-12-08T12:35:00+08:00。唯一目标仍是让 iOS 12.4.1 在 vivo
Y35A 真机启动并可交互。D1、D2、D3 均 NOT_MET。

## 当前阶段：exp-28 已独立裁决 `PASS-WITH-CAVEATS`，准备进入 exp-29

`exp-28`（`ac3bd64` / `d02a157`，`boot OKAY` `2026-12-08T04:24:36Z`，
`candidate-page.bin` SHA-256 `14f10bf089a22a041ea090cba63fe7b507543049656a2cc62362284c028e9fcf`）
已由独立只读子代理 `47d9f505` 裁决为 `PASS-WITH-CAVEATS`（`H5 LATER_PANIC`）：

1. 定时器与 GICv2 验证：`0xA1=19`、`0xA7=0x80001`（PPI 19 使能）、
   `0xAD=0xffffff7f`（PPI 19 电平触发）、`0xAB=43`、`0x90=43`、`0x92=43`、
   `0x86=43`（`rtclock_intr()` 触发 43 次），彻底消除此前持续多轮的定时器静默卡死。
2. 新推进崩溃点（`KNUF` paniclog at `0x0000`，`mach_absolute_time=0xe8a94ef0e`，
   `kernel_task` 已运行 30 个线程）：`_IOConfigThread::main` 匹配并启动
   `NativeSdcc::start`，成功完成 `card.resume`、`card.gptCheck` 与 `readSectors(0, 512)`
   后于 `NativeSdcc.cpp:197` 调用 `SHA256_Init(&hash)` 时因 `_g_crypto_funcs == NULL`
   （`x8=0`, `far=0x30`, `pc=0xfffffff00761169c` `_SHA256_Init+0x24`）发生内核数据中止。
3. 附带说明（已记录于 `LESSONS.md`）：XNU 原生 `KNUF` paniclog 覆写 `0x100`
   处的 `Y35ACIN2`，导致冻结的 `exp28_analyze.py` 退出码为 `1`（`magic mismatch`）；
   `0x0F000`（`Y35ATL06`）、`0x10000`（`Y35AXNU2` + `4a36da46c57d8060`）与全部
   保留槽均为有效原始证据，且 `exp28-analyze.txt` 已通过 `2>&1` 补全 `stderr` 与退出码。

推送 `exp-28` 证据闭环后，立即围绕 `_g_crypto_funcs == NULL` / 内置
`ccsha256_di` + `ccdigest_*` 开展 `exp-29` `REFERENCE` 与 `DESIGN`。

## 前序实验摘要（exp-24 .. exp-27）

- `exp-24`（`bd535d06`）：`T0`，整机启动期间 `0x86=0`。
- `exp-25`（`d4460983`）：`ROUTE_NOT_REACHED`，`0x90..0x95` 全 0。
- `exp-26`（`094b1c50`）：`GIC_INIT_OK_NO_IRQ_DISPATCH`（`PASS-WITH-CAVEATS`）。
- `exp-27`（`ac070b22`）：`CONFIRMED_PPI19_MASKED`（`PASS-WITH-CAVEATS`），证实
  `CNTP` PPI 19 已挂起在 `GICD_ISPENDR0=0x80000` 并被 `GICD_ISENABLER0` 位 19
  屏蔽且保持边沿触发。
