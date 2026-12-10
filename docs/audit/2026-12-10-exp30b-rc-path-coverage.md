# 解码器 rc 四层路径覆盖清点（只读）

审计对象：`/Users/lingion_k/unixnu-ci-package-worktree/scripts/y35a/decode_y35a_page.py`
（工作树未提交版，sha256 `68802ea51f00300484cf2681e90b62430c21d7a030a082b89ab4a957a83d96ec`）
门禁对照：`/tmp/exp30b-helper/test_y35a_exp30b_gates.py`（32 组，实跑全绿）
夹具对照：`/tmp/exp30b-helper/probe-pages/`（69 页：rc0 53、rc1 4、rc2 2、rc3 10）
性质：只读审计，零实现改动，零仓库写入。所有"实测"列均为本次真实运行结果。

## 0. 口径

rc 四层按进程退出码分：rc1 结构拒判、rc2 保留槽、rc3 自洽/齐全性失败、rc0 判据成立。
四层在 `main()` 内的实际判定次序为：validate_page 结构门（rc1）→ 契约表定位 → 保留槽检查
（rc2，两处）→ exp30b 归并（rc3）→ 判据 token（rc0）。层间胜负由代码位置决定，属链序约定，
除第 7 节 N3 外无成文条款。每层列出：返回点行号、覆盖锚点（矩阵页或门禁用例）、
可达但当前无覆盖的形态。

## 1. rc1 结构层（退出码 1）

| 返回点 | 条件 | 覆盖锚点 | 备注 |
|---|---|---|---|
| `:439` | 页长 == 69632 以外的值 | 页 46 + `test_truncated_page` | 覆盖 |
| `:441` | 尾 magic `Y35ATL06` 或 `0x10000` magic `Y35AXNU2` 损坏 | 页 47、48 + `test_tail_magic`、`test_xnu_magic` | 覆盖 |
| `:444` | `0x100` magic 损坏且 KNUF 豁免条件落空 | 无矩阵页，无门禁用例 | 见 N1 |
| `:447` | 候选页前缀与 `--expect-kernel-prefix` 不等 | 页 49（按契约前缀调用时）+ `test_unmapped_prefix` | 覆盖 |
| `:500` | 期望前缀非 16 位十六进制 | 无 | CLI 入参校验，低风险 |
| `:476` | `--reserved-slots` 含 0x00..0xFF 外的值 | 无 | 实测 `SystemExit`，退出码 1 |
| `:606` | 前缀属 `PAGE_CONTRACTS` 与 `LEGACY_REGRESSION_PREFIXES` 之外的第三类 | `test_unmapped_prefix`、`test_unmapped_prefix_missing_slot_is_rc1` | 覆盖 |
| argparse | 缺 `--expect-kernel-prefix` | README 已记 | 实测 `SystemExit(2)`，与 rc2 撞码 |

rc1 全部为 `SystemExit`，输出只有 stderr 一行，stdout 的 `status:` 行缺失。调用方按
"最后一条 status 行"解析时，rc1 页读到的是空串（实测 C2、L2、L3 三例）。

## 2. rc2 保留槽层（退出码 2）

| 返回点 | 条件 | 覆盖锚点 | 备注 |
|---|---|---|---|
| `:588` | exp30b 模式下保留槽（0xC0）非零 | 页 40 | 覆盖 |
| `:626` | 旧代模式下保留槽（`DEFAULT_RESERVED` = 0x83/84/85/87/BC/BD/BE/BF）非零 | 页 41（前缀 eb1c6a3fe29ec73c） | 覆盖 |

保留槽集合来源三选一（`:514-515`）：显式 `--reserved-slots`、契约表 `contract[1]`、`DEFAULT_RESERVED`。
缺口见 N4、N5。

## 3. rc3 自洽/齐全性层（退出码 3）

`adjudicate_exp30b` 的失败归并点在 `:291`（fails 非空）与 `:297`（短 boot 分类保留原 token）；
`main` 侧在 `:593`（exp30b）与 `:629`（旧代 missing_instr）落到 rc3。

| 失败追加点 | 判据 | 覆盖锚点 |
|---|---|---|
| `:237` | 0x88==0 而 0x4D>=1 | 无矩阵页（短 boot 分支与双零路径先拦） |
| `:245` | 0x69/0x6A 双零且非合法短 boot | 页 42、55、56、63 |
| `:255` | 0x6A 单零而窗已过 2 s | 页 56 |
| `:259` | 0x4D=0 | 页 45 |
| `:261` | 0xC3=0 而 0x88 非零 | 页 61 |
| `:263` | 0xC4=0 而 0x69 非零 | 页 62 |
| `:265` | 三桶全零而 0x6B 非零 | 页 44 |
| `:271` | 必备槽独立置零（8 槽） | 页 43 + `test_required_slots_zero_individually`（6 槽） |
| `:273` | 0x86=0 | 无矩阵页（门禁用例经基座间接） |
| `:275` / `:277` | 0x4E/0x4F 越界 | 页 35 |
| `:279` | 0x69 < 0xC4−1 | 页 51 |
| `:281` | 0x69 > 0x86 | 页 63 |
| `:283` | 0x6A < 0x69 | 门禁 `test_counter_regression_flagged` |
| `:289` | 0x6A > 0x86（条款 A） | 页 77（rev611 目录）+ 门禁用例，等号反误杀见页 79 |

`_exp30b_c5` 内另有四个 rc3 出口（经 `:291` 归并后由 token 体现）：`:407`（0x4E<W）、
`:426`（锚偏离）、`:428`（0.1<ps<0.8）、`:429`（UNLISTED）。锚点分别为页 35、21/22、15/16、若干。

## 4. rc0 判据层（退出码 0）

| 返回点 | 条件 | 覆盖锚点 |
|---|---|---|
| `:596` | exp30b 模式、保留槽干净、fails 为空 | 页 1..39、50..73 共 53 页 |
| `:630` | 旧代模式、missing_instr 为空 | 无矩阵页 | 见 N2 |

token 侧 16 个封板标签（`EXP30B_BRANCH_TOKENS`）逐一有矩阵页锚定，唯一未由页直接命中的是
`RESERVED_SLOT_VIOLATION`（由 rc2 页的 status 行承载）。

## 5. 层间顺序（当前行为，实测）

1. rc1 先于一切：结构门在契约定位之前，前缀属第三类时直接 rc1（`:606`）。
2. rc2 先于 rc3，两处都是（`:586` 在 `:589` 之前，`:624` 在 `:627` 之前）。
   实测：0xC0=1 且 0x4D=0 的页 → rc2 / `RESERVED_SLOT_VIOLATION`（判据失败被覆盖）。
   同一页去掉 0xC0 → rc3。
3. rc3 先于 rc0：fails 非空即 rc3，token 一律 `INCONCLUSIVE`，`branch` 行仍打印但随后被 rc3 覆盖。
4. exp30b 段的 adjudication 输出（branch 行与 C6/C7 辅助行）在 rc2 判定之前已全部打印，
   含 rc2 页也带完整判据输出。属输出噪声，对 rc 无影响。

## 6. 四项重点扫描

### 6.1 层间顺序洞
- rc1 与 rc2：结构损坏页即使保留槽非零也只报 rc1，二者互斥，无洞。
- rc2 与 rc3：rc2 优先（实测），与"保留槽优先于判据"的直觉一致，但设计正文未写该优先级。
- rc3 与 rc0：fails 归并在 token 之前，无洞。
- 唯一次序洞在 `:598` 之后：旧代模式 rc0 路径先于 exp30b 归并，见 N3。

### 6.2 默认 fallthrough
- exp30b 段三条出口覆盖全部组合（rc2 / rc3 / rc0），无隐式落穿。
- 旧代段 `:630` 是兜底 return 0：任何未命中前三类的页都落 rc0，包括 `missing_instr` 为空而
  `path_not_reached` 非空的页（实测 H2、H3 两例均 rc0）。

### 6.3 守卫边界
- `c4 - 1` 与 `c3 - 1` 的下溢：0xC4=0 由 `:263` 先行判失败，0xC3=0 由 `:261` 先行判失败，
  减法点在两者之后，下溢形态不可达（页 62、61 实证落在 rc3 而非 Python 异常）。
- `snap69 != 0` 守卫：0x69=0 且 0x6A>0 的页在两秒窗判据上按退化处理，页 55 实证 token
  落在短 boot 以外的路径。
- `snap6a != 0` 守卫：条款 A 对 0x6A=0 平凡成立，双零短窗页不因条款 A 转 rc3（页 25、79 实证）。
- `gicv2` 守卫：0x61 的豁免随 0xA2 变化，实测 0xA2=0 → rc3，0xA2=1 → rc0。
- `0x63` 的豁免与 boot-arg 无关：实测 0x63=0 恒为 `path_not_reached` → rc0。见 N6。

### 6.4 跨页代行为不变性
- 旧代三键（eb1c/7877）与 legacy 白名单页走 `:598`..`:630`，与 exp30b 段完全分叉，
  条款 A（`:289`）与 C1..C7 判据对它们零影响：实测 64 页 exp30b 与 5 页旧代/legacy 的
  rs 结果与改动前一致，69 页逐页比对 token/fails 差异 0。
- 跨页代唯一共享量是 `reserved` 选择与 `validate_page`；条款 A 所在块在 `adjudicate_exp30b`
  内，旧代路径不进入该函数。

## 7. 可达但当前无覆盖的形态（逐条附构造与实测）

构造统一以 `probe-pages/01-complete-c1.bin`（S=50016）为基座，槽位偏移 `0xF000+8*s`。

### N1 `0x100` magic 的 KNUF 豁免（rc1 → rc0 绕过）
构造：`data[0:4] = "KNUF"`、`data[0x100:0x108] = "XXXXXXXX"`、`data[0x740:0x746] = "panic("`。
实测：rc0 / `C1`。把 `panic(` 去掉后同页 rc1（`0x100 magic mismatch without valid KNUF paniclog`）。
豁免判据只有"前四字节等于 KNUF"与"前 0x4000 内含 panic( 子串"两条字符串条件，
不含 paniclog 头部结构校验（长度、校验和、链式指针）。后果：0x100 头损坏的页只要正文出现
这两个字样即可通过结构门并进入判据，得 rc0 归因。矩阵 69 页无一页落在该分支。

### N2 旧代 rc0 路径（`:630`）零覆盖
构造：任一 `PAGE_CONTRACTS` 旧代前缀页，`EXP30_INSTRUMENTATION_SLOTS` 七槽全非零，
`DEFAULT_RESERVED` 八槽全零，0xA2=1。
实测：rc0，且 stdout 无任何 `status:` 行（旧代 rc0 不打印 token）。
后果：旧代全绿页与"判据全过"页在输出契约上不可区分，按 status 行驱动的调用方读到空串。

### N3 契约表身份比较（`is` 而非 `==`）
`:513` 用 `contract[0] is EXP30B_INSTRUMENTATION_SLOTS` 判定 exp30b 模式。
构造：进程内把 `PAGE_CONTRACTS[EXP30B_KERNEL_PREFIX]` 换成内容相等、对象相异的新元组
（`tuple(list(EXP30B_INSTRUMENTATION_SLOTS))`），候选页保持 0x4D=0。
实测：rc3 → rc0，且 `exp30b adjudication` 整段消失、无 status 行。
后果：任何在运行期重建该表的改动（配置外置、按版本拼装、单元测试替换）都会静默降级为
旧代路径，判据整体失效而退出码仍是 0。矩阵与门禁均无一条用例锁这个身份关系。

### N4 `--reserved-slots` 传空串（rc2 被整段关闭）
构造：`0xC0=1` 的 exp30b 页，命令行加 `--reserved-slots ""`。
实测：rc0 / `C1`（保留槽检查未执行）。传 `--reserved-slots 0xC0` 时同页 rc2。
根因：`:470-471` 对空白输入返回空元组，`:514` 视其为"显式给出"，于是保留集合为空。
后果：金丝雀置零的保证只在本参数缺省时成立，显式传空即整段失效。

### N5 旧代前缀下落 rc0 的金丝雀
构造：旧代前缀页（b255bce64ed01fef），`0xC0=7`。
实测：rc0（`DEFAULT_RESERVED` 不含 0xC0）。属设计既定（0xC0 属 exp30b 契约），
登记为口径项：0xC0 的检查强度随前缀变化，跨页代比对时该槽的语义不一致。

### N6 `0x63` 条件槽豁免与 boot-arg 脱钩
构造：旧代前缀页，`0x63=0`，其余七槽齐。
实测：rc0（`path_not_reached` 分支，输出 `gGicV2=...`）。
`:614` 的表达式 `s != 0x61 or gicv2` 对 0x63 恒真，因此自旋锁 SGI 路径"已证明走不到"的结论
在页内无 boot-arg 证据支撑。若实际 boot 带 `armcpu-self-ipi=1` 而 0x63 仍为零，属真仪器缺失，
当前解码器一律按"路径未达"放行为 rc0。

### N7 rc2 与 rc3 同时成立时的优先级无条款
构造：`0xC0=1` 且 `0x4D=0`。
实测：rc2。行为一致且可接受，但设计 §5.1 与 §5.2 都只写各自层，未写"保留槽优先于齐全性"。
搬库后若有人把两处 if 换序，门禁 32 组里没有一条会转红（页 40 只带金丝雀，页 42 只带缺槽）。

### N8 基线页只做结构校验（`require_prefix=False`）
构造：候选页正常、基线页尾 magic 损坏。
实测：rc1（结构门对基线同样生效）。反向：基线页前缀与期望不同，实测 rc0（前缀对基线豁免）。
属设计内行为，登记为口径项：基线页的 identity 行会打印一个与期望前缀不同的值，读者易误判。

### N9 `0x86=0` 与三槽交叉核对（`:273`）
构造：`0x86=0`、`0x69=5000`（快照非零而全程计数为零）。
实测：rc3，fails 三条并出——`:273`（`0x86=0:无 tick 流,交叉核对失败`）、`:281`（0x69>0x86）、
`:289`（0x6A>0x86，条款 A 连带命中）。该形态在矩阵 69 页里没有对应页，门禁也无直接用例；
行本身可达且行为正确，属覆盖缺口而非判据缺口。附带观察：`0x69=0` 且 `0x6A=5000`
（单零豁免形状）实测 rc0 / `INCONCLUSIVE-UNLISTED`，无 fails，与"单零豁免"条款一致。

### N10 rc1 页与 rc2/rc3 页的 stdout 契约不一致
实测：rc1 页无 `status:` 行；旧代 rc0 页亦无；exp30b rc0/rc2/rc3 页有。
矩阵 expected.tsv 用 primary 列空串规避，属文档层补丁，非实现一致性。

## 8. 建议（分级，均属口径补强；本轮零实现改动）

1. 高：N3 身份比较改为内容比较，或加一条门禁用例锁住 `PAGE_CONTRACTS` 与常量同一对象。
2. 高：N4 空串显式值按"未给出"处理，或把空白输入判为 `SystemExit`。
3. 中：N1 的 KNUF 豁免补 paniclog 头部结构校验（至少校验长度字段与 KNUF 段边界）。
4. 中：N6 把 `0x63` 豁免与 0xA2/自旋锁 boot-arg 槽绑定，或在设计 §5 明写"页内无证据亦放行"。
5. 低：N7 在设计 §5.1 补一句"保留槽判定先于齐全性判定（rc2 覆盖 rc3）"。
6. 低：N10 在 §5 显式写明"rc1 与旧代 rc0 页无 status 行，调用方以退出码为准"。
7. 低：N9 补一页 `0x86=0 / 0x69=5000` 进矩阵，锁 `:273`。

## 9. 复现命令

```
python3 -I /tmp/exp30b-helper/test_y35a_exp30b_gates.py
cd /tmp/exp30b-helper/probe-pages && python3 -I gen_probe_pages.py --check
cd /tmp/exp30b-helper/probe-pages && shasum -a 256 -c SHA256SUMS
```

单页构造与实测入口（本轮全部实测均由此形态发起）：

```
python3 -I <解码器> <页> <页> --expect-kernel-prefix <16hex> [--reserved-slots <槽表>]
```

rc 取退出码；token 取 stdout 最后一条 `status:` 行；fails 明细用
`importlib` 载入解码器后直接调 `adjudicate_exp30b`。