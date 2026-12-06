# VERDICT Y35A-EXP-20261207-16 — 独立裁决

裁决员：独立执行实体（未产出本实验任何证据）。
裁决方式：离线。未执行任何设备 / adb / fastboot 操作，未 flash，未 commit，未 push。
只依据已提交的原始产物、本机构建产物和 git 历史；RESULT.md 的结论仅作为待核对的断言。

## 结论：PASS-WITH-CAVEATS

裁决范围：仅限于 RESULT.md 的核心主张——候选页中槽位 0x52 为本轮新写入、
`_pthread_init` 的 NULL 分支被执行且未 panic、新内核在 `_tcp_init` 调用的
`_aes_encrypt_key128` 处发生 data abort。不裁决稳定性、launchd、SpringBoard、触控。

---

## 1. 哈希、大小与包内 SHA256SUMS

命令：`shasum -a 256 ...` 与 `wc -c ...`

| 文件 | sha256 | 字节数 |
|---|---|---|
| ramboot/boot3.img | 13c8fa1181ba8d97b2eef318a13c79e40c3a9b405d44a67e5714c3474c38963a | 56,094,720 |
| ramboot/kernel.macho | f6371beb0ce974f516f91ec412f10bf7304d97554d00991c94d1e5fb863f330c | 12,859,592 |
| ramboot/native-build-plan.json | 1e0f45402286a6c180f5f1e8f138c99a0dd670c1b8e4b05f5ec8966a7f8c89f9 | — |
| captures/baseline-page.bin | a6bf16998b3429ea9c6323f7d3f1d1a3f805c7fe395e5538996bb152958807cb | 69,632 |
| captures/candidate-page.bin | 4fc565d3201e7901fdc8e9e267b021e17e79711e98576131c8dc6c82e9a0d28a | 69,632 |

- 与 ramboot/SHA256SUMS 完全一致（boot3.img、kernel.macho、native-build-plan.json）。
- 与 captures/SHA256SUMS 完全一致（两个页面）。
- 与 RUN-PLAN 的 Production binding 记录一致（boot3 大小与哈希、kernel 大小与哈希、KERNEL_PREFIX `f6371beb`）。
- 两个页面大小均为 69,632 字节。
- ramboot/SHA256SUMS 中 `kernel-packed.macho` 与 `kernel.macho` 哈希相同（f6371beb…）。

## 2. 基线页是否为允许值

- 基线 sha256 = `a6bf16998b…807cb`，属于 RUN-PLAN 允许的两个值之一。
- 独立核对：exp-15 的 `evidence/device-runs/Y35A-EXP-20261207-15/captures/candidate-page.bin`
  的 sha256 也是 `a6bf16998b…807cb`，基线确为 exp-15 候选页原样留存。
- 基线 `0xF000..0x10018` 并非全零，因此适用的是第一个允许值。

## 3. 槽位逐项（偏移 0xF000 + 8*slot，小端 u64）

| slot | 偏移 | 基线 | 候选 | 判定 |
|---|---|---|---|---|
| 0x40 | 0xF200 | 0x40 | 0x40 | 相同，继承 |
| 0x41 | 0xF208 | 0x41 | 0x41 | 相同，继承（非本轮证据） |
| 0x42 | 0xF210 | 0x42 | 0x42 | 相同，继承 |
| 0x43 | 0xF218 | 0x43 | 0x43 | 相同，继承 |
| 0x44 | 0xF220 | 0x44 | 0x44 | 相同，继承 |
| 0x45 | 0xF228 | 0x45 | 0x45 | 相同，继承 |
| 0x46 | 0xF230 | 0x46 | 0x46 | 相同，继承 |
| 0x47 | 0xF238 | 0x47 | 0x47 | 相同，继承 |
| 0x48 | 0xF240 | 0x48 | 0x48 | 相同，继承 |
| 0x49 | 0xF248 | 0x49 | 0x49 | 相同，继承 |
| 0x4A | 0xF250 | 0x4A | 0x4A | 相同，继承 |
| 0x4B | 0xF258 | 0x4B | 0x4B | 相同，继承 |
| 0x4C | 0xF260 | 0x4C | 0x4C | 相同，继承 |
| 0x4D..0x4F | 0xF268..0xF278 | 0 | 0 | 相同，无值 |
| 0x50 | 0xF280 | 0x50 | 0x50 | 相同，继承 |
| 0x51 | 0xF288 | 0x51 | 0x51 | 相同，继承 |
| **0x52** | **0xF290** | **0** | **0x52** | **本轮新证据：NULL 分支执行** |
| 0x53 | 0xF298 | 0 | 0 | 未触发（非 NULL 分支未执行） |
| 0x54 | 0xF2A0 | 0 | 0 | 未触发（函数表调用未到达） |
| 0x55 | 0xF2A8 | 0 | 0 | 无值 |

- 0x41..0x4C、0x50、0x51 在基线中已存在且值与槽号一致，因此**不构成本轮新证据**，
  只能证明页面结构和 exp-15 的继承状态。
- 唯一的本轮新增槽位是 0x52。它在基线中为 0、在候选页中为 0x52，因此不可能是基线残留。
- 候选页中不再含 `pthread kernel extension not loaded` 字样（计数 0）；基线含 5 处。

## 4. 0x10008 与 kernel.macho sha256 的字节序关系

- kernel.macho sha256 前 8 字节（原始顺序）：`f6 37 1b eb 0c e9 74 f5`。
- 候选页 0x10008..0x1000F 原始字节：`f6 37 1b eb 0c e9 74 f5`。
  即**原始字节序列与 sha256 前 8 字节完全相同**。
- 按小端 u64 读取：候选页值 = `0xf574e90ceb1b37f6`，即 sha256 前 8 字节的**字节反转后**的十六进制读法。
- 基线 0x10008 原始字节为 `bc c2 7c 26 4d c3 7e a6`（小端 u64 `0xa67ec34d267cc2bc`），与新内核不符，符合“基线来自旧页”的预期。

结论：RESULT.md 写“byte-reversed first eight bytes”的表述**有歧义**。若以“小端 u64 的十六进制”为准，
该说法成立；若以原始字节为准，则候选页字节与 sha256 前缀顺序一致。两种读法指向同一身份，
页面确属本内核（另见 §5 的 UUID 佐证）。属于措辞问题，不影响结论。

## 5. 符号与 UUID 佐证

- kernel.macho LC_UUID = `28B34972-562B-3686-A573-BEEB093DAF2D`。
- 候选页 `Kernel UUID: 28B34972-562B-3686-A573-BEEB093DAF2D`，一致。
- 基线页 `Kernel UUID: C97C2647-6579-38CD-864F-3E91D608A29C`（旧内核）。

## 6. 反汇编与符号化（llvm-nm / llvm-objdump，Xcode 工具链）

符号表：`_pthread_init`=0xfffffff00750cb88，`_tcp_init`=0xfffffff00747768c，
`_domaininit`=0xfffffff00758cec8，`_in_dinit`=0xfffffff007451e50，`_init_domain`=0xfffffff00758bf94，
`_net_init_proto`=0xfffffff00758c6f4，`_bsd_init`=0xfffffff0075129c8，`_aes_encrypt_key128`=0xfffffff00760e29c（下一符号 `_aes_decrypt_key128`@0xfffffff00760e31c），`_g_crypto_funcs`=0xfffffff0077a8a50。

**pc = 0xfffffff00760e2c0 = `_aes_encrypt_key128+0x24`**，反汇编该处：
```
fffffff00760e2b4: adrp x8, 0xfffffff0077a8000
fffffff00760e2bc: ldr  x8, [x8, #2640]      ; 0xfffffff0077a8a50 = _g_crypto_funcs
fffffff00760e2c0: ldr  x20, [x8, #120]      ; <- pc（故障指令）
```
- 故障指令确为 `ldr x20,[x8,#120]`；x8 来自 `_g_crypto_funcs`。
- 候选页 panic 文本：`x8: 0x0000000000000000`、`far: 0x78`，与 x8=0 时的 `[x8,#120]` 访问一致（0+120=0x78）。
- `esr: 0x96000005`：EC=0x25（同 EL 数据中止），DFSC=0x05（一级转换错误）。与 RESULT.md 的描述一致。

**_tcp_init+0x118 调用 _aes_encrypt_key128**：
```
fffffff0074777a4: bl 0xfffffff00760e29c <_aes_encrypt_key128>
fffffff0074777a8: adrp x8, ...                          ; 返回地址 lr = _tcp_init+0x11c
```
注意：调用指令位于 `_tcp_init+0x118`、返回地址为 `+0x11c`，**不是**任务单写的 `+0x114`。
差一条指令，已以反汇编为准。

回溯链（每个 lr 前一条指令已核对）：
- lr `0xfffffff0074777a8` = `_tcp_init+0x11c`：前一条为 `bl _aes_encrypt_key128`（直接调用，名称由直接调用目标确认，而非仅靠邻近符号）。
- lr `0xfffffff00758c748` = `_net_init_proto+0x54`：前一条为 `blr x9`（间接调用，目标 `_tcp_init` 不能由直接调用证明）。
- lr `0xfffffff007451f88` = `_in_dinit+0x138`：前一条为 `bl _net_init_proto`。
- lr `0xfffffff00758bfec` = `_init_domain+0x58`：前一条为 `blr x8`（间接调用）。
- lr `0xfffffff00758d1c4` = `_domaininit+0x2fc`：前一条为 `bl _init_domain`。
- lr `0xfffffff007513564` = `_bsd_init+0xb9c`：前一条为 `bl _domaininit`（0x7513560）。

间接调用（`blr`）处的函数名只能由“调用上下文 + 符号邻近”推断；但 pc 处的名称由直接 `bl` 目标确认，较为牢固。

**pthread_init 反汇编（补丁形态）**，与补丁源码一致：
```
+0x20 fffffff00750cba8: cbz x9, +0x60         ; NULL 分支跳转到 0xfffffff00750cbe8
+0x58 ... cbz x8 ...; mov w9,#62096 (=0xF290); mov w10,#82 (=0x52); str x10,[x8,x9]; dsb sy   ; NULL 分支写 0x52
非 NULL 分支: mov w9,#62104 (=0xF298); mov w11,#83 (=0x53); str x11,[x8,x9]    ; 0x53 偏移确为 0xF298
              ...                       mov w9,#62112 (=0xF2A0); mov w10,#84 (=0x54)
```
- NULL 分支跳转目标确为 `_pthread_init+0x60`，该处写入的是 0x52，偏移 0xF290。
- 非 NULL 分支的 0x53 存储偏移确为 0xF298（62104），0x54 为 0xF2A0（62112）。

**bsd_init 调用顺序**：`bl _pthread_init` 位于 0xfffffff00751353c，早于 `bl _domaininit`（0xfffffff007513560）。
因此 bsd_init 能走到 domaininit 说明 pthread_init 已正常返回（NULL 分支路径）。

## 7. 时间线与绑定顺序

来自 `git log`（HEAD 当前为 924b068，构建头 2f50e3c 是其祖先）：
- `2f50e3c` 2026-12-07T04:15:21+08:00：构建头（marker 本地定义）。
- `d333a56` 2026-12-07T04:42:03+08:00：Production binding 与 gate 打开（填入 run id 与哈希）。
- device-lock.txt：started `2026-12-06T20:42:13Z`（= 04:42:13+08:00），ended `20:43:44Z`（= 04:43:44+08:00）。
- 基线页 mtime 04:42:18，候选页 mtime 04:43:11（+08:00）。
- `8355db8` 2026-12-07T04:43:55+08:00：记录 exp-16 结果。

判定：绑定提交（04:42:03）早于设备锁开始（04:42:13）及页面文件写入。绑定先于运行。
`d333a56` 对 run-plan 的改动仅限于 Status 与 Production binding 段落（build→d333a56 的 diff 已核对），
d333a56→HEAD 无改动。patches/xnu/native-y35a-pthread-kpi-probe-v1.patch 自 2f50e3c 起未变（sha 均为 5f56789f…）。

**注意**：文件 mtime 反映的是本机写入时间，不是设备上的时间戳，只能作为辅助证据。

## 8. PASS 条件逐条核对

| # | 条件 | 结果 |
|---|---|---|
| P1 | 两页哈希与 SHA256SUMS 一致，大小 69,632 | 满足 |
| P2 | 基线为允许值之一 | 满足（a6bf…，与 exp-15 候选页一致） |
| P3 | 0xF290 == 0x52，且基线为 0 | 满足 |
| P4 | 0xF298、0xF2A0 为空 | 满足 |
| P5 | 0x41..0x4C、0x50、0x51 与槽号一致 | 满足，但为继承值，不计入本轮证据 |
| P6 | 0x10008 与 kernel sha256 前缀一致 | 满足（原始字节一致） |
| P7 | 页面 UUID 与 kernel LC_UUID 一致 | 满足 |
| P8 | 候选页不含 `pthread kernel extension not loaded` | 满足（计数 0） |
| P9 | 绑定早于运行 | 满足（d333a56 04:42:03 < 锁 04:42:13） |
| P10 | pc 符号化与补丁形态 | 满足（见 §6） |

H1 未被证伪：0x52 落地；0x53/0x54 为空；无落地值偏离槽号。

## Caveats（须随结论一并记录）

1. **原始 .bin 未入库**：`.gitignore` 第 66 行 `/evidence/**/*.bin` 使 baseline-page.bin 与 candidate-page.bin 不被 git 跟踪。仓库内只能核对 SHA256SUMS 与 RESULT.md，原始页面仅存于本机。复现依赖本地文件。
2. **缺少 exp-16 设备会话 transcript**：exp-15 保存了 transcript.txt 与 candidate-read.txt，exp-16 的 captures 目录只有 SHA256SUMS 与 device-lock.txt。“单次 boot、无第二次 boot”的断言无法从仓库内的 transcript 独立核对。
3. **panic 日志时间戳与设备锁窗口不符**：候选页 Boot/Calendar 为 `0x6b1472e2` = `2026-12-05T20:24:02Z`；基线页 Boot 为 `2026-12-05T19:38:49Z`。设备锁窗口为 `2026-12-06T20:42:13Z`–`20:43:44Z`，相差约 24 小时。两个 Boot 时间的差（约 45 分钟）与 exp-15/exp-16 实际间隔大致相当，符合 RTC 整体偏移约 24 小时的解释，但这是推测，不能证明。因此 panic 日志时间不能用来佐证运行窗口。
4. **无 nonce**：RUN-PLAN 已声明无 nonce。本轮 0x52 能确认是本轮写入，是因为基线中为 0；但继承槽位（0x41..0x4C、0x50、0x51）无法区分是否来自旧数据，不得作为本轮证据。
5. **候选页读取方式**：RESULT.md 说明 re-enumeration 后原句柄返回 `Access denied`，因此等待看门狗复位后由新进程读取。候选页的读取者与基线页的读取者不同进程，属于 exp-15 同款流程，但 reset 后的读取无法与设备侧日志交叉验证。
6. **措辞：字节序**：RESULT.md 的“byte-reversed”说法仅在小端 u64 的十六进制读法下成立；原始字节与 sha256 前缀一致（见 §4）。建议修正措辞。
7. **措辞：调用偏移**：任务单写 `_tcp_init+0x114`，实际 `bl _aes_encrypt_key128` 位于 `+0x118`，返回地址 `+0x11c`。以反汇编为准。
8. **间接调用的函数名**：`_init_domain`（blr x8）与 `_net_init_proto`（blr x9）的调用目标由间接调用决定，只能推断；pc 所在的 `_aes_encrypt_key128` 则由直接 bl 确认。
9. **_g_crypto_funcs 静态内容未可靠读取**：`objdump -s` 输出的地址区间与目标地址不符，本裁决未据此断言静态值。x8=0 的依据是 panic 页面的寄存器转储，而非静态内容。
10. **RESULT.md 的过度表述**：“pthread function table really is NULL in this build” 由 0x52 落地直接支持，可接受；“moves on to domaininit/tcp_init”由回溯与 bsd_init 调用顺序支持，可接受。但“stability / launchd / SpringBoard / touch”均未被本次证据覆盖，RESULT.md 已正确声明为 Not proven。

## 不在本裁决范围

- 未验证 exp-15 的 RESULT 与其 VERDICT（仅核对了其候选页哈希与基线的一致性）。
- 未验证 aes_encrypt_key128 崩溃的根因（需要后续实验）。
- 未对设备做任何操作。

