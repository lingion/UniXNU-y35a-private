# RESULT Y35A-EXP-20261208-26

结论：`GIC_INIT_OK_NO_IRQ_DISPATCH`。exp-26 授权的一次
`G0+download+boot` 已完成。候选页无 panic。初始化链完整通过：
`ArmCpu::start()` 进入一次并成功返回，`validateBootCPU()` 通过，
`skipGic=0`，`prepareGic()`、`mapGic()`、`initDistributor()` 和
`wakeRedistributor()` 均为 0（成功），`IOCPU::start()` 返回 true，
`enableGic()` 进入一次。但没有任何 IRQ 进入 `ArmCpu::interrupt()`，
`rtclock_intr()` 也从未执行。卡点从初始化链收窄到 `enableGic()` 之后
的 GIC 使能、路由、timer PPI 配置或 CPU 中断使能。
`device_run_allowed=false`，`.device.lock` 已释放。

## 镜像与页面身份

- BOUND plan commit：`97b7e610b29a8dcd052de10ae01646fbd783aed1`，已推送 origin。
- native run：`47893970778`，head
  `ea91a847b4867de9dce011517cfe2796d57efe69`，artifact id `16093908623`，
  digest `sha256:0c2d826345a9ed1560648f8f10a96b81ae872ca1fcaaceceb37c705fedc774dd`。
- package run：`47896670848`，head 同上，artifact id `16095670857`，digest
  `sha256:cbb2bd0fdbdfed98218a62c8712c6663fc72e78314043f7ca9015b84faf8eef6`。
- `boot3.img`：56,137,728 B，SHA-256
  `c9fd7e16d77acc279ad169263026a3e63654e1fc244b60c8ac333beff8e16a06`。
- `kernel.macho`：12,903,472 B，SHA-256
  `094b1c5005395eb9a0e38ad89dbd12f613064ad65df85efad6dc58066b5f93d7`。
- `KERNEL_PREFIX`：`094b1c5005395eb9`。
- package `SHA256SUMS` 29/29 `OK`。
- order31 patch SHA-256：
  `18a4270ade9db53c755555834b288b044e93ca31992d72b7e0f701bed6c6f918`。
- provenance 文件 SHA-256：
  `e3bb6b9dc216c81ade1087cd41fded885829853ccf318e9f5fa5e1777d93a0a1`。
- baseline：69,632 B，SHA-256
  `ed3539e5637368bbc90dc618344923fe1c46bb050972e71ddb773a802056f6ae`。
- candidate：69,632 B，SHA-256
  `315223cc7083d4de2fd459eeb3ae2325c3b95e6bf1a1792358a43e20307ccf62`。
  `0x10008` 读到 `094b1c5005395eb9`，与绑定内核一致。两页 magic 均为
  `Y35ACIN2` 和 `Y35AXNU2`，均无 panic 证据。
  最终 evidence `SHA256SUMS` 覆盖修正后的 analyzer 和输出。

## 设备过程

设备 serial `efff9d92`。G0 读到 `lk2nd-msm8916`、version `0.5`、unlocked
`yes`、secure `no`、max-download-size `0x10000000`。基线页接受后，
`download` 于 1.8 s 返回 `OKAY`，`boot` 于 `2026-12-07T19:39:30Z` 返回
`OKAY`。随后独立抓页进程重枚举并得到 candidate SHA，抓页后释放
`.device.lock`。这是第 26 次 RAM-only 上机，零持久写，本轮禁止第二次 boot。

## 槽位读数

| 槽 | candidate | 含义 |
| --- | ---: | --- |
| `0x80` | `0x80` | exp-24 定时器等待入口标记 |
| `0x81` | `0x81` | `assert_wait_deadline()` 返回标记 |
| `0x82` | 0 | 解锁/睡眠分支后的标记未落 |
| `0x86` | 0 | `rtclock_intr()` 入口计数为 0 |
| `0x88` | `97727190029` | 等待入口时间 |
| `0x89` | `97746389997` | deadline 参数 |
| `0x8A` | `0xffffffffffffffff` | `THREAD_WAITING(-1)` |
| `0x8B` | 5 | CNTP_CTL_EL0，ENABLE=1，IMASK=0 |
| `0x8C` | 0 | CNTV_CTL_EL0 disabled |
| `0x8D` | `4294692004` | CNTP_TVAL_EL0，非零 |
| `0x8E` | 0 | 没有 latest rtclock timestamp |
| `0x8F` | 5 | assert 前 CNTP_CTL_EL0，ENABLE=1，IMASK=0 |
| `0x90`..`0x95` | 0 | 无 IRQ dispatch；ISENABLER0 记录为 0 |
| `0x96` | 1 | `ArmCpu::start()` 进入一次 |
| `0x97` | 0 | start 成功返回 |
| `0x98` | 1 | `validateBootCPU()` 通过 |
| `0x99` | 0 | `skipGic=0` |
| `0x9A` | 0 | `prepareGic()` 成功 |
| `0x9B` | 0 | `mapGic()` 成功 |
| `0x9C` | 0 | `initDistributor()` 成功 |
| `0x9D` | 0 | `wakeRedistributor()` 成功 |
| `0x9E` | 1 | `IOCPU::start()` 返回 true |
| `0x9F` | 1 | `enableGic()` 进入一次 |

保留槽 `0x83/0x84/0x85/0x87` 均为 0。

## 静态与解码证据

最终 analyzer 源 SHA 是
`218d26fddf41feb21d3bb9572109766b6d1d4b465516af9ede7420eec7f4dd0d`，
输出 SHA 是
`8e53f101400fac08d446aa59460de9b73efef8f230040b96cf0c6e9846093b3f`。
绑定内核反汇编确认目标块存在 `mrs x8, CNTP_CTL_EL0`、
`mrs x10, CNTP_CTL_EL0`、`mrs x9, CNTV_CTL_EL0` 和
`mrs x8, CNTP_TVAL_EL0`，地址范围
`fffffff007138890..fffffff007138978`。本地源链门禁通过：32 个补丁按序
应用成功，audit 为 `source-bound-verified`，10 项 gate 测试通过。

## 判定与根因边界

exp-25 的早停已被 exp-26 排除：控制流完整经过 ArmCpu 初始化并到达
`enableGic()`。现在证据指向 `enableGic()` 返回后的中断未投递：
GIC distributor/redistributor timer enable、PPI 30 target、CPU interface
enable、group/NS、priority、EOIMODE、PSTATE mask 或 timer CVAL 写入路径
均未由本轮区分。`0x95=0` 是既有观测槽记录值，不再解释为初始化失败。
CNTP 已 enabled、TVAL 非零、CNTV disabled，但 IRQ dispatch 和 rtclock
计数仍为 0。

## 探针缺陷更正

第一版 analyzer 有展示层缺陷：`RESERVED` 在 `EXP26` 合并前生成，导致
`0x96..0x9F` 误报；同时漏掉语义槽 `0x8B/0x8C/0x8D`，并把 `0x8F` 标成
旧的“arming”语义。该缺陷不影响原始页数据，已在证据整理提交前修正并重跑；
最终输出没有 `RESERVED_SLOT_VIOLATION`。`exp26_analyze.py` 与
`exp26-analyze.txt` 的最终哈希已同步进 evidence `SHA256SUMS`。

## 下一步

exp-27 只做离线区分性探针，优先使用未用槽 `0xA0` 以后：观测
`enableGic()` 内部每个分支后的实际 MMIO 回读、CPU interface enable、
distributor/redistributor timer PPI enable、priority/target/group、
`DAIF`、CNTP_CTL/CNTP_CVAL/pending 状态和无守卫 IRQ 计数。先不改驱动
语义。补丁、manifest、provenance、CI 和新 BOUND plan 全部绑定通过后，
才允许新的一次 boot。

## 独立裁决

独立裁决为 `PASS-WITH-CAVEATS`，裁决执行体没有产生 RUN-PLAN、镜像、
captures、RESULT 或 analyzer。裁决独立复算了页长、magic、两页 SHA、内核
前缀、全部槽值、保留槽和 panic 检查，接受
`GIC_INIT_OK_NO_IRQ_DISPATCH`。更正已采纳：analyzer 与最终输出的哈希必须
进入 `SHA256SUMS`；CI 闭包的提交关系是
`64c12bb -> ea91a84 -> 97b7e610`，native head 是 `ea91a847`，BOUND plan
commit 是其后续提交。CI 绑定复核另记录三处 `UNVERIFIED`：workflow
mismatch 强制逻辑未逐行核验、binding 未记录 ramboot manifest 哈希、
root-tree 子目录覆盖范围未核验。裁决副本：
`/private/tmp/exp26-adjudication.md`。CI 绑定复核：
`/private/tmp/exp26-ci-closure.md`。

## HACK

`HACK(Y35A-PHASE-A)-armcpu-init-chain-probe-0x96-0x9F` 保持登记。确认
真实中断和定时器语义后，与 exp-20..26 探针一起在 Phase B 删除。
