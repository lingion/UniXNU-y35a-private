# CURRENT — UniXNU Y35A

派生摘要。权威来源是 `LIVE-TARGET.md`、`STATE.md` 和
`docs/coordination/claude-codex-sync/LOG.md`。更新时间：
2026-12-08T12:35:00+08:00。

## 任务状态

D1、D2、D3 均 `NOT_MET`。已上机二十八次，全部 RAM-only，零持久写，`.device.lock`
已清除，`device_run_allowed=false`。`exp-28`（`ac3bd64`，`boot3.img` `ffecba60...`）
已由独立只读子代理 `47d9f505` 裁决为 `PASS-WITH-CAVEATS`（`H5 LATER_PANIC`）：

- GICv2 NS 物理定时器 PPI 19（`0xA1=19`, `0xA7=0x80001`, `0xAD=0xffffff7f`）
  成功触发 `ArmCpu::dispatch=43`、`ArmCpu::interrupt=43`、`timer_hits=43`、
  `rtclock_intr=43`。
- 系统推进至 `NativeSdcc::start(IOService*)`（完成 `card.resume`/`gptCheck`/
  `readSectors(0, 512)`），并于 `SHA256_Init + 0x24` 因 `_g_crypto_funcs == NULL`
  （`far=0x30`）触发 `Kernel data abort`。
- 冻结的 `exp28_analyze.py` 因 XNU `KNUF` paniclog 覆写 `0x100` `Y35ACIN2`
  报错退出（`1`），完整证据与 `LESSONS.md` 改进项已更新。

## 下一动作

提交推送 `exp-28` 证据闭环，随后基于 `_g_crypto_funcs == NULL` 与内核内置
`_ccsha256_di`/`_ccdigest_*` 设计 `exp-29`。

## 仍然有效的环境规则

- Xcode 固定在 `/Applications/Xcode.app`（13 GiB，内置盘），禁止迁移、软链到
  外盘，也禁止把模拟器、SDK 或任何本地编译依赖搬到外盘。
- 内盘只做本机工作树和临时件；产物一生成就放
  `/Volumes/Mobile/UniXNU-build/artifacts/`。
- 本机编译结果不能替代 GitHub Actions 的正式证据。
