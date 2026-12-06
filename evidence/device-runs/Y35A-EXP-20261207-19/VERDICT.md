# VERDICT — Y35A-EXP-20261207-19

Independent adjudication. The adjudicator did not produce the run plan, the image or the captures. Every number below was recomputed from the raw files on 2026-12-07. RESULT.md was not modified; nothing is committed.

## 结论

PASS-WITH-CAVEATS：原始观测（候选页 0x65、0x6C 落值，0x66–0x68 与 0x6D–0x70 全空，无 panic 文本，哈希与构建绑定全部一致）被证据支持，但“卡在 30 秒等待内并耗尽整个上机窗口、平台没有匹配服务、看门狗复位”只是推断，且执行时间、取页时间、槽位列表、0x6D 位置描述有错误，必须按“更正”改写。

## 复核证据

### 1. 页面哈希与大小

命令：`shasum -a 256 captures/baseline-page.bin captures/candidate-page.bin`；`stat -f '%z %N' captures/*-page.bin`；`shasum -a 256 -c captures/SHA256SUMS`。

| 文件 | 重算大小 | 重算 SHA-256 | RESULT.md | captures/SHA256SUMS |
| --- | --- | --- | --- | --- |
| baseline-page.bin | 69,632 | `2fe8efc738077dfb590562e6b82753eefc442a743eafc99861155f7074398850` | 一致 | 一致 |
| candidate-page.bin | 69,632 | `1cfbcc4b64141bbe393e89c73c9ca4e022b82bac0f70a22ea799a14ea8d4aa65` | 一致 | 一致 |

基线页等于 exp-18 候选页：`shasum -a 256 evidence/device-runs/Y35A-EXP-20261207-18/captures/candidate-page.bin` 得到 `2fe8efc7...8850`，一致，满足 run plan 的基线条件。run 目录顶层没有 SHA256SUMS，只有 captures/SHA256SUMS（RESULT.md 没有声称有顶层文件）。

captures/SHA256SUMS 全量校验输出：

    baseline-page.bin: OK
    candidate-page.bin: OK
    capture-transcript.txt: OK
    device-lock.txt: OK
    run-transcript.txt: OK
    usb-watch.log: OK

### 2. 槽表（自行解码）

命令：python3 脚本，对每页逐槽 struct.unpack_from(小端 u64, page, 0xF000+8*slot)，slot 0..1023；没有使用 exp19_analyze.py。

- baseline 等于自身槽号 67 个：0x01-0x17, 0x19, 0x1B, 0x1D, 0x20-0x24, 0x27-0x2F, 0x31-0x37, 0x40-0x4C, 0x50-0x52, 0x55, 0x58-0x5A
- baseline 槽 0x00..0x70 内全零 45 个：0x18, 0x1A, 0x1C, 0x1E-0x1F, 0x25-0x26, 0x30, 0x38-0x3F, 0x4D-0x4F, 0x53-0x54, 0x56-0x57, 0x5B-0x70
- baseline 槽 0x01..0x70 内既非零也不等于槽号：无
- candidate 等于自身槽号 69 个：0x01-0x17, 0x19, 0x1B, 0x1D, 0x20-0x24, 0x27-0x2F, 0x31-0x37, 0x40-0x4C, 0x50-0x52, 0x55, 0x58-0x5A, 0x65, 0x6C
- candidate 槽 0x00..0x70 内全零 43 个：0x18, 0x1A, 0x1C, 0x1E-0x1F, 0x25-0x26, 0x30, 0x38-0x3F, 0x4D-0x4F, 0x53-0x54, 0x56-0x57, 0x5B-0x64, 0x66-0x6B, 0x6D-0x70
- candidate 槽 0x01..0x70 内既非零也不等于槽号：无
- 两页逐槽比较，数值不同的槽：槽 0x65（页内偏移 0xF328）0x0 变为 0x65；槽 0x6C（页内偏移 0xF360）0x0 变为 0x6c；槽 0x201（页内偏移 0x10008）0x3b2002c70a3e4dbe 变为 0x5afce08265f4f576
- KERNEL_PREFIX 76f5f46582e0fc5a 按小端为 0x5afce08265f4f576；candidate 槽 513（偏移 0x10008）= 0x5afce08265f4f576，一致。
- candidate 槽 0x68 = 0x0。
- baseline 0xEF 检查：槽区 u64 落在 0xEF000000..0xEFFFFFFF 的 0 个，u64 最高字节为 0xEF 的 0 个，整页 4 字节对齐 u32 最高字节为 0xEF 的 0 个；panic( 出现 0 次，Kernel data abort 出现 0 次。
- candidate 0xEF 检查：槽区 u64 落在 0xEF000000..0xEFFFFFFF 的 0 个，u64 最高字节为 0xEF 的 0 个，整页 4 字节对齐 u32 最高字节为 0xEF 的 0 个；panic( 出现 0 次，Kernel data abort 出现 0 次。
- 槽区以下 0x0000..0xEFFF 非零字节 23 个，偏移范围 0x100..0x117；头部 0x00..0xFF 全零：True；baseline 与 candidate 该区域逐字节相同：False。差异仅 2 字节：偏移 0x10A、0x10B（基线 0xa0、0x3e，候选 0x20、0x58），即偏移 0x108 处 gPanicBase 的虚拟地址在两次启动间不同（基线 0xfffffff03ea01000，候选 0xfffffff058201000）；这说明候选页的 arm_init 标记由本轮启动重写，基线页该标记来自上一轮（exp-18）启动。
- 偏移 0x100 的 8 字节 ASCII = Y35ACIN2，偏移 0x108 = 0xfffffff058201000，偏移 0x110 = 0xfffffff0072401a0（对应 arm_init.c 写入的 Y35ACIN2 标记、gPanicBase、返回地址）。

### 3. 补丁插入点（取自补丁自身 hunk，不依赖验证树）

命令：`shasum -a 256 patches/xnu/native-y35a-root-mount-probe-v1.patch`，得 `74e1f15ef65d575ef146f604adcb7dd25647ff02325020628ff4da3b44ba4469`，与 RESULT.md、run plan、native-build-plan.json、native-build-provenance.json 一致；`cat -n` 同一文件取行号。

| 槽 | 补丁文件行 | 文件与 hunk | 真实位置 |
| --- | --- | --- | --- |
| `0x65` | 31 | bsd/kern/bsd_init.c @@ -1024 | 根挂载 while 循环内，在 bsd_init_kprintf 与 setconf() 调用之前 |
| `0x66` | 34 | 同上 | setconf() 返回之后，Y35A_TMARK(0x38) 之前 |
| `0x67` | 42 | bsd/kern/bsd_init.c @@ -1033 | vfs_mountroot() 返回 0 的分支 |
| `0x68` | 46 | 同上 | vfs_mountroot() 返回非 0 之后，Y35A_BSTORE，值为 0xEF000000 加 errno |
| `0x6C` | 78 | iokit/bsddev/IOKitBSDInit.cpp @@ -563 | IOFindBSDRoot 函数体第一条语句，位于局部变量声明之前 |
| `0x6D` | 86 | 同文件 @@ -603 | waitForMatchingService 的 if/else（含失败时 IOLog 日志 !BSD）之后，matching->release() 之前 |
| `0x6E` | 94 | 同文件 @@ -704 | /chosen 与 mdevadd 块之后，rd=mdX 判断之前 |
| `0x6F` | 103 | 同文件 @@ -740 | rd=mdX 解析成功，goto iofrootx 之前 |
| `0x70` | 111 | 同文件 @@ -835 | 根介质 waitForService 的 do/while 循环内，位于 XNU_Y35A_STORAGE_FALLBACK 条件编译中 |

- 验证树核对：`/Volumes/Mobile/tmp-xnu-verify` 中 bsd/kern/bsd_init.c 行 1043、1046、1054、1058，iokit/bsddev/IOKitBSDInit.cpp 行 587、624、726、764、860 与补丁一致；`patch -p1 -R --dry-run -d /Volumes/Mobile/tmp-xnu-verify < 补丁` 无失败，说明补丁已在该树中。
- 限制：该树的 IOKitBSDInit.cpp 修改时间为 2026-12-07 07:40:34，晚于本轮 boot（约 07:26:57）与 RESULT.md（07:37），不是本轮构建的冻结快照。本轮 CI 构建内补丁是否应用，只能以 native-build-provenance.json 为准：该补丁（inputs/24-native-y35a-root-mount-probe-v1.patch）状态 patch-applied，SHA-256 相同。
- 宏是否生效：provenance 的 OTHER_CFLAGS 含 -DXNU_Y35A_A53=1 与 -DXNU_Y35A_STORAGE_FALLBACK=1，所以 0x70 标记在编译范围内；0x65、0x6C 与其余标记共用 `!defined(__ARM_16K_PG__)` 保护并实际落值，证明该保护条件在本镜像为真。

### 4. “0x6D 为空，因此停在 30 秒 gIOResources/gIOBSD 等待内”的核对

结论：作为“最可能”成立，作为定论不成立。页面只证明：0x6C 已执行，0x6D 未执行（0x6D 在基线与候选均为零，没有残留值干扰）。

源码区间（IOKitBSDInit.cpp 587–624，已读）依次是：局部变量声明、serviceMatching、assert、setObject、waitForMatchingService、超时时的 IOLog 日志 !BSD，然后才是 0x6D。可能的停点：

1. 等待内的限时睡眠。这是 RESULT.md 的假说。
2. 睡眠之前。IOService.cpp 4960–5000（已读）显示 waitForMatchingService 先做 LOCKWRITENOTIFY、copyExistingServices、setNotification，之后才用 deadline 睡眠。30 秒只约束最后一步；前几步若被某个卡住的线程占用的锁挡住（例如匹配线程卡在驱动 start 或 probe），就是无界等待。copyExistingServices 内部未读。
3. 等待已超时但卡在 IOLog。超时返回空后源码立刻执行 IOLog 日志 !BSD，再执行 0x6D。若此平台上 IOLog 阻塞，0x6D 同样为空。RESULT.md 没有列出这一候选。
4. 窗口短于 30 秒。如果复位（看门狗、固件或其他原因）发生在 30 秒内，无论内核卡在 0x6C 之后哪里，页面都相同。本轮没有任何记录证明设备存活超过 30 秒。
5. serviceMatching 与 setObject。这两个调用分配内存并取 OSSymbol 池锁，RESULT.md 称“非阻塞”过强，可能性较低但未排除。
6. gPanicBase 失效。全树 `rg gPanicBase` 只有 pexpert/arm/pe_init.c 第 76、109 行赋值，第 136 行 bzero 只在初始化执行；0x6D 与 0x6C 使用同一宏、同一保护、同一 dsb sy，0x6C 已落值，因此可能性很低。
7. 槽被覆盖或清零。0x6D 全树只有一个写入点（IOKitBSDInit.cpp:624），没有发现对该区域的其他清零。若发生过 panic，panic 文本会从头部之后铺开并盖住偏移 0x100 的 arm_init 标记（见 arm_init.c 注释）；该标记完好，支持“本轮没有走完 panic 写日志路径”，但不证明。
8. 0x66–0x68 与 0x6E–0x70 全空是 0x6D 空的下游必然结果，不是独立证实。

### 5. 时间与复位

- 文件系统时间（Asia/Taipei）：device-lock.txt 07:26:45；baseline-page.bin 07:26:55；candidate-page.bin 07:28:32；capture-transcript.txt、run-transcript.txt、usb-watch.log、captures/SHA256SUMS 与 RESULT.md 均约 07:37；主机当前时间 2026-12-07 07:44。
- device-lock.txt 写的是 started=2026-12-06T23:26:45Z，即 Asia/Taipei 2026-12-07 07:26:45。
- run-transcript：基线页在脚本 0.91 秒，boot OKAY 在 2.73 秒；由基线文件时间推得脚本起点约 07:26:54、boot 约 07:26:57（推算值，非记录值）。候选页文件时间 07:28:32，所以 boot 到取页至多约 95 秒，这是唯一的时间上限。
- run-transcript 中 device re-enumerated 与 boot OKAY 同在 2.73 秒，那是 boot 命令刚返回时的枚举，不是复位后回到 fastboot 的时刻。
- 三个 transcript 与 SHA256SUMS 的修改时间都晚于事件，可能经过整理或复制，原始日志形态未知。
- capture-transcript.txt 首行写 2026-12-07T23:47 local（Asia/Taipei），与文件系统矛盾：取页发生在 07:28，此刻是 07:44，23:47 尚未到来。
- usb-watch.log 只有 0.1 秒一条快照，含 18d1:d00d（lk2nd fastboot）等设备，没有时序价值，RESULT.md 此处表述正确。

### 6. 构建绑定

- native run 47713787965、head a0340ab284d914e29ef3896400314261d3e91f60：native-kernel-artifact.json（run_id、head_sha）与 package-provenance.json（run_id、head_sha）一致；package run 47715339681 见 package-provenance.json workflow_run_id，且 artifacts 目录名即该 id。run plan 的绑定段一致。
- boot3.img：本机 /Volumes/Mobile/UniXNU-build/artifacts/47715339681/boot3.img 重算 56,094,720 B、`a0f66b8f4d8d6390333740352830daca70c2846accf78a4beb4ac2e370003c33`；package-manifest.json boot_image_sha256、artifacts 内 SHA256SUMS、run-transcript 加载时打印的哈希与大小均一致。
- kernel.macho：重算 12,859,592 B、`76f5f46582e0fc5aca498ff9ef3a5c0d71253e68a938663524799118a0e8b1f3`；native-kernel-artifact.json 的 kernel_sha256 与 kernel_size、package-manifest.json、artifacts 内 SHA256SUMS 均一致。
- 补丁数：native-build-plan.json 的 patches 长度 25，末位为 root-mount-probe 补丁，SHA-256 与上文相同。
- KERNEL_PREFIX：见槽表，候选页偏移 0x10008 与本轮 kernel 前 8 字节一致，基线页该槽是另一个值。这项是 run plan Pass criteria 要求的，也是唯一把“被启动的镜像”与本轮 kernel 联系起来的运行侧证据；RESULT.md 没有写。
- 本轮没有重新推导 boot3.img 内部是否包含该 kernel.macho，二者仅通过 package-manifest 记录关联。
- run plan Pass criteria 另有两项：0x56 与 0x57 仍为空（已核，两页均为零，RESULT.md 没写）；0x58–0x5A、0x41–0x52、0x55 仍等于自身槽号（已核）。

## 更正

1. 标题与判读结论。把“卡在 gIOResources/gIOBSD 30 秒等待”改为观测边界：执行到 IOFindBSDRoot() 入口（0x6C），未到达 waitForMatchingService 及其失败日志之后的 0x6D；30 秒等待只列为最可能的停点。RESULT.md 内部也不一致：判读段称“消耗掉整个上机窗口”，限定段又承认无法区分等待是否耗尽。
2. 执行时间。“2026-12-07 23:26:45Z”改为“2026-12-06 23:26:45Z（Asia/Taipei 2026-12-07 07:26:45）”，依据 device-lock.txt。
3. 0x6D 位置。“在 waitForMatchingService 之后、IOLog 日志 !BSD 与 matching->release() 之后”改为“在 if/else（含超时时的 IOLog 日志 !BSD）之后、matching->release() 之前”，依据补丁行 84–88 与源码 618–625。
4. “函数入口与等待之间只有 serviceMatching()、setObject() 两条非阻塞语句”改为：还有 assert；这些语句会分配内存并取锁；且 waitForMatchingService 内部在限时睡眠之前还有锁获取、copyExistingServices、setNotification，不受 30 秒约束。
5. 槽位列表。“落值且等于自身槽号”的列表不完整，实际候选页共 69 个（完整列表见槽表），漏了 0x01–0x17、0x19、0x1B、0x1D、0x21–0x24、0x27–0x2F、0x31–0x37、0x40。“保持全零”的列表也不完整，漏了 0x4D–0x4F、0x53、0x54、0x56、0x57、0x5D–0x64（槽 0x00–0x70 内的其余全零槽见槽表）。若只列重点槽位，必须写明“重点槽位”；0x56、0x57 为空属于 run plan 的 Pass criteria，应写出。
6. “本平台上 gIOResources/gIOBSD 没有匹配的服务，IOFindBSDRoot() 在 30 秒有界等待里消耗掉整个上机窗口，随后被看门狗复位”：删除“没有匹配的服务”“有界”“整个上机窗口”“看门狗复位”作为事实陈述；改为推断，并列出本文第 4 节的其他候选。
7. “/chosen、ramdisk、rootdev 解析代码在本轮从未执行”：加前提“按控制流，且 0x6D 的存储可信、无异常跳转”。
8. “0x6E、0x6F、0x70、0x66–0x68 全空与实测一致”：这些是 0x6D 空的下游结果，改写为“与该推断不矛盾”，不得当作独立证据。
9. 时序段。删去“exp19_capture.py 在 23:47 本地成功取页”；改为取页文件时间 07:28:32，boot 约 07:26:57（推算），间隔上限约 95 秒。capture-transcript.txt 首行的 23:47 与文件系统矛盾，需更正或删除，并注明 transcript 为事后整理的文件（修改时间 07:37:33，与 SHA256SUMS 同秒）。
10. “看门狗复位是按时间与 USB 行为推断”：usb-watch.log 只有一条快照，RESULT.md 自己说不作证据，因此删“USB 行为”。设备回到 fastboot 只证明 lk2nd 重新运行，不证明复位原因是看门狗。
11. “启动前句柄在复位后再次 Access denied”：traceback 显示失败发生在 exp19_run.py 第 100 行 capture(d2, ...) 的 claim_interface。本轮只见到 traceback 片段，没有读 exp19_run.py 全文，不能确认 d2 是新句柄还是旧句柄；改成中性表述“boot 之后第一次 post-boot 取页在 claim_interface 报 Errno 13，与 exp-17/18 同类”，或核实后再写。
12. 补写（非错误，但应写入）：候选页偏移 0x10008 等于本轮 kernel SHA-256 前 8 字节；基线页该槽为不同值；0x56、0x57 为空。

## 未证明

- 单次 boot，没有重复，无法区分确定性与偶发。
- 上机存活时长未测，30 秒等待是否走完未知。
- 复位原因（SoC 看门狗、固件、内核发起、电源、无 panic 文本的异常）未证明。oem help 列出了 oem ramoops、oem log 等命令，本轮没有取，未排除其中含复位线索。
- 新旧值问题：候选页与基线页逐槽只有 0x65、0x6C、槽 0x201（偏移 0x10008，kernel 前缀）三处不同。0x201 的变化与偏移 0x10A、0x10B 处 gPanicBase 的变化都证明该页在本轮启动中被重写；pe_init.c:136 在 PE 初始化时对整个 gPanicSize 做 bzero，若覆盖槽区，则 0x41–0x5A 等槽只能是本轮写入。但 gPanicSize 是否不小于 0x11000、bzero 是否实际执行（页首为 SHMC 或 BTRC 魔数时会跳过）本轮未核，所以 0x41–0x5A“本轮落值”是高概率，不是独立证明；0x58–0x5A 另可由控制流顺序（0x65 晚于 0x5A）间接支持。
- kernel.macho 中 0x6D–0x70 的存储指令确实存在：本轮没有做静态扫描（exp-18 的 VERDICT 做过 movz 立即数扫描，本轮未做）。
- boot3.img 内部包含该 kernel.macho：只由 package-manifest 记录，未重新解包；运行侧只有槽 513 的间接佐证。
- /Volumes/Mobile/tmp-xnu-verify 是否等同于 CI 构建源：未证明（IOKitBSDInit.cpp 修改时间 07:40:34）。
- gIOBSD 资源的发布链路、gIOResources 匹配所需服务、copyExistingServices 内部：未审阅。
- exp19_analyze.py 未审阅；exp19_run.py 只见 traceback 片段。
- “零持久写”只有 run-transcript 的命令清单作依据（getvar、oem y35a layout、oem help、oem y35a panic、get_staged、download、boot，未见 flash 或 erase），而该 transcript 是整理后的文件。.device.lock：worktree 下 find -maxdepth 4 未找到该文件，与“已释放”不矛盾，创建与释放时点没有独立记录。
- 对 exp-20 的影响：把限时等待缩短为 1 秒只改变限时睡眠一步。若真实原因是第 4 节的 2、3、4，0x6D 仍可能为空，或因窗口太短而无信息。建议同轮在 setObject 之后、waitForMatchingService 之前、IOLog 日志之前各加一个标记，以便分开这几种停点。
