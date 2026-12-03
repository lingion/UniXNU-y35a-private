# UniXNU 实时目标

更新时间：2026-12-03T09:40:00Z。唯一目标仍是让 iOS 12.4.1 在 vivo Y35A 真机启动并可交互。D1、D2、D3 均 NOT_MET；当前没有 launchd PID 1、SpringBoard 或触摸响应证据。

## 当前阶段：修复 package validation 契约，等待 Actions 重跑

- 用户已明确允许推进上机验证，也允许本机加速编译；本机所有编译临时目录、中间文件、日志和最终产物必须放在 `/Volumes/Mobile/UniXNU-build/`，并标记 `local-only-diagnostic=true`、`ci-evidence=false`。
- GitHub Actions 仍是正式 build/link/package/probe/hash 证据来源；本机结果不得自动提升为 CI 或 runtime 证据。
- Native execute run `47072851824` 在当前 HEAD `ac9cc9c53441c6659ef1b09504265c3f9e257af3` 成功；kernel artifact `unixnu-kernel-47072851824`，artifact ID `15703431242`，API digest `sha256:c9a70a8487a3e5791f4958e3654d62b91a61a5eff4e02aae16f889cfcfaf619e`，kernel SHA-256 `4c8430359ef6dc7f991f4aca65898d43e2a06d875b5e54a57bd80601eab81d6b`，大小 `12852680` bytes。
- Native static verification passed；QcomSdcard/QcomSdcc required symbols are present. `runtime_qualified=false`、`bootable=false`，不能据此生成设备运行许可。
- Package dispatch `47076689246` 已按同一 native run、artifact ID/digest 和 `ci/native-build-manifest.r208-fallback-v3.json` 创建，但在 validate 的 307 项测试中失败；package/probe jobs 均 skipped，未产出包。失败项已定位为 Data-mount fixture 缺少 `version=2`、fallback-v3 archive schema 断言过时，以及 PR path 显式覆盖缺失。
- 本地最小修复已写入测试夹具和 `r208-tf-validation.yml` 的 pull_request paths，尚未 Actions 验证。
- 当前没有 RUN-PLAN/G0，`device_run_allowed=false`；不得直接写 GPT/分区/RPMB/eFuse/QFPROM。
- Codex 交接文档：`docs/coordination/claude-codex-sync/CODEX-HANDOFF-20261203.md`；本机编译契约：`docs/coordination/claude-codex-sync/LOCAL-BUILD-CONTRACT.md`。

## 已闭合的静态事实

- APFS kext：按 host segment 映射，`vfe_flags=0x00016479` 推导 `VFC_VFSLOCALARGS`；`mnt_devvp` 只由 `mount_common` 赋值；APFS 只消费 `devvp` 与完整 `dev_t`。证据 `docs/design/apfs-mnt-devvp-evidence-20261202.md`。
- `/private/var` 在 16G102 System DMG 是真实目录，`/var` 是指向它的符号链接；IPSW 不含 Data 卷 DMG，真实 Data mount owner 未证。
- resolver v2 patch 已进入 order 8，静态 exact-source apply 通过；v5 idempotency、runtime owner、Content timing 等仍未验证。

## 下一步

- 推送本地最小修复后，等待同一 SHA 的 validation/R208/package 结果。
- 若验证通过，重新消费 native run `47072851824`；若失败，继续依据新的失败日志定位，不复用旧 SHA 产物。
- native/package/probe 完成前，不生成设备 RUN-PLAN，不执行设备动作。
