# exp-14 独立裁决

裁决实体：独立只读执行体。本实体没有参与本实验的计划、镜像构建、打包或设备采集。
本轮只读取文件系统与构建产物，没有连接设备，没有执行 `fastboot` 或 `adb`，没有
修改除本文件以外的任何文件，没有 git 写操作。

裁决输入（SHA-256 均为本轮亲自计算）：

- `evidence/run-plans/Y35A-EXP-20261207-14-run-plan.md`
  `475a23825f456f7f02af3914769a6a9c98c8edfd864d202054b7883291f6f607`
- `captures/baseline-page.bin`
  `902536a8406686cea081b282aedb90c5e13e69d60d621cc5f3e5809ca47468c5`
  （69,632 B）
- `captures/candidate-page.bin`
  `c2d871356192b10727ff69b589bbc7a90b581661817f41da8e0427ba7a378ecb`
  （69,632 B）
- `captures/transcript.txt`
  `72ec215d2e47e8471dc5b0750c4f66ff27cf71bcdcda4cfaac4a36ebff9823a3`
  （27 行）
- `captures/SHA256SUMS`
  `c8be8403a347ec8e91ac5cba635a35b717dc0aeea5d69311d75b6e9eefb85f37`
- `/Volumes/Mobile/UniXNU-build/artifacts/47680313621/ramboot/kernel.macho`
  `2c7fa8500555c46ebc09960de167580ea0c0c2aab2c9fdb7c67ad314c837e46c`
  （12,859,592 B）
- `patches/xnu/native-y35a-commpage-max-cpus-v1.patch`
  `a3070d1a709bdab69903aadc4d0fdd91cfa58dd08beffc6713586f661ed8f1de`
- `boot3.img`
  `e768869b9219d9a6d3c941b3049e4f7c688f0214cb387366ca1509ddd4784bfe`
  （56,094,720 B）

## 结论

**INCONCLUSIVE（证据不足，不能判定）。**

本轮两页都严格是 69,632 字节，逐字节比较只有 `0x10008..0x1000F` 这 8 个字节不同，
其余 69,624 字节完全一致。并且本轮基线页与 exp-13 候选页逐字节相同（`cmp` 无输出，
SHA-256 同为 `902536...`）。因此本轮没有任何新的 XNU 侧落值，`0x43..0x4C` 全空，
`0x41`、`0x42` 与基线相同，都是 exp-13 的继承值。

这 8 个差异字节是 `entry.S` 在 `br x1` 跳内核之前写入的内核 SHA 前缀。它只证明新
`boot3.img` 的垫片开始执行过，不证明内核入口被执行，更不能证明内核走到了
`arm_init` 或 `commpage_populate()`。

反汇编确认 order-20 的调用点在候选二进制里存在，位置是
`0xfffffff007240374..0xfffffff007240390`。但 `0x661` 标记被编译成
`stur x8, [x22, #97]`，即对 `0x859F0661` 做 8 字节、奇数地址的存储；该地址位于
bootstrap 页表安装的 2 MiB Device-nGnRnE 块内，按 ARMv8 规则属于不支持的非对齐
Device 访问，预期触发 alignment fault。即使该存储被允许，后面 `cpu_init()` 之后的
`0x660` 8 字节对齐存储会覆盖 `0x859F0660..0x859F0667`，把 `0x661` 的记录完全抹掉。
所以 `0x661` 无论是否执行都无法从当前页面读回，页面也无法区分“没执行”“执行后
被覆盖”“执行时 fault”三种情况。

因此，本实验既没有证明 `ml_get_max_cpus()` 阻塞假设成立，也没有证明 v1 调用点
自身崩溃。按 run plan 的字面规则，`0x4B` 为空会触发“H1 被证伪”；但该规则以
“候选内核确实执行到该点”为前提，而本实验没有建立这个前提。故整体裁决取
INCONCLUSIVE，而不是 FAIL，也不是 PASS。

## 逐条判据

| # | run plan 的 Pass 判据 | 本轮实测 | 判定 | 是否本轮新证据 |
| --- | --- | --- | --- | --- |
| C1 | 基线页是两个允许值之一 | `902536a8406686cea081b282aedb90c5e13e69d60d621cc5f3e5809ca47468c5`，等于 exp-13 候选页，逐字节相同 | PASS | 否。内容合法，但 transcript 没有记录基线读取发生在 `download` 之前 |
| C2 | `0x16`、`0x17`、`0x23`、`0x24`、`0x27`、`0x28`、`0x29` 各等于自身 | 全部等于自身索引 | PASS | 否。基线页已存在全部七值，本轮没有新写任何一个 |
| C3 | `0x10008` 读 `KERNEL_PREFIX` | 原始 8 字节 `2c 7f a8 50 05 55 c4 6e`，等于内核 SHA-256 前 8 字节 | PASS | 是，但写入者是 `entry.S` 垫片，不是内核 |
| C4 | `0x41` == `0x41`，`0x42` == `0x42` | `0x41`、`0x42` 均为自身 | PASS | 否。基线页已存在，继承自 exp-13 |
| C5 | `0x4B` == `0x4B` 且 `0x4C` == `0x4C` | 两者均为 `0` | FAIL | 是（空值），但无法证明候选内核执行到了这里 |
| C6 | `0x41..0x4C` 的非零槽等于自身且构成前缀 | `0x41`、`0x42` 连续落值，`0x43..0x4C` 全空，最高连续落值槽为 `0x42`，第一个空槽为 `0x43` | PASS（形式） | 否。前缀由继承值构成，不能归因本轮 |

补充说明：

- 按 run plan，`0x2A..0x3F` 保持零是本轮预期，不判失败。
- C5 的 FAIL 是“测得的结果不满足判据”，不等于“H1 已经被有效证伪”。本实验没有
  独立证据证明候选内核执行到了 `ml_init_max_cpus()` 或 `commpage_init_cpu_capabilities()`。
- C3 的 PASS 只能绑定镜像。`entry.S` 在 `br x1` 之前写前缀，随后还可能因为段拷贝、
  EL 检查或跳转失败而停机，因此前缀出现不代表内核执行。

## 证据

### 1. 两页逐字节比较

两文件都是 69,632 字节。`cmp -l` 只有 8 行，1-based 位置 65545..65552，对应
0-based 偏移 `0x10008..0x1000F`。`cmp` 输出为八进制，换算成十六进制如下：

| 偏移 | 基线 | 候选 |
| --- | --- | --- |
| `0x10008` | `de` | `2c` |
| `0x10009` | `a1` | `7f` |
| `0x1000A` | `13` | `a8` |
| `0x1000B` | `2a` | `50` |
| `0x1000C` | `97` | `05` |
| `0x1000D` | `fc` | `55` |
| `0x1000E` | `fb` | `c4` |
| `0x1000F` | `1d` | `6e` |

结论：只有这 8 字节不同，其余 69,624 字节完全一致。候选值 `2c7fa8500555c46e` 就是
内核 SHA-256 `2c7fa8500555c46ebc09960de167580ea0c0c2aab2c9fdb7c67ad314c837e46c`
的前 8 字节；基线值 `dea1132a97fcfb1d` 是 exp-13 内核 SHA 的前 8 字节。

两页的 `0x10000` 都是 `Y35AXNU2`（`59 33 35 41 58 4e 55 32`），`0x10018` 都是
`a0 20 25 a0`，`0x10080` 都是 `R260CPY0` 加 `a02520a0`。这些在两页相同，是垫片
本就会写的固定值，不能用来区分本轮。

### 2. gPanicBase 通道槽值

读取方法：从每页偏移 `0xF000 + 8 * slot` 读 8 字节，小端解 uint64。基线与候选在
全部槽上完全一致，下面只列候选页，基线同值。

```
slot  value    slot  value    slot  value    slot  value
0x08  0x08     0x09  0x09     0x0a  0x0a     0x0b  0x0b
0x0c  0x0c     0x0d  0x0d     0x0e  0x0e     0x0f  0x0f
0x10  0x10     0x11  0x11     0x12  0x12     0x13  0x13
0x14  0x14     0x15  0x15     0x16  0x16     0x17  0x17
0x18  0x00     0x19  0x19     0x1a  0x00     0x1b  0x1b
0x1c  0x00     0x1d  0x1d     0x1e  0x00     0x1f  0x00
0x20  0x20     0x21  0x21     0x22  0x22     0x23  0x23
0x24  0x24     0x25  0x00     0x26  0x00     0x27  0x27
0x28  0x28     0x29  0x29     0x2a  0x00
0x40  0x40     0x41  0x41     0x42  0x42     0x43  0x00
0x44  0x00     0x45  0x00     0x46  0x00     0x47  0x00
0x48  0x00     0x49  0x00     0x4a  0x00     0x4b  0x00
0x4c  0x00
```

`0x2B..0x3F` 全为零。`0x08` 到 `0x29` 的落值模式与 exp-13 相同，`0x40..0x42`
也与 exp-13 相同。

本轮是否产生新的 T 通道标记：**没有**。与基线页比较，唯一的 8 个差异字节位于
`0x10008`，属于 C 通道，不属于任何 `0xF000 + 8*slot` 槽。`0x4B`、`0x4C` 都是 `0`。

### 3. 与 exp-13 结论的关系，以及 console 初始化

exp-13 的结论是：`0x42`（`pmap_create_sharedpage()` 返回）已落值，`0x43`
（`commpage_init_cpu_capabilities()` 返回）为空。本轮这两点完全没变，且基线页
就是 exp-13 的候选页，所以 `0x42` 是本轮开始前就存在的继承值，不是本轮新证据。

T 通道的语义（来自 `patches/xnu/native-y35a-console-tail-v1.patch`）：

- `0x08`：`kernel_bootstrap_thread` 里 `printf("%s\n", version)` 之后、`console_init()`
  之前。
- `0x0A`：`console_init()` 返回之后。
- `0x0B..0x16`：`sched_init`、`PMAP_ACTIVATE_KERNEL`、`machine_init`、`task_init`、
  `thread_init`、`PE_init_iokit` 等之后。

因此“0x08 已落值”本身不能说明 console 初始化完成，只能说明代码走到了 version
打印；`0x0A` 才是 console 初始化之后的标记。本轮 `0x08..0x16` 全部与基线相同，
没有新写，无法把它们归因于本轮 boot。

由此对本轮 boot 的判断是：**不能证明本轮走到了 console 初始化之后**。现有页面
只证明某一次 boot（至少是 exp-13 那次）走过 console_init。并且 `arm_init` 在
`kernel_bootstrap_thread` 之前执行；如果本轮在内核里执行到 `0x661` 的非对齐
Device 存储并触发 alignment fault，那么它会在 `console_init` 之前就停下，T 通道
不会得到任何新标记。观察到的正是“无新增 T 标记”，但这与“内核根本没跑起来”
无法区分。

### 4. kernel.macho 反汇编

工具：`/Applications/Xcode.app/Contents/Developer/Toolchains/XcodeDefault.xctoolchain/usr/bin/llvm-objdump`，
限定地址范围输出，没有 dump 整个文件。

`_arm_init` 位于 `0xfffffff007240160`。order-20 调用点：

```
fffffff007240364: bl   _ml_parse_cpu_topology
fffffff007240368: mov  w8, #1576
fffffff00724036c: str  x8, [x22, #40]        ; 0x859F0628，标记 0x628
fffffff007240370: dsb  sy
fffffff007240374: bl   _ml_get_cpu_count
fffffff007240378: cbz  w0, 0xfffffff007240384
fffffff00724037c: bl   _ml_get_cpu_count
fffffff007240380: bl   _ml_init_max_cpus
fffffff007240384: mov  w8, #1633            ; 0x661
fffffff007240388: stur x8, [x22, #97]       ; 8 字节写到 0x859F0661
fffffff00724038c: dsb  sy
fffffff007240390: bl   _ml_get_boot_cpu_number
```

`x22` 的来源在函数入口：

```
fffffff007240180: mov  w22, #1536           ; 0x600
fffffff007240184: movk w22, #34207, lsl #16 ; 0x859F
```

所以 `x22 = 0x859F0600`，`[x22, #97] = 0x859F0661`。这与 C 宏
`0x859F0000 + 0x661` 等价。

后续 `cpu_init()` 之后的标记：

```
fffffff007240478: bl   _cpu_init
fffffff00724047c: mov  w8, #1632            ; 0x660
fffffff007240480: str  x8, [x22, #96]       ; 8 字节写到 0x859F0660
```

`0x660` 的 8 字节存储覆盖 `0x859F0660..0x859F0667`，正好覆盖 `0x661` 记录的
`0x859F0661..0x859F0667`。`0x661` 的记录只剩 `0x859F0668`，而该字节本来就是 0。
这与实际页面一致：`0x10660 = 0x660`、`0x10661 = 0x06`、`0x10668 = 0`。

commpage 侧：

```
fffffff00725ccf8: bl   _ml_get_max_cpus
fffffff00725cd00: cbnz w0, 0xfffffff00725cd10
fffffff00725cd04: ... panic ...
fffffff00725cd24: mov  w10, #62040          ; 0xF258
fffffff00725cd28: mov  w11, #75             ; 0x4B
fffffff00725cd2c: str  x11, [x9, x10]       ; slot 0x4B
...
fffffff00725cdf0: mov  w9, #62048           ; 0xF260
fffffff00725cdf4: mov  w11, #76             ; 0x4C
fffffff00725cdf8: str  x11, [x10, x9]       ; slot 0x4C
```

run plan 的 Production binding 写“`mov w9, #62008` / `#62016`（`0x4B` / `0x4C`）在
`0xfffffff00725cfb4` 和 `0xfffffff00725cfe0`”，这条陈述是错的。该两个地址实际是
62008 = `0xF238`（slot `0x47`）和 62016 = `0xF240`（slot `0x48`），值为 71 和 72。
真正的 `0x4B`、`0x4C` 在 `0xfffffff00725cd24` 和 `0xfffffff00725cdf0`，值为 62040
和 62048。补丁内容和二进制本身是对的，run plan 的地址抄写错误不影响补丁存在性，
但说明 binding 的“反汇编核对”并不完全可靠。

`ml_get_max_cpus` 的阻塞结构（`0xfffffff0072555ec`）：

```
fffffff007255604: ldr  w8, [x8, #2280]      ; max_cpus_initialized
fffffff007255608: cmp  w8, #1
fffffff00725560c: b.eq 0xfffffff00725563c
fffffff007255618: mov  w9, #2
fffffff00725561c: str  w9, [x8]
fffffff00725562c: bl   _assert_wait
fffffff007255634: bl   _thread_block
```

`ml_init_max_cpus`（`0xfffffff007255574`）在状态已经是 1 时直接返回，否则写
`avail_cpus` 等字段、必要时唤醒等待者，最后 `str w8=1` 到 `[x20, #2280]`。
`ml_get_cpu_count`（`0xfffffff007255ca4`）只是 `ldr w0, [x8, #2284]; ret`，是纯读。
因此 order-20 的逻辑在源码层面成立，问题在于标记通道，不在条件判断本身。

`boot3.img` 内也能找到 order-20 的指令字节：
`28 cc 80 52 c8 12 06 f8`（`mov w8,#1633; stur x8,[x22,#97]`）出现在偏移
`0x24a5e4`，`0x4B` 的三指令序列出现在 `0x266f84`，前缀常量
`2c 7f a8 50 05 55 c4 6e` 出现在 `0xa70`。这证明镜像文件确实携带了本次改动，
但仍不证明设备启动的是这个镜像。

### 5. `0x10008` 前缀的来源

`/Volumes/Mobile/UniXNU-build/artifacts/47680313621/ramboot/entry.S` 的 `enter:`
段在跳内核之前执行：

```
ldr x10,=0x859f0000
ldr x11,=0x31554e5841353359   ; "Y35AXNU1"
str x11,[x10]
ldr x11,=0x6ec4550550a87f2c   ; 小端即 2c7fa8500555c46e
str x11,[x10,#8]
...
ldr x11,=0x32554e5841353359   ; "Y35AXNU2"
str x11,[x10]
...
ldr x1,=0xa02520a0
br  x1
```

前缀在 `enter` 的最初几条指令里就写入，早于段拷贝、EL 检查和 `br x1`。因此
`0x10008` 的新值只能证明新垫片开始执行，不能证明垫片完整跑完，更不能证明内核
入口被执行。

### 6. `0x661` 的对齐与 Device 语义

`stur x8, [x22, #97]` 是 64 位存储，地址 `0x859F0661` 不是 8 的倍数，属于非对齐
访问。`patches/xnu/native-y35a-arminit-ladder-v1.patch` 在 `start.s` 里为
`0x85800000` 安装 2 MiB block，描述符
`0x006000000000040d` 的 attrindx 为 3，补丁注释明确写的是
“MAIR attr3 = Device nGnRnE”。`0x859F0661` 位于该 2 MiB 块内，因此是
Device-nGnRnE 内存。

ARMv8-A 的规则是：对 Device 内存的非对齐访问不被支持，会触发 alignment fault；
`SCTLR_ELx.A` 只控制 Normal 内存的对齐检查，不能放行 Device 内存的非对齐访问。
本机没有 ARM ARM 原文；该结论由两条外部检索结果一致印证（StackOverflow
question 69011672 的答复，以及引用 ARMv8 手册的 alignment 说明），按架构规则
使用，并标注为体系结构推断而非本机实测。

由此可见两种可能都无法排除：

- 如果本轮执行到 `0x859F0661`，该存储可能直接触发 alignment fault，导致
  `master_cpu = ...`、`cpu_init()`、`0x660`、`0x670`、`arm_vm_init()` 都不会执行。
- 如果该存储没有 fault（例如实际映射属性与补丁注释不符），它也会被后面的
  `0x660` 存储覆盖，仍然无法读回。

所以页面上的 `0x10660 = 0x660` 不能反推“本轮执行过 0x661”。它同样可能只是
exp-13 的残留。

### 7. transcript 的实际内容

`transcript.txt` 实际 27 行（不是 24 行），全部行的时间戳都是
`2026-12-06T17:49:24Z`。内容只有：

- 两行 `getvar`：`product`、`serialno`。
- 一行 `oem y35a panic`。
- 一行 `candidate_upload attempt 1 OKAY size 69632`。
- 一行候选页 SHA。
- 22 行槽值与 `kernel_prefix`。
- 一行 `finished_at`。

没有 `getvar version/unlocked/secure/max-download-size`，没有 `oem y35a layout`，
没有 `oem help`，没有 `download`，没有 `boot`，没有 `reenum`，也没有基线
`get_staged` 的记录。所有时间戳相同，无法据此建立步骤顺序。

## 缺口与限制

- **没有内核执行证据。** 页面与基线只差垫片写入的 8 字节；`0x10008` 在 `br x1`
  之前写入。无法区分“内核没跑”“内核在 `0x661` fault”“内核跑过 `0x661` 后被
  覆盖并停在别处”。
- **没有本轮专属 nonce。** 所有 T/C 槽的落值都与 exp-13 相同，无法证明这些值
  是本轮写入还是上次残留。
- **`0x661` 通道设计不可用。** 非对齐 Device 存储可能 fault；即使不 fault，也会
  被 `0x660` 的 8 字节对齐存储覆盖。
- **guard 分支不可观测。** `ml_get_cpu_count() == 0` 与否只影响是否调用
  `ml_init_max_cpus`，分支前后没有独立标记，页面无法判断走了哪一支。
- **无法拆分阻塞点。** `0x4B` 为空只能说明没有观察到 `commpage_cpus()` 返回，
  不能区分“根本没到 commpage”“guard 为假、`ml_get_max_cpus` 仍阻塞”“`0x661`
  先 fault”。
- **transcript 不是原始串口/fastboot 日志。** 27 行同一时间戳，缺少 G0 顺序所需的
  `getvar`、`layout`、`help`，缺少基线读取与 `download` 的前后关系，缺少
  `download OKAY`、`boot OKAY`、重新枚举记录，无法证明恰好一次 boot。
- **基线来源未被 transcript 绑定。** 基线文件内容合法且与 exp-13 候选页一致，但
  transcript 没有记录基线 `get_staged` 及其哈希，无法仅凭 transcript 证明它是在
  `download` 之前读取的。
- **没有串口或 panic 文本。** 无法判断 hang 点是否移动，也无法判断是否发生了
  alignment fault。
- **run plan 的反汇编地址抄写错误。** `0xfffffff00725cfb4` / `0xfffffff00725cfe0`
  实际是 slot `0x47` / `0x48`，不是 `0x4B` / `0x4C`。真正的 `0x4B` / `0x4C`
  地址是 `0xfffffff00725cd24` / `0xfffffff00725cdf0`。
- **时间戳与实验编号的日期差异可解释，但不是证据。** `2026-12-06T17:49:24Z`
  在 Asia/Taipei 是 `2026-12-07 01:49:24`，与实验编号不矛盾；但所有步骤共用同一
  时间戳，仍然不能证明步骤顺序或 boot 次数。

## 对 exp-15 的建议

1. **换掉 `0x661` 标记。** 使用对齐且不重叠的空槽，例如 `0x668`
   （`0x859F0668`）。它不与 `0x660`（`0x859F0660..0x859F0667`）或 `0x670`
   （`0x859F0670`）重叠，是现成的空位。不要再用奇数偏移做 8 字节存储。
2. **把 order-20 拆成至少两个标记。** 在 `if (ml_get_cpu_count() != 0)` 之前写
   “进入 order-20 块”，在 `ml_init_max_cpus()` 之后写“调用返回”。这样可以把
   “没到”“guard 为假”“调用执行但后面仍阻塞”区分开。
3. **在 commpage 侧加调用前后标记。** 在 `commpage_cpus()` 之前、`0x4B` 之前和
   `0x4C` 之后各加一个独立对齐槽，确保 `0x4B` 为空时能判断是没进入
   `commpage_init_cpu_capabilities()`，还是卡在 `ml_get_max_cpus()`。
4. **加一个本轮专属 nonce。** 在 `start.s` 或 `arm_init` 最早的位置，把一个只有
   本次构建才有的 64 位常量写进空闲对齐槽。这样即使内核只跑到 `arm_init` 开头，
   也能证明“本轮内核执行过”，不再依赖继承值。
5. **清理或轮换继承页。** 本轮基线是 exp-13 的整页残留，导致所有旧落值都无法
   归因。exp-15 应使用新的 nonce 槽，或让内核在最早阶段写一个与 exp-14 不同的
   值，确保页面能区分本轮与上一轮。
6. **transcript 改为原始日志。** 逐行记录时间戳，至少包含 `getvar` 全字段、
   `oem y35a layout`、`oem help`、基线 `get_staged` 与哈希、`download` 的
   `OKAY` 和字节数、`boot` 的 `OKAY`、重新枚举轮询、boot 后 `get_staged`，
   并保留两次间隔读取以证明页面稳定。明确记录只有一次 boot。
7. **修正 run plan 的 binding 地址。** `0x4B` 在 `0xfffffff00725cd24`，`0x4C` 在
   `0xfffffff00725cdf0`；`0xfffffff00725cfb4` / `0xfffffff00725cfe0` 是
   `0x47` / `0x48`。
8. **如果 exp-15 的对齐标记落值而 `0x4B` 仍为空，才可以判定 H1 被有效证伪。**
   在此之前，`0x4B` 为空只能算“未观察到”，不能算“假设被推翻”。
