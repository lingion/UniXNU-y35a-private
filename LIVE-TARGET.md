# UniXNU 实时目标

更新时间：2026-12-05T03:10:00Z。唯一目标仍是让 iOS 12.4.1 在 vivo Y35A 真机启动并可交互。D1、D2、D3 均 NOT_MET；当前没有 launchd PID 1、SpringBoard 或触摸响应证据。

## 当前阶段：XNU 已执行冷启动路径，卡点转为“MMU 打开瞬间之后不可见”

已上机三次，均为 RAM-only、零持久写：

- `Y35A-EXP-20261204-01`：探针镜像，transport 与新鲜度 CONFIRMED。
- `Y35A-EXP-20261205-02`：真实 XNU 候选，证据到 `br x1` 为止，独立裁决 CONFIRMED（窄范围）。
- `Y35A-EXP-20261205-03`：带四条 cold-boot 阶段桩的真实 XNU 候选。物理 `0x859f0280` 从未写入的 0 变为 `0x0000000000000104`，即最后一条阶段桩执行完毕、紧接着取指 `msr SCTLR_EL1`。独立裁决 claims 1-2 CONFIRMED、3-4 CONFIRMED-narrow、5 CONTRADICTED、6 部分成立；主线程复核后用可达性分析替换了 claim 5 的理由，并发现 `_start_cpu` 兄弟入口会跳过前两桩，据此把结论收窄为“已到 common_start、VBAR_EL1 已设、S3/S4 已执行；S1/S2 由记录在 `0x10018` 的入口 `0xa02520a0` = `__start` 推出”。

当前卡点（实测）：

- lk2nd 只能读 `0x859e0000..0x9fffffff`；`0xa0000000` 以上任何读都让 USB 传输 abort。XNU 在 `0x0104` 之后写的一切都落在这个不可读区间。
- `gPanicBase=0x859e0000` 当前是 `0x4000`，不是 `KNUF`；`LowExceptionVectorBase` 的 16 个槽在链接产物里全是 `b .`。同步异常会原地自旋到看门狗复位，且 `ESR_EL1`/`FAR_EL1`/`ELR_EL1` 复位后不可恢复。

下一步：CI 构建 exp-04，把 MMU 打开之后的见证或真正的 EL1 异常向量写进 lk2nd 可读窗口，同时在 `LowExceptionVectorBase` 记录 `ESR`/`FAR`/`ELR`/`SPSR`。该手段必须登记为 HACK 并写替换计划。单次 RAM boot，独立裁决。

## 运行纪律

- 用户已明确授权统一负责 push 和后续推进；设备动作仍受 RUN-PLAN/G0 与 `device_run_allowed=false` 约束。
- GitHub Actions 仍是正式 build/link/package/probe/hash 证据来源；本机结果不得自动提升为 CI 或 runtime 证据。本机禁止编译或链接 UniXNU。
- 当前 HEAD `6e0fc433a8e2e3eec18df67e9656cfc07257ec4b` 与 `origin/codex/unixnu-ci-package-v2` 一致。

## 证据分级纪律

产出方自证、独立裁决、推断、未验证四者不得混同。“XNU 执行了 common_start”属已裁决事实；“S1/S2 也执行”属由入口字节推出的推断，已在 result 文件里标注。
