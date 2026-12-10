# UniXNU Y35A 状态

更新时间：2026-12-10T10:39:00+08:00。`device_run_allowed=false`（exp-31
第三十一次上机已完成：一次 boot+capture，页 `526471c4...` prefix
`787732273eaf8d99` 判等，`.device.lock` 已由 capture finally 删除；
exp-30 页 `0fdeb572...` 为本次 baseline，pre-boot 判等通过；用户永久
批准已登记 LOG）；三十一次全部 RAM-only，零持久写。D1、D2、D3 均
`NOT_MET`。

## 环境事实（已实测）

- 一切编译、单测、源码应用与静态检查均在 GitHub Actions 执行；本机仅存放
  工作树与 `/Volumes/Mobile/UniXNU-build/artifacts/` 产物。
- 官方上游同步至 `0ae5817`（20 子模块对齐）及 10 独立仓；参考
  `UniXNU-kenzo`（`cefdb82b`）、`hakios-xnu-kernel`（`e72c3edd`）已镜像。
- 设备 `efff9d92` 处于 `fastboot`（`lk2nd-msm8916`）。

## 当前进度（详见 LOG 与审计第四节）

- exp-30 CI 闭包完成，run plan BOUND 已落远端：三笔证据提交
  （`8b284a9`/`b3a1abf`/`0d05a0e`）随协作侧 exp-31 提交一并推送，
  GitHub API 分支头判等本地 HEAD `a5153b3`；新头 validation
  run `48393509551` success。
- pin head `925773a` 三 run success（validation `48339915769`、native
  `48345783934`、package `48355389425`）；PROBE-GATE 与 LINKED-GATE
  双门禁 rc=0（SHARED 26846）；binding `b6a0ca66...` 离线复演通过。
- exp-30 输入自 `0d05a0e` 至 `a5153b3` diff 为空，引脚锚定 pin head blob；
  TF 三缺口归 exp-31 及 TF 主线（`6c0da75`）。
- exp-31 上机完成（head `0ab783b`，native `48378178888`、package
  `48383605424`）：rate=1521.5 Hz `irq_storm=False`（exp-30 为
  49965.9 Hz），0x6B=191956（约 10 ms），vfs_mountroot ok/err 双零
  （exp-30 为 ENODEV 即返），sha256_fb=0（minicrypto 生效）。缺槽
  0x61/0x63 根因已闭环：GICv2 条件路径未达，非仪器丢失；解码器契约
  修订（`49a6148`，19+19 测试 OK）后 rc=0。证据 `2a94d07`/`4926f04`，
  LESSONS `538429d`。风暴归因待独立裁决：本 run minicrypto 与 HFS root
  两变量同时入链，非单变量对照。

## 下一动作

1. exp-30 独立裁决三报告回收复核（协作侧持有）；exp-31 结果供其裁决输入。
2. 风暴归因需单变量实验（exp-30b 或按裁决拆分 minicrypto/HFS 两变量）；
  vfs_mountroot 27 s 未返回是新观察点，入下一候选设计。

本地提交自主；push 与上机仍受用户批准与 `device_run_allowed=false` 约束。

## 禁止

flash、erase、GPT、RPMB、eFuse、relock、adb 数据操作、`device_run_allowed=false`
期间任何上机、`oem debug readq >= 0xa0000000`、覆盖备份/LKG/账本。