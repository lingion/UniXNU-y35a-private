# UniXNU Y35A 状态

更新时间：2026-12-08T10:40:00+08:00。`device_run_allowed=false`；已上机
二十六次，`.device.lock` 未持有，零持久写。D1、D2、D3 均 `NOT_MET`。

## 环境事实（已实测）

- Xcode 在内置盘 `/Applications/Xcode.app`，本机不编译、不运行 UniXNU 测试、
  `apply --check` 或 `git diff --check`，一切校验、编译与打包均在 GitHub
  Actions 执行。CI 产物下载放 `/Volumes/Mobile/UniXNU-build/artifacts/`。
- 连接设备 `efff9d92` 处于 `fastboot`（`lk2nd-msm8916`）。

## 独立裁决与根因定位

- exp-26 独立裁决 `PASS-WITH-CAVEATS`，主 verdict `GIC_INIT_OK_NO_IRQ_DISPATCH`。
- 参考仓库与 `exp-26` 反汇编证实 `Y35A` 实际走 `GICv2` 分支（`gGicV2=1`），
  `0x9C/0x9D/0x95` 为 0 是因为未进入 GICv3 分支；同时发现 `XNU` 使用
  `CNTP`（INTID 19）而 `GicV2.h` 解析/启用 `CNTV`（INTID 20）。

## exp-27 当前状态（只观测不改语义）

- 新增 order 32 补丁 `patches/xnu/native-y35a-armcpu-exp27-irq-probe-v1.patch`
  （`dce8c9db…`），使用 `0xA0..0xB9` 观测 GICv2 `ISENABLER0`、`CTLR`、
  `PMR`、`IGROUPR0`、`ICFGR1`、`IPRIORITYR4/5`、`ITARGETSR4/5`、`DAIF`、
  `CNTP_CVAL_EL0`、`CNTPCT_EL0`、`ISPENDR0`、`ISACTIVER0`、`GICC_HPPIR/RPR`
  与 `ArmCpu::dispatch()` 计数。
- 已更新 `manifest` 与 `provenance`（`6cb62742…`），尚未提交推送与运行 CI。

## 下一动作

1. 提交并推送 `exp-27` 源码与 pin 提交到 `codex/unixnu-ci-package-v2`。
2. 触发 `unixnu-native-build` 与 `y35a-ci-package`（同 SHA），下载产物并
   核对反汇编全部 `0xA0..0xB9` 槽位与 SHA-256 闭包。
3. 提交 `BOUND` 运行计划后再行申请一次 `G0+download+boot`。

## 禁止
flash、erase、GPT、RPMB、eFuse、relock、adb 数据操作、第二次 boot、
`oem debug readq >= 0xa0000000`、覆盖备份/LKG/账本。
