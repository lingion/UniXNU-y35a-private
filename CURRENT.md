# CURRENT — UniXNU Y35A

派生摘要。权威来源是 `LIVE-TARGET.md`、`STATE.md` 和
`docs/coordination/claude-codex-sync/LOG.md`。更新时间：
2026-12-08T11:28:00+08:00。

## 任务状态

D1、D2、D3 均 `NOT_MET`。已上机二十六次，全部 RAM-only，零持久写。当前
`exp-27` 已通过 Actions 构建与打包（`47975703174` / `47977353978`）、
`LINKED-GATE` 反汇编与负对照验证、以及 `PACKAGE-GATE` 29/29 哈希校验，
`RUN-PLAN` 已设为 `BOUND`，准备提交推送至 `origin/codex/unixnu-ci-package-v2`
并执行唯一一次 RAM-only 上机与抓页。

## exp-27 已绑定闭包（head `c77051a3`）

- order 32 补丁：`patches/xnu/native-y35a-armcpu-exp27-irq-probe-v1.patch`（`01d94f6e...`）
- 内核：`kernel/mach.development.t7001.unstripped`（`ac070b22c2df2616...`，`12,903,728` B）
- 镜像：`/Volumes/Mobile/UniXNU-build/artifacts/47977353978/boot3.img`（`259d915e...`，`56,137,728` B）
- 前缀：`ac070b22c2df2616`（已核对 `boot3.img` `Y35AXNU1@0xa68+8`）
- 门禁与脚本：`evidence/gates/2026-12-08T0326Z-exp27/GATES.md`、
  `evidence/device-runs/Y35A-EXP-20261208-27/{exp27-binding.json,exp27_boot.py,exp27_capture.py,exp27_analyze.py}`、
  `evidence/run-plans/Y35A-EXP-20261208-27-run-plan.md`

## 下一动作

提交推送 `BOUND` 计划并确认与 `c77051a..HEAD` 无源码/CI 改动；随后执行单次
`G0+download+boot`、`exp27_capture.py`、`exp27_analyze.py` 及独立裁决，进入 `exp-28`。

## 仍然有效的环境规则

- Xcode 固定在 `/Applications/Xcode.app`（13 GiB，内置盘），禁止迁移、软链到
  外盘，也禁止把模拟器、SDK 或任何本地编译依赖搬到外盘。
- 内盘只做本机工作树和临时件；产物一生成就放
  `/Volumes/Mobile/UniXNU-build/artifacts/`。
- 本机编译结果不能替代 GitHub Actions 的正式证据。
