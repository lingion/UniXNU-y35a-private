# UniXNU 实时目标

更新时间：2026-12-02T20:37:00Z。唯一目标仍是让 iOS 12.4.1 在 vivo Y35A 真机启动并可交互。D1、D2、D3 均 NOT_MET；当前没有 launchd PID 1、SpringBoard 或触摸响应证据。

## 当前阶段：静态证据已闭合，resolver v2 尚未进入 SOURCE

- 仓库分支 `codex/unixnu-ci-package-v2`，当前本地提交 `4b5f7955d92f56b02f41bd61c1b04c1e642f6cc1`，相对 `origin` ahead 3；本地工作树干净。
- 所有 UniXNU 编译、链接、主机验证、静态门禁、打包和哈希验证只在 GitHub Actions；当前提交尚无新的 Actions 结果。没有操作设备、TF、USB、fastboot、adb、串口或持久分区；`device_run_allowed=false`。
- 既有 hash-closed stock-QCDT TF diagnostic bundle 仍明确为 `bootable=false`、`runtime_qualified=false`、`root_selection=unverified`、`card_binding=pending`、`emmc_fallback=unavailable-no-eMMC-APFS-root-UUID`，不是真机启动证据。

## 已完成的静态证据

- iOS 12.4.1 16G102 kernelcache 中的 APFS kext 已按 host segment 正确映射。`vfe_flags=0x00016479`（LOCALVOL set、GENERICMNTARGS clear）由 XNU `vfs_fsadd` 推导 `VFC_VFSLOCALARGS`；`mount_common` 负责 `mnt_devvp`，APFS 只消费 `devvp` 和完整 `dev_t`。证据：`docs/design/apfs-mnt-devvp-evidence-20261202.md`。
- System DMG 静态观察确认 `/private/var` 是真实目录，`/var` 是指向它的符号链接；IPSW 没有 Data-volume DMG，真实 Data mount owner 仍未证。证据：`docs/design/ios12-private-var-static-evidence-20261202.md`。
- D2/D3 离线矩阵已写入 `docs/design/d2-d3-offline-driver-matrix-20261202.md`：显示/背光/触摸/SpringBoard 以及 P0/P1/P2 均没有 Y35A 功能性 runtime `CONFIRMED`。
- resolver v2 设计已更正：当前 KPI `mount()` 路径不触发 `vfs_syscalls.c:731` 的 kernelmount EINVAL；真实 pre-launchd 门槛包括 `/dev/<bsdName>` 已作为 VBLK 存在和 first-exec credential 为 uid 0；snapshot、Content 时序/取值和 runtime owner 仍 `UNVERIFIED`。证据：`docs/design/data-mount-resolver-v2-design-20261202.md`。

## 当前候选与下一步

- Data resolver v1b 仍为 `REFUTED-AT-DESIGN`，禁止进入任何设备 RUN-PLAN。
- CI source-contract 接线提交为 `1fbd789`：package workflow 运行 resolver contract test，并监视 tracked v1 patch 路径；该提交不等于 v2 patch，也没有本地测试结果。
- 当前没有 `patches/xnu/native-y35a-data-mount-v2.patch`。下一步必须先完成 v2 的 duplicate UUID、wait API ownership、Content timing、snapshot/mnt_devvp、multi-caller、UUID/path/credential/devfs 合同，再在 GitHub Actions 生成并验证实际 patch。
- 在 v2 SOURCE、BUILD、LINKED-GATE、PACKAGE-GATE、PROBE-GATE 和独立裁决完成前，继续保持 `device_run_allowed=false`，不写 TF、不操作设备。
