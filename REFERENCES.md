# UniXNU 本地参考仓库索引

更新时间：2026-12-09。所有本地路径与提交哈希均于当日通过 `git rev-parse HEAD` 实测确认，取代此前将 6 个仓库误记为同一哈希 `81a77736d32d980ad65fd1a55cafcf7ced3c0f10` 的旧表。使用前若发生拉取或切换分支，必须重新核对提交哈希。

## 官方 UniXNU 上游仓库（已同步至本地）

| 仓库 | 本地路径 | 当前提交 | 上游地址与许可证 | 主要用途与可复用入口 |
| --- | --- | --- | --- | --- |
| UniXNU 主仓 | `/Users/lingion_k/unixnu-upstream-20261208` | `0ae5817064e64896e2bdb1b73ec5bbce6d7d68ff` | `https://github.com/UniXNU/UniXNU`（BSD-2-Clause-Patent） | Format 2 统一构建驱动、410 设备清单 `devices.toml`、`scripts/build-corecrypto-14.py`、`scripts/relocate-xnu-cache.py`、`patches/xnu/source-corecrypto14-bootstrap.patch` |
| ArmCpu（子模块） | `/Users/lingion_k/unixnu-upstream-20261208/drivers/ArmCpu` | `7620b6517dd101e13467d1bf7eb27602ea6b2d2a` | `https://github.com/UniXNU/ArmCpu`（BSD-2-Clause-Patent） | 官方 ARM64 CPU、GIC、定时器与睡眠驱动 |
| XnuPrelink（子模块） | `/Users/lingion_k/unixnu-upstream-20261208/kits/XnuPrelink` | `34c80648e10bb08c13c44502e165fab37342049f` | `https://github.com/UniXNU/XnuPrelink`（BSD-2-Clause-Patent） | 官方内核 prelink 与 fileset 发射器 `emit_prelink.py`、`native_prelink.py` |
| DarwinBoot（子模块） | `/Users/lingion_k/unixnu-upstream-20261208/drivers/DarwinBoot` | `59fcf5d493a579d1a8a81b758a06686ff23f3910` | `https://github.com/UniXNU/DarwinBoot`（BSD-2-Clause-Patent） | 官方 ARM64 UEFI 加载器、内存窗口与带外回收 |
| ArmDTPlatform（子模块） | `/Users/lingion_k/unixnu-upstream-20261208/drivers/ArmDTPlatform` | `e8bd8d5de395c6cbc00d762c1bef57dbd15a448d` | `https://github.com/UniXNU/ArmDTPlatform`（BSD-2-Clause-Patent） | 官方设备树平台专家 |
| SoftwareAES（子模块） | `/Users/lingion_k/unixnu-upstream-20261208/drivers/SoftwareAES` | `e060206f9128b40569edf12b46991828fa4633d3` | `https://github.com/UniXNU/SoftwareAES`（BSD-2-Clause-Patent） | 软件 AES-CBC 与 FairPlay 本地包装驱动 |
| RamBlock（子模块） | `/Users/lingion_k/unixnu-upstream-20261208/drivers/RamBlock` | `00a6e5dd6bb1709e817e13daec7986308cfb6d0f` | `https://github.com/UniXNU/RamBlock`（BSD-2-Clause-Patent） | 内存块设备与持久化 APFS 根和 Data 卷发布 |
| GopFramebuffer（子模块） | `/Users/lingion_k/unixnu-upstream-20261208/drivers/GopFramebuffer` | `2bb3503f0d6206a14011abe5104448e82700f19d` | `https://github.com/UniXNU/GopFramebuffer`（BSD-2-Clause-Patent） | 显示帧缓冲与 MobileFramebuffer 集成 |
| AppleKeyStoreState（子模块） | `/Users/lingion_k/unixnu-upstream-20261208/drivers/AppleKeyStoreState` | `309cf58559f4671cc8541c9375440801a698c671` | `https://github.com/UniXNU/AppleKeyStoreState`（BSD-2-Clause-Patent） | AppleKeyStore 状态与选择器处理 |
| VerifiedRoot（子模块） | `/Users/lingion_k/unixnu-upstream-20261208/kits/VerifiedRoot` | `974f043d0c71ba2e60331483a41c6c6d35274ee3` | `https://github.com/UniXNU/VerifiedRoot`（BSD-2-Clause-Patent） | 签名块校验套件 |
| UniXNU 组织近期独立仓库集合 | `/Users/lingion_k/unixnu-upstream-20261209-org/` | 见下述 10 项 | `https://github.com/UniXNU` | 包含近期更新的 `LLM-Docs`（`cc80d23`）、`UniXNU-sheng`（`632d260`）、`NativeMetal`（`e6fc480`）、`uefi-sheng`（`e0dcc11`）、`UniXNU-sm8550-common`（`2dc650c`）、`ShengUfs`（`8f7ea0f`）、`QcomDwc3`（`f5edd26`）、`QcaBluetooth`（`a474093`）、`Ath12kWifi`（`61c3fac`）、`metal2vulkan`（`0c9db49`） |

## Apple 开源基线仓库（本地只读参考）

| 仓库 | 本地路径 | 当前提交 | 上游地址与许可证 | 主要用途与注意事项 |
| --- | --- | --- | --- | --- |
| xnu-4903.270.47 | `/Users/lingion_k/exp25-scratch/xnu` | `494ffe1c29d37ca720c37328feb83069c9641b67` | `https://github.com/apple-oss-distributions/xnu`（APSL-2.0） | Y35A iOS 12.4.1 当前固定 XNU 源码基线 |
| hfs-407.30.1 | `/Users/lingion_k/unixnu-ref-hfs-407.30.1` | `8739f992afd296878117b2ba93490e72c26d4b47` | `https://github.com/apple-oss-distributions/hfs`（APSL-2.0） | 含完整 `core/` 目录（39 个 C 与 C++ 内核源文件，`hfs_vfsops.c` 等），可用于 XNU 4903 内置 HFSX 根文件系统评估 |
| hfs-407.200.4 | `/Users/lingion_k/unixnu-ref-hfs-407.200.4` | `2e3304603398416f79a2fd93ed6c9d7ac4d446ad` | `https://github.com/apple-oss-distributions/hfs`（APSL-2.0） | 仅含用户态工具，Apple 官方发布中已剔除 `core/` 内核源码，不能作为内核 HFS VFS 来源 |

## 社区与第三方可复用参考仓库

| 仓库 | 本地路径或状态 | 当前提交 | 上游地址与许可证 | 主要用途与可复用入口 |
| --- | --- | --- | --- | --- |
| UniXNU-kenzo | `/Users/lingion_k/unixnu-external-refs/UniXNU-kenzo` | `cefdb82b25dec35c99ecc588f71333e445947d56` | `https://github.com/CodeDevB7/UniXNU-kenzo`（`NativeSdhciBlock.cpp` 带 `BSD-2-Clause-Patent` SPDX 头；仓库根目录无单独 LICENSE 文件，引用前需核对单文件许可） | 2 GiB RAM Qualcomm MSM8956 GICv2 设备已跑通 iPadOS 17.7.11 SpringBoard；含 `patches/armcpu-gicv2.patch` 与统一高通 SDHCI 3.0 驱动 `package/NativeSdhciBlock.cpp`（与 MSM8916 同为 `SDCC1 0x07824900` 与 `SDCC2 0x07864900`） |
| hakios-xnu-kernel | `/Users/lingion_k/unixnu-external-refs/hakios-xnu-kernel` | `e72c3edd61e1fde30a1588fabdfb6c00b97b861e` | `https://github.com/oosexgang/hakios-xnu-kernel`（MIT 与 APSL-2.0） | 洁净室内核加密提供者 `crypto/mc_provider.c`、`mc_digests.c`、`mc_aes.c`（1,667 行，覆盖 MD5、SHA1、SHA256、SHA384、SHA512、HMAC、DRBG、AES）、洁净室读写 APFS `fs/apfs/`、洁净室 AMFI `security/amfi/miniamfi.c` |
| coreprime-ios | 仅远程只读研读（未克隆复制） | 2026-11-04 远端主分支 | `https://github.com/tadashiutau/coreprime-ios`（仓库未声明开源许可证，禁止直接复制源码，仅作硬件先验研究参考） | 同款 Qualcomm MSM8916 4 核 Cortex-A53 手机通过 lk2nd 与 microSD APFS 启动 iOS 16.5 至 SpringBoard；记录无 ARMv8 加密指令模拟、无 PSCI 时 APCS ACC 启核及 4K dyld 共享缓存签名重算等 MSM8916 关键经验 |

## Vendored 源码归属（exp-31 入链切片）

- minicrypto（order 36，`patches/xnu/native-y35a-minicrypto-v1.patch`）：来自 `hakios-xnu-kernel` commit `e72c3edd61e1fde30a1588fabdfb6c00b97b861e` 的 `crypto/mc_digests.c`、`crypto/mc_aes.c`、`crypto/minicrypto.h`，APSL-2.0 许可（上游 NOTICE.md 明示 `crypto/`、`fs/`、`security/` 等内核树目录随 Apple xnu 按 APSL-2.0 分发；MIT 仅覆盖其 `tools/`、文档等，此前本行误记为 MIT，2026-12-12 按 NOTICE.md 更正），vendored 文件原样保留版权头；已记录源码适配两处：`mc_digests.c` 在 ccdigest_final_64be extern 后插入五个 static inline 桥，把新一代 corecrypto 的值风格 `cc_load/cc_store` 帮助函数落到 4903 `cc_priv.h` 的语句风格 `CC_LOAD/CC_STORE` 宏族（首编译 run 48357298701 裁决）；`mc_aes.c` 在 string.h 后补 `stdbool.h` include（第二次编译 run 48368013658 裁决）；4903 注册壳 `scripts/ci/templates/y35a_minicrypto_4903.c` 为本仓原创。
- hfs core（order 37，`patches/xnu/native-y35a-hfs-root-v1.patch`）：来自 `apple-oss-distributions/hfs` commit `8739f992afd296878117b2ba93490e72c26d4b47` 的 `core/` 38 个 .c 与 30 个 .h 加 `hfs_encodings/hfs_encodings.h`，APSL-2.0，文件头自带 Apple 许可声明原样保留；已记录源码适配三处：`hfs_iokit.h` 的闭源 AppleKeyStore include 换为本地类型桩 `y35a_aks_stub.h`；`hfs_journal.c` 的用户态 `sysctlbyname` 换为内核 KPI `kernel_sysctlbyname`（extern 加在 sys/sysctl.h include 后，首编译 run 48357298701 裁决）；`hfs_readwrite.c` 在首个 sys/ubc.h include 后加 KPI 名 shim，把 `ubc_create_upl` 路由到 `ubc_create_upl_kernel(…, VM_KERN_MEMORY_FILE)`（第二次编译 run 48368013658 裁决，内核先例 decmpfs.c）；派生胶水 `y35a_hfs_glue.c` 注明基于 `hfs_iokit.cpp` start()。
- miniamfi swap（order 39，`patches/xnu/native-y35a-miniamfi-v1.patch`）：entitlement 查询体来自 `hakios-xnu-kernel` commit `e72c3edd61e1fde30a1588fabdfb6c00b97b861e` 的 `security/amfi/miniamfi_entitlements.cpp`（142 行，APSL-2.0，上游 NOTICE.md `security/` 条目），落位 `libkern/amfi/miniamfi_entitlements.cpp`，原始描述头逐字保留；已记录源码适配两处：string.h include 后插入 compat 桥 include；`OSUnserializeXML(text, NULL)` 第二参加显式 `(OSString **)NULL` 转型——4903 `OSUnserialize.h` 声明 :67/:93 两个重载（`OSString**` 与 `size_t` 二参皆可由裸 NULL 转换，调用歧义），显式转型选定二参重载、errorString=NULL 语义与上游一致（native 首编译 run 48955496806 裁决）。桥头 `libkern/amfi/y35a_amfi_compat_4903.h` 为本仓原创，四个 define 把 12377 的 `KERN_NOT_FOUND`/`kalloc_data`/`kfree_data`/`Z_WAITOK` 落到 4903 KPI。4903 注册壳 `scripts/ci/templates/y35a_miniamfi_4903.c` 为本仓原创重写（蓝本为同 pin `kernel/overlay/bsd/kern/kern_minimac.c` 的 AMFI 半边与 `security/amfi/miniamfi.c` 的查询委托面；4903 无 amfi_t 消费者、mpo_vnode_check_signature_t 为 9 参、无 STARTUP rank 宏，不可直接照抄）；order-39 对 order-6 的 `bsd/kern/kern_phase_a_amfi.c` 做原位整体换体，文件名、init 符号与 order-6 conf 行不动（order-37 hfs 依赖该 context）。
- 三个补丁均由 `scripts/ci/vendor_minicrypto.py` / `scripts/ci/vendor_hfs_core.py` / `scripts/ci/vendor_miniamfi.py` 从上述 pin 可复现生成，`scripts/ci/verify_y35a_vendor_provenance.py` 在 CI 断言字节一致。

## 历史外置参考根说明

旧索引根 `/Volumes/Mobile/unixnu-research/UniXNU-y35a/upstream-refresh/2026-11-11/sources/` 属于 2026-11-11 历史外置快照，曾因外置盘 I/O 错误暂停广域扫描。当前主线以本文件上列本地已核对提交为准；如需查阅 `linux-msm8916` 或 `lk2nd-msm8916-mainline`，必须单独核实精确路径及真实 `git rev-parse HEAD` 后再登记。

## 使用规则

写代码、修补丁或解释启动失败前，必须先检索上列对应仓库中的函数名、符号、compatible、寄存器、错误串和启动顺序，并在账本记录精确的 `path:line`、提交哈希和许可证边界。禁止在未检查现成开源实现前从头重写同类驱动或加密与文件系统子系统。
