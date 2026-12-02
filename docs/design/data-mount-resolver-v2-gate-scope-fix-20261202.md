# Data resolver v2 gate 范围修正

日期：2026-12-02
对象：修正 [data-mount-resolver-v2-design-20261202.md](file:///Users/lingion_k/unixnu-ci-package-worktree/docs/design/data-mount-resolver-v2-design-20261202.md) §4.1 的 source-gate 负断言范围错误，该错误已由 [data-mount-resolver-v2-design-crosscheck-20261202.md](file:///Users/lingion_k/unixnu-ci-package-worktree/docs/design/data-mount-resolver-v2-design-crosscheck-20261202.md) §4.3 判定为必须修正项。
范围：只新建本文件，不修改任何现有文件；不运行构建/测试/git 写操作。

## 1. 问题重述

原设计 §4.1 要求「对应用后的 `IOKitBSDInit.cpp`」整体不出现四个符号/字符串：`IOUUIDMatching()`、`resourceMatching("boot-uuid-media")`、`getProperty("boot-uuid-media")`、`publishResource("boot-uuid"`。

**依据：** `REF docs/design/data-mount-resolver-v2-design-20261202.md:292-308`（§4.1 原文）。

这是不可执行的全翻译单元零出现断言：stock root resolver 在同一文件中合法使用这些协议。

**依据：**

- `REF iokit/bsddev/IOKitBSDInit.cpp:211-215 494ffe1c29d37ca720c37328feb83069c9641b67`：`IOUUIDMatching()` 定义本身即为 `resourceMatching("boot-uuid-media")`。
- `REF iokit/bsddev/IOKitBSDInit.cpp:468-479 494ffe1c29d37ca720c37328feb83069c9641b67`：stock `/chosen/boot-uuid` 路径 `publishResource("boot-uuid"...)` 并使用 UUID matcher。
- `REF iokit/bsddev/IOKitBSDInit.cpp:550-581 494ffe1c29d37ca720c37328feb83069c9641b67`：stock `rd=uuid` 路径同样 `publishResource("boot-uuid"...)` 并读取 `boot-uuid-media`。
- `REF iokit/bsddev/IOKitBSDInit.cpp:610-639 494ffe1c29d37ca720c37328feb83069c9641b67`：stock root 路径读取 `mediaProperty`（取值 `"boot-uuid-media"`）。
- `REF docs/design/data-mount-resolver-v2-design-crosscheck-20261202.md:81-104`（§4.3）：对该错误的判定与修正方向（限定到 resolver 函数/patch hunk/call graph，不做全文件零计数）。
- `REF docs/sop/LESSONS.md:1422`：独立的全树 `grep boot-uuid-media` 结果（命中 `IOKitBSDInit.cpp:214/479/575`，均为读），可作为 §3.1 基线计数输入之一，但不覆盖 610-639 处经变量 `mediaProperty` 间接引用的第四处用法（见 §3.4 的已知局限）。

本文件只给出修正后的、可执行的扫描边界与断言写法，不改动 `.patch`、verifier、manifest 或 pins；不运行 apply/build/test。

## 2. 修正原则

负断言必须附着在**新增代码的符号边界**上，而不是整个文件：

1. source gate：扫描范围 = v2 patch 新增的 hunk 行范围，再收窄到 `native_y35a_resolve_apfs_volume` 函数体；
2. linked gate：扫描范围 = 该函数对应符号 `_native_y35a_resolve_apfs_volume` 的反汇编窗口（入口至其自身的 return/panic 分支），不是整个 Mach-O。
3. 对 stock root path 原有用法，gate 不再要求"不存在"，而是要求"存在且计数不变"（防止通过误删 stock 代码骗过 gate）。

## 3. Source gate（文本/AST 层）精确写法

### 3.1 扫描边界定义（主方法：patch 新增 hunk + 函数体双重收窄）

Gate 在应用 v2 `.patch` 之后运行，此时 manifest 已经持有该 patch 的 `{order, target_tree, path, sha256}`（现有约定，`REF scripts/ci/verify_r208_fallback_v2_source.py:40-47`）。在此基础上新增一步：

1. 解析 v2 patch 中目标为 `iokit/bsddev/IOKitBSDInit.cpp` 的 unified diff hunk 头 `@@ -a,b +c,d @@`；对每个 hunk，计算其在**应用后新文件**中的新增行区间 `[c, c+d-1]`；所有这类区间的并集记为 `R_hunk`。
   - `R_hunk` 必须恰好覆盖草稿 `#if defined(XNU_Y35A_STORAGE_FALLBACK) && XNU_Y35A_STORAGE_FALLBACK ... #endif` 整块（草稿中对应 `REF docs/design/data-mount-resolver-v2-design-20261202.md:188-273`，含函数签名于 190 行、`return 1;` 于 271 行、`}`/`#endif` 于 272-273 行）。若最终 patch 的 hunk 边界与此块不一致（例如把注释行或 `#endif` 拆到另一个 hunk），`R_hunk` 以 patch 文件的真实 hunk 头为准，不得硬编码本设计草稿的行号。
   - 本仓库当前没有现成的 hunk 行区间解析工具（`NONE-FOUND hunk-line-range parser query scope scripts/ci, scripts/y35a`），需作为本修正的新增实现项，而不是复用现有 verifier。
2. 在 `R_hunk` 内，以正则锚点 `\bnative_y35a_resolve_apfs_volume\s*\(` 定位函数签名所在行，向前扫描到该签名后第一个未被字符串/字符字面量或 `//`、`/* */` 注释包裹的 `{`，记为深度计数起点（depth=1）；随后逐字符扫描，遇到同样不在字符串/注释内的 `{` 则 depth+=1，遇到 `}` 则 depth-=1，depth 归零时的 `}` 即为函数体结束。起止 `{`…`}`（含两端）之间的文本区间记为 `R_fn`（`R_fn ⊆ R_hunk`）。
   - 这是纯文本花括号配对扫描，不依赖 stock 文件已有行号（因为该函数在 stock 源码中不存在，是 patch 新增内容，无法用"stock 行号 ± offset"去定位）。
3. Source-gate 的四项负断言只在 `R_fn` 内执行，不在 `R_hunk \ R_fn`（即 guard 宏、注释、extern 声明等 hunk 内但函数体外的文本）或文件其余部分执行。

### 3.2 禁止符号的匹配方式（调用表达式，分层处理，而非裸字符串）

单纯裸字符串匹配会漏判「字面量被先赋值给局部变量、再以变量调用」的等价写法（stock 610-639 处就是如此：字符串先赋给局部变量 `mediaProperty`，再 `getProperty(mediaProperty)`，不会命中 `getProperty("boot-uuid-media")` 这种带引号的裸字符串匹配）。为了让负断言在 `R_fn` 内同样对这种等价写法生效，采用调用表达式匹配而不是纯字符串匹配，并按 callee 分两层处理——这是对本节初稿的修正：初稿曾对 `getProperty(` 的一切标识符参数一律 fail-closed，但 v2 resolver 自身合法调用 `getProperty(kIOBSDNameKey)`/`getProperty(kIOBSDMajorKey)`/`getProperty(kIOBSDMinorKey)`（`REF docs/design/data-mount-resolver-v2-design-20261202.md:148-149` §2.5 第6条），这些 key 参数也是标识符，一律拒绝会把 v2 自身正确实现判为失败；现按下述分层规则修正。

**第一层 — boot-resource 敏感 callee（`IOUUIDMatching(`、`resourceMatching(`、`publishResource(`）：出现即失败，不检查参数。**

v2 resolver 合同（`REF docs/design/data-mount-resolver-v2-design-20261202.md:19` 及 §2.2-2.5）本身不要求、也不允许 resolver 调用这三个 API——v2 的匹配/发布路径完全由 `serviceMatching("IOMedia")` + `IOPropertyMatch` + `waitForService` 构成，不涉及 resource 协议。因此在 `R_fn` 内只要出现这三个 callee 名的调用点（`identifier (` 形态，忽略参数），即判失败；不需要、也不应该再判断参数是字面量还是变量——不存在"合法的变量参数调用"场景，所以这一层不会误杀 v2 自身代码。

**第二层 — `getProperty(`：按参数种类分级判定**，因为 v2 resolver 自身合法、高频调用 `getProperty`（对 `"UUID"`、`"Whole"`、`"Content"` 字面量，以及 `kIOBSDNameKey`、`kIOBSDMajorKey`、`kIOBSDMinorKey` 宏常量，`REF docs/design/data-mount-resolver-v2-design-20261202.md:139-161` §2.5），不能对标识符参数一律拒绝：

1. 首参数是**字符串字面量**：等于 `"boot-uuid-media"` 判失败；等于其它任意字面量（含 `"UUID"`、`"Whole"`、`"Content"`）判通过。
2. 首参数是**预处理器宏/编译期常量标识符**（该标识符在当前翻译单元的宏定义中可展开为固定字符串值——例如 `IOKitKeys.h` 中 `#define` 为字符串字面量的 `kIOBSDNameKey`、`kIOBSDMajorKey`、`kIOBSDMinorKey`）：对其做宏展开/常量折叠取得字符串值，按规则 1 同样比较（等于 `"boot-uuid-media"` 判失败，否则判通过）。宏展开必须使用与 build 相同的头文件集合（`clang -E` 或等价预处理），不得用 gate 自带的硬编码宏值表，以避免和实际编译的宏定义不一致。
3. 首参数是 **`R_fn` 内声明并赋值的局部变量**（非宏、非外部常量）：先在 `R_fn` 内做单次、无分支的数据流回溯——若该变量只有唯一一次赋值点，赋值内容是字符串字面量或规则 2 定义的可解析宏常量，且从赋值点到本次调用点之间没有重新赋值、没有跨越循环回边或条件分支汇合（单一静态赋值且在同一基本块线性可达），则把该字面量/宏值代入规则 1/2 判定。
   - 若变量存在多处可能赋值、来自函数参数、来自循环/条件汇合后的值，或回溯跨出 `R_fn` 边界（例如来自调用者传入的指针解引用），判定为**无法证明**，按 fail-closed 处理：判失败，并在 verifier 输出中标记该发现为 `needs_manual_review`（不得直接写 `passed`，也不得静默丢弃）。
   - 这一条对应 stock 610-639 的 `mediaProperty` 写法——该变量在函数更早的多个条件分支中有不同赋值，不满足"单一静态赋值"条件，因此若有朝一日类似写法出现在 `R_fn` 内也会被 fail-closed 拒绝，不会被误判通过；但该段 stock 代码本身位于 `R_hunk`/`R_fn` 之外，根本不会被本层规则扫描到（§3.1），此处只是确认同一判定逻辑延伸到 `R_fn` 内部时不存在对称漏洞。
4. 首参数是其它任何无法分类为字面量/宏常量/可证明局部变量的形式：fail-closed，判失败，并标记 `needs_manual_review`。

实现上可用轻量 tokenizer 配合调用点所在翻译单元的宏展开表完成规则 1-2；规则 3 的数据流回溯只需基本的单基本块 def-use 分析，真正的多路径 phi 场景明确不要求解出，直接 fail-closed 即可，不必实现完整数据流分析引擎。若需要更高精度，应改用 `libclang`/`clang -Xclang -ast-dump` 对 `R_fn` 对应函数做 call-expression 与宏展开的 AST 遍历，判定逻辑不变。

### 3.3 Stock 路径保留性计数（防止"删代码骗过 gate"）

仅仅"`R_fn` 内没有这些符号"不足以证明 stock root path 没被误删——如果实现者把 stock 的 211-215/468-479/550-581/610-639 一并删除，§3.1-3.2 的负断言会"通过"，但这是错误的通过。因此必须叠加一条正向断言：

- 在**整份应用后文件减去 `R_hunk`**（即未被 v2 patch 触碰的原有文本）范围内，对四个 callee 符号分别计数一次：`IOUUIDMatching(`、`resourceMatching(`、`getProperty(`、`publishResource(`。
- 将该计数与**同一 stock 源码（commit `494ffe1c29d37ca720c37328feb83069c9641b67`，未应用任何 v2 patch）**上预先计算并写入 manifest 的基线计数逐符号比较，要求相等。
- 基线计数的字面量子集已有外部核验依据：`REF docs/sop/LESSONS.md:1422`（全树 `grep boot-uuid-media` 命中 `IOKitBSDInit.cpp:214/479/575`，三处均为读，对应裸字符串 `"boot-uuid-media"` 的出现次数，可作为 `resourceMatching(`/`getProperty(` 裸字面量调用计数的交叉核验输入）。
- 已知局限：`REF iokit/bsddev/IOKitBSDInit.cpp:610-639`处 stock 对 `mediaProperty` 变量的 `getProperty(mediaProperty)` 调用，用裸字符串 grep 不会计入上述三处命中，需要用 §3.2 的「调用点匹配（忽略参数内容，只认 callee 名）」口径重新统计基线——即该基线计数应统计"callee 名出现次数"而不是"字面量字符串出现次数"，这样 610-639 的 `getProperty(mediaProperty)` 才会被正确计入 `getProperty(` 的基线。本文件不再重新手工计数该基线的精确整数值（需要对 stock 源码逐行核对，属于下一步实现前的验证动作），只规定计数口径与比较方式；若实现者在生成 manifest 时无法确认某个符号的 stock 基线整数值，必须写 `NONE-FOUND <符号> baseline count query scope iokit/bsddev/IOKitBSDInit.cpp at 494ffe1c29d37ca720c37328feb83069c9641b67`，并将该 gate 项标记 `UNVERIFIED`，不得默认通过。

## 4. Linked gate（Mach-O/call-graph 层）精确写法

### 4.1 扫描边界：函数自身的反汇编窗口

沿用 linked-gate 设计已有的方法——"为函数建立反汇编窗口（函数入口至所有 return/panic 分支）"（`REF docs/design/data-mount-linked-gate-20261202.md:96`）。对 `_native_y35a_resolve_apfs_volume`：

- 窗口起点：该符号在 Mach-O symtab 中的入口地址。
- 窗口终点：从入口开始解析基本块控制流图（CFG），直到所有基本块都是 `return`（恢复到 caller）或不可达（dead code 不计入窗口），窗口 = 该符号自身基本块的全集，**不递归展开被调用的子函数体**（例如 `IOService::waitForService`、`OSDynamicCast` 等共享 leaf 函数，stock root path 也会调用它们，不应把它们的内部指令计入本符号窗口）。
- 对 `panic`/非返回尾调用的解析沿用既有规则："沿 call graph 解析到最终 non-return symbol，不能只匹配 `bl _panic`"（`REF docs/design/data-mount-linked-gate-20261202.md:135`）。

### 4.2 窗口内的 xref 负断言

仅在 §4.1 窗口内枚举该符号自身基本块发出的直接 call-target xref 与 `__cstring` 字符串 xref：

- 禁止：窗口内任何 call-target xref 解析到 `_IOUUIDMatching`、`_resourceMatching`、`_publishResource`；
- 禁止：窗口内任何 call-target xref 为 `_getProperty`（或其 vtable thunk）且其参数来源的字符串 xref 解析到 `"boot-uuid-media"`；
- 禁止：窗口内任何字符串 xref 本身解析到 `"boot-uuid"` 或 `"boot-uuid-media"`。
- 上述三条只约束 `_native_y35a_resolve_apfs_volume` 自己发出的 xref；stock root resolver 符号（`IOFindBSDRoot` 及其内部对这些符号/字符串的 xref）不在本窗口内，因此不受影响，不需要、也不应该再对它们做同样的禁止检查。

### 4.3 与既有整字节/整二进制计数的关系

Linked-gate 设计已有的"原始字节计数、`__cstring` section 计数、代码 xref 计数恰好一次"检查（`REF docs/design/data-mount-linked-gate-20261202.md:110-114,151-152`）是针对 **Y35A 自己新增的两个 boot-arg 字面量**（`y35a-data-mount`、`y35a-data-uuid`）的全二进制唯一性检查，这两个字符串在 stock 二进制中本不存在，全二进制计数恰好一次是合理且应保留的检查，不属于本次修正范围。本次修正只影响 §4.2 中列出的、stock resolver 本就合法使用的四个符号/字符串的负断言窗口，两者互不冲突、不应合并成同一条全二进制规则。

## 5. Verifier/manifest 建议字段

为落实 §3-4，verifier 产出的 JSON（沿用现有 `linked_data_mount` 结构惯例，`REF docs/design/data-mount-linked-gate-20261202.md:186`）应新增：

- `source_gate.hunk_line_range`：`R_hunk` 的起止行（应用后文件坐标）；
- `source_gate.function_body_range`：`R_fn` 的起止行（函数体花括号配对结果）；
- `source_gate.forbidden_calls_in_function`：`R_fn` 内按 §3.2 规则匹配到的调用点列表（callee 名、参数种类、行号），空列表为通过；
- `source_gate.stock_preserved_counts`：`{symbol: {baseline, observed_outside_hunk, equal}}`，若任一 `baseline` 为 `NONE-FOUND` 占位，则整项标 `UNVERIFIED`；
- `linked_gate.resolver_symbol_window`：`_native_y35a_resolve_apfs_volume` 的基本块地址范围；
- `linked_gate.forbidden_xrefs_in_window`：§4.2 窗口内命中的禁止 xref 列表，空列表为通过。

任何字段因工具解析失败而缺失，都必须写 `UNVERIFIED`，不得写 `passed`（沿用 `REF docs/design/data-mount-linked-gate-20261202.md:195` 的既有约定）。

## 6. 本文件不覆盖的事项

- 不生成或修改 v2 `.patch`；§3.1 中引用的 hunk 边界待实际 patch 文本生成后才能确定具体行号。
- 不裁决设计 §7 的六项未决问题（含补充文件新增的第 7、8 项），这些仍是 exact-source/build 前的独立 blocker。
- 不对 §3.3 的 stock 基线计数给出具体整数值；该值需要对 commit `494ffe1c29d37ca720c37328feb83069c9641b67` 的 `IOKitBSDInit.cpp` 做逐符号人工或工具核对后写入 manifest。
