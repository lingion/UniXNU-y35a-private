# UniXNU Y35A 状态

更新时间：2026-12-07T03:40:00Z。`device_run_allowed=false`；D1、D2、D3 均
`NOT_MET`。已上机十四次，RAM-only，零持久写，`.device.lock` 已删除。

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
exp-14 INCONCLUSIVE：只有 `0x10008` 的内核前缀变化；`0x661` 是非对齐 Device
8 字节写且会被 `0x660` 覆盖，没有证明 v1 调用点执行。

## 当前启动状态
exp-13 镜像 `boot3.img` `2053c8cb`，内核 `dea1132a`；基线页 `902536a8`，
候选页 `c2d87135`。`0x41`/`0x42` 为继承值，`0x43..0x4C` 全空。

## 唯一目标（exp-15，CI 进行中）
patch order 20 v2 放到 `kernel_bootstrap_thread`，`spllo()` 之后、
`vm_shared_region_init()` 之前：`0x50`、`ml_init_max_cpus(ml_get_cpu_count())`、
`0x51`；保留 `0x4B`/`0x4C`。native run `47691828008`，headSha `34bf9ae`。

判据：`0x50`/`0x51` 落值；`0x51` 落且 `0x4B` 落、`0x43` 落即越过 `0x43`；
`0x50` 落而 `0x51` 空说明线程已存在仍崩在 `ml_init_max_cpus`；`0x51` 落而
`0x4B` 空说明卡在 `ml_cpu_get_info()` 或 `commpage_cpus()` 之前。

## HACK 与未证明事项
`read_random()` 无 provider 走 `read_frandom()`；提前调用
`ml_init_max_cpus()` 同属 PHASE-A HACK。无 launchd、SpringBoard、触摸证据；
`KNUF` 只说明窗口内未提交 panic。
