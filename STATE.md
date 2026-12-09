# UniXNU Y35A 状态

更新时间：2026-12-09T22:25:00+08:00。`device_run_allowed=false`；已上机
二十九次（`Y35A-EXP-20261208-29` 已裁决为 `PASS-WITH-CAVEATS`），零持久写，
`.device.lock` 不存在。D1、D2、D3 均 `NOT_MET`。

## 环境事实（已实测）

- 一切编译、单测、源码应用与静态检查均在 GitHub Actions 执行；本机仅存放
  工作树与 `/Volumes/Mobile/UniXNU-build/artifacts/` 产物。
- 官方 `UniXNU` 上游已本地同步至 `0ae5817`（20 个子模块匹配远端 HEAD）及
  10 个独立仓；外部参考 `UniXNU-kenzo`（`cefdb82b`）与 `hakios-xnu-kernel`
  （`e72c3edd`）已镜像至本机。
- 设备 `efff9d92` 处于 `fastboot`（`lk2nd-msm8916`），`device_run_allowed=false`。

## 2026-12-09 审计、exp-30 拆分修订与 CI 绑定收敛（详见审计第四节）

- 审计与 exp-30 REFERENCE/DESIGN 已交付；拆分修订落地（`ece4934`）：
  exp-30 唯一变量 15 处汇编分号修复，H-EXP30-ASM 对 H-A1（DECREMENTER_MIN
  =0xA）/H-A2（GICv2 PPI19 电平），7 新仪器槽；minicrypto+HFS 移入 exp-31，
  前置门禁为 exp-30 已裁决且风暴已解释。
- 解码器契约 TDD 入 CI（`02c9d52`）；validation pytest 7 扩至 29 文件
  （`1362654`）、孤儿契约 30 条守卫（`71e6e89`）、arm driver 存在性守卫
  （`6cfd648`）、combined_root_control 守卫修复（`9e86123`）。全套本机
  4 failed 643 passed 75 skipped，4 失败均本地环境性，CI 预期绿。
- 审计补记 TF 三缺口实物复核（`6c0da75`）：card-detect 恒真无消费者、
  `native_sdcard_gpt_ok` 实为 sector0 读成功、TF UUID 与 eMMC 回退未绑定。

## 下一动作

1. exp-30 候选 CI 侧准备：7 仪器槽补丁与运行计划草案，构建门禁全在 Actions。
2. 用户批准推送后以真实 CI run 验证 29 文件列表与哈希闭包。
3. exp-30 裁决后按门禁进 exp-31；风暴未解释则插 exp-30b。

本地提交自主；push 与上机仍受用户批准与 `device_run_allowed=false` 约束。

## 禁止

flash、erase、GPT、RPMB、eFuse、relock、adb 数据操作、`device_run_allowed=false`
期间任何上机、`oem debug readq >= 0xa0000000`、覆盖备份/LKG/账本。
