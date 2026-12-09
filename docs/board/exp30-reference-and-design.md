# exp-30 参考检索与实验设计（REFERENCE 与 DESIGN）

编制日期：2026 年 12 月 9 日
前置裁决：`Y35A-EXP-20261208-29`（内核 `b255bce6...`，提交 `27132c2`）经独立裁决为 `PASS-WITH-CAVEATS`：内置 `SHA256_Init` 回退生效（`0xBA=1`），`IOFindBSDRoot` 解析出 `md0`（`0x6F=0x6f`），`setconf()` 返回（`0x66=0x66`），随后 `vfs_mountroot()` 返回 `errno=19 (ENODEV)`（`0x68=0xef000013`），且期间 `1.0010 s` 内发生 `50,014` 次 `rtclock_intr` 并在随后 ~32 秒停止直至 `35.6 s` 看门狗复位。
当前权限：`device_run_allowed=false`，`.device.lock` 不存在，零上机授权。

## 一、REFERENCE 阶段实证检索记录

以下所有引用均已核对本机实际路径、行号与提交哈希：

1. **为什么 `exp-29` 命中 `ENODEV (19)`**
   - `REF /Users/lingion_k/exp25-scratch/xnu/bsd/vfs/vfs_conf.c:123-156`（commit `494ffe1c29d37ca720c37328feb83069c9641b67`）：静态表 `vfstbllist[]` 仅注册 `nfs`、`devfs`、`routefs`（均未带 `vfc_mountroot` 或 `VFC_VFSCANMOUNTROOT` 能力）。
   - `REF /Users/lingion_k/exp25-scratch/xnu/bsd/kern/bsd_init.c:1040-1055`（commit `494ffe1c29d37ca720c37328feb83069c9641b67`）：`setconf()` 返回后进入 `vfs_mountroot()` 循环，遍历 `vfsconf` 找不到可挂载 `md0`（HFSX 卷头 `HX`）的文件系统，返回 `ENODEV (19)` 后不断重试并卡死在 `bsd_init`。
   - `REF /Users/lingion_k/unixnu-ci-package-worktree/evidence/device-runs/Y35A-EXP-20261208-29/RESULT.md:80-81`：实测 `48054339527` 的 `ramdisk-hfs.raw` 为 `42,991,616` B HFSX 镜像，而 `kernel.macho` `__PRELINK_*` 段大小为 0。

2. **HFSX 挂载与 `MD5Init` 强依赖（关键前置坑）**
   - `REF /Users/lingion_k/unixnu-ref-hfs-407.30.1/core/hfs_iokit.cpp:102-119`（commit `8739f992afd296878117b2ba93490e72c26d4b47`，APSL-2.0）：`com.apple.filesystems.hfs` 通过 `vfs_fsadd(&vfe, &vfs_handle)` 注册 `hfs_vfsops`，并设置 `VFS_TBLCANMOUNTROOT`，无需改写 `vfs_conf.c` 即可让 `vfs_mountroot()` 识别 HFSX。注意 `hfs-407.200.4` 已不含 `core/` 目录，不可用。
   - `REF /Users/lingion_k/unixnu-ref-hfs-407.30.1/core/hfs_vfsops.c:4207-4216`（commit `8739f992afd296878117b2ba93490e72c26d4b47`）：HFS+ 挂载校验卷 UUID 时直接调用 `MD5Init`、`MD5Update`、`MD5Final`。
   - `REF /Users/lingion_k/exp25-scratch/xnu/libkern/crypto/corecrypto_md5.c`（commit `494ffe1c29d37ca720c37328feb83069c9641b67`）：`MD5Init` 同样通过全局表 `g_crypto_funcs` 间接调用；若继续仅靠零散的 `corecrypto_sha2.c`/`sha1.c` 局部补丁，一旦进入 HFS 挂载将立即在 `MD5Init` 再次空指针崩溃。

3. **可复用的完整加密、AMFI、APFS 与 GICv2/SDHCI 参考**
   - `REF /Users/lingion_k/unixnu-external-refs/hakios-xnu-kernel/crypto/mc_provider.c:1-45`（commit `e72c3edd61e1fde30a1588fabdfb6c00b97b861e`，MIT）：在 `register_crypto_functions()` 中一次性注册 `MD5`、`SHA-1`、`SHA-256`、`SHA-384`、`SHA-512`、HMAC、HMAC-DRBG PRNG 与 AES（`mc_digests.c` + `mc_aes.c` + `mc_provider.c` 共 1,667 行），可直接消除加密函数指针空洞。
   - `REF /Users/lingion_k/unixnu-upstream-20261208/scripts/build-corecrypto-14.py:1-144`（commit `0ae5817064e64896e2bdb1b73ec5bbce6d7d68ff`，BSD-2-Clause-Patent）与 `patches/xnu/source-corecrypto14-bootstrap.patch:1-40`：官方主仓已提供 `ONLYA/corecrypto-2023` 编译与启动引导方案。
   - `REF /Users/lingion_k/unixnu-external-refs/hakios-xnu-kernel/security/amfi/miniamfi.c:1-45`（commit `e72c3edd61e1fde30a1588fabdfb6c00b97b861e`，MIT/APSL-2.0）：提供完整 `amfi` 接口表与签名 entitlement 解析，比当前仅限 PID 1 request 90 的窄桩更通用。
   - `REF /Users/lingion_k/unixnu-external-refs/UniXNU-kenzo/patches/armcpu-gicv2.patch:1-90` 与 `package/NativeSdhciBlock.cpp:1-75`（commit `cefdb82b25dec35c99ecc588f71333e445947d56`，`NativeSdhciBlock.cpp` 带 `BSD-2-Clause-Patent` SPDX 头）：提供高通 GICv2（`qcom,msm-qgic2`）与高通 SDHCI 3.0（`SDCC1 @ 0x07824900` 与 `SDCC2 @ 0x07864900`）已实机跑通 SpringBoard 的统一实现。
   - `REF /Users/lingion_k/exp25-scratch/xnu/osfmk/arm/rtclock.c:361-395`（commit `494ffe1c29d37ca720c37328feb83069c9641b67`）：若 `deadline <= now`，`deadline_to_decrementer()` 返回 `DECREMENTER_MIN = 0xA`（10 ticks），结合 `ArmCpu` 的 GICv2 中断确认或电平触发配置缺陷或汇编分号截断，可解释 `exp-29` 在 `1.0010 s` 内爆发 `50,014` 次 `rtclock_intr` 并随后停摆的现象。

## 二、三条候选路线对比（供用户确认主线方向）

| 路线 | 核心做法 | 优点与风险 | 适用前提 |
| --- | --- | --- | --- |
| 路线一：留在当前分支增量推进 iOS 12.4.1 `exp-30`（GOAL 契约已锁定本路线） | 1. 修复 `native-y35a-armcpu-gic-v1.patch` 与 `0004` 的 `;` 内联汇编（已完成：`a83aca7`，实测 15 处拆分 = gic-v1 14 + 0004 1，第 155/194/753 行由 33 号补丁接管）并排查 `50 kHz` 定时器风暴；2. 接入 `hakios` 洁净室 `minicrypto` 4903 适配壳（见 exp30-integration-plan.md §0–1）补全 `MD5Init` 等全部 `g_crypto_funcs`；3. 通过 `apple-oss-distributions/hfs-407.30.1/core/` 静态 `vfs_fsadd` 内建挂入 HFSX `vfc_mountroot` | 与当前 `GOAL.md`、补丁基线和现有 CI 管道连续兼容，能最快验证 `md0` 根挂载与 `/sbin/launchd` `execve`；缺点是仍需背负当前分支复杂的定制脚本与历史债务 | GOAL 会话契约已锁定沿本分支推进，无需再等待路线拍板 |
| 路线二：对齐官方 `UniXNU` Format 2 设备仓 | 新建标准 `board.toml` 设备仓，使用官方 `0ae5817` 工具链与 `UniXNU-kenzo` 经验证的 `armcpu-gicv2.patch` 与 `NativeSdhciBlock.cpp`，将 35 个补丁精简至约 5 个板级补丁 | 彻底消除 26,700 行定制胶水脚本与子模块断链，自动同步官方修复；但需要重新处理 `pivot-ios12.md` 裁决并补充 MSM8916 用户态加密指令模拟与 4K 签名缓存 | 需用户明确批准从当前私有定制树迁移到官方 Format 2 架构 |
| 路线三：参考或迁移至 `hakios-xnu-kernel` 路线 | 直接借鉴或采用 HakiOS 洁净室读写 APFS、minicrypto、miniamfi 与 `coreprime-ios` 已实机验证的 MSM8916 启动方案 | 已有同款 MSM8916 手机跑通 SpringBoard 的完整先验链路；缺点是内核与引导器技术栈完全替换，现有 29 轮工作需整体重构 | 需用户明确批准更换内核底座 |

## 三、`exp-30` 单一变量设计（2026-12-09 合并独立反证后的修订版）

本节为权威版本，合并了独立反证代理的 9 项有效发现（HIGH-1/2/3/4/5/6、MED-7/8/9；MED-10 已证伪：exp-29 run plan 实际存在于 `evidence/run-plans/Y35A-EXP-20261208-29-run-plan.md`）。初版把加密、汇编修复与 HFSX 挂载同时列为 exp-30 内容，违反 GOAL 单一变量原则，本版裁决如下。

### 3.0 单变量拆分裁决

- **exp-30 = 汇编语义恢复候选**：唯一处理变量是 15 处内联汇编分号修复（`a83aca7` 已应用，字节级重推导验证）。不加 minicrypto、不加 HFS、不动任何其他补丁。目的：(a) 证实修复后的屏障/EOI/SGI/计数器读指令真实生效；(b) 用同内核对照裁决 `50 kHz` 定时器风暴是否由分号截断（`isb`/`dsb sy` 丢失、`mrs cntvct_el0` 丢失）引起。
- **exp-31 = HFSX 根挂载候选**：`exp30-integration-plan.md` 的 minicrypto 4903 适配 + HFS 静态编入整体后移为 exp-31 实施设计，其前置门禁改为「exp-30 已裁决且定时器风暴已解释或已修复」。exp-31 必须使用 HFS 专用源补丁（load `com.apple.filesystems.hfs`、精确匹配 `hfs` VFS 名、拒绝重复与非法 vfsops），不复用 APFS 专用 loader（`native-y35a-apfs-preroot-provider-v2.patch:56-57` 硬编码 `com.apple.filesystems.apfs`），并显式禁用 `y35a-apfs-root` boot 路径。
- **Ruling**：若 exp-30 后风暴仍在，exp-31 前插入 exp-30b 定时器专项（GICv2 PPI 19 电平触发/挂起位清除路径），不得带未解释的 50 kHz 风暴进入挂载实验。

### 3.1 exp-30 实验绑定（REFERENCE→DESIGN 契约字段）

- **实验 ID**：`Y35A-EXP-20261209-30`；**parent**：`Y35A-EXP-20261208-29`（kernel `b255bce64ed01fefba76933afc9e26fb5d706ccc8086219ae4ab83b87f538b40`，源码 HEAD `27132c2752fd2b88848d8f9a62ac95e510da03e3`，run plan commit `6d25e3d`，verdict PASS-WITH-CAVEATS / ROOT_OR_SETCONF_PROGRESS）。
- **唯一假设（H-EXP30-ASM）**：分号截断使 gic-v1 中 `isb`/`dsb sy` 屏障、EOI 后屏障与 `mrs cntvct_el0` 计数器读被静默丢弃；恢复这些指令后，等待窗内 `rtclock_intr` 频率从约 49,963.9 Hz 降至正常范围（≤5,000 Hz），或风暴依旧（则根因在 GICv2 触发配置/重设路径，转 exp-30b）。
- **竞争假设**：H-A1 风暴由 `DECREMENTER_MIN=0xA` 高频重设引起（`rtclock.c:361-395`，与分号无关）；H-A2 风暴由 GICv2 PPI 19 电平触发未清挂起引起。三假设的判别证据 = 修复前后同窗口 `0x8E−0x88` 计数差与新增计数器读槽位。
- **控制变量（冻结共同加载器与仪器）**：candidate 与 baseline 的 boot3.img 结构、QCDT、内存窗口、`ramdisk-hfs.raw`（42,991,616 B HFSX）、boot args（`-v serial=3 cpus=1 debug=0x8 rd=md0`）、全部探针补丁与槽位写入完全一致；唯一差异 = 15 处拆分后的汇编语句。baseline 直接复用 exp-29 已裁决捕捉页（allowlist 哈希 `14f10bf0...`/`1584628b...`/`315223cc...` 三选其一按 run plan），不重新上机采 baseline。
- **正负对照定义**：正对照 = exp-29 已裁决页（旧指令语义，风暴存在，`0x8E−0x88=50014`）；负对照 = 候选页若前缀不匹配或仪器槽缺失则判 INCONCLUSIVE 而非失败。两页的可执行仪器必须逐槽位一致（LINKED-GATE 断言仪器写入点字节级相同）。
- **provenance 完整绑定**（构建时由 CI 写全，禁止只写解压 kernelcache SHA）：IPSW 全量 size/SHA（`8a7f0750...`）、BuildManifest 身份与 kernelcache 成员、解压 cache bytes/SHA（`70e80388...`）、native manifest 三组 r208 JSON 的 SHA、全部补丁 SHA（含 `a83aca7` 后 0004=`0896df12...`、provenance=`d6ef567c...`）、XnuPrelink revision（`34c8064`）、native Actions run/artifact 身份、最终 kernel/boot3.img SHA。
- **新增仪器槽位**（已实测全部补丁宏扫描零写入者，无碰撞；扫描口径 = `gPanicBase + 0xF000 + 8*slot` 槽域宏，排除 arminit-ladder 的 `Y35A_C_MARK`——它是 `0x859f0000 + mark` 身份窗口字节偏移，非槽索引，其 0x608..0x670 参数与本槽域无地址重叠；128 个槽索引参数中此 7 槽零命中，解码器亦无同址标签）：`0x61`=修复版 counter() 读回值低 32 位有效性标记、`0x62`=EOI 路径执行计数、`0x63`=SGI 发送路径执行计数、`0x64`=enableCPUTimeBase 调用值、`0x69`=等待窗第 2 秒 `rtclock_intr` 计数、`0x6A`=等待窗第 3 秒计数、`0x6B`=最后一次 `deadline_to_decrementer` 返回值。全返回路径覆盖：每条被修复语句所在函数的入口/返回都有既有或新增槽位，缺任一仪器槽的组合判 INCONCLUSIVE。
- **解码器契约**：统一用 `scripts/y35a/decode_y35a_page.py --expect-kernel-prefix <16-hex>`；新槽位标签与负测试（stale prefix 拒绝、保留槽非零 exit 2、缺仪器槽 INCONCLUSIVE、`0x6F`/`0x70` 正确标签、timer 边界）由回归测试锁死；历史 `exp29_analyze.py` 不可变。
- **运行规程（继承 exp-29 run plan 实测字段）**：恰好一次 RAM-only boot；usb_watch 240 s；boot 后等 27 s watchdog 窗；capture 180 s fastboot wait；最多 3 次 `oem y35a panic` + upload 间隔 10 s、要求 69,632 B；G0 = lk2nd-msm8916 / 0.5 / unlocked=yes / secure=no / efff9d92 / max-download-size ≥ 56,137,728；nonce 由 run plan 生成并写入页内校验；禁 flash/erase/GPT 写/RPMB/eFuse/relock/adb 数据写/二次 boot/同输入自动重试。
- **成功**：保留槽全零、prefix 匹配、`0x61..0x64` 仪器齐全，且等待窗频率 ≤5,000 Hz（H-EXP30-ASM 成立）；或仪器齐全但风暴依旧（H-EXP30-ASM 证伪，H-A1/H-A2 存活，同样是有裁决价值的 PASS-WITH-CAVEATS）。
- **失败**：KNUF panic、看门狗前仪器槽写入路径本身崩溃。
- **INCONCLUSIVE**：无新鲜 candidate 页、prefix 不匹配、仪器槽缺失、fastboot 超时窗未返回。
- **失败/不可判定后下一离线动作**：立即 `device_run_allowed=false`，进入 ADJUDICATION 或 LEARN，按 `0x69/0x6A/0x6B` 分层定位（vfs_fsadd 之前的失败归 loader/仪器层，注册与 mountroot 之间归选择层——本实验无 HFS，故所有失败均在 ASM/定时器层），不改写历史证据，不申请第二次同输入上机。

### 3.2 后续 exp-31 的补充绑定要求（从反证继承，实施时写入其 run plan）

- 冻结共同加载器后唯一处理变量 = HFS 提供者在精确依赖闭包 prelink/静态表中的存在性；treatment 与 control 的完整组件清单必须公布，任何额外组件差异显式分类后才可声称单变量（MED-7）。
- 正对照必须证实 HFS 真实加载：恰好一个非 bogus `hfs` vfstable 条目、合法 vfsops、`VFC_VFSCANMOUNTROOT`、`hfs_init_zones` witness；personality-only 或零提供者结果判对照失败而非挂载实验（HIGH-3）。
- 失败分层：`vfs_fsadd` 前 = prelink/loader 失败；注册与 mountroot 之间 = 注册/选择失败；之后才许解读为 HFS 挂载进展（HIGH-5）。LINKED-GATE 须查绑定、依赖闭包、指令保真与加载序几何。
