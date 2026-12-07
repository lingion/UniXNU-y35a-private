# UniXNU Y35A 状态

更新时间：2026-12-07T10:55:00Z。`device_run_allowed=false`（exp-23 已用完，
exp-24 尚未绑定）；D1、D2、D3 均 `NOT_MET`。已上机二十三次，零持久写，
`.device.lock` 已释放。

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
exp-23 单次上机完成：`0x7B` 落，`0x7C..0x7F` 全空（S2）；`0x74..0x76` 落，
`0x77..0x7A` 空；`0x71`/`0x73` 落，`0x72` 空，`0x6D` 空。候选页
`9b5b12d7…`，kernel 前缀 `541582714d13ffe6`，boot 到重新枚举约 33 s。

判读：页面证明代码到达 `IORecursiveLockSleepDeadline()` 内、调用
`lck_mtx_sleep_deadline()` 前的 `0x7B` store，且没有返回证据。页面本身
不能证明 `lck_mtx_sleep_deadline()` 已调用或一定未返回；未观测窗口是
`0x7B` store 到调用之间，以及 `thread_block()` 返回到 `0x7F` store 之间。
`0x7F` 位于 `thread_block()` 返回之后、重新加锁分支之前，为空只说明没有
到达重新加锁路径的证据。只有在排除上述两段内的异常或复位后，才能判定
调用未返回，并把停点收窄到 `lck_mtx_sleep_deadline()` 内部的
`assert_wait_deadline`/`lck_mtx_unlock`/`thread_block()`。在排除之前，停点
也可能是上述窗口内的异常或复位。届时 exp-22 的“停在 `SLEEPNOTIFYTO`
内部”才可升级为页面直读。exp-23 的 BOUND 计划在 boot 前以 `8c70635` 提交
并推送，未重演 exp-22 的程序门禁违规。exp-21/exp-22 的文字更正见 LOG 的
`SUPERSEDES` 条目。

## 下一动作
exp-24 已把 order 29 `native-y35a-timer-wait-probe-v1.patch`
（SHA-256 `d12ebcd6…`）加入 fallback-v3 patch 链：`lck_mtx_sleep_deadline`
内 `0x80/0x81/0x82` 标记与 `0x88..0x8F` 值槽（`mach_absolute_time`、
deadline、`assert_wait_deadline` 返回值、CNTP_CTL/CNTV_CTL/CNTP_TVAL），
`rtclock_intr` 入口 `0x86` tick 计数与 `0x8E` 时间戳（无线程守卫）。
下一步是 CI native 构建、独立审查、已提交 BOUND RUN-PLAN 后的单次上机。

## 禁止
flash、erase、GPT、RPMB、eFuse、relock、adb 数据操作、第二次 boot、
`oem debug readq >= 0xa0000000`、删除或覆盖备份/LKG/账本。
