# UniXNU 实时目标

更新时间：2026-12-07T08:26:03Z。唯一目标仍是让 iOS 12.4.1 在 vivo Y35A
真机启动并可交互。D1、D2、D3 均 NOT_MET。

## 当前阶段：exp-23 已上机，S2 没有返回证据

exp-23 单次上机完成。绑定 native `47771329378`、package `47773891891`，head
`e150207`；BOUND 计划在 boot 前以 `8c70635` 提交并推送。`boot3.img`
`4d9662f6`、`kernel.macho` `54158271`、29 补丁，末位
`native-y35a-iolock-sleep-return-probe-v1.patch` `0fa886ca`。

槽位：`0x7B` 落；`0x7C`、`0x7D`、`0x7E`、`0x7F` 全空。按判读表是 S2。
`0x74..0x76` 继续落，`0x77..0x7A` 继续空；`0x71`/`0x73` 落，`0x72` 空，
`0x6D` 空。候选页 `9b5b12d7`。整页无 `panic(`、无 `Kernel data abort`。
boot 到重新枚举约 33 s。

结论：页面证明代码到达 `IORecursiveLockSleepDeadline()` 内、调用
`lck_mtx_sleep_deadline()` 之前的 `0x7B` store，且没有返回证据。页面本身
不能证明 `lck_mtx_sleep_deadline()` 已被调用或一定未返回；未观测窗口是
`0x7B` store 到调用之间，以及 `thread_block()` 返回到 `0x7F` store 之间。
`0x7F` 空只说明没有到达重新加锁路径的证据。只有在排除这两段内的异常或
复位后，才能判定调用未返回，并把停点收窄到 `lck_mtx_sleep_deadline()` 内部
的 `assert_wait_deadline`、`lck_mtx_unlock` 或 `thread_block()`。在排除之前，
停点也可能是上述窗口内的异常或复位。届时 exp-22 的“卡在
`SLEEPNOTIFYTO` 内部”才可升级为页面直读。

## 下一步：切 `lck_mtx_sleep_deadline` 内部

在 `assert_wait_deadline` 前后、`lck_mtx_unlock` 前后加新槽，并在同一 boot
内记录 `mach_absolute_time()` 与 `assert_wait_deadline` 入参，区分时间基
冻结、deadline 计算错误和定时器中断不投递。先离线设计、CI 构建、独立审查，
再单次上机。设备命令仍然只在已提交 RUN-PLAN、G0 PASS 和 `.device.lock`
存在时执行。

## 禁止
flash、erase、GPT、RPMB、eFuse、relock、adb 数据操作、第二次 boot、
`oem debug readq >= 0xa0000000`、删除或覆盖备份/LKG/账本。
