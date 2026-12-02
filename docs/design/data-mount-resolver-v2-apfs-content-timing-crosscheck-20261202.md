# APFS Content 属性时序结论交叉核验

日期：2026-12-02  
核验对象：[data-mount-resolver-v2-apfs-content-timing-20261202.md](file:///Users/lingion_k/unixnu-ci-package-worktree/docs/design/data-mount-resolver-v2-apfs-content-timing-20261202.md)  
范围：只读核对候选文档、其所指参考源码及相关 `IOMedia` 实现；只新建本文档，未修改既有文件，未运行构建、测试或 Git 写操作。

## 1. 独立结论

**有问题待修正。** 源码支持一个较窄的结论：`IOGUIDPartitionScheme::instantiateMediaObject()` 在创建 GPT 子 `IOMedia` 时，将 GPT entry 的 `ent_type` 用 `uuid_unparse()` 写入 `partitionHint`，并把它传给 `IOMedia::init(..., contentHint)`。这证明初始 `Content Hint` 来源于 GPT 类型 GUID，且不需要 APFS 容器驱动来计算该初始 hint。

但候选文档把这个静态 hint 等同于 resolver 读取的 `Content` 属性，并据此断言 `Content == "Apple_APFS"` 在 pre-launchd 时可靠，证据不足且与参考实现的区别相冲突：

1. `Content Hint` 与 `Content` 是不同属性。`getContentHint()` 读取 `Content Hint`；`getContent()` 读取 `Content`。GPT scheme 把 `ent_type` UUID 字符串作为 hint 传入，不会在这段代码中把它转换为字面值 `Apple_APFS`。
2. `Content` 并非不可变。IOMedia 文档明确允许 storage client 以 `Content Mask` 覆写 `Content`；`attachToChild()` 会实施该覆写。`Content Hint` 才被声明为对象生命周期内不变。因而“APFS 驱动不会后续确认或覆盖 Content”的断言不能从 GPT scheme 的 `message()` 代码推出。
3. 候选文档没有提供服务注册、storage client attach/probe 与 resolver 读取之间的时序证据。因此，所引片段不能单独证明 `Content` 在 pre-launchd 的读取时点已稳定为 resolver 所需的值。它只支持初始 hint 在 IOMedia 初始化路径中赋值。
4. 当前本地参考树的文件行内容可核对，但文档没有给出具体行号或 commit；且在引用的仓库 commit `9d3ba12296319ac7d37923e633a7ea8ef3e74e64` 中，`refer/IOStorageFamily/IOGUIDPartitionScheme.cpp` 不存在（`git show <commit>:refer/IOStorageFamily/IOGUIDPartitionScheme.cpp` 报 path 不存在）。因此这份来源应注明为本地参考树文件，并补足其自身可追溯的版本/哈希信息，不能把它表述成该 commit 中可复核的源码引用。

建议将结论降级为：**GPT partition IOMedia 初始化时会获得一个由 GPT 类型 GUID 生成的静态 `Content Hint`；这不等于 `Content` 属性一定是 `Apple_APFS`，也不单独证明 resolver 在 pre-launchd 读取 `Content` 时可依赖该值。** 在确认 resolver 匹配的确切属性、APFS 类型字符串来源、覆盖行为和实际发布/读取时序之前，不应解除相关 barrier。

## 2. 引用与行号核对

候选文档第 23 行只写了源码绝对路径及函数名，没有形成 `path:line commit` 格式的引用。下面记录本次实际对照的本地源文件行号；这些行号是当前本地文件的行号，不能据此声称该文件存在于上述 commit。

| 源码位置 | 实际内容 | 核验 |
| --- | --- | --- |
| `/Volumes/Mobile/unixnu-research/UniXNU-y35a/refer/IOStorageFamily/IOGUIDPartitionScheme.cpp:628-650` | `instantiateMediaObject()` 声明 `partitionHint`，执行 `uuid_unparse(partition->ent_type, partitionHint)`。 | 与“初始 hint 来自 GPT 类型 GUID”一致。具体赋值在 648-650 行。 |
| 同文件 `:661-674` | 分配新 `IOMedia` 后，以 `partitionHint` 作为 `newMedia->init()` 的 `contentHint` 参数。 | 与“GPT scheme 初始化时传入 hint”一致。 |
| 同文件 `:329-350,515-550` | `scan()` 枚举 GPT entry，调用 `instantiateMediaObject()`，将成功创建的 media 放入 partitions 集合。 | 支持调用属于 GPT 分区扫描路径；不证明 launchd 前的系统级时序或 resolver 读取时序。 |
| 同文件 `:726-767` | `message()` 对 `kIOMessageMediaParametersHaveChanged` 遍历现有 partition，`partition->init(..., partition->getContentHint())`。 | 确认该重初始化调用沿用 `Content Hint`，但不证明 `Content` 属性从未被 storage client 覆写。 |
| `/Volumes/Mobile/unixnu-research/UniXNU-y35a/refer/IOStorageFamily/IOMedia.h:60-73,729-741` | 定义 `Content Hint` 属性；说明 hint 在对象创建时设置且生命周期内不变；声明 `getContentHint()`。 | 支持 hint 的静态性。 |
| 同文件 `:43-58,711-727`；`IOMedia.cpp:1210-1230` | `Content` 是内容描述，与初始 hint 相同但可以由识别内容的 client 覆写；`getContent()` 读取 `kIOMediaContentKey`。 | 说明 `Content` 不能与不可变 `Content Hint` 混为一谈。 |
| `IOMedia.cpp:163-180,205-224` | storage client attach 时，若提供 `kIOMediaContentMaskKey`，会将其写入 `Content`；detach 时恢复为 `getContentHint()`。 | 直接反证“Content 不会被后续 client 覆写”的概括。 |
| `IOMedia.cpp:1233-1247,1331-1365` | `getContentHint()` 读取 `Content Hint`；`init()` 写入 `Content` 与 `Content Hint`，且在已有 client/content mask 情况下 `Content` 可能保留覆盖值。 | 支持初始值来自 hint，同时证明重初始化不能一概视为恢复初始 `Content`。 |

## 3. 对候选文档关键陈述的逐项裁定

- **“`uuid_unparse(partition->ent_type, partitionHint)` 在分区发现阶段同步计算”：部分确认。** 赋值和 `init()` 参数传递确实在 `instantiateMediaObject()` 同步执行；`scan()` 也会调用该方法。但“在整个启动流程中何时可读”还需服务注册与调用方时序证据。
- **“该值是静态值”：限定后确认。** `Content Hint` 在 IOMedia 对象生命周期内不变；不要将此性质扩展到 `Content`。
- **“不依赖 APFS 容器驱动计算初始 GPT hint”：确认。** 这段 scheme 代码直接从 GPT `ent_type` 生成 hint。
- **“`Content` 不会被 APFS 驱动后续确认或覆盖”：未证实，且与 IOMedia 的通用覆写机制不符。** 已引用的 `message()` 只复用 hint；`IOMedia` 另有 storage client 覆写 `Content` 的路径。
- **“resolver 检查 `Content == "Apple_APFS"` 安全且 pre-launchd 确定可读”：不确认。** 被引用的 GPT 代码传入 UUID 风格的 `ent_type` 字符串，不是字面值 `Apple_APFS`；IOMedia 代码允许 `Content` 被 client 修改。候选文档没有证明在 resolver 读取前会有何种 client 覆写、何时发生，也没有证明属性值恰为 `Apple_APFS`。

## 4. 需要补齐的证据

1. 明确 resolver 实际读取的是 `Content` 还是 `Content Hint`，以及目标分区 `ent_type` 的精确值如何映射到预期谓词。
2. 若继续用 `Content == "Apple_APFS"`，提供可追溯的实际发布端/覆写端源码证据，说明该字面值由谁、何时写入；否则改为验证 GPT type UUID 或另一个有证据支持的属性合同。
3. 证明 resolver 的 IOMedia 查询与读取相对于 GPT scheme 发布、storage client attach/probe 的时序；不能只以“早于 launchd”推导“属性已稳定”。
4. 为 `/Volumes/Mobile/.../IOGUIDPartitionScheme.cpp` 等参考文件记录实际源版本或内容哈希；如要引用 commit，先确认该文件确实存在于那个 commit。

以上项目闭合前，原文“CONFIRMED，pre-launchd 读取可靠”应改为**部分确认，结论待修正**。
