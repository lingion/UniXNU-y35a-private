# UniXNU 实时目标

更新时间：2026-12-01T05:13:26Z。唯一目标仍是让 iOS 12.4.1 在 vivo Y35A 真机启动并可交互。当前没有 Y35A launchd PID 1、SpringBoard 或触摸响应证据；D1、D2、D3 均未达成。

## 最终验收

- D1：同一组镜像连续三次进入 launchd PID 1，每次稳定十分钟且无 panic 或看门狗复位。
- D2：显示 SpringBoard 主屏幕，触摸和实体按键产生可观察响应。
- D3：P0、P1 驱动逐项取得功能性确认；P2 通过升级阶梯或形成有证据的暂不可行结论。

## 当前阶段：同 SHA native、package 与 stock-QCDT TF intermediate 已有 CI 产物；prelink consumer 集成待修正后验证

分支 `codex/unixnu-ci-package-v2` 的当前 SHA 是 `302aba040ed97efcdd6dc4bee74aa61ca5c5c281`。仓库 `lingion/UniXNU-y35a-private` 按用户要求保持 PUBLIC。所有 UniXNU 构建、测试、静态门禁、打包和哈希闭包只在 GitHub Actions。本轮没有操作设备、TF 卡、USB、fastboot、adb、串口或持久分区；`device_run_allowed=false`。

- Native execute run `46577663252` 在当前 SHA 成功。Kernel SHA-256 为 `f51eb83e3ca9b3146d2b4b880a1593062dce397589eb46f0c2cc2324b99cbf03`，大小 12,852,272 bytes；artifact ID `15453941641`，digest `sha256:41212985610d85cb1dab58b9cb7e74abd376c1051ec732e6bd1c6f0d80d2cd9f`。Provenance 绑定 XNU 4903.270.47、八个有序 patch 和统一 TF/eMMC `libQcomStorage.a`。
- Package run `46579694266` 的 package job 成功，产出 RAM diagnostic、root-tree 和 iOS System-source artifacts。随后仅重跑失败的 `tf-apfs-intermediate` job；原始 checkout 的三次 fetch 因 runner DNS 无法解析 `github.com` 失败，重跑后 checkout、精确 root-tree 校验、镜像构建和上传均成功。最终 TF artifact ID `15455625337`，digest `sha256:de0be457e808904274f2e2f34c93b30d341ea9186b3325e7dcb8b4fccc5c57a7`。内部镜像为 4 GiB，SHA-256 `7ac5a1292feff20796a1039e47f72acee7e9308865ee1be6286b6fbf99f531d8`，APFS UUID `148A8CE6-4BB8-4FF8-9DD6-097B130E4907`；stock boot SHA 与 QCDT SHA 均与已追踪输入一致。报告仍是 `bootable=false`，root selection unverified，card binding pending，eMMC fallback unverified。
- 确切 stock boot 输入 `/Volumes/Mobile/unixnu-research/evidence/y35a-20261102/stock-boot.img` 已只读核对，Git 跟踪副本一致；无需重做 intake。`/Volumes/Mobile` 上用户给出的精确路径允许只读复核，不做整卷扫描或写入。
- Package validation `46579558724` 的 prelink-only mode 检查失败，因为 workflow 在未选择 TF run 时仍把默认分支名放入 `TF_APFS_HEAD_BRANCH`。当前未提交 diff 改为仅在 `tf_apfs_run_id` 非空时提供 branch，并有合同断言；该修复还未由 Actions 验证。

## 下一步

1. 提交并推送 branch-conditional TF input correction 与回归断言，在 GitHub Actions 验证 package contracts 和 source gates。
2. 在最终 source SHA 上执行 native plan/build、prelink、package/root-tree、stock-QCDT TF intermediate，再以 exact run/artifact/SHA 运行 prelink-to-TF `boot3` consumer。改变 source SHA 后不得复用旧 native/prelink candidate。
3. 继续闭合 APFS root selection、`/private/var` Data mount、card binding 和 eMMC root/fallback；这些 CI artifacts 不是设备启动证据。

PUBLIC、CI-only、无设备/TF/持久写入约束保持有效。D1/D2/D3 仍为 NOT_MET。
