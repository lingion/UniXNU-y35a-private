# UniXNU 实时目标

更新时间：2026-11-29T12:57:23Z。最终目标仍是 iOS 12.4.1 在 vivo Y35A 真机启动并可交互。D1、D2、D3 均未达成；没有真机启动、launchd 或 SpringBoard 证据。

## 最终验收

- D1：同一精确镜像在 Y35A 上连续三次进入 launchd，每次稳定运行十分钟，并有绑定镜像的新鲜证据。
- D2：显示真实 SpringBoard 主屏幕，触摸和实体按键产生可观察响应。
- D3：完成驱动矩阵的功能性验收。

CI、APFS 控制镜像、TF external-root diagnostic bundle 和 root-tree 都是中间产物，不能替代真机验收。

## 当前阶段：fallback-v3 TF external-root CI 闭环

所有 UniXNU 编译、测试、静态门禁、package/image 验证只在 GitHub Actions。本机未运行 UniXNU 构建或测试；本轮未操作设备、TF、USB、fastboot、adb、串口或持久分区。`device_run_allowed=false`，持久写入为零。仓库 `lingion/UniXNU-y35a-private` 维持 PUBLIC。

当前 topic HEAD 为 `e5d5f5145d7b2424b60bbc81bd6bb16f006868f6`。

- Native fallback-v3 run `46086948983` 成功，kernel artifact `15239965878`，digest `sha256:f388776022526f45628e1d7593adc247a97198eabfbc4a1dece5782402ab5578`，kernel SHA-256 `ca948860a1e99542d2e4d8e45498a45ecbf1b454d64d672f124415504fdc0137`。
- Source package and TF intermediate run `46264024745` 成功，TF artifact `15311580300`，digest `sha256:ee408f867c23b60cbc7d03c93887733f7c6076ae1ca0381e81040bf20ad3aaf3`；同源 RAM package `15311024334`，root-tree `15310754075`。
- Final package consumer `46264620802` 成功，artifact `15311685750`，digest `sha256:bf66fbcfc9b5bbb92f2a99264f00cbc0eab8d3322a1018d87c716b709d41dc54`。它通过精确 TF artifact 下载、source RAM package binding、stock-QCDT intake 和 bundle SHA256SUMS。
- Stock boot `evidence/y35a-20261102/stock-boot.img`：67,108,864 bytes，SHA-256 `92611f876a022fb5af1138f0591f5dafe2b359a226b2f0b28d292211f2fec012`；stock QCDT SHA-256 `4e717950b65b1a65a3071d8935f9aa5e47e595ec6df9d80679d306a68342c010`。

## 资格边界

最终 bundle 明确为 `bootable=false`、`runtime_qualified=false`、`device_run_allowed=false`、`runtime_selection_status=unverified`，且 eMMC fallback 为 `unavailable-no-eMMC-APFS-root-UUID`。这证明了 CI 输入和 provenance 闭环，不证明 XNU 已挂载 TF root、`/private/var`、eMMC fallback、Y35A 启动或 SpringBoard。

## 下一步

在 GitHub Actions 中实现并验证 linked `IOFindBSDRoot`/`vfs_mountroot` 的 TF UUID 选择、`/private/var` 挂载、eMMC UUID/fallback 分支，再补 package/probe gates。保持 `device_run_allowed=false`，不访问设备、TF、USB、`/Volumes/Mobile` 或持久分区。
