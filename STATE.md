# UniXNU Y35A 状态

更新时间：2026-12-09T23:13:00+08:00。`device_run_allowed=false`；已上机
二十九次（`Y35A-EXP-20261208-29` 已裁决为 `PASS-WITH-CAVEATS`），零持久写，
`.device.lock` 不存在。D1、D2、D3 均 `NOT_MET`。

## 环境事实（已实测）

- 一切编译、单测、源码应用与静态检查均在 GitHub Actions 执行；本机仅存放
  工作树与 `/Volumes/Mobile/UniXNU-build/artifacts/` 产物。
- 官方上游同步至 `0ae5817`（20 子模块对齐）及 10 独立仓；参考
  `UniXNU-kenzo`（`cefdb82b`）、`hakios-xnu-kernel`（`e72c3edd`）已镜像。
- 设备 `efff9d92` 处于 `fastboot`（`lk2nd-msm8916`）。

## 当前进度（详见 LOG 与审计第四节）

- exp-30 拆分修订定稿（`ece4934`）：唯一变量 15 处汇编分号修复，
  H-EXP30-ASM 对 H-A1/H-A2；minicrypto+HFS 移入 exp-31（order 36）。
- exp-30 候选 CI 侧准备完成（本地提交）：`b1fa807` 七仪器槽观测补丁入链
  order 35 + 契约 19 用例 TDD 红绿 + manifest/provenance 重绑；`2c00651`
  validation pytest 29 扩 30 文件与 minicrypto 口径修正；`225edf5`
  run plan 草案（DRAFT，四项 ruling 入档）。
- 全套本机 4 failed 664 passed 73 skipped，4 失败均本地环境性，CI 预期绿。
- TF 三缺口（card-detect 恒真、gpt_ok 名实不符、UUID/eMMC 回退未绑定）
  归 exp-31 及 TF 主线（`6c0da75`）。

## 下一动作

1. 用户批准推送后以真实 CI run 验证 30 文件列表与哈希闭包，run plan
   填真实 CI 证据后升 BOUND。
2. BOUND 且批准后按 run plan 执行一次 G0+download+boot；裁决进 exp-31，
   风暴未解释则插 exp-30b。

本地提交自主；push 与上机仍受用户批准与 `device_run_allowed=false` 约束。

## 禁止

flash、erase、GPT、RPMB、eFuse、relock、adb 数据操作、`device_run_allowed=false`
期间任何上机、`oem debug readq >= 0xa0000000`、覆盖备份/LKG/账本。