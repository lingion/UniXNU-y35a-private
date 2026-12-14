# EXP42-CI-001 正式闭案登记

登记时刻: 2026-12-14 16:41 CST。登记方: 主线(缺陷修复与闭案落笔归主线;
审计线出证据与判等,核验线独立拼合确认,守护线台账独立终裁)。
本件是主线侧正式闭案记录;LOG.md 记账归审计线,本件不改写任何历史证据。

## 缺陷定义

EXP42-CI-001: `.github/workflows/y35a-linked-gate-exp42.yml` push.paths
未覆盖 gate 运行时实际读取的两条输入——exp41 母目录(baseline stripped xz
fallback 与母 gate 脚本)与 `scripts/y35a/decode_y35a_page.py`。这两条输入
变更时 gate 不会被 push 重触发,存在带旧证据静默通过的窗口。

## 修复

修复笔 `618f28199737385d0ae9b80ed738a4786970b7c8`
(fix(y35a): exp42 linked-gate 补齐两条运行时输入 paths+触发完整性契约锁),
2 files changed, 43 insertions(+),已入 codex/unixnu-ci-package-v2 分支祖先链
(merge-base --is-ancestor 对本笔 HEAD 实测 rc=0):

- workflow paths 补 `evidence/gates/2026-12-13T0902Z-exp41/**`(:11)与
  `scripts/y35a/decode_y35a_page.py`(:12),:8-10 注明闭案语义。
- 契约锁 `tests/test_y35a_linked_gate_exp42_workflow.py` 新增
  GATE_RUNTIME_INPUTS 三元组覆盖锁与 gate 实读锁(现 HEAD 全文件
  9804 B / 197 换行,git show 实算)。

## 证据六件(全部独立可复核)

1. 修复笔入链: `618f28199737385d0ae9b80ed738a4786970b7c8` 在远端分支
   祖先链(本笔落库时再次 is-ancestor 实测)。
2. 远端树落点: 两条 paths 行 + 契约锁文件在 HEAD 树实存
   (git show HEAD:<path> 实读;workflow 现 14430 B / 284 换行)。
3. 审计线红绿两面: 绿 13 passed / 10 subtests;人为切掉一条 paths 后
   变红 1 failed 且指名 decode_y35a_page.py;复原后复绿。红绿均由
   审计线独立执行并通报,主线照录。
4. 终态 run: Y35A exp-42 linked gate run `49240986130`,event=push,
   head_sha=`42c08729c65e0686268af26b9f6cc1a03fb16ea8`,
   completed success,2026-12-14T08:06:19Z..08:22:07Z(948 秒;
   gh api fresh 实读)。
5. 证据 artifact: `16729899251`(y35a-linked-gate-exp42-49240986130),
   16848579 B,digest
   `sha256:0dd4513ad857b7e9fef055f4006f246f036e25c159fa61eb062e9a2eeed88e56`,
   expired=false,workflow_run.id==49240986130(gh api fresh 实读;
   审计线独立下载判等全等)。
6. job 步目: job `151487170932`(linked-gate)success,16 步 15 success,
   唯一 skipped = "Upload failure sample for dialect adjudication"
   (成功路径按设计跳过),failure 零(gh api jobs fresh 实读)。

## 独立确认链

- 审计线: 六件证据判等齐备,判闭(LOG 台账登记归其记账)。
- 核验线: 第三十七笔 `4f7f6a6da770e043fa07f7c147b59d1266a9f993` 登记
  证据齐备,正式闭案笔落点归主线;本件即该落笔,sha 随 commit 回告。
- 守护线: 台账闭合终裁独立进行,不受本件影响。

## 状态

EXP42-CI-001 = CLOSED(主线正式登记)。本件为新增登记,不改写
workflow/契约锁中既有闭合注记,不改写 LOG 历史。