# Y35A-EXP-20261207-17 独立裁决

## 结论

**PASS-WITH-CAVEATS**：产物绑定、NULL 分支标记和未检出原 panic 文本满足本轮操作性通过条件，但没有证据确认 `tcp_init()` 已返回或已进入更后一个子系统；RESULT.md 的“0x0..0x1000 全零”陈述不成立。

裁决员未参与计划、镜像或捕获数据的产出。本裁决基于本机只读复算和真实二进制反汇编，不执行设备命令，不补做 boot。

## 独立复核的数据

- **已复算**：读取本轮 RUN-PLAN、RESULT.md、run-log.txt、SHA256SUMS 和 exp-16 RESULT.md。日志记载一次 `download` 和一次 `boot`，两者均为 `OKAY`；这只是对留存日志的核对，不是独立现场见证。
- **已复算**：两个捕获文件均为 69,632 字节。`shasum -a 256` 与 `shasum -a 256 -c SHA256SUMS` 的结果均吻合 SHA256SUMS 和 RESULT.md：
  - baseline-page.bin：`4fc565d3201e7901fdc8e9e267b021e17e79711e98576131c8dc6c82e9a0d28a`。
  - candidate-page.bin：`357951fb3e0a53bfc26d074ccd275bf58028b4b536fb1ff3ab6d77955ac3e174`。
- **已复算**：本轮 baseline 与 exp-16 的 candidate-page.bin 逐字节相同，符合预设允许基线。
- **已复算**：Python `struct.unpack_from('<Q', page, 0xF000 + 8 * slot)` 得到以下小端 u64。旧标记保持不是其在本次 boot 被重新执行的独立证明。

| slot | offset | baseline | candidate |
| --- | --- | --- | --- |
| 0x41 | 0xF208 | 0x41 | 0x41 |
| 0x42 | 0xF210 | 0x42 | 0x42 |
| 0x43 | 0xF218 | 0x43 | 0x43 |
| 0x44 | 0xF220 | 0x44 | 0x44 |
| 0x45 | 0xF228 | 0x45 | 0x45 |
| 0x46 | 0xF230 | 0x46 | 0x46 |
| 0x47 | 0xF238 | 0x47 | 0x47 |
| 0x48 | 0xF240 | 0x48 | 0x48 |
| 0x49 | 0xF248 | 0x49 | 0x49 |
| 0x4A | 0xF250 | 0x4A | 0x4A |
| 0x4B | 0xF258 | 0x4B | 0x4B |
| 0x4C | 0xF260 | 0x4C | 0x4C |
| 0x50 | 0xF280 | 0x50 | 0x50 |
| 0x51 | 0xF288 | 0x51 | 0x51 |
| 0x52 | 0xF290 | 0x52 | 0x52 |
| 0x53 | 0xF298 | 0 | 0 |
| 0x54 | 0xF2A0 | 0 | 0 |
| 0x55 | 0xF2A8 | 0 | 0x55 |
| 0x56 | 0xF2B0 | 0 | 0 |
| 0x57 | 0xF2B8 | 0 | 0 |

- **已复算**：`0x10008` 的原始八字节从 `f6371beb0ce974f5` 变为 `81e002478bdd3f7b`；对应小端 u64 分别为 `0xf574e90ceb1b37f6` 和 `0x7b3fdd8b4702e081`。候选原始字节与本轮 kernel.macho SHA-256 的前八字节一致。RESULT.md 该行展示的是字节序列，不应当作同值的小端整数。
- **已复算**：候选区间 `[0x0, 0x1000)` 没有 `panic(`、`Kernel data abort` 或 `0xfffffff00760e2c0` 文本；exp-16 同一区间包含这些文本，起始偏移分别为 116、156、1025。
- **已复算**：候选上述区间不是全零，共有 23 个非零字节，均位于 `[0x100, 0x118)`，`0x100` 起存在 ASCII `Y35ACIN2`。故只能确认“未检出 panic 文本”，不能复述“整页全零”，也不能据此断言整次 boot 从未 panic。
- **已复算**：`/Volumes/Mobile/UniXNU-build/artifacts/47703332975/ramboot/boot3.img` 为 56,094,720 字节，SHA-256 为 `7852b07960758df0326f548761567c33d5e7d0302fb68ae03f666a286a4ea852`，与指定值、计划、结果、日志完全一致。
- **已复算**：同包 kernel.macho 为 12,859,592 字节，SHA-256 为 `81e002478bdd3f7b0b78d7edff6f412c6e5e77ddea0e58f0da258acf75254cd8`，吻合计划及结果。`nm -n`、`otool -v -s __TEXT_EXEC __text -p _tcp_init` 和 `xcrun llvm-objdump` 对此确切文件的独立检查相互一致：

```text
_tcp_init = 0xfffffff00747768c
_g_crypto_funcs = 0xfffffff0077a8a50
0xfffffff007477798  adrp x8, 0xfffffff0077a8000
0xfffffff0074777a0  ldr  x9, [x8, #0xa50]
0xfffffff0074777b0  cbz  x9, 0xfffffff0074777f4
0xfffffff0074777d4  bl   0xfffffff00760e2fc <_aes_encrypt_key128>
0xfffffff0074777f4  cbz  x8, 0xfffffff007477808
0xfffffff0074777f8  mov  w9, #0xf2a8
0xfffffff0074777fc  mov  w10, #0x55
0xfffffff007477800  str  x10, [x8, x9]
0xfffffff007477804  dsb  sy
```

  `0xfffffff0077a8000 + 0xa50` 精确对应 `_g_crypto_funcs`。NULL 分支越过 AES 调用并写入 slot 0x55，随后汇合到 `_tcp_init+0x17c`；非 NULL 路径则写入 0x56、调用 AES，返回后写入 0x57。实际新标记与该分支语义吻合。
- **未复核**：远端 CI 状态、artifact 归档摘要、23 补丁的完整构建谱系、补丁单变量不变性及 boot3.img 内嵌内核与旁置 kernel.macho 的逐字节同一性。本次绑定核对覆盖本地镜像哈希、旁置内核哈希与捕获前缀，不代替完整供应链审计。
- **未复核**：现场确实只启动一次、无持久写、复位确为 APCS 看门狗及约 35 秒的独立计时。留存日志与结果如此记载，但日志没有 boot 期间的完整观测链。

## H1 判定

H1 的弱命题得到支持：本轮候选相对于基线新增 `0x55`，同时 `0x56/0x57` 为空，精确二进制确有 `_g_crypto_funcs` NULL 守卫；捕获中不再见上一轮 AES data abort 文本。因此“NULL 情况跳过本次 TFO AES 密钥调度”有相互吻合的静态与捕获证据，且没有触发计划列出的 H1 证伪条件。

H1 的原文还要求“通过 tcp_init，达到至少一个更后的标记或更后的 panic，跨过至少一个子系统”。本轮没有这样的后续标记或 panic；`0x55` 位于 `_tcp_init` 内部，写入它不证明 `_tcp_init` 返回。计划的操作性通过条件允许无 panic 文本而等待复位，因此判本轮 PASS-WITH-CAVEATS，而不是把强 H1 或“阻塞点已推进至后一个子系统”判成已证实。RESULT.md 对 H1 和后续停点的措辞应按此收窄。

## 局限

- 单次 boot，不具备重复性统计；一次 boot 的过程只见日志记载。
- 无 nonce；内核前缀与新 slot 降低旧页混淆风险，但不能提供逐次启动唯一绑定。
- 无 boot 期间 USB 枚举记录；不能判断是否进入用户态、launchd 或任何 iOS 可见阶段。
- 页面在所报告的看门狗复位后读取；不能排除复位链改写、清空或保存了部分状态。无 panic 文本不等于无 panic，也不足以确定复位原因。

## 下一步最小建议

在下一份单变量计划中，只增加 `_tcp_init` 返回后的独立标记；预先绑定其槽位、镜像和内核哈希，并保存带时间戳的 boot 期间 USB 枚举观测。该标记才可直接检验强 H1 的“通过 tcp_init”。另将 RESULT.md 的“全零”更正为“无 panic 文本，但有 Y35ACIN2 等非零元数据”。本裁决未执行这些后续操作。
