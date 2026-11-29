# UniXNU 实时目标

更新时间：2026-11-29T19:30:13Z。最终目标仍是 iOS 12.4.1 在 vivo Y35A 真机启动并可交互。没有该设备上的启动、launchd 或 SpringBoard 证据；D1、D2、D3 均未达成。

## 最终验收

- D1：同一精确镜像在 Y35A 上连续三次进入 launchd，每次稳定运行十分钟，并有绑定镜像的新鲜证据。
- D2：显示真实 SpringBoard 主屏幕，触摸和实体按键产生可观察响应。
- D3：完成驱动矩阵的功能性验收。

## 当前阶段：fallback-v3 same-source native build

所有 UniXNU 编译、测试、静态门禁、package/image 验证只在 GitHub Actions。本机不运行 UniXNU 项目验证；不操作设备、TF、USB、fastboot、adb、串口或持久分区。`device_run_allowed=false`。仓库必须维持 PUBLIC。

- 公开 topic `codex/unixnu-ci-package-v2` 当前已推送至 `b4dd588ef92987f5b47a3285686faa3370767cdd`。fallback-v3 native manifest 已绑定 R208 双驱动 bundle：producer run `46299215934`、artifact ID `15325860651`、artifact digest `sha256:ab0c5ff0e3a9da75901987ef44261a5c2896dba0281723960d22d2d349278596`、统一归档 `libQcomStorage.a`、bundle manifest SHA `7c199a6e881a13b7eb20b4b0a9bfb40311d7adb3a2b3a9abc33173dc571ce937`。Producer CI 把 `QcomSdcard` 与 `QcomSdcc` 对象按序合并；尚未链接进 XNU kernel。
- Package contract run `46300929526` 在 `Test package contracts` 失败：一个 fallback-v3 测试仍固定旧 producer run `46064499637`。其余 207 项测试中 206 项通过，3 项按设计跳过；精确源门和后续 jobs 未运行。Lesson `L-2026-11-30-07` 已记录根因。
- Native plan run `46300950330` 已取消，未执行 kernel build，也未产出 kernel artifact。取消是为了先修复上面已证实的旧 run ID 测试断言，避免继续在待替换 SHA 上重复昂贵的 native 输入准备。
- 测试现改为约束 manifest 内 producer identity 一致性、统一归档名和双驱动顺序；此修改及状态账本尚待提交和 Actions 验证。

## 下一步

提交并推送测试/状态修正；先让 package contract 与同一 SHA 的 native plan gates 在 GitHub Actions 通过。plan gate 通过后，只在同一精确 SHA 上执行一次 `execute=true` native build，消费 R208 bundle `46299215934` / artifact `15325860651`。Native kernel artifact 成功后，必须以同一源 SHA、该 run 和 artifact identity 派发 package workflow；检查 package job 实际执行、包内组件和资格，不把诊断 RAM 包、APFS control image、TF intermediate 或 CI 绿灯写成设备启动成功。

仓库当前为 PUBLIC，用户要求持续保持 PUBLIC。禁止访问 `/Volumes/Mobile`。设备和持久分区未操作；D1/D2/D3 仍未完成。
