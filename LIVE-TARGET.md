# UniXNU 实时目标

更新时间：2026-12-01T04:23:19Z。唯一目标仍是让 iOS 12.4.1 在 vivo Y35A 真机启动并可交互。当前没有本轮 Y35A launchd PID 1、SpringBoard 或触摸响应证据；D1、D2、D3 均未达成。

## 最终验收

- D1：同一组镜像连续三次进入 launchd PID 1，每次稳定十分钟且无 panic 或看门狗复位。
- D2：显示 SpringBoard 主屏幕，触摸和实体按键产生可观察响应。
- D3：P0、P1 驱动逐项取得功能性确认；P2 通过升级阶梯或形成有证据的暂不可行结论。

## 当前阶段：prelink placement 已通过；正在把候选接入 TF/APFS boot3 CI 消费链

分支 `codex/unixnu-ci-package-v2` 的当前 SHA 是 `83599cfe6ba5e06cfe261f1ed524b2284e6f9ff9`。仓库 `lingion/UniXNU-y35a-private` 按用户要求保持 PUBLIC。所有 UniXNU 构建、测试、静态门禁、打包和哈希闭包只在 GitHub Actions。本轮没有操作设备、TF、USB、fastboot、adb、串口或持久分区；`device_run_allowed=false`。

- Native execute run `46570233781` 在当前 SHA 成功。Kernel SHA-256 为 `b2943050561c1abdfb5a5a5e2bda4de053c959c12a9ce24a4fcf1625d405e189`，大小 12,852,272 bytes；artifact ID `15450277809`，digest `sha256:db4010435002b5d98cb61db4c7270f4ff1318216e641d59db1037eb0eeb08e48`。Provenance 绑定 XNU 4903.270.47、八个有序 patch、统一 TF/eMMC `libQcomStorage.a` 和两类 driver roles。
- 精确 prelink consumer run `46571764852` 在同一 SHA 完成 success。它消费上述 kernel artifact，运行 pinned XnuPrelink `f876e3ee62e18fc06653dd75ed7dafcfb3950ac0`，选中 AppleARMPlatform 与 APFS。Placement 使用实际 `__PRELINK_TEXT` anchor 推导 slide `-0x1c9c000`；四个 emitted ranges 通过检查，native segment collisions 为 0。Prelink candidate SHA-256 为 `dc401639da973fce13cdf6d7d69e8b5a0ba52405d3200d3cc9fabab60b79a302`，大小 34,283,520 bytes；candidate report SHA-256 为 `5bb6bd85451ed0e2d918f2d61e6ac428f0f6d1e2b78f110042e49bc9dd2da58e`。
- Prelink diagnostic artifact `y35a-prelink-diagnostic-46571764852`：ID `15449799456`，5,528,781 bytes，digest `sha256:b1771756a3a4d83c97ebe743d4eca93dad9048a1e714bbe4938ef34b47a51e92`。该报告明确 `loadable=false`、`runtime_qualified=false`、`bootable=false`、root selection unverified、Data/root mount 未绑定、card binding pending、eMMC fallback 未绑定、`device_run_allowed=false`。同次 workflow 的 RAM package、TF/APFS intermediate、System/Data image jobs 均 skipped；prelink success 不等于系统包或真机启动成功。
- 用户指出的 `/Volumes/Mobile/unixnu-research/evidence/y35a-20261102/stock-boot.img` 已按精确路径只读核验：67,108,864 bytes，SHA-256 `92611f876a022fb5af1138f0591f5dafe2b359a226b2f0b28d292211f2fec012`。Git 跟踪副本相同；Actions run `46323458287` 已用它提取 stock QCDT SHA `4e717950b65b1a65a3071d8935f9aa5e47e595ec6df9d80679d306a68342c010`。资产仍在，不需要重做 intake。只禁止整卷扫描和写入，不禁止按用户给定的精确路径读取。
- 当前未提交的 CI 改动为 prelink artifact 到 TF external-root `boot3.img` 的精确消费链：校验 prelink run/API artifact、dispatch/native binding、candidate/report SHA，再让 package builder 用该 prelinked candidate 生成 external-root `boot3` 并在 manifest 记录 candidate provenance。源码/tests/workflow 尚未由 Actions 验证；candidate 仍须保持 `loadable=false`、`bootable=false` 与 `runtime_qualified=false`。

## 下一步

1. 收敛当前 prelink-to-boot3 实现，提交并由 GitHub Actions 验证 package contract、R208 source pins 与 exact-source gates；失败按首个实际日志修复。
2. 在最终 source SHA 上重新执行 native、prelink、root-tree 和 stock-QCDT TF/APFS 三段精确输入链，再用新增 prelink consumer 产出绑定 prelinked candidate 的 TF external-root boot3 artifact。旧 SHA 的 kernel/prelink artifact 不得跨 SHA 复用。
3. 之后继续闭合 `/private/var` Data mount、真实 eMMC APFS root UUID 与 fallback。只有 linked/package/probe gates 闭合后才建立新设备计划和 G0；不得把 offline candidate 当作启动证据。

PUBLIC、CI-only、无设备/TF/持久写入约束保持有效。D1/D2/D3 仍为 NOT_MET。
