# 30B 首跑 raw 对比报告(独立重算,呈编排主线)

写于 2026-12-12 16:57 CST。作者:儿子会话(03a8d8)。预案:exp30b-firstboot-compare-plan.md。
全部数值我方从 raw 页亲手 struct 重算(MARKER_BASE=0xF000,8B/槽,19.2MHz 时基),非转抄 decode 输出。

## 0. 身份核验(全判等)

- 30B 候选页:captures/candidate-page.bin sha256=7a2184ea3a11556d8c6b953a43b0cef31bac3df38d8de5f276fd60929e49ca8f,69632 B,header=Y35ACIN2-clean。
- decode 输出 sha 前缀 cfbfd7730bb99ce4 判等编排方报值。
- 机械盘双落 round-firstboot-30b-20261212-1653:BACKUP-SHA256.txt 全量 shasum -c 非 OK 行计 0。
- 对照页:exp-31 526471c4、exp-30 0fdeb572(均我方此前已判等)。

## 1. 三页关键槽对照(我方 raw 重算)

| 槽 | 语义 | 30B | exp-31 | exp-30 |
|---|---|---|---|---|
| 0x4D | 受保护等待进入 W | 6 | (无此槽) | (无此槽) |
| 0x86 | 全程 tick | 50014 | 41481 | 50016 |
| 0x69/0x6A | 1s/2s 快照 | 35847/50005 | 38853/38954 | 39195/50006 |
| 0x67/0x68 | mountroot ok/err | 0/0xef000013 | 0/0 | 0/0xef000013 |
| 0x8E−0x88 | 等待窗 | 1.0010030 s | 27.263789 s | 1.001002 s |
| 0x89−0x88 | 末窗 | 0.9999995 s | 0.9999988 s | 1.001 s |
| 0x8E−0x89 | deadline 后余量 | 19267 ticks≈1.003 ms | 504264776≈26.264 s | 19251≈1.0026 ms |
| 0x6B | DEC 末值 | 70217662≈3.657 s | 191956≈10 ms | 72618586≈3.78 s |
| 0xC3−1 | 末窗入口基值 | 50013 | — | — |
| 0xC4−1 | 快照同拍基值 | 3 | — | — |
| rate_window | 来源窗内速率 | 35844 Hz | — | — |
| 0x4E/0x4F | 快照窗号/当时 W | 1/2 | — | — |
| 0x84/0x85 | DEC N_LT/N_GE | 50002/99892 | — | — |
| 0x5E | load_init | 0 | 0 | 0 |
| 0xBA | SHA256 fallback | 1 | 0 | 1 |
| 尾部 | 快照 2 后计数 | 9 | 2527 | 10 |

编排方报值与我方重算全部判等(W=6、rate≈49963.9、rate_window=35844、末基值 50013、余量 19267 非 115565593——后者系 decode 全文另一量,以槽差为准)。

## 2. 链差定性(本报告核心结论,实物证据)

**30B 不是 exp-31 的仪器升级版,是 exp-30 基线的仪器升级版。**

- 30B pin 29b5737 的构建清单 ci/native-build-manifest.r208-exp30b-v1.json:37 补丁,grep minicrypto/hfs = 0 命中。
- exp-31 head 0ab783b 的清单 r208-fallback-v3.json:含 --native-minicrypto、--native-hfs、minicrypto_source_commit、hfs_source_commit(实读命中)。
- 行为面三重印证:0x68 ENODEV 复现(exp-30 同型)、0xBA=1 SHA256 走 fallback(minicrypto 不在链)、风暴+deadline 后 1ms 静止(exp-30 同型,exp-31 是 26s 活跃)。
- 结论:30B 与 exp-31 之间隔着 minicrypto+HFS 两个链上变量,**ENODEV 复现是预期行为,不是回归,不是新缺陷**。预案「ENODEV 复现→查链差禁双变量归因」分支命中,链差已查清。

## 3. H1 判别(按预案分支表)

- 形态:W=6 重试环 + 风暴形(rate_window 35844 Hz,末窗均率 49963.9 Hz)+ ENODEV 即返 + 尾部 9 次即静止。
- **H1(buf_biowait 无限 msleep)在本页不成立也不被检验**:mountroot 根本未走到无限等待——它 ENODEV 即返(exp-30 形态)。H1 的检验场是 exp-31 形态(HFS 在链、两里程碑未达、27s 不返回),那需要 minicrypto+HFS 入链后的仪器版。
- W=6 的新信息:exp-30 时代只能看到「风暴+即返」,现在知道 ENODEV 前发生了 6 次受保护等待进入、快照窗(第 1 窗)内速率 35844 Hz、DEC 桶 N_GE≈2×N_LT(99892/50002)——重编程环形态量化在案。0x4E=1/0x4F=2 跨窗混叠在场,快照差分不读作终窗序列(预案警戒生效)。
- 解码器 adjudication=INCONCLUSIVE-ATTRIBUTION 等标签维持,本报告不读成 H1 证实,与 run plan 纪律一致。

## 4. order-40 派发建议(16:59 更正:改基建议撤回,order-40 本就建在正确基链上)

**更正**:本报告初稿建议「order-40 改基到含 minicrypto+HFS 的链」——读备产包 README 实物后发现该建议基于我方未读包文的错误假设,撤回。实物:order-40 基链真源=工作树 ci/native-build-manifest.r208-fallback-v3.json(sha 8c9411face6119e7…,我方 16:58 对远端头 blob 实算判等),39 枚 order 0..38,链尾 35=exp30-instrumentation、36=minicrypto、37=hfs-root、38=exp30b-instrumentation——**minicrypto+HFS 已在基链内**,正是 H1 检验场(exp-31 形态)的仪器升级版。39/39 apply rc0、四 BSD 宿主文件基链零触碰行号零漂移、124 补丁槽位复扫零命中,备产方已全验。

修正后建议:**order-40 按原基线直接派**,下一发=exp-31 链+order-40 单变量,baseline 用 exp-31 页 526471c4。30B 首跑(exp-30 基线仪器版)与 order-40 发(exp-31 基线仪器版)恰好构成两条基线各自的仪器量化,互补不浪费。

**A1 待裁决项**(备产方登记,派发前须裁):S7/0xCC 规格锚指向 hfs_mountfs 成功后的 flushvolumeheader 串,但实物 vendored hfs_vfsops.c 里该串全在 MNT_UPDATE(rw 升级)分支,root 初次 mount 走 else 分支结构性不可达——按规格落码=恒 0 死槽。备产方未落码未擅改锚,纪律正确。可选方向:撤销 S7,或改锚到 hfs_mountfs 成功尾 :1967 的 hfs_flushvolumeheader(HFS_FVH_WAIT)(root 路径真实可达的同步写 I/O)。我方意见:改锚优于撤销——该同步写正是 H1 假设里「buf I/O 永不完成」的第一现场,7 槽已覆盖间接面,补上直接锚判别力更强;裁决归编排方。

## 5. 纪律申明

零设备动作(本报告纯离线重算);12 线工作树只读;raw/decode/备份三件身份全判等;混叠口径警戒(补遗一/二)全部执行;INCONCLUSIVE 不读成证实;派发决定归编排方。