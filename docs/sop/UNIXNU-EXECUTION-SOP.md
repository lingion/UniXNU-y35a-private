# UniXNU 主线执行 SOP

## 目标

让每个候选从设计到裁决使用同一份实验合同，避免状态、哈希、权限和下一步分裂。

## 开工

1. 读取 `GOAL.md`、`LIVE-TARGET.md`、`STATE.md` 和账本末尾 30 条。
2. 读取 `docs/sop/LESSONS.md` 中相关条目。
3. 检查活动进程、设备锁和当前候选目录。
4. 检查相同假设和相同镜像哈希是否已有裁决。
5. 检查 `REFERENCES.md`，再检索本地参考仓库。没有命中就写 `NONE-FOUND`。
6. 写 `experiment.json`，冻结输入、假设、变量、停止条件和后续动作。

## 本机执行限制

UniXNU 的编译、测试、静态门禁、diff 检查、package/image 验证只能在 GitHub Actions 执行。本机仅可编辑文件和被动阅读代码、日志与状态；不得运行 `git diff --check`、测试、lint、verifier、构建或 package 命令。误执行的结果必须明确排除，不能作为验收证据。

Actions 检查空白时必须比较明确的提交范围。push 使用事件的 `before` SHA 到 `${GITHUB_SHA}`，先获取缺失的 base commit；workflow_dispatch/PR 使用当前提交与其 parent。只检查单个浅克隆 commit 可能把它当成根提交并扫到整个仓库的历史空白。

执行每条本机命令前，先判断它是否会给出代码正确性、补丁格式或产物有效性的结论。若会，停止该命令并将对应检查加入 Actions；“只是顺手看空白”也属于验证。误执行后记录精确命令、退出状态和证据排除状态，随后只在 Actions 复验，不要本机重跑。

运行本机只读 Git 盘点前，先逐条审阅将执行的 shell 命令；`git diff --check` 无论单独执行还是附在 `git status`/`git diff --stat` 命令串后面都属于被禁止的静态验证。需要核对空白错误时，只使用 GitHub Actions 中的 `Check tracked text` 步骤。

为避免 shell 批次意外混入静态门禁，本机 UniXNU 工作树盘点只允许独立执行 `git status --short --branch`、`git rev-parse`、`git log`、`git diff --stat` 和指定路径的只读 `git diff -- <path>`。每条命令在工具调用前单独核对参数；不得将多个命令用 `;`、`&&` 或其他 shell 控制符串联，不得将 `git diff --check` 与状态或 diff 命令串联，也不得使用汇总脚本或别名隐藏检查项。若误执行，立即把该结果排除为证据、记录精确命令和 lesson，再继续以 Actions 为准。

不要为了减少工具调用而把多个允许的 Git 盘点命令放进同一 shell；即使每条子命令单独只读，组合命令也不符合本机盘点合同。

## CI source-file hash pins

如果候选 CI manifest 的 `source_files` 列出了将要修改的文件，先从同一候选 SHA 的 GitHub Actions source-hash-audit artifact 取得更新值，再一次性更新对应 pin。没有当前 SHA 的 audit artifact 时，不从本机计算替代值。审计 artifact 上传成功只证明审计 job 完成；仍须在后续完整 run 中看到 `Validate manifest` 和适用的 host/source/build steps 通过。若 `Validate manifest` 因 stale pin 停止，编译与后续门禁没有发生；使用该 run 的 audit artifact 更新全部受影响值后再派发完整验证。

workflow_dispatch 跨 run 消费 artifact 时，从 GitHub artifact API 的同一条记录复制完整 digest，不手工补齐或转抄。validate job 必须在启动昂贵 consumer 前比对 producer run/job、branch、source SHA、artifact ID/name、expired 状态和完整 digest；不匹配时显示 API 实际值并提前失败。

## 长任务

长任务只启动一个明确的 run root。每 30 至 60 秒核对真实进程、退出码和产物。进程存在不等于成功。等待期间只做与当前输入不冲突的参考检索、日志分析或独立裁决。

## 状态同步

每次状态变化同时更新 `LIVE-TARGET.md`、`STATE.md`、`CURRENT.md`、`LONG-RUN-STATE.md` 和追加式账本。失败候选写入裁决后，所有摘要必须标记已失败、禁止重复和下一条离线动作。

## 结束

候选成功、失败或不可判定都必须生成裁决。缺 candidate/final raw 时只能写 `UNVERIFIED` 或 `INCONCLUSIVE`。禁止把 transport 断联直接写成 XNU fault。


## 恢复与接手前置（L-2026-12-02-01）

开工清单的第 0 步：在任何盘点、检索或命令之前，先读完本 SOP、`docs/skills/unixnu-evidence-gate/SKILL.md` 和相关 lessons。

- 恢复会话、会话压缩后继续、接手他人暂停的 worktree，都适用本节。
- 远端分支、run 和 artifact 状态只用 `gh api` 或 `gh run` 读取。不得对共享主仓库 `.git` 执行 `git fetch`、`git pull` 或任何写入对象库的命令。
- 本机不得运行 `git apply --check`、hunk 计数脚本或其他 patch 格式、apply 验证。未提交 patch 的格式与可应用性一律交给 Actions 的 exact-source gate。
- 接手他人未提交的 patch 时，只读取 diff 并记录为线索，不据此判定对错，也不提交。
- 误执行后记录精确命令和退出状态，排除其输出，不在本机重跑。
