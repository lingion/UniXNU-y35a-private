# UniXNU Y35A 状态

更新时间：2026-12-08T00:35:00+08:00。`device_run_allowed=false`；exp-24 已
完成一次授权 `G0+download+boot` 并释放 `.device.lock`。D1、D2、D3 均
`NOT_MET`。已上机二十四次，零持久写。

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

exp-24 候选页 `e57dc198…`，kernel 前缀 `bd535d06165e8d72`。`0x86=0`，判定
`T0`：整机启动期间 `rtclock_intr()` 从未执行。`0x80` 与 `0x81` 落，`0x8A=-1`
（`THREAD_WAITING`），`0x82` 与 `0x7F` 空；线程已进入等待路径并永久睡眠，
唤醒依赖的通用定时器中断未到达二级处理。exp-23 的 S2 停点由本页收窄。

## 下一动作

exp-25 只做离线设计和 CI 构建：修复 `mrs` 寄存器探针，并在 ArmCpu/GIC 路径
加最小观测，区分物理 PPI 30、虚拟 PPI 20 与驱动硬编码 INTID 27。补丁、
manifest、provenance、BOUND run plan 必须先提交推送，再走 native/package CI；
CI 通过并绑定后才能生成新的 `device_run_allowed=true`。

## 禁止

flash、erase、GPT、RPMB、eFuse、relock、adb 数据操作、第二次 boot、
`oem debug readq >= 0xa0000000`、覆盖备份/LKG/账本。
