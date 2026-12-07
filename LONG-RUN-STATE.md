# LONG-RUN-STATE — UniXNU Y35A

面向恢复的派生摘要。权威细节在
`docs/coordination/claude-codex-sync/LOG.md`。更新时间：2026-12-07T16:00:00Z。

## 实验序列

| 实验 | 内核 | 结果 |
| --- | --- | --- |
| 01 | probe shim | 传输与新鲜度确认 |
| 02 | `fe2d8421` | 到达 `br x1` 到 `0xa02520a0` |
| 03 | `893211c1` | `0x859f0280` 读到 `0x0104`，冷启动阶段 4 已执行 |
| 04 | MMU witness | `0x0105..0x0108` 落值，fault recorder 静默 |
| 05 | arm_init ladder | 十二个阶梯标记和 `0x0680` 落值 |
| 06 | EL3 finding | `_monitor_call` 的 `smc #0x11` 把 CPU 停住 |
| 07 | EL3 guard | 槽 3 仍未出现；下一站 `panic("No sleep token buffer")` |
| 08 | `b216f505` | 槽 0..21 落值，停在 `PE_init_iokit`：`Invalid mutex` |
| 09 | `5e03eda9` | 槽 22 为 `0x16`，`Invalid mutex` 消失，停在 IOService 匹配 |
| 10 | `d2dbf42e` | 平台匹配已应答，停在 `read_random`，PRNG 互斥量为空 |
| 11 | `ae8a1242` | 六条判据通过；运行纪律总体 FAIL（越界 readq） |
| 12 | `be24c401` | `0x27..0x29` 落值，`0x2A` 空，卡点缩小到 `vm_commpage_init()` |
| 13 | `dea1132a` | 停在 `commpage_init_cpu_capabilities()` 的 `ml_get_max_cpus()` |
| 14 | `2c7fa850` | INCONCLUSIVE：v1 标记不可读 |
| 15 | `bcc27c26` | `0x41..0x4C`、`0x50`、`0x51` 全落值 |
| 16 | `f6371beb` | `0x52` 落、`0x53/0x54` 空；改在 `_aes_encrypt_key128+0x24` 中止 |
| 17 | `81e00247` | `0x55` 落、`0x56/0x57` 空；整页无 panic，约 35 s 复位 |
| 18 | `be4d3e0a` | 上界收窄到 `setconf()` 返回之前 |
| 19 | `76f5f465` | `0x65`/`0x6C` 落、`0x6D` 空；30 秒 gIOBSD 等待 |
| 20 | `f6b6243e` | 1 秒上限下 `0x71` 落、`0x6D` 仍空 |
| 21 | `89e4f262` | `0x73`/`0x71` 落、`0x72` 空；等待函数在 35 s 内未返回 |
| 22 | `5a38a388` | `0x74..0x76` 落、`0x77..0x7A` 空；停在 `0x77` 之前，34 s 后重新枚举 |
| 23 | `54158271` | S2：`0x7B` 落、`0x7C..0x7F` 空，没有返回证据；33 s 后重新枚举 |
| 24 | `bd535d06` | 运行中：order 29 定时器中断见证（`0x80..0x8F`），绑定 package `47830306968` |

## 长期约束

任何构建、打包、回读或设备动作前，按顺序读取 `GOAL.md`、`LIVE-TARGET.md`、
`STATE.md`。设备工作只由主线程执行，并且需要已提交的 RUN-PLAN、通过的 G0
和 `.device.lock`。零持久写。禁止 flash、erase、GPT、RPMB、eFuse、relock，
禁止 `oem debug readq` 读取 `0xa0000000` 及以上地址。可读窗口是
`0x859e0000..0x9fffffff`。

编译在 GitHub Actions 上执行；本机只做工作树、临时件和产物下载。
`/Volumes/Mobile/UniXNU-build/` 放源码缓存、产物、备份和原始捕获。
Xcode 固定在 `/Applications/Xcode.app`（13 GiB，内置盘），禁止迁移或软链。

## 当前卡点

exp-23 已确认的观测边界（不变）：页面证明代码到达 `IORecursiveLockSleepDeadline()` 内、
调用 `lck_mtx_sleep_deadline()` 前的 `0x7B` store，且没有返回证据。页面
本身不能证明 `lck_mtx_sleep_deadline()` 已调用或一定未返回；未观测窗口是
`0x7B` store 到调用之间，以及 `thread_block()` 返回到 `0x7F` store 之间。
`0x7F` 位于 `thread_block()` 返回之后、重新加锁分支之前，为空只说明没有
到达重新加锁路径的证据，也说明本轮没有任何唤醒后继续执行的证据。只有在
排除上述两段内的异常或复位后，才能判定调用未返回，并把停点收窄到
`lck_mtx_sleep_deadline()` 内部的 `assert_wait_deadline`、`lck_mtx_unlock`
或 `thread_block()`。在排除之前，停点也可能是上述窗口内的异常或复位。
届时 exp-22 的“停在 `SLEEPNOTIFYTO` 内部”才可升级为页面直读。

exp-24 已经在切这一层，并且额外加了无条件见证：`rtclock_intr` 入口的 `0x86`
tick 计数与 `0x8E` tick 时间戳只受 `gPanicBase` 守卫，因此即使三重守卫链失效，
`tick==0` 仍然是关于“定时器中断在整机启动过程中从未执行”的有效答案。绑定
native `47828253307` / package `47830306968`（head `d947421`），`boot3.img`
`d0f9d2d6…`，`KERNEL_PREFIX=bd535d06165e8d72`，BOUND 计划在 boot 前提交推送。

判定分叉：T0/T5 指向 ArmCpu 与 GIC 路由（驱动只把 INTID 27 接给
`rtclock_intr`，而 `ml_set_decrementer()` 在无 Apple `tbd_set_decrementer` 的
MSM8916 上编程的是 CNTP 物理定时器）；T1 指向 timer_call 队列投递；T2 指向
`thread_block` 与调度器；T3 要求重审 exp-23 的 S2；T4/T6 本轮作废。
