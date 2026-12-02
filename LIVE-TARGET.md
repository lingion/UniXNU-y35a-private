# UniXNU 实时目标

更新时间：2026-12-02T00:30:00Z。唯一目标仍是让 iOS 12.4.1 在 vivo Y35A 真机启动并可交互。D1、D2、D3 均 NOT_MET；当前没有 launchd PID 1、SpringBoard 或触摸响应证据。

## 当前阶段：R208 stock-QCDT TF diagnostic consumer 已闭合，runtime root path 未闭合

- 仓库 `lingion/UniXNU-y35a-private` 保持 PUBLIC；分支 `codex/unixnu-ci-package-v2`，SHA `41fed8ffd7256dc1c130be750b0550a50d37f790`。
- 所有 UniXNU 编译、测试、静态门禁、打包和哈希验证只在 GitHub Actions；没有操作设备、TF、USB、fastboot、adb、串口或持久分区；`device_run_allowed=false`。
- 精确 Mobile stock boot 已复用并绑定：`/Volumes/Mobile/unixnu-research/evidence/y35a-20261102/stock-boot.img`，67,108,864 bytes，SHA `92611f876a022fb5af1138f0591f5dafe2b359a226b2f0b28d292211f2fec012`；stock QCDT SHA `4e717950b65b1a65a3071d8935f9aa5e47e595ec6df9d80679d306a68342c010`。
- Native `46771265920` 成功，kernel artifact `15553727760`，digest `sha256:a85b536eef5f401412925c31ba4ebe96a17095d453b97b040f6c0d122435e82d`。
- Root-tree/package producer `46774084789` 成功，root-tree artifact `15554101762`，digest `sha256:6ad0fe3f8ecc73f0ccaf6beb39f1e8bf1f464b8f5d4c19b0b050e77e24acbd51`。
- Stock-QCDT TF intermediate `46775998675` 成功，artifact `15555131432`，digest `sha256:85adf41799e84d45274c27dae878e1a89db8f5181b5fa0e76aaf49b3ec6bc604`；4 GiB image SHA `0d35ceba1d67cb36b7df8e17d7089916d6188e007f0613dd3b6be08fa29d64f9`，UUID `3A9B2106-5711-4136-8A77-9027F7505EB6`。
- 最终 consumer `46778259029` 成功，artifact `15556165930`，digest `sha256:1e45319ba5de363d05ddd220d8b47c11581386ef4dfb9a6a3650da886172e586`；Portable 副本 `/Volumes/Portable/unixnu-artifacts/46778259029` 的 `SHA256SUMS` 全部通过。
- 最终包资格明确为 `bootable=false`、`runtime_qualified=false`、`root_selection_status=unverified`、`card_binding=pending`、`emmc_fallback_status=unavailable-no-eMMC-APFS-root-UUID`。这是 hash-closed stock-QCDT TF external-root diagnostic bundle，不是真机启动证据。

## 当前候选

- Data resolver v1b 已由独立审计（非产出该候选的执行体）裁决为 **REFUTED-AT-DESIGN**（2026-12-02T01:31Z）：全树检索确认 `boot-uuid-media` 在 XNU 4903 内核态只有 3 处读（`IOKitBSDInit.cpp:214/479/575`），0 处写——该属性由用户态 `diskarbitrationd` 写入。resolver 在 launchd 之前调用必读到 0，必触发 patch 自带的 `panic("Y35A Data mount before launchd failed: 28")`，9 个候选 patch 均未补该 publisher。即使后续通过 LINKED/PACKAGE/PROBE-GATE，真机运行也会必然 panic，不构成可用挂载路径。禁止把此候选推进到任何以设备运行为目标的 RUN-PLAN。
- 同时确认继承性缺陷（非 v1b 引入，9906710b 已有）：patch 第 33-34 行对 `LIBKERN_CONSUMED` 的 `waitForService()` 返回值释放时缺少原版 `IOFindBSDRoot`（IOKitBSDInit.cpp:613）的配对 `retain()`，存在 `OSDictionary` 双重释放；任何替代设计必须一并修复。
- 证据：`docs/evidence/audit-data-resolver-v1b-20261202.md`；账本 `LOG.md` 对应条目；lesson `L-2026-12-02-03`。
- 独立产出（可复用，未因 v1b 废弃而失效）：`neg-tests` 已把现有字符串必须/禁止检查抽成 `check_data_resolver_source()` 并补 `tests/test_y35a_data_resolver_source_contract.py`（1 正例 + 9 负例），仍待接入 package/host validation pytest 步骤；未运行测试/构建。
- 接手 Codex 会话 `01a1bbf9` 的未提交版本已备份到 `/Volumes/Mobile/unixnu-research/reboot-checkpoints/data-mount-resolver-takeover-20261202/`，不得作为新设计基线直接复用（同一缺陷会被带入）。
- 本会话在本机误跑的 apply-check、hunk 计数与 fetch 已排除，见 `L-2026-12-02-01`。

## 当前候选（续）

- Data resolver v2 设计已完成（`docs/design/data-mount-resolver-v2-design-20261202.md`）：放弃 `boot-uuid-media`，改为直接 `serviceMatching("IOMedia")` + UUID property matching；双重释放已按 `IOFindBSDRoot()` 的 retain→consumed-wait→release 模式修复。三个独立执行体（原作者、`data-mount-resolver-v2-design-crosscheck-20261202.md` 的交叉核验、`data-mount-resolver-v2-design-addendum-20261202.md` 的二次复核）对 REF 真实性和修复有效性的结论收敛一致。
- 未决问题累计 8 项，4 项已由 coordinator 直接核查源码给出具体方向（2026-12-02T03:45-04:00Z，文档见下），4 项仍待处理：
  - (1) duplicate UUID：**方向基本成立，待补 5 项边界条件**——独立核验（duplicate-uuid-xcheck）确认 stock `waitForService` 不计数、`getMatchingServices` API 语义成立；`IOService.cpp:4656` 行号在此前副本中不符（2026-11-11 pinned 版本实际行号已由 duplicate-uuid-xcheck 复核，见其后续消息），核心 0/1/≥2 三态+fail-closed 策略成立，待补：iterator 快照语义、TOCTOU、iterator 所有权、query 失败/NULL、matcher scope 一致性。见 `docs/design/data-mount-resolver-v2-duplicate-uuid-crosscheck-20261202.md`。
  - (2) `waitForService` vs `waitForMatchingService`：**已裁决（2026-12-02T14:25Z）**——`IOService.h:800-820` 直接读取确认 `waitForService` 已标 Deprecated、consumes matching ref、返回不 retain；`waitForMatchingService` 不消费、返回 retained 需 caller release、timeout 为纳秒。**推荐 v2 改用 `waitForMatchingService`**，避免使用 deprecated API，所有权语义更清晰。
  - (3) `Apple_APFS` Content 时序：**重新开放，待证**——coordinator 自评的 CONFIRMED 结论已被独立核验（apfs-content-xcheck）推翻：原文档混淆了 GPT 静态 "Content Hint" 与 IOMedia 最终 "Content" 属性（后者可被 storage client 用 Content Mask 覆写，REF `IOMedia.cpp:163-180,179/222/1356`）；GPT 源传入 UUID 字符串而非字面值 "Apple_APFS"。仅能确认"初始 GPT hint 是静态计算的"，Content 最终值及 pre-launchd 稳定性仍待证。见 `docs/design/data-mount-resolver-v2-apfs-content-timing-crosscheck-20261202.md`。
  - (4) mount 幂等：**v2→v3→v4 三轮迭代，v4 待独立核验**——核心机制（`vfs_getvfs_by_mntonname` 查 mountlist 绕开 `vnode_lookup` 跨挂载点问题）经 4 个独立执行体反复确认成立。v3 因使用不存在的 `vn_getpath_fsenter_with_leaf` 被判 NO-GO；v4 修正：直接读取 `bsd/sys/vnode.h:1641-1667`、`vfs_subr.c:2734,2770` 确认真实存在的 `vn_getpath_fsenter`/`_with_parent` 都需要 vnode 输入（vnode→path 方向），不适用于 path→canonical 场景，故**删除路径规范化步骤**，改为声明调用者契约。并已直接读取 `patches/xnu/native-y35a-data-mount-v1.patch` 确认唯一调用点确实只传编译期字面量 `"/private/var"`（`copyout("/private/var", ...)` + `vnode_lookup("/private/var", ...)`，单调用点由 boot-arg `y35a-data-mount` 守卫），该前提成立。v4 同时吸收 busy/unbusy 必须性（非条件性）、APFS string check + MNT_RDONLY、有限重试 TOCTOU 合同。见 `docs/design/data-mount-resolver-v2-idempotency-v4-20261202.md`。**v4 本身尚未经独立核验（idempotency-v4-xcheck 已派发，等待结果）。**
  - (5) UUID 拼写对齐 `uuid_unparse()`：**已核实（2026-12-02T14:25Z）**——`bsd/uuid/uuid.h:41-73` + Xcode SDK `sys/_types.h:78` 确认 `uuid_string_t` = `char[37]`（36 字符 + NUL），格式 8-4-4-4-12 小写带连字符。v1 的 `char dataUUID[64]` 大小安全。v2 实现须严格按此格式比较。
  - (6) stock userspace owner：仍待证据，参考树内可能永远无法取得（环境限制，非设计缺陷），不能升级为 stock 结论。
  - (7) IOMedia 属性时序：**有方向**——stock root resolver 读取 BSD Name/Major/Minor 是乐观读取（无 barrier/重试），推荐 v2 主动采用比 stock 更严格的 fail-closed，如实标注这是新增严格化而非 stock 已验证安全。见 `docs/design/data-mount-resolver-v2-timing-barrier-20261202.md`（其 NONE-FOUND 声明已被 crosscheck 纠正：`IOMediaBSDClient.cpp:595-598` 确实存在 setProperty 写入点）。
  - (8) 实现 API/编译闭包：**部分解除**——`struct vfsstatfs` 的 `f_fstypename[16]`（`bsd/sys/mount.h:95,164-183`）已核实，v4 的下标访问安全；其余 API 签名/编译闭包仍待 SOURCE 阶段的 exact-source/build 验证（设计阶段无法进一步推进）。
- 另有 `gate-scope-fix` 产出的 §4.1 source-gate 范围修正方案（账本已记录），待一并整理进下一版设计。
- **必须修正项**（阻断生成 `.patch`）：设计 §4.1 的 source-gate 负断言范围错误——不能要求整个 `IOKitBSDInit.cpp` 零出现 `IOUUIDMatching`/`boot-uuid-media`/`publishResource("boot-uuid"`，因为 stock root path 仍合法使用这些协议；负断言必须限定到 v2 resolver 函数体/patch hunk/call graph。
- 证据：`docs/design/data-mount-resolver-v2-design-20261202.md`、`docs/design/data-mount-resolver-v2-design-crosscheck-20261202.md`、`docs/design/data-mount-resolver-v2-design-addendum-20261202.md`；账本对应条目（2026-12-02T01:44Z linked-gate 蓝图、T02:36Z v2 设计、T02:46Z crosscheck、T02:55Z 二次复核）。

## 下一步

0. 逐条裁决 resolver v2 的 8 项未决问题：部分（1/3/4/7）可由主线程或 sub-agent 基于已有 REF 继续推进；部分（6 stock owner、是否接受 fail-closed 对用户可见行为的影响）可能需要用户确认产品取舍。先修正 §4.1 的 gate 范围描述（限定 v2 resolver scope），再处理其余 7 项。
1. 8 项裁决完成后，生成实际 `patches/xnu/native-y35a-data-mount-v2.patch`，在 GitHub Actions 做 exact-source apply（不在本机）。
2. 按 linked-gate-design 的设计蓝图（`docs/design/data-mount-linked-gate-20261202.md`）改造 verifier/测试/manifest，一次性走 source-hash-audit 刷新受影响 pin（不本机计算、不沿用旧 audit）。
3. 新设计通过 exact-source apply 与字符串/语义双重 REFERENCE 核验后，重走 LINKED-GATE（含 wrong UUID/device/filesystem/readonly/mount-failure/双重释放负对照，以及新增的 IOMedia 属性时序负对照）→ PACKAGE-GATE → PROBE-GATE，再以新 SHA 重建 native/package/TF consumer。D1/D2/D3 和 `device_run_allowed` 继续保持未达成/false，不得写 TF、不得操作设备。
