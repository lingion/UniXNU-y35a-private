# CURRENT — UniXNU Y35A

派生摘要。权威来源是 `LIVE-TARGET.md`、`STATE.md` 和
`docs/coordination/claude-codex-sync/LOG.md`。更新时间：2026-12-06T14:50:00Z。

## 任务状态

D1、D2、D3 均 `NOT_MET`。已上机十七次，全部 RAM-only，零持久写，没有
`.device.lock`。

## exp-17 结果

`boot3.img` `7852b079`，内核 `81e00247`，native run `47702151354`，
package run `47703332975`。基线页 `4fc565d3`（exp-16 候选页），候选页
`357951fb`。`0x55` 落值、`0x56`/`0x57` 空，`0x41..0x52` 与 `0x10008`
全部符合预期；整页 `0x0..0x1000` 全零，没有任何 panic 文本。

TFO 的 AES 密钥调度确实被跳过，`_aes_encrypt_key128+0x24` 的数据中止消失。
设备在 boot 后约 35 s 被看门狗复位，说明停点前移到尚未测量的位置。
局限：单次 boot、无 nonce、没有记录 boot 期间的 USB 枚举、页面在看门狗复位
后由新进程读取。

## exp-13 到 exp-16 一句话

- exp-13 `dea1132a`：`0x41`/`0x42` 落值、`0x43` 起空，停在
  `commpage_init_cpu_capabilities()` 等 `ml_get_max_cpus()`。
- exp-14 `2c7fa850`：INCONCLUSIVE，v1 标记地址不可读，判据作废。
- exp-15 `bcc27c26`：`kernel_bootstrap_thread()` 提前调
  `ml_init_max_cpus()`，`0x41..0x4C`、`0x50`、`0x51` 全落值。
- exp-16 `f6371beb`：`0x52` 落值、`0x53`/`0x54` 空；pthread panic 消失，
  改在 `_aes_encrypt_key128+0x24` 数据中止。

## exp-11 独立裁决

独立裁决文件 `/tmp/adjudicate-exp11/VERDICT.md` 的总体结论是 FAIL，口径是
运行纪律；六条字节判据 6/6 PASS。结果文档记录了
`oem debug readq 0xa0cd8800`，该地址高于 run plan 的 `0xa0000000` 红线，却
写成 “below the forbidden threshold”；该原文由本账本的 SUPERSEDES 段更正，
结果文档本身没有改写。结果还把 `0xF200` 的 `0x40` 当作本次 s2r guard 新鲜
证据，但基线页该槽本来就是 `0x40`；该结论也由同一段 SUPERSEDES 撤回。
PRNG fallback、`ArmDTPlatform::configure()` 和
`registerService()` 的字节结论仍建立在本次新鲜的 `0x17..0x24` 槽上。

## exp-12 结果（独立裁决 PASS-WITH-CAVEATS）

零功能变量观察跑。镜像 `boot3.img` `a0a6ac62`，内核 `be24c401`，native run
`47655869344`，package run `47658657055`，两 run 的 `headSha` 都是 `bed9ae1`。
一次 RAM-only boot，18.6 秒后回到 fastboot。

`0x27`、`0x28`、`0x29` 连续落值，`0x2A` 到 `0x3F` 全零。`0x2A` 的语义是
`vm_commpage_init()` 返回，因此挂起位置缩小到这一个函数内部。基线页
`86aa8929` 等于 exp-11 候选页残留，属于 run plan 允许值；候选页 `512561c0`；
`0x10008` 从 `c84e924842128aae` 变为 `f3e43be901c424be`。

裁决额外修正：补丁声明 25 个标记，本镜像因 `CONFIG_SCHED_SFI` 未生效只编入
24 个，`0x30` 是结构性空槽，不能用来判定 `sfi_init()` 卡住。

## 当前启动状态

`Y35A-EXP-20261206-11`（内核 `ae8a1242`，`boot3.img` `f48c94cc`，native run
`47636224997`，package run `47637560374`）在序列号 `efff9d92` 上启动一次。
六条判据全部成立：`0xF0B0` 槽 22 为 `0x16`，fallback 已进入
（`0xF118`=`0x23`），`read_frandom()` 已返回（`0xF120`=`0x24`），
`configure()` 已进入（`0xF0B8`=`0x17`），驱动信息不存在，`0x10008` 为
`ae8a124248924ec8`。候选页在本次捕获窗口内没有 `KNUF`，也没有可见 panic
文本；这不能证明设备全局没有 panic。设备约 35 秒后回到 fastboot，`0x16`
之后停在哪里仍未测量。

## HACK 与下一步

`read_random()` 仍使用已登记的 HACK：没有 PRNG provider 时走
`read_frandom()`。进入 exp-12 前，应先做一次不含任何禁止命令的合规 exp-11
复跑，或取得明确豁免；否则 exp-12 的证据链会继承这次违规。exp-12 的唯一
功能性变量是在 `kernel_bootstrap_thread` 开头、`PE_init_iokit()` 之前，用
单 CPU 的 HMAC-DRBG 适配器调用 `register_and_init_prng`，并把 fallback
收窄为 `prng_ready` 标志。`0x16` 之后的观察槽和看门狗处理随行，不算第二个
行为变量。

## 仍然有效的环境规则

- 源码树、临时构建目录和全部中间文件放在本机 APFS SSD，禁止在
  `/Volumes/Mobile` 上编译。
- 产物一生成就搬到 `/Volumes/Mobile/UniXNU-build/`。
- Xcode 固定在 `/Applications/Xcode.app`，禁止迁移、软链到外盘，也禁止把
  模拟器、SDK 或任何本地编译依赖搬到外盘。
- 本机编译结果不能替代 GitHub Actions 的正式证据。
- 不碰用户自己的 `/tmp` 目录。
