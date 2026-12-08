# UniXNU Y35A 状态

更新时间：2026-12-08T11:00:00+08:00。`device_run_allowed=false`；已上机
二十六次，`.device.lock` 未持有，零持久写。D1、D2、D3 均 `NOT_MET`。

## 环境事实（已实测）

- 本机不编译、不运行 UniXNU 测试、`apply --check` 或 `git diff --check`，
  一切校验、编译与打包均在 GitHub Actions 执行。CI 产物下载放
  `/Volumes/Mobile/UniXNU-build/artifacts/`。
- 连接设备 `efff9d92` 处于 `fastboot`（`lk2nd-msm8916`）。

## 独立裁决与根因定位

- exp-26 独立裁决 `PASS-WITH-CAVEATS`，主 verdict `GIC_INIT_OK_NO_IRQ_DISPATCH`。
- 参考核查证实 `Y35A` 走 `GICv2` 分支（`gGicV2=1`），`XNU` 使用
  `CNTP`（INTID 19）而 `GicV2.h` 解析/启用 `CNTV`（INTID 20）。

## exp-27 当前状态（只观测不改语义）

- 首版 `47973365994`（`2fb7f26`）在 `LINKED-GATE` 反汇编查出 `0xB5` 因
  `"isb; mrs"` 分号注释被 Clang 忽略 `mrs CNTPCT_EL0`，已取消打包 run
  `47974521937` 并拆分为独立 `__asm__ volatile`。
- 已更新 order 32 补丁（`01d94f6e…`）、`provenance`（`7091605e…`）、
  `manifest` 与 `docs/sop/LESSONS.md`。

## 下一动作

1. 提交推送修复提交至 `codex/unixnu-ci-package-v2`。
2. 重新执行 `unixnu-native-build` 与 `y35a-ci-package`，确认反汇编含全部
   三条 `mrs` 与 `0xA0..0xB9` 槽位。
3. 提交 `BOUND` 运行计划并完成一次 `G0+download+boot` 与独立裁决。

## 禁止
flash、erase、GPT、RPMB、eFuse、relock、adb 数据操作、第二次 boot、
`oem debug readq >= 0xa0000000`、覆盖备份/LKG/账本。
