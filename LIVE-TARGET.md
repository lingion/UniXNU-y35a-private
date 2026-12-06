# UniXNU 实时目标

更新时间：2026-12-06T14:35:00Z。唯一目标仍是让 iOS 12.4.1 在 vivo Y35A 真机启动并可交互。D1、D2、D3 均 NOT_MET。

## 当前阶段：挂起位置已缩小到 `vm_commpage_init()` 内部

已上机十二次，全部 RAM-only、零持久写。最近一次 `Y35A-EXP-20261206-11`：

- PRNG fallback 生效：`0xF118`（槽 `0x23`）读 `0x23`，`0xF120`（槽 `0x24`）
  读 `0x24`，`_lck_mtx_lock` 空指针故障消失。
- `ArmDTPlatform::configure()` 完整执行：`0xF0B8`=`0x17`，`0xF0C8`=`0x19`，
  `0xF0D8`=`0x1B`，`0xF0E8`=`0x1D`，`0xF100`=`0x20`，`0xF108`=`0x21`，
  `0xF110`=`0x22`（`registerService()` 返回）。
- `0xF200`（槽 `0x40`）在基线页已经是 `0x40`，候选页仍为 `0x40`，不能作为本次
  到达 exp-07 s2r guard 的新鲜证据。
- `0x10008` 读 `ae8a124248924ec8`，`0x74` 起无
  `Unable to find driver for this platform`。
- 本次捕获窗口没有 `KNUF` EPH、没有 panic 文本；这只能说明本次窗口未提交
  panic 记录，不能证明全局没有 panic。设备约 35 秒后回到 fastboot；现有材料
  不能证明复位一定来自挂起而不是其他未记录异常。

## exp-11 独立裁决

总体 FAIL（运行纪律），六条字节判据 6/6 PASS。结果文档记录了
`oem debug readq 0xa0cd8800`，越过 run plan 的 `0xa0000000` 红线，却写成
“below the forbidden threshold”；该原文由账本追加段的 SUPERSEDES 更正，
结果文档本身没有改写。进入 exp-12 前应先做一次不含任何禁止命令的合规
exp-11 复跑，或取得明确豁免。

## exp-12 结果（零功能变量观察跑）

镜像 `boot3.img` `a0a6ac62`，内核 `be24c401`，native run `47655869344`，
package run `47658657055`，两 run 的 `headSha` 都是 `bed9ae1`。一次 RAM-only
boot，`download` 与 `boot` 都 OKAY，18.6 秒后重新枚举为 fastboot。

- 基线页 `86aa8929`，正好是 exp-11 候选页残留，属于 run plan 允许值。
- 候选页 `512561c0`。
- `0x27`=`0x27`：`early_boot_complete = TRUE` 已执行。
- `0x28`=`0x28`：`spllo()` 已返回。
- `0x29`=`0x29`：`vm_shared_region_init()` 已返回。
- `0x2A..0x3F` 全零：`vm_commpage_init()` 没有返回。
- `0x16`、`0x17`、`0x23`、`0x24` 保持 exp-11 原值，旧路径未被破坏。
- `0x10008` 从 `c84e924842128aae`（基线旧内核）变成 `f3e43be901c424be`
  （新内核前缀 `be24c401` 的映射值）。

两个页 `KNUF` 计数都是 0，本次窗口没有提交 embedded panic。

## 根因状态

PRNG 空锁已解决（HACK：无 provider 时走 `read_frandom`）。
`vm_commpage_init()` 没有返回，这是当前唯一已测量的卡点。

## 唯一目标（exp-12）

一次 RAM-only 上机，同时带三样：

1. 单一功能变量：在 `kernel_bootstrap_thread` 开头、`PE_init_iokit` 之前
   调用 `register_and_init_prng`（单 CPU HMAC-DRBG 适配器），fallback 收窄为
   `prng_ready` 标志。历史补丁：`native-y35a-prng-bootstrap-v1.patch`、
   `native-y35a-prng-before-iokit-v1.patch`、
   `native-y35a-prng-entry-witness-v1.patch`，需按当前 18 补丁栈重做。
2. 观察槽 `0x25` 起，覆盖 `0x16` 之后到 `bsd_init`/launchd 的每一个阶段。
3. 看门狗处理，使 10 分钟窗口物理上可能。

## 禁止事项

- 工具链固定在 `/Applications/Xcode.app`（内置盘，`dev=16777220`）。禁止迁移、禁软链到外盘、禁 `DEVELOPER_DIR=/Volumes/*`。`/Volumes/Mobile/r326-native-rebuild-20261120` 与 `r159-native-rebuild-20261120` 是 2026-11-20 外盘编译的遗留证据，只读，不再喂编译器。
- 本机盘 107.4 GB 是 GPT 空洞，不是垃圾文件；重写 GPT 属破坏性操作，未授权前禁止尝试。
- 不改 Xcode、模拟器、任何本地编译依赖的存放位置。编译在本地盘，产物生成后立刻搬到 `/Volumes/Mobile/UniXNU-build/`。
- 不搬、不删用户自己的 `/tmp` 目录。
- 设备操作只在主线程，锁 + 已提交 RUN-PLAN + G0，零持久写。
- 禁 flash / erase / GPT / RPMB / eFuse / relock；禁 `oem debug readq >= 0xa0000000`。
- 本机编译结果只能作为加速诊断，不替代 CI 证据。

## 验收判据（可直接从现有通道读出）

- `0xF0B0` 读 `0x16`（保持），`0x10008` 读新内核哈希前缀。
- `0xF0B8`（`0x17`）落值，证明 `configure()` 真的进入。
- 随后 `0x18`/`0x19`、`0x1A`/`0x1B`、`0x1C`/`0x1D`、`0x1E`/`0x1F`/`0x20`、
  `0x21`/`0x22` 按计划语义给出下一步位置。

## 禁止事项

- 不改 Xcode、模拟器、任何本地编译依赖的存放位置。编译在本地盘，产物生成后立刻搬到 `/Volumes/Mobile/UniXNU-build/`。
- 不搬、不删用户自己的 `/tmp` 目录（`/tmp/sysimg`、`/tmp/ipsw7`、`/tmp/com.apple.mobileassetd`、`/tmp/aws-quick-real-test`、`/tmp/bb.b64`、`/tmp/legacy-debs`）。
- 设备操作只在主线程，锁 + 已提交 RUN-PLAN + G0，零持久写。
- 禁 flash / erase / GPT / RPMB / eFuse / relock；禁 `oem debug readq >= 0xa0000000`。
- 本机编译结果只能作为加速诊断，不替代 CI 证据。

## 运行纪律

- push 由主线程统一负责；每次推送后核对 `origin/codex/unixnu-ci-package-v2` 与本地 HEAD 一致。
- 设备动作仍受 RUN-PLAN/G0 与 `device_run_allowed=false` 约束。
