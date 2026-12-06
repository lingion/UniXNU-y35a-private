# UniXNU Y35A 状态

更新时间：2026-12-06T14:35:00Z。`device_run_allowed=false`；D1、D2、D3 均
`NOT_MET`。已上机十二次，全部 RAM-only，零持久写，没有 `.device.lock`。

## 独立裁决

exp-11 总体 FAIL，口径是运行纪律；六条字节判据 6/6 PASS。该违规则已按用户
本轮授权作限定豁免，范围只覆盖那一次越线 readq，不覆盖未来任何高地址读取或
持久写。exp-12 的裁决仍在进行，账本只记录了原始事实。

## 当前启动状态

exp-12 是零功能变量的观察跑。镜像 `boot3.img` `a0a6ac62`，内核
`be24c401`，native run `47655869344`，package run `47658657055`。一次
RAM-only boot，18.6 秒后回到 fastboot。

新增观察槽的结果：`0x27`=`0x27`（`early_boot_complete = TRUE` 之后）、
`0x28`=`0x28`（`spllo()` 返回）、`0x29`=`0x29`
（`vm_shared_region_init()` 返回）全部落值；`0x2A` 到 `0x3F` 全为 0。
`0x2A` 的语义是 `vm_commpage_init()` 返回。

## 卡点

挂起位置从“`0x16` 到 `bsd_init` 之间十几个阶段”缩小到一个阶段：
`vm_commpage_init()` 进入了但没有返回。下一步是在
`commpage_populate()` 内部继续插桩，把范围压到具体子调用。
exp-11 的 `0x16`、`0x17`、`0x23`、`0x24` 四个旧观察槽本轮全部保持原值，
说明新镜像没有破坏已经到达的路径。

## HACK 与未证明事项

`read_random()` 仍在没有 provider 时走 `read_frandom()`，HACK 未变。
本轮没有 launchd、SpringBoard、触摸或用户态证据。两个捕获页都没有 `KNUF`，
这只说明本次窗口没有提交 embedded panic，不能证明全局没有 panic。
