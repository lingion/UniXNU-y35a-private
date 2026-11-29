# UniXNU 实时目标

更新时间：2026-11-29T20:16:29Z。最终目标仍是 iOS 12.4.1 在 vivo Y35A 真机启动并可交互。没有该设备上的启动、launchd 或 SpringBoard 证据；D1、D2、D3 均未达成。

## 最终验收

- D1：同一精确镜像在 Y35A 上连续三次进入 launchd，每次稳定运行十分钟，并有绑定镜像的新鲜证据。
- D2：显示真实 SpringBoard 主屏幕，触摸和实体按键产生可观察响应。
- D3：完成驱动矩阵的功能性验收。

## 当前阶段：fallback-v3 same-source native build

所有 UniXNU 编译、测试、静态门禁、package/image 验证只在 GitHub Actions。本机不运行 UniXNU 项目验证；不操作设备、TF、USB、fastboot、adb、串口或持久分区。`device_run_allowed=false`。仓库必须维持 PUBLIC。

- 完整 R208 validation run `46305228378` 在 topic SHA `87e1e7f25a7d01d4ea89dcfca535e32084abf22b` 上成功：source manifest、所有 host/link contracts、精确 XNU/IOStorageFamily、headers、两个 storage objects、统一归档 payload/composition 和上传均通过。
- Producer artifact `r208-native-storage-drivers-46304438905` 的 ID 为 `15327552181`，API digest `sha256:7396a616fa979782e515764f9ea25e57e25bb3d8b43665fb19a1c78e4ad3cf8e`，大小 `426935` 字节；归档 SHA `f4a0027dbcd788492d988e47aa50465cb533c5260c880d59f1b5e2ddd37fc4ec`，大小 `238552` 字节。该 run 与 source 中已固定的 driver source/producer implementation 一致。
- Fallback-v3 native manifest 继续绑定已审计 bundle run `46299215934` / artifact `15325860651`；该 artifact 的归档 SHA 与 latest artifact 完全相同。保留此不可变输入绑定，不在当前计划中途更换。
- Native plan run `46302269567` 虽显示 overall success，但其 plan JSON `ok=false`，原因是 verifier SHA 与 provenance 不一致；旧 shell pipeline 的 `tee` 隐藏失败状态。该 run 无效，不作为放行依据。fail-closed shell 和 native plan regression contract 已通过后续 host-validation。
- Package validation run `46301801996` 的合同与 exact-XNU source gate 通过；因为 push event 没有 native run ID，package 和 TF/APFS artifacts 按设计跳过，不代表包已生成。

## 下一步

在最新 topic SHA `87e1e7f25a7d01d4ea89dcfca535e32084abf22b` 上派发 fallback-v3 native plan-only，固定 XNU `494ffe1c29d37ca720c37328feb83069c9641b67`、manifest `ci/native-build-manifest.r208-fallback-v3.json`、driver run `46299215934` / artifact `15325860651`。必须同时检查 Actions job success 及 `native-build-plan.json` 中 `ok=true`。只有该 plan 通过后，才在同一 SHA 执行一次 `execute=true` native build。Kernel artifact 成功后，再以 exact run/artifact 派发 package workflow。

仓库必须保持 PUBLIC。禁止访问 `/Volumes/Mobile`。本轮没有设备或持久分区操作；离线 artifact 与 CI 通过均不构成 Y35A 启动证据，D1/D2/D3 仍未完成。
