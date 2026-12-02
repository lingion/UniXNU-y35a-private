# UniXNU 实时目标

更新时间：2026-12-02T00:30:00Z。唯一目标仍是让 iOS 12.4.1 在 vivo Y35A 真机启动并可交互。D1、D2、D3 均 NOT_MET；当前没有 launchd PID 1、SpringBoard 或触摸响应证据。

## 当前阶段：R208 stock-QCDT TF diagnostic consumer 已闭合，runtime root path 未闭合

- 仓库 `lingion/UniXNU-y35a-private` 保持 PUBLIC；分支 `codex/unixnu-ci-package-v2`，SHA `41fed8ffd7256dc1c130be750b0550a50d37f790`。
- 所有 UniXNU 编译、测试、静态门禁、打包和哈希验证只在 GitHub Actions；没有操作设备、TF、USB、fastboot、adb、串口或持久分区；`device_run_allowed=false`。
- 精确 Mobile stock boot 已复用并绑定：`/Volumes/Mobile/unixnu-research/evidence/y35a-20261102/stock-boot.img`，67,108,864 bytes，SHA `92611f876a022fb5af1138f0591f5dafe2b359a226b2f0b28d292211f2fec012`；stock QCDT SHA `4e717950b65b1a65a3071d8935f9aa5e47e595ec6df9d80679d306a68342c010`。
- Native `46771265920` 成功，kernel artifact `15553727760`，digest `sha256:a85b536eef5f401412925c31ba4ebe96a17095d453b97b040f6c0d122435e82d`。
- Root-tree/package producer `46774084789` 成功，root-tree artifact `15554101762`，digest `sha256:6ad0fe3f8ecc73f0ccaf6beb39f1e8bf1f464b8f5d4c19b0b050e77e24acbd51`。
- Stock-QCDT TF intermediate `46775998675` 成功，artifact `15555131432`，digest `sha256:85adf41799e84d45274c27dae878e1a89db8f5181b5fa0e76aaf49b3ec6bc604`；4 GiB image SHA `0d35ceba1d67cb36b7df8e17d7089916d6188e007f0613dd3b6be08fa29d64f9`，UUID `3A9B2106-5711-4136-8A77-9027F7505EB6`。
- 最终 consumer `46778259029` 成功，artifact `15556165930`，digest `sha256:1e45319ba5de363d05ddd220d8b47c11581386ef4dfb9a6a3650da886172e586`；Portable 副本 `/Volumes/Portable/unixnu-artifacts/46778259029` 的 `SHA256SUMS` 全部通过。
- 最终包资格明确为 `bootable=false`、`runtime_qualified=false`、`root_selection_status=unverified`、`card_binding=pending`、`emmc_fallback_status=unavailable-no-eMMC-APFS-root-UUID`。这是 hash-closed stock-QCDT TF external-root diagnostic bundle，不是真机启动证据。

## 当前候选（未验证）

- Data resolver v1b：patch 去掉 IOMedia 类依赖，改用 `getProperty("Whole"/"UUID"/"Content")` 与 `getParentEntry`；`verify_r208_fallback_v3_source.py` 已加必须出现与禁止出现的约束；三组 pin 已整体重置为 pending。尚无任何 Actions 证据，`device_run_allowed=false`。
- 接手 Codex 会话 `01a1bbf9` 的未提交版本已备份到 `/Volumes/Mobile/unixnu-research/reboot-checkpoints/data-mount-resolver-takeover-20261202/`。
- 本会话在本机误跑的 apply-check、hunk 计数与 fetch 已排除，见 `L-2026-12-02-01`。

## 下一步

0. 推送后取同一 SHA 的 source-hash-audit，一次性绑定 pin，再看 exact-source apply；补 verifier 负对照测试。

1. 对 Data UUID 到 BSD device、whole-disk、GPT/APFS parent chain 的 resolver 及 launchd 前 `/private/var` mount 做 exact XNU source/apply gate。
2. 在 linked kernel 上检查 resolver/mount symbol、顺序及 wrong UUID/device/filesystem/readonly/mount-failure negative cases，全部由 Actions 验证。
3. 以新 SHA 重建 native/package/TF consumer；只有 linked/runtime gate 和恢复门通过后，才生成唯一设备计划。D1/D2/D3 和 `device_run_allowed` 继续保持未达成/false。
