# LONG-RUN-STATE — UniXNU Y35A

面向恢复的派生摘要。权威细节在
`docs/coordination/claude-codex-sync/LOG.md`。更新时间：
2026-12-12T16:38:00+08:00。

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

exp-30b 候选验证链全收口，三方 READY 齐（2026-12-12 16:3x）：58622
台账 67.51（dd4d8c75/378160 B）记三方 READY 闭合；17415 首跑对象
全量 READY 判词 report.md :2412（七件引脚交叉判等+SHA256SUMS 29/29+
两 artifact API digest 实查，报告现值 898c973e/2472 行）；编排双路
定性收讫+raw 对比预案备产。binding 已翻 bound=true/blockers=[]
（对 HEAD 键级 diff 恰三键，新 sha 2d65dbed/28223 B），run plan 升
BOUND+Rulings 18 三项分栏定性+G0 检查单 G0-a/b/c（新 sha edaf042e/
92670 B），契约五编辑 94 passed（tests 新 sha df68a20f）。四件核心
boot 36579e88/capture fcd53c07（未动）/tests df68a20f/binding
2d65dbed。此前残窗修批 b91fc4d+断言增强 56e9969+7281d82 docs 头
validation 48932583811 success（981/72/512）依 LOG 不改写。
下一步：翻转批 commit+push 判等→G0→恰一次 boot（27s watchdog）→
capture（180s/3 次/69632 B）→立即 device_run_allowed=false→解码
（prefix 9d63edf8680cdc46，不带 --reserved-slots）→RESULT.md+
SHA256SUMS→raw 交编排对比 exp-31 526471c4→ADJUDICATION+LEARN。
失败即 false 无重试。并发披露：order-39 在途批曾写 probe_gate 44
进活 binding，本笔还原 43 配对 HEAD workflow，44+miniamfi 行归其批
成对落库，binding 写权到首跑收口归主线。历史根挂载卡点
（`__PRELINK_*` 空、`vfs_mountroot` ENODEV）由 exp-30b 单变量观测
与后续预链接批处置，详见 LOG。
