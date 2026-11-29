# UniXNU 实时目标

更新时间：2026-11-29T20:02:44Z。最终目标仍是 iOS 12.4.1 在 vivo Y35A 真机启动并可交互。没有该设备上的启动、launchd 或 SpringBoard 证据；D1、D2、D3 均未达成。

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
- Native plan run `46302269567` 的 overall conclusion 是 success，但 plan step 实际输出 `ok:false`：native manifest static-verifier SHA `0368793c...` 与 source-provenance SHA `8cfd9e10...` 不一致。旧 shell 管道未启用 `pipefail`，让 `tee` 的 0 退出码掩盖了 plan 失败。该 run 是 false-green plan，不得作为 `execute=true` 放行依据；没有编译或 kernel artifact。Lesson `L-2026-11-30-09` 已记录。
- 已修正 fallback-v3 manifest 的 verifier SHA，并给 native plan step 加 `set -euo pipefail`；新增 CI 合同测试锁住 strict shell 位于 `python --plan-only | tee` 之前。R208 validation run `46303610453` 拒绝了两项已编辑但 source pin 未更新的文件；失败发生在 manifest source-hash gate，后续检查均跳过。Lesson `L-2026-11-30-10` 已记录。
- 同一 SHA 的 audit-only run `46303625272` 成功，artifact `15326956582` / digest `sha256:2b4a615bfcbf842e64112da6370f837b6d6b3a1fdc12db686cff8a34be7db00f` 提供了新 native workflow 和 native gate test hashes。当前继续更新源 manifest，包括 latest successful unified-bundle provenance 和回归夹具；尚未通过 full R208 validation。
- Commit `ce15d07` 更新了双驱动 producer manifest 与 source pins。其 R208 validation run `46304102296` 再次正确拒绝一个改动后的测试哈希（`tests/test_r208_storage_abi_contract.py`）；同 run 的 audit artifact `15326852472` / digest `sha256:d8ebecccab2a3393c8929d25b070005c191d1da905f0c87426b4be318a876c5b` 给出新 SHA `df31fdf78d06b0b73d27922ea8bc8d220b9df25e56b337ff21f0ff840718c7f2`。已更新本地源 manifest，待提交后由 R208 validation 复验。

## 下一步

提交并推送最新 R208 manifest test hash；确认 R208 完整 validation 通过（不只是 audit-only）。随后在最终精确 SHA 上重跑 `execute=false` plan，并要求 JSON `ok=true` 与 job 结论都成功。只有之后才执行一次 `execute=true` native build；成功后将精确 kernel run/artifact 消费到 package workflow。

仓库当前为 PUBLIC，用户要求持续保持 PUBLIC。禁止访问 `/Volumes/Mobile`。设备和持久分区未操作；D1/D2/D3 仍未完成。
