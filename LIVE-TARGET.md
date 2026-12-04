# UniXNU 实时目标

更新时间：2026-12-05T02:30:00Z。唯一目标仍是让 iOS 12.4.1 在 vivo Y35A 真机启动并可交互。D1、D2、D3 均 NOT_MET；当前没有 launchd PID 1、SpringBoard 或触摸响应证据。

## 当前阶段：XNU 已进入入口，卡点转为“入口之后第一次异常不可见”

已上机两次，均为 RAM-only、零持久写：

- `Y35A-EXP-20261204-01`：探针镜像，transport 与新鲜度 CONFIRMED。
- `Y35A-EXP-20261205-02`：首个真实 XNU 候选 `boot3.img`（SHA `751dea36`），独立裁决 `CONFIRMED（窄范围）`。证据：shim 在 EL1、MMU off 下完成全部段拷贝，写入 `Y35AXNU2`，并 `br x1` 到 `0xa02520a0`；读回的入口字节与 `kernel-packed.macho` 偏移 `0x24e0a0` 完全一致。

卡点：进入 `0xa02520a0` 之后没有任何 XNU 侧证据。原因已实测确定：

- DRAM 跨看门狗复位保留，`0x859f0000` 至今仍能读回 `Y35AXNU2`。
- lk2nd `oem debug readq` 只能读 `0x859e0000..0x9fffffff`；`0xa0000000` 及以上全部 data abort。XNU 的 bootstrap 页表、boot args 副本、`_BootArgs` 载体都在 `0xa0000000` 以上，因此无法用现有镜像复读取证。
- XNU panic 窗口 `gPanicBase=0x859e0000` 可读，但当前是 `0x4000`，不是 `KNUF`（`0x46554E4B`）；ramoops 524288 字节内也没有 `KNUF`、`panic`、`XNU` 字符串。证据支持“在 panic 路径建立前就同步异常，然后在 XNU 自己的 16 条 `b .` 向量上自旋直到看门狗复位”。
- shim 自装 `VBAR_EL1` 不能作为见证：`start_first_cpu` 前几条指令就用 `MSR_VBAR_EL1` 覆盖成 XNU 的 `LowExceptionVectorBase`。早期异常取证必须落在 XNU 源码内。

下一步：CI 构建带 XNU 早期见证的候选（进度标记 + 真正的 EL1 异常向量，写入 lk2nd 可读的 `0x859f0xxx`），单次 RAM boot，独立裁决。

- 用户已明确授权统一负责 push 和后续推进；设备动作仍受 RUN-PLAN/G0 与 `device_run_allowed=false` 约束。
- 当前 HEAD `97561fe2c80385dfd7d1d8498c1bd8cda837552a` 与 `origin/codex/unixnu-ci-package-v2` 一致。当前 feature branch 的 `.github/workflows/y35a-probe.yml` 尚未进入 `main`，GitHub Actions registry 对该 workflow 返回 404，因此不能安全 dispatch。
- GitHub Actions 仍是正式 build/link/package/probe/hash 证据来源；本机结果不得自动提升为 CI 或 runtime 证据。
- Native build run `47233963828` 在 exact commit `1d4a84df65b70ec7f59335dcc3a89c4c0d60897a` 成功；kernel artifact `15789330308`，kernel API digest `sha256:19a419cb5e3e6e07ea8e985c802f583c51a5a11ff0ff619119f63871203c0c8d`，kernel payload SHA `b33fc6e6408d791de5a20243cd9fedc308a50eb292687a2b3cbc8299d66744b7`。静态验证通过，缺失 driver symbols 为零；这仍不是 runtime 或设备证据。
- Package run `47237776016` 在同一 native 输入上成功完成 `validate` 与 `package`；RAM artifact `15790970120` digest `sha256:7d07d70c8efacb54c6b65379a006734748bb8c352c34da0fe73017fa2a3e56d3`，root-tree artifact `15791075125` digest `sha256:c3b34b16101493e5ba4e5596d94850db031c5730e09911599a5131d90bf95170`，system-root artifact `15791075103` digest `sha256:4ad85d8ab2d185a3b58f85a9cb96fd845034bf962004deb25f65286db4f48f27`，`y35a-root-tree-47237776016` artifact `15789788407` digest `sha256:ec98cc2b51fe5a26d85ce515397644db9f343886715d8a1037849ac3a4a722ee`。`SHA256SUMS` 独立执行并全部通过，`boot3.img` SHA `67c2b185dbc54bac47a40c161db5ebe4154700684075ffa07656dd9aba793117`。
- 当前候选为 `launchd-diagnostic-ramboot`，package status 为 `offline-package-complete`；`device_boot=not-run`、`device_run_allowed=false`、`runtime_qualified=false`、`springboard_included=false`、`touch_runtime_validated=false`。root selection 为 `ramdisk-diagnostic` / `rd=md0`，runtime selection `unverified`；manifest 明确为 offline-built experimental image，未经过设备启动验证。
- 文档同步提交 `211c81e2e40499632644b90d19cfcb10d73715f2`、`c00fa49169f68b7156be932cbdb4b109b13d0e8b` 与 `6a133e33ff2d044b54f9c0897db15d102592164b` 已推送到 `origin/codex/unixnu-ci-package-v2`；最新远端 SHA 与本地一致，host-validation runs `47247119546`、`47248248718` 与 `47249065298` 均成功。临时分支 `ci/package-native-47233963828` 指向 native exact commit `1d4a84df65b70ec7f59335dcc3a89c4c0d60897a`，保留用于 Actions 证据链。
- R208 TF validation run `47228600985` 在 exact SHA `903cc46cd611d8c997aa9772a3cc550773b0e58b` 成功；storage artifact `15785771054`，名称 `r208-native-storage-drivers-47228600985`，zip digest `sha256:1b5c25dfc36d70d54bdd77d43337a733699acc94be8612215d3eff18a20e5540`，大小 `426938` bytes，`driver-bundle.json` SHA `fe8449edd9966dbaf93a8e2c24afcb9260851ad4b42d50811ac56ffebc55a8a4`。
- Fresh R208 bundle preserves the prior archive/object/source payload hashes and updates both compile-report and driver-manifest hashes; `ci/native-build-manifest.r208-fallback-v3.json` now binds the run, artifact, exact producer provenance, and all nested driver provenance.
- This R208 artifact remains a storage-driver producer only. The exact-SHA native and package closures are recorded above; no independent Y35A probe producer exists, and none of these offline artifacts is runtime or device evidence.
- Push commit `856d485206618d898a968a7e90170cee840a919d` 已由 `UniXNU validation` run `47199580842` 在 exact SHA 上完成；唯一 job `host-validation` 成功。该 push 没有触发新的 package 或 probe producer run。
- Current HEAD `350f2b0f64e8a578e500fb8fcc206a9258f79faf` equals `origin/codex/unixnu-ci-package-v2`; `UniXNU validation` run `47222564326` completed successfully with `host-validation` success. This documentation sync also triggered no native, package, R208 producer, or probe producer run.
- Remote read-only audit at `2026-12-03T22:39:32Z` found zero registered Actions runners, no open PR, and no independent `Y35A probe evidence producer` workflow/job. The latest package artifact remains `15730791663`, bound to older source SHA `44125c04412f6af8fc2ee827dfbae70ccf443240`.
- Native execute run `47102546112` 在精确 SHA `44125c04412f6af8fc2ee827dfbae70ccf443240` 成功；kernel artifact `15716123673`，API digest `sha256:49171834dd1e315056862b79bb49662b7b9bae969d8ea4c57cd3a1262953d248`。
- Package/root-tree run `47104505855` 成功；RAM package artifact `15717712410`，digest `sha256:87668e292d0b40ef78eca744021b2fefe479a7362bb2d45cd8169cdc9d141623`；root-tree artifact `15716379624`，digest `sha256:02cfe0f084c98b4474dff0d5f6b87fd0dca87fc0eea3578e597412fc020eef60`。
- Same-SHA prelink run `47111322975` 成功；artifact `15722406439`，digest `sha256:a10e15035ece91dc30af9c1f2c03aa23e1d1f2ef271a39c2eb15b26a3c471c71`；candidate SHA `4f0bd5c5ab8555859bcb510886c580df2dbbb365278c8b204ee17afe3d862802`。
- Prelink binding closure、layout 和 component layout 均通过，但 `loadable=false`、`runtime_qualified=false`、`bootable=false`、root selection 未验证、card binding pending、eMMC fallback 未绑定。
- TF/APFS intermediate run `47114330431` 已完成；artifact `15722764598`，digest `sha256:b0447c0cc391f11c5982c408a7084ee56d2fa1cbbd7619c7e899b53eb180d6d5`，image SHA `a0f133e9cb02e124520d846bef49bb46aac4602e56d27c862024251de9af2cdd`，APFS volume UUID `FAFB8B9E-CB5B-4F33-A471-5A7DF31D7D48`。它绑定 root-tree artifact `15716379624` / archive SHA `626d1819e2d3e34c3992b3210ff72ca9753d302927b2ecaf5cb9d3f75a5a701e`、stock boot SHA `92611f876a022fb5af1138f0591f5dafe2b359a226b2f0b28d292211f2fec012` 和 stock QCDT SHA `4e717950b65b1a65a3071d8935f9aa5e47e595ec6df9d80679d306a68342c010`。
- TF/APFS 报告为 `intermediate-built` / `stock-qcdt-intermediate-unqualified`；`bootable=false`、`device_ready=false`、`device_run_allowed=false`，root selection `unverified`、card binding `pending`、eMMC fallback `unverified`。这不是设备启动或运行时证据。
- Exact-SHA external-root consumer run `47120850563` 在 `2026-12-03T14:01:43Z` 成功，branch SHA `44125c04412f6af8fc2ee827dfbae70ccf443240`；artifact `15730791663`，digest `sha256:c72d189a6426332164efe01a65590d4f435fc7053610e6fa7c4626dd7acfd585`。Bundle SHA `9898f66b4adc89ad067bc25cbf532163e731bc58685aac52cbbcbbb4e3468080`；`tf-root-reference.json` SHA `3d9f7f909f6a9556d3c8bed86c8f7226e112c94240ce929b18ede64473c9422a`。
- Consumer input SHAs: TF image `a0f133e9cb02e124520d846bef49bb46aac4602e56d27c862024251de9af2cdd`; prelink candidate `4f0bd5c5ab8555859bcb510886c580df2dbbb365278c8b204ee17afe3d862802`; native kernel `16e3c9d06197729eee1ed3e3174db5654b67ba20ca8d2aee7a0c432607067a97`. Built `tf-boot3-package/boot3.img` SHA `c50c4fc89d9faf544a16636f95cc2d051b2ba65293e7f6b1a1690553c35cd84c`; bundle reports `offline-prelinked-external-root-diagnostic-bundle-built` and package `SHA256SUMS` passed.
- Consumer qualification remains entirely false: `bootable=false`, `device_ready=false`, `device_run_allowed=false`, `runtime_qualified=false`, `springboard_included=false`, `touch_runtime_validated=false`. Root selection is `unverified`, card binding is `pending`, and eMMC fallback is `unavailable-no-eMMC-APFS-root-UUID`; this is not device or runtime evidence.
- Independent adjudication: offline package/hash closure is `CONFIRMED` for artifact `15730791663`; `SHA256SUMS` passed for every listed consumer file. The consumer run had `validate` and `package` only; no `probe` job executed, so probe closure is `UNVERIFIED`. Push commit `750c6897d083914cc12e10bfacd2b2def7a4708a` contains documentation-only state synchronization, and host validation run `47132901551` passed; it does not replace the consumer's bound source SHA `44125c04412f6af8fc2ee827dfbae70ccf443240`.
- 当前没有 RUN-PLAN/G0，`device_run_allowed=false`；不得直接写 GPT/分区/RPMB/eFuse/QFPROM。
- Codex 交接文档：`docs/coordination/claude-codex-sync/CODEX-HANDOFF-20261203.md`；本机编译契约：`docs/coordination/claude-codex-sync/LOCAL-BUILD-CONTRACT.md`。

## 已闭合的静态事实

- APFS kext：按 host segment 映射，`vfe_flags=0x00016479` 推导 `VFC_VFSLOCALARGS`；`mnt_devvp` 只由 `mount_common` 赋值；APFS 只消费 `devvp` 与完整 `dev_t`。证据 `docs/design/apfs-mnt-devvp-evidence-20261202.md`。
- `/private/var` 在 16G102 System DMG 是真实目录，`/var` 是指向它的符号链接；IPSW 不含 Data 卷 DMG，真实 Data mount owner 未证。
- resolver v2 patch 已进入 order 8，静态 exact-source apply 通过；v5 idempotency、runtime owner、Content timing 等仍未验证。

## 下一步

- 当前最高优先级：等待 combined System/Data APFS run `47329695458`（exact SHA `901024a9`，修复后 builder）到终态。监控证据 `/tmp/unixnu-offline-audits/combined-run-47329695458-final.md`。成功后记录 artifact ID/digest 并验证修复有效；失败则按 job 日志和 diagnostics artifact 再修。
- 同 SHA `39d0af6` 离线链六 run 已独立裁决 CONFIRMED（`/tmp/unixnu-offline-audits/chain-adjudication-20261204.md`）；System control `47300507790` artifact `15833996387`、TF offline control `47311155158` artifact `15834145814` 均成功但均为不可启动离线控制产物。
- combined 首次尝试 `47322591254` 因 resize 后 APFS 容器重编号失败；修复提交 `901024a95edf15882530cefe3366d3c9caa3733a` 已推送并由 host-validation run `47328106559` 验证。带 native 输入的 dispatch `47328174074` 撞 anti-stale guard 属设计正确行为（kernel 构建 SHA 与当前 SHA 不同即拒绝）。
- 根选择参考审计已完成（`/tmp/unixnu-offline-audits/root-selection-reference-20261204.md`，纯源码证据）：APFS 根需闭源 APFS kext 发布 `boot-uuid-media`；xnu-ios12 无 SDHCI/MMC 驱动；MSM8916 的 `sdhci-msm-v4` 无任何现有 XNU 驱动绑定；无社区先例。
- 并行进行中的离线审计：probe producer 可行性（`.audit-probe-workflow.md`/`.audit-producer-contract-design.md` 草稿消费）与 emmc-boot-uuid 参考细化；产出只写入 `/tmp/unixnu-offline-audits/`。
- 评估是否需要在当前分支 tip SHA 重跑 native build 以走通 combined-root-control 路径；combined 镜像本身已是核心交付物，重跑成本高，需按证据必要性裁决。
- 保留 artifact `15730791663` 作为离线 package/hash closure 证据；不要把它解释为 probe、运行时、根选择或设备证据。
- 控制证据合同已收紧：positive/negative 必须绑定唯一文件、字节数、SHA-256 与 `SHA256SUMS`。但仓库仍没有独立的 `Y35A probe evidence producer` workflow/job；现有 `y35a-probe.yml` 只能消费并验证 producer 产物，不能改名自证。
- 保留 native artifact `15789330308`、package artifact `15790970120` 及其配套 root/system artifacts 作为当前 exact-SHA 的离线 build/package/hash 证据；不要把它们解释为 probe、运行时、根选择或设备证据。
- 只有在存在真实、证据支持的 producer（离线输入或专用 physical runner）后，才可在新的 exact-SHA 候选上闭合 regular/clear probe、正对照、负对照、manifest 和 kernel/package SHA；当前 probe closure 仍为 `UNVERIFIED`。当前仓库仍没有独立 `Y35A probe evidence producer` workflow/job。
- 本轮收紧 probe consumer verifier：probe 身份仅由 Actions API 绑定，不再要求 contract 自引用 probe artifact digest；regular/clear/baseline/candidate/final 必须非空并带字节数；probe bundle 中未被 contract 或 `SHA256SUMS` allowlist 声明的文件会失败。提交 `7ca7607ce31dd41541b3198434162108600273cc` 已由 `UniXNU validation` run `47260079849` 的 `host-validation` 成功验证，包含 focused verifier tests。
- 提交 `06ac3aeb2341cd537cd6226c8c966bb1b7004046` 新增 12 个 probe contract fail-closed 负例，覆盖捕获哈希/大小、重复路径、缺失文件、符号链接、record-map 对齐、合同哈希绑定、离线运行约束、verdict 天花板、过期 artifact、失败 producer、错误 workflow/job 和畸形 `SHA256SUMS`；后续状态同步提交 `040ff828f06441c5f982f75959a09afc66931424` 已由 exact-SHA host-validation run `47277931308` 成功验证。这些测试不产生 producer、probe、runtime 或设备证据。
- 提交 `25e697b60bac0158baa96a996ed5ec9909ca87bb` 新增 2 个 probe contract 负例，锁定 `kernel_sha256` 与 `boot_image_sha256` manifest 错配 fail-closed；生产 verifier 本就强制这两个绑定，本轮补回归覆盖并附 lesson `L-2026-12-04-02`。该提交已由 exact-SHA host-validation run `47285179197` 的 job `144880020420` 成功验证。这同样不产生 producer、probe、runtime 或设备证据。
- 只读参考检索在 lk2nd、Linux MSM8916、DarwinBoot 和 XNU iOS 12 快照中未找到 `Y35A`、`PD1502` 或 `msm8916-vivo-pd1502` 专属命中。参考仅支持通用 SDCC1→SDCC2、MBR→GPT backup、fastboot RAM handoff 和 XNU imageboot/root selection，不能升级为 Y35A wiring、root fallback 或 runtime 证据。
- 在 probe、runtime、root selection、card binding 和 eMMC fallback closure 完成前，仍禁止生成 RUN-PLAN/G0、执行设备动作或写 GPT/分区/RPMB/eFuse/QFPROM；`device_run_allowed=false`。
