# UniXNU 实时目标

更新时间：2026-12-03T01:07:00Z。唯一目标仍是让 iOS 12.4.1 在 vivo Y35A 真机启动并可交互。D1、D2、D3 均 NOT_MET；当前没有 launchd PID 1、SpringBoard 或触摸响应证据。

## 当前阶段：v2 exact-source apply 与 CI 门禁已绿，等待 native build/link/package

- 分支 `codex/unixnu-ci-package-v2`，远端 `32c4e71`；v2 promotion 两个 workflow 均绿：UniXNU validation `46901579312`、Y35A CI RAM-boot package `46901579491`。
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
- 下一步是重新 dispatch 同一 SHA 的 native plan-only；run `46914377323` 已因 hosted macOS arm64 runner 未获取而取消；此前 `46904533497` 也因同类容量问题取消，没有 native artifact；最新监控查询另遇 GitHub API TLS handshake timeout，未创建新 run。package validate 与 exact-source apply 已绿，但 native build、linked gate、package consumer 和 probe 尚未因本次 v2 promotion 运行。
- 在 native BUILD、LINKED-GATE、PACKAGE-GATE、PROBE-GATE 与独立裁决完成前，保持 `device_run_allowed=false`，不写 TF、不操作设备。
