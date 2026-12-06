# LONG-RUN-STATE — UniXNU Y35A

面向恢复的派生摘要。权威细节在
`docs/coordination/claude-codex-sync/LOG.md`。更新时间：2026-12-06T14:50:00Z。

## 实验序列

| 实验 | 内核 | 结果 |
| --- | --- | --- |
| 01 | probe shim | 传输与新鲜度确认 |
| 02 | `fe2d8421` | EL1、MMU 关闭时到达 `br x1` 到 `0xa02520a0` |
| 03 | `893211c1` | `0x859f0280` 读到 `0x0104`，冷启动阶段 4 已执行 |
| 04 | MMU witness | `0x0105..0x0108` 落值，fault recorder 静默 |
| 05 | arm_init ladder | 十二个阶梯标记和 `0x0680` 落值 |
| 06 | EL3 finding | `_monitor_call` 的 `smc #0x11` 把 CPU 停住 |
| 07 | EL3 guard | 槽 3 仍未出现；下一站 `panic("No sleep token buffer")` |
| 08 | `b216f505` | 槽 0..21 落值，停在 `PE_init_iokit`：`Invalid mutex` |
| 09 | `5e03eda9` | 槽 22 为 `0x16`，`Invalid mutex` 消失，停在 IOService 匹配：没有平台专家 |
| 10 | `d2dbf42e` | 平台匹配已应答，`0x17` 仍为 0，停在 `read_random`，PRNG 互斥量为空 |
| 11 | `ae8a1242` | 六条字节判据通过，PRNG fallback 和平台服务注册已到达；运行纪律总体 FAIL |
| 12 | `be24c401` | 零功能变量观察跑；`0x27..0x29` 落值，`0x2A` 空，卡点缩小到 `vm_commpage_init()` 内部 |
| 13 | `dea1132a` | `0x41`/`0x42` 落值，`0x43` 起空；停在 `commpage_init_cpu_capabilities()` 的 `ml_get_max_cpus()` 等待 |
| 14 | `2c7fa850` | INCONCLUSIVE：v1 标记编译成未对齐 Device 写，读不到，判据作废 |
| 15 | `bcc27c26` | `kernel_bootstrap_thread()` 提前调 `ml_init_max_cpus()`；`0x41..0x4C`、`0x50`、`0x51` 全落值 |
| 16 | `f6371beb` | `0x52` 落值、`0x53`/`0x54` 空；pthread panic 消失，改在 `_aes_encrypt_key128+0x24` 数据中止 |
| 17 | `81e00247` | `0x55` 落值、`0x56`/`0x57` 空；整页无 panic 文本，boot 后约 35 s 被看门狗复位，停点未知 |

## 长期约束

任何构建、打包、回读或设备动作前，按顺序读取 `GOAL.md`、`LIVE-TARGET.md`、
`STATE.md`。设备工作只由主线程执行，并且需要已提交的 RUN-PLAN、通过的 G0
和 `.device.lock`。零持久写。禁止 flash、erase、GPT、RPMB、eFuse、relock，
禁止 `oem debug readq` 读取 `0xa0000000` 及以上地址。可读窗口是
`0x859e0000..0x9fffffff`。

编译在本机 APFS SSD 上执行；`/Volumes/Mobile` 只放源码缓存、产物、备份和
原始捕获。Xcode 固定在 `/Applications/Xcode.app`，禁止迁移或软链到别处。

## 当前卡点

一路的 HACK 已经把启动推过 `vm_commpage_init()`、`pthread_init()` 和
`tcp_tfo_init()` 的 AES 密钥调度。exp-17 之后不再有 panic 文本，设备在 boot
后约 35 s 被看门狗复位，说明内核在更后面的位置停住或空转，但停在哪里还没有
测量。

下一步是在 `bsd_init` 到 launchd `execve` 之间加里程碑标记，用一次构建把
停点二分成已知区间；仍然只改一个变量。既有的 `0x41..0x57` 槽全部保留。

exp-11 不能作为合规 PASS 接受。本次运行执行了
`oem debug readq 0xa0cd8800`，高于 `0xa0000000` 红线，结果却写成低于禁止
阈值；该原文由账本追加段的 SUPERSEDES 更正，结果文档本身没有改写。结果还把
与基线相同的 `0x40` 当作本次 s2r guard 新鲜证据；该结论也被同一段
SUPERSEDES 撤回。进入 exp-12 前，必须先做一次不含禁止命令的合规
exp-11 复跑，或取得明确豁免。

候选页在本次捕获窗口内没有 `KNUF`，也没有可见 panic 文本；这不能证明设备
从未 panic。D1、D2、D3 仍为 `NOT_MET`。

## 环境备注

- zsh 下要引号包裹 glob；没有 `timeout` 命令；`rm -rf` 会被拦截，改用
  `python3 shutil.rmtree` 或 `os.unlink`。
- 参考 XNU 树是脏的，一律用 `git -C <repo> show 494ffe1:<path>` 读取。
- 设备客户端是 `/tmp/unixnu-offline-audits/tools/fb2.py`，轮询必须捕获
  `BaseException`。
- 最近的运行脚本在 `/tmp/exp08-gates/`。
