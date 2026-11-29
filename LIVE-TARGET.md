# UniXNU 实时目标

更新时间：2026-11-29T22:54:31Z。最终目标仍是 iOS 12.4.1 在 vivo Y35A 真机启动并可交互。当前没有 Y35A 启动、launchd 或 SpringBoard 证据；D1、D2、D3 均未达成。

## 最终验收

- D1：同一精确镜像连续三次在 Y35A 进入 launchd，每次稳定十分钟且没有 panic 或看门狗复位。
- D2：显示 SpringBoard 主屏幕，触摸和实体按键产生可观察响应。
- D3：P0、P1 驱动取得功能性确认；P2 通过升级阶梯或形成有证据的暂不可行结论。

## 当前阶段：R208 TF/APFS diagnostic package 已闭合，linked root path 未闭合

所有 UniXNU 编译、链接、测试、静态门禁、package 和 probe 仍只在 GitHub Actions 执行。本机不运行 UniXNU 验证；不访问 `/Volumes/Mobile`；不操作设备、TF、USB、fastboot、adb、串口或持久分区。仓库保持 PUBLIC，`device_run_allowed=false`。

- Native execute run `46317437468` 在 commit `63bad1178bcaac744579d4762480dc92839593f8` 成功。Kernel SHA-256 为 `1e8c20e7e82ea7967d598872559542b2769bcbb483be7a2fbd82188d70cd89f2`；artifact `15332842190`，digest `sha256:6fc7ab98af832ea82a034c5df225c1cc64a39e551c2b3da77d6b5695b7a6b2b7`。统一 `libQcomStorage.a` 同时绑定 QcomSdcard 和 QcomSdcc。
- Package producer run `46318835566` 成功。Root-tree artifact `15333077194`，digest `sha256:e5023989ac1b435c6fd2c86e66f02abf16e57d8098cac811091f2b39fd123200`。
- Combined System/Data APFS run `46315529407` 成功。Artifact `15332977821`，digest `sha256:1921a01957e6c6ac894c4796345f24aaaefb22b8258fb007530d90bb97fccebe`；该产物明确是离线 `bootable=false` 候选。
- TF/APFS intermediate run `46319265547` 成功。Artifact `15333012807`，digest `sha256:b5dbe545de2dfc5ccd646566057b6b28f62bc05922f3296b94acb8b1db958d5d`；stock boot SHA `92611f876a022fb5af1138f0591f5dafe2b359a226b2f0b28d292211f2fec012`，stock QCDT SHA `4e717950b65b1a65a3071d8935f9aa5e47e595ec6df9d80679d306a68342c010`，TF image SHA `779be68945cc9204f726cc05301a2497bfeeba3fa2a0a4a210fe3df95648e6fb`。
- External-root diagnostic consumer run `46319763991` 成功。Artifact `15333825175`，digest `sha256:2641026d475e54516b46cb9389bf6fe0e1b774f4baf1f16d629524da8efab491`；TF UUID `DC190A22-2363-4DE1-9C88-4596E61AFC56` 已进入 boot args。

## 当前未闭合项与下一步

Package report 明确为 `offline-external-root-diagnostic-bundle-built`：`bootable=false`、`runtime_qualified=false`、`root_selection_status=unverified`、`emmc_fallback_status=unavailable`、`springboard_included=false`、`touch_runtime_validated=false`。下一步是固定参考仓库和 exact XNU 4903 source evidence，新增并验证 TF UUID root selection、`/private/var` Data mount、真实 eMMC failure fallback 以及对应 linked/package gates；这些完成前不得生成设备运行计划或写卡。
