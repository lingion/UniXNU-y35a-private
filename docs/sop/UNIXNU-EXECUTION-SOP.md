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

## Goal 5 cache 黄金备份与 trial 恢复合同

本节取代仓外旧 trial/rollback SOP 对原始 cache 黄金使用 HFS 检查、使用 243 B 恢复 cmdline 的说明。基线提交没有收录该旧 SOP；不得伪造为受版本管理文件的历史修改。离线通过只表示文档与副本数据合同成立，实机试写、恢复、挂载和跨冷重启持久化验收继续 HOLD，不授予任何真实写许可。

原始黄金是 ext4：超级块起于 1024 B，镜像偏移 `0x438` 的小端字节为 `53 ef`，魔法字为 `0xEF53`。38396 个 4096 B 块共 157,270,016 B；完整 cache 闭区间 `[6946816,7254015]` 为 307200 个 512 B 扇区，共 157,286,400 B。两者相差 16,384 B，尾部用途未确认。镜像容量必须等于分区容量，文件系统容量只要求不越界；不得声称二者相等，不得裁掉尾部。完整 SHA-256 必须覆盖这 16,384 B。

`fsck_hfs -n` 不适用于原始 ext4 黄金，也不能检查覆盖 sentinel 后的分区。后续若另备 HFS 镜像，其格式检查只适用于该单独镜像，不能替代恢复后的 ext4 字段与全区摘要核对。超级块与固定摘要相符不代表完成 ext4 一致性检查，journal、位图、inode 树及实机 GPT 仍未确认。

离线顺序是不变量：先完整校验黄金 ext4 字段和全区 SHA-256，再在内存覆盖合成 sentinel，只在内存用黄金首 4096 B 复原，随后比对恢复流的完整分区 SHA-256，最后核对恢复后的 ext4 字段。首部恢复不能掩盖尾部损坏；尾部任意一个字节变化均必须拒绝。该模型不是实机 trial 或 restore 的执行器。

verify 模板必须为 143 B，restore 模板必须为 164 B；计数为可打印 ASCII，不含末尾 NUL，含 NUL 分别为 144 B 和 165 B。硬上限 200 B，两模板同时保留 180 B 的实际候选预算。禁止截断旧 243 B 模板来过关。最终 boot 镜像、CommandLine 槽、宏、grant、ADT 与传输仍须另行绑定和审核。

<!-- goal5-ext4-contract-v1 -->
```json
{
  "status": "HOLD",
  "device_run_allowed": false,
  "device_write_authorized": false,
  "cache_grant_approved": false,
  "filesystem": {
    "type": "ext4",
    "magic": "0xEF53",
    "magic_image_offset": "0x438",
    "superblock_offset": 1024,
    "block_bytes": 4096,
    "blocks_count": 38396,
    "filesystem_bytes": 157270016,
    "trailing_bytes": 16384,
    "trailing_bytes_purpose": "UNVERIFIED"
  },
  "image": {
    "first_lba_inclusive": 6946816,
    "last_lba_inclusive": 7254015,
    "sector_bytes": 512,
    "sectors": 307200,
    "bytes": 157286400,
    "sha256": "250c9efdd9f323d27c25150782dffc199c939bc6e8b2869cb9b634e77a52e8ef",
    "first_page_bytes": 4096,
    "first_page_sha256": "738aa245bbcf6a4e04eb86a9d76ab8ea5bfd321bbabe5d8748f403499f0346b0",
    "hash_includes_trailing_bytes": true
  },
  "cmdline": {
    "limit_bytes_excluding_nul": 200,
    "readiness_limit_bytes_excluding_nul": 180,
    "verify_bytes": 143,
    "restore_bytes": 164,
    "verify": "serial=3 cpus=4 rd=disk0s33 y35a_m7=0xff0f y35a_wdt_pet=1 enable-hactivation-ma=1 sdccw=1 y35a_cache_trial=1 y35a_cache_mode=verify-and-restore",
    "restore": "serial=3 cpus=4 rd=disk0s33 y35a_m7=0xff0f y35a_wdt_pet=1 enable-hactivation-ma=1 sdccw=1 y35a_cache_trial=1 y35a_cache_mode=verify-and-restore y35a_cache_restore=1"
  },
  "mutex": {
    "trial_words": ["sdccw", "y35a_cache_trial", "y35a_cache_mode", "y35a_cache_restore"],
    "mount_word": "y35a_cache_rw",
    "casefolded_substrings": true
  },
  "offline_order": [
    "verify-complete-golden-ext4-and-sha256",
    "overlay-sentinel-in-memory",
    "restore-golden-first-page-in-memory",
    "verify-complete-restored-region-sha256",
    "compare-restored-ext4-fields"
  ]
}
```
<!-- /goal5-ext4-contract-v1 -->

两模板均属于 trial 关键词族，因此禁止混入 mount 的 `y35a_cache_rw`，包括赋零、大小写变体和嵌入其他 token 的写法。mount 合同则不得包含任一 trial 关键词，不受 ADT grant 值影响。重复键、未知 cache 词、引号、反斜杠、空 token、非 ASCII、NUL、控制字符与隐藏后缀均拒绝。不得将 trial 的恢复意图当成 mount 授权。

离线参考工具为 `verify_goal5_ext4.py`，SHA-256 为 `51ff3154f9ae6d23d2cf344c9544ed0593eca2238c69d42389126095e3029b85`。该工具是独立交付，未随本补丁入库；使用前须取得并核对该精确文件，只传入本机普通文件副本。它应报告 `device_write_authorized:false`、`storage_writes:0`，不能将输出解释为实机恢复、挂载或持久化验收。
