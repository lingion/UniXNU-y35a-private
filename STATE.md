# UniXNU Y35A 状态

更新时间：2026-12-08T12:23:00+08:00。`device_run_allowed=true`（仅授权
`Y35A-EXP-20261208-28` 一次 RAM-only 启动，捕获后立即恢复 `false`）；已上机
二十七次，`.device.lock` 当前未持有，零持久写。D1、D2、D3 均 `NOT_MET`。

## 环境事实（已实测）

- 一切编译、单测、源码应用与静态检查均在 GitHub Actions 执行；本机仅存放
  工作树与 `/Volumes/Mobile/UniXNU-build/artifacts/` 产物。
- 连接设备 `efff9d92` 处于 `fastboot`（`lk2nd-msm8916`），等待推送 `BOUND`
  运行计划后执行一次 RAM-only 启动。

## exp-28 当前阶段（`RUN-PLAN` / `BOUND`）

- 源码 `ac3bd64` 含 order 33 补丁
  `native-y35a-armcpu-gicv2-phys-timer-v1.patch`（`823d39cb...`）：GICv2
  启用 NS 物理定时器 PPI 19 并拆分内联汇编分号，已通过 push 检查、
  `unixnu-native-build`（`47981698450`，内核 `4a36da46...`）、`LINKED-GATE`
  反汇编与 `y35a-ci-package`（`47982949362`，`boot3.img` `ffecba60...`）校验。
- 已绑定 `evidence/run-plans/Y35A-EXP-20261208-28-run-plan.md`。

## 下一动作

1. 提交并推送 `exp-28` `BOUND` 运行计划、门禁与脚本到 `codex/unixnu-ci-package-v2`。
2. 主线程运行一次 `exp28_boot.py`、新进程 `exp28_capture.py` 与 `exp28_analyze.py`。
3. 立即将 `device_run_allowed` 置回 `false`，完成结果整理与独立裁决后进入
   `exp-29`。

## 禁止
flash、erase、GPT、RPMB、eFuse、relock、adb 数据操作、第二次 boot、
`oem debug readq >= 0xa0000000`、覆盖备份/LKG/账本。
