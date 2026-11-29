# UniXNU 实时目标

更新时间：2026-11-29T17:18:12Z。最终目标仍是 iOS 12.4.1 在 vivo Y35A 真机启动并可交互。D1、D2、D3 均未达成；没有真机启动、launchd 或 SpringBoard 证据。

## 最终验收

- D1：同一精确镜像在 Y35A 上连续三次进入 launchd，每次稳定运行十分钟，并有绑定镜像的新鲜证据。
- D2：显示真实 SpringBoard 主屏幕，触摸和实体按键产生可观察响应。
- D3：完成驱动矩阵的功能性验收。

## 当前阶段：same-source eMMC/TF native bundle

所有 UniXNU 编译、测试、静态门禁、package/image 验证只在 GitHub Actions。本机没有运行 UniXNU 构建或项目测试；本轮没有操作设备、TF、USB、fastboot、adb、串口或持久分区。`device_run_allowed=false`。仓库必须维持 PUBLIC，这是用户在本轮明确重申的要求。

本地 topic 含两个尚未推送的实现提交 `800096316413ce7d640828f5d80a0b01355da55d` 与 `0c6877d212a6d55c7950e9b2d9f93a8aa29622f4`，以及随后记录该阶段的状态同步提交；远端仍停在 `a942506b1123f5a88851aad6ba34897f41a1da05`。三个本地提交都标记跳过自动 CI，因为新源码哈希尚未由 Actions audit 取得。用户给出的 stock boot 文件已跟踪在远端基线：`evidence/y35a-20261102/stock-boot.img`，67,108,864 字节，SHA-256 `92611f876a022fb5af1138f0591f5dafe2b359a226b2f0b28d292211f2fec012`。

- Current-commit package producer `46272836501` and same-commit stock-QCDT intermediate `46277622766` succeeded. The TF/APFS artifact is ID `15316094786`, digest `sha256:0d58d547aeed6266dd43f4e892a8f040f57f00b1cd19405a5d7c460e889b8fb4`; stock QCDT SHA-256 is `4e717950b65b1a65a3071d8935f9aa5e47e595ec6df9d80679d306a68342c010`.
- Final consumer `46278152005` uploaded diagnostic artifact ID `15316769088`, digest `sha256:5007af4f759ac9ac5f8fc773f1846df0fc55572d6f736cbb2b2695e2e8ac0540`. Its embedded manifest reveals it used native run `46086948983`, kernel source SHA `332843f…`, while package source was `a942506…`. That older kernel linked only `libQcomSdcard.a` and has zero `_native_sdcc_*` symbols. Treat this artifact as a hash-closed diagnostic, not as a current-source or eMMC-capable candidate.
- Unified storage producer/native consumer code is committed locally but not pushed or verified by Actions. The design is one `libQcomStorage.a` containing the shared IOStorage implementation plus both driver objects, with ordered `tf-storage` and `userdata-window` role manifests. The bundle records producer implementation hashes, both object paths/sizes/hashes, compile-report hashes, the combined object, archive member list and payload hash. The fallback-v3 native manifest still points to the old single-driver artifact and must be rebound to the exact new producer output before native dispatch.

## 下一步

R208 audit-only run `46286749804` succeeded; standard validation `46287502246` exposed duplicated pins, then `46287835325` exposed one stale test error-string expectation. The assertion correction was pushed as `688e1d8`, and its run `46288690068` passed earlier gates but found that same test file's pin had not been refreshed after the edit. The exact hash is now set from that run's audit output and recorded in lesson L-2026-11-29-23. Push the pin correction and rerun validation. If the source/contract/header/dual-object/bundle job passes, bind its real artifact into fallback-v3 native manifest and continue exact-commit native then package runs. Keep `device_run_allowed=false`; do not operate the device, card, USB or `/Volumes/Mobile`.
