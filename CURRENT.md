# CURRENT — UniXNU Y35A

派生摘要。权威来源是 `LIVE-TARGET.md`、`STATE.md` 和
`docs/coordination/claude-codex-sync/LOG.md`。更新时间：
2026-12-08T04:05:00+08:00。

## 任务状态

D1、D2、D3 均 `NOT_MET`。已上机二十六次，全部 RAM-only，零持久写。exp-26
已完成一次授权上机并判为 `GIC_INIT_OK_NO_IRQ_DISPATCH`；当前禁止新设备
操作。

## exp-26 结果

native `47893970778`、package `47896670848`，两者 head `ea91a847…`，均
`success`。`boot3.img` `c9fd7e16…`，`kernel.macho` `094b1c5005395eb9…`，
`KERNEL_PREFIX=094b1c5005395eb9`。候选页 `315223cc…` 前缀一致，保留槽
`0x83/0x84/0x85/0x87` 全为 0，无 panic。

`0x96=1`、`0x97=0`、`0x98=1`、`0x99=0`、`0x9A..0x9D=0`、`0x9E=1`、
`0x9F=1`；`0x90..0x95` 与 `0x86` 全为 0，判定
`GIC_INIT_OK_NO_IRQ_DISPATCH`。`0x8B=5`、`0x8F=5`、`0x8D` 非零，
`0x8C=0`。exp-24 槽继续显示等待入口落、`assert_wait_deadline()` 返回
`THREAD_WAITING`。

## 下一动作

exp-27 离线设计 `enableGic()` 后置中断区分探针：GIC timer enable、CPU
interface、PPI target/priority/group、PSTATE mask、CNTP_CVAL 与 pending
状态。新槽优先使用 `0xA0` 以后，先不改驱动语义。提交 BOUND run plan 前
禁止设备操作；CI 通过后才有资格申请新的一次 boot。

## 仍然有效的环境规则

- Xcode 固定在 `/Applications/Xcode.app`（13 GiB，内置盘），禁止迁移、软链到
  外盘，也禁止把模拟器、SDK 或任何本地编译依赖搬到外盘。
- 内盘只做本机工作树和临时件；产物一生成就放
  `/Volumes/Mobile/UniXNU-build/artifacts/`。
- 本机编译结果不能替代 GitHub Actions 的正式证据。
