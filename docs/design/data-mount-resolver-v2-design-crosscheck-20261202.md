# Data resolver v2 设计交叉核验

日期：2026-12-02  
对象：[data-mount-resolver-v2-design-20261202.md](file:///Users/lingion_k/unixnu-ci-package-worktree/docs/design/data-mount-resolver-v2-design-20261202.md)  
范围：只读交叉核对引用行号、未决问题和草稿 patch 语义；未运行构建、测试、verifier、apply-check、diff-check 或 Git 写操作。

## 1. 结论

设计的主要 REF 引用与读取到的参考内容相符；草稿 resolver 函数本身确实改为直接 `IOMedia` UUID property matching，并且 `waitForService()` 的 matching dictionary ownership 已按 `IOFindBSDRoot()` 的 `retain -> consumed wait -> original release` 形态修复。

发现一个需要在实现前修正的门禁范围错误：设计 §4.1 要求应用后的整个 `IOKitBSDInit.cpp` 不出现 `IOUUIDMatching()`、`resourceMatching("boot-uuid-media")` 或 `publishResource("boot-uuid"`。原始 XNU 同一文件的 stock root 路径仍然合法地包含这些调用；全文件禁止会把 v2 和未修改的 root resolver 一起拒绝。负断言必须限定在 v2 resolver 函数/新增 hunk/call graph 内，而不能作用于整个翻译单元。

## 2. REF 行号交叉核对

| 设计引用 | 核对结果 |
| --- | --- |
| `REF iokit/IOKit/IOService.h:286-297 494ffe1c...` | **匹配。** 该段说明 `IOPropertyMatch` 是属性字典，要求服务属性存在并通过 `isEqualTo` 比较。 |
| `REF iokit/IOKit/IOKitKeys.h:72-80 494ffe1c...` | **匹配。** 该段定义 `IOProviderClass`、`IONameMatch`、`IOPropertyMatch`、`IOParentMatch` 等键。 |
| `REF iokit/bsddev/IOKitBSDInit.cpp:584-614 494ffe1c...` | **匹配。** `IOFindBSDRoot()` 的 fallback 构造 `serviceMatching("IOMedia")`；后续等待段从 610 行开始。 |
| `REF iokit/bsddev/IOKitBSDInit.cpp:610-639 494ffe1c...` | **匹配。** `matching->retain()` 后调用 consumed `waitForService()`，随后释放原始 matching；成功后才读取 `mediaProperty`。 |
| `REF iokit/bsddev/IOKitBSDInit.cpp:654-689 494ffe1c...` | **匹配。** 读取 BSD name/major/minor，形成 `makedev` 并写出 root identity。 |
| `REF bsd/kern/bsd_init.c:925-955 494ffe1c...` | **匹配。** `setconf()` 后循环调用 `vfs_mountroot()`，成功后继续 root vnode 设置。 |
| `REF bsd/kern/bsd_init.c:1046-1073 494ffe1c...` | **匹配。** `bsdinit_task()` 经过 `vm_init_before_launchd()` 后调用 `load_init_program()`。 |
| `REF bsd/kern/kern_exec.c:5340-5416 494ffe1c...` | **匹配。** launchd suffix 和 `/sbin/launchd` 搜索路径、失败处理和最终 panic 位于该范围。 |
| `REF iokit/IOKit/IOService.h:800-820 494ffe1c...` | **匹配。** `waitForService()` 消费 matching 引用并返回未 retained service；`waitForMatchingService()` 不消费 matching、返回 retained service。 |
| `REF iokit/Kernel/IOService.cpp:4959-5002,5005-5027 494ffe1c...` | **匹配。** 两个 wait API 的实现、matching/result release 与返回语义均在该范围。 |
| `REF iokit/Kernel/IORegistryEntry.cpp:1600-1628 494ffe1c...` | **匹配。** `getParentEntry()` 由 retained copy 短暂取得父项，再 release 后返回未 retained 指针。 |
| `REF iokit/Kernel/IOService.cpp:5790-5900 494ffe1c...` | **匹配。** `gIOPropertyMatchKey` 的服务属性比较和临时 dictionary/iterator 释放在该范围。 |
| `REF iokit/Kernel/IOPolledInterface.cpp:449-486 494ffe1c...` | **匹配。** `IOMedia` matching、BSD major/minor property、iterator、result retain 和释放模式均在该范围。 |
| `REF refer/IOStorageFamily/IOMedia.h:43-58,146-179 9d3ba122...` | **匹配。** `Content`、`UUID`、`Whole`、`Writable` 的类型和语义定义在这些段落。 |
| `REF refer/IOStorageFamily/IOGUIDPartitionScheme.cpp:628-704 9d3ba122...` | **匹配。** GPT partition entry 的 UUID 经 `uuid_unparse()` 写入 child IOMedia；Whole/Content hint 也在同一初始化路径。 |
| `REF refer/IOStorageFamily/IOMedia.cpp:1338-1370 9d3ba122...` | **匹配。** IOMedia 初始化 Content 与 Whole 等属性；建议后续实现阶段再次精确读取。 |
| `REF docs/evidence/audit-data-resolver-v1b-20261202.md:101-136` | **匹配。** 文档记录 `boot-uuid-media` 只有 reader、没有内核 publisher，以及 v1 consumed matching 的双重 release。 |
| `NONE-FOUND boot-uuid-media publisher ...` | **与已读审计和参考报告一致。** 当前范围内没有可证明的内核 writer；该结论必须继续标为 source-scope 结论，不扩展为所有私有 userspace/driver 代码的绝对事实。 |
| `NONE-FOUND launchd/fstab ...` 与 `NONE-FOUND private-var ...` | **与参考报告一致。** 提供的源树不能证明 stock iOS 12 的 Data mount owner。 |

## 3. 六个未决问题检查

设计 §7 的六项均被覆盖，没有遗漏主要实现决策：

1. duplicate UUID 是否要求硬唯一、是否改用 iterator/count；
2. `waitForService()` 与 `waitForMatchingService()` 的选择及 ownership contract；
3. pre-launchd `Content == Apple_APFS` 是否稳定；
4. `/private/var` 已挂载时的 mount 幂等策略；
5. UUID 的 `uuid_unparse()` 拼写、大小写和连字符契约；
6. stock userspace/launchd owner 是否需要后续源码或 runtime trace 证明。

建议再增加一个明确的第七项，或把它并入第 2 项：**实现 API/编译闭包裁决**。草稿限制已经指出 `setObject()` 返回值、`metaCast` 可见性、`NODEV/makedev` 类型和 include closure 尚未在精确 XNU build 中确认，但 §7 没有把这些列为独立实现前 blocker。它们不改变架构方向，却必须在 exact-source/build 前闭合。

## 4. 草稿 patch 语义核对

### 4.1 已正确消除的 v1 依赖

草稿 resolver 的成功路径为：

```text
serviceMatching("IOMedia")
  -> IOPropertyMatch { UUID = input }
  -> waitForService
  -> direct UUID/Whole/Content/BSD/parent checks
```

resolver body 不再发布 `boot-uuid`，不调用 `IOUUIDMatching()`，不读取 `boot-uuid-media`，也不从 `IOResources` 取 media。因此就 resolver 函数本身而言，v1 的 publisher 前提已经被移除，而不是换成另一个间接 resource lookup。

**核对依据：** 设计 §3 草稿（约行 180-274）；原 v1 的 resource lookup 为 `patches/xnu/native-y35a-data-mount-v1.patch:22-42`。

### 4.2 双重释放修复正确，但必须保持实现范围

草稿的：

```cpp
matching->retain();
service = IOService::waitForService(matching, &timeout);
matching->release();
```

与 `IOFindBSDRoot()` 的参考模式一致：temporary retain 被 consumed wait 消费，最后一次 release 只释放原始 construction reference。草稿也正确地没有对 `waitForService()` 返回的未 retained service 调用 `service->release()`，并把 `getParentEntry()` 的短期返回值限定为同步读取。

**核对依据：** `REF iokit/IOKit/IOService.h:800-820`、`REF iokit/Kernel/IOService.cpp:5005-5027`、`REF iokit/bsddev/IOKitBSDInit.cpp:610-639`，均为 commit `494ffe1c29d37ca720c37328feb83069c9641b67`。

### 4.3 必须修正的 source-gate 负断言

设计 §4.1 当前写法要求整个 `IOKitBSDInit.cpp` 不出现：

- `IOUUIDMatching()`；
- `resourceMatching("boot-uuid-media")`；
- `getProperty("boot-uuid-media")`；
- `publishResource("boot-uuid"`。

这不是可执行的 v2 gate：原始 XNU 的 stock root resolver 在同一翻译单元中继续使用这些协议。参考证据：

- `REF iokit/bsddev/IOKitBSDInit.cpp:211-215 494ffe1c29d37ca720c37328feb83069c9641b67`：`IOUUIDMatching()` 本身定义为 `resourceMatching("boot-uuid-media")`；
- `REF iokit/bsddev/IOKitBSDInit.cpp:468-479 494ffe1c29d37ca720c37328feb83069c9641b67`：stock root `/chosen/boot-uuid` 路径发布 `boot-uuid` 并使用 UUID matcher；
- `REF iokit/bsddev/IOKitBSDInit.cpp:550-581 494ffe1c29d37ca720c37328feb83069c9641b67`：`rd=uuid` root 路径同样发布 `boot-uuid` 并读取 `boot-uuid-media`；
- `REF iokit/bsddev/IOKitBSDInit.cpp:610-639 494ffe1c29d37ca720c37328feb83069c9641b67`：stock root 路径仍读取 `mediaProperty = "boot-uuid-media"`。

应改为：

- 在 v2 resolver 函数范围、patch-added hunk 或 resolver caller CFG 内禁止上述符号/字符串；
- 允许未修改 stock root path 保留其 `IOUUIDMatching`/`boot-uuid` 使用；
- source-wide inventory 只记录“v2 function does not call/read/publish”，不做全文件 zero-count；
- linked gate 对 `_native_y35a_resolve_apfs_volume` 的 xref 只能到 direct IOMedia matching 和 property predicates。

如果不修正，这一处会导致新 resolver 即使 source/apply/build 正确，也在 source gate 被错误拒绝。

## 5. 交叉核验结论

- **REF 行号：** 已读范围内均与设计陈述相符；没有发现把 API 语义、root/launchd 顺序或 GPT UUID 来源写反的引用。
- **未决项：** §7 的六项完整；建议新增“实现 API/编译闭包”作为第七项 blocker。
- **草稿语义：** direct IOMedia UUID matching 已移除 v1 的 `boot-uuid-media` 依赖；matching double-release 已按 XNU 参考模式修复。
- **必须修正：** §4.1 的 v1 残留负断言必须限定到 v2 resolver/hunk/call graph，不能禁止整个 `IOKitBSDInit.cpp` 中仍被 stock root path 使用的 root-resource 协议。

在该 gate 范围修正并完成 §7 的 API/编译闭包裁决前，不应生成 v2 `.patch`，也不应修改 verifier、manifest 或 pins。
