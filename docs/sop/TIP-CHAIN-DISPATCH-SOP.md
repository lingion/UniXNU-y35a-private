# UniXNU tip 统一链 dispatch SOP

版本 2026-12-04。本文锁定在分支 tip SHA 上构建「同 run package + combined-system-data-apfs」对的唯一正确顺序，从而首次触发 `combined-root-control` 哈希闭包。所有执行都在 GitHub Actions；本机只做 `gh` 只读核对与 dispatch。

## 输入绑定规则（2026-12-04 源码逐行核对）

| 输入 | 绑定方式 | 跨 SHA 复用 |
| --- | --- | --- |
| native（统一 package run） | 显式比较 `native_head_sha != github.sha` 即拒绝 | 否，必须 tip 重跑 |
| prelink（统一 package run 消费端） | 硬编码 `EXPECTED_SHA = github.sha` | 否，必须 tip 重跑 |
| prelink-diagnostic 的 kernel 输入 | 用显式 `native_head_sha`（非 `github.sha`） | 可复用 db25773 kernel `47336330864`/`15842088892`（同 branch） |
| TF/APFS intermediate | `tf_apfs_head_sha` 为显式输入 | 可复用 `39d0af6` run `47299173165` artifact `15822334874` |
| root_tree（TF 重做时才需要） | 只校验 same-branch | 可复用 `47297694341` root-tree `15823371938` |
| combined system/data | 只校验 same-branch + artifact | 可复用 system `47300507790`/`15833996387`、data `47299487735`/`15822829857` |


补充确认（2026-12-04 二次源码核对）：统一 package run 的 `package` job 消费 TF/APFS 时，用的是 `needs.validate.outputs.tf_apfs_head_sha`（即 dispatch 输入 `tf_apfs_head_sha`），而非 `github.sha`；`EXPECTED_PACKAGE_SHA` 约束的是 TF 内部 root binding 的 source package SHA 自洽，不要求等于 dispatch tip。因此复用跨 SHA 的 `47299173165` 合法，不会被 package job fail-closed。

`combined-root-control` 只在同一 run 内 `package` 与 `combined-system-data-apfs` 都 success 时触发。

## 最小成本正确顺序（tip `T`）

1. native execute on `T`（driver run `47228600985`）。必须，因统一 package run 强制 `native_head_sha == T`。产出 `unixnu-kernel-<N>`。
2. prelink-diagnostic on `T`，`native_run_id=<step1 N>`，`native_head_sha=T`，`native_artifact_id/digest` 取 step1 kernel。必须，因统一 run 消费端硬编码 `github.sha == T`。
3. TF/APFS intermediate 不重做——直接复用 `39d0af6` 的 `47299173165` artifact `15822334874`（`tf_apfs_head_sha` 传 `39d0af69642f098d5996d78c4cfd080d2d979402`）。
4. 统一 package run `workflow_dispatch` on `T`，同载：native（step1）、prelink（step2）、tf_apfs（复用 `47299173165`）、combined system `47300507790`、combined data `47299487735`。同 run 内 `package` + `combined-system-data-apfs` 都 success 即触发 `combined-root-control`。

成本：native 约 9-11 分钟 + prelink 较短 + 统一 run（package 数分钟 + combined 最长约 2 小时，macOS-intel runner）。相比全量重跑省去 TF/APFS intermediate 与 root_tree 自举。

## 前置门禁

combined builder 修复 `_live_store_partition_for_container` 必须先经 run `47329695458` 终态 success 验证，再投入 step 4 的 2 小时级 combined。若 `47329695458` 失败，先按日志+diagnostics 修复再重验，不得直接 dispatch 统一链。

## root_tree 自洽性
（未解决瓶颈）

TF/APFS intermediate 需要一个在 tip `T` 上 `package` job success 的 run 提供 `root-tree.tar`。但 tip 上的第一个 package run 本身又依赖 TF/APFS intermediate（外部根模式）。存在自举依赖。两种破解：

- A. 先在 tip 跑一次 RAM-only package dispatch（只载 native，不载 tf_apfs），产出 `y35a-ramboot-<run>` 与 `root-tree.tar`；再用该 run 作为 `root_tree_run_id` dispatch TF/APFS intermediate，最后再跑外部根统一链。成本多一次 package。
- B. 评估 TF/APFS intermediate 是否可消费跨 SHA 的 root_tree（需源码核对 `root_tree_head_sha` 是否被要求等于 `github.sha`）。若允许，可复用 `39d0af6` 的 root-tree `15823371938`。

已源码核对（2026-12-04）：root_tree 解析只校验 same-branch，artifact 的 `workflow_run.head_sha` 匹配的是 root-tree run 自己的 SHA，不要求等于 dispatch `github.sha`。因此走 B 路径——跨 SHA 复用 `39d0af6` package run `47297694341` 的 root-tree（artifact `15823371938` `root-tree.tar` digest `sha256:f3fd8f4388b989d8689a1ba214c7eccdb9586c6b9a324798bf4dc65449f1991d`），无需 RAM-only 自举。注意 rootfs 内容跨 `39d0af6`→tip 不变（仅 docs/脚本差异），复用语义等价。

## 禁止事项

- 禁止用 `main` 分支逻辑推断 feature 分支行为。
- 禁止在 combined builder 修复（`_live_store_partition_for_container`）未经 run `47329695458` 终态验证前 dispatch 2 小时级下游链。
- 禁止把 offline package/combined/combined-root-control 产物解释为 runtime、probe、root-selection 或设备证据。
- 禁止本地测试/构建/verifier 作为 CI 证据。
