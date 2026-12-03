# UniXNU 实时目标

更新时间：2026-12-03T16:43:00Z。唯一目标仍是让 iOS 12.4.1 在 vivo Y35A 真机启动并可交互。D1、D2、D3 均 NOT_MET；当前没有 launchd PID 1、SpringBoard 或触摸响应证据。

## 当前阶段：native build 迭代与 Codex 交接

- 用户已明确允许推进上机验证，也允许本机加速编译；本机所有编译临时目录、中间文件、日志和最终产物必须放在 `/Volumes/Mobile/UniXNU-build/`，并标记 `local-only-diagnostic=true`、`ci-evidence=false`。
- GitHub Actions 仍是正式 build/link/package/probe/hash 证据来源；本机结果不得自动提升为 CI 或 runtime 证据。
- R208 producer 当前成功 run：`47048592089`，artifact `r208-native-storage-drivers-47048592089`，artifact ID `15692147793`；manifest 已绑定并推送。
- Native plan-only `47056779765` 成功；execute=true run `47058570869` 失败在旧 builder archive schema。随后 builder 修复已推送，需按最新 HEAD 重新 plan/build。
- 当前没有 RUN-PLAN/G0，`device_run_allowed=false`；不得直接写 GPT/分区/RPMB/eFuse/QFPROM。
- Codex 交接文档：`docs/coordination/claude-codex-sync/CODEX-HANDOFF-20261203.md`；本机编译契约：`docs/coordination/claude-codex-sync/LOCAL-BUILD-CONTRACT.md`。

## 已闭合的静态事实

- APFS kext：按 host segment 映射，`vfe_flags=0x00016479` 推导 `VFC_VFSLOCALARGS`；`mnt_devvp` 只由 `mount_common` 赋值；APFS 只消费 `devvp` 与完整 `dev_t`。证据 `docs/design/apfs-mnt-devvp-evidence-20261202.md`。
- `/private/var` 在 16G102 System DMG 是真实目录，`/var` 是指向它的符号链接；IPSW 不含 Data 卷 DMG，真实 Data mount owner 未证。
- resolver v2 patch 已进入 order 8，静态 exact-source apply 通过；v5 idempotency、runtime owner、Content timing 等仍未验证。

## 下一步

- 按最新 HEAD 重新执行 native plan-only；成功后用同一 SHA 执行 native build。
- native build/link/package/probe 完成前，不生成设备 RUN-PLAN，不执行设备动作。
