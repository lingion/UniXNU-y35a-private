# UniXNU Y35A 状态

更新时间：2026-12-07T02:14:00Z。`device_run_allowed=false`（exp-21 已用完）；
D1、D2、D3 均 `NOT_MET`。已上机二十一次，零持久写，`.device.lock` 已释放。

## 环境事实（已实测）
- Xcode 在内置盘 `/Applications/Xcode.app`（13 GiB，`dev=16777220`，与
  `/System/Volumes/Data` 同设备），`xcode-select -p` 指向它，`DEVELOPER_DIR`
  为空；`/Volumes/Mobile` 下无 `Xcode*.app`。本机不编译 XNU，
  build/link/package 只走 GitHub Actions；产物下载即落
  `/Volumes/Mobile/UniXNU-build/artifacts/`。
- 内盘 Data 卷 854 GiB，已用 581 GiB，可用 257 GiB。本项目工作树 94 MB。

## 独立裁决
exp-14 INCONCLUSIVE。exp-15/16/17/18/19 PASS-WITH-CAVEATS。
exp-20 独立裁决 PASS-WITH-CAVEATS，关键更正：`UNLOCKNOTIFY()` 与
`notify->remove()` 在 `waitForMatchingService()` 返回之前、函数内部。

## 当前启动状态
exp-21 单次上机完成：`0x73` 落、`0x71` 落、`0x72` 空、`0x6D` 空，
`0x6E/0x6F/0x70` 与 `0x66/0x67/0x68` 全空，整页无 panic 文本。
候选页 `f2973839…`，kernel 前缀 `89e4f2622d315dce`，boot 后约 35.3 s 设备
重新枚举。

判读：`waitForMatchingService()` 在 1 秒上限下仍未返回，停点在该函数返回
之前的内部（锁、遍历、通知注册、睡眠未唤醒，或 `notify->remove()`/`wait()`），
或在返回前被看门狗复位。exp-20 的“1 秒后卡在 release/IOLog”分支被排除。

## 下一动作
exp-22 设计：在 `IOService::waitForMatchingService()` 内部插桩，用只在
`XNU_Y35A_A53` 目标构建生效的开关，把 `LOCKWRITENOTIFY()`、
`copyExistingServices()`、`setNotification()`、`SLEEPNOTIFYTO()` 和
`notify->remove()` 逐点切开；先离线设计、构建、审查，再单次上机。

## 禁止
flash、erase、GPT、RPMB、eFuse、relock、adb 数据操作、第二次 boot、
`oem debug readq >= 0xa0000000`、删除或覆盖备份/LKG/账本。
