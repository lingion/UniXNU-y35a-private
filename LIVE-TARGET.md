# UniXNU 实时目标

更新时间：2026-11-30T02:00:38Z。唯一目标仍是 iOS 12.4.1 在 vivo Y35A 真机启动并可交互；当前没有 Y35A 启动、launchd 或 SpringBoard 证据，D1、D2、D3 均未达成。

## 最终验收

- D1：同一精确镜像连续三次在 Y35A 进入 launchd，每次稳定十分钟且没有 panic 或看门狗复位。
- D2：显示 SpringBoard 主屏幕，触摸和实体按键产生可观察响应。
- D3：P0、P1 驱动取得功能性确认；P2 通过升级阶梯或形成有证据的暂不可行结论。

## 当前阶段：prelink consumer path repair validated; current-HEAD native artifact pending

所有 UniXNU 编译、链接、测试、静态门禁、package 和 probe 仍只在 GitHub Actions 执行。本机不运行 UniXNU 验证；不访问 `/Volumes/Mobile`；不操作设备、TF、USB、fastboot、adb、串口或持久分区。仓库保持 PUBLIC，`device_run_allowed=false`。

- Native execute `46322191623` 成功，精确绑定 HEAD `7e382a1d2e58044d9faf89d42a18b3dc82543e75`。Kernel SHA-256 `3ce7c82d8ba2c5f652b9037c2c82a2f905d1baf3e68eeadff36d904e7922328a`；artifact `15335036232`，digest `sha256:76f19e9d99521a3c6ac6b66fe6570f980295873d509cbb9bd929b3cab1ebb921`。统一 `libQcomStorage.a` 同时绑定 QcomSdcard 和 QcomSdcc。
- Package producer `46323101690` 成功，精确绑定 HEAD `7e382a1d2e58044d9faf89d42a18b3dc82543e75`。Root-tree artifact `15334687183`，digest `sha256:79ca39b72567e18cbc8a3b3f9d39091ac32cfafcd747cc143cbf2316d6d6ff46`；同 run 也产出 pinned iOS 12.4.1 System source。
- TF/APFS intermediate `46323458287` 成功，精确绑定 HEAD `7e382a1d2e58044d9faf89d42a18b3dc82543e75`，并真实消费 `evidence/y35a-20261102/stock-boot.img`。Artifact `15335136697`，digest `sha256:b96a5764268cd220b0ac5f23d5df14a0e430d5b2cb0b182cf6f3a617a1159c6c`；stock boot SHA `92611f876a022fb5af1138f0591f5dafe2b359a226b2f0b28d292211f2fec012`；stock QCDT SHA `4e717950b65b1a65a3071d8935f9aa5e47e595ec6df9d80679d306a68342c010`；TF image SHA `4b9794f979e72c754107a99ea8f8a7c8554639a43499ed18adfb346c871982e2`；TF UUID `3F77ECE0-9BC3-4BE6-8E7E-98E843022243`。
- Exact consumer `46323696955` 成功，消费上述 native/TF artifacts。Diagnostic artifact `15335102651`，digest `sha256:d341529559d178634757100b4f36fd88c7293ce596d1bddd7c3dbcfa73501295`。
- Follow-up exact-root consumer `46334176795` succeeded on source SHA `99f5839d426005b422c2a37e0ae18a5bb25a172d`, consuming native run `46331285865` and TF intermediate `46333713824`. It produced `y35a-tf-root-diagnostic-46334176795`, artifact `15338848200`, digest `sha256:1b7a258a24ef9666116f9b681f41970bf487da99c060d311382805ae13b9b73e`; report keeps `bootable=false`, root selection unverified, card binding pending and eMMC fallback unavailable.
- Commit `0506d427309aeebf5d184a88f55384ff7def2539` passed package validation run `46335019723` and host validation `46335019737`. Native execute `46335116288` succeeded on that exact SHA; kernel SHA-256 `d04eacf2b4f500e1ffe2ffdb43f767ae62dc170c9a9341aaa468ac1626396688`, artifact `15340490019`, API digest `sha256:a68d2908af4526b19b78a8323485584c6bb85d1454462d92abb621cf3eae8a2f`. It binds the fallback-v3 ordered patches and unified storage archive `libQcomStorage.a`.
- Prelink consumer run `46336214868` downloaded that exact artifact and verified its API digest, then failed before native internal-provenance validation because `download-artifact@v4` extracted files beneath `native-kernel/unixnu-kernel-46335116288/`, while the consumer expected `native-kernel/kernel-artifact.json`. The prelink runner was skipped; the diagnostic upload had no artifact because its staging directory was not initialized yet. No prelink candidate was generated.
- The repair was pushed in commits `e4b899b` (artifact layout, prelink-mode exclusion, early diagnostic staging, L-17/L-18) and `35c7bd6` (scope the combined APFS merge-multiple assertion to its own job). Package validation `46337755500` passed on exact SHA `35c7bd63b47ac41795233a6967fa28179589495b`, including 215 contract tests, exact fallback-v3 source apply, and TF/APFS design validation; host validation `46337755606` also passed. Push-triggered prelink/native/package execution jobs were skipped as expected. The fix has not yet run in prelink mode.

## 当前未闭合项与下一步

最终 consumer 报告明确为 `offline-external-root-diagnostic-bundle-built`：`bootable=false`、`runtime_qualified=false`、`root_selection_status=unverified`、`emmc_fallback_status=unavailable-no-eMMC-APFS-root-UUID`、`springboard_included=false`、`touch_runtime_validated=false`、`card_binding.status=pending`。

Package contract and host validations now pass on `35c7bd6`. Next, append this status correction, run one fallback-v3 native execute on the resulting final source SHA, then consume that exact kernel artifact in prelink mode. The consumer fix has only been contract-validated so far; its actual prelink dispatch is still required.

XNU 4903 源码审查确认 `vfsinit()` 早于 `vfs_mountroot()`，内置 VFS 表没有 APFS 项；`mountroot_post_hook` 在 root 已挂载且 PID 1 已创建后执行，不能实现 APFS root provider。接续阶段应把 APFS KEXT 在 root selection 前加载/注册作为一个独立候选，并通过 Actions source/link gate 检查；其后再处理 `IOFindBSDRoot` root mount、launchd 前 `/private/var` Data mount 和有真实 eMMC UUID 的 fallback。所有离线产物仍不能替代 linked/runtime evidence；这些完成前不得生成设备运行计划或写卡。
