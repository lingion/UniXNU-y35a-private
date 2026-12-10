# UniXNU Y35A 状态

更新时间：2026-12-10T22:28:00+08:00。`device_run_allowed=false`，双锁
absent，零新设备操作；三十一次上机全部 RAM-only 零持久写。D1、D2、D3
均 `NOT_MET`。exp-30b 设计现行 rev6.11（条款 A 入判据+条款 B 三方裁决
撤回降 §8 信息性登记+N 批六项解码器修复登记，补丁与发布协议零改动，
sha `6f2757a7...`）。真 prefix `9d63edf8680cdc46` 已三层哈希判等回填。
落库三笔 3cf84ea/47da787/b5e1d40 之后新增四笔：491e63f（run plan 整份
同步 rev6.11 完成态）/7d263e4（disasm 忽略）/8b9036f（协调三件）/
145a345（exp30b-binding.json 生成，bound=false 六 blocker，离线复演
19 项全 MATCH）/1190426（binding 修正：授权字段中性化去引文+fb2/
usb_watch 字节入仓 evidence/tools/，哈希判等原钉不动）。58622 对
145a345 签核 22 项实算全 MATCH+外部四项实取；18778 复演脚本红转绿
证据待其对新头复跑；17415 binding 13 组 MATCH。145a345 头 validation
48564247759/package 48564247777 success。gates 34 组+69/77/79 页夹具
已入库，validation pytest 清单 36 个 tests/ 文件（逐行实测，旧口径
34/35 均误）。exp31-binding 同型引文属历史证据闭包锁定件，保留不改写
（LOG 22:27 裁决）。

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

1. gen_linked_gate_30b.py 已落库（本批 commit：normalize 两修正+槽方向
   四组+DEC 实测口径+28 cold 逐符号位移锁+udf 剥尾+双自比守卫+三负例
   sha 钉定；30b 47+母本 22=69 passed，实物 dry-run rc0，CI 等价全套
   37 文件 587 passed/73 skipped；GATE_INPUTS 已指本仓，validation
   清单 37；设计 rev6.12 与 LOG 00:40 批已登记）→三方回执（58622
   干净抽取+母本 diff+红绿+rc0 终签核；18778 六项只读复演；17415
   仓外纯函数红绿+证据闭包验收）→PROBE-GATE rc0（LINKED-GATE 正式
   产物走 Actions）→派生 exp30b_boot.py/exp30b_capture.py+
   boot-args.bin+30B 实验 package run→binding 补全置 bound=true→
   协作全量 READY→run plan 升 BOUND→G0 后一次上机。
2. 17415 七页跨窗物理冲突（33/52/53/54/57/71/72）裁决批：生成器与仓内
   构造器补机械写序卫生断言→重生页/expected/SHA256SUMS 一批落库；
   0x88=0/W>=1 瞬态吞并 0x87=0 残留点同轮裁决。
   已勾掉：N3 契约表 is 身份比较（8ac80a3 值比较+用例锁）、N4 空串
   关保留检查（d73cfbb fail-closed+用例锁）、gates 落库（3cf84ea，
   清单 36）。table.md 裁决：正式剔除（16:11 手工派生表陈旧，
   expected.tsv+probe-matrix.json 为机器可核真源；人类可读表如需
   由 gen_probe_pages.py 派生，禁手工维护）。

本地提交自主；push 已获用户永久批准（LOG 有裁决），上机仍受
BOUND run plan+G0 与 `device_run_allowed=false` 约束。

## 禁止

flash、erase、GPT、RPMB、eFuse、relock、adb 数据操作、`device_run_allowed=false`
期间任何上机、`oem debug readq >= 0xa0000000`、覆盖备份/LKG/账本。