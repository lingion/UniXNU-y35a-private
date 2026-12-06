# UniXNU 实时目标

更新时间：2026-12-07T01:40:00Z。唯一目标仍是让 iOS 12.4.1 在 vivo Y35A 真机启动
并可交互。D1、D2、D3 均 NOT_MET。

## 当前阶段：卡点已定位到 `ml_get_max_cpus()` 的永久等待

已上机十三次，全部 RAM-only、零持久写。exp-13 把挂起点从
`vm_commpage_init()` 压到了 `commpage_init_cpu_capabilities()` 内部：

- `0x41`=`0x41`：进入 `commpage_populate()`。
- `0x42`=`0x42`：`pmap_create_sharedpage()` 已返回，空闲页队列假设被证伪。
- `0x43` 是第一个空槽，`0x44..0x4A` 全空。
- `0x16`/`0x17`/`0x23`/`0x24`/`0x27`/`0x28`/`0x29` 各自保持自身索引。
- `0x10008`=`dea1132a97fcfb1d`，等于新内核 SHA-256 前 8 字节。

独立裁决：`evidence/device-runs/Y35A-EXP-20261207-13/VERDICT.md`，
PASS-WITH-CAVEATS，五条判据全 PASS。

## 静态根因（源码链条已闭合）

`commpage_init_cpu_capabilities()` 只调用两个可能阻塞的函数：
`ml_cpu_get_info()`（只读 `cpuid_cache_info`，安全）和 `commpage_cpus()`。
后者调用 `ml_get_max_cpus()`，该函数在 `max_cpus_initialized != MAX_CPUS_SET`
时执行 `assert_wait` 然后 `thread_block()`，没有其他线程可运行，因此永久挂起。

`ml_init_max_cpus()` 是整个树里唯一会置位的函数，而它只有一个调用方：
`IOCPUInterruptController::initCPUInterruptController()`，该函数只在
CPU 中断控制器驱动加载时执行。Y35A 设备树不描述这样的驱动，
`iokit/Kernel/ArmDTPlatform.cpp` 只发布 arm-io 子设备，不注册中断控制器，
所以调用永远不到。20-35 秒后的看门狗复位与这个永久等待一致。

## 唯一目标（exp-14）

一次 RAM-only 上机，单一功能变量：patch order 20
`patches/xnu/native-y35a-commpage-max-cpus-v1.patch`。

- `arm_init()` 在 `ml_parse_cpu_topology()` 之后调用
  `ml_init_max_cpus(ml_get_cpu_count())`，把刚数完的 `/cpus` 数量发布出去。
- 新增槽 `0x4B`（`commpage_cpus()` 返回）、`0x4C`
  （`commpage_init_cpu_capabilities()` 尾部）。
- 其它全部保持 exp-13：同样的补丁 0..19、同样的构建 flag
  `--y35a-a53 --phase-a-amfi --y35a-storage-fallback`、同样的 boot 参数、
  同样的容器几何、单次 boot。

成功判据：`0x43` 落值，随后 `0x44..0x4A` 按序落值，`0x4C` 落值。若 `0x43`
仍空但 `0x4B` 落值，说明 `ml_get_max_cpus()` 不是唯一阻塞；若连 `0x4B` 都空，
说明 `ml_cpu_get_info()` 或更早处阻塞。卡点向后移动即为本轮成功，不要求一次
boot 走完 launchd。

## 禁止事项

- 工具链固定 `/Applications/Xcode.app`（内置盘，`dev=16777220`）。禁迁移、禁软链
  到外盘、禁 `DEVELOPER_DIR=/Volumes/*`。`/Volumes/Mobile/r326-native-build-20261120`
  与 `r159-native-rebuild-20261120` 是 2026-11-20 外盘编译的遗留证据，只读。
- 编译在本机或 runner 内置盘；产物一 link 完立刻搬到
  `/Volumes/Mobile/UniXNU-build/`，不在内盘留产物。
- 107.4 GB 是 GPT 空洞，不是垃圾文件；重写 GPT 属破坏性操作，未授权前禁止尝试。
- 设备操作只在主线程，锁 + 已提交 RUN-PLAN + G0，零持久写。
- 禁 flash / erase / GPT / RPMB / eFuse / relock；禁 `oem debug readq >= 0xa0000000`。
- 不搬、不删用户自己的 `/tmp` 目录；只清理本轮自己产生的临时文件。

## 验收判据（可直接从现有通道读出）

- 基线页为 exp-13 候选页 `902536a8...`，或 `0xF000..0x10010` 全零。
- `0x16`、`0x17`、`0x23`、`0x24`、`0x27`、`0x28`、`0x29` 各自等于自身索引。
- `0x41`=、`0x42`= 自身索引；`0x43` 是否落值决定修复是否生效。
- `0x4B`、`0x4C` 落值。
- `0x10008` 读新内核 SHA-256 前 8 字节。
