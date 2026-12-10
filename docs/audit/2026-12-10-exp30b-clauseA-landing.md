# 条款 A（0x6A<=0x86）落字稿 —— 可直接粘贴级

设计真源：`docs/board/exp30b-observation-design.md` rev6.10（commit 695b11d）
解码器：`scripts/y35a/decode_y35a_page.py`（sha ec9ae978…）

## 1. 设计 §5 第 2 条（现 :102 单行）

**锚点原文（插入位置前的完整句）**：

    0x6A>=0x69(rev6.10:两 write-once 快照均为全 boot 累积计数,后写者必不小于先写者,机械不变量,违反=自洽失败 rc3,禁走「第二秒证据不可用」退化侧);

**在该句后、下一句「0x88==0 而 0x4D>=1…」前插入**：

    0x6A<=0x86(rev6.11:0x6A 唯一写入者=WINDOW 宏,值=y35a_win[0x86] 同拍读;0x86 唯一写入者=TICK 宏,纯自增无清零;TICK 先于 WINDOW 由契约测试锁;快照写入后全程计数只增,嵌套 tick 或捕获时点只使终值超前,无瞬态豁免;前提 cpus=1,与 0x69<=0x86 同族;违反=自洽失败 rc3,文案「0x6A>0x86:第二快照超全程计数,自洽失败」;0x6A==0 的情形由短窗豁免与缺失判定在先处理,本条不改变其语义);

替换后该段次序（不变的部分照抄）：0x4D>=1 → 0xC3 必备 → 0xC4 条件必备 → 0x69>=0xC4−1 → 0x69<=0x86 → 0x6A>=0x69 → **0x6A<=0x86（新）** → 0x88==0 而 0x4D>=1 → 三桶和>0 → ……

**先序说明（供 §5 第 10 条旁注，不改正文语义）**：本条属齐全性/自洽检查组，实现顺序在 SHORT-BOOT 分类与 C1-C7 之前；双零短窗页 snap6a==0 时本条平凡成立，仍由 §5.10 分类为 INCONCLUSIVE-SHORT-BOOT。

## 2. 设计 §6 两处

**2a. 辅助观察量（第二秒速率定义句）**

锚点原文：

    辅助观察量(不入 C1-C7 任何判据):同窗第 2 秒速率 = (0x6A−0x69) Hz,仅 0x4E==0x4F 时有定义(exp-30 真页实算 10811 Hz);用于衰减形态描述,与 rate_window 并列输出。

在其后追加：

    rev6.11 补前置:该速率另需 0x6A<=0x86 成立(§5 第 2 条条款 A);0x6A>0x86 已判自洽失败 rc3,速率与任何 C5 分支一律不评估、不输出第二秒速率行。

**2b. C5 按 W 分支（0x4E==W 段）**

锚点原文片段：

    0x4E==W(首快照即当前窗)时 rate_window 就是当前窗首秒速率,风暴消失 = rate_window<=5000 且 (0x6A−0x69)/1s<=5000(仅 0x4E==0x4F 时有定义;0x6A==0 或窗号不等时该条件不可用,退化为 rate_window 单条件并显式输出「多窗第二秒证据不可用」);

改为（仅加一处限定，其余字面不动）：

    0x4E==W(首快照即当前窗)时 rate_window 就是当前窗首秒速率,风暴消失 = rate_window<=5000 且 (0x6A−0x69)/1s<=5000(仅 0x4E==0x4F 时有定义且 0x6A<=0x86 成立;0x6A>0x86 按 §5 条款 A 自洽失败 rc3 先行拦截;0x6A==0 或窗号不等时该条件不可用,退化为 rate_window 单条件并显式输出「多窗第二秒证据不可用」);

## 3. 解码器落点（现 :277-282 块内，紧跟 0x69>0x86）

现状：

```python
    if snap69 != 0 and c4 != 0 and snap69 < c4 - 1:
        fails.append("0x69<0xC4-1:同窗计数单调违反,自洽失败")
    if snap69 > S:
        fails.append("0x69>0x86:快照超全程计数,自洽失败(rev6.9)")
    if snap69 != 0 and snap6a != 0 and snap6a < snap69:
        fails.append("0x6A<0x69:累积快照反单调,自洽失败(rev6.10)")
```

在最后一行后追加：

```python
    if snap6a != 0 and snap6a > S:
        fails.append("0x6A>0x86:第二快照超全程计数,自洽失败(rev6.11)")
```

要点：
- 守卫用 `snap6a != 0`，snap6a==0 平凡满足，短窗豁免不受影响。
- 用 `>` 而非 `>=`，等号合法（0x6A==0x86 可达：第二秒窗无新 tick 时快照值等于当前全程计数）。
- 位置在既有两个自洽判据之后、`if fails:` 归并之前，因此 token 仍统一走 INCONCLUSIVE-ATTRIBUTION，rc3。
- 该块在 `double_zero_short` 分类之前，双零短窗页 snap6a==0 不入 fails（平凡真），SHORT-BOOT 分类不变。

## 4. 契约测试（已就位，翻绿即证）

- `test_y35a_exp30b_gates.py::CrossSlotInvariants::test_second_window_snapshot_within_sample_count`：载荷 0x69=4000、0x6A=60000、S=50016，期望 rc3 且 fails 含 0x6A。条款 A 在位后已翻绿（xfail 标记已删除）。
- 负例页 `rev611-pages/77-neg-6a-exceeds-samples.bin`（sha a8f3724dcdca81df0d07f759275e95e6e0d6687168ea310352796e6cc83fff45）：真前缀重生成后现行解码器 rc3，fails 含 0x6A，与条款 A 一致。
- 等号边界页 `rev611-pages/79-boundary-6a-equals-samples.bin`（0x69=4000、0x6A=0x86=50016，sha 08a9326ea6bb7dd15334fc89cf8ef54bf243b80608cda603d24c7f8d9bb8eb6d）：rc0 且 fails 无 0x6A，防实现把 `>` 写成 `>=` 误杀合法页。
- 两页 SHA256SUMS 目录内 `shasum -a 256 -c SHA256SUMS` 两行全 OK；expected.tsv 两行（77 为 3 / RC3-SELF-CONSISTENCY，79 为 0 / BOUNDARY-CLOSED-INTERVAL）。

## 4b. 页 77/79 哈希以本目录 SHA256SUMS 为唯一真源

本目录在 30b 真前缀回填后全量重生成，早期稿里的 44d5cb42… / 8ada8187… 两组哈希已作废，
引用一律以 `rev611-pages/SHA256SUMS` 实测值为准（a8f3724d… / 08a9326e…）。

## 5. 落字后必跑

```
python3 -I /tmp/exp30b-helper/test_y35a_exp30b_gates.py        # 期望 32 组全绿
cd /tmp/exp30b-helper/probe-pages && python3 -I gen_probe_pages.py --check   # 0 failures
shasum -a 256 -c SHA256SUMS                                     # 69/69 OK
cd /tmp/exp30b-helper/rev611-pages && shasum -a 256 -c SHA256SUMS            # 2/2 OK
```

prefix 已回填真值，PrefixGate 转绿，不再存在占位期显式红。

## 6. 已完成对照（本次已跑）

| 项 | 结果 |
|---|---|
| rev611-pages 内容 | 77 负例 + 79 等号边界 + expected.tsv(2 行) + SHA256SUMS + README |
| shasum -c | 两页全 OK |
| 门禁（工作树解码器） | `Ran 32 tests, OK`，PrefixGate 绿、77 翻绿、79 等号护栏绿 |
| repo-draft 复跑 | 同步 32 组后同结果全绿；夹具 shasum -c 全 OK |

## 7. 条款 B 撤回后的剩余登记：0xBE<0x8E 降为 §8 信息性（不入判据、不出页）

75 页撤销后，0xBE<0x8E 的合法反例仍具诊断价值，但不得再进 rc3。落字口径：

- 设计 §8（信息性观察量一节）登记一行：`0xBE<0x8E 的页属合法瞬态（实参先求值后写入的嵌套 tick 回滚，或 tick 上下文 panic 落在 0x8E store 后、0xBE store 前），在报告中作为观察注记输出，判断据归属一律保留 C6 双域结论。`
- 解码器侧维持现状：`:289` 只有条款 A 一条 0x6A 判据，0xBE/0x8E 的比较不进 fails；C6 仍按 0xBF−0xC1 与 0xBE−0x8E 的阈值分支输出辅助 token。
- 契约测试侧不建页、不建用例：撤销的 75 页与条款 B 的 78 页已删，`CrossSlotInvariants` 只留条款 A 两条（77 负例翻绿、79 等号护栏）。
- 复核口径：任何人再提"0xBE>=0x8E"，一律先回到 `rev611-pages/README.md` 的撤销留档两条反例（load/store 交错窗口与 panic 瞬态），该结论已由存储审计定稿。