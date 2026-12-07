# RESULT Y35A-EXP-20261207-24

结论：`T0`。`rtclock_intr()` 的无守卫入口计数 `0x86` 为 0，说明整机启动期间
通用定时器中断从未进入该处理函数。等待线程的三重守卫入口 `0x80` 落，
`assert_wait_deadline()` 返回标记 `0x81` 落，返回值 `0x8A` 为
`THREAD_WAITING(-1)`；但解锁/睡眠分支后的 `0x82` 与 `thread_block()` 返回后的
`0x7F` 都为空。因此本页把 exp-23 的未观测窗口进一步收窄为：线程已进入
`lck_mtx_unlock` / `thread_block()` 等待路径并永久睡眠，而唤醒依赖的通用
定时器中断从未投递到 `rtclock_intr()`。

## 镜像与页面身份

- native run：`47828253307`，head `d9474215bf3b3b226e0efc60c7f060c3200287cc`。
- package run：`47830306968`，head 同上；zip SHA-256
  `c9f7db9e9de301771772beb70ad4e968bf103193d281311742cde374fb12021b` 与 CI
  artifact digest 一致，内容清单 29/29 `OK`。
- `boot3.img`：56,111,104 B，SHA-256
  `d0f9d2d622739eddb8e0dc79df7e9f3506765f6edb466f635715be964f21c350`。
- `kernel.macho`：12,876,224 B，SHA-256
  `bd535d06165e8d72882b824b5934f383a9eeeccd8697bbad3bf3f32e54aaa7ac`，
  `KERNEL_PREFIX=bd535d06165e8d72`。
- baseline：69,632 B，SHA-256
  `9b5b12d7cf8d4a3a5bfec20f521426cc022972def2ee6a80c873a38101d0117b`，等于
  BOUND 计划允许的 exp-23 候选页。
- candidate：69,632 B，SHA-256
  `e57dc198c8fc51b0c05819046a1e3481dbd3879fd6f941392e80585c61084ff5`。
  `0x10008` 前缀为 `bd535d06165e8d72`，与绑定内核一致。
- 保留槽 `0x83/0x84/0x85/0x87` 全为空；两页均不含 `panic(`、
  `Kernel data abort`，也不含裸串 `panic`。

## 设备过程

设备 serial `efff9d92`。G0 读到 `lk2nd-msm8916`、version `0.5`、unlocked
`yes`、secure `no`、max-download-size `0x10000000`。基线页接受后，
`download` 于 1.8 s 返回 `OKAY`，`boot` 于 `2026-12-07T15:59:21Z` 返回
`OKAY`。抓页候选 SHA 后释放 `.device.lock`。

`usb-watch.log` 只有 4.9 s 记录且 stdout/stderr 为空。原因是当时用
`nohup ... &` 从 `exec_command` 的短生命周期父 shell 派生 usb-watch，父进程
退出连带终止了子进程。`boot` 本身已在 transcript 中返回 `OKAY`；不能把这段
残缺日志当作 240 s 完整观测。下一轮 usb-watch 必须以独立前台进程或
`setsid` 方式存活。

## 槽位读数

| 槽 | candidate | 读法 |
| --- | ---: | --- |
| `0x7B` | `0x7B` | exp-23 入口标记继续落 |
| `0x7C..0x7E` | 0 | `lck_mtx_sleep_deadline()` 没有返回证据 |
| `0x7F` | 0 | `thread_block()` 没有返回证据 |
| `0x80` | `0x80` | 进入 `lck_mtx_sleep_deadline()` |
| `0x81` | `0x81` | `assert_wait_deadline()` 返回 |
| `0x82` | 0 | 解锁/睡眠分支后没有继续执行证据 |
| `0x86` | 0 | `rtclock_intr()` 入口 tick 计数为 0 |
| `0x88` | `0x0000003127ff96b4` | 等待入口时间 `211124459188` |
| `0x89` | `0x0000003129248e9e` | deadline 参数 `211143659166` |
| `0x8A` | `0xffffffffffffffff` | `THREAD_WAITING(-1)` |
| `0x8B/0x8C/0x8D/0x8F` | `0xfffffff0077b9af0` | 全部是探针缺陷值，不是寄存器值 |
| `0x8E` | 0 | 最近一次 `rtclock_intr()` tick 时间为空 |

`0x89 - 0x88 = 19199978`，与 exp-20 起使用的 1 s deadline 一致。`0x86 == 0`
且 `0x80` 落时按 BOUND 计划固定优先级判定为 `T0`。`exp24_analyze.py
--expect-kernel-prefix bd535d06165e8d72` 退出码为 0，判定类别也是 `T0`。

## 登记的探针缺陷

`0x8B/0x8C/0x8D/0x8F` 原计划读取 CNTP/CNTV 寄存器，但实际都写入同一个内核
数据地址 `0xfffffff0077b9af0`。最终镜像 `_lck_mtx_sleep_deadline()` 内没有
`mrs CNT*`；全镜像中的少量 `mrs CNT*` 都在 `_rtclock_*` 区域。四个 store 使用的
寄存器是守卫链里的线程指针，因此这四个槽是探针实现缺陷，不是定时器寄存器读数。

该缺陷不推翻 `T0`：`T0` 只依赖 `0x86`、`0x80`、`0x81`、`0x8A`、`0x82`、
`0x7F`、镜像前缀和保留槽门禁。但物理/虚拟定时器使能位的交叉验证缺失，
必须在 exp-25 修复读取方式并用最终反汇编确认 `mrs` 真实存在。

## 下一步

exp-25 并行推进两条离线设计：

1. 修复定时器寄存器探针的 `mrs` 读取与约束，防止编译器把同一寄存器复用为
   守卫值；最终内核必须在 `_lck_mtx_sleep_deadline()` 内出现真实
   `mrs CNTP_CTL_EL0` / `mrs CNTV_CTL_EL0`。
2. 打 ArmCpu `interrupt()` 入口与 GIC 路由路径，区分 INTID 27、物理 PPI 30、
   虚拟 PPI 20 以及 `CNTP` 触发后为何没有到达 `rtclock_intr()`。

## HACK

`HACK(Y35A-PHASE-A)-timer-wait-probe-0x80-0x8F` 继续登记。新增缺陷项：
`0x8B/0x8C/0x8D/0x8F` 的内联汇编没有保住 `mrs` 输出寄存器，四槽记录的是
线程指针。Phase B 修好定时器与等待语义后，连同全部等待探针一起删除。
