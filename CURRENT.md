# CURRENT — UniXNU Y35A

派生摘要。权威来源是 `LIVE-TARGET.md`、`STATE.md` 和
`docs/coordination/claude-codex-sync/LOG.md`。更新时间：2026-12-07T02:14:00Z。

## 任务状态

D1、D2、D3 均 `NOT_MET`。已上机二十一次，全部 RAM-only，零持久写。

## exp-21 结果

`boot3.img` `69a0963b`，内核 `89e4f262`，native `47731995603`，
package `47732883750`，head `1234841`，27 补丁。基线页 `7dadefba`（exp-20
候选页），候选页 `f2973839`。`0x73` 落、`0x71` 落、`0x72` 空、`0x6D` 空，
`0x6E/0x6F/0x70`、`0x66/0x67/0x68` 全空，整页无 panic 文本。

判读：`waitForMatchingService()` 在 1 秒上限下 35 秒内没有返回。exp-20 的
“1 秒超时后卡在 `service->release()`/`IOLog`”分支被 `0x72` 为空排除。
剩余候选：`LOCKWRITENOTIFY()`、`copyExistingServices()`、`setNotification()`、
`SLEEPNOTIFYTO()`、`notify->remove()`/`wait()`，或返回前被看门狗复位。

## 下一动作

exp-22：在 `IOService::waitForMatchingService()` 内部插桩，开关只在
`XNU_Y35A_A53` 目标构建生效。先离线设计、构建、审查，再单次上机。

## 仍然有效的环境规则

- Xcode 固定在 `/Applications/Xcode.app`（13 GiB，内置盘），禁止迁移、软链到
  外盘，也禁止把模拟器、SDK 或任何本地编译依赖搬到外盘。
- 内盘只做本机工作树和临时件；产物一生成就放
  `/Volumes/Mobile/UniXNU-build/artifacts/`。
- 本机编译结果不能替代 GitHub Actions 的正式证据。
