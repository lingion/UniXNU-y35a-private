# UniXNU 实时目标

更新时间：2026-12-06T11:00:00Z。唯一目标仍是让 iOS 12.4.1 在 vivo Y35A 真机启动并可交互。D1、D2、D3 均 NOT_MET。

## 当前阶段：平台专家已完整配置并注册服务，之后静默挂起

已上机十一次，全部 RAM-only、零持久写。最近一次 `Y35A-EXP-20261206-11`：

- PRNG fallback 生效：`0xF118`（槽 `0x23`）读 `0x23`，`0xF120`（槽 `0x24`）
  读 `0x24`，`_lck_mtx_lock` 空指针故障消失。
- `ArmDTPlatform::configure()` 完整执行：`0xF0B8`=`0x17`，`0xF0C8`=`0x19`，
  `0xF0D8`=`0x1B`，`0xF0E8`=`0x1D`，`0xF100`=`0x20`，`0xF108`=`0x21`，
  `0xF110`=`0x22`（`registerService()` 返回）。
- `0xF200`（槽 `0x40`）也落值，说明已走到 exp-07 的 s2r guard。
- `0x10008` 读 `ae8a124248924ec8`，`0x74` 起无
  `Unable to find driver for this platform`。
- panic 页没有 `KNUF` EPH、没有 panic 文本；设备约 35 秒后被 APCS 看门狗
  复位回 fastboot。这是挂起，不是崩溃。

## 根因状态

PRNG 空锁已解决（HACK：无 provider 时走 `read_frandom`）。当前不知道挂起
位置：`0x16` 之后到 `bsd_init`/`vm_pageout` 之间没有任何观察槽。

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
