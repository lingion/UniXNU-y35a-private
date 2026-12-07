# UniXNU Y35A 状态

更新时间：2026-12-08T02:28:00+08:00。`device_run_allowed=false`；exp-25 已
完成一次授权 `G0+download+boot` 并释放 `.device.lock`。D1、D2、D3 均
`NOT_MET`。已上机二十五次，零持久写。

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

exp-25 候选页 `ed3539e5…`，kernel 前缀 `d446098345e90111`。路由槽
`0x90..0x95` 全为 0，判定 `ROUTE_NOT_REACHED`：控制流未到
`ArmCpu::enableGic()` 的 `0x95` 点，`ArmCpu::interrupt()` 也未进入。页面无
panic。exp-24 槽继续显示等待入口落、`assert_wait_deadline()` 返回
`THREAD_WAITING`、`0x86=0`；两种故障相容但本轮不能进一步归因。

## 下一动作

exp-25 已上机并判 `ROUTE_NOT_REACHED`。exp-26 离线设计完整初始化链探针：
`start()`、`skipGic`、`prepareGic()`、`mapGic()`、分发器/重分配器初始化、
`IOCPU::start()` 和 `enableGic()`，并修复 `mrs` 寄存器探针。补丁、manifest、
provenance、BOUND run plan 必须先提交推送，再走 native/package CI；CI 通过并
绑定后才能生成新的 `device_run_allowed=true`。

## 禁止

flash、erase、GPT、RPMB、eFuse、relock、adb 数据操作、第二次 boot、
`oem debug readq >= 0xa0000000`、覆盖备份/LKG/账本。
