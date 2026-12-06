# UniXNU Y35A 状态

更新时间：2026-12-07T23:45:00Z。`device_run_allowed=true`（仅 exp-19 单次）；
D1、D2、D3 均 `NOT_MET`。已上机十八次，零持久写，`.device.lock` 已释放。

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
exp-14 INCONCLUSIVE。exp-15 PASS-WITH-CAVEATS。exp-16 PASS-WITH-CAVEATS：
`0x52` 是本轮唯一新证据，`0x53`/`0x54` 空，pthread panic 消失，新内核在
`_aes_encrypt_key128+0x24` 数据中止（`far=0x78`）。

## 当前启动状态
exp-16 镜像 `boot3 13c8fa11`，内核 `f6371beb`；基线页 `a6bf1699`，候选页
`4fc565d3`。panic：`_bsd_init + 0xb9c` → `_domaininit` → `_init_domain` →
`_in_dinit` → `_net_init_proto` → `_tcp_init` → `_aes_encrypt_key128 + 0x24`，
`ldr x20,[x8,#120]` 且 `x8 = _g_crypto_funcs = 0`，`far=0x78` 完全吻合。

## 当前启动状态
exp-17 镜像 `boot3 7852b079`，内核 `81e00247`；基线页 `4fc565d3`（exp-16
候选页），候选页 `357951fb`。`0x55` 落值、`0x56`/`0x57` 空，
`0x41..0x52` 与 `0x10008` 全部符合预期，整页无 panic 文本。boot 后约 35 s
被看门狗复位，说明已越过 `_aes_encrypt_key128`，但停在何处未知。

## 唯一目标（exp-19 已绑定，待上机）
exp-18 独立裁决 PASS-WITH-CAVEATS：`0x38`/`0x39` 也为空，卡点实际区间是
`bsd_autoconf()` 返回之后、`setconf()` 返回之前，即 `IOFindBSDRoot()` 内部。
exp-19 在 `setconf`/`IOFindBSDRoot` 里加 `0x65..0x68`、`0x6C..0x70` 九个槽，
native `47713787965`、package `47715339681`（head `a0340ab`），
`boot3.img` `a0f66b8f`、`kernel.macho` `76f5f465`、25 个补丁。

## HACK 与未证明事项
`read_random()` 无 provider 走 `read_frandom()`；`pthread_init()` NULL 分支
直接返回；`tcp_tfo_init()` 无 crypto provider 时跳过 AES（exp-17 已验证该分支
执行）；提前调用 `ml_init_max_cpus()` 同属 PHASE-A HACK。无 launchd、
SpringBoard、触摸证据。
