# Y35A Data resolver v2 设计：直接 IOMedia UUID matching

日期：2026-12-02  
候选：替代已判定 `REFUTED-AT-DESIGN` 的 `native-y35a-data-mount-v1.patch`  结果：设计稿，不是可应用 patch，不代表 source/build/linked/runtime 已通过。

## 1. 目标、边界与裁决状态

### 1.1 目标

v2 保留 Y35A 的显式、opt-in、pre-launchd Data mount HACK，但把卷解析从 `boot-uuid-media` 资源协议改为：

1. 接收 `y35a-data-uuid` 的 GPT **分区 IOMedia UUID**；
2. 构造 `serviceMatching("IOMedia")` + `IOPropertyMatch` 字典；
3. 等待该 UUID 的 IOMedia 直接注册；
4. 从匹配的 IOMedia 读取 `UUID`、`Content`、`Whole`、BSD name/major/minor；
5. 沿 `gIOServicePlane` 父链确认存在 `Whole=true` 的 whole-media 祖先；
6. 只在所有约束满足时返回 `dev_t` 和 `/dev/<bsd-name>`。

这条路径不发布或读取 `boot-uuid`，不调用 `IOUUIDMatching()`，不读取 `boot-uuid-media`，不依赖 `diskarbitrationd` 预先写入 `IOResources` 的属性。

**依据：**

- `REF iokit/IOKit/IOService.h:286-297 494ffe1c29d37ca720c37328feb83069c9641b67`：`IOPropertyMatch` 要求匹配字典中每个属性存在且通过 `isEqualTo` 比较。
- `REF iokit/IOKit/IOKitKeys.h:72-80 494ffe1c29d37ca720c37328feb83069c9641b67`：`IOMedia` 类匹配、`IOPropertyMatch` 和 parent-match 的键名。
- `REF iokit/bsddev/IOKitBSDInit.cpp:584-614 494ffe1c29d37ca720c37328feb83069c9641b67`：XNU 已有直接 `serviceMatching("IOMedia")` 并等待匹配服务的 root fallback 模式。
- `REF refer/IOStorageFamily/IOMedia.h:146-168 9d3ba12296319ac7d37923e633a7ea8ef3e74e64`：IOMedia 的 `UUID` 是持久 UUID，`Whole` 表示 whole disk。
- `REF refer/IOStorageFamily/IOGUIDPartitionScheme.cpp:628-704 9d3ba12296319ac7d37923e633a7ea8ef3e74e64`：GPT partition entry 的 `ent_uuid` 被格式化后写入子 IOMedia 的 `UUID`；必须匹配分区 IOMedia UUID，不是 GPT disk GUID、type GUID 或 APFS 容器猜测值。
- `NONE-FOUND boot-uuid-media publisher query scope xnu-ios12/repo tracked kernel sources at 494ffe1c`：v1 使用的具名资源在目标时间点没有可证明的内核 publisher，故 v2 明确不再依赖它。

### 1.2 非目标

- 不把 Data volume 当成系统 root；root 仍由 `IOFindBSDRoot()`、`setconf()`、`vfs_mountroot()` 完成。
- 不声称这是 stock iOS 12 launchd/fstab 行为。提供的 XNU/DarwinBoot 源码没有版本匹配的 launchd mount contract。
- 不在本轮修改 `.patch`、verifier、manifest、测试或 workflow。
- 不据此授予 `runtime_qualified` 或 `device_run_allowed`。

**依据：**

- `REF bsd/kern/bsd_init.c:925-955 494ffe1c29d37ca720c37328feb83069c9641b67`：root mount loop 是 `setconf()` 后的 `vfs_mountroot()`。
- `REF bsd/kern/bsd_init.c:1046-1073 494ffe1c29d37ca720c37328feb83069c9641b67`：`bsdinit_task()` 后续才调用 `load_init_program()`。
- `REF bsd/kern/kern_exec.c:5340-5416 494ffe1c29d37ca720c37328feb83069c9641b67`：launchd 路径选择/exec 位于 BSD 初始化之后。
- `NONE-FOUND launchd/fstab Data mount contract query scope supplied xnu-ios12, xnu-current, DarwinBoot, ArmCpu, ArmDTPlatform, linux-msm8916, lk2nd-msm8916-mainline sources`：参考检索未找到可证明的 stock Data mount owner。

### 1.3 当前 v1 的裁决必须继承为 v2 前置条件

v1b 已经被独立审计判为 `REFUTED-AT-DESIGN`：

- `boot-uuid-media` 在 XNU 4903 内核树中只有 reader，没有内核态 writer；pre-launchd 调用读取不到 volume；
- `waitForService()` 消费 matching dictionary 的一份引用，v1 在其后无条件 `matching->release()`，缺少与 `IOFindBSDRoot()` 同样的配对 retain，存在双重释放。

**依据：** `docs/evidence/audit-data-resolver-v1b-20261202.md:101-136`；`docs/sop/LESSONS.md:L-2026-12-02-03`；`REF iokit/bsddev/IOKitBSDInit.cpp:610-639 494ffe1c29d37ca720c37328feb83069c9641b67`。

v2 必须同时移除第一项依赖，并在 API ownership 上满足第二项；否则不得进入 exact-source/build。

## 2. v2 resolver 合同

### 2.1 输入与输出

输入：

- `uuid`: 来自 `PE_parse_boot_argn("y35a-data-uuid", ...)` 的 NUL 结尾字符串；格式必须与 GPT partition `uuid_unparse()` 产生的带连字符、大小写形式一致。
- 输出 buffer 和 `dev_t*` 必须非空，`devicePathSize > 0`。

输出成功：

- `*device` 是匹配分区 IOMedia 的 `makedev(BSDMajor, BSDMinor)`；
- `devicePath` 是 `/dev/<BSDName>`；
- 返回 1（现有 patch 的布尔成功约定）。

输出失败：

- 初始化 `*device = NODEV`、`devicePath[0] = 0`；
- 返回 0；
- 不发布任何 IOKit resource；
- 不把错误 UUID、whole disk、非 APFS、缺 parent 或缺 BSD identity 降级为另一个候选设备。

**依据：**

- `REF iokit/bsddev/IOKitBSDInit.cpp:654-689 494ffe1c29d37ca720c37328feb83069c9641b67`：root resolver 从服务读取 BSD name/major/minor 并形成 `dev_t`。
- `REF refer/IOStorageFamily/IOMedia.h:43-58,146-168 9d3ba12296319ac7d37923e633a7ea8ef3e74e64`：Content、UUID、Whole 属性的类型和含义。
- `REF refer/IOStorageFamily/IOGUIDPartitionScheme.cpp:696-704 9d3ba12296319ac7d37923e633a7ea8ef3e74e64`：partition UUID 的来源。

### 2.2 匹配字典

建议构造以下字典，不依赖 `IOMedia` C++ 类头文件：

```text
matching = IOService::serviceMatching("IOMedia")
properties = OSDictionary::withCapacity(1)
uuidString = OSString::withCString(uuid)
properties["UUID"] = uuidString
matching[ gIOPropertyMatchKey ] = properties
```

只把 UUID 放入 `IOPropertyMatch`，随后在 resolver 内再次检查 Content/Whole/UUID/父链/BSD identity。这样错误 Content、Whole 或 parent 的负例仍能走到明确的 fail-closed predicate，而不是把所有条件压缩成“没有服务”。

`UUID` 字符串直接使用 `OSString::withCString(uuid)`，保持与 GPT `uuid_unparse()` 的精确格式契约；不要大小写归一化或删除连字符后再匹配。

**依据：**

- `REF refer/IOStorageFamily/IOGUIDPartitionScheme.cpp:696-700 9d3ba12296319ac7d37923e633a7ea8ef3e74e64`：GPT partition UUID 由 `uuid_unparse()` 写入 IOMedia `UUID`。
- `REF refer/IOStorageFamily/IOMedia.h:146-155 9d3ba12296319ac7d37923e633a7ea8ef3e74e64`：IOMedia UUID 属性是 OSString。

### 2.3 Matching dictionary ownership (mandatory)

本设计选用与 `IOFindBSDRoot()` 相同的 `waitForService()` 兼容模式，以便审计能明确看到 consumed reference 的配对：

```cpp
matching->retain();
service = IOService::waitForService(matching, &timeout);
// waitForService() consumes the retained matching reference.
matching->release();  // releases the original construction reference exactly once.
```

`waitForService()` 的契约明确写着会消费 matching 的一份引用，并返回未 retain 的 service；其实现会 `matching->release()`，并释放内部暂存的 result。`IOFindBSDRoot()` 在调用前先 `matching->retain()`，调用后再释放原始引用。v2 必须复制这个 ownership 结构，不能把 `waitForService()` 改成“调用后再无条件 release”而不先 retain。

**依据：**

- `REF iokit/IOKit/IOService.h:800-820 494ffe1c29d37ca720c37328feb83069c9641b67`：`waitForService` consumes matching；`waitForMatchingService` 不消费 matching 且返回 retained service。
- `REF iokit/Kernel/IOService.cpp:4959-5002,5005-5027 494ffe1c29d37ca720c37328feb83069c9641b67`：两个 wait API 的实际返回和释放行为。
- `REF iokit/bsddev/IOKitBSDInit.cpp:610-639 494ffe1c29d37ca720c37328feb83069c9641b67`：`matching->retain()`、`waitForService()`、原始 matching release 的参考模式。

如果实现者改用 `waitForMatchingService()`，则必须改用其完整契约：matching 由 caller release，返回 service 由 caller release；不能混用两套规则。此设计的验收 fixture 以选定的 `waitForService()+retain()` 形态为准，避免再次出现 API ownership ambiguity。

### 2.4 服务和临时对象生命周期

- `uuidString` 在 `properties->setObject("UUID", uuidString)` 后立即 release；dictionary 持有自身引用。
- `properties` 在 `matching->setObject(gIOPropertyMatchKey, properties)` 后立即 release；matching 持有自身引用。
- `matching` 在 wait 结束后只释放其原始 construction reference；wait consumed 的 retain reference 不再重复释放。
- `waitForService()` 返回的 service 按 XNU 契约是未 retained。resolver 只在返回后同步读取属性和父链，不把该裸指针存入全局或跨线程；不得调用 `service->release()`。若未来需要跨异步边界或保存到 mount 状态，改用 `waitForMatchingService()` 并明确 retain/release。
- `getParentEntry(gIOServicePlane)` 返回的 parent 也是未 retained 的短期指针；每次循环只读取其属性并马上继续，不保存 parent，也不额外 release。

**依据：**

- `REF iokit/IOKit/IOService.h:812-820 494ffe1c29d37ca720c37328feb83069c9641b67`：waitForMatchingService 返回 retained service 的对照契约。
- `REF iokit/Kernel/IORegistryEntry.cpp:1600-1628 494ffe1c29d37ca720c37328feb83069c9641b67`：`getParentEntry()` 通过 copy/retain/release 后返回未 retained parent。
- `REF iokit/Kernel/IOPolledInterface.cpp:449-486 494ffe1c29d37ca720c37328feb83069c9641b67`：matching/iterator/object retain 与 release 的真实 IOKit 模式。

### 2.5 直接匹配后的校验顺序

匹配 service 后必须按固定顺序检查，所有失败均返回 0：

1. `service != NULL`，并且 `service->metaCast("IOMedia")` 成功；
2. `UUID` 属性是 `OSString`，且与输入 `uuid` 完全相等；
3. `Whole` 属性是 `OSBoolean` 且为 `kOSBooleanFalse`；属性缺失、错误类型或 `kOSBooleanTrue` 都失败；
4. `Content` 属性是 `OSString` 且等于 `Apple_APFS`；
5. 父链最多 8 层，找到 `Whole=true` 的祖先；到达 null 或超过上限仍未找到则失败；
6. `kIOBSDNameKey`、`kIOBSDMajorKey`、`kIOBSDMinorKey` 均存在且类型正确；
7. `/dev/<bsd-name>` 完整放入 caller buffer，`makedev(major, minor)` 不能是 `NODEV`，也不接受 `(0,0)` 作为真实 Data 设备；
8. 写出结果并返回 1。

顺序把匹配身份、卷类型、拓扑和 BSD 设备闭包分开，任何一项失败都不会落入另一个卷。`Whole`/`Content` 属性使用字面值是有意选择：v2 的目标源树没有可安全链接的 `IOMedia` 类依赖，而这些键和类型由参考 IOStorageFamily 明确给出。

**依据：**

- `REF refer/IOStorageFamily/IOMedia.h:43-58,146-179 9d3ba12296319ac7d37923e633a7ea8ef3e74e64`：Content/UUID/Whole/Writable 属性的类型和语义。
- `REF refer/IOStorageFamily/IOMedia.cpp:1338-1370 9d3ba12296319ac7d37923e633a7ea8ef3e74e64`：IOMedia 初始化这些属性。
- `REF iokit/bsddev/IOKitBSDInit.cpp:654-689 494ffe1c29d37ca720c37328feb83069c9641b67`：BSD identity 读取和 `makedev` 参考流程。
- `REF iokit/Kernel/IORegistryEntry.cpp:1618-1628 494ffe1c29d37ca720c37328feb83069c9641b67`：父链访问的生命周期和返回语义。
- `REF refer/IOStorageFamily/IOGUIDPartitionScheme.cpp:667-704 9d3ba12296319ac7d37923e633a7ea8ef3e74e64`：partition media 的 Whole、Content hint 和 UUID 写入。

### 2.6 等待、超时、重复调用与并发

- 等待使用与 root 路径一致的 `ROOTDEVICETIMEOUT`（Release 60 秒，Debug 120 秒）；超时返回 0，caller 的既有 `panic-before-launchd` 策略负责 fail-closed。
- v2 resolver 不写全局 boot resource、不修改 `IOResources`、不缓存 service 指针、不使用静态 scratch；因此重复调用只会重新匹配同一个 UUID，不会累积资源副作用。
- 并发调用必须是只读 IOKit 查询；每个调用拥有自己的 matching/properties/string/stack buffers。resolver 不提供“第一个调用成功、后续调用跳过”的隐式状态。
- mount wrapper 仍需单独做幂等策略：若 `/private/var` 已挂载且实际 `dev_t`、APFS 类型、可写状态都匹配，第二次调用返回成功；若已挂载到不同 device、只读或非 APFS，返回错误并触发 caller panic。不得无条件重复 mount 同一路径。
- 当前仓库没有可靠的 stock userspace `/private/var` owner 证据；因此该幂等规则是 Y35A HACK 的安全边界，不是 stock iOS 12 兼容性声明。

**依据：**

- `REF iokit/bsddev/IOKitBSDInit.cpp:45-50,441-444,610-635 494ffe1c29d37ca720c37328feb83069c9641b67`：ROOTDEVICETIMEOUT 和失败重试/等待形态。
- `REF bsd/kern/kern_exec.c:5217-5239,5360-5417 494ffe1c29d37ca720c37328feb83069c9641b67`：launchd exec caller 的 pre-exec 时点。
- `NONE-FOUND private-var userspace mount owner query scope supplied xnu-ios12/xnu-current/DarwinBoot sources`：幂等规则不能伪装成 stock owner 证据。

## 3. v2 草稿 patch 文本（仅设计草稿，不是可应用 `.patch`）

以下代码块是给后续实现者的**语义草稿**。它必须在新的 patch 中按精确 XNU 4903 上下文重新生成 hunk、计数、SHA 和 source provenance；本轮不写入 `.patch`，也未执行 apply/build/test。

```diff
--- a/iokit/bsddev/IOKitBSDInit.cpp
+++ b/iokit/bsddev/IOKitBSDInit.cpp
@@
-/* v1: publish boot-uuid; IOUUIDMatching(); waitForService();
- *      service->getProperty("boot-uuid-media"); */
+/* v2: directly match the GPT partition IOMedia UUID.  Do not publish or
+ * read boot-uuid/boot-uuid-media; those are root-resource protocol fields. */
 #if defined(XNU_Y35A_STORAGE_FALLBACK) && XNU_Y35A_STORAGE_FALLBACK
 extern "C" int
 native_y35a_resolve_apfs_volume(const char *uuid, dev_t *device,
     char *devicePath, size_t devicePathSize)
 {
-    /* v1 body removed: resource matching and boot-uuid-media dereference. */
+    if (!uuid || !device || !devicePath || devicePathSize == 0) return 0;
+    *device = NODEV;
+    devicePath[0] = 0;
+
+    OSDictionary *matching = IOService::serviceMatching("IOMedia");
+    if (!matching) return 0;
+    OSDictionary *properties = OSDictionary::withCapacity(1);
+    OSString *uuidString = OSString::withCString(uuid);
+    if (!properties || !uuidString) {
+        if (uuidString) uuidString->release();
+        if (properties) properties->release();
+        matching->release();
+        return 0;
+    }
+    properties->setObject("UUID", uuidString);
+    uuidString->release();
+    if (!matching->setObject(gIOPropertyMatchKey, properties)) {
+        properties->release();
+        matching->release();
+        return 0;
+    }
+    properties->release();
+
+    mach_timespec_t timeout = { ROOTDEVICETIMEOUT, 0 };
+    matching->retain();
+    IOService *service = IOService::waitForService(matching, &timeout);
+    /* waitForService consumed the retained reference; this releases only the
+     * original construction reference, exactly like IOFindBSDRoot. */
+    matching->release();
+    if (!service || !service->metaCast("IOMedia")) return 0;
+
+    OSString *volumeUUID = OSDynamicCast(OSString,
+        service->getProperty("UUID"));
+    if (!volumeUUID || strcmp(volumeUUID->getCStringNoCopy(), uuid) != 0)
+        return 0;
+    OSBoolean *whole = OSDynamicCast(OSBoolean,
+        service->getProperty("Whole"));
+    if (whole != kOSBooleanFalse) return 0;
+    OSString *content = OSDynamicCast(OSString,
+        service->getProperty("Content"));
+    if (!content || strcmp(content->getCStringNoCopy(), "Apple_APFS") != 0)
+        return 0;
+
+    bool foundWhole = false;
+    IORegistryEntry *parent = service;
+    for (unsigned int depth = 0; depth < 8 && parent; depth++) {
+        parent = parent->getParentEntry(gIOServicePlane);
+        if (parent && OSDynamicCast(OSBoolean,
+            parent->getProperty("Whole")) == kOSBooleanTrue) {
+            foundWhole = true;
+            break;
+        }
+    }
+    if (!foundWhole) return 0;
+
+    OSString *bsdName = OSDynamicCast(OSString,
+        service->getProperty(kIOBSDNameKey));
+    OSNumber *bsdMajor = OSDynamicCast(OSNumber,
+        service->getProperty(kIOBSDMajorKey));
+    OSNumber *bsdMinor = OSDynamicCast(OSNumber,
+        service->getProperty(kIOBSDMinorKey));
+    if (!bsdName || !bsdMajor || !bsdMinor) return 0;
+    char bsdPath[64];
+    int pathLength = snprintf(bsdPath, sizeof(bsdPath), "/dev/%s",
+        bsdName->getCStringNoCopy());
+    if (pathLength < 0 || (size_t)pathLength >= sizeof(bsdPath) ||
+        (size_t)pathLength >= devicePathSize) return 0;
+    strlcpy(devicePath, bsdPath, devicePathSize);
+    *device = makedev(bsdMajor->unsigned32BitValue(),
+        bsdMinor->unsigned32BitValue());
+    if (*device == NODEV ||
+        (bsdMajor->unsigned32BitValue() == 0 &&
+         bsdMinor->unsigned32BitValue() == 0)) {
+        *device = NODEV;
+        devicePath[0] = 0;
+        return 0;
+    }
+    return 1;
 }
 #endif
```

The existing `kern_exec.c` mount function and `load_init_program()` callsite remain semantically unchanged for v2, except that the resolver declaration now points to the direct-IOMedia implementation and any future idempotence preflight must be separately reviewed:

```diff
--- a/bsd/kern/kern_exec.c
+++ b/bsd/kern/kern_exec.c
@@
 extern int native_y35a_resolve_apfs_volume(const char *, dev_t *, char *, size_t);
 /* native_y35a_mount_data_before_launchd() keeps the existing
  * y35a-data-uuid -> resolver -> mount("apfs", "/private/var") ->
  * dev_t/filesystem/read-write verification contract. */
```

**草稿限制：** `properties->setObject()`/`matching->setObject()` 返回值、`metaCast` 可见性、`NODEV`/`makedev` 类型和 exact include closure 必须在 CI exact-source/build 中确认；本段不宣称可直接 `git apply`。若最终实现选择 `waitForMatchingService()`，必须同步改变所有 ownership 代码和 linked-gate contract，不可只替换函数名。

## 4. Source gate 与 linked gate 的新契约

### 4.1 Source gate 必须拒绝 v1 残留

对应用后的 `IOKitBSDInit.cpp`，必须要求：

- 出现 `serviceMatching("IOMedia")`、`gIOPropertyMatchKey`、`properties->setObject("UUID"` 或等价的 UUID property dictionary 构造；
- 出现 direct `waitForService`/`waitForMatchingService`，并能证明匹配字典的 ownership 形态；
- 出现直接读取 `UUID`、`Content`、`Whole`、`getParentEntry(gIOServicePlane)`、BSD name/major/minor；
- 不出现 `IOUUIDMatching()`、`resourceMatching("boot-uuid-media")`、`getProperty("boot-uuid-media")`、`publishResource("boot-uuid"` 或 v1 的 `service->getProperty("boot-uuid-media")`；
- 对 `waitForService()` 必须要求 preceding `matching->retain()` 与 post-call 单次原始 release；对 `waitForMatchingService()` 必须要求 matching release 与 returned service release 的另一套完整契约，禁止混合形态；
- source-wide inventory 记录 `boot-uuid-media` reader/writer 状态，但 v2 的通过条件是不依赖该资源，而不是补一个新的隐式 publisher。

**依据：**

- `REF iokit/bsddev/IOKitBSDInit.cpp:211-215,468-479,550-581 494ffe1c29d37ca720c37328feb83069c9641b67`：必须移除的 v1 root-resource 读写协议。
- `REF iokit/IOKit/IOService.h:286-297,800-820 494ffe1c29d37ca720c37328feb83069c9641b67`：property match 与两种 wait ownership 契约。
- `REF iokit/bsddev/IOKitBSDInit.cpp:610-635 494ffe1c29d37ca720c37328feb83069c9641b67`：retain-before-consumed-wait 的正对照。

### 4.2 Linked gate 必须验证的调用图

最终 Mach-O 上继续使用既有 linked-gate 蓝图，但 Data resolver witness 更新为：

```text
load_init_program
  -> PE_parse_boot_argn("y35a-data-mount", ...)
  -> native_y35a_mount_data_before_launchd
       -> PE_parse_boot_argn("y35a-data-uuid", ...)
       -> native_y35a_resolve_apfs_volume
            -> serviceMatching("IOMedia")
            -> IOPropertyMatch(UUID)
            -> waitForService + matching retain/release witness
            -> UUID/Content/Whole/BSD/parent-chain predicates
       -> mount("apfs", "/private/var")
       -> actual dev_t == selected && APFS && !MNT_RDONLY
  -> success: original launchd selection/exec
  -> failure: panic before any launchd exec successor
```

必须拒绝：

- resolver 仍通过 `_IOUUIDMatching`、`boot-uuid-media` 或 `IOResources` 间接取 volume；
- `waitForService` 后没有 preceding retain，或出现两次 post-call release；
- mount callsite 出现在 launchd exec 之后；
- `UUID` 字符串正确但 resolver 没有 direct `IOMedia` property match；
- resolver 只检查 UUID，跳过 `Content`、`Whole`、parent whole-media 或 BSD identity；
- 同一 UUID 的错误设备、readonly mount、非 APFS mount 通过成功边。

## 5. 正例、负例与后续验证

### 5.1 正例

最小正例必须展示：

- 一个已注册、非 whole、`UUID == input`、`Content == Apple_APFS` 的 partition IOMedia；
- 父链中在边界内存在 `Whole=true` ancestor；
- BSD name/major/minor 完整且生成非 `NODEV`；
- matching dictionary 的 retain/consume/release 计数为 construction +1、temporary retain +1、wait consume -1、final original release -1；
- mount wrapper 成功后 actual `dev_t`/APFS/read-write 三项一致；
- linked CFG 从成功边到 launchd、失败边到 panic，且不依赖 `boot-uuid-media`。

### 5.2 必须 fail-closed 的负例

| 负例 | 构造 | 期望行为 | linked/source gate 区分 |
| --- | --- | --- | --- |
| 错 UUID | IOMedia 有另一个 UUID | 等待到 timeout，返回 0，caller panic；不选择近似设备 | `IOPropertyMatch(UUID)` 与输入流必须相等；无 fallback matcher |
| timeout | 没有匹配 IOMedia 在 timeout 内注册 | 返回 0；不继续 launchd | wait branch 到 caller failure/panic，按 timeout witness 拒绝成功边 |
| Content 错 | UUID 对但 Content 为 HFS/未知 | resolver 返回 0 | `Content == Apple_APFS` predicate 必须在 direct service 上 |
| Whole=true | UUID 对但匹配对象是 whole disk | 返回 0 | `Whole == false` predicate 必须存在 |
| 无 whole ancestor | UUID/Content 对但父链 bounded walk 找不到 Whole=true | 返回 0 | parent loop bound 和 `foundWhole` failure edge 必须存在 |
| BSD identity 缺失 | 缺 name、major 或 minor | 返回 0 | 三字段类型检查和 no-device edge 必须存在 |
| UUID duplicate | 两个 IOMedia 使用同一 UUID（损坏 fixture） | 后续实现应枚举并拒绝 count != 1；若当前实现只 wait 一个，必须标 `UNVERIFIED`，不得宣称唯一性 | source/linked gate 必须记录是否有 duplicate-count 证据 |
| matching 释放过多 | 删除 retain 或在 wait 后 release 两次 | gate 拒绝；不能进 build | source fixture 查 ownership 与 `IOService.h` consumed contract |
| matching 泄漏 | 保留 temporary retain 未消费或漏掉 original release | gate 拒绝；不能把 leak 当可接受 | source fixture 计数必须闭合 |
| 重复/并发 resolver | 同一 UUID 并行调用 | 每次独立、无 resource mutation；mount 层按 idempotence 处理 | 无 static cache/publishResource；call graph 不得有全局一次性旁路 |
| 已挂载不同设备 | `/private/var` 已是另一 dev_t | mount wrapper 返回错误并 panic，不覆盖现有挂载 | actual `dev_t == selected` 必须支配 success |

`UUID duplicate` 的确切实现方式需要后续人工裁决：GPT 规范要求 UUID 唯一，但当前 XNU `waitForService` 只返回一个匹配服务。若 v2 要把“唯一性”作为硬合同，应采用 `getMatchingServices()`/iterator 计数或等价的通知窗口，再为 iterator/object ownership 另写 source contract。

**依据：**

- `REF iokit/IOKit/IOService.h:822-834 494ffe1c29d37ca720c37328feb83069c9641b67`：`getMatchingServices` iterator 的 API 语义。
- `REF iokit/Kernel/IOPolledInterface.cpp:449-486 494ffe1c29d37ca720c37328feb83069c9641b67`：iterator 取对象、retain 对象、release iterator 的正例。
- `REF refer/IOStorageFamily/IOGUIDPartitionScheme.cpp:696-704 9d3ba12296319ac7d37923e633a7ea8ef3e74e64`：正常 GPT partition UUID 来源；重复 UUID 属于负例 fixture，不是正常 GPT 合同。

## 6. 与现有 mount caller 的集成边界

v2 resolver 只替换 `IOKitBSDInit.cpp` 中的 volume discovery；`kern_exec.c` 的 mount payload、`/private/var` 目标、post-mount `dev_t`/filesystem/read-only 验证和 launchd 前 panic 策略必须保持可审计。当前调用顺序仍是：

```text
bsd_autoconf < vfs_mountroot < vm_init_before_launchd
  < y35a-data-mount guard < v2 resolver < mount("apfs", "/private/var")
  < launchd exec
```

Data mount 继续是 Y35A opt-in HACK；没有 userspace/stock source 证据就不能改成默认行为。若未来证据表明 launchd 或其他 userspace owner 已负责 Data mount，则该 profile 必须关闭 kernel mount，避免 double-mount，而不是继续叠加。

**依据：**

- `REF bsd/kern/bsd_init.c:850-851,925-955,1046-1073 494ffe1c29d37ca720c37328feb83069c9641b67`：root mount、bootstrap、launchd caller 顺序。
- `REF bsd/kern/kern_exec.c:5360-5417 494ffe1c29d37ca720c37328feb83069c9641b67`：launchd path search/exec。
- `NONE-FOUND stock Data mount owner query scope supplied source roots`：不得声称 userspace owner 已被源码证明。

## 7. 实现前人工/后续裁决清单

1. **Duplicate UUID 策略：** 是否把 matching service 数量必须等于 1 作为 v2 硬合同；若是，选择 iterator/count 的等待窗口并补 ownership 设计。当前草稿在唯一 GPT UUID 正常假设下等待单 service，并将 duplicate 标 `UNVERIFIED`。
2. **`waitForService` versus `waitForMatchingService`：** 本设计选择前者并显式 `matching->retain()`，以满足与 `IOFindBSDRoot()` 对齐的要求；若实现选择后者，必须重写 source/linked ownership contract。
3. **Content 时点：** GPT partition content hint 在 launchd 前是否稳定为 `Apple_APFS` 仍需对目标 APFS provider/IOStorage 版本做 source/CI 验证；不能仅凭字符串 gate 通过。
4. **Mount 幂等：** 是否在 `native_y35a_mount_data_before_launchd` 内先检查现有 `/private/var`，以及已挂载同设备时返回成功的精确 vnode contract，需要另一个 source design/negative fixture。
5. **UUID spelling：** package/boot-arg 生成必须与 `uuid_unparse()` 的大小写和连字符格式完全一致；当前 v1 的 `strcmp` 约束保留。`REF refer/IOStorageFamily/IOGUIDPartitionScheme.cpp:696-700 9d3ba12296319ac7d37923e633a7ea8ef3e74e64`。
6. **Stock ownership：** 需要匹配 iOS 12 launchd/early-boot userspace source 或 runtime trace，才能决定是否最终移除 kernel pre-launchd HACK；当前 `NONE-FOUND` 不能升级为 stock 结论。

## 8. 后续 gate、pin 与停止条件

本设计完成后仍不得立即修改 verifier/pin。下一步应是：

1. 人工确认第 7 节中影响实现的决策，尤其 duplicate UUID、Content 时点与 mount 幂等；
2. 生成新的 v2 patch 和 source contract，先在 Actions 做 exact-source apply；
3. 运行 source gate，确认无 v1 `boot-uuid-media` 残留、ownership 闭合、direct IOMedia UUID matching 和所有 fail-closed predicates；
4. 修改 linked verifier/fixture/manifest/package consumer，并从同一 SHA 的 source-hash-audit artifact 一次性刷新受影响 pins；
5. 在 Actions 取得 native build、linked Mach-O 和 negative controls；缺少 candidate/final raw 时写 `UNVERIFIED`，不写 runtime qualification；
6. 保持 `runtime_qualified=false`、`device_run_allowed=false`，直到 package/probe/runtime 证据独立闭合。

本轮只写本设计文件；未修改任何既有文件，未写 `.patch`，未运行本机测试、构建、verifier、apply-check、diff-check、fetch、commit、push 或设备命令。

## 9. 参考索引

- `REF iokit/IOKit/IOService.h:286-297,800-834 494ffe1c29d37ca720c37328feb83069c9641b67`：IOPropertyMatch、wait API、iterator API。
- `REF iokit/IOKit/IOKitKeys.h:72-80 494ffe1c29d37ca720c37328feb83069c9641b67`：matching key constants。
- `REF iokit/bsddev/IOKitBSDInit.cpp:584-639 494ffe1c29d37ca720c37328feb83069c9641b67`：直接 IOMedia matching、root wait、matching retain。
- `REF iokit/bsddev/IOKitBSDInit.cpp:654-689 494ffe1c29d37ca720c37328feb83069c9641b67`：BSD identity extraction。
- `REF iokit/Kernel/IOService.cpp:4959-5027,5790-5900 494ffe1c29d37ca720c37328feb83069c9641b67`：wait implementation and IOPropertyMatch comparison.
- `REF iokit/Kernel/IORegistryEntry.cpp:1600-1628 494ffe1c29d37ca720c37328feb83069c9641b67`：parent lifecycle.
- `REF iokit/Kernel/IOPolledInterface.cpp:449-486 494ffe1c29d37ca720c37328feb83069c9641b67`：iterator/object ownership pattern.
- `REF refer/IOStorageFamily/IOMedia.h:43-58,146-179 9d3ba12296319ac7d37923e633a7ea8ef3e74e64`：IOMedia property contracts.
- `REF refer/IOStorageFamily/IOGUIDPartitionScheme.cpp:628-704 9d3ba12296319ac7d37923e633a7ea8ef3e74e64`：GPT partition UUID and Whole/Content setup.
- `REF bsd/kern/bsd_init.c:925-955,1046-1073 494ffe1c29d37ca720c37328feb83069c9641b67`：root/launchd order.
- `REF bsd/kern/kern_exec.c:5340-5417 494ffe1c29d37ca720c37328feb83069c9641b67`：launchd exec path.
- `NONE-FOUND boot-uuid-media publisher query scope xnu-ios12/repo tracked kernel sources at 494ffe1c29d37ca720c37328feb83069c9641b67`：v1 resource dependency has no demonstrated kernel writer.
- `NONE-FOUND stock Data mount owner query scope supplied XNU/DarwinBoot/reference source roots`：do not claim stock userspace behavior.

## 10. 更正记录（2026-12-02，board #138）

日期：2026-12-02  
范围：仅更正本设计稿中关于 mount 调用路径与 pre-launchd 门槛的表述；不是可应用 patch，不代表 source/build/linked/runtime 已通过。

### 10.1 更正内容

1. **当前 resolver 调用的是 KPI `mount()`。** 因此 `vfs_syscalls.c:731` 处 `kernelmount` 返回 `EINVAL` 的路径**不适用**于当前 resolver；前文如有把该 EINVAL 当作当前阻断条件的表述，以本节为准。
2. **真实的 pre-launchd 门槛有两个：**
   - `/dev/<bsdName>` 在 mount 时已经作为 `VBLK` 节点存在；
   - first-exec credential 为 uid 0。

### 10.2 仍为 UNVERIFIED

- `UNVERIFIED`：snapshot 状态。
- `UNVERIFIED`：`Content` 的时点与取值（launchd 前是否稳定为 `Apple_APFS`）；与第 7 节第 3 项一致，不得升级为结论。
- `UNVERIFIED`：runtime owner（谁在运行时负责 Data mount）；与第 7 节第 6 项一致，不得升级为 stock 结论。

### 10.3 边界

本更正只改动本设计文件；未修改任何其他文件，未运行本机 build/test/apply-check。`runtime_qualified=false`、`device_run_allowed=false` 保持不变。
