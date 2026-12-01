# UniXNU 实时目标

更新时间：2026-12-01T10:45:14Z。唯一目标是让 iOS 12.4.1 在 vivo Y35A 真机启动并可交互。当前无 launchd PID 1、SpringBoard 或触摸响应证据；D1、D2、D3 均 NOT_MET。

## 验收

- D1：同一组镜像连续三次进入 launchd PID 1，每次稳定十分钟且无 panic 或看门狗复位。
- D2：显示 SpringBoard 主屏幕，触摸和实体按键产生可观察响应。
- D3：P0、P1 驱动逐项功能确认；P2 通过升级阶梯或形成有证据的暂不可行结论。

## 当前阶段：闭合 2a47681 的源、驱动 artifact 与 native build 输入

- 仓库 `lingion/UniXNU-y35a-private` 保持 PUBLIC，按用户明确要求不更改可见性。分支 `codex/unixnu-ci-package-v2` 当前远端 SHA 为 `2a4768189a60884c2f1ebcd1323a6a6105026814`。
- 所有 UniXNU 构建、测试、静态门禁、打包和哈希验证只在 GitHub Actions。本轮未操作设备、TF 卡、USB、fastboot、adb、串口或持久分区；`device_run_allowed=false`。
- 用户指定的 stock boot 仍是可复用资产：`/Volumes/Mobile/unixnu-research/evidence/y35a-20261102/stock-boot.img`，实测 67,108,864 bytes、SHA-256 `92611f876a022fb5af1138f0591f5dafe2b359a226b2f0b28d292211f2fec012`；GitHub API 在当前 SHA 确认同路径文件存在、大小相同。Actions run `46323458287` 已从它提取 stock QCDT，SHA-256 `4e717950b65b1a65a3071d8935f9aa5e47e595ec6df9d80679d306a68342c010`。不重做 intake，也不做整盘扫描。
- R208 run `46625987727` 在当前 SHA 完成 `Validate manifest`、SD/ADT/root/fallback/KEXT/native-link contract、XNU header generation、NativeSdcard 与 NativeSdcc 编译、统一归档及上传。Artifact `15474469075`，`r208-native-storage-drivers-46625987727`，API digest `sha256:48f73448c12123188a2b2950ee4afcc2afd37512e40cbbac5b54e9356c2de257`，426,933 bytes。归档内部 SHA-256 `f4a0027dbcd788492d988e47aa50465cb533c5260c880d59f1b5e2ddd37fc4ec`、238,552 bytes；`libQcomStorage.a` 含 TF `QcomSdcard` 与 eMMC `QcomSdcc` 的有序对象组合。
- 同 SHA 的 package run `46625987764` 总体 success，但只有 `validate` job 成功，package、TF/APFS 与其他产物 jobs 全部 skipped，未生成 package artifact。日志中 APFS provider v2 的 exact-XNU apply 通过；fallback-v3 apply 当时因 native pins 未闭合而 `not-run`。
- 当前未提交变更把 `phase-a-amfi`、APFS provider 与 verifier pins 更新到 Actions 输出，并将 driver input 绑定到上述 46625987727 artifact。它们还需在新的精确 SHA 上由 Actions 复核；R208 `source_files` map 也要用该 SHA 的 source-hash-audit artifact 更新。当前 SHA 没有 native execute run，不能复用 46603701828（它属于旧 SHA 与旧 provider）。

## 下一步

1. 完成状态与 lesson 同步，提交并推送本次候选；用 GitHub Actions 对该 SHA 运行 host/package contracts 和 R208 source audit，按该 SHA 的 audit artifact 一次性刷新 `source_files` map。
2. 再由 Actions 验证 R208 `Validate manifest`、fallback-v3 exact-source apply、APFS provider exact-source gate 和单归档 producer 输入；全部通过后才对最终 SHA 派发 `execute=true` native build。
3. 成功后用该精确 SHA 的 kernel artifact 推进 prelink、TF/APFS 与 package consumer。APFS provider linked/runtime qualification、根选择、`/private/var`、真实 eMMC APFS UUID、fallback、卡绑定和设备验收仍未完成。

当前包没有设备启动资格。继续保持 PUBLIC、CI-only、`device_run_allowed=false`；D1、D2、D3 未达成。
