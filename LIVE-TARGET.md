# UniXNU 实时目标

更新时间：2026-12-03T01:44:00Z。唯一目标仍是让 iOS 12.4.1 在 vivo Y35A 真机启动并可交互。D1、D2、D3 均 NOT_MET；当前没有 launchd PID 1、SpringBoard 或触摸响应证据。

## 当前阶段：R208 producer 已重新绑定，等待 push 后 fresh Actions 验证

- 分支 `codex/unixnu-ci-package-v2`，本地最新提交 `4d6a88b`，比远端 `65bcfc8` 超前两个提交；因 push 需要用户明确批准，刷新后的 manifest 尚未进入远端。
- R208 producer run `46930628026` 在 `15e84a2` 成功，driver artifact ID `15633243165`、名称 `r208-native-storage-drivers-46930628026`、zip digest `sha256:046d94e719d89e948f4b48c742805c55b53a560a317487dc60555cea88ba508f`、bundle manifest SHA `297cc4716c6a3177555c21554fe352e6bf26e110d2277fcef0bf55f78f13d046`、archive SHA `f4a0027dbcd788492d988e47aa50465cb533c5260c880d59f1b5e2ddd37fc4ec`。这些值已绑定到本地 commit `b0d90c0` 的 `ci/native-build-manifest.r208-fallback-v3.json`。
- 上一次 native plan-only `46921964947` 已实际获得 macOS runner，但在下载 driver archive 前因 manifest 仍绑定旧 run `46911987898` 而失败；没有 native build、linked、package 或 probe 产物。不能把它记为代码构建失败。
- 所有编译、链接、主机验证、静态门禁、打包和哈希验证只在 GitHub Actions；没有操作设备、TF、USB、fastboot、adb、串口或持久分区；`device_run_allowed=false`。
- 既有 stock-QCDT TF 包仍为 `bootable=false`、`runtime_qualified=false`、`root_selection=unverified`、`card_binding=pending`、`emmc_fallback=unavailable-no-EMMC-APFS-root-UUID`，不是真机启动证据。

## 已闭合的静态事实

- APFS kext：按 host segment 映射，`vfe_flags=0x00016479` 推导 `VFC_VFSLOCALARGS`；`mnt_devvp` 只由 `mount_common` 赋值；APFS 只消费 `devvp` 与完整 `dev_t`。证据 `docs/design/apfs-mnt-devvp-evidence-20261202.md`。
- `/private/var` 在 16G102 System DMG 是真实目录，`/var` 是指向它的符号链接；IPSW 不含 Data 卷 DMG，真实 Data mount owner 未证。证据 `docs/design/ios12-private-var-static-evidence-20261202.md`。
- resolver v2 的 mount 路径更正：当前走 KPI `mount()`，`kernelmount=FALSE`，不触发 `vfs_syscalls.c:731` 的 EINVAL；真实 pre-launchd 门槛是 `/dev/<bsdName>` 已存在且为 VBLK、first-exec credential 为 uid 0；snapshot、Content 时序与取值、runtime owner 仍 `UNVERIFIED`。
- D2/D3 离线驱动矩阵与 fail-closed 门禁：`docs/design/d2-d3-offline-driver-matrix-20261202.md`、`tests/test_y35a_d2_d3_offline_driver_gate.py`，已在 Actions 通过。

## 当前候选与下一步

- Data resolver v1b 仍为 `REFUTED-AT-DESIGN`，禁止进入设备 RUN-PLAN。
- v2 patch 已入库并进入 order 8 构建链：`patches/xnu/native-y35a-data-mount-v2.patch`；Actions exact-source apply 已通过。它已匹配现行 CI source-contract 串、修正 matching dictionary ownership，并在补丁头声明三条边界：boot 参数操作数是 `uuid_unparse()` 小写分区 UUID、v5 幂等合同未集成、v1 与 v2 互斥。
- 下一步必须先获得用户对 push 的明确批准；push 后等待 fresh R208 source-hash-audit/full validation 绑定新 manifest SHA，再以同一输入 dispatch native `execute=false` plan-only：manifest `ci/native-build-manifest.r208-fallback-v3.json`、source ref `494ffe1c29d37ca720c37328feb83069c9641b67`、driver run `46930628026`、artifact `r208-native-storage-drivers-46930628026`、branch `codex/unixnu-ci-package-v2`。
- 在 native BUILD、LINKED-GATE、PACKAGE-GATE、PROBE-GATE 与独立裁决完成前，保持 `device_run_allowed=false`，不写 TF、不操作设备。
