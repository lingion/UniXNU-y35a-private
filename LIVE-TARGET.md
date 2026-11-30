# UniXNU 实时目标

更新时间：2026-11-30T03:01:05Z。唯一目标仍是 iOS 12.4.1 在 vivo Y35A 真机启动并可交互；目前没有 Y35A launchd 或 SpringBoard 证据，D1、D2、D3 均未达成。

## 最终验收

- D1：同一组镜像连续三次进入 launchd PID 1，每次稳定十分钟且无 panic 或看门狗复位。
- D2：显示 SpringBoard 主屏幕，触摸和实体按键产生可观察响应。
- D3：P0、P1 驱动取得功能性确认；P2 通过升级阶梯或形成有证据的暂不可行结论。

## 当前阶段：legacy KernelCache decode 已合同验证；等待同 SHA native 与真实 prelink

仓库 `lingion/UniXNU-y35a-private` 已由用户指定保持 PUBLIC。所有 UniXNU 构建、测试、静态门禁、打包和哈希闭包只在 GitHub Actions。当前不操作设备、TF、USB、fastboot、adb、串口或持久分区；`device_run_allowed=false`。移动盘上的用户指定文件可以按精确路径只读核对；本机不做 UniXNU 编译或验证。

- 修复提交 `a7d41e82ea3f8bd0d59abaaeadfcfbf79f3fecde` 已推送。其 Actions validation run `46343642925` completed/success：LZSS 固定依赖安装成功，232 个合同测试通过、3 个预期跳过，fallback-v3 exact-XNU apply gate 与 TF/APFS 设计门通过。
- `46343642925` 是 push validation：`prelink-diagnostic`、`package`、TF/APFS 等执行 job 均 skipped，artifact API 为空；尚未对真实 IPSW 执行解码。
- 旧 prelink run `46339562208` 的首个实际失败是把 16G102 `complzss` payload 送入 LZFSE decoder，日志为 `ERROR: decode failed (stream mode)`。当前代码按 magic 分派，并校验 complzss 头、解压长度、Adler-32、ARM64 Mach-O 范围/CPU 类型及 16G102 解压缓存 SHA/大小。
- 用户指出的移动盘原件 `/Volumes/Mobile/unixnu-research/evidence/y35a-20261102/stock-boot.img` 已直接只读核对：67,108,864 字节，SHA-256 `92611f876a022fb5af1138f0591f5dafe2b359a226b2f0b28d292211f2fec012`。Git 跟踪副本大小与 SHA 完全相同。Actions run `46323458287` 已从该跟踪路径提取 stock QCDT；无需重建或重新导入此资产。

## 下一步

1. 先把本次事实同步提交到 topic；随后以当时 branch tip SHA 派发一次 fallback-v3 `execute=true` native build，使用 pinned XNU `494ffe1c29d37ca720c37328feb83069c9641b67`、manifest `ci/native-build-manifest.r208-fallback-v3.json` 和 manifest 固定的 unified `libQcomStorage.a` artifact。要求 native job 与 kernel artifact contract 成功。
2. 用该 native run 的精确 artifact ID、digest、commit 和同 SHA workflow_dispatch 运行 prelink consumer；核对 macOS 上依赖安装、真实 IPSW 解码、缓存字节数/SHA 与 candidate report，再根据第一条实际失败日志继续修复。
3. prelink 后继续 APFS provider 在 `vfs_mountroot()` 前注册、linked root selection、launchd 前 `/private/var` 挂载及 eMMC fallback。所有离线结果保持 offline-only，不能替代设备启动证据。
