# UniXNU Y35A 状态

更新时间：2026-12-10T15:36:00+08:00。`device_run_allowed=false`，双锁
absent，零新设备操作；三十一次上机全部 RAM-only 零持久写。D1、D2、D3
均 `NOT_MET`。exp-30b 设计定稿 rev6.9 + 观测补丁 v1（sha `6f2757a7...`）
+ 契约测试 37 用例已落库推送，本地与远端同步至 `69eb589`（gh api sha
判等）。CI 文本门已修（五红日志规范化），修后四个 validation run 全
success（最新 48495599725）。四域实现链 workflow（manifest 变体/解码器
契约/package+CI 接线/native 验证器）后台进行中；9 红为待实现项，10
skip 待 manifest 落地解锁。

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

1. workflow 四域回收→主线程复核（pytest 真实分布/主链 0..37 零改动/
  补丁 sha 判等/域越界）→整合拆笔提交推送→native/package/validation
  三 run 回收。
2. prefix 从 CI 产物哈希闭包回填（常量/解码器/run plan 三处同批+68 页
  重生成），回填前 gate 不记绿；双门禁 rc0+binding 闭包+协作 READY→
  run plan 升 BOUND→G0 后一次上机。vfs_mountroot 27 s 未返回观察点
  已入 exp-30b 设计出口快照域（0xBE/0xBF/0xC1）。

本地提交自主；push 已获用户永久批准（LOG 有裁决），上机仍受
BOUND run plan+G0 与 `device_run_allowed=false` 约束。

## 禁止

flash、erase、GPT、RPMB、eFuse、relock、adb 数据操作、`device_run_allowed=false`
期间任何上机、`oem debug readq >= 0xa0000000`、覆盖备份/LKG/账本。