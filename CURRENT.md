# CURRENT — UniXNU Y35A

派生摘要。权威来源是 `LIVE-TARGET.md`、`STATE.md` 和
`docs/coordination/claude-codex-sync/LOG.md`。更新时间：
2026-12-08T02:28:00+08:00。

## 任务状态

D1、D2、D3 均 `NOT_MET`。已上机二十五次，全部 RAM-only，零持久写。exp-25
已完成一次授权上机并判为 `ROUTE_NOT_REACHED`；当前禁止新设备操作。

## exp-25 结果

native `47879446244`、package `47883658838`，两者 head `5926b80b…`，均
`success`。`boot3.img` `514285ae…`，`kernel.macho` `d446098345e9011198…`，
`KERNEL_PREFIX=d446098345e90111`。候选页 `ed3539e5…` 前缀一致，保留槽全空，
无 panic。

`0x90..0x95` 全为 0，判定 `ROUTE_NOT_REACHED`：无 IRQ 进入 ArmCpu dispatch，
控制流也没有到达 `enableGic()` 中的 `0x95`。exp-24 槽继续显示等待入口落、
`assert_wait_deadline()` 返回 `THREAD_WAITING`、`0x86=0`。

## 下一动作

exp-26 离线设计完整 ArmCpu 初始化链探针：`start()`、`skipGic`、
`prepareGic()`、`mapGic()`、每条 false 返回路径、`IOCPU::start()` 和
`enableGic()`。同时修复 `mrs` 寄存器探针，区分 INTID 27、物理 PPI 30 与虚拟
PPI 20。提交 BOUND run plan 前禁止设备操作；CI 通过后才有资格申请新的一次
boot。

## 仍然有效的环境规则

- Xcode 固定在 `/Applications/Xcode.app`（13 GiB，内置盘），禁止迁移、软链到
  外盘，也禁止把模拟器、SDK 或任何本地编译依赖搬到外盘。
- 内盘只做本机工作树和临时件；产物一生成就放
  `/Volumes/Mobile/UniXNU-build/artifacts/`。
- 本机编译结果不能替代 GitHub Actions 的正式证据。
