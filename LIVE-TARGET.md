# UniXNU 实时目标

更新时间：2026-11-29T20:09:25Z。最终目标仍是 iOS 12.4.1 在 vivo Y35A 真机启动并可交互。没有该设备上的启动、launchd 或 SpringBoard 证据；D1、D2、D3 均未达成。

## 最终验收

- D1：同一精确镜像在 Y35A 上连续三次进入 launchd，每次稳定运行十分钟，并有绑定镜像的新鲜证据。
- D2：显示真实 SpringBoard 主屏幕，触摸和实体按键产生可观察响应。
- D3：完成驱动矩阵的功能性验收。

## 当前阶段：同一源版本的 fallback-v3 native build

所有 UniXNU 编译、测试、静态门禁、package/image 验证只在 GitHub Actions。本机不运行 UniXNU 项目验证；不操作设备、TF、USB、fastboot、adb、串口或持久分区。`device_run_allowed=false`。仓库必须维持 PUBLIC。

- R208 validation run `46304438905` 在 topic commit `f237dc4766e34d2a0bcffdc8460ca8282b806c11` 上成功，manifest、全部 host/link 合同、XNU 和 IOStorageFamily 头生成、QcomSdcard/QcomSdcc objects、统一归档 assembly 和 upload 均通过。producer artifact ID `15327552181`，digest `sha256:7396a616fa979782e515764f9ea25e57e25bb3d8b43665fb19a1c78e4ad3cf8e`，大小 `426935`；archive `libQcomStorage.a` SHA `f4a0027dbcd788492d988e47aa50465cb533c5260c880d59f1b5e2ddd37fc4ec`，大小 `238552`。R208 manifest 的 latest producer 已更新为这次 run。
- Fallback-v3 native manifest 仍绑定已审计的 bundle run `46299215934` / artifact `15325860651`。该归档 SHA 与最新 producer 完全相同；两份 bundle 均来自相同 R208 driver source 和 producer implementation。当前 native candidate 仍未编译/链接。
- Native plan run `46302269567` overall success 是 false-green：计划步骤实际输出 `ok:false`，因 verifier SHA 与 source-provenance 不一致，且旧 shell 管道缺少 `pipefail`。Lesson `L-2026-11-30-09` 已记录；该 run 不作放行证据。
- 修复已推送到 `f237dc4`：native plan 使用 `set -euo pipefail`，fallback-v3 manifest 的 verifier SHA 与 source provenance 对齐，并加入管道失败回归契约。之后 R208 validation `46303610453`、`46304102296` 先后因源文件哈希 pin 过期而在 manifest gate 正确失败；两次没有编译驱动。对应 exact-SHA audit outputs 已逐项回填。
- 当前 topic commit 是 `f237dc4766e34d2a0bcffdc8460ca8282b806c11`，其完整 R208 validation `46304438905` 已通过。需要在这个最终 SHA 上重跑 native `execute=false` plan，并检查计划 JSON 明确 `ok=true`。只有如此才进行一次 `execute=true` native build。

## 下一步

在 `f237dc4` 上运行 fallback-v3 native plan-only，固定 XNU `494ffe1c29d37ca720c37328feb83069c9641b67`、manifest `ci/native-build-manifest.r208-fallback-v3.json` 和 storage bundle run `46299215934` / artifact `15325860651`。必须同时确认 Actions job success 与 `native-build-plan.json` 中 `ok=true`。之后仅在同一 SHA 执行一次 native build；成功后再把精确 kernel run/artifact 交给 package workflow。R208 bundle、package validate、APFS control 和任何离线产物都不是 Y35A 真机启动证据。

仓库必须保持 PUBLIC。禁止访问 `/Volumes/Mobile`。本轮没有设备或持久分区操作；D1/D2/D3 仍未完成。
