# UniXNU Y35A 状态

更新时间：2026-12-08T20:30:00+08:00。`device_run_allowed=false`；已上机
二十九次（`Y35A-EXP-20261208-29` 已独立裁决为 `PASS-WITH-CAVEATS`），零持久写，
`.device.lock` 不存在。D1、D2、D3 均 `NOT_MET`。

## 环境事实（已实测）

- 一切编译、单测、源码应用与静态检查均在 GitHub Actions 执行；本机仅存放
  工作树与 `/Volumes/Mobile/UniXNU-build/artifacts/` 产物。
- 连接设备 `efff9d92` 处于 `fastboot`（`lk2nd-msm8916`），`device_run_allowed=false`。

## exp-29 裁决完成（`PASS-WITH-CAVEATS`，`ba9e1152`）

- 捕获页 `ba90a523...`（前缀 `b255bce64ed01fef`）证实在无 panic 下通过
  `SHA256_Init` 内置回退（`0xBA=1`、`0xBB=0`）、`IOFindBSDRoot` `md0`
  （`0x6E`/`0x6F`）与 `setconf()` 返回（`0x66`/`0x38`），随后
  `vfs_mountroot()` 返回 `ENODEV (19)`（`0x68=0xef000013`）。
- 时间戳边界校验（`19.2 MHz`）：`50,014` 次 `rtclock_intr` 均发生在等待后
  约 `1.001 s` 内（`0x8E=211907865694`），此后至 `35.6s` 重枚举无新 `0x88`/`0x8E`。
- 根因实测：`ramdisk-hfs.raw` 为 HFSX（`0x400` 处 `HX`），而 `boot3.img` 打包的
  `kernel.macho` `__PRELINK_*` 大小为 `0`，`_vfstbllist` 仅含 `nfs`/`devfs`/`routefs`，
  缺少 HFS/APFS `vfc_mountroot`。

## 下一动作

1. 刷新 `exp-29` `SHA256SUMS`、记录 `ADJUDICATION` / `LEARN` 并提交推送闭环。
2. 完成 `exp-30` `REFERENCE` 与 `DESIGN`（接入 HFS/APFS/TF 根挂载能力以跨越 `ENODEV=19`）。

## 禁止

flash、erase、GPT、RPMB、eFuse、relock、adb 数据操作、`device_run_allowed=false`
期间任何上机、`oem debug readq >= 0xa0000000`、覆盖备份/LKG/账本。
