# UniXNU 实时目标

更新时间：2026-12-01T16:04:25Z。唯一目标仍是让 iOS 12.4.1 在 vivo Y35A 真机启动并可交互。D1、D2、D3 均 NOT_MET；当前没有 launchd PID 1、SpringBoard 或触摸响应证据。

## 当前阶段：R208 离线组合链闭合，转入 Data mount/root-selection source gate

- 仓库 `lingion/UniXNU-y35a-private` 保持 PUBLIC；分支 `codex/unixnu-ci-package-v2`，当前提交 `d678550bdd071c9dcbf824c66de5366b2edb5012`。所有 UniXNU 编译、测试、静态门禁、打包和哈希验证只在 GitHub Actions；没有操作设备、TF、USB、fastboot、adb、串口或持久分区，`device_run_allowed=false`。
- 用户指定的 `/Volumes/Mobile/unixnu-research/evidence/y35a-20261102/stock-boot.img` 已复用：67,108,864 bytes，SHA-256 `92611f876a022fb5af1138f0591f5dafe2b359a226b2f0b28d292211f2fec012`；tracked Git 副本一致；run `46323458287` 已提取 stock QCDT SHA `4e717950b65b1a65a3071d8935f9aa5e47e595ec6df9d80679d306a68342c010`。
- Native run `46638587329` 在当前 SHA 成功，kernel artifact `15484243103`，API digest `sha256:fc2b8de3448648b0c910dbeebec425ab654ab11d30a0334367eefe5482886d20`；package consumer `46672896909` 的 package job 实际成功。RAM package artifact `15503625342`，digest `sha256:f89a1b0aca7814a8d4d65eda7137073e73571ca715c342606e042438fd16ae1a`，仍是 diagnostic RAM boot。
- 同一 consumer run `46672896909` 成功组合 System/Data APFS：artifact `15508591133`，digest `sha256:1dae829161d222e3e8771e7da536f1ba7d0d38b0fa4d2367f5610e040e452cb2`；内层组合镜像 9,663,676,416 bytes，SHA-256 `653206f925feacab2df11900091adc7dbaaaeec54fbbf6cace9fd0a10586d6d7`，container UUID `365EE15A-66A3-4C7A-9B9E-4922848EDAED`，System UUID `854EC834-DB2D-4251-8373-1AF0182327B7`，Data UUID `20E9BD3C-EEE9-4F2F-956E-90DF547B25E7`。
- 同一 run 的 `combined-root-control` 成功，artifact `15510021047`，digest `sha256:d3beb93a62957822808a9921da6f90e58a57411d58d901610fa4d8b31f213ea5`。报告资格仍为 `bootable=false`、`root_mount_bound=false`、`emmc_fallback_bound=false`、`physical_card_binding=pending`、`device_run_allowed=false`；它是 hash-closed offline control，不是设备可启动包。

## 下一步

1. 用现有 `offline-owner-systemos-mount.patch` 的 launchd 前挂载 seam，设计并绑定真正的 Data UUID 到 BSD device/whole-disk/GPT/APFS parent chain resolver；当前 RAM block seed provider 不能冒充 Y35A storage mapping。
2. 为精确 XNU `494ffe1c29d37ca720c37328feb83069c9641b67` 增加 source apply、linked symbol/order、wrong UUID/device/filesystem/readonly/mount-failure negative gates；所有验证走 Actions。
3. 只有同 SHA native/link/package/probe gate 闭合后，才重新评估设备运行计划。D1/D2/D3 和 `device_run_allowed` 继续保持未达成/false。

更新时间：2026-12-01T11:31:29Z。唯一目标是让 iOS 12.4.1 在 vivo Y35A 真机启动并可交互。当前没有 launchd PID 1、SpringBoard 或触摸响应证据；D1、D2、D3 均 NOT_MET。

## 验收

- D1：同一组镜像连续三次进入 launchd PID 1，每次稳定十分钟且无 panic 或看门狗复位。
- D2：显示 SpringBoard 主屏幕，触摸和实体按键产生可观察响应。
- D3：P0、P1 驱动逐项功能确认；P2 通过升级阶梯或形成有证据的暂不可行结论。

## 当前阶段：用 2dc124d 的 CI 闭环冻结 native 输入并开始同 SHA 构建

- 仓库 `lingion/UniXNU-y35a-private` 按用户要求保持 PUBLIC。分支 `codex/unixnu-ci-package-v2` 当前提交 `ec97d5623be46de43ad523f3c278946f717f75f7`。
- 所有 UniXNU 构建、测试、静态门禁、打包和哈希验证只在 GitHub Actions。本轮没有操作设备、TF 卡、USB、fastboot、adb、串口或持久分区；`device_run_allowed=false`。
- 用户指定 stock boot 的精确路径 `/Volumes/Mobile/unixnu-research/evidence/y35a-20261102/stock-boot.img` 仍存在：67,108,864 bytes，SHA-256 `92611f876a022fb5af1138f0591f5dafe2b359a226b2f0b28d292211f2fec012`。GitHub Contents API 在 ec97d56 确认同路径为 tracked file、大小一致；run `46323458287` 已提取 stock QCDT SHA `4e717950b65b1a65a3071d8935f9aa5e47e595ec6df9d80679d306a68342c010`。资产不缺失，不重做 intake。
- R208 run `46625987727` 在 `2a47681` 通过 SD/eMMC 双对象编译与统一 storage bundle；artifact `15474469075`，digest `sha256:48f73448c12123188a2b2950ee4afcc2afd37512e40cbbac5b54e9356c2de257`，内部 archive SHA `f4a0027dbcd788492d988e47aa50465cb533c5260c880d59f1b5e2ddd37fc4ec`，bundle manifest SHA `f760268d1923f4e19333051b159c195b9b347a582bbde2587a1fb2b356408463`。ec97d56 的 native manifest 已绑定这份 artifact 及 Phase-A/APFS provider pins。
- Package run `46631767037` 在 ec97d56 的 `validate` job 成功，package/TF/APFS/prelink/System/Data artifact jobs 全部 skipped。Package exact-source steps 显示 fallback-v3 source gate `ok=true`、pinned XNU `494ffe1c29d37ca720c37328feb83069c9641b67`；APFS provider v2 `exact_source_apply=passed`。没有生成包或 kernel。
- Host validation `46631766349` 的 `Check tracked text` passed，但 pin-audit 步骤失败：审计脚本只允许 `pin-audit-pending`，拒绝当前已经 source-bound 的候选。本地提交 `7272a1d` 修正为 pending 时预测 pins、source-bound 时逐项核对 patch/verifier/provenance hashes，并加通过和错误 pin 负例；该提交尚未推送或由 Actions 验证。没有运行本机测试。
- R208 full offline run `46634893644` 在 `2dc124d` 上 success：Validate manifest、SD/ADT/root/fallback/KEXT/native-link contracts、exact XNU/IOStorage、headers、NativeSdcard/NativeSdcc compile、bundle verification/upload 全通过。Artifact `15480347943`，digest `sha256:1b1ed8d2fa9cba51cf124face806630efe9c42270c035bae7dbd1c578aee120b`；archive `libQcomStorage.a` SHA `f4a0027dbcd788492d988e47aa50465cb533c5260c880d59f1b5e2ddd37fc4ec`，238,552 bytes；bundle manifest SHA `e4e3d490c449d44a8d17a1f456cbb07384cb23280d8cdc5fb3ebdde395ef5684`. `source-hash-audit` artifact `15480572911` / `sha256:0e21f5edeb1a2f5d114a7f4b6c225f13a23244138e366ad418297d27bf1743c9`；source-map pins match exact SHA. 当前 native manifest 已本地改绑到同 SHA 的 bundle run `46634893644` / artifact `15480347943`，bundle/driver report 来源值来自该 artifact；这个新绑定尚未 Actions 验证，需先取得它自己的 source-pin audit 再允许 native build。

## 下一步

1. 提交并推送 pin-audit 状态机修正、source-map 更新、lesson 与交接摘要。由 push 自动启动 UniXNU validation、package validation、完整 R208 validation；逐个查看 terminal job/step。
2. 三条 gate 完整通过后，在该最终 SHA 派发一次 `execute=true` native build，绑定统一 storage artifact `15474469075`；失败则依据首个真实日志错误修复后重跑。
3. 成功后继续精确 SHA 的 prelink、TF/APFS 与 package 消费链。root mount、`/private/var`、真实 eMMC APFS UUID/fallback、物理卡绑定、设备运行和 D1/D2/D3 仍未完成。

继续保持 PUBLIC、CI-only、`device_run_allowed=false`；当前没有可称为设备可启动的 package。
