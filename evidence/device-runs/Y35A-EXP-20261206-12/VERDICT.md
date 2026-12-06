# Y35A-EXP-20261206-12 独立裁决

裁决实体：独立只读裁决，未参与本实验的计划、镜像制作或设备采集。裁决只读
`/Users/lingion_k/unixnu-ci-package-worktree` 下的文件，未修改仓库，未接触设备。
所有槽值均由 `python3` 直接从两个 69,632 字节页读取，读取方式为
`struct.unpack_from("<Q", data, 0xF000 + 8 * slot)[0]`；`0x10008` 同时读取原始
8 字节和小端 uint64。未采用任何转述数字。

**总体裁决：PASS-WITH-CAVEATS。** run plan 的五条 Pass criteria 全部成立，
H1 未被证伪：这次启动越过了 `0x27`，`0x27..0x29` 连续落值，第一个空槽是
`0x2A`。失败点因此落在 `vm_commpage_init()` 的调用边界上，而不是 run plan
写保护说明里担心的 `0x2F` 之后窗口。保留材料不是完整设备会话日志：G0 六项、
`oem y35a panic`/`get_staged` 的调用、单次启动和禁项合规无法由现有材料独立
证明。这些是 caveat，不是判据失败。

另有一条判据之外的发现：补丁声明 25 个标记，但本镜像只编入 24 个，
`0x30`（`sfi_init` 返回）因 `CONFIG_SCHED_SFI` 未生效而缺席。这不改变本次
停留在 `0x2A` 的结论，但 `0x30` 不能作为“函数卡住”的判据。

## 一、逐条判据

| 判据 | 实测 | 判定 | 依据 |
| --- | --- | --- | --- |
| 基线页是允许的两种值之一 | SHA-256 `86aa89294636bc7d7bfb5cdcd8a96c6ae0eb27b907788e74f7690f85d710d7dd` | PASS（内容）；“在 download 之前读取”只有文件时间旁证 | 等于 run plan 允许值一（exp-11 候选页仍驻留）；与 exp-11 的 `candidate-panic-page.bin` 逐字节相同（`cmp` 无差异，69,632 B） |
| `0xF0B0`（slot `0x16`）== `0x16` | `0x16` | PASS | 原始 8 字节 `16 00 00 00 00 00 00 00` |
| `0xF0B8`（slot `0x17`）== `0x17` | `0x17` | PASS | 原始 8 字节 `17 00 00 00 00 00 00 00` |
| `0xF118`（slot `0x23`）== `0x23` | `0x23` | PASS | 原始 8 字节 `23 00 00 00 00 00 00 00` |
| `0xF120`（slot `0x24`）== `0x24` | `0x24` | PASS | 原始 8 字节 `24 00 00 00 00 00 00 00` |
| `0x10008` 读 `KERNEL_PREFIX` | 文件顺序 8 字节 `be24c401e93be4f3` | PASS | 等于本内核 SHA-256 `be24c401e93be4f315e59fbc3fed22a52c792ed86d409f9578be61d9d482bc6c` 的前 8 字节；小端 uint64 为 `0xF3E43BE901C424BE`（同样 8 字节的字节序反转） |
| `0x27..0x3F` 至少一个非零 | `0x27`、`0x28`、`0x29` 非零 | PASS | 见逐槽表 |
| `0x27..0x3F` 每个非零槽等于自身索引 | `0x27`→`0x27`，`0x28`→`0x28`，`0x29`→`0x29` | PASS | 原始小端 uint64 分别为 39、40、41 |

补充说明：`0x10008` 的判据按 run plan 的展开说明“first eight bytes of this
kernel's SHA-256”判定。若把 `KERNEL_PREFIX` 严格理解为 4 字节 `be24c401`，
前 4 字节相符，后 4 字节 `e93be4f3` 也等于内核 SHA-256 的接下来 4 字节。
两种读法都成立。

H1 判定：成立。最高落值槽是 `0x29`，下一个槽 `0x2A` 从未落值，`0x27..0x29`
连续。H1 的两个证伪条件都不成立：有 `0x27` 之后的槽落值，且落值都等于自身索引。

## 二、特别核对 a 到 e

### a) boot3.img 的 SHA-256

四处一致：

| 来源 | 值 |
| --- | --- |
| run plan 记录 | `a0a6ac6286732a67ddf9fd2446040987bf40bfb457d3811f0aa3d6685c0cb88d` |
| `boot-transcript.txt` 的 `image` 行 | `a0a6ac6286732a67ddf9fd2446040987bf40bfb457d3811f0aa3d6685c0cb88d` |
| `/Volumes/Mobile/UniXNU-build/artifacts/47658657055/ramboot/boot3.img` 实测 | `a0a6ac6286732a67ddf9fd2446040987bf40bfb457d3811f0aa3d6685c0cb88d` |
| `package-manifest.json.boot_image_sha256` | `a0a6ac6286732a67ddf9fd2446040987bf40bfb457d3811f0aa3d6685c0cb88d` |

文件大小同为 56,094,720 B。本地解包目录的 `SHA256SUMS` 共 29 项，逐项重算
29/29 通过。`kernel.macho` 与 `kernel-packed.macho` 均为 12,859,592 B，
SHA-256 均为 `be24c401e93be4f315e59fbc3fed22a52c792ed86d409f9578be61d9d482bc6c`。

CI 绑定也已核对：native run `47655869344` 与 package run `47658657055` 都是
`success`，`headSha` 都是 `bed9ae1398a0e1cb05058a7b576d409a935b4641`；
artifact `15990831120` digest
`sha256:47d368c314a79b7ae3279b0cdffdd0255cdb98740bc04fa8d3c2096e47f759e7`，
artifact `15992161014` digest
`sha256:d5885a99dfb5486e15250a113b279ac10addd73cc02601174b1b1734d16bc50a`，
都与 run plan 一致。

### b) 每个非零槽是否等于自身索引

在 `0x27..0x3F` 范围内：是。只有 `0x27`、`0x28`、`0x29` 三个非零槽，全部等于
自身索引。

扩到 `0x01..0x40`：同样全部成立。`0x00` 是魔数 `Y35ATL06`（原始 8 字节
`59 33 35 41 54 4C 30 36`，小端 uint64 `0x36304C5441353359`），按设计不等于 0；
`0x40` 在基线和候选里都是 `0x40`，但它不是本次 Pass criterion，不能用来证明
本镜像到达 s2r guard。`0x200` 之后是非零的 shim/panic 元数据区，不是槽位阶梯，
不适用“等于自身索引”规则。

### c) 基线页是否为允许值之一

实际 SHA-256：

`86aa89294636bc7d7bfb5cdcd8a96c6ae0eb27b907788e74f7690f85d710d7dd`

这是 run plan 允许的第一种值：exp-11 的候选页仍驻留。它与
`evidence/device-runs/Y35A-EXP-20261206-11/captures/candidate-panic-page.bin`
逐字节相同，且 `0x10008` 仍是 exp-11 内核前缀 `ae8a124248924ec8`。
第二种允许值（`0xF000..0xF1F8` 与 `0x10008` 全零）不成立，因为基线里
阶梯 `0x01..0x16`、后续节点 `0x17`、`0x19`、`0x1B`、`0x1D`、`0x20..0x24`
以及 `0x40` 都有值。基线内容判定 PASS。

### d) 候选页 `0x27..0x3F` 的第一个零

第一个零是 slot `0x2A`，地址 `0xF150`。`0x27..0x29` 连续落值，
`0x2A..0x3F` 全部为零，中间没有空槽。`0x25` 和 `0x26` 不是本补丁使用的槽，
它们为零不构成异常。

逐字节差异也与此一致：基线与候选只有 15 个字节不同，分布在
`0x010A`、`0x0110..0x0112`、`0xF138`、`0xF140`、`0xF148`、
`0x10008..0x1000F`。三个槽各自是一个完整的 8 字节小端记录，基线的 8 个字节
全零，候选只有最低字节变为 `0x27`/`0x28`/`0x29`，高 7 字节仍为零。
`0x010A` 和 `0x0110..0x0112` 是 `gPanicBase` 记录本身随本次启动重新分配而
变化，不是槽位数据。

### e) 逐槽语义映射

以下“补丁插入点”是直接读
`patches/xnu/native-y35a-post16-trace-v1.patch` 的 hunk 得到的，不是照抄 run plan
的表格。

| slot | 地址 | 补丁实际插入点 | run plan 语义 | 候选值 | 状态 |
| --- | --- | --- | --- | --- | --- |
| `0x27` | `0xF138` | `early_boot_complete = TRUE;` 之后 | `early_boot_complete` 已置 TRUE | `0x27` | 落值 |
| `0x28` | `0xF140` | `(void) spllo();` 之后 | `spllo()` 返回 | `0x28` | 落值 |
| `0x29` | `0xF148` | `vm_shared_region_init();` 之后 | `vm_shared_region_init()` 返回 | `0x29` | 落值 |
| `0x2A` | `0xF150` | `vm_commpage_init();` 之后 | `vm_commpage_init()` 返回 | `0` | 空 |
| `0x2B` | `0xF158` | `vm_commpage_text_init();` 之后 | `vm_commpage_text_init()` 返回 | `0` | 空 |
| `0x2C` | `0xF160` | 整个 `#if CONFIG_MACF` 块结束之后 | `mac_policy_initmach()` 返回 | `0` | 空 |
| `0x2D` | `0xF168` | `OSKextRemoveKextBootstrap();` 之后 | 该函数返回 | `0` | 空 |
| `0x2E` | `0xF170` | `machine_lockdown_preflight();` 之后，位于 `#if CONFIG_KERNEL_INTEGRITY` 内 | 该函数返回 | `0` | 空 |
| `0x2F` | `0xF178` | `arm_vm_prot_finalize(PE_state.bootArgs);` 之后，位于 ARM/ARM64 条件内 | 该函数返回 | `0` | 空 |
| `0x30` | `0xF180` | `sfi_init();` 之后，位于 `#if CONFIG_SCHED_SFI` 内 | `sfi_init()` 返回 | `0` | 未编入二进制 |
| `0x31` | `0xF188` | 第五个 `read_random()` 之后 | 五个 `read_random()` 返回 | `0` | 空 |
| `0x32` | `0xF190` | `vm_set_restrictions();` 之后 | 该函数返回 | `0` | 空 |
| `0x33` | `0xF198` | `bsd_init();` 调用之前，位于 `#ifdef MACH_BSD` 内 | 即将调用 `bsd_init()` | `0` | 空 |
| `0x34` | `0xF1A0` | `throttle_init();` 之后 | 该函数返回 | `0` | 空 |
| `0x35` | `0xF1A8` | `kmeminit();` 之后 | 该函数返回 | `0` | 空 |
| `0x36` | `0xF1B0` | `vfsinit();` 之后 | 该函数返回 | `0` | 空 |
| `0x37` | `0xF1B8` | `bsd_autoconf();` 之后 | 该函数返回 | `0` | 空 |
| `0x38` | `0xF1C0` | `setconf();` 之后 | 该函数返回 | `0` | 空 |
| `0x39` | `0xF1C8` | `if (0 == (err = vfs_mountroot())) {` 之内 | `vfs_mountroot()` 返回 0 | `0` | 空 |
| `0x3A` | `0xF1D0` | `bsd_init();` 之后 | `bsd_init()` 返回 | `0` | 空 |
| `0x3B` | `0xF1D8` | `kdebug_free_early_buf();` 之后 | 该函数返回 | `0` | 空 |
| `0x3C` | `0xF1E0` | `serial_keyboard_init();` 之后 | 该函数返回 | `0` | 空 |
| `0x3D` | `0xF1E8` | `vm_page_init_local_q();` 之后 | 该函数返回 | `0` | 空 |
| `0x3E` | `0xF1F0` | `thread_bind(PROCESSOR_NULL);` 之后 | 该调用返回 | `0` | 空 |
| `0x3F` | `0xF1F8` | `vm_free_delayed_pages();` 之后、`vm_pageout();` 之前 | 最后一个标记 | `0` | 空 |

语义校正两点：

1. `0x2C` 的位置在 `#if CONFIG_MACF` 整块之后。若 `CONFIG_MACF` 打开（本镜像
   确实打开，`mac_policy_initmach` 符号和调用都在），它证明的是
   `mac_policy_initmach()`、`y35a_phase_a_amfi_init()`、`vnguard_policy_init()`
   这一整块都返回，而不只是 `mac_policy_initmach()`。
2. `0x30` 的语义在补丁里存在，但本镜像没有编入。`kernel.macho` 中没有
   `_sfi_init` 符号，`_kernel_bootstrap_thread` 里也没有 `0x30` 的标记存储，
   说明 `#if CONFIG_SCHED_SFI` 在本构建中没有生效。未来如果阶梯走到 `0x31`
   而 `0x30` 为空，不能据此判定 `sfi_init()` 卡住。

## 三、成立的证据

1. **补丁确实编进了这次启动的镜像。** 25 个 `Y35A_TMARK` 源码出现位置覆盖
   `0x27..0x3F`，无重复、无遗漏。对 `kernel.macho` 反汇编后，在
   `_kernel_bootstrap_thread` 中找到 `0x27..0x2F`、`0x31..0x33`、`0x3A..0x3F`
   的存储序列，在 `_bsd_init` 中找到 `0x34..0x39` 的存储序列；唯一缺席的是
   `#if CONFIG_SCHED_SFI` 内的 `0x30`。因此落值的 `0x27..0x29` 不可能是旧镜像
   或旧页残留。

2. **`0x29` 到 `0x2A` 的缺口是真实调用边界。** 反汇编显示
   `_kernel_bootstrap_thread` 在 `0x14e51c` 调用 `_vm_shared_region_init`，
   随后在 `0x14e528..0x14e534` 写入 `0x29`；紧接着在 `0x14e538` 调用
   `_vm_commpage_init`，然后在 `0x14e544..0x14e550` 写入 `0x2A`。两条存储之间
   只有这一次调用和 `gPanicBase` 非零检查，没有其他分支。`0x29` 落值而
   `0x2A` 为空，最直接的读法是调用没有返回到
   `0x2A` 的存储点。

3. **这不是写保护窗口问题。** `0x2A` 的存储在 `arm_vm_prot_finalize()` 之前，
   那时 `gPanicBase` 的写通道已经在同一次启动里成功写入 `0x27`、`0x28`、`0x29`。
   run plan 的写安全说明只覆盖“`0x2F` 落值、之后全零”的情形；本次是
   `0x29` 落值、`0x2A` 空，发生在保护收紧之前，所以应作为启动阶段发现，
   不应归因于 post-finalize 窗口。

4. **候选页是本次启动的新页，不是 exp-11 页的回放。** `0x10008` 从
   `ae8a124248924ec8`（exp-11 内核）变为 `be24c401e93be4f3`（本次内核）；
   `gPanicBase` 记录从 `0xfffffff032601000` 变为 `0xfffffff032c01000`；
   新槽 `0x27..0x29` 出现。基线与 exp-11 候选页逐字节相同，候选页与基线只差
   15 字节，差异位置与上述变化完全对应。

5. **哈希链自洽。** 证据目录的 `SHA256SUMS` 三项全部通过；包目录
   `SHA256SUMS` 29/29 通过；`boot3.img` 在 run plan、transcript、磁盘文件、
   `package-manifest.json` 四处一致；内核前缀与 `kernel.macho` 的 SHA-256
   一致。

6. **CI 生产绑定成立。** 两个 workflow run 的 id、名称、分支、`headSha`、
   `success` 结论，以及两个 artifact 的 id 和 digest，都与 run plan 的
   Production binding 一致。本次裁决通过 GitHub API 读取了这些元数据。
   注意：run plan 的“Artifact digest”是 artifact zip 的 digest，与解包目录里
   单个文件的 SHA-256 不是同一层级；本次没有重新下载 zip 复算，见第五节。

7. **run plan 在采集之前已经冻结。** 计划文件在工作树中的内容与提交
   `63e1f7c` 完全相同（`git diff` 退出码 0），该提交时间是
   `2026-12-06T22:23:57+08:00`；基线页文件生成于 `22:27:46`，候选页生成于
   `22:29:32`。因此 Slot semantics 和 Pass criteria 在两次采集之前已经固定，
   不存在事后改判据的时间窗口。这个结论依赖文件系统时间和本地提交记录，
   不是设备端时钟。

## 四、不能证明的事

1. **不能区分“挂起”与“故障”。** `0x2A` 缺失只能证明控制没有返回到该存储点。
   候选页没有 `KNUF` panic 头（`0x74` 起为零），但 exp-11 已经说明
   `debug_log_init` 会在启动时清零 panic 头和 kprintf ring，所以“没有 panic
   记录”不等于“没有发生故障”。是 `vm_commpage_init()` 内部挂起，还是它内部
   出错但 panic 路径未提交，现有材料无法区分。

2. **不能证明 `vm_commpage_init()` 之后的任何阶段。** `0x2B..0x3F` 全为零，
   `0x33`（即将调用 `bsd_init`）也为零。因此不能声称进入 `bsd_init`，更不能
   声称 launchd、SpringBoard、用户态、驱动、触摸或 D1/D2/D3 有任何进展。
   本次材料没有 D1/D2/D3 的判据或证据，三者应维持未达成。

3. **不能证明 G0 六项检查执行过。** run plan 要求 `getvar product、version、
   unlocked、secure、max-download-size、serialno`、`oem y35a layout` 和
   `oem help`。保留的 `boot-transcript.txt` 只有 4 行：`image`、`download`、
   `boot`、`done_at`，没有这些命令的任何记录。

4. **不能证明基线是在 `download` 之前读取的。** 文件时间顺序一致
   （baseline 22:27:46，transcript 22:27:58，candidate 22:29:32），
   但这只是文件系统时间，不是设备日志；transcript 也没有记录
   `oem y35a panic` 或 `get_staged`。

5. **不能证明只有一次启动、没有重试。** transcript 只出现一次 `download` 和
   一次 `boot`，但没有完整命令日志、没有 exp-12 的 `device-lock.txt`、没有
   lk2nd 日志或返回 fastboot 的截图，无法独立证明“恰好一次启动”和
   “未重试”。

6. **不能证明没有越线设备命令。** 保留材料中没有出现 `flash`、`erase`、GPT、
   RPMB、eFuse、relock、`adb` 数据操作或 `oem debug readq >= 0xa0000000`
   的记录；但保留材料不是完整命令日志，因此既不能证明存在越线，也不能证明
   不存在越线。准确表述是：**现有材料未发现越线证据；禁项合规不可从现有材料
   证明。**

7. **不能证明两个 `.bin` 的设备来源。** 裁决只能核对哈希、内部结构、与
   exp-11 基线的一致性以及与 CI 产物的绑定；没有签名捕获、设备端日志或
   可复核的传输记录，无法排除文件在设备之外被构造。

8. **不能证明 watchdog 复位。** 只能从 `done_at` 与候选文件生成时间推断
   大约 94 秒的间隔，与“约 22 至 35 秒后复位、再枚举、再采集”相容；这不是
   复位事件本身的证据。

## 五、裁决边界与未核对项

- **transcript 是部分日志，不是完整会话。** 只有 4 行，缺少 G0、panic、
  `get_staged`、重试次数、设备序列号和 fastboot 版本。任何“合规”结论都
  不能只靠这份 transcript。
- **exp-12 证据目录没有 `device-lock.txt`、`lk2nd-log.bin` 或
  `screen-fastboot-return.png`。** exp-11 有这些旁证，exp-12 没有。裁决没有
  用 exp-11 的旁证替代 exp-12 的缺失项。
- **没有重新下载 CI artifact zip。** 使用的是本机解包目录
  `/Volumes/Mobile/UniXNU-build/artifacts/47658657055/ramboot/`，其
  `SHA256SUMS` 29/29 自洽；CI artifact 的 digest 来自 GitHub API 元数据，
  不是对 zip 重新解包复算。
- **`0x30` 是结构性空槽，不是本次运行的空槽。** 本镜像没有
  `CONFIG_SCHED_SFI`，`sfi_init` 符号和 `0x30` 存储都不存在。run plan 的
  Slot semantics 表把 `0x30` 列为可用槽，这与本镜像的实际编译结果不一致；
  这是计划/补丁语义文档的缺陷，不影响本次停在 `0x2A` 的结论。
- **`0x2C` 和 `0x2E` 是条件编译槽。** `0x2C` 在 MACF 块之后，
  `0x2E` 在 `CONFIG_KERNEL_INTEGRITY` 内。若未来配置关闭对应选项，这些槽
  会结构性缺失，不能当作卡住证据。
- **标记存储带 `if (gPanicBase != 0)` 条件。** 严格地说，如果
  `gPanicBase` 在 `vm_commpage_init()` 内部被清零，`0x2A` 也会被跳过。
  现有材料没有任何支持这一点的迹象，`gPanicBase` 也不是 commpage 初始化会
  触碰的状态；但单页证据无法从逻辑上完全排除这个替代解释。
- **`0x10008` 是 shim/打包期写入的内核身份字，不是运行时进度。** 它证明
  本次镜像的内核身份，不证明内核执行到了哪一步；运行时证据是槽位阶梯。
  `0x10000` 的 `Y35AXNU2`、`0x10080` 的 `R260CPY0` 同理，都是 shim 标记。
- **`0x00` 和 `0x200` 之后不适用自索引规则。** `0x00` 是魔数
  `Y35ATL06`，`0x200` 之后是 shim/panic 元数据区。把它们算进“非零槽必须
  等于索引”会得到错误的 FAIL。
- **`0x40` 不是本次判据。** 基线和候选都带 `0x40`，它不能证明本镜像到达
  s2r guard；本次裁决没有把它计入 PASS 依据。
- **本次裁决没有接触设备。** 没有运行 `fastboot`、`adb`、`oem` 命令，
  没有验证序列号 `efff9d92` 的当前状态，没有验证设备是否仍在 fastboot，
  没有重放启动。所有结论仅来自上述文件的静态核对。
