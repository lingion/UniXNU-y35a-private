# CURRENT — UniXNU Y35A

派生摘要。权威来源是 `LIVE-TARGET.md`、`STATE.md` 和
`docs/coordination/claude-codex-sync/LOG.md`。更新时间：
2026-12-08T11:31:00+08:00。

## 任务状态

D1、D2、D3 均 `NOT_MET`。已上机二十七次，全部 RAM-only，零持久写。`exp-27`
（`ac070b22c2df2616`，BOUND commit `829eb70`）已完成单次上机与抓页，
`.device.lock` 已释放，`device_run_allowed=false`。

## exp-27 实测结论

独立只读裁决 `1e0a3723` 为 `PASS-WITH-CAVEATS`，确认主结论
`CONFIRMED_PPI19_MASKED`：
- 设备使用 GICv2（`0xA2=1`），当前读取 DT virtual timer 描述符 `armcpu_timer_intid=20`（`0xA1`）。
- `GICD_ISENABLER0=0x100001`（`0xA7`）只开启了 PPI 20 与 INTID 0，而将 PPI 19
  保持屏蔽；`GICD_ICFGR1=0xfffffdff`（`0xAD`）只清除了 PPI 20 边沿位而保持 PPI 19
  为边沿触发。
- `DAIF=0x200`（`I=0`）、`GICD_CTLR=1`、`GICC_CTLR=1`、`GICC_PMR=0xf0` 均已开启，
  等待点实测 `CNTPCT_EL0 - CNTP_CVAL_EL0 = +277641` 且 `GICD_ISPENDR0=0x80000`
  （bit 19 正在挂起），`GICC_HPPIR=0x3ff` 证实在进入 `wfi` 前 PPI 19 已被分发器锁住，
  导致 `ArmCpu::dispatch=0` 与 `rtclock_intr=0`。

## 下一动作

对 `exp-27` 进行独立裁决与 `LEARN` 归档，随即进入 `exp-28` 设计与 CI 构建：
将 Y35A GICv2 定时器从误配的 virtual PPI 20（`armcpuVirtualTimerInterrupt`）
修正为物理定时器 PPI 19（包含 `GICD_ICFGR1` 电平触发、`GICD_ISENABLER0` bit 19
使能及 `ArmCpu::interrupt()` 分发），同时清理既有 `enableGic` 内联汇编中的分号风险。

## 仍然有效的环境规则

- Xcode 固定在 `/Applications/Xcode.app`（13 GiB，内置盘），禁止迁移、软链到
  外盘，也禁止把模拟器、SDK 或任何本地编译依赖搬到外盘。
- 内盘只做本机工作树和临时件；产物一生成就放
  `/Volumes/Mobile/UniXNU-build/artifacts/`。
- 本机编译结果不能替代 GitHub Actions 的正式证据。
