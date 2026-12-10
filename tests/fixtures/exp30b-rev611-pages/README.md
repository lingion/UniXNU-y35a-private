# rev6.11 跨槽候选负例页（1 页，非现行门禁）

性质：设计 rev6.10 未落字的候选不变量，负例先行。页内 rc3 是**提案期望**，
现行解码器对该页为 rc0 —— 这是红基准，不是门禁失败；正式门禁里对应一条
`@unittest.expectedFailure`（CrossSlotInvariants），不计入失败数。

## 页阵

| 页 | 载荷 | 现行解码器 | 提案期望 | 依据 |
|---|---|---|---|---|
| 77-neg-6a-exceeds-samples | 0x69=4000、0x6A=60000（超过 0x86=50016） | rc0 / INCONCLUSIVE-UNLISTED | rc3，fails 含 0x6A | 0x86 唯一写入者 TICK 宏纯自增无清零；0x6A 唯一写入者 WINDOW 宏，值=y35a_win[0x86] 同拍读；快照后 0x86 只增，终值>=快照值，嵌套只会更大。与已落字 0x69<=S（rev6.9）同族；前提 cpus=1 |
| 79-boundary-6a-equals-samples | 0x69=4000、0x6A=0x86=50016（等号） | rc0 / INCONCLUSIVE-UNLISTED | rc0，fails 不含 0x6A | 闭区间边界：第二秒窗无新 tick 时快照值等于当前全程计数，判据取严格大于。该页现在就是绿的，作用是防实现把 `>` 写成 `>=` 误杀合法页 |

## 单核前提（77）

0x69/0x6A 为全 boot 累积快照、0x86 为全程 tick 计数，覆盖已写快照；该论证以 cpus=1 为前提（多核读改写存在非原子反例），run plan 已由 boot args 与 binding 闭包冻结单核。写入顺序前提：TICK 先于 WINDOW 由契约测试锁，WINDOW 读 0x86 与写 0x6A 之间无清零者，因此 0x6A 恒 <= 写入后任意时刻的 0x86。

## rev6.11 设计落字草稿：条款 A（存储审计定稿，落字归主线程）

条款 A（入 §5 第 2 条，紧接 0x6A>=0x69 句后）：0x6A<=0x86。0x6A 唯一写入者=WINDOW 宏，值=y35a_win[0x86] 同拍读；0x86 唯一写入者=TICK 宏，纯自增无清零；TICK 先于 WINDOW 已锁契约测试，快照写入后全程计数只增不减，嵌套 tick 与捕获时点均只使终值超前，无瞬态豁免。违反=自洽失败 rc3，文案「0x6A>0x86:第二快照超全程计数,自洽失败」。

前置与联动：该判定加在 §5.2「0x69<=0x86」之后、SHORT-BOOT 双零分类与 C1-C7 之前；0x6A==0 的短窗豁免语义不变（双零短窗页仍走 SHORT-BOOT，不被本条拦）。§6 补一句：0x6A>0x86 时第二秒速率不可计算（原本依赖 snap6a 作为终值），按自洽失败优先，速率条目不出。

落字位置：设计 §5 第 2 条（现 :102）插条款 A；§6 C5/W 段（现 :130 附近）补第二秒速率禁用一句；解码器在 0x69<=S 判定块（现 :281-282）后加 `snap6a>S` 入 fails，封 rc3，文案固定；测试 77 翻绿；run plan rev6.11 红绿闭包条目。

## 已撤销（留档，页已删除）

- 74-neg-c1-before-entry（0xC1>=0x88）：0x88 属 abstime 域（locks.c mach_absolute_time），
  0xC1 属 CNTPCT 域（rtclock_intr 出口裸 mrs），设计 §3 与 rev4 M1 明禁跨域差分。
- 76-neg-w-exceeds-progress（W<=CNTPCT 跨度+1）：同一跨域问题；W 是受保护等待进入次数，
  同一 tick 间隔可多次进入，CNTPCT 增量给不出上界。W<=0x86 同属未证猜测，一并撤销。
- 75-neg-be-before-abstime（0xBE>=0x8E）：y35a 补丁里写槽形态为 `Y35A_RTC_SLOT(0xBE, cdp->rtcPop)`
  （patch:47-49），实参先求值后写入，两步之间可嵌套 tick：外层读到旧 rtcPop、嵌套 tick 写完新
  0x8E 与自己的 0xBE、外层恢复后把旧值写回 0xBE，合法形成 0xBE<0x8E。设计 §8 允许回调重开中断，
  arm_timer.c splx 无出口持续关中断保证。另有 panic 捕获瞬态：tick 上下文 panic 落在 0x8E store 后、
  0xBE store 前（风暴期短 tick 背靠背，毫秒级覆盖），终值 0xBE 来自上一 tick。两条反例都在真实
  捕获里可达，该页并入 rc3 会误杀合法页，撤页。
- 78-boundary-be-equals-8e（0xBE==0x8E 闭区间合法）：条款 B 撤回后无对应规则，测试与页一并删除。

## 流程

设计先落字（新增条款或援引既有语义条款）→ 负例先红（现行 rc0）→ 实现入判据后翻绿 →
签核。回填 30b 真 prefix 后，69 页矩阵与 SHA256SUMS 全量重生成，77 候选随之重建。

## 校验

- SHA256SUMS：77 `44d5cb4205092653fd838a172dd8d640f1ca2cb23148ea54c85f745935ae0035`、79 `8ada8187b9fa2aae7661536825cea00ad01b78e37fb0017f3acca6d0d556f225`（本目录内 `shasum -a 256 -c SHA256SUMS`）
- 页基线：`/tmp/exp30b-helper/probe-pages/01-complete-c1.bin`（prefix 占位 0000000000000000）
- expected.tsv：两行，77 为 3 / RC3-SELF-CONSISTENCY（提案期望），79 为 0 / BOUNDARY-CLOSED-INTERVAL
- 门禁同步：门禁里另有内存版 79 等号用例 `test_second_window_snapshot_equal_is_legal`（现绿），不依赖本目录文件
- 调用形态：省略 `--expect-kernel-prefix` 时 rc2 来自 argparse `required=True`（decode_y35a_page.py:478-480）直接 usage error，与保留集选择无关；带 `--expect-kernel-prefix 0000000000000000` 才是真实判读形态（本页 rc0）。