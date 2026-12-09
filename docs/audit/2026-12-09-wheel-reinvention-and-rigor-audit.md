# UniXNU Y35A 项目全面审计报告：重复造轮子、上游同步与工程严谨性

审计日期：2026 年 12 月 9 日
审计目标工作树：[unixnu-ci-package-worktree](file:///Users/lingion_k/unixnu-ci-package-worktree)（分支 `codex/unixnu-ci-package-v2`，审计时 HEAD `840b6a6`）。同日夜间整改落地与复核记录见第四节（补记时 HEAD `1362654`）。
只读对比基准：官方主仓 [unixnu-upstream-20261208](file:///Users/lingion_k/unixnu-upstream-20261208)、官方组织独立仓集合 `unixnu-upstream-20261209-org`、外部社区可复用参考 `unixnu-external-refs`、Apple 开源基线 [xnu-4903.270.47](file:///Users/lingion_k/exp25-scratch/xnu) 与 [hfs-407.30.1](file:///Users/lingion_k/unixnu-ref-hfs-407.30.1)。

## 一、官方上游与外部参考本地同步清单

截至 2026 年 12 月 9 日，已将官方与关键参考仓库全部同步至本机：

1. 官方 `UniXNU/UniXNU` 主仓：[unixnu-upstream-20261208](file:///Users/lingion_k/unixnu-upstream-20261208)，最新提交 `0ae5817064e64896e2bdb1b73ec5bbce6d7d68ff`（2026-12-07，已补齐 2026-11-01 以来 590 个提交）。经逐项核对，20 个子模块全部与官方远端 HEAD 一致：
   - `drivers/ArmCpu`：`7620b65`（已合入 PR #8 GIC 与定时器优先级及 SPI IPI 序列化）
   - `kits/XnuPrelink`：`34c8064`（已合入 FairPlayIOKit 内部加数绑定与 macOS fileset 发射支持）
   - `drivers/DarwinBoot`：`59fcf5d`（已合入高内存动态窗口与带外内存安全回收）
   - `drivers/SoftwareAES`：`e060206`、`drivers/RamBlock`：`00a6e5d`、`drivers/GopFramebuffer`：`2bb3503`、`drivers/AppleKeyStoreState`：`309cf58`、`drivers/ArmDTPlatform`：`e8bd8d5`、`drivers/Adreno740`：`fabdf17`、`drivers/AdrenoMetal`：`bfb49d4`、`drivers/QcomBaseband`：`dd0199c`、`drivers/QcomGeniSpi`：`eac47ba`、`drivers/VirtioMmioBlock`：`4e1013e`、`drivers/VirtioMmioConsole`：`7025321`、`drivers/ArmVirtPlatform`：`d1423a8`、`kits/AdrenoFirmware`：`20ad3d7`、`kits/AdrenoPM4`：`282606b`、`kits/AirNir`：`b356371`、`kits/ArmSmmu4K`：`83969cd`、`kits/VerifiedRoot`：`974f043`。
   - 此外，官方主仓 2026-12-05 至 2026-12-09 尚有开放 PR 值得关注：PR #361（`rust-pac-rewrite` 尾调用分类）、PR #350（Linux 主机与 arm64e IOKit PAC vtable 检查修复）、PR #345（已校验 dyld 镜像 16 KiB 对齐）。
2. 官方组织近期更新的 10 个独立仓库（位于 `/Users/lingion_k/unixnu-upstream-20261209-org/`）：
   - `LLM-Docs`：`cc80d23`（2026-12-07）
   - `UniXNU-sheng`：`632d260`（2026-12-07）
   - `NativeMetal`：`e6fc480`（2026-12-07）
   - `uefi-sheng`：`e0dcc11`（2026-12-04）
   - `UniXNU-sm8550-common`：`2dc650c`（2026-11-07）
   - `ShengUfs`：`8f7ea0f`（2026-12-04）
   - `QcomDwc3`：`f5edd26`（2026-11-16）
   - `QcaBluetooth`：`a474093`（2026-11-28）
   - `Ath12kWifi`：`61c3fac`（2026-11-28）
   - `metal2vulkan`：`0c9db49`（2026-11-24）
3. 社区与第三方可复用参考仓库（位于 `/Users/lingion_k/unixnu-external-refs/`）：
   - [CodeDevB7/UniXNU-kenzo](file:///Users/lingion_k/unixnu-external-refs/UniXNU-kenzo)：提交 `cefdb82b25dec35c99ecc588f71333e445947d56`（2026-12-07）。2 GiB 内存高通 MSM8956 GICv2 设备已跑通 iPadOS 17.7.11 至 SpringBoard。注意仓库根目录无单独 LICENSE 文件，但核心存储驱动 `package/NativeSdhciBlock.cpp` 自带 `SPDX-License-Identifier: BSD-2-Clause-Patent` 头，复用其余文件前须逐文件核对许可边界。
   - [oosexgang/hakios-xnu-kernel](file:///Users/lingion_k/unixnu-external-refs/hakios-xnu-kernel)：提交 `e72c3edd61e1fde30a1588fabdfb6c00b97b861e`（2026-12-03）。采用 MIT 与 APSL-2.0 许可，含洁净室内核加密提供者、洁净室读写 APFS、洁净室 AMFI。
   - `tadashiutau/coreprime-ios`（2026-11-04）：仅作远程只读硬件先验参考（仓库无开源许可证，禁止直接复制代码）。其硬件为同款高通 MSM8916 4 核 Cortex-A53（Samsung Galaxy Core Prime），通过 lk2nd 与 microSD APFS 成功启动 iOS 16.5 至 SpringBoard。

## 二、重复造轮子与可直接使用现有仓库取代的环节

经核查，当前分支存在 7 类明显的重复造轮子问题，导致补丁堆叠至 35 个（共 5,401 行）且本地定制脚本超过 26,700 行：

| 序号 | 当前自写或重复实现 | 具体问题与代价 | 现成可用上游或外部仓库 | 建议动作（验证与微调即可） |
| --- | --- | --- | --- | --- |
| 1 | 碎片化内核加密打地鼠补丁：第 17 号 [native-y35a-prng-fallback-v1.patch](file:///Users/lingion_k/unixnu-ci-package-worktree/patches/xnu/native-y35a-prng-fallback-v1.patch)、第 22 号 [native-y35a-tfo-crypto-guard-v1.patch](file:///Users/lingion_k/unixnu-ci-package-worktree/patches/xnu/native-y35a-tfo-crypto-guard-v1.patch)、第 34 号 [native-y35a-corecrypto-digest-fallback-v1.patch](file:///Users/lingion_k/unixnu-ci-package-worktree/patches/xnu/native-y35a-corecrypto-digest-fallback-v1.patch) | 遇一个空函数指针补一个分支，目前仅覆盖 PRNG、TFO AES、SHA-256 与 SHA-1；[hfs_vfsops.c](file:///Users/lingion_k/unixnu-ref-hfs-407.30.1/core/hfs_vfsops.c#L4213) 挂载时调用 `MD5Init()` 仍将立即空指针崩溃 | 本仓已自带 [build-corecrypto-14.py](file:///Users/lingion_k/unixnu-upstream-20261208/scripts/build-corecrypto-14.py) 与 [source-corecrypto14-bootstrap.patch](file:///Users/lingion_k/unixnu-upstream-20261208/patches/xnu/source-corecrypto14-bootstrap.patch)（对接 `ONLYA/corecrypto-2023`）；外部可用 `hakios-xnu-kernel` 的 `crypto/mc_provider.c`、`mc_digests.c`、`mc_aes.c`（共 1,667 行，MIT/APSL-2.0，一次注册 MD5、SHA1、SHA256、SHA384、SHA512、HMAC、DRBG 与 AES） | 停止逐个打补丁，改为一次性注册完整的内核加密提供者，再验证 `MD5Init`、`SHA1Init`、`SHA256_Init` 全部走标准 `g_crypto_funcs` 路径 |
| 2 | 内嵌版 ArmCpu 与 GICv2：第 30 号 [native-y35a-armcpu-gic-v1.patch](file:///Users/lingion_k/unixnu-ci-package-worktree/patches/xnu/native-y35a-armcpu-gic-v1.patch)（1,045 行直接塞入 `iokit/Kernel/`），并叠加第 31、32、33 号及 `patches/arm-driver-4903/` 中的 `0002` 与 `0004` | 与官方 `drivers/ArmCpu` 分叉，且在多轮修改中残留 14 处 Apple Mach-O 汇编分号截断漏洞 | 官方 [ArmCpu](file:///Users/lingion_k/unixnu-upstream-20261208/drivers/ArmCpu/ArmCpu.cpp)（`7620b65`）加上 `CodeDevB7/UniXNU-kenzo` 的 [armcpu-gicv2.patch](file:///Users/lingion_k/unixnu-external-refs/UniXNU-kenzo/patches/armcpu-gicv2.patch)（完整支持 `qcom,msm-qgic2`、`arm,cortex-a15-gic`、`arm,gic-400` 与非安全物理定时器 PPI 选择，已在 2 GiB 高通设备实机跑通） | 对照上游 `ArmCpu` 与 `kenzo` 的 `armcpu-gicv2.patch` 清理当前内联汇编与 GICv2 定时器逻辑，避免继续维护私改副本 |
| 3 | 高通 MSM8916 同族 SDHCI 驱动拆成两套：[NativeSdcc.cpp](file:///Users/lingion_k/unixnu-ci-package-worktree/drivers/QcomSdcc/NativeSdcc.cpp) 等（1,672 行）与 [NativeSdcard.cpp](file:///Users/lingion_k/unixnu-ci-package-worktree/drivers/QcomSdcard/NativeSdcard.cpp) 等（575 行） | 同一颗 SoC 的 SDCC1 与 SDCC2 控制器重复编写寄存器层与探测层共 2,247 行；`NativeSdcc.cpp:197` 在 `start()` 内调用 `SHA256_Init()` 直接诱发了 exp-28 数据中止崩溃 | `CodeDevB7/UniXNU-kenzo` 的 [NativeSdhciBlock.cpp](file:///Users/lingion_k/unixnu-external-refs/UniXNU-kenzo/package/NativeSdhciBlock.cpp)（带 `BSD-2-Clause-Patent` SPDX 头，单驱动同时覆盖 `SDCC1 0x07824900` 与 `SDCC2 0x07864900`，含 `CMD18 + AUTO_CMD12` 多块读取，已在真机无错读取超过 910 万扇区） | 参考并适配 `NativeSdhciBlock.cpp` 统一 SDCC1 与 SDCC2，仅校验 Y35A 时钟与 GPIO38 卡检测差异 |
| 4 | 根文件系统与 prelink 路径失配：未 prelink 内核配 HFSX `ramdisk-hfs.raw`，同时堆砌大量未生效的 APFS 打包脚本 | `exp-29` 的 `kernel.macho` `__PRELINK_*` 全为 0，`_vfstbllist` 仅有 `nfs`、`devfs`、`routefs`，导致 `ENODEV (19)`；[y35a-ci-package.yml](file:///Users/lingion_k/unixnu-ci-package-worktree/.github/workflows/y35a-ci-package.yml)（122 KB）与 [scripts/ci/](file:///Users/lingion_k/unixnu-ci-package-worktree/scripts/ci) 内大量 APFS 打包脚本处于跳过状态 | 本地已有 Apple 官方 [hfs-407.30.1/core/](file:///Users/lingion_k/unixnu-ref-hfs-407.30.1/core/hfs_iokit.cpp)（39 个 C/C++ 文件，APSL-2.0，支持 `VFS_TBLCANMOUNTROOT`）；官方更新版 [XnuPrelink](file:///Users/lingion_k/unixnu-upstream-20261208/kits/XnuPrelink/README.md)（`34c8064`）；以及 `hakios-xnu-kernel` 洁净室读写 APFS [fs/apfs/](file:///Users/lingion_k/unixnu-external-refs/hakios-xnu-kernel/fs/apfs/apfs_vfsops.c)（MIT） | 针对 `exp-30` 直接复用 `hfs-407.30.1` 或更新版 `XnuPrelink` 解决 HFSX 挂载；中长期如需持久化 APFS 可复用 HakiOS 洁净室 APFS，无需自研文件系统 |
| 5 | AMFI 仅放行 PID 1 request 90 的窄桩：第 6 号 [native-y35a-phase-a-amfi-pid1.patch](file:///Users/lingion_k/unixnu-ci-package-worktree/patches/xnu/native-y35a-phase-a-amfi-pid1.patch) | 一旦进入 `launchd` 并拉起后续守护进程，缺少权限表与完整 AMFI 接口表将再次阻断启动 | `hakios-xnu-kernel` 的 [miniamfi.c](file:///Users/lingion_k/unixnu-external-refs/hakios-xnu-kernel/security/amfi/miniamfi.c) 与 `miniamfi_entitlements.cpp`（共 406 行，MIT/APSL-2.0） | 在 Phase A 验证通过 PID 1 后，直接对接 `miniamfi` 模型并验证 4903 AMFI ABI 差异 |
| 6 | 每轮复制粘贴实验脚本与超大规模定制胶水：`exp23..exp29_{boot,capture,analyze}.py`（共 4,258 行）、`scripts/y35a/`（11,865 行，含 275 KB 的 `verify_phase_instrumentation.py`）、`scripts/ci/`（10,618 行）、122 KB 的 `y35a-ci-package.yml` | 几乎每轮手工改写脚本都引入回归漏洞（如 exp-24 的宽度误判、exp-26 的槽位顺序错、exp-28 的 `KNUF` 覆写与 `tee` 吞错、exp-29 漏列 `0x6F` 与错标 `0x70`） | 官方主仓 `Format 2` 配置体系（`board.toml` + `unixnu` CLI）与统一读回解码脚本 | 本次已新建统一解码器 [decode_y35a_page.py](file:///Users/lingion_k/unixnu-ci-package-worktree/scripts/y35a/decode_y35a_page.py) 取代逐轮复制粘贴 |
| 7 | 换道假设已被外部实机证据推翻：[pivot-ios12.md](file:///Users/lingion_k/unixnu-ci-package-worktree/docs/board/pivot-ios12.md) | 该文档在 2026-11-04 断言 2 GiB 非 arm64e 设备跑 iOS 17“无实用价值”、加密指令模拟成本过高 | 截至 2026-12，已有 3 个公开实机跑通 SpringBoard 的同类基准：`CodeDevB7/UniXNU-kenzo`（2 GiB MSM8956 跑通 iPadOS 17.7.11）、`mouseos/UniXNU-a04br3`（2 GiB MT8167 跑通 iPadOS 17.7.11）、`tadashiutau/coreprime-ios`（同款 MSM8916 跑通 iOS 16.5）。它们同时揭示了 MSM8916 后续必遇的三个坑：无硬件加密指令需在 `sleh.c` 模拟、无 PSCI 需 APCS ACC 启核、dyld 共享缓存需按 4K 重算签名 | 提请用户决策是否继续按 iOS 12.4.1 推进 `exp-30`，还是在中长期回归官方 `UniXNU` Format 2 或 HakiOS 架构 |

## 三、工程不严谨与代码质量缺陷（按优先级排序）

### P0 级（直接导致运行时行为失真、静默指令丢失或未定位硬件异常）

1. **已合入补丁中仍有 14 处未修复的 ARM64 内联汇编分号截断漏洞**
   - 位置：[native-y35a-armcpu-gic-v1.patch](file:///Users/lingion_k/unixnu-ci-package-worktree/patches/xnu/native-y35a-armcpu-gic-v1.patch#L155) 第 155、194、426、443、611、635、686、699、700、710、713、722、728、731、747、764 行，以及 [0004-armcpu-sgi-probe-constraints.patch](file:///Users/lingion_k/unixnu-ci-package-worktree/patches/arm-driver-4903/0004-armcpu-sgi-probe-constraints.patch#L9) 第 9 行。注：其中第 155 与 194 行已在第 33 号补丁中覆盖，但其余 14 处加上外置驱动第 0004 号补丁仍然生效。
   - 机制：Apple Mach-O ARM64 汇编器将分号 `;` 当作行内注释起始符，`exp-27` 已因同一问题吞掉 `mrs cntpct_el0` 并记录进 `docs/sop/LESSONS.md`。当前已链接内核中，`msr icc_sgi1r_el1, %0`、`msr daifset, #2`、`mrs cntvct_el0`、`isb` 与 `dsb sy` 在这 14 处均被静默截断，导致实际中断确认、核间中断发送与屏蔽保护与源码语义不一致。
   - 要求修复：进入任何涉及中断或多核的下一轮 CI 构建前，将所有 `"..; .."` 内联汇编拆分为独立语句或改用 `\n\t`，并在 `LINKED-GATE` 加入反汇编正则校验与负对照。

2. **exp-29 存在未解释的 50 kHz 定时器中断风暴，且 1.001 秒后静默停摆至 35.6 秒复位**
   - 实测证据：[exp29-analyze.txt](file:///Users/lingion_k/unixnu-ci-package-worktree/evidence/device-runs/Y35A-EXP-20261208-29/exp29-analyze.txt) 显示 `0x88=211888646457`，`0x89=211907846447`（恰好 `1.0 s` 窗口，对应 `19.2 MHz` 时钟），`0x8E=211907865694`（等待开始后 `1.0010 s`），期间共触发 `50,014` 次 `rtclock_intr`（平均约 `49.96 kHz`，每 20 微秒一次中断）。此后约 32 秒至 `35.6 s` 看门狗复位均无新增 `rtclock_intr`。
   - 根因线索：根据 [rtclock.c](file:///Users/lingion_k/exp25-scratch/xnu/osfmk/arm/rtclock.c#L361-L395) 与 [machine_routines.c](file:///Users/lingion_k/exp25-scratch/xnu/osfmk/arm64/machine_routines.c#L1582-L1594)，当 `deadline <= now` 时 `deadline_to_decrementer()` 返回 `DECREMENTER_MIN`（`0xA`，即 10 个 tick，约 0.52 微秒），或 `ArmCpu` 的 GICv2 `PPI 19` 电平触发未清除、或定时器寄存器写错后以高频重触发。若不定位该 50 kHz 中断风暴，即使跨过 `vfs_mountroot()` 进入 `launchd`，系统也将被中断打满或看门狗复位。

### P1 级（CI 假绿、契约自相矛盾与供应链元数据失真）

3. **CI 门禁严重漏测、产物堆积及公共仓库命名误导**
   - `tests/` 目录共有 74 个测试文件，但 [unixnu-validation.yml](file:///Users/lingion_k/unixnu-ci-package-worktree/.github/workflows/unixnu-validation.yml#L84-L89) 仅运行其中 5 个；最新 run `48060382436` 输出 `43 passed, 48 skipped`。
   - [sync-devices.yml](file:///Users/lingion_k/unixnu-ci-package-worktree/.github/workflows/sync-devices.yml) 在 `main` 分支每日两次定时任务连续失败（run `48263703816` 与 `48180779559` 均在 GitHub 搜索 API 超限处退出码 1）。
   - [y35a-ci-package.yml](file:///Users/lingion_k/unixnu-ci-package-worktree/.github/workflows/y35a-ci-package.yml#L737) 在 run `48054339527` 跳过了 9 个 job 中的 7 个（包含 `prelink-diagnostic`），直接将 `__PRELINK_*` 全空的 `kernel.macho` 与 HFSX 格式 `ramdisk-hfs.raw` 打包进 `boot3.img`，直到真机上机后才报 `ENODEV (19)`。
   - GitHub 仓库 `lingion/UniXNU-y35a-private` 实际可见性为 `PUBLIC`（现已积累 991 个 CI artifacts，且此前已由长期记忆记录含 iOS 12.4.1 派生包体）。

4. **Probe 契约空转与先前两次审计遗留未合入**
   - [verify_y35a_probe_contract.py](file:///Users/lingion_k/unixnu-ci-package-worktree/scripts/ci/verify_y35a_probe_contract.py#L670) 虽已在本地部分修补“自引用摘要”问题，但仍硬编码 `"device_run_allowed": False` 且全仓无下游消费者；[test_y35a_d2_d3_offline_driver_gate.py](file:///Users/lingion_k/unixnu-ci-package-worktree/tests/test_y35a_d2_d3_offline_driver_gate.py#L265) 强制禁止 `devices.toml` 注册 `y35a`；工作树根目录至今仍遗留未跟踪的 [.audit-probe-workflow.md](file:///Users/lingion_k/unixnu-ci-package-worktree/.audit-probe-workflow.md) 与 [.audit-producer-contract-design.md](file:///Users/lingion_k/unixnu-ci-package-worktree/.audit-producer-contract-design.md)。

5. **子模块断链、清单伪造 URL 与过期引脚**
   - [.gitmodules](file:///Users/lingion_k/unixnu-ci-package-worktree/.gitmodules) 声明了 19 个子模块，但当前 worktree 中 19 个全部缺失（仅保留 4 个本地自写 `drivers/`）。
   - [components.toml](file:///Users/lingion_k/unixnu-ci-package-worktree/components.toml) 包含不存在或无实际提交的虚假 GitHub URL（`https://github.com/UniXNU/QcomSdcc.git`、`QcomQupI2c.git`、`QcomTouch.git`），且相对官方上游过期 18 个组件版本引脚，缺少官方新增的 `QcaBluetooth`、`QcomDwc3`、`QcomBaseband`。
   - 原 [REFERENCES.md](file:///Users/lingion_k/unixnu-ci-package-worktree/REFERENCES.md) 将 6 个完全不同的参考仓库全部写成同一个复制粘贴的提交哈希 `81a77736d32d980ad65fd1a55cafcf7ced3c0f10`（本次已修正）。

6. **合同自相矛盾、双工作树分叉与目录杂乱**
   - [GOAL.md](file:///Users/lingion_k/unixnu-ci-package-worktree/GOAL.md#L53) 第 53 行写明“本机可执行 UniXNU 编译与链接（仅限授权加速实验）”，而第 65 行与第 87 行又同时写“GitHub Actions 是所有 UniXNU 构建与可复现验证的唯一执行环境”；第 59 行声称 `origin` 指向 `https://gh.qdp.qzz.io/lingion/UniXNU-y35a-private.git`，而 `git remote -v` 实测为 `https://github.com/lingion/UniXNU-y35a-private.git`；第 57 行与第 135 行残留外部调度模型名称列表。
   - `/Users/lingion_k/unixnu-y35a-private-sync` 留在 `main` 分支且有 2 个脏测试文件修改，与活动工作树 `codex/unixnu-ci-package-v2` 相差 `490` 个领先提交与 `10` 个落后提交。
   - 活动工作树存在 53 个未跟踪文件（合计 2,716.6 KiB，包括多个 `exp02..exp15` 原始 `.bin` 抓包、临时 `VERDICT.md`、`disk-recovery-20261206.md` 等），且 `patches/xnu/` 残留 5 个已废弃未引用的旧版 `native-y35a-*` 补丁。

### P2 级（长期诊断探针污染与硬编码漂移）

7. **14 个诊断探针补丁长期驻留内核并发生 20 处槽位碰撞**
   - 当前 35 个已合入补丁中，有 14 个是诊断探针或跟踪补丁，共写入 172 个不同的 `gPanicBase+0xF000` 物理槽位，其中 `0x33`、`0x34`、`0x37` 至 `0x3A`、`0x71`、`0x72`、`0x80`、`0x81`、`0x88` 至 `0x8D`、`0x8F`、`0x9A`、`0x9B`、`0x9F` 共 20 个槽位被 2 至 3 个不同补丁同时写入，热路径（`lck_mtx_sleep_deadline`、`rtclock_intr`、`ArmCpu::interrupt`）带有无条件 MMIO 写与 `dsb sy` 屏障。
   - [run_y35a_prelink.py](file:///Users/lingion_k/unixnu-ci-package-worktree/scripts/ci/run_y35a_prelink.py#L538) 曾硬编码过期的 `planner_revision` 字符串 `f876e3ee...` 而未绑定参数 `args.xnu_prelink_revision`（本次已修复）。

## 四、2026-12-09 夜间整改落地与复核补记

本节记录第三节各缺陷在本分支的实际处置终态。补记时 HEAD 为 `1362654`，全部提交均为本地提交，未推送；正式 CI 结论以推送后 GitHub Actions 真实 run 为准，本节所有测试数字均为本机离线实测。

### 4.1 CI 测试绑定缺口收敛（对应第三节第 3 条）

[unixnu-validation.yml](file:///Users/lingion_k/unixnu-ci-package-worktree/.github/workflows/unixnu-validation.yml#L96-L127) 的 pytest 绑定列表由原 7 个文件扩至 29 个（提交 `02c9d52` 绑定解码器、协作者提交 `90d18db` 绑定 minicrypto 契约、提交 `1362654` 扩绑 21 个）。筛选口径：只绑本机全绿且在 ubuntu-latest + Python 3.12 + 仅装 pytest 的环境可运行的文件；排除孤儿谱系（见 4.2）、依赖 lzss 或 kits 子模块的文件（归 package job 管辖）、依赖 macOS 路径行为的文件（见 4.4）；29 个文件引用的全部脚本与工件路径均已核实为 git 跟踪文件。新增两个 pinned 源 fetch 步骤（hakios `e72c3edd` 与 xnu `494ffe1c`，写入 MINICRYPTO_SOURCE / XNU_PINNED_SOURCE 环境变量）供 minicrypto 再推导契约使用。package job 的显式 unittest 21 文件列表保持不变（y35a-ci-package.yml:377）。

本机实测：新 validation 29 文件列表 `python3 -m pytest -q`（按 workflow 同一列表）302 passed、70 skipped、228 subtests passed；全套（守卫后）4 failed、643 passed、75 skipped、358 subtests，4 个失败全部归因为本地环境性（见 4.4），CI 侧对应环境预期为绿。

### 4.2 孤儿契约测试处置 ruling（对应第三节第 6 条目录杂乱谱系问题）

全套 pytest 原有 30 个收集错误/失败源于 `773bfda` heartbeat state mirror 带入的另一谱系契约测试：其引用的 witness 补丁、evidence device-sequence 脚本与 `kits/XnuPrelink` legacy 模块在本仓全历史从未存在。处置（提交 `71e6e89`）：文件保留原样，不删不改，作为历史谱系记录；[tests/orphan-contracts.json](file:///Users/lingion_k/unixnu-ci-package-worktree/tests/orphan-contracts.json) 登记 30 条（26 个缺补丁文件 + 2 个 device-sequence 脚本 + 2 个 kits legacy 模块），每条列 required_artifacts；[tests/conftest.py](file:///Users/lingion_k/unixnu-ci-package-worktree/tests/conftest.py) 按工件存在性 collect_ignore——任一登记工件缺失即排除收集，全部工件恢复落盘即自动重新纳入，谱系恢复即契约重新设防。该守卫只影响 pytest 收集，package job 显式 unittest 列表不受影响。

复核确认的实例：`test_r68e_contract.py` / `test_r68e7_contract.py` 显式点名运行仍红（12 failed、19 passed、1 skipped），失败形态为 `readback_native` 无 `entry_path_window_physical` / `r68e7_store_window_physical` 属性与 witness 补丁缺失——契约锁的是从未进入本仓的 r68e witness 谱系，脚本已沿本仓路线演进，二者脱节属谱系差异而非现行脚本缺陷。两文件均已登记孤儿，全套收集不再受其污染；若未来引入 r68e witness 谱系，须连同 `readback_native` 对应函数一并恢复，否则契约红是正确的。

`test_arm_driver_4903.py` 采用用例粒度守卫（提交 `6cfd648`）：19 个纯离线用例保留设防，4 个依赖 `drivers/ArmCpu`、`drivers/ArmDTPlatform` 或 IOStorageFamily-191 源码目录的用例以 skipUnless 显式声明存在性前提，缺工件时 skip 并注明原因；本机 18 passed、6 skipped、12 subtests。

### 4.3 combined_root_control 守卫修复与顶层 conclusion 一致性评估（对应第三节第 3、4 条）

提交 `9e86123` 修复两处缺陷，均有真实红绿记录（RED 2 failed 5 passed 到 GREEN 7 passed 8 subtests）：

1. `e5d5f51` 引入的断言自相矛盾：assertNotIn 的子串包含于 assertIn 要求的同一字符串，两断言永不能同过。修复为守卫式检查：先归一化 jq 排版（`==`/`|` 周边空白两可），剥离白名单 producer job-select 后以正则抓取任何残留的顶层聚合 conclusion 子句（独立行与内联两种形态均拒），并对守卫自身写了正反自测。
2. 窗口锚点过期：两个 System-source resolver 已迁入 job 内部，旧终点锚（自身 job 名）位于窗口起点之前导致 ValueError。核实 `y35a-ios12-system-root-<run>` 由 package job 上传（y35a-ci-package.yml:1188）后，窗口终点改为下一 job 边界、合格 producer 均改为 package。

顶层 conclusion 断言一致性复核：y35a-ci-package.yml 第 598、668、713、816、1299 行现存五处独立 `and .conclusion == "success"`，逐处核对 jq 上下文后确认全部作用于显式指定历史 run id 的跨 run 解析器（native build run、TF/APFS intermediate run、prelink run），其父 run 聚合 conclusion 是合法校验对象，与 e5d5f51 所禁的同 run 消费者场景（同 run 内父 run 尚在运行、聚合 conclusion 必为空）不同域。裁定：五处保留，守卫测试只约束同 run resolver 窗口，口径一致，无矛盾。

### 4.4 全套剩余 4 个失败的本地环境性归因

1. `test_uncomplzss.py` 2 个失败：本机未安装 lzss 解码依赖；package job 已装 hash-pinned lzss，该文件在 package CI 列表内，CI 侧预期绿。未绑入 validation（其环境仅装 pytest）。
2. `test_y35a_data_apfs_seed.py::test_private_var_source_must_be_a_real_directory_inside_system_root` 与 `test_y35a_tf_apfs_image.py::test_main_offline_control_binds_arguments_by_name`：macOS `/var` 为指向 `/private/var` 的符号链接，Path.resolve 行为与 Linux 不同导致断言分叉；两文件归 package job 显式 unittest 列表，CI ubuntu 环境预期绿。未绑入 validation 以免把 macOS 专属行为差异误报为回归。

### 4.5 TF/SD 启动主线缺口清单（设备写卡前置条件，全部本轮实物复核）

1. **card-detect 恒真且无消费者**：[NativeSdcard.cpp:14](file:///Users/lingion_k/unixnu-ci-package-worktree/drivers/QcomSdcard/NativeSdcard.cpp#L14) `native_sdcard_card_detect_unbound = 1` 全仓（排除 .git）仅此一处赋值，无任何读取或翻转为 0 的路径；GPIO38 卡检测未绑定。名字自带 unbound 诚实标注，但 TF 路线要求的 card-detect 协议闭环尚未开始。
2. **native_sdcard_gpt_ok 名实不符**：[NativeSdcard.cpp:154](file:///Users/lingion_k/unixnu-ci-package-worktree/drivers/QcomSdcard/NativeSdcard.cpp#L154) 在 `readSectors(0, 1, ...)` 成功后即置 1，未校验 LBA0 保护 MBR、GPT 头 `EFI PART` 签名、头 CRC 或分区表项——"gpt_ok" 实际语义是 "sector0_read_ok"。GPT/APFS 验证环节缺位，须补真实 GPT 解析校验或改名并另立 gpt 验证步骤。
3. **TF 卷 UUID 与 eMMC 回退未绑定**：combined_root_control 契约锁定 `emmc_fallback_bound: False` 且 offline qualification 拒绝任何升级字段——离线包边界诚实，但 root selection 到物理卡的 UUID 绑定与 eMMC 回退路径的运行时闭环仍全部待做，属 exp-31 及后续 TF 主线工作，与执行契约"完成 sdhc2 协议、card-detect、GPT/APFS、root selection、回退路径和完整 artifact 闭包后才允许设备写卡"一致。

### 4.6 整改期间提交清单（作者均为 lingion，未推送）

`ece4934` exp-30 单变量拆分修订；`29e131a` TF manifest sha256 重绑核实保留；`02c9d52` 解码器 exp-30 槽位与 INCONCLUSIVE 契约（16 用例含 exp-29 真页对照）；`9e86123` combined_root_control 守卫修复；`71e6e89` 孤儿契约登记与收集守卫；`6cfd648` arm driver 存在性守卫；协作者 `690ed0d` minicrypto order 35 补丁与红绿契约、`90d18db` validation 接入与 pinned 源克隆、`c8ded79` exp-29 风暴根因静态分析；`1362654` validation 扩绑 21 文件。
