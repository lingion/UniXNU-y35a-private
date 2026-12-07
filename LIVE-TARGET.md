# UniXNU 实时目标

更新时间：2026-12-07T15:58:00Z。唯一目标仍是让 iOS 12.4.1 在 vivo Y35A
真机启动并可交互。D1、D2、D3 均 NOT_MET。

## 当前阶段：exp-24 已 BOUND，正在单次上机

exp-24 绑定 native run `47828253307`（artifact id `16063054193`，digest
`sha256:3ffed0ab…`）与 package run `47830306968`（artifact id `16064409987`），
两者 head 均为 `d9474215bf3b3b226e0efc60c7f060c3200287cc`，conclusion
`success`。zip SHA-256 `c9f7db9e…` 与 CI digest 逐字节一致，解包 29/29 `OK`。
`boot3.img` 56,111,104 B `d0f9d2d622739edd…`，`kernel.macho` 12,876,224 B
`bd535d06165e8d72…`，`KERNEL_PREFIX=bd535d06165e8d72`，内核逐字节内嵌于
`boot3.img+0xe270`。30 补丁链末位 order 29 `8058fa29…`，三处 provenance SHA
实测一致。BOUND 计划在 boot 之前提交并推送。

## 上一轮：exp-23 已上机，S2 没有返回证据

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

## 判读规则（exp-24，运行前固定，不允许事后改）

order 29 `native-y35a-timer-wait-probe-v1.patch`（SHA-256 `8058fa29…`）加 12 个
槽：标记槽 `0x80` 进入 `lck_mtx_sleep_deadline`、`0x81`
`assert_wait_deadline` 返回、`0x82` 解锁/睡眠分支之后；值槽 `0x88` 入口
`mach_absolute_time`、`0x89` deadline、`0x8A` assert 返回值、`0x8B/0x8C/0x8D`
CNTP_CTL/CNTV_CTL/CNTP_TVAL、`0x8F` arming 前 CNTP_CTL；`0x86` 是
`rtclock_intr` 无条件 tick 计数，`0x8E` 是最近一次 tick 的时间戳。

`0x83/0x84/0x85/0x87` 保留，必须为空。裁决优先级与
`exp24_analyze.py` 的 `verdict_class()` 完全同序：T0 `0x86==0` → 定时器中断
整机从未执行，下一步打 ArmCpu `interrupt()` 与 GIC 路由；T4 `0x86>0` 且
`0x80` 空 → 先用 `0x10008==bd535d06165e8d72` 排除镜像不符，相符则守卫生命周期
有问题、本轮作废；T5 `0x8E<=0x88` → 所有 tick 早于本次等待入口，指向使能或路由；
T1 `0x8E>0x88` 且 `0x81` 空 → 中断到了 `rtclock_intr` 但没唤醒本线程，查
timer_call 队列投递；T2 `0x81` 落而 `0x7F` 空 → 查 `thread_block` 与调度器；
T3 全落 → exp-23 的 S2 需重审；T6 `0x88` 或 `0x8E` 为 0 → 页内自相矛盾作废重跑。

## 禁止
flash、erase、GPT、RPMB、eFuse、relock、adb 数据操作、第二次 boot、
`oem debug readq >= 0xa0000000`、删除或覆盖备份/LKG/账本。
