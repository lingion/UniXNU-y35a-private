# UniXNU 实时目标

更新时间：2026-11-29T19:37:45Z。最终目标仍是 iOS 12.4.1 在 vivo Y35A 真机启动并可交互。没有该设备上的启动、launchd 或 SpringBoard 证据；D1、D2、D3 均未达成。

## 最终验收

- D1：同一精确镜像在 Y35A 上连续三次进入 launchd，每次稳定运行十分钟，并有绑定镜像的新鲜证据。
- D2：显示真实 SpringBoard 主屏幕，触摸和实体按键产生可观察响应。
- D3：完成驱动矩阵的功能性验收。

## 当前阶段：fallback-v3 same-source native build

所有 UniXNU 编译、测试、静态门禁、package/image 验证只在 GitHub Actions。本机不运行 UniXNU 项目验证；不操作设备、TF、USB、fastboot、adb、串口或持久分区。`device_run_allowed=false`。仓库必须维持 PUBLIC。

- 公开 topic `codex/unixnu-ci-package-v2` 当前已推送至 `cc02c4bbbd7180ba6a5f09ed7618263c77771e2f`。fallback-v3 native manifest 已绑定 R208 双驱动 bundle：producer run `46299215934`、artifact ID `15325860651`、artifact digest `sha256:ab0c5ff0e3a9da75901987ef44261a5c2896dba0281723960d22d2d349278596`、统一归档 `libQcomStorage.a`、bundle manifest SHA `7c199a6e881a13b7eb20b4b0a9bfb40311d7adb3a2b3a9abc33173dc571ce937`。Producer CI 把 `QcomSdcard` 与 `QcomSdcc` 对象按序合并；尚未链接进 XNU kernel。
- Package run `46301801996` 的 `validate` job 成功：package contracts 与 fallback-v3 exact-XNU source-apply gate 均通过；`package`、`tf-apfs-intermediate` 等下游 jobs 因 push 没有 native run ID 而按设计跳过，没有产出包。UniXNU validation run `46301801876` 的 `host-validation` job 成功。
- 旧 native plan run `46300950330` 已取消，未执行 kernel build，也未产出 kernel artifact。它不是通过的计划门。
- 修正后的 fallback-v3 测试现在验证 producer identity 一致、统一归档名、`QcomSdcard`/TF 和 `QcomSdcc`/eMMC 顺序；package contract 和精确源码门已由 Actions run `46301801996` 验证通过。

## 下一步

以当前 topic SHA 执行 fallback-v3 native `execute=false` plan gate，manifest 固定为 `ci/native-build-manifest.r208-fallback-v3.json`，driver bundle 固定为 run `46299215934` / artifact `15325860651`。计划门通过后，才在同一精确 SHA 上执行一次 `execute=true` native build。Kernel artifact 成功后，以同一 SHA、run 和 artifact ID/digest 派发 package workflow；核对 package job 实际执行与产物资格，不把诊断 RAM 包、APFS control image、TF intermediate 或 CI 绿灯写成设备启动成功。

仓库当前为 PUBLIC，用户要求持续保持 PUBLIC。禁止访问 `/Volumes/Mobile`。设备和持久分区未操作；D1/D2/D3 仍未完成。
