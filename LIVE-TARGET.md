# UniXNU 实时目标

更新时间：2026-11-30T07:00:25Z。唯一目标仍是 iOS 12.4.1 在 vivo Y35A 真机启动并可交互；目前没有 Y35A launchd 或 SpringBoard 证据，D1、D2、D3 均未达成。

## 最终验收

- D1：同一组镜像连续三次进入 launchd PID 1，每次稳定十分钟且无 panic 或看门狗复位。
- D2：显示 SpringBoard 主屏幕，触摸和实体按键产生可观察响应。
- D3：P0、P1 驱动取得功能性确认；P2 通过升级阶梯或形成有证据的暂不可行结论。

## 当前阶段：R208 dual-driver bundle passed / native plan and package validation pending

仓库 `lingion/UniXNU-y35a-private` 已由用户指定保持 PUBLIC。所有 UniXNU 构建、测试、静态门禁、打包和哈希闭包只在 GitHub Actions。当前不操作设备、TF、USB、fastboot、adb、串口或持久分区；`device_run_allowed=false`。移动盘上的用户指定文件可以按精确路径只读核对；本机不做 UniXNU 编译或验证。

- Topic 当前推送 tip 为 `5033eff724920b0379d56c8bd517188fdb24437b`。host validation `46363709695` passed，并由 Actions 给出 Phase-A pins：patch `ca9856c120096d64fb100865961239d06f088e29231a93561b7faf264681c49b`、static verifier `2a0f4d32de6d2f4107e75435c260baace4f4c1db6b1563cb80b2615c30ae6c3c`、source provenance `79606a77a24b66030b7d4a31554f76a705c652b9ae9bdbaea09d4249d5f4ce28`、native manifest `7948d9221a1fe14c7ab87838aecafc356a429978b7d21244995a8f719cbf48d9`。这些值已写入当前未提交 manifest/provenance diff；仍须用新 Actions run 验证绑定后的 source apply。
- 旧版同 SHA native build `46344756751`（`bf2ae1868fed9f3ac4ac7c93e2588d69e1a26b04`）成功，kernel SHA-256 为 `7ac37ae3dcfd06e1cc25abfc0415a1fbbd0903534eb41ec52beb50600105cd8a`，artifact ID `15343024690`，API digest `sha256:b86dce4fced1cff1bb17de25349daf35a0f24e618584ef5a7ac2e5e49cf79bdf`。这是旧源码 kernel，不能复用于当前 Phase-A patch。
- 预链接 run `46345987262` 在同一 SHA 上成功下载和验证 kernel，并成功下载、解码 16G102 KernelCache；XnuPrelink 随后因缺少 `_pmap_lookup_in_loaded_trust_caches` 失败。其余 package、TF/APFS jobs skipped。诊断 artifact `15343789655`，digest `sha256:9daa4c2af82d457996d99315563aa42a12e6a84c1803d18f98dffa6c5a3c7869`。失败不是 stock boot 输入问题。
- Phase-A source 是 PID 1、request `0x5a` 限域 policy，并在 emitter 前审计完整 kernel-binding closure。远端 `5033eff` 仍保留 `pin-audit-pending`；当前工作树已按其 Actions pin report 填入 manifest/provenance，但该更新还未推送，exact source apply 也未验证。不得据此启动 native build。
- `90b3b57` 的 host validation `46368249764` passed。R208 run `46368249802` 全部 offline steps passed：manifest、host/ADT/root/fallback/KEXT/native-link contracts、pinned XNU/IOStorageFamily fetch、header generation、QcomSdcard 与 QcomSdcc object compiles、统一 archive verification 与 upload。Artifact `r208-native-storage-drivers-46368249802`，ID `15352978909`，API digest `sha256:7ecd1e07b9bf24ea079aacc72a4f475a77df6f3ce0074a91ee64dcf04420ed57`；archive SHA `f4a0027dbcd788492d988e47aa50465cb533c5260c880d59f1b5e2ddd37fc4ec`，size `238,552`; QcomStorage.o SHA `8da1f84831b26db8de7f5566c5e321c1539dfa6a7a084269fe6e9a81bf886522`. 当前 native manifest 已改为绑定这个同 SHA artifact。
- Package run `46368249782` 在安装 hash-pinned LZSS dependency 时失败：Tsinghua PyPI index 对 `setuptools==72.2.0` 超时；244-test suite 和 exact-source apply 未启动，所有包/预链接/TF artifacts skipped。当前未提交 workflow 改为先限次使用镜像，失败后对同一哈希约束依赖回退官方 PyPI，并加了合同测试与 L-31；该回退尚未 Actions 验证。
- 用户指出的移动盘原件 `/Volumes/Mobile/unixnu-research/evidence/y35a-20261102/stock-boot.img` 已直接只读核对：67,108,864 字节，SHA-256 `92611f876a022fb5af1138f0591f5dafe2b359a226b2f0b28d292211f2fec012`。Git 跟踪副本大小与 SHA 完全相同。Actions run `46323458287` 已从该跟踪路径提取 stock QCDT；无需重建或重新导入此资产。

## 下一步

1. 推送当前 dependency mirror fallback 与精确 R208 artifact-binding 更新，等待新的 package validation 和 host validation 终态。package validation 必须跨过依赖安装、244 contracts 与 exact-source apply；单独的 validate job success 不够。
2. 在这个新的 exact SHA 上用 `execute=false` 跑 native plan，确认 `ok=true` 与双驱动 artifact `15352978909` 绑定。
3. plan 通过后只 dispatch 一次 `execute=true` native build，校验 kernel artifact run/commit/archive/source hashes，再以该 kernel 派发 package consumer。旧 kernel `46344756751` 不得复用。
4. 用新 native run 的精确 artifact 同 SHA dispatch prelink，核对完整 missing/ambiguous binding 报告，再修复实际剩余依赖。Candidate 继续保持 `bootable=false`、`runtime_qualified=false`。
5. 随后闭合 APFS provider 在 `vfs_mountroot()` 前注册、linked root selection、launchd 前 `/private/var` 挂载及 eMMC fallback。所有离线结果不能替代设备启动证据。
