# UniXNU Y35A 状态

更新时间：2026-12-08T04:05:00+08:00。`device_run_allowed=false`；exp-26 已
完成一次授权 `G0+download+boot` 并释放 `.device.lock`。D1、D2、D3 均
`NOT_MET`。已上机二十六次，零持久写。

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

exp-14 INCONCLUSIVE。exp-15/16/17/18/19/20/25/26 PASS-WITH-CAVEATS。
exp-26 独立裁决确认初始化链完整，主 verdict
`GIC_INIT_OK_NO_IRQ_DISPATCH`；已采纳 analyzer 哈希和提交关系更正。

## 当前启动状态

exp-26 候选页 `315223cc…`，kernel 前缀 `094b1c5005395eb9`。初始化槽证明
ArmCpu start 成功、GIC 准备成功、IOCPU start 返回 true、enableGic 进入。
`0x90=0` 与 `0x86=0` 证明无 IRQ dispatch，`rtclock_intr()` 未执行；CNTP
enabled 且 TVAL 非零，CNTV disabled。页面无 panic。

## 下一动作

exp-27 离线设计 `enableGic()` 后置中断区分探针：GIC timer enable、CPU
interface、PPI target/priority/group、PSTATE mask、CNTP_CVAL 和 pending
状态。先不改驱动语义；新槽优先使用 `0xA0` 以后。补丁、manifest、
provenance、BOUND run plan 必须先提交推送，再走 native/package CI；CI 通过
并绑定后才能生成新的 `device_run_allowed=true`。
## 禁止
flash、erase、GPT、RPMB、eFuse、relock、adb 数据操作、第二次 boot、
`oem debug readq >= 0xa0000000`、覆盖备份/LKG/账本。
