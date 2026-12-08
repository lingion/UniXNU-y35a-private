# UniXNU Y35A 状态

更新时间：2026-12-08T20:11:00+08:00。`device_run_allowed=true`（仅授权
`Y35A-EXP-20261208-29` 一次 RAM-only 启动，捕获后立即恢复 `false`）；已上机
二十八次（`.device.lock` 当前未持有），零持久写。D1、D2、D3 均 `NOT_MET`。

## 环境事实（已实测）

- 一切编译、单测、源码应用与静态检查均在 GitHub Actions 执行；本机仅存放
  工作树与 `/Volumes/Mobile/UniXNU-build/artifacts/` 产物。
- 连接设备 `efff9d92` 处于 `fastboot`（`lk2nd-msm8916`），等待推送 `BOUND`
  运行计划后上机一次。

## exp-29 当前阶段（`RUN-PLAN` / `BOUND`）

- 源码 `27132c2` 含 order 34 补丁 `native-y35a-corecrypto-digest-fallback-v1.patch`
  （`4ee48876...`），在 `g_crypto_funcs == NULL` 时由 `SHA256_*`/`SHA1*`
  回退内置 `ccsha256_di()`/`ccsha1_eay_di` 与 `ccdigest_*`。已通过 push
  检查、`unixnu-native-build`（`47989341267`，内核 `b255bce6...`）、
  `LINKED-GATE`（含 `ac3bd64`/`c77051a` 负对照）、`y35a-ci-package`
  （`48054339527`，`boot3.img` `3f4db4c7...` 29/29 OK）及支持 `KNUF` 页的
  `PROBE-GATE`。
- 已绑定 `evidence/run-plans/Y35A-EXP-20261208-29-run-plan.md`。

## 下一动作

1. 提交并推送 `exp-29` `BOUND` 计划、门禁与脚本到 `codex/unixnu-ci-package-v2`。
2. 主线程运行一次 `exp29_boot.py`、新进程 `exp29_capture.py` 与 `2>&1` 落盘的
   `exp29_analyze.py`。
3. 立即将 `device_run_allowed` 置回 `false`，完成 `RESULT.md` 与独立裁决。

## 禁止
flash、erase、GPT、RPMB、eFuse、relock、adb 数据操作、第二次 boot、
`oem debug readq >= 0xa0000000`、覆盖备份/LKG/账本。
