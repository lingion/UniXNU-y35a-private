# exp-30 集成实施设计：完整加密提供者 + HFS 静态编入

编制：2026-12-09，只读设计代理。上游总纲见 [exp30-reference-and-design.md](exp30-reference-and-design.md)。
本文所有行号均已在当日实际打开核对。禁止本地构建；全部编译验证走 GitHub Actions（GOAL CI-only 铁律）。

> 2026-12-09 修订注：按总纲 §3.0 单变量拆分裁决，本文的 minicrypto + HFS 实施清单整体后移为 **exp-31**；exp-30 只做汇编语义恢复候选（15 处拆分已应用）。本文前置门禁相应改为「exp-30 已裁决且 50 kHz 定时器风暴已解释或已修复」。文中「exp-30」字样按此映射读作 exp-31，实施轮按其 run plan 重新编号绑定。

## 0. 关键新发现：hakios minicrypto 不是 4903 的直接可用件（修正总审计的表述）

`hakios-xnu-kernel` 的目标是 Darwin 27（iOS 26 代）：`build.config.darwin27:8` 明写 IPSW `24B119 is Darwin 27.2`。
它的 `crypto/mc_provider.c:696-749` 初始化的 `struct crypto_functions` 是 Darwin 27 版函数表，与 XNU 4903
（`libkern/libkern/crypto/register_crypto.h:121-191`，共 47 个字段）存在双向差异：

### 0.1 hakios 有、4903 没有的字段（16 个，直接照抄会编译失败）

`mc_provider.c:731-748` 的以下指定初始化成员在 4903 头文件中不存在（已逐字段 grep 核对为零命中）：

| 组 | 字段 |
| --- | --- |
| random（4） | `random_generate_fn` `random_uniform_fn` `random_kmem_ctx_size_fn` `random_kmem_init_fn` |
| digest 新 KPI（5） | `digest_ctx_size_fn` `digest_init_fn` `digest_update_fn` `digest_final_fn` `digest_fn` |
| hmac 新 KPI（7） | `hmac_ctx_size_fn` `hmac_init_fn` `hmac_update_fn` `hmac_final_generate_fn` `hmac_final_verify_fn` `hmac_generate_fn` `hmac_verify_fn` |

另有两处基础设施 API 在 4903 不存在（全仓 grep 零命中）：
1. `STARTUP(EARLY_BOOT, STARTUP_RANK_FIRST, minicrypto_init)`（`mc_provider.c:776`）与 `__startup_func`：4903 无启动调用宏体系。
2. `register_and_init_prng(struct cckprng_ctx *, &mc_prng_funcs)`（`mc_provider.c:772`）：4903 的 PRNG 在 `osfmk/prng/prng_random.c`，用 `prng_fns` 旧接口（本仓 17 号补丁正是针对它），无 `cckprng` KPI。

### 0.2 4903 有、hakios 未填的字段（17 个，注册后为 NULL）

`ccaes_xts_encrypt/decrypt`（2）、`ccaes_gcm_encrypt/decrypt`（2）、`ccgcm_init_with_iv_fn` `ccgcm_inc_iv_fn`（2）、
`ccrc4_info`（1）、`ccblowfish_ecb_encrypt/decrypt`（2）、`cccast_ecb_encrypt/decrypt`（2）、
`ccpad_xts_encrypt_fn` `ccpad_xts_decrypt_fn`（2）、`ccpad_cts3_encrypt_fn` `ccpad_cts3_decrypt_fn`（2）、
`ccrsa_make_pub_fn` `ccrsa_verify_pkcs1v15_fn`（2）。合计 17。

对 exp-30（HFSX 根挂载）这 17 个都不在调用路径上：HFS 挂载只需要 `MD5Init/Update/Final`
（`hfs-407.30.1/core/hfs_vfsops.c:4213-4216`，经 `libkern/crypto/corecrypto_md5.c:41-58` 走
`g_crypto_funcs->ccmd5_di + ccdigest_init_fn/update_fn`）。XTS/GCM/RSA 是后续 APFS、ESP、签名校验才需要的。
设计要求：这 17 个字段用显式拒绝桩填充（照抄 hakios 自己的 refused 模式，`mc_provider.c:557-593`），
返回 `CCMODE_NOT_SUPPORTED` 类错误而非留 NULL 裸崩溃；`ccmode` 结构体的 `size/block_size/init` 必须填合法值。
（`CCMODE_NOT_SUPPORTED` 常量在 4903 `EXTERNAL_HEADERS/corecrypto/ccmode.h` 的存在性须在首个 CI 编译探针确认，缺失则在适配层自定义等值负错误码。）

### 0.3 可直接复用的部分（这是"验证与微调"的主 body）

- `mc_digests.c`（MD5/SHA1/SHA384/SHA512 纯 C 实现，RFC 1321/FIPS 180-4，自带开机自测 `mc_digest_selftest`）：
  仅依赖 `ccdigest.h/ccdigest_priv.h/cc_priv.h/ccsha1.h/ccsha2.h`（4903 `EXTERNAL_HEADERS/corecrypto/` 全部存在，已核对）
  和内核内建 `ccdigest_final_64be`（4903 `osfmk/conf/files:330` 已编译）。基本零改动。
- `mc_aes.c`（AES ECB/CBC/CTR + `mc_aes_selftest`）：同样只依赖 corecrypto 公共头。基本零改动。
- `mc_provider.c` 的通用 `ccdigest_init/update`、`cchmac_*` 直接取内核内建实现
  （4903 `osfmk/conf/files:324-329` 已编译 `ccdigest_init/update` 与 `cchmac` 全套）；
  `ccsha256_di()` 访问器 4903 存在（`osfmk/corecrypto/ccsha2/src/ccsha256_di.c:42`）。
- 需要重写的只有注册壳：删 16 个新 KPI 字段、删 `STARTUP` 与 `cckprng` 注册、SHA256 取 `ccsha256_di()`、
  补 17 个拒绝桩，改为显式函数 `y35a_minicrypto_init()`。预计新壳 <300 行。

## 1. 加密提供者路线对比与推荐

| 路线 | 事实 | 结论 |
| --- | --- | --- |
| A. hakios minicrypto 适配（推荐） | 算法体 `mc_digests.c`+`mc_aes.c` 与 4903 ABI 兼容（§0.3），只需重写注册壳；MIT 许可，开机自测内建 | 改动最小、CI 编译面最小、失败可定位（自测 panic 带具体算法名） |
| B. 官方 `build-corecrypto-14.py` | `scripts/build-corecrypto-14.py:1-6` 自述"仅 ABI 验证编译，不注册提供者"；依赖 `refer/corecrypto-2023`（ONLYA pin `11fba65b`）、pbxproj 解析与生成头，另需 `source-corecrypto14-bootstrap.patch` 接线 | 功能最全但接入成本高（完整 corecrypto 构建进 CI + 注册引导），留作 exp-31+ 若需要 XTS/GCM/RSA 时再升级 |

推荐 A。 vendoring 方式：新增 `scripts/ci/vendor_minicrypto.py`，从 pinned
`/Users/lingion_k/unixnu-external-refs/hakios-xnu-kernel`（commit `e72c3edd61e1fde30a1588fabdfb6c00b97b861e`）
提取 `crypto/mc_digests.c`、`mc_aes.c`、`minicrypto.h` 原文（保留 MIT 头），加上新写的 4903 注册壳与拒绝桩，
生成单一补丁 `patches/xnu/native-y35a-minicrypto-v1.patch`（order 35），把文件落到 `libkern/minicrypto/`。
manifest 记录上游 commit、逐文件 SHA-256 与生成补丁 SHA；验证器可从 pinned 源重新推导补丁字节（可复现，
不是手维护分叉——这正是审计第 2 类问题的反模式规避）。

### 1.1 注册调用点（4903 无 STARTUP 宏的替代）

新增小补丁（并入同一 order 35 补丁）：在 `arm_init()`（`osfmk/arm64/machine_routines.c` 一带，与现有
R160 在 `arm_init` 调 `trust_cache_init` 的先例同位）末尾、IOKit 启动之前，显式调用 `y35a_minicrypto_init()`，
以 `#if defined(XNU_NATIVE_MINICRYPTO) && XNU_NATIVE_MINICRYPTO` 守卫。该点先于
`IOPlatformExpert::start` 的首次 `read_random()` 与 `bsd_init` 的 `vfs_mountroot()`，满足"注册先于首个消费者"。

### 1.2 与现有 17/22/34 号补丁的替代/共存关系（单一变量原则）

| 补丁 | exp-30 处置 | 理由 |
| --- | --- | --- |
| 17 `native-y35a-prng-fallback-v1.patch` | 保留 | 它走 `read_frandom()` 回退（补丁 24-33 行），不依赖 `g_crypto_funcs`；4903 无 cckprng，minicrypto 的 DRBG 注册移不过来，PRNG 继续用已被 R134b/R135 实证的内建 HMAC-DRBG 路径 |
| 22 `native-y35a-tfo-crypto-guard-v1.patch` | 保留（自动变 no-op） | 守卫条件是 `g_crypto_funcs == NULL`（补丁 42 行）；注册后非 NULL，TFO AES 走 `ccaes_ecb_encrypt`（mc 提供）正常路径 |
| 34 `native-y35a-corecrypto-digest-fallback-v1.patch` | 保留（自动变直通） | 其逻辑是 `g_crypto_funcs ? 表 : 内建`（补丁 34 行）；注册后走表。exp-30 不删它，避免多变量；exp-31 清理轮再移除 |

exp-31 清理候选（本轮不动）：22、34 号退役；17 号长期保留直至真正的 PRNG 提供者接入。

## 2. HFS 静态编入方案

### 2.1 注册路径：不走 IOCatalogue 匹配，直接 `vfs_fsadd`

`hfs-407.30.1/core/hfs_iokit.cpp:72-126` 的 `com_apple_filesystems_hfs::start()` 做三件事：
`vfs_fsadd(&vfe, &vfs_handle)`（113 行，`vfe_flags` 含 `VFS_TBLCANMOUNTROOT`）、`hfs_init_zones()`、`hfs_sysctl_register()`。
本仓现有静态驱动模式是 `KernelConfigTables.cpp` 加 personality（`0005-qcom-sdcc-personality.patch`），
但 IOCatalogue 匹配是异步的，与 `vfs_mountroot()` 存在时序竞争（`bsd_init.c:1045 setconf → 1052 vfs_mountroot`）。
exp-30 采用确定性方案：

- 新增胶水 `bsd/hfs/y35a_hfs_glue.c`：复制 `hfs_iokit.cpp:85-124` 的 `vfs_fsentry` 构造
  （四个 vnodeop 描述符 + 同一 flags 字面量），直接调 `vfs_fsadd` + `hfs_init_zones` + `hfs_sysctl_register`，
  不引入 IOService 子类。`hfs_iokit.cpp` 本身不编译（其余 38 个 .c 全编译）。
- 调用点：补丁在 `bsd/kern/bsd_init.c` 的 `setconf()` 调用（1045 行）之后、`vfs_mountroot()` 循环（1052 行）之前
  插入 `y35a_hfs_register()`，`XNU_NATIVE_HFS` 守卫。4903 `vfs_fsadd` 在 `bsd/vfs/vfs_init.c`（177 行一带）存在，
  按名解析 vnode ops 并忽略不支持项，天然吸收 407→4903 的 vnodeop 表差异。

### 2.2 版本差异与裁剪（以实际源码开关为准）

- flags 兼容：`hfs_iokit.cpp:104-110` 用的全部 `VFS_TBL*` 在 4903 `bsd/sys/mount.h:521-536` 逐一存在；
  `VFS_TBLVNOP_SECLUDE_RENAME` 4903 无定义，但 `hfs_iokit.cpp:98-100` 自带 `#ifndef ... 0` 回退（胶水照抄）。
- 裁剪开关（真实宏，非臆造）：`CONFIG_PROTECT=0`（`hfs.h:78,387`）切掉 cprotect 每文件加密——这同时消除对
  minicrypto 拒绝的 AES-XTS 的依赖，与 §0.2 的 17 个 NULL/拒绝字段自洽；`CONFIG_HFS_STD=0`（`hfs.h:285,874,982`）
  切掉标准 HFS，只留 HFSX（md0 卷头就是 HX）。
- journaling：`hfs_journal.c` 无编译期整体关断宏（grep `HFS_JOURNAL/JOURNAL_OFF/jnl_disable` 零命中），39 文件全量编译。
  运行时仅当卷带 journal 才回放。要求 CI 产 `ramdisk-hfs.raw` 时保持无 journal 的 HFSX（现镜像已如此则零改动；
  实施第一步用现有镜像头核对）。journal 依赖 `buf/bread/ubc`（`hfs_journal.c:40-56` 的 include 清单）4903 全有。
- 编译方式：与现 CI 驱动一致，用 pinned XNU 4903 头 + `CONFIG_EMBEDDED=1`（`compile_r208_sdcard.py:38-45` 的 ABI 探针同款）。
  407.30.1 是 10.13 代源码，对 4903 头编译的具体断点（结构体字段、KPI 签名）以首个 CI 编译探针输出为准逐一适配，
  每处适配记入补丁与 LESSONS，禁止凭记忆预写。

### 2.3 vendoring 与 manifest 接线

- 新增 `scripts/ci/vendor_hfs_core.py`：从 pinned `/Users/lingion_k/unixnu-ref-hfs-407.30.1`
  （commit `8739f992afd296878117b2ba93490e72c26d4b47`，APSL-2.0，保留许可头）提取 `core/` 38 个 .c + 所需 .h，
  加胶水与 `bsd/Makefile`/配置表接线、`bsd_init.c` 调用点，生成 `patches/xnu/native-y35a-hfs-root-v1.patch`（order 36）。
- manifest：`ci/native-build-manifest.r208-fallback-v3.json` 的 `patches` 数组追加 order 35/36 两条
  （`target_tree: xnu-source`，`sha256` 由 CI 生成后写回）；`native_inputs` 增 `minicrypto_source_commit`、
  `hfs_source_commit` 两个 pin。不动 `driver_artifact`/单归档契约——HFS 与 minicrypto 是内核源树内文件，
  随正常 kernel build 编译，`StorageBundle/libQcomStorage.a` 保持不变，`verify_r208_native_kernel.py` 无需改。
- 新增 `scripts/ci/verify_y35a_vendor_provenance.py`：从两个 pinned 源重新生成补丁并比对 SHA（可复现性门禁），
  挂进 `unixnu-validation.yml`（顺带把审计 P1 的 5/74 漏测在同 job 补上这两个新测试）。

## 3. 备选 XnuPrelink 路线一句话评估

官方 `kits/XnuPrelink`（`34c8064`）走 prelink KEXT 仍卡在所选 AMFI KEXT 导入
`_pmap_lookup_in_loaded_trust_caches`（2026-11-30 prelink run `46345987262` 失败记录，见 LONG-RUN 账本），
且 loader 接受/TrustCache/PPL 资格链全部未闭合；exp-30 用静态 `vfs_fsadd` 绕开整个 kext loader 面，
变量最少，故首选静态内建，prelink 留作 exp-31+ 与 R159 线合流时再评估。

## 4. exp-30 实施步骤清单（每步含验证与成功判据）

前置：分号截断修复 + 50 kHz 定时器风暴定位由另一代理完成并通过 LINKED-GATE 后，才允许进入本清单（单一变量）。

| 步 | 动作（文件） | 验证（全部 CI） | 成功判据 |
| --- | --- | --- | --- |
| 1 | 写 `scripts/ci/vendor_minicrypto.py` + 4903 注册壳/拒绝桩源码，生成 order 35 补丁 | 新测试 `tests/test_y35a_minicrypto_vendor.py`：从 pin 重推导补丁字节一致；壳中 47 字段逐一断言（30 有效 + 17 拒绝，0 个 4903 不存在字段） | 测试红绿验证通过 |
| 2 | 写 `scripts/ci/vendor_hfs_core.py` + `y35a_hfs_glue.c`，生成 order 36 补丁 | 新测试 `tests/test_y35a_hfs_vendor.py`：pin 重推导一致；glue flags 含 `VFS_TBLCANMOUNTROOT`；`CONFIG_PROTECT=0`、`CONFIG_HFS_STD=0` 出现在编译旗标 | 同上 |
| 3 | manifest 追加 order 35/36 + 两个 source pin；`verify_y35a_vendor_provenance.py` 挂 validation workflow | push 后 `UniXNU validation` run 绑定 exact SHA | run success 且两个新测试在日志中执行（非 skip） |
| 4 | dispatch native build `execute=true`（新 manifest） | `run_native_build.py` 全链 + kernel 静态门禁 | 编译零 error；`nm` 断言：`_hfs_vfsops`、`_y35a_hfs_register`、`_y35a_minicrypto_init`、`_mc_md5_di` 存在；反汇编抽查 `MD5Init` 经表间接调用且表注册先于 IOKit（LINKED-GATE 新增断言）；无 `;` 内联汇编回归 |
| 5 | LINKED-GATE 增项：HFS `vfs_fsadd` 调用点在 `setconf` 后 `vfs_mountroot` 前（字节级顺序断言 + 负对照） | 契约测试锁顺序本身（设计规范铁律 3） | 红绿验证通过 |
| 6 | package producer 复用现 `ramdisk-hfs.raw`（42,991,616 B 不变）、QCDT、内存窗口 | `verify_r208_native_kernel.py` + package 门禁 | 控制变量逐项 SHA 与 exp-29 相同，仅 kernel 变 |
| 7 | 停。向用户申请唯一一次 RAM-only 上机授权（`device_run_allowed=false` 不变） | 用户明示批准后按 GOAL 配对运行规程执行 | `0x67=0x67`、`0x68=0`、`0x5E`（load_init_program）出现、定时器频率 ≤5 kHz、保留槽全零（用 `decode_y35a_page.py --expect-kernel-prefix`） |

失败路径：`0x68` 非零 → 保持离线，按错误码对照 `hfs_mount` 返回点；`KNUF` panic → 若栈在 `MD5Init`/自测，
回查 §0.2 拒绝桩与注册时序；不得连跑第二次上机。

## 5. 许可与归属

- minicrypto：MIT（`hakios-xnu-kernel` LICENSES），vendored 文件保留原版权头，NOTICE 记入 `REFERENCES.md`。
- hfs core：APSL-2.0，文件头自带 Apple 许可声明，原样保留；派生胶水注明基于 `hfs_iokit.cpp`。
- 本设计不改 `REFERENCES.md` 现有条目，实施轮追加两个 pin 时逐仓写真实哈希（禁止复制粘贴同一哈希的历史错误）。