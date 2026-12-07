# UniXNU Y35A 状态

更新时间：2026-12-07T04:20:00Z。`device_run_allowed=false`（exp-22 已用完）；
D1、D2、D3 均 `NOT_MET`。已上机二十二次，零持久写，`.device.lock` 已释放。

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
exp-22 单次上机完成：`0x74`、`0x75`、`0x76` 落，`0x77..0x7A` 全空；
`0x71`/`0x73` 落，`0x72` 空，`0x6D` 空。候选页 `872c097e…`，kernel 前缀
`5a38a38898c8b11c`，boot 到重新枚举约 34 s。

判读（R4）：通知锁已获得，`copyExistingServices()` 已返回空，
`setNotification()` 已返回，存储序列停在 `0x77` 之前。页面单独只到 R4
两义；“返回非空且停在 `SLEEPNOTIFYTO`（`lck_mtx_sleep_deadline`）”是
页面加反汇编的联合推断，依据是 `_IORecursiveLockUnlock` 在正常路径只递减
并尾调 `lck_mtx_unlock`，没有睡眠路径（另有线程校验和 cold.1 panic 分支）。
exp-22 独立裁决 PASS-WITH-CAVEATS；exp-21/exp-22 的文字更正见 LOG 的
`SUPERSEDES` 条目。exp-22 boot 时已提交 run plan 仍是 DESIGN-ONLY，
BOUND 版本晚约 13.5 分钟提交，记为程序门禁违规。

## 下一动作
exp-23 应验证“定时唤醒是否工作”：在 `IORecursiveLockSleepDeadline` 前后加
槽位，并在同一 boot 内用 `mach_absolute_time()` 忙等对照，区分时间基冻结、
deadline 计算错误与定时器中断不投递。先离线设计，再单次上机。

## 禁止
flash、erase、GPT、RPMB、eFuse、relock、adb 数据操作、第二次 boot、
`oem debug readq >= 0xa0000000`、删除或覆盖备份/LKG/账本。
