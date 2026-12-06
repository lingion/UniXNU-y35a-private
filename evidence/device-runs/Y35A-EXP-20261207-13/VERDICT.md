# Y35A-EXP-20261207-13 独立裁决

裁决实体：独立只读裁决。本实体没有参与本实验的计划、镜像构建、打包或设备采集。
本次只读取文件系统，没有连接设备，没有执行任何 `fastboot` 或 `adb` 命令，没有修改
任何其他文件，没有 commit。

裁决输入全部为原始文件：

- `evidence/run-plans/Y35A-EXP-20261207-13-run-plan.md`
  （SHA-256 `d6b2345227d3af20cf39e5c920abc46ba33f0dc55ab4214268928a31b5f988ee`）
- `evidence/device-runs/Y35A-EXP-20261207-13/captures/transcript.txt`
- `evidence/device-runs/Y35A-EXP-20261207-13/captures/baseline-page.bin`
- `evidence/device-runs/Y35A-EXP-20261207-13/captures/candidate-page.bin`
- `evidence/device-runs/Y35A-EXP-20261207-13/captures/SHA256SUMS`
- `GOAL.md`（SHA-256 `4bbafac21720266fbba1ee132fe35268beb4175fcea48c45153e35187d8c757e`）中
  的独立裁决与 D1/D2/D3 定义
- 只读校验的构建产物 `/Volumes/Mobile/UniXNU-build/artifacts/47676208935/ramboot/`
- 只读参考：`patches/xnu/native-y35a-commpage-trace-v1.patch` 与
  `patches/xnu/native-y35a-post16-trace-v1.patch`

槽读取方法固定为：从每个 69,632 字节页的偏移 `0xF000 + 8 * slot` 处读取 8 字节，
按小端 uint64 解出。`0x10008` 另读原始 8 字节顺序。

## 总体裁决

**PASS-WITH-CAVEATS。**

run plan 的五条 Pass criteria 全部成立，H1 没有被证伪。本轮唯一的新增 XNU 见证是
`0x41`（`commpage_populate()` 进入）和 `0x42`（`pmap_create_sharedpage()` 返回）；
`0x43` 至 `0x4A` 全空。因此最高连续落值槽是 `0x42`，第一个空槽是 `0x43`，
卡点位于 `pmap_create_sharedpage()` 返回之后、`commpage_init_cpu_capabilities()`
返回之前的区间内；按源码顺序最可疑的是该函数本身。这个定位有下列限定：

- 它只证明“没有观察到该调用之后的那条标记生效”，不证明标记指令本身被取指执行过。
- 它不排除 `commpage_init_cpu_capabilities()` 在返回路径上被异常或中断打断，
  也不排除 `0x43` 的存储本身未完成。
- 本裁决不能证明该函数内部哪一行卡住，也不能证明 `pmap_create_sharedpage()`
  内部的哪次分配动作正常。

CAVEAT 全部来自证据面不足，不是判据失败。具体见“证据限制”一节。

## 一、逐条判据表

| # | run plan 判据 | 实测字节值（候选页） | 判定 |
| --- | --- | --- | --- |
| C1 | 基线页是 Production binding 允许的两个值之一 | 基线整页 SHA-256 `512561c0a9b85ce296524215f8da6e5ae890bd8270343812b1fd85262c4fded9`；与 exp-12 候选页逐字节相同（`cmp` 无差异，69,632 B） | PASS（内容）。允许值一，exp-12 候选页仍驻留 |
| C2 | 七个 exp-12 地标不变 | `0x16`=`0x16`、`0x17`=`0x17`、`0x23`=`0x23`、`0x24`=`0x24`、`0x27`=`0x27`、`0x28`=`0x28`、`0x29`=`0x29` | PASS。七个值在基线页里已经全部存在，本轮没有新写任何一个，不能把它们当成本轮执行证据 |
| C3 | `0x10008` 读 `KERNEL_PREFIX` | 原始 8 字节 `de a1 13 2a 97 fc fb 1d`，等于内核 SHA-256 `dea1132a97fcfb1d9f3e2e75fa893923efde287538735d9e0ae384c59131863b` 的前 8 字节；小端 uint64 为 `0x1DFBFC972A13A1DE` | PASS |
| C4 | `0xF208`（slot `0x41`）== `0x41` | `0x41`（65） | PASS |
| C5 | `0x42..0x4A` 每个非零槽等于自身索引，且落值构成前缀 | `0x42`=`0x42`；`0x43..0x4A` 全为 `0` | PASS |

补充说明：

- `0x2A..0x3F` 在基线与候选里都全为零；run plan 已说明这在本轮是预期，不判失败。
- `0x40` 在基线和候选里都是 `0x40`。它在基线中已存在，不是本轮新见证，
  也不能用来证明本轮执行到了 `0x40` 之后的代码。
- 基线页的 `0x41..0x4A` 全为零，候选页只新增 `0x41`、`0x42`，因此“最高连续
  落值槽”在本轮没有歧义。

## 二、槽读数表

表中“基线”和“候选”均为原始页按 `<Q` 解出的十进制值，括号内为十六进制。

| slot | 偏移 | 基线 | 候选 | 是否本轮新增 |
| --- | --- | --- | --- | --- |
| `0x16` | `0xF0B0` | `0x16` (22) | `0x16` (22) | 否 |
| `0x17` | `0xF0B8` | `0x17` (23) | `0x17` (23) | 否 |
| `0x23` | `0xF118` | `0x23` (35) | `0x23` (35) | 否 |
| `0x24` | `0xF120` | `0x24` (36) | `0x24` (36) | 否 |
| `0x27` | `0xF138` | `0x27` (39) | `0x27` (39) | 否 |
| `0x28` | `0xF140` | `0x28` (40) | `0x28` (40) | 否 |
| `0x29` | `0xF148` | `0x29` (41) | `0x29` (41) | 否 |
| `0x2A` | `0xF150` | `0` | `0` | 否（仍空） |
| `0x2B` | `0xF158` | `0` | `0` | 否（仍空） |
| `0x2C` | `0xF160` | `0` | `0` | 否（仍空） |
| `0x2D` | `0xF168` | `0` | `0` | 否（仍空） |
| `0x2E` | `0xF170` | `0` | `0` | 否（仍空） |
| `0x2F` | `0xF178` | `0` | `0` | 否（仍空） |
| `0x30` | `0xF180` | `0` | `0` | 否（仍空；另见限制） |
| `0x31` | `0xF188` | `0` | `0` | 否（仍空） |
| `0x32` | `0xF190` | `0` | `0` | 否（仍空） |
| `0x33` | `0xF198` | `0` | `0` | 否（仍空） |
| `0x34` | `0xF1A0` | `0` | `0` | 否（仍空） |
| `0x35` | `0xF1A8` | `0` | `0` | 否（仍空） |
| `0x36` | `0xF1B0` | `0` | `0` | 否（仍空） |
| `0x37` | `0xF1B8` | `0` | `0` | 否（仍空） |
| `0x38` | `0xF1C0` | `0` | `0` | 否（仍空） |
| `0x39` | `0xF1C8` | `0` | `0` | 否（仍空） |
| `0x3A` | `0xF1D0` | `0` | `0` | 否（仍空） |
| `0x3B` | `0xF1D8` | `0` | `0` | 否（仍空） |
| `0x3C` | `0xF1E0` | `0` | `0` | 否（仍空） |
| `0x3D` | `0xF1E8` | `0` | `0` | 否（仍空） |
| `0x3E` | `0xF1F0` | `0` | `0` | 否（仍空） |
| `0x3F` | `0xF1F8` | `0` | `0` | 否（仍空） |
| `0x40` | `0xF200` | `0x40` (64) | `0x40` (64) | 否（基线已有） |
| `0x41` | `0xF208` | `0` | `0x41` (65) | 是 |
| `0x42` | `0xF210` | `0` | `0x42` (66) | 是 |
| `0x43` | `0xF218` | `0` | `0` | 否（仍空） |
| `0x44` | `0xF220` | `0` | `0` | 否（仍空） |
| `0x45` | `0xF228` | `0` | `0` | 否（仍空） |
| `0x46` | `0xF230` | `0` | `0` | 否（仍空） |
| `0x47` | `0xF238` | `0` | `0` | 否（仍空） |
| `0x48` | `0xF240` | `0` | `0` | 否（仍空） |
| `0x49` | `0xF248` | `0` | `0` | 否（仍空） |
| `0x4A` | `0xF250` | `0` | `0` | 否（仍空） |

`0x10008` 行：

| 字段 | 基线 | 候选 |
| --- | --- | --- |
| 原始 8 字节 | `be 24 c4 01 e9 3b e4 f3` | `de a1 13 2a 97 fc fb 1d` |
| 小端 uint64 | `0xF3E43BE901C424BE` | `0x1DFBFC972A13A1DE` |

基线的 `0x10008` 等于 exp-12 内核 SHA-256 `be24c401...` 的前 8 字节。候选的
`0x10008` 等于本内核 `dea1132a...` 的前 8 字节。两页在 `0x10000` 都是
`Y35AXNU2`（`0x32554E5841353359` 小端），这是打包 shim 写的交棒戳，不是 XNU
标记。

## 三、特别判断

1. **`0x41` 是否落值：是。** `0xF208` = `0x41`，基线为 `0`。补丁在
   `commpage_populate()` 函数体最前面插入该标记。
2. **`0x42` 是否落值：是。** `0xF210` = `0x42`，基线为 `0`。补丁在
   `sharedpage_rw_addr = pmap_create_sharedpage();` 之后插入该标记。反汇编确认
   `_pmap_create_sharedpage` 的调用点位于 `0x41` 存储之后、`0x42` 存储之前。
3. **`0x43` 是否为空：是。** `0xF218` = `0`。补丁在
   `commpage_init_cpu_capabilities();` 之后插入该标记。
4. **最高连续落值槽：`0x42`。** `0x41`、`0x42` 连续，`0x43` 起全空。
5. **`0x10008` 是否等于内核 SHA-256 前 8 字节：是。** 候选页原始字节
   `de a1 13 2a 97 fc fb 1d` 与 `dea1132a97fcfb1d…` 前 8 字节逐字节一致。
6. **基线页是否属于允许值：是。** 它精确等于允许值一
   `512561c0a9b85ce296524215f8da6e5ae890bd8270343812b1fd85262c4fded9`，
   不是允许值二（`0xF000..0xF1F8` 与 `0x10008` 全零）；基线页在 `0xF000..0xF1F8`
   里有完整阶梯，`0x10008` 非零。逐字节 `cmp` 也确认它与
   `evidence/device-runs/Y35A-EXP-20261206-12/captures/candidate-page.bin` 完全相同。

## 四、哈希与来源核对

### 4.1 captures 目录

`shasum -a 256` 重算结果：

| 文件 | 实测 SHA-256 | 与 `SHA256SUMS` |
| --- | --- | --- |
| `baseline-page.bin`（69,632 B） | `512561c0a9b85ce296524215f8da6e5ae890bd8270343812b1fd85262c4fded9` | 一致 |
| `candidate-page.bin`（69,632 B） | `902536a8406686cea081b282aedb90c5e13e69d60d621cc5f3e5809ca47468c5` | 一致 |
| `transcript.txt`（1,067 B） | `a1607b024f40d66d99663c1d932a1a97989b7f2459368797a2dff226bc941094` | 一致 |

`shasum -a 256 -c SHA256SUMS` 三项全部 `OK`。

### 4.2 构建产物

`/Volumes/Mobile/UniXNU-build/artifacts/47676208935/ramboot/` 只读核对：

| 对象 | 实测 | run plan 记录 | 结论 |
| --- | --- | --- | --- |
| `boot3.img` | 56,094,720 B；SHA-256 `2053c8cbf2d675e00474a919f918ecd8c44e74c4dde28d7166de77f5b70e1721` | 同值 | 一致 |
| `kernel.macho` | 12,859,592 B；SHA-256 `dea1132a97fcfb1d9f3e2e75fa893923efde287538735d9e0ae384c59131863b` | 同值 | 一致 |
| `kernel-packed.macho` | 12,859,592 B；SHA-256 `dea1132a97fcfb1d9f3e2e75fa893923efde287538735d9e0ae384c59131863b` | 同值 | 一致 |
| `package-manifest.json` 的 `boot_image_sha256` | `2053c8cb…e1721` | 同值 | 一致 |
| `native-build-plan.json` | 20 个 patch，最后一项即 order-19 commpage patch，SHA-256 `5b4201ae769d9141a9931dd7e2e9d9991e6d853c5b34f0cc648e70e506fd4fd6` | 同值 | 一致 |
| `native-build-plan.json` 的 `source_ref` | `494ffe1c29d37ca720c37328feb83069c9641b67` | 同值 | 一致 |
| `native-kernel-artifact.json` 的 `head_sha` | `d3647280331f5ae085bfcc5767638245b7e98343` | 同值 | 一致 |
| `package-provenance.json` 的 package 段 | `image_sha256=2053c8cb…`，`image_bytes=56094720` | 同值 | 一致 |

产物目录的 `SHA256SUMS` 共 29 项，`shasum -a 256 -c` 29/29 全部 `OK`。

`package-provenance.json` 中可核到的 GitHub 绑定：native run
`47674351969`、native artifact id `15998652469`、native artifact digest
`sha256:cdd6609b25e2697d861d646d68c2ccf9f286f8d8d4077fd04591580af15a5f3a`、
headSha `d3647280331f5ae085bfcc5767638245b7e98343`，均与 run plan 一致。

**无法核到的一项**：run plan 记载 package artifact `y35a-ramboot-47676208935`
id `15998998651`、digest `sha256:e16ec24a…6961d73`，这两个值只出现在 run plan
本身；本地 `package-provenance.json` 只记录 `workflow_run_id=47676208935`、
`image_sha256` 和 headSha，没有记录 package artifact 的 id 与 zip digest。
因此“package artifact 的 id/digest 已被独立复算”这一条不成立，只能记为
“本地未发现独立来源”。这不妨碍 `boot3.img` 哈希与 manifest 一致，但属于
生产绑定的一个缺口。

### 4.3 补丁与反汇编

`patches/xnu/native-y35a-commpage-trace-v1.patch` 实测 SHA-256 为
`5b4201ae769d9141a9931dd7e2e9d9991e6d853c5b34f0cc648e70e506fd4fd6`，
与 run plan 和 `native-build-plan.json` 一致。该补丁只做三件事：加入
`y35a_diag.h`、插入十个 `Y35A_TMARK`、不改变任何分支、返回值或分配。

`Y35A_TMARK(v)` 的实现在 `native-y35a-post16-trace-v1.patch`：

```c
#define Y35A_TMARK(v) do { \
    if (gPanicBase != 0) { \
        *(volatile uint64_t *)(uintptr_t)(gPanicBase + 0xF000ULL + 8ULL * (v)) = (v); \
        __asm__ volatile("dsb sy" ::: "memory"); \
    } \
} while (0)
```

这与 run plan 的槽公式一致。`llvm-objdump` 对 shipped `kernel.macho` 的
`_commpage_populate` 反汇编确认：

- `0x41` 的存储 `mov w9,#61960` / `mov w10,#65` / `str` 位于函数体最前。
- `0x41` 之后紧接 `bl _pmap_create_sharedpage`，再之后是 `0x42` 的
  `mov w9,#61968` / `mov w10,#66` / `str`。
- `0x43` 的 `mov w9,#61976` / `mov w10,#67` / `str` 位于
  `bl _ml_cpu_get_info`、`_ml_get_max_cpus`、`_arm_mvfp_info`、
  `_arm64_wfe_allowed` 等调用之后；这印证 `0x43` 确实是
  `commpage_init_cpu_capabilities()` 返回之后的标记，而不是函数入口标记。
- 十个标记的立即数 `61960..62032` 各恰好出现一次，值 `65..74` 各恰好出现一次。

因此槽读数的语义不是转述，而是补丁、槽公式与 shipped 内核三者一致的结果。

## 五、“卡点位于 commpage_init_cpu_capabilities() 内部”是否成立

**只能成立到区间层级；“函数内部”这一更强的表述本轮证据不能严格证明。**

支持依据：

- 补丁顺序固定：`0x41` 在函数入口，`0x42` 在 `pmap_create_sharedpage()` 返回后，
  `0x43` 在 `commpage_init_cpu_capabilities()` 返回后。
- 候选页 `0x41`、`0x42` 落值，`0x43` 为空，且 `0x41`、`0x42` 的值都等于自身索引。
- 基线与候选逐字节比较只差 12 字节：`0x10A..0x10B`、`0xF208`、`0xF210`、
  `0x10008..0x1000F`。没有第三个新槽，也没有其他槽被改写。
- 本内核 `_vm_commpage_init` 在 `bl _commpage_populate` 之后只有打印与返回，
  所以 `0x2A` 仍空与 `commpage_populate()` 未返回一致。

不能由本轮证据证明的部分：

- 不能证明 `commpage_init_cpu_capabilities()` 内部的哪一条指令、哪一次调用或
  哪一次等待导致未返回。该函数内部本轮没有插桩。
- 不能证明 `0x43` 对应的 `str` 指令被取指而失败；只能说该存储没有生效。
  存储可能因为异常、中断、死锁、缓存/内存访问问题或控制流未到达而缺失。
- `0x42` 之后、`commpage_init_cpu_capabilities()` 调用之前，本轮源码里只有
  `commPagePtr` 赋值和 `_COMM_PAGE_VERSION` 存储两条普通赋值。按定义它们不写
  标记，因此本轮读不到停顿点；我们不能把“停顿发生在这两条赋值上”当作已被
  排除，只能确认它们没有进入任何可观测槽。
- 因此最稳妥的表述是：**最高已见实存槽为 `0x42`，第一个空槽为 `0x43`，
  卡点在 `pmap_create_sharedpage()` 返回之后、`commpage_init_cpu_capabilities()`
  返回之前的区间内。** 按补丁语义，这个区间包含 `commPagePtr` 赋值、
  `_COMM_PAGE_VERSION` 存储和 `commpage_init_cpu_capabilities()` 调用；
  由于前两条是无阻塞赋值，最合理的解释是停顿发生在函数执行体内；但本轮
  证据没有在该函数内部插桩，不能把这两条赋值单独排除，更不能进一步归因
  到该函数内部的具体子步骤。

## 六、证据限制

以下项目**未被本轮证据证明**，只能记为“未发现反证”或“未核”：

1. **G0 六项检查未被 transcript 证明。** transcript 只有 24 行，列出了
   `getvar:product`、`version`、`unlocked`、`secure`、`serialno`、
   `max-download-size` 与 `oem y35a layout`、`oem help` 的 `OKAY` 行，
   但没有记录具体返回值，也没有记录 G0 的判定逻辑、锁状态、进程检查或备份边界。
   因此只能写“未发现越线证据”，不能写“G0 六项已证明”。
2. **命令时序与“恰好一次 boot”未被证明。** transcript 有 `started_at`、
   `boot_at`、`reenum_at`、`capture_resume_at`、`finished_at`，但没有逐条命令的
   时间戳，也没有 runner 的完整命令日志。不能从这份 transcript 独立证明只执行了
   一次 `download`/`boot`，也不能证明没有第二条启动路径。
3. **`oem y35a panic` + `get_staged` 的调用未被 transcript 直接记录。**
   transcript 只出现 `stage OKAY`、`baseline_upload OKAY`、`stage2 OKAY`、
   `candidate_upload OKAY`。无法从这些行区分 `oem y35a panic` 与 probe 自身的
   stage 路径。行序显示 `baseline_sha` 在 `download OKAY` 之前，这与 run plan
   要求一致，但没有独立的命令级时间戳或 runner 原始日志来证明这一点。
   文件修改时间（baseline `01:07:14+0800`、run plan `01:06:56+0800`、
   candidate `01:08:00+0800`）与 transcript 的 `started_at 17:07:13Z` 相容，
   仍只能作为旁证。
4. **设备恢复状态未证明。** transcript 没有记录 `fastboot devices` 的返回、
   设备是否回到 fastboot、是否有 panic 文本、是否有 watchdog 复位。不能声称
   “boot 后设备干净返回”。
5. **本轮不能证明 launchd、SpringBoard、D1、D2、D3 有任何进展。**
   本轮没有任何 launchd/AMFI/用户态见证，`0x2A..0x3F` 全空，`0x43..0x4A` 全空。
   `0x41`、`0x42` 只说明进入了 `commpage_populate()` 并越过了
   `pmap_create_sharedpage()`，与 D1/D2/D3 无关。
6. **不能证明全局没有 panic。** 页面里只有标记，没有 panic 文本、异常记录或
   watchdog 证据。即使页面没有 panic 字符串，也不能排除设备在别处 panic 后
   被复位。
7. **`0x30` 是否编入本轮二进制未核。** exp-12 裁决记录 `0x30` 因
   `CONFIG_SCHED_SFI` 未生效而缺席。本轮没有重新确认该配置在本内核中的状态，
   所以不能把 `0x30` 的空值当作“函数卡住”的证据。
8. **`0x10008` 的“内核前缀”只证明打包 shim 的戳。** 它由
   `scripts/y35a/package_native.py` 在分支到 XNU 之前写入，不能单独证明 XNU
   执行了任何代码。本轮 XNU 证据来自 `0x41`、`0x42` 两个槽，不来自
   `0x10008`。
9. **package artifact id/digest 未独立复核。** 见 4.2。
10. **没有 positive control。** 本轮没有在同一内核上先写一个已知可落值的
    测试标记（例如 `0x40` 或 `0x4B`），也没有错误 slot/错误内核负对照。
    因此 `0x43` 为空只能解释为“未观测到”，不能排除“该地址本轮不可写”这类
    全局写入故障。run plan 的写安全说明依赖 exp-11/exp-12 已写 `0x27..0x29`
    的同一路径；本轮基线里这些槽已存在，不能作为本轮写入能力的正对照。

## 七、结论

本轮实验在“字节判据”层面全部通过，可以作为 `commpage_populate()` 子步骤
阶梯的一次有效观测：

- `0x41`、`0x42` 落值，`0x43` 为空；
- 最高连续落值槽为 `0x42`；
- 第一个空槽为 `0x43`；
- 卡点位于 `pmap_create_sharedpage()` 返回之后、
  `commpage_init_cpu_capabilities()` 返回之前的区间内；本轮证据不能把该函数
  执行体与它前面两条无阻塞赋值严格分开。

但本轮**不能**证明 G0 六项、命令时序、恰好一次 boot、设备恢复状态、
launchd/SpringBoard/D1/D2/D3 进展或全局无 panic。裁决为
PASS-WITH-CAVEATS，CAVEAT 集中在运行纪律与证据面，而不是字节判据。

下一步若要收紧结论，应优先补两类证据：一是本轮同内核的 positive control
（在 `0x4B` 或已确认可写槽写一个已知值并在同一页读回），二是在
`commpage_init_cpu_capabilities()` 内部按固定语义插入更细的标记并重新打包，
用同一套哈希绑定流程验证。
