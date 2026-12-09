# UniXNU Y35A 状态

更新时间：2026-12-10T03:20:00+08:00。`device_run_allowed=false`；已上机
二十九次（`Y35A-EXP-20261208-29` 已裁决为 `PASS-WITH-CAVEATS`），零持久写，
`.device.lock` 不存在。D1、D2、D3 均 `NOT_MET`。

## 环境事实（已实测）

- 一切编译、单测、源码应用与静态检查均在 GitHub Actions 执行；本机仅存放
  工作树与 `/Volumes/Mobile/UniXNU-build/artifacts/` 产物。
- 官方上游同步至 `0ae5817`（20 子模块对齐）及 10 独立仓；参考
  `UniXNU-kenzo`（`cefdb82b`）、`hakios-xnu-kernel`（`e72c3edd`）已镜像。
- 设备 `efff9d92` 处于 `fastboot`（`lk2nd-msm8916`）。

## 当前进度（详见 LOG 与审计第四节）

- exp-30 CI 闭包完成，run plan 升 BOUND：pin head `925773a` 经用户批准推送，
  三 run success（validation `48339915769`、native `48345783934`、
  package `48355389425`）；PROBE-GATE 与 LINKED-GATE 双门禁 rc=0（SHARED 26846）。
- `exp30-binding.json`（`b6a0ca66...`）生成并离线复演 boot 全部校验分支通过；
  提交 `8b284a9`、`b3a1abf` 本地未推送，领先 origin 两笔。
- 分支头被协作者 exp-31 工作推进至 `0ab783b`；exp-30 输入锚定 pin head blob，
  相关文件 diff 为空，隔离裁决入 run plan Rulings 第 5 条。
- TF 三缺口（card-detect 恒真、gpt_ok 名实不符、UUID/eMMC 回退未绑定）
  归 exp-31 及 TF 主线（`6c0da75`）。

## 下一动作

1. 用户批准后推送本地两笔证据提交与状态同步。
2. BOUND 版 run plan 推送且用户明确批准后，一次 G0+download+boot →
   capture → 解码 → 独立裁决；裁决进 exp-31，风暴未解释则插 exp-30b。

本地提交自主；push 与上机仍受用户批准与 `device_run_allowed=false` 约束。

## 禁止

flash、erase、GPT、RPMB、eFuse、relock、adb 数据操作、`device_run_allowed=false`
期间任何上机、`oem debug readq >= 0xa0000000`、覆盖备份/LKG/账本。