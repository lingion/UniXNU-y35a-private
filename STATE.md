# UniXNU Y35A 状态

更新时间：2026-12-10T20:20:00+08:00。`device_run_allowed=false`，双锁
absent，零新设备操作；三十一次上机全部 RAM-only 零持久写。D1、D2、D3
均 `NOT_MET`。exp-30b 设计现行 rev6.11（条款 A 入判据+条款 B 三方裁决
撤回降 §8 信息性登记，补丁与发布协议零改动，sha `6f2757a7...`）。真
prefix `9d63edf8680cdc46` 已从 CI native run 48529967159 三层哈希判等
取得并三处同批回填（解码器常量/PAGE_CONTRACTS/run plan），占位显式红
已转绿。条款 A（0x6A<=0x86）TDD 红绿闭环：77 负例 rc3、79 等号页恒
rc0，夹具两处物理不可能载荷修复（断言零改动），全套 175 passed。本地
HEAD=`6e31456`（dd5e072/b5a816c/6e31456 三笔+本协调笔待推送，永久批准
覆盖）；93MB disasm 未跟踪不入库。

## 环境事实（已实测）

- 一切编译、单测、源码应用与静态检查均在 GitHub Actions 执行；本机仅
  存放工作树与 `/Volumes/Mobile/UniXNU-build/artifacts/` 产物。
- 官方上游同步至 `0ae5817`（20 子模块对齐）及 10 独立仓；参考
  `UniXNU-kenzo`（`cefdb82b`）、`hakios-xnu-kernel`（`e72c3edd`）已镜像。
- 设备 `efff9d92` 处于 `fastboot`（`lk2nd-msm8916`）。

## 当前进度（详见 LOG 2026-12-10 20:20 条目）

- 29b5737 头 CI 已回收：native 48529967159 success（kernel_sha256=
  9d63edf8680cdc46...，size 12903840，三层判等）、tf/package success、
  validation 唯一红=占位 prefix 显式红（回填后此红应消失，待新头
  run 验证）。
- 条款 B 撤回三方一致（18778 反例+主线程独立实读 patched 宿主源+
  58622 作废原 HOLDS 签核重签 READY）；69 页矩阵已按真 prefix 重生成
  （--check 0 失败，SHA256SUMS 69/69 OK，文件哈希 fd4ebf5b...），20 页
  载荷修复同型，63 负例维持 rc3。
- 主链 order 38 append 观测补丁，0..37 零改动；变体链 0..36 落地，
  0..35 对 pin blob 判等；两链 static pin=d1e655e5...，provenance
  789939e8.../169b7a47...，audit 两链 source-bound-verified。
- 历史闭包：pin head `925773a` 三 run success；exp-31 上机完成
  rate=1521.5 Hz 非风暴，vfs_mountroot 双零；风暴归因待 exp-30b
  单变量对照裁决。

## 下一动作

1. 本协调笔 commit+四笔 push+gh api sha 判等→发 sha 三方（58622 干净
   抽取复跑记 rev6.11 增量 READY）→新头 validation/tf/package run 回收
   （占位红应消失）。
2. gates 测试落库（18778 repo-draft 32 组+夹具迁移）+validation 清单
   34→35→gen_linked_gate_30b.py 落库+GATE_INPUTS 指向本仓→双门禁
   rc0+binding 闭包（exp30b-binding.json）→协作全量 READY→run plan 升
   BOUND→G0 后一次上机。遗留裁决：18778 两 rc 路径发现（main :513
   契约表 is 身份比较、--reserved-slots 空串关保留检查）待实物核验；
   0xBE/0xBF/0xC1 与 0x86 交叉核对另半边量化口径。

本地提交自主；push 已获用户永久批准（LOG 有裁决），上机仍受
BOUND run plan+G0 与 `device_run_allowed=false` 约束。

## 禁止

flash、erase、GPT、RPMB、eFuse、relock、adb 数据操作、`device_run_allowed=false`
期间任何上机、`oem debug readq >= 0xa0000000`、覆盖备份/LKG/账本。