# CURRENT — UniXNU Y35A

派生摘要。权威来源是 `LIVE-TARGET.md`、`STATE.md` 和
`docs/coordination/claude-codex-sync/LOG.md`。更新时间：2026-12-07T04:25:00Z。

## 任务状态

D1、D2、D3 均 `NOT_MET`。已上机二十二次，全部 RAM-only，零持久写。

## exp-22 结果

`boot3.img` `7e3eb931`，内核 `5a38a388`，native `47743097435`，
package `47745355488`，head `cbb0c27`，28 补丁。基线页 `f2973839`（exp-21
候选页），候选页 `872c097e`。`0x74`、`0x75`、`0x76` 落，`0x77..0x7A` 全空；
`0x71`/`0x73` 落，`0x72` 空，`0x6D` 空。两页差 12 字节，无 panic 文本。

判读（R4）：通知锁已获得，`copyExistingServices()` 返回空，
`setNotification()` 返回非空，`SLEEPNOTIFYTO()` 没有返回。反汇编显示 `0x77`
的 store 在 `_IORecursiveLockSleepDeadline` 的 `bl` 返回之后，线程停在
`lck_mtx_sleep_deadline` 内部，1 秒 deadline 没有唤醒它。
`_IORecursiveLockUnlock` 无睡眠路径。

时间：boot 04:08:18Z，重新枚举 04:08:52Z，约 34 s，首次有明确复位时间戳。

## 下一动作

exp-23：在 `IORecursiveLockSleepDeadline` 前后加槽位（`0x7B` 起），同一 boot
内用 `mach_absolute_time()` 忙等对照，区分时间基冻结、deadline 计算错误和
定时器中断不投递。先离线设计、构建、审查，再单次上机。

## 仍然有效的环境规则

- Xcode 固定在 `/Applications/Xcode.app`（13 GiB，内置盘），禁止迁移、软链到
  外盘，也禁止把模拟器、SDK 或任何本地编译依赖搬到外盘。
- 内盘只做本机工作树和临时件；产物一生成就放
  `/Volumes/Mobile/UniXNU-build/artifacts/`。
- 本机编译结果不能替代 GitHub Actions 的正式证据。
