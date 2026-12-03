# UniXNU Y35A → Codex 交接文档

更新时间：2026-12-03 16:39 Asia/Shanghai

## 0. 交接结论

这条主线已经从“只允许 GitHub Actions”改为“双轨”：

1. GitHub Actions 继续提供正式、可审计的 build/link/package/probe/hash 证据。
2. 用户明确允许本机加速编译。本机编译只用于诊断和加速，不得冒充 CI 证据或自动授权设备。

设备仍未操作，`device_run_allowed=false`；D1、D2、D3 仍为 `NOT_MET`。

## 1. 当前仓库

- 工作树：`/Users/lingion_k/unixnu-ci-package-worktree`
- 分支：`codex/unixnu-ci-package-v2`
- 远端：`origin = https://gh.qdp.qzz.io/lingion/UniXNU-y35a-private.git`
- 主线目标：vivo Y35A / MSM8916 / iOS 12.4.1 / XNU 4903
- 机械盘：`/Volumes/Mobile`
- 本机编译根：`/Volumes/Mobile/UniXNU-build/`
- 本机最终产物根：`/Volumes/Mobile/UniXNU-build/artifacts/`

禁止把 `/Volumes/Mobile/unixnu-research/UniXNU-y35a` 的历史研究 clone 当作当前 package 分支工作树。

## 2. CI 当前里程碑

### R208 producer

最近成功 producer：

- Actions run：`47048592089`
- commit：`668fb7683435333ad3735bd8eef4af73d1e6bdc4`
- artifact：`r208-native-storage-drivers-47048592089`
- artifact ID：`15692147793`
- zip digest：`sha256:967d0b8cb67bab99518c2fd9ae4f355bad70d782659529f4b6695f07a438ad2e`
- bundle manifest SHA：`776ce77616aa994bccf49a482a0f23180197e832c8ffba7ab06f3434e3cfc751`
- archive SHA：`f4a0027dbcd788492d988e47aa50465cb533c5260c880d59f1b5e2ddd37fc4ec`

### Native plan/build

- plan-only 成功：run `47056779765`，commit `4f5a910`，artifact `unixnu-native-build-47056779765`，artifact ID `15694239820`，digest `sha256:becb0e32799a8ed764d773f5f9eaeaa82941e6034d77c27c6ff56368683095ea`。
- execute=true 运行：run `47058570869`，commit `4f5a910`，失败在 native builder 的旧 scalar archive comparison；没有正式 native kernel artifact。
- 后续修复已经推送到 `f121437`、`fcd1ab4`，但尚未产生新的 execute=true 成功证据。

### 当前下一步

1. 检查远端最新 HEAD：

   ```bash
   cd /Users/lingion_k/unixnu-ci-package-worktree
   git status --short --branch
   git rev-parse HEAD
   ```

2. 以当前最新 HEAD 重新触发 `execute=false` native plan-only。
3. plan 成功后，使用同一 HEAD、同一 manifest、同一 producer artifact 触发 `execute=true`。
4. 只在 native kernel artifact、linked gate、package gate、probe gate 全部有 Actions 证据后，才生成 RUN-PLAN/G0。

## 3. 本机加速编译规则

本机编译只能调用 wrapper，不能直接散落执行命令。建议新建或沿用：

```text
/Volumes/Mobile/UniXNU-build/
  runs/<UTC-run-id>/
    source/       # 精确 source checkout 或只读输入快照
    inputs/       # manifest/provenance/driver artifact metadata
    work/         # 构建临时目录
    artifacts/    # 最终 kernel/object/package/probe
    logs/
    provenance/
```

每次本机 run 必须保存：

- source commit 和工作树状态
- manifest/provenance SHA
- 完整命令和环境
- Xcode/SDK/toolchain 版本
- stdout/stderr
- 每个产物 size/SHA-256
- 明确标记 `local-only-diagnostic=true`
- 明确标记 `ci-evidence=false`

本机结果不得替换 Actions source gate、linked gate、package gate、probe gate，也不得直接开启设备运行许可。

## 4. 设备上机规则

用户已明确允许推进上机，但仍遵守以下顺序：

```text
native build
  → linked gate
  → package gate
  → probe gate
  → RUN-PLAN
  → G0
  → 单次设备实验
  → raw/log/hash 保存
  → 独立裁决
```

目前还没有新的 RUN-PLAN，也没有 G0。禁止直接刷写 GPT、分区或持久数据。只允许后续明确计划下的 RAM-only/非持久动作。

## 5. Agent 调度规则

- devsail/GPT：最多 3 个并发，包含 coordinator。
- AWS quick：可多并发并且必须继续使用 AWS quick 模型。若某个 AWS quick worker 不工作、输出异常、疑似触发提示词注入监测或无法可靠完成任务，立即终止该实例，并用同一 AWS quick 模型重新创建一个新的 worker；可重复替换直到得到正常工作的实例。不要因单个实例异常停用 AWS quick。
- Hy4：可多并发。
- zai/GLM：可多并发。
- 禁止恢复已停用 AWS worker。
- worker 只做离线任务；设备互斥、最终整合、RUN-PLAN/G0 和设备动作由主线程负责。
- 不使用 `swarm_wait` 作为主线程推进机制。对长 Actions run 使用定时唤醒、计划轮询或后台任务，保留主线程控制权。

## 6. 证据边界

- source/package gate 通过不等于 native kernel 可启动。
- native build 通过不等于 linked/package/probe 通过。
- package/probe 通过不等于 D1。
- D1 不等于 D2。
- D1/D2 不等于 D3。
- 静态证据不等于 runtime CONFIRMED。
- 当前不得写 `<!-- GOAL_COMPLETE -->`。

## 7. 继续交接命令

新 Codex 会话先读：

1. `AGENTS.md`
2. `GOAL.md`
3. `LIVE-TARGET.md`
4. `STATE.md`
5. `docs/coordination/claude-codex-sync/LOG.md` 末尾 30 条
6. 本文件

然后用 GitHub CLI 查询最新 `r208-tf-validation.yml` 和 `unixnu-native-build.yml` runs。不要依赖本对话记忆，不要在本机运行仓库测试/verifier/apply-check/diff-check。
