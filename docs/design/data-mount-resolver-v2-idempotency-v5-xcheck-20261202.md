# Data mount 幂等设计 v5 独立核验（xcheck）

日期：2026-12-02
被核验对象：`docs/design/data-mount-resolver-v2-idempotency-v5-20261202.md`（192 行，下文简称 v5）
核验者：独立审计执行体（非 v1/v2/v3/v4/v5 作者）

## 参考源码树状态（关键前置事实）

用户指定的参考路径 `upstream-refresh/2026-11-11/sources/` **在当前工作树内不存在**（`test -d` 返回 MISSING）。按用户指示，已在工作树及本机可访问范围内执行穷尽式搜索：

- `find <worktree> -iname '*xnu-ios12*'`：无命中。
- `find <worktree> -iname 'vfs_subr.c'` / `kpi_vfs.c`：无命中。
- 工作树唯一的 git 元数据显示当前分支为 `codex/unixnu-ci-package-v2`（commit `89a98ed`），远端为 `UniXNU-y35a-private`，**没有 xnu-ios12 子模块或子目录**（`git submodule status` 空输出）。
- 全盘搜索 `/Users/lingion_k` 下 `*xnu-ios12*`、`vfs_subr.c`，以及 `/Volumes` 各卷、根目录 7 层深度搜索：**均无命中**。
- 工作树内引用过 commit `494ffe1c29d37ca720c37328feb83069c9641b67` 的文件均是文档/CI 清单（`REFERENCES.md`、`ci/native-source-provenance.r208*.json` 等），**不是该参考树本体**，无法从中还原出源码文件。

**结论：本次核验环境中不存在可供 grep 的 xnu-ios12 参考源码树，因此无法对参考树当前 HEAD 与账本记录的 pinned commit `494ffe1c29d37ca720c37328feb83069c9641b67` 做一致性核对——不是"不一致"，是"树不存在，无法比较"，必须如实记录，不能用 v4-xcheck 历史上核对过的行号代为背书。**

**裁决隔离声明**：由于参考树缺失，本报告对 v5 中引用的内核 API/字段/行号，不能重新执行 grep 独立核验，凡属此类的结论一律标注 UNVERIFIED，并与下文可以脱离内核源码树、仅靠**跨文档直接比对**独立核实的结论严格区分。本报告不采信 v5、v4-xcheck 任何一方对自身结论的自我宣称；所有"已确认"条目均来自本次会话对相关文档原文的逐字重新读取与交叉比对。

---

## 最终裁决：REFUTED

理由分层（详见第 3 节缺陷清单）：

1. **v5 §0 第 9 行将一条已被 v4-xcheck（FIX-4）用工作树证据证伪的断言，重新标注为"已实证，非假设"写入前提区。** 这不是"未声明的假设"，而是"声明为已证实的事实，但该事实与同一工作树此前已建立的证据直接矛盾"。按 v4-xcheck 自己援引的"项目规则 5"（未声明假设 ⇒ 至多 CONFIRMED-WITH-FIXES），一条**已声明但与既有证据矛盾**的假设，严重性高于"未声明假设"，不能停留在 CONFIRMED-WITH-FIXES。
2. **v5 全文未提及、未处理 FIX-1（`mnt_devvp` 可能为 NULL）在 private var 是否走 snapshot 挂载这一点上仍然悬而未决的风险**——这正是用户要求本次核验重点核对的问题，而 v5 的核心机制（设备号比较）完全建立在这个未证实的前提之上，一旦该前提为真（snapshot 挂载），机制将对每次引导恒定返回 CONFLICT，自我失效。v5 对此没有任何披露、没有退化方案、没有标注为未闭合项。
3. v5 对 v4-xcheck 的 FIX-2（`vfs_busy(LK_NOWAIT)` 非无条件非阻塞）与 FIX-3（编译闭包/落点文件未声明）同样未作任何回应或 carry-forward。
4. v5 正文**从未**声称自己响应或吸收 v4-xcheck 的 FIX 编号（它只声称响应"v3-crosscheck §1/§4/§5"）——即核验任务描述中"第五版声称已经吸收这些修复"这一前提，与 v5 文本本身不符，需要向用户指出这一框架性落差，而不是沿用这个前提去核验一个 v5 并未做出的声称。

不判 CONFIRMED-WITH-FIXES 的理由：CONFIRMED-WITH-FIXES 要求"机制基本正确，缺口可枚举、可先修"，但第 1 项缺陷不是"遗留缺口"而是"用已被证伪的断言冒充已证实前提"，第 2 项缺陷是"机制是否能在真实设备上成立完全取决于一个未披露的未决外部事实"——这两条共同作用，使整份设计文档的前提层不可信赖，而不仅仅是"有几个待修的点"。
不判 UNVERIFIED 的理由：第 1、2、3、4 项结论均不依赖内核参考源码树，是对 v5、v4-xcheck、RISK/evidence 四份文档原文的直接交叉比对，独立可核实、已核实。参考树缺失只影响"内核 API 是否存在/签名是否一致"这一类结论，不影响文档层面的事实矛盾判断，因此整体不能因为树缺失就降级为 UNVERIFIED——有足够独立证据支持 REFUTED。

---

## 1. 已确认成立的事实（不依赖内核参考源码树，均为本会话直接读取并交叉核对）

### 1.1 enum 三态返回值确有定义，结构清晰

`docs/design/data-mount-resolver-v2-idempotency-v5-20261202.md:24-30` 定义了 `y35a_data_idempotent_result_t`，三个值 `NOT_MOUNTED=0` / `ALREADY_OK=1` / `CONFLICT=2` 互斥、无重叠，第 32 行给出的理由（v4 混用 `1` 与 `EBUSY`，调用者 `if (rc) success` 会误判）在逻辑上成立。**此项确认成立。**

### 1.2 引用计数状态机：本会话独立逐路径复核（不采信 v5 自称的"单一清理出口"表述，重新走查代码）

对 `v5.md:37-98` 的函数体逐分支走查（独立于 v5 §2 的对照表，自行重建）：

| 分支 | 行号 | iterref | iocount(devvp) | busy | 处理 |
|---|---|---|---|---|---|
| `mp==NULL` | 49-53 | 无 | 无 | 无 | 直接 `return`，**不经过 `out:`**，无需清理，无泄漏 |
| `vfs_busy` 失败 | 57-60 | 已 drop（58） | 无 | 未持有 | 直接 `return`，**不经过 `out:`**，无泄漏 |
| `vfs_devvp` 为 NULL | 65-68 | 已 drop（62） | 无（NULL 不带 iocount） | 持有 | `goto out`，`out:` 内 `busy_held` 为真 → `vfs_unbusy` 恰好一次，无泄漏 |
| 属性/设备不匹配 | 73-83 | 已 drop（62） | 已就地 put 并置 NULL（70-71） | 持有 | `goto out`，`vnode_put` 分支因 `devvp==NULL` 被跳过（无重复释放），`vfs_unbusy` 恰好一次 |
| 全部通过 | 85 | 已 drop（62） | 已就地 put 并置 NULL（70-71） | 持有 | 直接落入 `out:`，同上，无泄漏 |

**结论：五条路径均无 iterref 泄漏、无 iocount 泄漏、无 busy 泄漏、无双重释放。**这一结论由本报告独立重新走查代码得出，与 v5 自称的结果一致，**予以确认**。

但 v5 §2 标题"单一清理出口"与代码实际控制流不完全相符：函数体内共有 3 条 `return` 语句（第 52、59、97 行），只有持有资源的两条路径（devvp 为 NULL、全部通过/不匹配）流经 `out:` 标签；未持有资源的两条早退路径（`mp==NULL`、busy 失败）绕过 `out:` 直接返回。这不构成缺陷（早退路径确实无资源需清理），但"单一清理出口"的措辞对早退路径不成立，是精度问题，见第 3 节 DEFECT-E。

### 1.3 UUID 不变量已如实登记为 HACK 并给出具体替换计划

`v5.md:111-133`：第 117 行明确拒绝宣称"已证明"（"不宣称'已证明'，而是显式加最小校验"——但实际上并未加校验，而是采用标注），第 121-130 行用注释块写明不变量的推导依赖（resolver 的 `IOPropertyMatch` + `strcmp` 双重约束）及其局限（依赖 resolver 实现正确、依赖 IOKit 不破坏设备复用不变量），第 133 行明确写"这条不变量登记为 HACK"并给出两条具体替换路径（Phase B 重新匹配 IOMedia 比对 UUID，或改为传 UUID 而非 `dev_t`）。**这是具体的、可执行的替换计划，不是含糊其辞，此项确认成立。**

### 1.4 v5 对调用点合同的有限重试表述，静态展开无死循环

`v5.md:135-166`：check→mount→（若 EBUSY）重试一次 check→结束，共最多 2 次 check + 1 次 mount + 1 次隐含判断，有界，无环。此项与 v4-xcheck §4 对 v4 的结论同构，**确认成立**。

---

## 2. 核验范围受限声明（UNVERIFIED，因参考源码树缺失）

以下各项**原本应该用 grep 对参考源码树逐一核对**，但因参考树在本环境中不存在（见上文"参考源码树状态"），本报告**不能**独立确认，也**不能**援引 v4-xcheck 历史上核对过的行号代为背书（因为裁决隔离要求本报告自行核实，而不是采信前序文档的结论；且 v4-xcheck 核对的是 v4 的代码，不是 v5 新增/改写的部分）：

1. **`y35a_data_idempotent_result_t` 之外，v5 §2 代码块中沿用自 v4 的全部内核符号**（`vfs_getvfs_by_mntonname`、`vfs_busy`、`LK_NOWAIT`、`mount_iterdrop`、`vfs_unbusy`、`vfs_devvp`、`vnode_specrdev`、`vnode_put`、`strncmp`、`mnt_vfsstat.f_fstypename`、`MNT_RDONLY`）的存在性、签名、行号——v4-xcheck 历史上核对过，但本报告**未能重新核对**，故本报告对这些符号的存在性不下结论，只能说"v4-xcheck 曾经核对过，本次环境下无法复核"。
2. **v5 §0 第 10-20 行引用的 `nfs_subs.c:3615-3621`、`mount.h:1186-1212`**——同上，无法重新核对行号。
3. **`v3-crosscheck` 文档本身未被提供给本次核验**，本报告无法确认 v5 对"v3-crosscheck §1/§4/§5 要求"的转述是否准确，只能确认 v5 代码本身的结构特征（enum、cleanup、HACK 标注），不能确认这些结构是否"恰好满足"了 v3-crosscheck 的原始要求。
4. **APFS 是否声明 `VFC_VFSLOCALARGS`、`/private/var` 是否走 `KERNEL_MOUNT_SNAPSHOT` 挂载**——`docs/design/apfs-mnt-devvp-evidence-20261202.md` 第 43 行已明确记录这是子执行体 422ccffb 截至该文档写作时仍在搜索、尚无结论的问题，本报告同样无法关闭。

---

## 3. 缺陷清单

### DEFECT-1（致命，支撑 REFUTED）：v5 §0 第 9 行重复一条已被证伪的"唯一调用点"断言，并标注为"已实证，非假设"

v5.md 第 7 行小标题即为"前提（**已实证，非假设**）"，第 9 行原文：

> 唯一调用点只传编译期字面量 `/private/var`：`REF patches/xnu/native-y35a-data-mount-v1.patch`（`copyout("/private/var", request.path, 13)`、`vnode_lookup("/private/var", ...)`，单调用点由 boot-arg `y35a-data-mount` 守卫）。

`data-mount-resolver-v2-idempotency-v4-xcheck-20261202.md` 的 FIX-4（第 208-215 行）**已经用工作树事实证伪了这个说法**：

- `native-y35a-data-mount-v1.patch` **不在任何 series 中**（v4-xcheck 原文：`grep -rn "native-y35a-data-mount" --include=series .` 无输出）。
- 真正在活跃 series 中的是 `patches/xnu/offline-owner-systemos-mount.patch`（`profiles/arch/arm64/patches/xnu/series:41`），它**同样**包含 `copyout("/private/var", ...)` 与 `vnode_lookup("/private/var", ...)`，但由**不同的 boot-arg** `XNU_OWNER_DATA_MOUNT` 守卫，不是 `y35a-data-mount`。

即：v4-xcheck 已确认存在（至少）两个符合"编译期字面量 `/private/var`"属性的调用者，且真正被编译进当前 series 的那一个用的是另一个 boot-arg 名称。v5 在"已实证"标题下，只字不改地重复了已被证伪的"唯一调用点 + `y35a-data-mount` 守卫"版本，既没有更新为 v4-xcheck 建议的措辞（"任意调用者都必须是编译期字面量；本树内已知两个符合该属性的调用者"），也没有提及 `offline-owner-systemos-mount.patch` 或 `XNU_OWNER_DATA_MOUNT`。

本项核验**不依赖内核参考源码树**——只需对比 v5.md 第 9 行与 v4-xcheck.md 第 208-215 行两份文档原文，矛盾直接可见，已由本报告独立比对确认。

### DEFECT-2（致命，支撑 REFUTED，直接对应用户要求核对的悬而未决风险）：v5 完全未处理 FIX-1 / RISK 文档记录的 `mnt_devvp` 可能为 NULL 风险，且该风险目前仍未关闭

`docs/design/RISK-apfs-mnt-devvp-null-20261202.md` 与 `docs/design/apfs-mnt-devvp-evidence-20261202.md` 的记录（后者第 41-44 行）明确：二进制证据只关闭了"APFS 在非 snapshot 路径下声明 `VFC_VFSLOCALARGS`"这一半前提；"`/private/var` 在 iOS 上是否经由 `KERNEL_MOUNT_SNAPSHOT` 挂载"**仍未关闭**，子执行体截至该文档写作时仍在搜索、无结论。

v5 §0（"已实证，非假设"前提区，第 7-20 行）与 v5 §6（"未闭合项"，第 181-185 行）**均未提及** `mnt_devvp`、`VFC_VFSLOCALARGS`、`KERNEL_MOUNT_SNAPSHOT`、RISK 文档或 evidence 文档中的任何一个关键词。但 v5 的核心机制——第 65-71 行 `devvp = vfs_devvp(mp); if (devvp == NULL) { goto out; }`——**完全依赖** `mnt_devvp` 非空这一仍未证实的前提：若 `/private/var` 走 snapshot 挂载，`devvp` 恒为 NULL，函数恒返回 `CONFLICT`，按 §4 调用点合同（第 148-150 行）恒返回 `EBUSY`，调用方据此 panic——**每次引导恒定失败**，不是"偶发"。

这正是用户在任务描述中明确要求核对的问题（"这个前提目前只在非snapshot路径下被关闭……第五版的设计是否正确处理了这个仍然悬而未决的风险"）。核对结论：**没有处理，甚至没有提及**。这是本次核验被要求重点核对的问题中最严重的一项。

### DEFECT-3（应记录，carry-forward 缺失）：FIX-2（`vfs_busy(LK_NOWAIT)` 非无条件非阻塞）未被 v5 吸收

v4-xcheck §4.1（第 127-138 行）已证明 `vfs_busy(mp, LK_NOWAIT)` 在并发 `mount -u`（update 分支持排他锁且不置 `MNT_LUNMOUNT`）场景下仍可能阻塞在 `vfs_subr.c:942` 的 `lck_rw_lock_shared`，要求后续文档必须显式写明"不等待 unmount 完成，但仍可能在并发 update 的排他 rwlock 上阻塞"。v5 §0 第 19 行仍然只写"`LK_NOWAIT` 在 unmount in progress 时 fail with ENOENT"，未补充这一限定。

### DEFECT-4（应记录，carry-forward 缺失）：FIX-3（编译闭包/落点文件未声明）未被 v5 吸收

v4-xcheck FIX-3（第 200-206 行）要求必须把"函数必须位于 `bsd/kern/kern_exec.c`（或等价已包含 `mount_internal.h` 的 BSD 文件）"写进合同，因为 `vfs_getvfs_by_mntonname`/`vfs_devvp` 在 `KERNEL_PRIVATE` 块内、`mount_iterdrop` 仅私有头声明。v5 §2 代码块（第 37-98 行）同样没有任何落点文件/头文件依赖的声明。

### DEFECT-5（精度问题）："单一清理出口"表述与控制流不完全相符

见 1.2 节分析：函数实际有 3 条 `return`，只有 2 条资源持有路径流经 `out:`，2 条早退路径绕过 `out:`（正确但与标题措辞不符）。

### DEFECT-6（应记录，任务框架性落差）：核验任务描述与 v5 文本本身的"声称范围"不一致

用户任务描述称"第五版声称已经吸收这些修复"，指 v4-xcheck 的四项必修缺陷。但 v5 正文（第 3-5 行）明确只声称"取代 v4"并"响应 v3-crosscheck §1/§4/§5"，全文搜索不到对 v4-xcheck 任何 FIX 编号的引用或呼应。即 v5 从未在文本中声称吸收 v4-xcheck 的修复——它对 v4-xcheck 的四项必修缺陷保持完全沉默，而不是"声称修复但实际未修复"。这个区别需要向用户明确指出，以免误判 v5 的写作意图。

---

## 4. UNVERIFIED 项清单（本报告明确不下结论）

1. 参考源码树当前 HEAD 是否与账本 pinned commit `494ffe1c29d37ca720c37328feb83069c9641b67` 一致——**无法核对，因为参考树在本环境中不存在**（非"不一致"，是"无法比较"）。
2. v5 沿用自 v4 的全部内核符号（`vfs_busy`、`vfs_unbusy`、`mount_iterdrop`、`vfs_devvp`、`vnode_specrdev`、`vnode_put`、`strncmp`、`mnt_vfsstat.f_fstypename`、`MNT_RDONLY` 等）在参考源码树中的存在性/签名——v4-xcheck 历史上核对过，本报告在当前环境下**无法重新核对**。
3. `v3-crosscheck` 文档原文——未被提供，无法核实 v5 对其要求的转述准确性。
4. APFS 是否声明 `VFC_VFSLOCALARGS`、`/private/var` 是否走 `KERNEL_MOUNT_SNAPSHOT` 挂载——evidence 文档明确记录这仍是未关闭的搜索项（截至该文档写作时）。
5. `patches/xnu/offline-owner-systemos-mount.patch` 当前是否仍在 series 中、`XNU_OWNER_DATA_MOUNT` 与 `y35a-data-mount` 两个 boot-arg 当前是否可能同时启用——v4-xcheck 核对的是彼时的工作树状态，本报告未重新核对当前工作树的 series 文件。

---

## 5. 后续动作建议

1. **恢复或重新指定参考源码树路径**，并在下一轮核验前确认其 HEAD 与账本 pinned commit 一致，否则任何"内核 API 存在性"层面的结论都只能停留在 UNVERIFIED。
2. **DEFECT-2 必须在 v6 之前关闭或显式降级处理**：要求 v6 在前提区正面回应 `mnt_devvp`/snapshot 风险，至少做到 RISK 文档第 4 条建议中的"最保守"方案（`mnt_devvp == NULL` 时退化为"已挂载即视为成功"并登记为 HACK），而不是对此保持沉默。
3. **DEFECT-1 必须修正**：删除或改写第 9 行的"唯一调用点"断言，按 v4-xcheck 建议的措辞更新（承认两个调用者，分别使用不同 boot-arg），并去掉"已实证，非假设"这一与证据矛盾的定性。
4. **补齐 DEFECT-3、DEFECT-4 的 carry-forward**，将 v4-xcheck 的 FIX-2、FIX-3 原文要求的措辞直接并入 v6。
5. **获取 `v3-crosscheck` 原始文档**，供下一轮核验核实 v5 对其要求的转述准确性（当前只能确认 v5 代码的结构特征，不能确认是否"恰好满足"了对方的要求）。
6. v5 进入 SOURCE 阶段前，必须完成 1-4 项，并补做一次有参考源码树在场的独立核验，重新确认第 2 节列出的全部 UNVERIFIED 项。

---

## 核验范围声明

本报告直接读取并逐字比对的文件：`docs/design/data-mount-resolver-v2-idempotency-v5-20261202.md`（全文 192 行）、`docs/design/data-mount-resolver-v2-idempotency-v4-xcheck-20261202.md`（全文 293 行）、`docs/design/RISK-apfs-mnt-devvp-null-20261202.md`（全文）、`docs/design/apfs-mnt-devvp-evidence-20261202.md`（全文 49 行）。

本报告执行过的环境核验：`test -d` 确认指定参考树路径不存在；`find` 在工作树全深度、`/Users/lingion_k` 主目录 4 层深度、`/Volumes` 各卷、根目录 7 层深度搜索 `xnu-ios12`/`vfs_subr.c`/`kpi_vfs.c`，均无命中；`git worktree list`、`git submodule status`、`git remote -v` 确认当前工作树无 xnu-ios12 子模块或子目录；`grep -rl` 定位到工作树内提及目标 commit hash 的文件均为文档/CI 清单而非源码树本体。

本报告不能执行的核验：对内核 API 名称、结构体字段、行号的 grep 级独立核对（因参考源码树不存在），已在第 2、4 节明确列为 UNVERIFIED，不以 v4-xcheck 历史核对结果代为背书。

本文件只新建，未修改任何既有文件，未运行构建、测试、`git apply` 或任何设备相关命令，未触碰 `GOAL.md`、`LIVE-TARGET.md`、`STATE.md`、`docs/coordination/claude-codex-sync/LOG.md`。
