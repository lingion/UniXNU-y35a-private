# UniXNU 实时目标

更新时间：2026-12-01T06:50:12Z。唯一目标仍是让 iOS 12.4.1 在 vivo Y35A 真机启动并可交互。当前没有 Y35A launchd PID 1、SpringBoard 或触摸响应证据；D1、D2、D3 均未达成。

## 最终验收

- D1：同一组镜像连续三次进入 launchd PID 1，每次稳定十分钟且无 panic 或看门狗复位。
- D2：显示 SpringBoard 主屏幕，触摸和实体按键产生可观察响应。
- D3：P0、P1 驱动逐项取得功能性确认；P2 通过升级阶梯或形成有证据的暂不可行结论。

## 当前阶段：复用已验证的 stock System 输入，生成 System APFS 控制镜像并补强跨 run artifact preflight

- 仓库 `lingion/UniXNU-y35a-private` 按用户要求保持 PUBLIC。所有 UniXNU 构建、测试、静态门禁、打包和哈希闭包只在 GitHub Actions。本轮没有操作设备、TF 卡、USB、fastboot、adb、串口或持久分区；`device_run_allowed=false`。

- stock boot 已有确切路径、Git 跟踪副本和 Actions QCDT 提取证据，无需重做 intake：`/Volumes/Mobile/unixnu-research/evidence/y35a-20261102/stock-boot.img`，67,108,864 bytes，SHA-256 `92611f876a022fb5af1138f0591f5dafe2b359a226b2f0b28d292211f2fec012`；Actions run `46323458287` 已从该输入提取 stock QCDT，SHA-256 `4e717950b65b1a65a3071d8935f9aa5e47e595ec6df9d80679d306a68342c010`。只读精确路径可复用，不做整卷扫描或写入。
- System-source producer run `46586947609` 在当前 branch SHA `7a913667f06747bc04215546b25654e6a2336adf` 的 `package` job 成功。其 System artifact ID `15457368303`、name `y35a-ios12-system-root-46586947609`、API digest `sha256:b1cb846ca6bbb720af160d38ee7ef9e62b0bf811ecbd6c8d8fea143542697abc`，未过期。
- Dispatch runs `46588643613` 和 `46588724748` 都在 System-source resolver 因人工输入 digest 少一个 hex 字符而失败，尚未下载或生成镜像。修正后的 System control run `46590640924` 已通过 run/artifact resolver 和精确 artifact 下载；截至更新时间，`Build full-System GPT/APFS offline control` 仍在 Actions 运行。旧 Data seed dispatch `46591521682` 在 pending 队列中取消，避免在新增的 preflight gate 验证前重复生成镜像。
- 当前未提交改动为 validate-job artifact identity preflight、其 workflow contract test，以及对应 lesson/SOP/skill 和状态同步。新增 gate 会在 macOS consumer 启动前验证 producer run/job、branch、source SHA、artifact ID/name、expiry 和完整 digest；尚无该改动的 Actions 验证结果。

## 下一步

1. 等待 System run `46590640924` 终态，核验 report、System image SHA 和 artifact ID/digest；该镜像仍是 offline control。
2. 推送 preflight、contract test、lesson/SOP/skill 和当前状态；要求 host/package validation 通过，再用原 System-source artifact 以精确 API digest 运行 Data seed，让新 preflight 在 Actions 实际执行。
3. 消费精确 System/Data artifact 生成 combined APFS control，随后闭合 APFS provider/root selection、`/private/var` mount、card binding、eMMC root/fallback 与同 SHA package/provenance。任何 control/intermediate 都不等于设备启动证据。

PUBLIC、CI-only、无设备/TF/持久写入约束保持有效。D1/D2/D3 仍为 NOT_MET。
