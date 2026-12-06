# UniXNU Y35A 状态

更新时间：2026-12-07T20:52:00Z。`device_run_allowed=false`；D1、D2、D3 均
`NOT_MET`。已上机十五次，RAM-only，零持久写，`.device.lock` 已删除。

## 环境事实（已实测）
- Xcode 在内置盘 `/Applications/Xcode.app`（13 GB，`dev=16777220`，2023-05-20
  创建），`xcode-select -p` 指向它，`DEVELOPER_DIR` 为空；`/Volumes/*` 下无
  `Xcode*.app`。
- 历史上 2026-11-20 确实把 Xcode 副本放在外盘并作为 `DEVELOPER_DIR` 编译；
  该副本 2026-12-06 已删除，`reject_external_build_path` 拒 `/Volumes`。
- 107.4 GB 是 GPT 未分配空洞（100 GiB + 1 MiB），不是文件；近 7 天真实写入
  约 123 GB，主要是 iPhone 备份、iPod 恢复工程、Chrome 签名副本。APFS 只能
  向尾部扩展，无法吸收该洞；重写 GPT 属破坏性，未授权。
- 编译产物在 `/Volumes/Mobile/UniXNU-build`（31 GB）；内盘本项目只剩工作树
  92 MB 与 `~/.cache/exp13/xnu-src` 82 MB。

## 独立裁决
exp-14 INCONCLUSIVE，v1 调用点作废。exp-15 PASS-WITH-CAVEATS（`0x41`/`0x42`
是继承值；候选页由另一个进程读取；锁只有结束时间）。

## 当前启动状态
exp-15 镜像 `4deaeb0c`，内核 `bcc27c26`；基线页 `c2d87135`，候选页
`a6bf1699`。`0x41..0x4C`、`0x50`、`0x51` 全部落值，均等于自身索引。
H1 已确认：commpage 通过。

exp-16 结果：`0x52` 落值（基线 0），`0x53`/`0x54` 空，pthread panic 消失；
新卡点是 `panic: Kernel data abort`，`far=0x78`，回溯
`_bsd_init + 0xb9c` → `_domaininit` → `_init_domain` → `_in_dinit` →
`_net_init_proto` → `_tcp_init + 0x11c`，pc `0xfffffff00760e2c0`。

## 唯一目标（exp-16 已跑完，待独立裁决）
只改一个变量：order 21 `native-y35a-pthread-kpi-probe-v1.patch`，NULL 分支
记 `0x52` 后返回、非空分支记 `0x53`/`0x54`，不再 panic。RUN-PLAN 已提交
（`1cc88d0`）。native run `47695203343` 因 bsd 头文件路径编译失败，已修为
本地宏，commit `2f50e3c`；重跑 `47696516587` 进行中。单次 boot、锁、G0 前
不得上机。exp-16 已于 2026-12-07T20:52Z 单次 RAM-only 跑完。

## HACK 与未证明事项
`read_random()` 无 provider 走 `read_frandom()`；提前调用
`ml_init_max_cpus()` 同属 PHASE-A HACK。无 launchd、SpringBoard、触摸证据；
exp-15 的 panic 只说明启动越过 commpage，不说明稳定。
