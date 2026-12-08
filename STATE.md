# UniXNU Y35A 状态

更新时间：2026-12-08T11:28:00+08:00。`device_run_allowed=true`（仅授权
`exp-27` 单次 RAM-only `G0+download+boot`，需在提交推送 BOUND 计划后执行）；
已上机二十六次，`.device.lock` 未持有，零持久写。D1、D2、D3 均 `NOT_MET`。

## 环境事实（已实测）

- 一切编译、单测、源码应用与静态检查均在 GitHub Actions 执行；本机仅存放
  工作树与 `/Volumes/Mobile/UniXNU-build/artifacts/` 产物。
- 连接设备 `efff9d92` 处于 `fastboot`（`lk2nd-msm8916`）。

## exp-27 镜像与门禁（全部通过）

- native head `c77051a`：push 验证全绿，native run `47975703174` 成功
  （`kernel.macho` SHA `ac070b22c2df2616...`，`12,903,728` B）。
- package run `47977353978` 成功，`29/29 OK`，`boot3.img` SHA `259d915e...`
  （`56,137,728` B），魔数前缀 `ac070b22c2df2616` 一致。
- `LINKED-GATE` 反汇编与负对照通过：槽 `0xA0..0xB9` 唯一落位，含独立
  `isb` 与 `mrs CNTPCT_EL0`，拒绝 `2fb7f26` 与乱序写槽。

## 下一动作

1. 提交推送 `BOUND` 计划、门禁记录与 `exp-27` 脚本至 `origin`。
2. 执行 `exp27_boot.py` 与独立 `exp27_capture.py`，完成后重置 `device_run_allowed=false`。
3. 运行 `exp27_analyze.py`，独立裁决与 `LEARN` 后进入 `exp-28`（GICv2 PPI 19 修复）。

## 禁止
flash、erase、GPT、RPMB、eFuse、relock、adb 数据操作、第二次 boot、
`oem debug readq >= 0xa0000000`、覆盖备份/LKG/账本。
