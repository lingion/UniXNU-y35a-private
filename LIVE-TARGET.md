# UniXNU 实时目标

更新时间：2026-11-30T05:58:24Z。唯一目标仍是 iOS 12.4.1 在 vivo Y35A 真机启动并可交互；目前没有 Y35A launchd 或 SpringBoard 证据，D1、D2、D3 均未达成。

## 最终验收

- D1：同一组镜像连续三次进入 launchd PID 1，每次稳定十分钟且无 panic 或看门狗复位。
- D2：显示 SpringBoard 主屏幕，触摸和实体按键产生可观察响应。
- D3：P0、P1 驱动取得功能性确认；P2 通过升级阶梯或形成有证据的暂不可行结论。

## 当前阶段：Phase-A AMFI source candidate / CI pin audit pending

仓库 `lingion/UniXNU-y35a-private` 已由用户指定保持 PUBLIC。所有 UniXNU 构建、测试、静态门禁、打包和哈希闭包只在 GitHub Actions。当前不操作设备、TF、USB、fastboot、adb、串口或持久分区；`device_run_allowed=false`。移动盘上的用户指定文件可以按精确路径只读核对；本机不做 UniXNU 编译或验证。

- 最新同 SHA native build `46344756751`（`bf2ae1868fed9f3ac4ac7c93e2588d69e1a26b04`）成功，kernel SHA-256 为 `7ac37ae3dcfd06e1cc25abfc0415a1fbbd0903534eb41ec52beb50600105cd8a`，artifact ID `15343024690`，API digest `sha256:b86dce4fced1cff1bb17de25349daf35a0f24e618584ef5a7ac2e5e49cf79bdf`。这是上一版源码的旧候选，不能当作当前未提交 Phase-A patch 的 kernel。
- 预链接 run `46345987262` 在同一 SHA 上成功下载和验证 kernel，并成功下载、解码 16G102 KernelCache；XnuPrelink 随后因缺少 `_pmap_lookup_in_loaded_trust_caches` 失败。其余 package、TF/APFS jobs skipped。诊断 artifact `15343789655`，digest `sha256:9daa4c2af82d457996d99315563aa42a12e6a84c1803d18f98dffa6c5a3c7869`。失败不是 stock boot 输入问题。
- 当前未提交代码准备 PID 1、request `0x5a` 专用的 Phase-A AMFI policy 和 emitter 前完整 binding-closure 审计。Manifest 明确为 `pin-audit-pending`；此阶段不得 native build，也不得把 source apply 记为通过。先由 GitHub Actions 产出 patch、verifier、provenance 与 manifest 精确 pins，完成闭合后再跑完整 source/package gates。
- 推送提交 `65d40c8` 的 Actions 结果：`46362546749` 在浅克隆文本检查中误扫历史空白；`46362546542` 有一个临时目录 fixture error 和一个过宽的 AMFI root 字符串断言；`46362546605` 的 source-hash-audit 已上传 `15350432910`，但 R208 offline job 因五个共享 native source pins 过期在 manifest validation 失败。三项根因均已落实为工作树中的明确修正，不是固件资产缺失或 native build 失败。
- 用户指出的移动盘原件 `/Volumes/Mobile/unixnu-research/evidence/y35a-20261102/stock-boot.img` 已直接只读核对：67,108,864 字节，SHA-256 `92611f876a022fb5af1138f0591f5dafe2b359a226b2f0b28d292211f2fec012`。Git 跟踪副本大小与 SHA 完全相同。Actions run `46323458287` 已从该跟踪路径提取 stock QCDT；无需重建或重新导入此资产。

## 下一步

1. 推送当前的三个修正并跟踪 package、host-validation、R208 TF validation 终态；只有 R208 offline job 走过 manifest gate 才能算下一阶段验证。
2. host validation 通过后，从其 pin-audit JSON/summary 取得 Phase-A patch SHA、static-verifier SHA、source-provenance SHA 和 native manifest SHA，写回仓库；禁止本机计算这些闭包值。
3. Pins 闭合后，由 GitHub Actions 运行完整 package validation 和 exact XNU 4903 patch apply。必须看到 source apply `passed` 才对该精确 SHA dispatch 一次 `execute=true` native build；不能复用 `46344756751`。
4. 用新 native run 的精确 artifact ID、digest 和同 SHA dispatch prelink，先核对完整 missing/ambiguous binding 报告，再修复实际剩余依赖。Candidate 继续保持 `bootable=false`、`runtime_qualified=false`。
5. 随后闭合 APFS provider 在 `vfs_mountroot()` 前注册、linked root selection、launchd 前 `/private/var` 挂载及 eMMC fallback。所有离线结果不能替代设备启动证据。
