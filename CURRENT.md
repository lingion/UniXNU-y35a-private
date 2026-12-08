# CURRENT — UniXNU Y35A

派生摘要。权威来源是 `LIVE-TARGET.md`、`STATE.md` 和
`docs/coordination/claude-codex-sync/LOG.md`。更新时间：
2026-12-08T20:11:00+08:00。

## 任务状态

D1、D2、D3 均 `NOT_MET`。已上机二十八次，全部 RAM-only，零持久写，`.device.lock`
未持有。`exp-29`（`27132c2`，order 34 内置 `SHA256_*`/`SHA1*` 摘要回退）已通过
CI 构建（`47989341267`，内核 `b255bce6...`）、`y35a-ci-package`（`48054339527`，
`boot3.img` `3f4db4c7...` 29/29 OK）、`LINKED-GATE`（含 `ac3bd64`/`c77051a` 负对照）
与 `PROBE-GATE`（含 `KNUF` 页与 4 项负对照），当前 `Y35A-EXP-20261208-29-run-plan.md`
已 `BOUND`（`device_run_allowed=true`，仅授权一次 RAM-only 启动）。

## 下一动作

提交推送 `exp-29` `BOUND` 运行计划、门禁与脚本后执行一次 RAM-only 启动、捕获、
`2>&1` 解码并由独立子代理裁决。

## 仍然有效的环境规则

- Xcode 固定在 `/Applications/Xcode.app`（13 GiB，内置盘），禁止迁移、软链到
  外盘，也禁止把模拟器、SDK 或任何本地编译依赖搬到外盘。
- 内盘只做本机工作树和临时件；产物一生成就放
  `/Volumes/Mobile/UniXNU-build/artifacts/`。
- 本机编译结果不能替代 GitHub Actions 的正式证据。
