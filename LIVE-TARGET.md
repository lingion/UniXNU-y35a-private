# UniXNU 实时目标

更新时间：2026-12-08T20:30:00+08:00。唯一目标仍是让 iOS 12.4.1 在 vivo
Y35A 真机启动并可交互。D1、D2、D3 均 NOT_MET。

## 当前阶段：exp-29 已裁决 `PASS-WITH-CAVEATS`，推进 exp-30 根挂载设计

`exp-29`（`27132c2`，内核 `b255bce64ed01fefba76933afc9e26fb5d706ccc8086219ae4ab83b87f538b40`）已完成一次 RAM-only 启动与捕获（`ba90a52316fa3131a98f9ff30e332b032d299668e7d9105e2f9e2b3c3a87c38c`，`.device.lock` 已移除，`device_run_allowed=false`），并由独立只读子代理 `ba9e1152` 裁决为 `PASS-WITH-CAVEATS`：
- 内置 `SHA256_Init` 摘要回退生效（`0xBA=1`、`0xBB=0` 仅静态验证），完全消除
  `exp-28` 在 `_SHA256_Init+0x24` 的空 `_g_crypto_funcs` 数据中止；无 panic 证据。
- `0x88` 进入等待后约 `1.001 s` 内触发 `50,014` 次 `rtclock_intr`（`0x8E=211907865694`，
  `19.2 MHz` 基准下超出截止线 `1.002 ms`），`waitForMatchingService` 正常返回
  （`0x82=0x82`、`0x77..0x7A`）；此后约 `32 s` 至 `35.6s` fastboot 重枚举无新增
  `0x88` 或 `0x8E` 写入。
- `IOFindBSDRoot` 找到 `md0`（`0x6E`/`0x6F`），`setconf()` 首次返回（`0x66=0x66`、
  `0x38=0x38`），随后 `vfs_mountroot()` 返回 `0x68=0xef000013`（`errno=19=ENODEV`）。

核验下一步瓶颈：`48054339527` 的 `ramdisk-hfs.raw`（`42,991,616` B）为 HFSX
（区分大小写 HFS+，`0x400` 处 `HX`），而 `kernel.macho` 的 `__PRELINK_*` 段大小为 `0`，
`_vfstbllist` 仅含 `nfs`、`devfs`、`routefs`（`vfc_mountroot=0`），没有 HFS 或 APFS
根文件系统 `vfc_mountroot`。当前正在刷新 `SHA256SUMS` 并推送 `exp-29` 闭环，同步完成
`exp-30` 的 prelink / HFS / APFS / TF root 路径研究与设计。

## 前序实验摘要（exp-24 .. exp-28）

- `exp-24`（`bd535d06`）：`T0`，整机启动期间 `0x86=0`。
- `exp-25`（`d4460983`）：`ROUTE_NOT_REACHED`，`0x90..0x95` 全 0。
- `exp-26`（`094b1c50`）：`GIC_INIT_OK_NO_IRQ_DISPATCH`（`PASS-WITH-CAVEATS`）。
- `exp-27`（`ac070b22`）：`CONFIRMED_PPI19_MASKED`（`PASS-WITH-CAVEATS`）。
- `exp-28`（`4a36da46`）：`H5 LATER_PANIC`（`PASS-WITH-CAVEATS`），证实 PPI 19 触发
  `rtclock_intr=43`，并暴露 `NativeSdcc::start` 读扇区 0 后的 `SHA256_Init` 空表崩溃。
