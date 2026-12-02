# 独立证据审计：Data resolver v1b（提交 f8638111 / 89a98edc，run 46786392071）

审计者：audit（独立裁决者）
时间：2026-12-02T01:23Z 至 01:29Z
工作树：`/Users/lingion_k/unixnu-ci-package-worktree`，分支 `codex/unixnu-ci-package-v2`
参考仓库：`xnu-ios12` HEAD `494ffe1c29d37ca720c37328feb83069c9641b67`（本地路径见 `REFERENCES.md`），`refer/IOStorageFamily`（无 commit 记录，只按文件行号引用）

本机只执行了只读 Git（`git log`、`git show`、`git status --short --branch`、`git rev-parse`、`git show <sha>:<path>`）、`gh api`、`gh run view`、文件读取和进程表读取。没有运行测试、构建、`git apply --check`、`git diff --check`、verifier、fetch、pull、commit、push，没有接触设备、USB、fastboot、adb、串口或 TF 卡。所有 Actions 结论都来自 `gh run view --log` 和 `gh api` 读到的原始日志。

---

## 0. 审计对象身份

| 项 | 值 | 证据 |
| --- | --- | --- |
| f8638111 | `f863811188df45fca8e5226fb01b802983be9353`，父 `9906710b`，作者 `lingion <lingion@hrbeu.edu.cn>`，2026-12-02T09:18:08+08:00 | `git log` |
| 89a98edc | `89a98edc5c846a28a4eb1d0967763f08d22fce9a`，父 f8638111，2026-12-02T09:20:13+08:00，是 `HEAD` 且等于 `origin/codex/unixnu-ci-package-v2` | `git log`、`git show`、`git status --short --branch` |
| run 46786392071 | workflow `Y35A CI RAM-boot package`，event `push`，headSha 89a98edc，`conclusion=success`，只有 `validate` job（ID 143137341888）执行；`package`、`tf-apfs-*`、`data-apfs-seed`、`combined-*`、`prelink-diagnostic` 共 8 个 job 全部 `skipped` | `gh run view --json`、`gh api .../jobs` |
| run 46786142281 | 同 workflow，event `push`，headSha f8638111，`validate` job ID 143136476040 `success`，其余 8 个 job `skipped` | `gh api`、`gh run view --json jobs` |

---

## 1. 逐条裁决

### 声称 1：Data resolver v1b 去掉了 IOMedia 类依赖，改用 `getProperty("Whole"/"UUID"/"Content")` 与 `getParentEntry`

**裁决：CONFIRMED（仅就文本事实而言）**

证据（`git show f8638111 -- patches/xnu/native-y35a-data-mount-v1.patch`）：

- 文件 184 行里没有 `IOMedia`、`IOKit/storage/IOMedia.h`、`isWhole()`、`OSDynamicCast(IOMedia` 任何一处。
- patch 第 43-66 行新增：`OSDynamicCast(OSBoolean, volume->getProperty("Whole"))`、`OSDynamicCast(OSString, volume->getProperty("UUID"))`、`strcmp(volumeUUID->getCStringNoCopy(), uuid)`、`parent->getParentEntry(gIOServicePlane)` 循环最多 8 层、`OSDynamicCast(OSBoolean, parent->getProperty("Whole")) == kOSBooleanTrue`。
- 原 Codex 版本（`reboot-checkpoints/.../native-y35a-data-mount-v1.codex-uncommitted.patch`，以及 HEAD~2 `9906710b` 里的已提交版本）只有 `getProperty("Content")`、`kIOBSDNameKey/Major/Minor`，没有 Whole/UUID/父链约束。v1b 确实是新增约束，不是改名。

边界：这只确认源码文本。补丁是否能编译、链接、是否在运行时正确执行，见第 2 节和第 3 节。

### 声称 2：Actions 日志 `Resolve fallback v3 pins…` 步骤打印 `ok:true`，意味着 9 个 patch 在精确 XNU 494ffe1c 上 apply 成功且新增字符串约束通过

**裁决：CONFIRMED（限定范围）；但 run 46786392071 不是 package 构建，只是 validate**

证据（run 46786392071，job 143137341888，step 6 `Resolve fallback v3 pins or apply the exact XNU source chain`，日志行 472-487）：

- 步骤命令：`python scripts/ci/verify_r208_fallback_v3_source.py --manifest ci/native-build-manifest.r208-fallback-v3.json --repo-root .`（行 474-476）。
- 输出 JSON（行 487，时间 01:20:41.38Z）：`"ok": true`、`"source_commit": "494ffe1c29d37ca720c37328feb83069c9641b67"`、`"data_mount_status": "source-bound-native-candidate"`、`"source_provenance_sha256": "64154f64f6ec3e6d649fed080825c7f8aa99dac9636dc8e1b8730b5324221e33"`、`"ordered_xnu_patches"` 恰好 9 项（`0003-kernel-personalities`、`0005-qcom-sdcc-personality`、`0006-qcom-sdcard-personality`、`local-availability`、`tf-emmc-root-fallback-v3`、`prelink-abi-v1`、`phase-a-amfi-pid1`、`apfs-preroot-provider-v2`、`data-mount-v1`）、`"device_run_allowed": false`。
- 脚本路径（`scripts/ci/verify_r208_fallback_v3_source.py`，HEAD 89a98edc）：第 46-60 行只在 `phase_a.status == "pin-audit-pending"` 时走 predictor 分支并返回 `exact_source_apply: not-run`；89a98edc 的 manifest 已是 `phase-a-hack-source-bound`，所以走第 61 行以后的主路径。第 153-159 行克隆 XNU、fetch、checkout、`rev-parse HEAD` 并断言等于 `source_ref`。第 160-162 行对每个 xnu-source patch 先 `git apply --check` 再 `git apply`，任一失败 `run()` 直接 `SystemExit`（第 13-20 行）。第 178-196 行是 v1b 新增的 10 个必须出现串和 3 个禁止出现串。第 236-257 行只有全部通过才打印 `"ok": true`。
- 该 JSON 存在且步骤 conclusion=success（`gh api .../jobs` step 6 `success`），所以 `ok:true` 的含义确实是：9 个 patch 在 494ffe1c 上 apply 通过，且 patch 后的 `IOKitBSDInit.cpp` 含 10 个必须串、不含 3 个禁止串。

限制（必须同时记录）：

- 这是 apply 和字符串存在性检查。它不编译、不链接、不证明 C++ 语义正确，不证明 `boot-uuid-media` 在 launchd 前能被匹配到。第 3 节列出源码级问题。
- run 46786392071 的 `package` job 条件是 `needs.validate.outputs.native_run_id != ''`（`.github/workflows/y35a-ci-package.yml:717`），而 `Resolve successful native run` step（15）在 push 事件下 skipped，所以 `package` 及其后 7 个 job 全部 skipped。这个 run 没有产生任何 kernel、package 或 TF/APFS 产物。把它描述为"package run"会误导；它是 validate-only run。
- 第 3 节的 C++ 语义问题不在 verifier 的字符串检查范围内，`ok:true` 对这些问题不提供任何证据。

### 声称 3：三组 pin 值是从 run 46786142281 的 `expected_pins` 原样抄入

**裁决：CONFIRMED**

证据对照：

| 键 | run 46786142281 `expected_pins`（validate job 143136476040，日志 `{"device_run_allowed": false, "exact_source_apply": "not-run", ...}` 行） | 89a98edc 写入值（`git show 89a98edc`） | 相等 |
| --- | --- | --- | --- |
| `phase_a_patch_sha256` | `ca9856c120096d64fb100865961239d06f088e29231a93561b7faf264681c49b` | manifest `phase_a_amfi.patch_sha256` 与 `patches[order 6].sha256`、provenance 同位 | 是 |
| `apfs_preroot_provider_patch_sha256` | `10b945d63c650eb4051a9b128637c5307c8b8f146a0826ac9ce63bfc492b45d7` | manifest `apfs_preroot_provider.patch_sha256` 与 `patches[order 7]`、provenance 同位 | 是 |
| `data_mount_patch_sha256` | `ca8721b7397e4fe14a76f93eb9a8983bca8c46d10ffddb7a9969f6c444eda0cd` | manifest `data_mount.patch_sha256` 与 `patches[order 8]`、provenance 同位 | 是 |
| `source_provenance_sha256` | `64154f64f6ec3e6d649fed080825c7f8aa99dac9636dc8e1b8730b5324221e33` | manifest `source_provenance_sha256` | 是 |
| `static_verifier_sha256` | `72c33e29893c9947e57d156e8cc66892fcc9c1acbc7d63c43e764c3958251169` | manifest 与 provenance `static_verification.sha256` | 是 |
| `phase_a_status` | `phase-a-hack-source-bound` | 两文件同 | 是 |
| `apfs_preroot_provider_status` | `source-bound-fail-closed-native-candidate` | 两文件同 | 是 |
| `data_mount_status` | `source-bound-native-candidate` | 两文件同 | 是 |

- run 46786142281 的 `expected_pins` 是 predictor 分支输出（f8638111 的 manifest 处于 `pin-audit-pending`，脚本第 46-60 行），且 `"exact_source_apply": "not-run"`，符合 SOP"pending 状态只预测不 apply"。
- `expected_pins` 还含 `native_manifest_sha256: 7287985c20d782506cbcdb1f0e9077488f40fbcdefe4c5654e4cd3d5306286b7`，这是预测时的 manifest 自身哈希，89a98edc 没有也无需抄入（manifest 不自引用）。
- `expected_pins` 中 `source_provenance_sha256 = 64154f64...` 是"预测的绑定后 provenance 哈希"。89a98edc 写入 provenance 后，run 46786392071 脚本第 44 行实际计算 provenance 哈希并在第 61 行比对，通过，并原样输出 `64154f64...`。这证明预测值与绑定后实际字节一致，是闭环。
- 本机未计算任何 pin 值；`ca8721b7...` 等值是否等于本地文件字节，由 run 46786392071 脚本第 134 行在 runner 上校验通过。

### 声称 4：没有设备操作

**裁决：UNVERIFIED（本机侧），Actions 侧 CONFIRMED**

- Actions 侧：run 46786392071 与 46786142281 都是 Linux `validate` job，步骤列表中没有 adb、fastboot、diskutil、hdiutil、USB、串口步骤；输出 `"device_run_allowed": false`。CONFIRMED。
- 本机侧：`ps` 显示 `adb -L tcp:5037 fork-server server`（PID 1572）自 Mon 11PM 起常驻，早于 f8638111（01:18Z）。它是残留守护进程，不是本时段设备操作的证据，但也无法从进程表证明本时段没有 adb 命令。`/tmp` 下无 y35a/unixnu 锁文件。要确认需要 shell history 或 usbmon 记录，本审计未读取。按 SOP 第 46 行，证据不足写 UNVERIFIED。

---

## 2. v1b 源码在 XNU 4903 中的 C++ 语义审查

对象：`patches/xnu/native-y35a-data-mount-v1.patch`（HEAD 89a98edc，184 行）。`REF` 均指 `xnu-ios12` 494ffe1c；`IOSF` 指 `refer/IOStorageFamily`。

### 2.1 `OSDynamicCast(OSBoolean, getProperty("Whole"))` 与 `kOSBooleanFalse` 指针比较

**合法。** `REF libkern/libkern/c++/OSBoolean.h:254,270` 声明 `extern OSBoolean * const & kOSBooleanTrue;` / `kOSBooleanFalse;`，`REF libkern/c++/OSBoolean.cpp:50-51` 定义为对静态指针的引用，`OSBoolean::withBoolean` 第 101 行只返回这两个实例。头文件注释明确写 "you can always use pointer comparison with OSBoolean objects"。`REF iokit/Kernel/IORegistryEntry.cpp:591-600` 的 `getProperty` 返回属性表中的对象，不 retain、不 copy，所以同一实例可比较。

补丁第 44-48 行：`volumeWhole != kOSBooleanFalse` 时返回 0。`Whole` 缺失时 `getProperty` 返回 `0`，`OSDynamicCast` 返回 `0`，`0 != kOSBooleanFalse` 为真，返回 0。这是 fail-closed，正确。只有属性恰好是 `kOSBooleanFalse` 才通过，等价于 `isWhole() == false`。

### 2.2 `getProperty("UUID")`、`"Content"` 与 `IOUUIDMatching` 的来源

- `IOSF IOMedia.h:58` `#define kIOMediaContentKey "Content"`，`:155` `#define kIOMediaUUIDKey "UUID"`，`Whole` 键同理（`kIOMediaWholeKey "Whole"`）。字符串字面值一致。
- `UUID` 只由 `IOSF IOGUIDPartitionScheme.cpp:697-700` 对 GPT 分区 `setProperty(kIOMediaUUIDKey, uuid)`，值是 `uuid_unparse` 的小写带连字符形式。补丁第 51 行 `strcmp(volumeUUID->getCStringNoCopy(), uuid)` 要求 boot-arg `y35a-data-uuid` 与之完全同形（大小写、连字符）。boot-arg 由 `PE_parse_boot_argn("y35a-data-uuid", dataUUID, 64)` 读入（patch 第 106 行），不做归一化。若用户给的 UUID 大写或无连字符，直接不匹配。这是使用约束，不是 bug，但 package 侧生成的 UUID 格式必须对齐。
- `Content` 在 `IOSF IOMedia.cpp:1338` 初始化时取 `contentHint`，`:1360` 可被客户端覆盖。APFS 卷的 `Content` 由 APFS kext 或 diskarbitrationd 写为 `Apple_APFS`。在 launchd 之前 diskarbitrationd 没有运行，`Content` 只能是 partition scheme 给的 hint；`IOGUIDPartitionScheme` 把 GPT 分区类型 GUID 映射为 content hint，`Apple_APFS` 的 GUID `7C3457EF-0000-11AA-AA11-003065430000`（iOS 12 使用）是否映射到字符串 `Apple_APFS` 取决于 `IOGUIDPartitionScheme` 内的表或 `IOFDiskPartitionScheme`/kext 的贡献，本审计没有在 `refer/` 中读到该映射表，标 **UNVERIFIED**。若 launchd 前 `Content` 不等于 `Apple_APFS`，resolver 第 75 行永远返回 0。

### 2.3 `boot-uuid-media` 资源服务取到的对象类型

**关键问题。** 补丁第 28-42 行：`matching = IOUUIDMatching()` → `IOService::waitForService(matching, &timeout)` → `service->getProperty("boot-uuid-media")` → `OSDynamicCast(IOService, ...)`。

- `REF iokit/bsddev/IOKitBSDInit.cpp:212-215` `IOUUIDMatching()` 返回 `IOService::resourceMatching("boot-uuid-media")`。`REF iokit/Kernel/IOService.cpp:5157-5163` `resourceMatching` 构造 `{IOClass = IOResources, IOResourceMatch = "boot-uuid-media"}`，匹配的是 `IOResources` 根条目（`IOService.cpp:437,1276`），不是 media。
- `REF iokit/bsddev/IOKitBSDInit.cpp:468-479`：XNU 自己只在读到 `/chosen` 的 `boot-uuid` 时 `publishResource("boot-uuid", ...)`，并把 `mediaProperty = "boot-uuid-media"`，然后 `service->getProperty(mediaProperty)`。它从不 publish `boot-uuid-media`。
- 全 XNU 搜索 `boot-uuid-media`（`iokit/ bsd/ osfmk/ pexpert/ libkern/`）只有上述 3 处读取，0 处发布。`IOSF IOMedia.cpp`、`IOMediaBSDClient.cpp` 也没有 `publishResource`。
- 所以 `boot-uuid-media` 属性在真实 Darwin 上由用户态 diskarbitrationd 写入 `IOResources`。在 `load_init_program_at_path`（launchd 之前）调用 resolver 时，这个属性不存在。`waitForService` 匹配 `IOResources` 本身是立刻成功的（`IOResources` 早已 registerService），但第 38-42 行 `getProperty("boot-uuid-media")` 返回 0，`media` 为 0，`service` 保持 `IOResources` 条目。接着第 44 行 `IOResources->getProperty("Whole")` 为 0 → `volumeWhole != kOSBooleanFalse` → 返回 0 → `native_y35a_mount_data_before_launchd` 返回 `ENOENT` → patch 第 177-179 行 `panic("Y35A Data mount before launchd failed: 28")`。
- 仓库内其它 8 个 patch 也没有 publish `boot-uuid-media`（`grep` 结果只有 fallback-v3 的 `publishResource("boot-uuid", ...)`，第 135/147 行）。

**结论：按源码语义，这个 resolver 在 launchd 之前不可能解析到任何卷，必然 panic。** 这不是编译问题，verifier 字符串检查也查不出来。要让它工作，必须有内核态代码（例如 APFS provider 或 SD 驱动）在 resolver 之前把匹配 UUID 的 IOMedia 以 `boot-uuid-media` 属性 publish 到 `IOResources`，或者 resolver 改为用 `IOService::serviceMatching("IOMedia")` 加 `IOPropertyMatchKey = {UUID = <uuid>}` 自己等待。当前仓库里没有这个 publisher。

### 2.4 `getPath` 返回值被忽略

**无实际危害，但调用本身多余。** `REF iokit/IOKit/IORegistryEntry.h:732-734`：`getPath` 在 buffer 不够或未挂载到 plane 时返回 false。补丁第 79-80 行把 registry 路径写入 `devicePath` 后，第 81-83 行立即用 `/dev/<bsdName>` 覆盖。失败时 `devicePath` 内容未定义，但随后被覆盖。`devicePathSize` 由调用者给 64（patch 第 110 行），registry 路径通常超过 64 字节，所以大概率返回 false 且 `*length` 不变，不影响后续。建议删除第 79-80 行以免误导，但不是缺陷。

### 2.5 父链循环 8 层是否合适

**偏紧，但 fail-closed。** `REF iokit/Kernel/IORegistryEntry.cpp:1619-1628` `getParentEntry` 返回第一个父节点，内部 `copyParentEntry` retain 后立即 release，返回未 retain 指针；在 `gIOServicePlane` 上父节点被子节点 retain，生命周期安全。

典型 APFS 卷在 service plane 上的祖先链：`IOMedia(slice) → IOMedia(whole) → IOBlockStorageDriver → IOBlockStorageDevice → 存储控制器驱动(本仓库 NativeSdcard) → ... → IOPCIDevice 或平台设备 → IOResources/IOPlatformExpertDevice → root`。`Whole` 属性只在两个 `IOMedia` 上存在，`whole` 在第 2 层就命中，8 层足够。循环里 `parent->getProperty("Whole")` 对非 IOMedia 节点返回 0，`OSDynamicCast` 返回 0，`== kOSBooleanTrue` 为假，继续上行。超过 8 层没找到时 `foundWholeMedia = false` → 返回 0。没有无限循环风险（每次迭代 `parent` 至少上移一层，到 root 时 `getParentEntry` 返回 0，循环条件 `parent` 为假退出）。

但注意：在 `gIOServicePlane` 上，分区 scheme（`IOGUIDPartitionScheme`）是 whole media 的子节点，slice 是 scheme 的子节点，所以 slice 到 whole 实际是 2 层，`Whole` 检查正确。

### 2.6 引用计数问题

**发现一个真实 bug：`matching` 字典被双重 release。**

- `REF iokit/IOKit/IOService.h:800-811`：`waitForService` 标注 `LIBKERN_CONSUMED`，注释写 "consumes one reference of the matching dictionary"，返回值 `LIBKERN_RETURNS_NOT_RETAINED`。
- `REF iokit/Kernel/IOService.cpp:5006-5024`：`waitForService` 实现末尾 `matching->release(); result->release();`。
- 原 `IOFindBSDRoot` 的用法 `REF iokit/bsddev/IOKitBSDInit.cpp:613,616,634`：`matching->retain();` → `waitForService(matching, &t)` → 循环结束后 `matching->release();`，净效果中性。
- 补丁第 28-34 行：`matching = IOUUIDMatching();`（返回 +1）→ `waitForService(matching, &timeout)`（内部 −1，引用归零，对象被释放）→ `matching->release();`（对已释放对象再次 release，**use-after-free / 过度释放**）。`OSDictionary` 的 `release` 在引用计数到 0 时调用 `free()`，第二次 release 会访问已回收内存并把保留计数从 0 降到 −1，行为未定义，在内核里通常表现为内存损坏或后续 panic。

**来源判定：这是继承缺陷，不是 v1b 引入的。** `9906710b:patches/xnu/native-y35a-data-mount-v1.patch` 第 31-32 行和 Codex 未提交原版第 40-41 行都是 `waitForService(matching, ...)` 紧接 `matching->release()`，没有 `retain()`。也就是说 41fed8ff 上链接成功并通过 static verifier 的 kernel 里也有这个 bug，只是从未在设备上运行到这一行。v1b 改动没有修复它。

修法：在第 33 行前加 `matching->retain();`，或删除第 34 行。

### 2.7 其它源码级观察（非缺陷，供作者参考）

- 第 22-27 行：`OSString::withCString(uuid)` → `publishResource("boot-uuid", uuidString)` → `release()`。`publishResource` 内部 `setProperty` 会 retain，`REF IOService.cpp:3740-3754`，所以 release 正确。但这会把 `IOResources` 的 `boot-uuid` 属性改写为 Data 卷的 UUID；之后 `IOFindBSDRoot` 若走 `/chosen` 路径会读到另一个值。本仓库 fallback-v3 的 root 选择不依赖这个属性（它自己 publish），影响有限，但这是全局副作用，应记录。
- 第 84-86 行 `*device = makedev(major, minor)`，`return *device != NODEV`。`NODEV` 为 `0xffffffff`（dev_t −1），`makedev(0, 0)` 等于 0 不是 NODEV，所以 major=minor=0 时会错误返回成功。`bsdMajor`/`bsdMinor` 由 `IOSF IOMediaBSDClient.cpp:597-598` 以 32 位写入，真实设备号不会同时为 0，实际风险低。
- 第 13-15 行 `extern "C" int native_y35a_resolve_apfs_volume(...)` 定义在 `IOKitBSDInit.cpp` 第 217 行之后，位于 `extern "C" {}` 块（第 37-110 行）之外，但函数本身带 `extern "C"`，链接名正确；`kern_exec.c` 第 100 行的 `extern int` 声明是 C 翻译单元，匹配。
- `ROOTDEVICETIMEOUT`（第 32 行）定义在 `IOKitBSDInit.cpp:47/49`，在同一 TU 内可见。`IOUUIDMatching` 是同 TU 的非静态函数，第 28 行调用合法。
- `struct mount_args {type, path, flags, data}`（第 123-128 行）与 `REF bsd/vfs/vfs_syscalls.c:316-323` 读取的四个字段一致。

---

## 3. 总结论

| 声称 | 裁决 |
| --- | --- |
| 1. v1b 去 IOMedia 类依赖，改用 getProperty + getParentEntry | CONFIRMED（文本事实） |
| 2. `ok:true` = 9 patch 在 494ffe1c apply 成功 + 字符串约束通过 | CONFIRMED；但该 run 是 validate-only，`package` job skipped，无任何产物 |
| 3. 三组 pin 原样抄自 run 46786142281 `expected_pins` | CONFIRMED，且 run 46786392071 实测 provenance 哈希与预测值闭环 |
| 4. 没有设备操作 | Actions 侧 CONFIRMED；本机侧 UNVERIFIED（adb fork-server 常驻，无法排除） |

源码级发现（按严重度排序）：

1. **阻断性**：`boot-uuid-media` 在 XNU 4903 中没有任何内核态 publisher（第 2.3 节）。resolver 在 launchd 前必然拿不到 media，返回 0，触发 patch 自带的 `panic`。当前 9 patch 链没有任何一个补上这个 publisher。exact-source gate 和字符串 verifier 都检测不到。
2. **真实 bug**：`matching` 字典双重 release（第 2.6 节），继承自 41fed8ff 之前，v1b 未修。
3. **使用约束**：`UUID` 字符串比较要求 boot-arg 与 `uuid_unparse` 输出同形；`Content == "Apple_APFS"` 在 launchd 前是否成立 UNVERIFIED（第 2.2 节）。
4. `getPath` 调用多余、`makedev(0,0)` 边界、`publishResource("boot-uuid")` 全局副作用：非阻断，建议清理。

建议的下一步（由作者决定，本审计不改任何文件）：

- 先解决 publisher 问题：要么在 APFS provider 或 SD 驱动里按 `y35a-data-uuid` publish `boot-uuid-media`，要么把 resolver 改成 `IOService::serviceMatching("IOMedia")` + `IOPropertyMatchKey = {UUID = uuid}` 直接等 IOMedia，并在 verifier 中加入对应的必须串和负对照测试。
- 修 `matching->retain()` 缺失。
- 给 verifier 加一条检查：patch 后的 `IOKitBSDInit.cpp` 中 `waitForService(` 前一行必须是 `matching->retain()`。
- 下一次 Actions 验证需要 `workflow_dispatch` 并提供 `native_run_id`，否则 `package` 继续 skipped。

---

## 4. 本审计执行过的命令清单（供复核）

只读 Git，每条单独调用：`git log`（3 次）、`git show --stat`（2 次）、`git show <sha>`（3 次）、`git show <sha> -- <paths>`（2 次）、`git show <sha>:<path> | grep`（1 次）、`git status --short --branch`（1 次）、`git rev-parse HEAD`（参考仓库，1 次）。
Actions：`gh run view --json`（3 次）、`gh run view --log --job`（3 次，其中 1 次因 job ID 写错返回 404 后纠正）、`gh api repos/.../actions/runs/<id>`（2 次）、`gh api .../runs/<id>/jobs`（1 次）。
文件读取：`read_file`（SOP、skill、LESSONS、verifier 脚本、patch、日志）、`grep`/`sed`/`ls`（参考仓库与工作树）。
进程：`ps aux | grep`（1 次）。
未执行：任何测试、构建、apply-check、diff --check、verifier、fetch、pull、commit、push、设备命令。未写入除本文件外的任何文件。
