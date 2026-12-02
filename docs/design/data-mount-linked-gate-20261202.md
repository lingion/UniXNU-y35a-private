# Data resolver/mount linked gate 设计

日期：2026-12-02  
候选：R208 fallback-v3，`patches/xnu/native-y35a-data-mount-v1.patch`  
状态：设计稿；不表示当前 kernel 已通过 linked gate，也不表示可运行。

## 1. 结论先行

当前 `verify_r208_native_kernel.py` 只能证明：

- provenance 声明了 Data-mount patch、patch SHA、两个符号和 `panic-before-launchd` 策略；
- `xcrun nm -g -j` 的输出集合中存在 `_native_y35a_resolve_apfs_volume` 与 `_native_y35a_mount_data_before_launchd`；
- source/apply gate 曾在精确 XNU 4903 源树上看到若干源码字符串。

它**不能**证明这两个名字在实际链接 Mach-O 中各自只定义一次、落在正确的可执行 segment、对应当前 kernel 而不是另一个输入；不能证明 mount call 位于 `load_init_program` 的 launchd exec 路径；不能证明其相对 AMFI 注册、APFS pre-root provider 和 `vfs_mountroot` 的全局顺序；不能在反汇编中证明 resolver/mount 失败分支一定先 panic 且不可到达 launchd；也不能证明两个 boot-arg 字符串各只有一个真实引用。以下 gate 必须在 CI 对**最终链接 Mach-O**执行，source gate 只作为前置条件。

还必须把两个已知的 source-level 阻断项作为 gate 输入状态，而不是被 linked-symbol 绿灯掩盖：

1. XNU 4903 内核树中 `boot-uuid-media` 只有读取点，没有内核态 publisher。当前 resolver 在 launchd 之前读取该资源，按源码语义会得到空属性并触发 panic。
2. `IOService::waitForService` 消费 matching dictionary 的引用；当前 patch 在调用后再次 `matching->release()`，存在双重释放。该缺陷在 linked gate 中应由 retain/release 证据拒绝，不能等设备运行才发现。

因此，即使新增 linked gate 全部通过，当前候选仍应保持 `runtime_qualified=false`，直到 publisher/替代匹配路径和引用计数修复得到新的 source/apply/build/linked 证据。

## 2. 已有输入和源码顺序基线

### 2.1 Data-mount patch 的源码意图

`IOKitBSDInit.cpp` 新增 resolver：发布 `boot-uuid`、调用 `IOUUIDMatching()`、等待 service、读取 `boot-uuid-media`，再检查 `Whole=false`、UUID 相等、父链中存在 `Whole=true`、`Content=Apple_APFS` 和 BSD major/minor，最后返回 `dev_t` 与 `/dev/<bsd-name>`。  
`REF iokit/bsddev/IOKitBSDInit.cpp:211-215,403-479 494ffe1c29d37ca720c37328feb83069c9641b67`

`kern_exec.c` 新增 mount 函数：读取 `y35a-data-uuid`，调用 resolver，构造 APFS `/private/var` mount 参数，调用 `mount()`，再以 vnode 的真实 device、非只读标志和 `f_fstypename == "apfs"` 做闭环验证。  
工作树 patch：`patches/xnu/native-y35a-data-mount-v1.patch:93-164`。

`load_init_program()` 在分配 scratch 后读取 `y35a-data-mount`；若启用则调用 mount 函数，任何非零返回都进入 `panic("Y35A Data mount before launchd failed: %d", error)`，成功才继续原有 launchd 选择/exec 路径。  
工作树 patch：`patches/xnu/native-y35a-data-mount-v1.patch:169-184`；原始 launchd 路径为 `REF bsd/kern/kern_exec.c:5217-5239,5360-5417 494ffe1c29d37ca720c37328feb83069c9641b67`。

### 2.2 跨阶段顺序不变量

链接后必须能在调用图和反汇编中建立以下不变量（`<` 表示先发生；不是源文件文本位置）：

```
mac_policy_initmach
  < y35a_phase_a_amfi_init / mac_policy_register(AMFI)
  < bsd_init: vfsinit
  < explicit y35a-apfs-root provider load/check (如果该 boot-arg 启用)
  < bsd_autoconf
  < vfs_mountroot (系统 root)
  < bsdinit_task: vm_init_before_launchd
  < load_init_program: y35a-data-mount guard
  < _native_y35a_mount_data_before_launchd
  < load_init_program_at_path(... /sbin/launchd 或 launchd suffix)
  < execve
```

AMFI 的参考位置是 `startup.c` 中 `mac_policy_initmach()`；当前 Phase-A patch 将注册调用放在它之后。  
`REF osfmk/kern/startup.c:629-635 494ffe1c29d37ca720c37328feb83069c9641b67`；工作树 patch：`patches/xnu/native-y35a-phase-a-amfi-pid1.patch:23-32,76-83`。

APFS pre-root provider 必须位于 `bsd_init` 的 `vfsinit()` 之后、`bsd_autoconf()` 和 `vfs_mountroot()` 之前；失败动作应在 root selection 前 fail-closed。  
工作树 patch：`patches/xnu/native-y35a-apfs-preroot-provider-v2.patch:79-98`；原始 root 顺序为 `REF bsd/kern/bsd_init.c:850-851,925-955 494ffe1c29d37ca720c37328feb83069c9641b67`。

Data mount 不应被误判为 `vfs_mountroot` 的替代实现：它发生在首次 manufactured process 的 `bsdinit_task()` 中，`vm_init_before_launchd()` 之后，`load_init_program()` 内 launchd 自执行之前。  
`REF bsd/kern/bsd_init.c:1047-1073 494ffe1c29d37ca720c37328feb83069c9641b67`。

### 2.3 当前候选的 source/provenance 绑定

manifest/provenance 当前声明：Data patch 为 order 8，两个符号为 resolver/mount，mountpoint 为 `/private/var`，filesystem 为 `apfs`，failure policy 为 `panic-before-launchd`，两个 boot args 为 `y35a-data-mount=1` 和 `y35a-data-uuid=<APFS UUID>`。  
工作树：`ci/native-build-manifest.r208-fallback-v3.json:283-350`、`ci/native-source-provenance.r208-fallback-v3.json:109-170`。

这只是候选合同；`linked_status` 仍是 `unverified`。`verify_r208_native_kernel.py` 在 535-565 行只检查 nm 名字集合，在 623-633 行只把该结果写成 artifact 字段，不能把这些字段解释成调用顺序或运行资格。

## 3. 实际 linked Mach-O 必须增加的检查

### 3.1 产物身份和 Mach-O 解析

在任何符号/反汇编检查前：

1. 用 provenance 中 kernel artifact 的完整 SHA-256 和 byte size 绑定当前文件；拒绝 provenance 自己改写后再自洽的输入，要求 artifact、native manifest、package consumer 三者的 kernel SHA 相等。
2. 解析 arm64 `MH_EXECUTE` Mach-O 的 load commands、`LC_SEGMENT_64`、`LC_SYMTAB`、`LC_DYSYMTAB`、`LC_UNIXTHREAD`。现有 `parse_macho()` 只返回 segment/address/entry，需扩展为保存 segment name、file range、VM range、protection、symbol/string-table范围。
3. 拒绝符号表越界、重复/重叠的 symbol/string table、symbol value 不落在任何 segment、符号引用落在 `__LINKEDIT` 或不可执行 segment 的情况。
4. 将反汇编输入固定为同一 Mach-O bytes；禁止从旧 kernel、旧 provenance 或手工地址复制窗口。

### 3.2 两个符号的唯一性、类型和 segment

对 `_native_y35a_resolve_apfs_volume` 和 `_native_y35a_mount_data_before_launchd` 分别执行：

- `LC_SYMTAB` 中必须恰好一个外部定义记录；不能只用 `set(nm -j)`，因为集合会吞掉重复定义。
- 记录 `n_type/n_sect/n_value`、符号大小（若工具可得）及所有别名；必须是定义而非 `U`/`ABS`/弱未定义。两个名字都应唯一指向函数入口，不能只在字符串表出现。
- 符号地址必须位于可执行、文件-backed segment（arm64 kernel 通常为 `__TEXT_EXEC`；若该构建实际使用 `__TEXT`，contract 记录实际名称并禁止落入 `__DATA`/`__LINKEDIT`）。segment 名、VM/file range、保护位、偏移和 kernel SHA 写入 linked-gate JSON。
- 函数起始地址必须 4-byte 对齐，反汇编能从该地址解码连续指令，直到下一个符号/边界；若符号大小可得，大小必须非零且不越过 segment。
- 额外检查重定位/branch target：mount 函数中的 `bl` 目标必须解析为 resolver、`mount`、`vnode_lookup` 等实际目标，不能只是同名字符串或 stub。若链接器保留同名 thunk，contract 必须同时记录 thunk 和真正 body，并要求唯一 body。

**必须拒绝的情况：**只存在一个名字但它在 `__DATA`；一个符号有两个定义；只有 undefined import；同名字符串出现在 `__cstring` 但没有函数定义；符号地址属于另一个 kernel 的旧 manifest。

### 3.3 launchd exec 路径与全局调用顺序

为 `load_init_program` 建立反汇编窗口（函数入口至所有 `return`/`panic` 分支），并解析直接/间接 branch target。通过符号、字符串 xref 和基本块 CFG 检查：

1. `PE_parse_boot_argn("y35a-data-mount", ...)` 只有一个 callsite；它的条件分支进入 Data-mount guard。
2. guard 内只有一条正常路径调用 `_native_y35a_mount_data_before_launchd`，该 callsite 位于任意 `load_init_program_at_path`/`execve` launchd 调用之前。
3. mount 返回值被测试为零/非零，成功边落入原 launchd selection loop；失败边直接到 panic block，不能跳到 `load_init_program_at_path`、`execve`、`return success` 或另一个绕过 mount 的 launchd path。
4. 对 DEBUG/DEVELOPMENT suffix 和 RELEASE `/sbin/launchd` 两条路径都检查；不能只看一个字符串分支。任何 `launchdsuffix=release` 快路径也必须位于 mount guard 之后。
5. `_native_y35a_mount_data_before_launchd` 的 resolver callsite 必须唯一，并且参数寄存器/栈布局符合声明：UUID buffer、`dev_t*`、device path buffer、size；不能只命中 call target。
6. 全局调用顺序至少输出以下 witness 地址：AMFI `mac_policy_register`、APFS provider load/check/panic、`bsd_autoconf`、`vfs_mountroot`、Data-mount guard、mount call、launchd exec。用地址排序和 caller identity 双重校验，防止同名函数在另一个 caller 中满足顺序。

参考基线：系统 root 由 `bsd_autoconf()` 后的 `vfs_mountroot()` 完成；Data mount 是之后的 launchd exec 前操作，不得被 gate 接受为 root mount 的前置调用。  
`REF bsd/kern/bsd_init.c:850-851,925-955 494ffe1c29d37ca720c37328feb83069c9641b67`。

### 3.4 两个 boot-arg 字符串各恰好一次

在最终 Mach-O 中同时做原始字节计数、`__cstring` section 计数和代码 xref 计数：

- `y35a-data-mount`：原始 NUL-terminated 字节序列恰好一次；恰好一个 `PE_parse_boot_argn` 参数引用；引用所在 CFG 是上面的 launchd guard。
- `y35a-data-uuid`：原始 NUL-terminated 字节序列恰好一次；恰好一个 `PE_parse_boot_argn` 参数引用；引用所在 CFG 是 mount 函数，且该值流入 resolver 的 UUID 参数。
- 计数必须区分字符串表重复、日志/错误字符串、测试 fixture 和真正 callsite；任意多于一次或字符串存在但无 xref 都失败。也拒绝只保留字符串而编译器将 callsite优化掉的产物。
- 额外检查两个字符串前后边界为 NUL，避免 `foo-y35a-data-mount-bar` 的子串误计数；boot-arg spelling 必须和 manifest/provenance 完全相等。

### 3.5 反汇编窗口识别 resolver 失败的 panic-before-launchd

linked gate 的 CFG witness 至少包括：

```
load_init_program entry
  -> parse y35a-data-mount
  -> call _native_y35a_mount_data_before_launchd
  -> compare returned error with zero
     success -> original launchd selection / load_init_program_at_path
     failure -> panic string "Y35A Data mount before launchd failed: %d"
              -> no successor reaching launchd exec
```

同时在 mount 函数窗口检查：

- `y35a-data-uuid` 缺失、resolver 返回失败、copyout 失败、`mount` 失败、vnode/device/readonly/filesystem 校验失败均产生非零返回；这些返回沿同一 failure edge 汇聚到 caller panic，而不是被清零、重试到 launchd 或静默继续。
- panic 字符串有且只有一个 xref，且 xref 的基本块支配所有 mount-error failure edge；不能仅凭字符串存在判定策略成立。
- success edge 必须支配 launchd exec call；failure edge 必须支配 panic/非返回调用。对 `panic` 被优化成 tail-call 或 wrapper 的情况，沿 call graph 解析到最终 non-return symbol，不能只匹配 `bl _panic`。
- 若反汇编窗口缺失、符号被内联无法恢复 caller，结果为 `UNVERIFIED`，不是通过。

## 4. gate 自身的正负对照

所有控制都使用同一份最小 Mach-O fixture/CFG parser；正对照必须是当前候选真实 linked kernel 或 producer 生成的同构 fixture。负对照必须逐个使 gate 失败并检查失败原因稳定。

| 控制 | 构造 | 必须拒绝的原因 |
| --- | --- | --- |
| 正常 | 当前 kernel：两个唯一函数定义在可执行 segment；mount guard/失败 panic/launchd success CFG 完整；两个 boot args 各一条字符串和 xref；manifest/provenance/kernel SHA 一致 | 通过 linked gate，但 `runtime_qualified=false` |
| 错顺序 | 交换 mount call 与 `vfs_mountroot`，或把 mount call 放到 `load_init_program_at_path` 之后；另一个 fixture 把 APFS provider 放到 `bsd_autoconf` 之后 | 地址排序/CFG witness 不满足全局 `<` 不变量 |
| 错符号 | 只保留 `_native_y35a_resolve_apfs_volume`，将 mount 改成近似名/undefined；或把符号放到 `__DATA` | 两个定义恰好一次、函数类型和可执行 segment 检查失败 |
| 重复符号 | 在 symtab 加第二个同名定义，或保留同名 thunk + body 且 contract 未声明 | 不得将 `nm` 集合去重后误判通过 |
| 错哈希 | 替换 kernel bytes、provenance kernel SHA、Data patch SHA、source snapshot SHA 或 manifest pin 中任一项；每次只改一项 | 完整 SHA/manifest/provenance/artifact 链不一致；不接受 provenance 自洽但与 manifest 不同 |
| 缺失败分支 | mount call 后直接无条件 `load_init_program_at_path`，或删除 error compare/panic edge | CFG 无 failure edge，违反 panic-before-launchd |
| 错 panic 归属 | 保留同样 panic 字符串，但它位于无调用关系的 dead block/另一个函数 | panic 字符串 xref 不支配 mount-error edge |
| 重复 boot arg | 在 `__cstring`/代码中复制任一 literal 或新增日志 literal | 原始字节、section、xref 计数不再恰好一次 |
| 无 boot arg xref | 保留 literal、删掉 `PE_parse_boot_argn` call | 字符串计数与 callsite 计数不一致 |
| 无内核 publisher | 保留所有 resolver/mount 字符串和符号，但 fixture/source inventory 显示 `boot-uuid-media` 只有 reader、没有 publisher | linked gate 输出 `BLOCKED/REFUTED`：source contract 不闭合，不能把符号绿灯当功能证据 |
| 双重 release | 删除 `matching->retain()`（或保留 `waitForService` 后无条件第二次 release） | retain/release 规则失败；`waitForService` 的 consumed contract 未闭合 |
| 错匹配输入 | resolver 使用错误 UUID、`Whole=true`、错误 Content、无 whole parent 或缺 BSD major/minor | resolver CFG 的每个 fail-closed predicate/return witness 缺失 |

其中“无内核 publisher”和“双重 release”不是普通 Mach-O 字符号控制，必须由 source inventory 与反汇编/调用契约联合输出；缺任何一项均为 linked gate 不可判定或阻断，不得降级成 warning。

## 5. 当前 `verify_r208_native_kernel.py` 的缺口

对应现有代码：

- `scripts/ci/verify_r208_native_kernel.py:535-540` 仅调用 `xcrun nm -g -j`；
- `:551-565` 只要求 APFS/Data 符号集合存在；
- `:592-633` 将“symbols present + source failure gate passed”写入结果；
- `:443-449` 解析 Mach-O 只验证 artifact bytes 和基础 layout；
- Data source gate 的字符串集合在 `scripts/ci/verify_r208_fallback_v3_source.py:186-200`，只检查 apply 后源码中出现/不出现若干字符串。

具体缺口：

1. 未解析 `LC_SYMTAB` 的定义/弱定义/section/segment/大小，无法查唯一性、可执行位置、重复同名或 undefined-only。
2. 未保存 Mach-O segment 名称和符号到 segment 的映射，无法证明 `__TEXT_EXEC`/`__TEXT` 与 file-backed executable 边界。
3. 未反汇编、未做 xref/CFG、未检查 mount caller 是 `load_init_program`，也未检查 call 参数/返回值比较。
4. 未检查相对 `mac_policy_register`、APFS provider、`bsd_autoconf`、`vfs_mountroot`、launchd exec 的全局顺序。
5. 未检查 `panic-before-launchd` 的 failure edge；当前字符串/源码 presence 不能证明失败不会继续到 launchd。
6. 未检查两个 boot-arg literal 的 raw/section/xref 各恰好一次，也未检查 `y35a-data-uuid` 的数据流入 resolver。
7. 未检查当前 kernel bytes 与 manifest 的 expected kernel hash 是否一致，只检查 provenance 的 self-reported artifact hash；同理 Data patch SHA 是从合同字段互相比较，没有在 linked gate 中重新建立“字节—patch—staged source—kernel”的可追溯 witness。
8. `build_y35a_ci_package.py:205-224` 只消费 `status/patch_sha/symbols/mountpoint/failure_policy`，没有要求 `required_boot_arguments`、`filesystem`、顺序 witness、segment witness 或负对照结果。
9. 没有 `boot-uuid-media` publisher inventory；也没有 `waitForService` consumed-reference 与 retain/release 检查。该遗漏正是当前候选“source strings 通过但 launchd 前必 panic/潜在 UAF”的根因。
10. 现有 `tests/test_r208_native_kernel_gate.py` 覆盖符号集合、patch staging 和 archive 负例，但没有 linked Mach-O 正例及错顺序、错符号、错哈希、缺分支、重复 literal、无 publisher、双重 release 的负例。

## 6. 最小修改清单与 pin 代价

这里只列设计所需的最小变更，不在本文件中实施：

1. **`scripts/ci/verify_r208_native_kernel.py`**：在现有 `parse_macho`/nm gate 之后加入 Mach-O symtab/segment inventory、反汇编窗口、CFG/order witness、literal/xref exactly-once、panic-before-launchd 和 source publisher/retain-release 结果；结果 JSON 增加 `linked_data_mount`（symbol definitions、segments、call sites、order、boot-arg counts、negative-control IDs、blockers）。禁止以 `nm` 集合代替这些字段。
2. **`tests/test_r208_native_kernel_gate.py`**：加入一个稳定的最小 arm64 Mach-O/objdump fixture builder（或固定 producer fixture）及上表所有控制，至少覆盖正例、错顺序、错符号/重复定义、错 kernel/patch hash、缺 failure branch、重复/无 xref literal。source-level publisher 和 retain/release 另用文本 fixture，确保“有字符串但没有 writer/retain”会失败。
3. **`scripts/ci/build_y35a_ci_package.py`**：把 `require_data_mount_static_gate()` 扩展为消费 `linked_data_mount`，要求 manifest 中 `required_boot_arguments`、`filesystem`、`mountpoint`、顺序约束、segment 约束和 `runtime_qualified=false` 全部相等；任何 blocker 只能生成 diagnostic artifact，不能生成 package-consumable kernel。
4. **`ci/native-build-manifest.r208-fallback-v3.json` 与 `ci/native-source-provenance.r208-fallback-v3.json`**：增加上述可机器比较的 contract 字段（而不是只放自然语言 `failure_policy`），并把 publisher/retain-release 状态显式设为 `unverified`/`blocked`，避免把当前 source 事实误报为通过。
5. **测试/工作流触发路径**：将新 linked-gate 测试加入现有 native/package focused test 命令；若新增独立脚本，必须加入 workflow `paths`、`source_files` manifest 和对应 source-hash-audit。当前 package workflow 已列 verifier/test，但缺 `patches/xnu/native-y35a-data-mount-v1.patch` 触发项；R208 workflow 的 source-hash audit/Validate manifest 也必须覆盖实际消费的 fallback-v3 JSON、Data patch、provider verifier 和 workflow 自身。
6. **pin 重置代价（必须写入发布计划）**：`ci/manifests/r208-tf-sd-driver.json::source_files` 当前钉住 `scripts/ci/verify_r208_native_kernel.py`（以及 `tests/test_r208_native_kernel_gate.py`、相关 workflow）。修改 verifier 或其测试会使现有 SHA 立即 stale；不能本机计算替代值，也不能沿用旧 audit。必须先在目标提交上运行 CI source-hash-audit，从同一 commit 的 artifact 复制完整 digest，一次性更新所有受影响 pin，再重新跑 `Validate manifest` 和全部适用 host/source/build/package gates。若同时改 `build_y35a_ci_package.py`、manifest/provenance 或 workflow，所有各自被 `source_files`/package source list 钉住的 SHA 都要一起刷新；audit 成功本身不等于 linked gate 通过。

## 7. CI 证据和停止条件

linked gate artifact 至少保存：kernel path/size/SHA、Mach-O segment/symtab inventory、两个符号定义记录、反汇编窗口和工具版本、CFG/order witness、literal/xref counts、source publisher/retain-release inventory、正负控制结果、verifier/test SHA、manifest/provenance SHA。任何窗口缺失或工具无法解析都写 `UNVERIFIED`，不写 `passed`。

本设计停止于文档；没有在本机运行测试、构建、verifier、apply-check、diff-check、fetch、commit 或 push。当前候选的 publisher 缺失和双重 release 仍是阻断项，必须先由新的 source patch/contract 解决并在 GitHub Actions 取得 exact-source、native build 和 linked Mach-O 证据，之后才可讨论 package/runtime 资格。

## 8. 参考证据索引

- `REF bsd/kern/bsd_init.c:850-851,925-955 494ffe1c29d37ca720c37328feb83069c9641b67`：`bsd_autoconf` 与 `vfs_mountroot` 的原始顺序。
- `REF bsd/kern/bsd_init.c:1047-1073 494ffe1c29d37ca720c37328feb83069c9641b67`：`bsdinit_task` 在 `vm_init_before_launchd` 后调用 `load_init_program`。
- `REF bsd/kern/kern_exec.c:5217-5239,5360-5417 494ffe1c29d37ca720c37328feb83069c9641b67`：launchd init exec 的 caller/path/return/panic 结构。
- `REF osfmk/kern/startup.c:629-635 494ffe1c29d37ca720c37328feb83069c9641b67`：AMFI/mac policy 初始化基线。
- `REF iokit/bsddev/IOKitBSDInit.cpp:211-215,428-437,468-479 494ffe1c29d37ca720c37328feb83069c9641b67`：`IOUUIDMatching`、IOResources 等待和 `boot-uuid-media` 读取路径。
- `REF iokit/IOKit/IOService.h:800-811 494ffe1c29d37ca720c37328feb83069c9641b67`、`REF iokit/Kernel/IOService.cpp:5006-5024 494ffe1c29d37ca720c37328feb83069c9641b67`：`waitForService` consumed matching 引用契约；原始参考行号也记录于 `docs/evidence/audit-data-resolver-v1b-20261202.md:125-136`。
- `NONE-FOUND boot-uuid-media publisher in XNU kernel tree scope iokit/ bsd/ osfmk/ pexpert/ libkern at xnu-ios12 494ffe1c29d37ca720c37328feb83069c9641b67`：当前参考树无内核态 publisher；完整审计见 `docs/evidence/audit-data-resolver-v1b-20261202.md:101-111`。
