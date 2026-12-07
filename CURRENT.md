# CURRENT — UniXNU Y35A

派生摘要。权威来源是 `LIVE-TARGET.md`、`STATE.md` 和
`docs/coordination/claude-codex-sync/LOG.md`。更新时间：
2026-12-08T00:35:00+08:00。

## 任务状态

D1、D2、D3 均 `NOT_MET`。已上机二十四次，全部 RAM-only，零持久写。exp-24
已完成一次授权上机并判为 T0；当前禁止新设备操作。

## exp-24 结果

native `47828253307`、package `47830306968`，两者 head `d947421`，均
`success`。zip SHA `c9f7db9e…` 与 CI digest 逐字节一致，29/29 内容 OK。
`boot3.img` `d0f9d2d6…`，`kernel.macho` `bd535d06…`，
`KERNEL_PREFIX=bd535d06165e8d72`。候选页 `e57dc198…` 前缀一致，保留槽全空。

`0x86=0`，判定 T0：`rtclock_intr()` 从未执行。`0x80` 与 `0x81` 落，`0x8A=-1`，
`0x82` 与 `0x7F` 空；线程永久等待。`0x8B/0x8C/0x8D/0x8F` 是内联汇编缺陷产生的
线程指针值，不参与 T0 判决。exp-23 的 S2 停点由此收窄。

## 下一动作

exp-25 离线设计双线推进：修复 `mrs` 寄存器探针，并打 ArmCpu/GIC 定时器路由。
区分 INTID 27、物理 PPI 30 与虚拟 PPI 20。提交 BOUND run plan 前禁止设备
操作；CI 通过后才有资格申请新的一次 boot。

## 仍然有效的环境规则

- Xcode 固定在 `/Applications/Xcode.app`（13 GiB，内置盘），禁止迁移、软链到
  外盘，也禁止把模拟器、SDK 或任何本地编译依赖搬到外盘。
- 内盘只做本机工作树和临时件；产物一生成就放
  `/Volumes/Mobile/UniXNU-build/artifacts/`。
- 本机编译结果不能替代 GitHub Actions 的正式证据。
