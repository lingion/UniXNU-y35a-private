# UniXNU 实时目标

更新时间：2026-11-29T17:36:04Z。最终目标仍是 iOS 12.4.1 在 vivo Y35A 真机启动并可交互。D1、D2、D3 均未达成；没有真机启动、launchd 或 SpringBoard 证据。

## 最终验收

- D1：同一精确镜像在 Y35A 上连续三次进入 launchd，每次稳定运行十分钟，并有绑定镜像的新鲜证据。
- D2：显示真实 SpringBoard 主屏幕，触摸和实体按键产生可观察响应。
- D3：完成驱动矩阵的功能性验收。

## 当前阶段：same-source eMMC/TF native bundle

所有 UniXNU 编译、测试、静态门禁、package/image 验证只在 GitHub Actions。本机没有运行 UniXNU 构建或项目测试；本轮没有操作设备、TF、USB、fastboot、adb、串口或持久分区。`device_run_allowed=false`。仓库必须维持 PUBLIC，这是用户在本轮明确重申的要求。

公开 topic 已推送到 `4a992f5ca1516e88143fee2a65d2ef84b32cc2d6`；当前 worktree 有未提交的 archive payload diagnostic edits。此前 WIP 提交将 R208 producer 改为一个统一归档并绑定两个存储角色。用户给出的 stock boot 文件已跟踪：`evidence/y35a-20261102/stock-boot.img`，67,108,864 字节，SHA-256 `92611f876a022fb5af1138f0591f5dafe2b359a226b2f0b28d292211f2fec012`。

- Current-commit package producer `46272836501` and same-commit stock-QCDT intermediate `46277622766` succeeded. The TF/APFS artifact is ID `15316094786`, digest `sha256:0d58d547aeed6266dd43f4e892a8f040f57f00b1cd19405a5d7c460e889b8fb4`; stock QCDT SHA-256 is `4e717950b65b1a65a3071d8935f9aa5e47e595ec6df9d80679d306a68342c010`.
- Final consumer `46278152005` uploaded diagnostic artifact ID `15316769088`, digest `sha256:5007af4f759ac9ac5f8fc773f1846df0fc55572d6f736cbb2b2695e2e8ac0540`. Its embedded manifest reveals it used native run `46086948983`, kernel source SHA `332843f…`, while package source was `a942506…`. That older kernel linked only `libQcomSdcard.a` and has zero `_native_sdcc_*` symbols. Treat this artifact as a hash-closed diagnostic, not as a current-source or eMMC-capable candidate.
- Latest R208 validation run `46289148024` on `c4f4416` passed manifest validation, all host contracts, exact XNU/IOStorageFamily fetch, XNU header generation, and both QcomSdcard and QcomSdcc object compiles. Bundle assembly failed on archive payload round-trip. Diagnostic artifact ID `15321134218`, digest `sha256:a0d07f457add17ea1b219a308bbe565cd22ee3071f3946a9de59298968460db7`, contains 23 producer files but no accepted `driver-bundle.json`; it is not a successful bundle. Lesson L-2026-11-29-24 records that failure boundary.
- Current local code now extracts using the exact member spelling returned by `ar -t` and prints expected/actual SHA and size on mismatch. This patch is uncommitted and has no Actions audit or validation yet. The fallback-v3 native manifest still points to an old single-driver artifact and must be rebound only after a successful producer output.

## 下一步

Archive-member diagnostic fixes are pushed in `d0c3770`; audit-only run `46290344100` passed and produced hash artifact `15322220068` (`sha256:c5e0eea0e5f8cd9a842fe97f7dab6d0b15ac6fe2ffbf75bf7fa1be43f2a1f5ef`). The audited pins are staged locally. Push those pins and rerun normal R208 validation. The producer is complete only when strict archive payload verification passes and a full bundle manifest is uploaded. Then bind that exact bundle into fallback-v3 native manifest, run native on the same source SHA, and consume only its exact artifact in package. Keep `device_run_allowed=false`; do not operate the device, card, USB or `/Volumes/Mobile`.
