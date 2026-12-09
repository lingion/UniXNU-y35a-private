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
| 路线一：留在当前分支增量推进 iOS 12.4.1 `exp-30` | 1. 修复 `native-y35a-armcpu-gic-v1.patch` 与 `0004` 的 14 处 `;` 内联汇编并排查 `50 kHz` 定时器风暴；2. 接入 `hakios` 洁净室 `minicrypto`（或 `build-corecrypto-14.py`）补全 `MD5Init` 等全部 `g_crypto_funcs`；3. 通过 `apple-oss-distributions/hfs-407.30.1/core/` 静态内建或更新版 `XnuPrelink` 挂入 HFSX `vfc_mountroot` | 与当前 `GOAL.md`、35 个补丁基线和现有 CI 管道连续兼容，能最快验证 `md0` 根挂载与 `/sbin/launchd` `execve`；缺点是仍需背负当前分支复杂的定制脚本与历史债务 | 不改变当前目标系统，可立即作为 `exp-30` 默认设计落地 |
| 路线二：对齐官方 `UniXNU` Format 2 设备仓 | 新建标准 `board.toml` 设备仓，使用官方 `0ae5817` 工具链与 `UniXNU-kenzo` 经验证的 `armcpu-gicv2.patch` 与 `NativeSdhciBlock.cpp`，将 35 个补丁精简至约 5 个板级补丁 | 彻底消除 26,700 行定制胶水脚本与子模块断链，自动同步官方修复；但需要重新处理 `pivot-ios12.md` 裁决并补充 MSM8916 用户态加密指令模拟与 4K 签名缓存 | 需用户明确批准从当前私有定制树迁移到官方 Format 2 架构 |
| 路线三：参考或迁移至 `hakios-xnu-kernel` 路线 | 直接借鉴或采用 HakiOS 洁净室读写 APFS、minicrypto、miniamfi 与 `coreprime-ios` 已实机验证的 MSM8916 启动方案 | 已有同款 MSM8916 手机跑通 SpringBoard 的完整先验链路；缺点是内核与引导器技术栈完全替换，现有 29 轮工作需整体重构 | 需用户明确批准更换内核底座 |

## 三、`exp-30` 单一假设设计（若沿路线一推进）

由于在没有消除 P0 级定时器和内联汇编缺陷前同时引入 HFSX 挂载会混淆变量，按 `GOAL.md` 单一变量原则建议将 `exp-30` 严格拆为两小步或明确先决门禁：

### `exp-30` 唯一假设与设计参数

- **前置代码卫生门禁（进入 `exp-30` 构建前必做）**：
  1. 清理 `patches/xnu/native-y35a-armcpu-gic-v1.patch` 与 `patches/arm-driver-4903/0004-armcpu-sgi-probe-constraints.patch` 全部 14 处 `;` 内联汇编，并在 `LINKED-GATE` 加入反汇编验证。
  2. 核查 `50,014` 次 `rtclock_intr` 风暴根因（确认 `GICv2` `PPI 19` 触发方式与 `rtclock_intr` 返回前重设 `CNTP_TVAL_EL0` 路径是否因 `DECREMENTER_MIN` 或未清挂起位导致连续重入）。
- **核心单一假设（H-EXP30-HFSX）**：在保持 `ramdisk-hfs.raw`（42,991,616 B，HFSX）不变、并具备完整 `g_crypto_funcs`（含 `MD5Init`）的前提下，将 `apple-oss-distributions/hfs-407.30.1` 的 `core/`（通过 `vfs_fsadd` 注册 `VFS_TBLCANMOUNTROOT`）或等价 HFS prelink KEXT 编入镜像后，`vfs_mountroot()` 将对 `md0` 返回 `0`（不再返回 `ENODEV=19`），并推进至 `load_init_program("/sbin/launchd")`（槽位 `0x5E`）。
- **控制变量**：保持 `boot3.img`、QCDT、内存窗口与 `ramdisk-hfs.raw` 不变；不再复用 per-experiment 复制粘贴的 `expNN_analyze.py`，统一调用 `scripts/y35a/decode_y35a_page.py --expect-kernel-prefix <16-hex>` 校验全槽位 `0x01..0xFF`、保留槽全零与 `19.2 MHz` 定时器频率。
- **成功条件**：
  1. `LINKED-GATE` 确认镜像中存在 HFS `vfs_fsadd` 符号与 `MD5Init` 有效后端且无 `;` 内联汇编遗留。
  2. 唯一一次 RAM-only 上机回读中，保留槽严格为 0，`0x67=0x67`（`vfs_mountroot ok`）且 `0x68=0`，同时记录 `0x5C`（`bsdinit_task`）或 `0x5E`（`load_init_program`），且定时器中断频率处于正常范围（不高于 `5,000 Hz`）。
- **失败条件与不可判定条件**：
  - 失败：`0x68` 仍返回非零错误码（如 `ENODEV=19` 或 `EINVAL=22`），或命中 `KNUF` panic（如 `MD5Init` 空指针或 HFS 卷校验失败）。
  - 不可判定：缺少新鲜 `baseline-page.bin` 与 `candidate-page.bin`，或 `0x10008` 前缀与本次内核 SHA-256 前 8 字节不匹配，或 `fastboot` 未在超时窗内返回导致无采集页。
- **失败后下一离线动作**：立即保持 `device_run_allowed=false`，依据 `decode_y35a_page.py` 输出的 `0x68` 错误码与 `KNUF` 栈回溯，对比 `hfs-407.30.1` 的 `hfs_mount` 返回点与 `ramdisk-hfs.raw` 扇区格式，或改走 `XnuPrelink`（`34c8064`）官方预链接方案。
