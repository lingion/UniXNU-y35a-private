# LONG-RUN-STATE — UniXNU Y35A

面向恢复的派生摘要。权威细节在
`docs/coordination/claude-codex-sync/LOG.md`。更新时间：
2026-12-12T16:57:00+08:00。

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
| 24 | `bd535d06` | T0：`0x86=0`，`rtclock_intr()` 从未执行；等待路径永久睡眠 |
| 25 | `d4460983` | ROUTE_NOT_REACHED：`0x90..0x95` 全 0，未到达 `enableGic()` 观测点 |
| 26 | `094b1c50` | GIC_INIT_OK_NO_IRQ_DISPATCH：初始化链完整成功，仍无 IRQ dispatch |
| 27 | `ac070b22` | CONFIRMED_PPI19_MASKED：`GICD_ISPENDR0=0x80000` 证实 PPI 19 已挂起但被屏蔽（`PASS-WITH-CAVEATS`） |
| 28 | `4a36da46` | H5 LATER_PANIC：PPI 19 触发 `rtclock_intr=43`，推进至 `NativeSdcc::start` 的 `SHA256_Init` 空 `_g_crypto_funcs` 中止（`PASS-WITH-CAVEATS`） |
| 29 | `b255bce6` | `ROOT_OR_SETCONF_PROGRESS`（`PASS-WITH-CAVEATS`，`ba9e1152`）：`0xBA=1` 消除崩溃，`rtclock_intr=50014`，`setconf()` 返回（`0x66`/`0x38`），`vfs_mountroot()` 返回 `ENODEV (19)`（`0x68=0xef000013`） |
| 30 | exp-30 页 `0fdeb572` | `0x86=50016`，等待窗 1.001002 s，rate 49965.9 Hz storm，`vfs_mountroot` ENODEV（详见 EV30 RESULT） |
| 31 | `78773227` | 等待窗 27.263789 s 不返回，rate 1521.5 Hz 无 storm，`0x67/0x68` 双 0（两里程碑均未达），时钟持续运行（详见 EV31 RESULT） |
| 30B | `9d63edf8` | 首跑（第三十二次上机）：boot/capture 双 rc0，新页 `7a2184ea`，解码 rc0 自带 `INCONCLUSIVE-ATTRIBUTION`（W=6 风暴形，早窗快照跨窗混叠，C6-LONG-SLEEP，C7 作废入 LEARN），ENODEV 复现与 exp-30 同型；raw 交编排独立对比，裁决待入 |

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

exp-30b 恰一次首跑已收口（2026-12-12 16:44-16:56）：第三十二次上机
RAM-only 零持久写，boot OKAY wall=08:44:59Z+27s watchdog 无重枚举，
capture attempt 1 收 69632 B 新页 sha 7a2184ea…/prefix 判等，代际
删锁 ended=08:45:41Z，device_run_allowed=false 立即回写。解码 rc=0
（不带 --reserved-slots），自带 adjudication=
INCONCLUSIVE-ATTRIBUTION：W=6 风暴形，0x4E=1/0x4F=2 早窗快照跨窗
混叠，rate_window=35844，DEC 桶 50002/99892/P=0，RQ=50013/RQn=1，
C6-LONG-SLEEP，C7 第 2 秒判读式作废入 LEARN，C5 不可评估；ENODEV
0xef000013 复现与 exp-30 同型，按纪律不读成 H1 证实。RESULT.md+
SHA256SUMS 13/13 OK，双落 round-firstboot-30b-20261212-1653
（19/19 OK 判等零不符），run-plan 解码 sha 回填（db5331d2/92951 B），
证据笔 2f06348 落库。四件核心 boot 36579e88/capture fcd53c07/tests
df68a20f/binding 2d65dbed 零改动。
下一步：编排独立对比回执（raw 已交 16:53，按其
exp30b-firstboot-compare-plan.md 分支表重算定位）→ADJUDICATION+
LEARN→exp-30c 设计与 order-40 派发决定（归我方）；order-39 最终
回执（其自身套件在跑，中间态已确认 HEAD 配对 43==43 绿）→workflow+
binding 44 成对落库→今天派 CI→order-40/41/42 串行接力；残窗批
a7898a67 与 sleepy 备份 bu4u1bf01 等通知。双锁 absent，
device_run_allowed=false，失败即 false 无重试。/tmp 三大件呈批与
__file__ 落库两问仍悬置等用户。历史根挂载卡点（`__PRELINK_*` 空、
`vfs_mountroot` ENODEV）由 exp-30b 单变量观测与后续预链接批处置，
详见 LOG。
