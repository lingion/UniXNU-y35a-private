# CURRENT — UniXNU Y35A

派生摘要。权威来源是 `LIVE-TARGET.md`、`STATE.md` 和
`docs/coordination/claude-codex-sync/LOG.md`。更新时间：
2026-12-08T20:30:00+08:00。

## 任务状态

D1、D2、D3 均 `NOT_MET`。已上机二十九次，全部 RAM-only，零持久写，`.device.lock`
未持有，`device_run_allowed=false`。`exp-29`（`27132c2`，内核 `b255bce6...`）由独立
只读子代理 `ba9e1152` 裁决为 `PASS-WITH-CAVEATS`（主会话另行核实 CI `47989341267`
与 `48054339527` 在 `27132c2` 下 `conclusion=success`）：内置 `SHA256_Init` 回退
`0xBA=1` 消除 `_SHA256_Init+0x24` 崩溃，`rtclock_intr=50014`（集中于等待后 `1.001 s`
内），`IOFindBSDRoot` 找到 `md0`（`0x6E`/`0x6F`），`setconf()` 首次返回（`0x66`/`0x38`），
`vfs_mountroot()` 因内核 `__PRELINK_*` 为空、`_vfstbllist` 仅含 `nfs`/`devfs`/`routefs`
而对 HFSX `ramdisk-hfs.raw` 返回 `ENODEV (19)`（`0x68=0xef000013`），整页无 panic。

## 下一动作

提交并推送 `exp-29` 闭环后，基于仓库 prelink / HFS / APFS / TF root 机制设计
`exp-30` 解决 `vfs_mountroot()` `ENODEV (19)`。

## 仍然有效的环境规则

- Xcode 固定在 `/Applications/Xcode.app`（13 GiB，内置盘），禁止迁移、软链到
  外盘，也禁止把模拟器、SDK 或任何本地编译依赖搬到外盘。
- 内盘只做本机工作树和临时件；产物一生成就放
  `/Volumes/Mobile/UniXNU-build/artifacts/`。
- 本机编译结果不能替代 GitHub Actions 的正式证据。
