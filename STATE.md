# UniXNU Y35A 状态

更新时间：2026-12-07T12:45:00Z。`device_run_allowed=false`（exp-23 已用完，
exp-24 尚未绑定）；D1、D2、D3 均 `NOT_MET`。已上机二十三次，零持久写，
`.device.lock` 已释放。

## 环境事实（已实测）
- Xcode 在内置盘 `/Applications/Xcode.app`（`dev=16777220`，与
  `/System/Volumes/Data` 同设备，非符号链接），`xcode-select -p` 指向它，
  `DEVELOPER_DIR` 为空；所有 `/Volumes` 下无 `Xcode*.app`。本机不编译 XNU，
  build/link/package 只走 GitHub Actions；CI 产物下载即落
  `/Volumes/Mobile/UniXNU-build/artifacts/`。
- 内盘 Data 卷 854 GiB，已用 585 GiB，可用 252 GiB；工作树 94 MB。`disk0` 有
  107.4 GB GPT 未分配空洞（disk0s1 与 disk0s2 之间），非文件，回收需重写分区表，
  属破坏性操作，未经批准不动。

## 独立裁决
exp-14 INCONCLUSIVE。exp-15/16/17/18/19/20 PASS-WITH-CAVEATS；exp-20 关键更正：
`UNLOCKNOTIFY()` 与 `notify->remove()` 在 `waitForMatchingService()` 返回之前。

## 当前启动状态
exp-23 单次上机完成：`0x7B` 落，`0x7C..0x7F` 全空（S2）；`0x74..0x76` 落，
`0x77..0x7A` 空；`0x71`/`0x73` 落，`0x72` 空，`0x6D` 空。候选页 `9b5b12d7…`，
kernel 前缀 `541582714d13ffe6`，boot 到重新枚举约 33 s。

判读：页面只证明代码到达 `IORecursiveLockSleepDeadline()` 内、调用
`lck_mtx_sleep_deadline()` 前的 `0x7B` store。不能证明该调用已发生或一定未返回；
未观测窗口是 `0x7B` store 到调用之间、`thread_block()` 返回到 `0x7F` store 之间。
排除这两段内的异常或复位之前，停点也可能在窗口内。exp-23 的 BOUND 计划在 boot 前
以 `8c70635` 提交并推送。exp-21/exp-22 更正见 LOG 的 `SUPERSEDES` 条目。

## 下一动作
exp-24 order 29 `native-y35a-timer-wait-probe-v1.patch`（`8058fa29…`）已入链并推送：
`lck_mtx_sleep_deadline` 内 `0x80/0x81/0x82` 标记、`0x88..0x8F` 值槽、`rtclock_intr`
入口 `0x86` tick 计数（无守卫）。首版 CI run `47808428307` 因上下文锚点失败已修正；
正重新派 native CI，之后 package CI、BOUND RUN-PLAN、单次上机。

## 禁止
flash、erase、GPT、RPMB、eFuse、relock、adb 数据操作、第二次 boot、
`oem debug readq >= 0xa0000000`、覆盖备份/LKG/账本。
