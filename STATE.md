# UniXNU Y35A 状态

更新时间：2026-12-07T00:40:00Z。`device_run_allowed=false`；D1、D2、D3 均
`NOT_MET`。已上机十二次，全部 RAM-only，零持久写，没有 `.device.lock`。

## 环境事实（已实测，不再讨论）

- Xcode 在内置盘 `/Applications/Xcode.app`（13 GB，`dev=16777220`），
  `xcode-select -p` 指向它，`DEVELOPER_DIR` 为空；外盘无 `Xcode*.app`。
- 历史上确实在外盘编译过：`/Volumes/Mobile/r326-native-rebuild-20261120`
  provenance 记录外盘 `DEVELOPER_DIR` 与 `TMPDIR`，`obj/` 1.0 GB、整树
  3.8 GB；`r159-` 同形。外盘 Xcode 副本已删，脚本拒 `/Volumes` 构建根。
- 107.4 GB 是 GPT 未分配空洞（整 100 GiB 加 1 MiB），不是文件；回收需
  重写 GPT，破坏性，未执行、未授权。

## 独立裁决
exp-11 总体 FAIL（运行纪律），字节判据 6/6 PASS，越线 readq 仅一次性豁免。
exp-12 裁决 PASS-WITH-CAVEATS：`0x30` 因 `CONFIG_SCHED_SFI` 未编入，
是结构性空槽，不能用作卡死判据。

## 当前启动状态
exp-12 是零功能变量的观察跑。镜像 `boot3.img` `a0a6ac62`，内核
`be24c401`，native run `47655869344`，package run `47658657055`；一次
RAM-only boot，18.6 秒后回到 fastboot。

新增观察槽的结果：`0x27`=`0x27`（`early_boot_complete = TRUE` 之后）、
`0x28`=`0x28`（`spllo()` 返回）、`0x29`=`0x29`
（`vm_shared_region_init()` 返回）全部落值；`0x2A` 到 `0x3F` 全为 0。
`0x2A` 的语义是 `vm_commpage_init()` 返回。

## 卡点

挂起位置已从十几个阶段缩小到 `vm_commpage_init()` 进入了但没有返回。
下一步在 `commpage_populate()` 内部插桩（槽 `0x41` 起），压到具体子调用。

## HACK 与未证明事项

`read_random()` 仍在没有 provider 时走 `read_frandom()`，HACK 未变。
本轮没有 launchd、SpringBoard、触摸或用户态证据。两个捕获页都没有 `KNUF`，
这只说明本次窗口没有提交 embedded panic，不能证明全局没有 panic。
