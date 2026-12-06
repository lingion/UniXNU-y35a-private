# UniXNU Y35A 状态

更新时间：2026-12-07T01:35:00Z。`device_run_allowed=false`；D1、D2、D3 均
`NOT_MET`。已上机十三次，RAM-only，零持久写，`.device.lock` 已删除。

## 环境事实（已实测）
- Xcode 在内置盘 `/Applications/Xcode.app`（13 GB，`dev=16777220`），
  `xcode-select -p` 指向它，`DEVELOPER_DIR` 为空；`/Volumes/*` 下无 `Xcode*.app`。
- 历史上确实在外盘编译过：`/Volumes/Mobile/r326-native-rebuild-20261120`
  provenance 记录外盘 `DEVELOPER_DIR` 与 `TMPDIR`，整树 3.8 GB；`r159-` 同形。
  外盘 Xcode 副本已于 2026-12-06 删除，`reject_external_build_path` 拒 `/Volumes`。
- 107.4 GB 是 GPT 未分配空洞，不是文件；回收需重写 GPT，破坏性，未授权。

## 独立裁决
exp-11 FAIL（运行纪律）；exp-12、exp-13 PASS-WITH-CAVEATS，13 五条判据全 PASS。

## 当前启动状态
exp-13 镜像 `boot3.img` `2053c8cb`，内核 `dea1132a`，native run `47674351969`，
package run `47676208935`。基线页 `512561c0`（exp-12 候选页残留，允许值一），
候选页 `902536a8`，约 40 秒后回到 fastboot。
`0x41`=`0x41`、`0x42`=`0x42`、`0x43` 与 `0x44..0x4A` 空：进入
`commpage_populate()`，`pmap_create_sharedpage()` 已返回，卡在
`commpage_init_cpu_capabilities()` 内部。`0x10008`=`dea1132a97fcfb1d`。

## 卡点（已定位到具体函数调用）
`commpage_cpus()` -> `ml_get_max_cpus()` 在 `max_cpus_initialized` 上
`assert_wait`，无人唤醒。`ml_init_max_cpus()` 全树唯一调用方是
`IOCPUInterruptController::initCPUInterruptController()`；本平台无 GIC 驱动，
所以永不执行。20-35 秒看门狗复位与此一致。

## 唯一目标（exp-14，已在跑）
patch order 20 `native-y35a-commpage-max-cpus-v1.patch`：`arm_init` 在
`ml_parse_cpu_topology()` 之后调用 `ml_init_max_cpus(ml_get_cpu_count())`，
并加槽 `0x4B`（`commpage_cpus()` 返回）、`0x4C`（capabilities 尾部）。
native run `47678772783`，headSha `7d79a07`。

## HACK 与未证明事项
`read_random()` 无 provider 时走 `read_frandom()`；提前调用
`ml_init_max_cpus()` 同属 PHASE-A HACK，替换计划是真实 GIC 驱动自行调用。
本轮无 launchd、SpringBoard、触摸证据；无 `KNUF` 仅说明窗口内未提交 panic。
