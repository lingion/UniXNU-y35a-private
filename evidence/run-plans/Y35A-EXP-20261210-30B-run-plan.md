# RUN-PLAN Y35A-EXP-20261210-30B — 纯观测判定 50 kHz 定时器风暴驱动源

状态:DESIGN-FROZEN rev6.7(待协作增量确认)/ plan DRAFT(rev6.7=等待入口发布协议吸收(协作 MINOR+audit 升级):四 store 顺序 0x88=0 失效→0x4D→0xC3→0x88=now 发布,单纯换序被 audit 反例证伪,任意交错 tick 只见 0x88==0 或完整旧窗;0xC3/0xC4 载荷语义不变,45 页矩阵不受影响;契约测试锁四 store 顺序。rev6.6=audit 独立复核三项:判据评估顺序冻结 C1→C1-M→C2(含 C2-NA)→C3→C4→C5(RQn 真零仅 C2 内部解释禁抢答 C1)、多窗 C5 先判 0x4E 归属(0x4E<W 归 INCONCLUSIVE-ATTRIBUTION 不评 C5,0x4E==W 才用 rate_window)、PAGE_CONTRACTS 键封闭+EXP30B_KERNEL_PREFIX 唯一常量占位显式红;「短首窗+长末窗双零」反驳候选不成立不吸收(WINDOW 宏每 tick 补写)。rev6.2 协作签字 READY 2026-12-10 13:24 CST;rev6.4/6.5=storage audit 追加两项 P1:第 16 槽 0xC4=0x69 同拍 write-once 基值快照消跨窗错配(0xC3 每 wait 覆盖与全 boot write-once 的 0x69 在 W>=2 错配,rate_window 改用 0x69−(0xC4−1));0xC3/0xC4 零基值边界改+1 偏置(首次受保护等待可早于首个 tick,真基值 0 合法,读回 0 才是缺失,与 0x25/0x87 先例一致);0xC3 降末窗辅助量禁入判据;SHORT-BOOT 单零细化(0x6A=0 而 0x69>0 且窗不足 2 s 同豁免);无桶定义冻结(N_DEC==0 或三桶最大占比<0.8);窗号==W 边界页;跨窗错配两页+零基值正例+0xC4 真零负例入 PROBE-GATE;45 页补 0xC3/0xC4 载荷重生成。rev6.3=storage audit 三批十四项实物核验吸收:第 15 槽 0xC3、rate_window 判据口径、C5 按 W 分支、C2/C1-M/C3 样本与 rate 门槛、0x4D/0xC3 写序在 0x88 前、384 ticks 降辅助、C6 双域阈值、prefix 映射补 exp-31、保留集按页代、SHORT-BOOT 先序、native 验证器第四件套、boot_args/外部依赖 binding、normalizer hex 保留+符号双向闭包。判据实质变化面协作重签前不升 BOUND。本计划升 BOUND 前全部 [CI 回填] 字段必须由真实 CI run API 记录填入,禁手抄;BOUND 仍需三 CI run+双门禁 rc=0+binding 复演+红绿闭包+PROBE-GATE 扩展全绿)。

## Identity

- experiment_id: `Y35A-EXP-20261210-30B`
- parent candidate: `Y35A-EXP-20261209-30`(内核 SHA-256 `eb1c6a3f...` 前缀 `eb1c6a3fe29ec73c`,独立裁决 INCONCLUSIVE,仪器可达性缺口定性;风暴逐 tick 复现 exp-29:0x86=50016、约 49965.9 Hz)
- 设计真源: `docs/board/exp30b-observation-design.md`(rev6.5 FROZEN 待重签;已签冻结基线=rev6 fb322f4 + rev6.1 9046b72 + rev6.2 协作签字,rev6.1 文件 sha256 `43aa75872937a2f78ff7ad7fdc95799a7000d85a151d31ededdcee28c7d589e1`(git show 实算);rev6.2-6.5 最终文件 sha256 [提交后回填];rev6.2 协作最终核对通过消息 2026-12-10 13:24 CST 为 rev6.2 冻结依据;rev6.3/6.4/6.5 判据实质变化面重签前不升 BOUND)
- source commit(实验链 pin head): `925773a151084628125edb1b143ae980414aaa4b`;pin manifest blob sha256 `0d00c59573869e151d05263c559b05ae6b03130c17f4a24ccca1f5d562b51640`(链 0..35 共 36 枚,flags `--y35a-a53 --phase-a-amfi --y35a-storage-fallback`,source_ref `494ffe1c29d37ca720c37328feb83069c9641b67` = xnu-4903.270.47;主线程 git show 实读判等)
- variable(唯一变量,纯观测非行为): `patches/xnu/native-y35a-exp30b-instrumentation-v1.patch`,sha256 [制作后回填];16 槽全部 gPanicBase 守卫(0xC4 在 0x69 write-once 分支内,该分支自身即守卫)、纯 store/比较、零控制流改动、mrs 单指令单 __asm__ volatile 语句;契约测试 `tests/test_y35a_exp30b_instrumentation.py` 锁死(照 exp-30 19 用例改锚+新增用例,清单见设计 §5)
- 双 order 口径: 主链 manifest/provenance order 38 append(0..37 条目字节不动);实验 manifest 变体内 order 36。两文件补丁 sha256 逐字节同值作跨文件锚,binding 离线复演核对
- 实验 manifest 变体: `ci/native-build-manifest.r208-exp30b-v1.json`,sha256 [制作后回填];配对 provenance `ci/native-source-provenance.r208-exp30b-v1.json`,sha256 [制作后回填](先落 provenance 再重算 sha 回写 manifest.source_provenance_sha256);变体契约节 flags 取 pin blob 三项,禁抄工作树主链五项
- package 门参数化(预注册接线变更项,Rulings 2 详述): y35a-ci-package.yml:561-571 白名单 case append 实验路径+build_y35a_ci_package.py ALLOWED_NATIVE_MANIFESTS append 同路径+契约测试正负用例+PACKAGE_SOURCE_FILES 补实验 manifest/provenance 两文件与 membership 断言;可选顺手项 prelink-diagnostic :1321 参数化为 needs.validate.outputs.native_manifest_path;改动 commit [制作后回填]
- kernel_sha / kernel_prefix: [CI 回填](新内核 SHA-256 与其前 16 hex;prefix 同时是页代判别键)
- img_sha / img_size: [CI 回填]
- native_run_id / native_artifact_digest / package_run_id / package_artifact_digest: [CI 回填,以 Actions artifact API 真实记录为准,禁重构或转抄]
- 解码器引脚: `scripts/y35a/decode_y35a_page.py` 新版 sha256 [TDD 落地后回填](现值 10df3515eb400062d4b43ed9a748cd9029bcb8652bc08577ae22b93887acc594 为改版前基线)
- prefix→判据代映射表(冻结条款,rev6.3): `eb1c6a3fe29ec73c`→exp-30 旧七槽口径(含 49a6148 条件豁免,保留集=原八槽);`787732273eaf8d99`→exp-31 旧七槽口径(exp31-binding.json kernel_prefix 实读,不映射则 exp-31 真实页回归被拒判);`[CI 回填新 prefix]`→EXP30B 16 槽齐全性判据(保留集=(0xC0,));其余 prefix 一律 rc=1 拒判。新槽存在性完全退出页代判别。PROBE-GATE 45 页矩阵 30b 正例 prefix 现为占位 0000000000000000(prefix_state=pending),CI 回填前 30b 正例期望不可执行、gate 不得记绿;回填后 python3 -I gen_probe_pages.py --prefix <16hex> 一条命令重生成,0xC3/0xC4 载荷(均+1 偏置)同批补
- baseline 双角色:
  - pre-boot 新鲜性基线(baseline_allowed 单条目): `evidence/device-runs/Y35A-EXP-20261210-31/captures/candidate-page.bin` sha256 `526471c47decd36e2a81750f10d0b5c8f64083411e800273580afdb33c98fcbf`(上一次上机是 exp-31,设备当前页应判等它,防外来启动;主线程实物判等)
  - 裁决对照基线(唯一单变量对,风暴在场): `evidence/device-runs/Y35A-EXP-20261209-30/captures/candidate-page.bin` sha256 `0fdeb572f2300b4848f3b8beb817814815673c30a0a11891a1dbf6070096bfab`
  - 历史参照(不进 baseline_allowed,不作对照): exp-29 页 `ba90a52316fa3131a98f9ff30e332b032d299668e7d9105e2f9e2b3c3a87c38c`
  - exp-31 是双变量 run(minicrypto+HFS 同入链),禁作单变量对照;不重新上机采 baseline
- adjudicator: 未参与本计划、镜像、脚本或捕获产出的独立执行体
- created: `2026-12-10T04:52Z`(`2026-12-10T12:52+08:00`)

## 控制变量冻结(candidate 对 exp-30 对照基线)

除一枚纯观测补丁外全部一致:boot3.img 组装方式、QCDT、内存窗、ramdisk-hfs.raw(42,991,616 B HFSX)、boot args `-v serial=3 cpus=1 debug=0x8 rd=md0`、全部既有探针槽位与写入点(exp-30 七槽与共享槽写入点字节级一致)、15 处分号修复、DECREMENTER_MIN/ICFGR 不动。实验链=pin 链 0..35+观测补丁,不含 minicrypto(order 36)/HFS(order 37)。build.flags 三项维持,jobs=4,source pin 494ffe1c。
0x61/0x63 条件豁免冻结前提:gGicV2=1(0xA2 页内自证)、cpus=1、无 armcpu-self-ipi;后两项由 binding/boot-args.bin 哈希闭包 boot 前强制,解码器侧 0x98==1 页内见证可选加固;改配置须同步收紧豁免。

## 假设

- H-EXP30B-PD(主): timer_call 过期入队分支(timer_call.c:638 队列路/:736 量子路)把 deadline 改写为 now+192 ticks(PAST_DEADLINE_TIMER_ADJUSTMENT_NS=10µs,:183/:217),加约 192 ticks 处理往返,恰合实测 384 ticks 周期签名。
- H-A1 字面(竞争): 非 past-deadline 来源的纯 MIN 环(MIN=10 ticks 理论上限 1.92 MHz 对实测 50 kHz 差 38 倍,须解释周期)。
- H-A2 复活(竞争): 投递层电平滞留(exp-30 排水证据反对;新仪器若证 DEC/P 均低则复活)。
- 成功定义: 仪器齐全+判据矩阵命中 C1/C2/C3/C4 之一(驱动源判定完成);rate 高低本身不是成败轴。

## 仪器槽(order 38/实验链 36,16 槽 rev6.5,全部 gPanicBase 守卫,只写不读控制流)

槽表、宿主行号、写入语义、时钟域标注、+1 偏置语义、可达性登记表:逐字以设计真源 §3/§4 为准(冻结时哈希锁定)。行号口径:设计标 pin 树语义锚,制作以建链后真树实测锚为准(locks.c :1028→:1011、rtclock.c :358→:395 两处漂移已两树复核判等,arm_timer.c 零漂移;逐槽锚表见设计 §3 行号口径条款)。要点:
- 0x4D=W 受保护等待进入次数(locks.c:1028 同守卫,rev6.7 发布协议第二笔:0x88=0 失效之后、0x88=now 发布之前,rev6.3 窗号不变量保持);0xC3=末次等待入口 0x86 基值+1(rev6.7 协议第三笔:0x4D 后发布前,同守卫,每 wait 覆盖;rev6.4 降末窗辅助量禁入判据——每 wait 覆盖与全 boot write-once 的 0x69 在 W>=2 跨窗错配);0xC4=首快照同拍基值+1(0x69 同一 write-once 分支内复制已偏置的 y35a_win[0xC3],rtclock.c:116,与 0x69 同窗同拍,rate_window 配对量;rev6.5 两槽+1 偏置消零基值歧义:首次受保护等待可早于首个 tick,真基值 0 合法,读回 0 才是缺失);0x4E/0x4F=0x69/0x6A 快照归属窗号(同拍 write-once);0x69/0x6A 保持全 boot write-once 原语义。
- 0x83/0x84/0x85=DEC 三桶 N_MIN/N_LT/N_GE(互斥完备,sum>0 判活);0x87=past_deadline_timers 镜像+1 偏置(rtclock_intr 出口必达宿主,截至末 tick 出口,含末 tick 自身事件);0xBC/0xBD=RQ/RQn 两路重装计数+1 偏置(timer_intr 入口布防,expire 分支递增;RQn 真零=未布防合法观测,C2 判不适用非证伪;RQ+RQn 与 S 无恒等断言)。
- 停止点(rev6 出口采样): 0xBE=rtcPop(abstime 域)、0xBF=CNTP_CVAL(CNTPCT 域)、0xC1=CNTPCT(CNTPCT 域)、0x25=CNTP_CTL+1 偏置——四槽宿主=rtclock_intr 出口 timer_intr 返回后(rtclock.c:358-359),拍末 tick 处理完终态;入口锚 0x86/0x8E 不动。0x26=最后一次真正重编程 deadline(abstime 域,arm_timer.c:193 setPop 后;同 deadline 重装成批跳过,非每 tick 刷新)。硬件余量判读只用同域对 0xBF−0xC1;跨域差分禁入判据。末 tick 后 idle 路再编程不可见,0x6B 间接推断显式标注。
- 偏置读回语义: 0=仪器缺失 rc3;1=真零/布防合法;>=2 减 1。保留集按页代(rev6.3):旧代(eb1c6a3fe29ec73c/787732273eaf8d99)保留原八槽,30b 代保留 (0xC0,) 非零 exit 2;旧代 0x83 污染 rc2 原用例保持绿。
- 测量量定义(判据直接使用,逐字以设计 §6 为准): S=0x86 截至末 tick 全程计数;P=0x87−1 截至末 tick 出口累计(S 同截断,P/S 同窗;cpus=1 计数交错最坏错 1 预注册);N_MIN/N_LT/N_GE=0x83/0x84/0x85,N_DEC=三桶和(含末 tick 后调用,截断差远小于带宽,登记);RQ=0xBC−1;RQn=0xBD−1;W=0x4D;rate_window=(0x69−(0xC4−1))/1s(rev6.5 判据量,0xC4 读回值先减一);末窗基值=0xC3−1(辅助标注禁入判据)。比值统一累计对,分窗快照只用于归窗。

## 判据预注册(逐字以设计真源 §6 为准,BOUND 冻结后不得调)

- rate 定义(rev6.5): rate_window=(0x69−(0xC4−1))/1s(0xC4=0x69 同拍 write-once 基值快照+1 偏置,扣除首快照窗入口前历史 tick,永远同窗——0xC3 每 wait 覆盖 W>=2 时与 0x69 错配禁入判据;C1/C1-M/C2/C3/C4 门槛与 C5 全用它;误差界冻结=快照窗长∈[1s,1s+一个 tick 间隔],风暴在场时相对误差<0.002%;零基值正例:0x69=5001、0xC4 读回 1 → rate_window=5001 正常判);rate_storm=0x69/1s 降为含历史全期口径标注,禁入判据;0x69=0 短 boot 两量无定义归 INCONCLUSIVE-SHORT-BOOT;0x69 非零而 0xC4 读回 0 仪器缺失 rc3;0x69<0xC4−1 自洽失败 rc3;0x69 对 0xC3 无断言(跨窗合法)。effective_rate(rate_mixed)=0x86/((0x8E−0x88)/19200000) 仅 W==1 可作判据,W>=2 只作全期平均标注;第 2 秒速率 (0x6A−0x69) Hz 仅 0x4E==0x4F 有定义(W>=2 的 C5 分支用作第二条件,见 C5)。负分母分支: 0x8E<0x88(末窗零 tick)或 elapsed=0 时 rate_mixed 无定义,风暴在场性由 rate_window 判,C5 按 W 分支款退化并显式输出「混合口径不可用」,不落 UNLISTED。
- C1 队列 past-deadline 自重装证实: 0.8<=P/S<=1.25 且 N_LT/N_DEC>=0.8 且 RQ/S∈[0.8,1.25] 且 rate_window>5000 → 驱动源=队列过期回调自重装环(384 ticks 周期降辅助描述,rev6.3:无槽值公式,由 rate_window 一致性旁证输出),H-A1 字面/H-A2 证伪,H-EXP30-ASM 证伪补全 → ADJUDICATION+LEARN,exp-30c 单行为变量对准成环回调(不改 MIN/ICFGR)。
- C1-M 每 tick 多事件分支(rev6): P/S>1.25 且 N_LT/N_DEC>=0.8 且 RQ/S>=0.8 且 rate_window>5000 且 S>=5000 → past-deadline 家族证实方向不变、一 tick 多次过期入队形态,成环结构待细分,ADJUDICATION+LEARN 后 exp-30c 逐条目观测;不落 UNLISTED 不当仪器故障。量子路多事件(P/S>1.25 且 RQn/S>=0.8 且 RQ/S<=0.2 且 S>=5000 且 rate_window>5000,rev6.3)归 C2 同型;RQn/S>1.25 以 >=0.8 作家族门槛、上界仅形态标注。
- C2 量子路证实: 0.8<=P/S<=1.25 且 0.8<=RQn/S<=1.25 且 RQ/S<=0.2 且 S>=5000 且 rate_window>5000(rev6.3;S<5000 或 rate_window<=5000 时比值形态仅观察量,归 INCONCLUSIVE-SAMPLE 不判驱动源;rev6.6 评估顺序冻结 C1→C1-M→C2(含 C2-NA)→C3→C4→C5,C1/C1-M 命中不受 RQn 影响,C2-NA 只在 C2 候选内部生效禁抢答)→ 成环点=thread_quantum_expire 经 priority.c:236 重入队 → exp-30c 对准量子编程路径。前置(rev6): RQn==0(0xBD 读回 1)判「不适用(未布防或全程未到期)」非证伪——布防依赖调度器 enter(timer_call.c:747,上游 priority.c:236/sched_prim.c:2354/:3130),cpus=1 无 timesharing 时结构性为零。0x8D 是 CNTP_TVAL after-assert 快照(exp-30 页≈9.9 ms)非编程计数,只作矛盾旁证不入条件。
- C3 H-A1 字面: N_MIN/S>=0.8 且 P/S<=0.1 且 rate_window>5000 且 S>=5000(rev6.3)→ 非 past-deadline 贴 MIN 重编程;须解释 384 ticks 周期 → 先离线枚举 setPop 上游置过期路径,不足再议观测。
- C4 H-A2 复活: N_DEC/S<=0.1 且 P/S<=0.1 且 S>=5000(rev6 显式边界,「约 5 万」不可机械判定)且 rate_window>5000 → 投递层观测(S=5000 边界仅拒绝侧可观测:自洽页恒 0x69<=S,命中侧矛盾,rev6.3 打下手 B2)(EOI 后 ISPENDR/ISACTIVER 逐 tick),不改 ICFGR。
- C5 风暴消失(按 W 分支,rev6.6): W==1 → rate_mixed<=5000 且 rate_window<=5000 同时成立;W>=2 → 先判首快照归属:0x4E<W(早窗历史形态,末窗速率无仪器)不评 C5 任何分支,归 INCONCLUSIVE-ATTRIBUTION 显式输出「首快照属早窗,末窗速率缺失」;0x4E==W → rate_window<=5000 且 (0x6A−0x69)/1s<=5000(仅 0x4E==0x4F 有定义,不可用或 0x6A=0 时退化 rate_window 单条件并显式输出);负分母分支任何 W 下退化。rate_window>5000 一律不判风暴消失。仪器齐全+进度锚断言组 → INCONCLUSIVE-ATTRIBUTION,行为中性复核(LINKED-GATE 归一化重查),查出行为差异按失败分支;扰动敏感则登记「仪器开销即变量」教训,更轻观测再上机。仅 rate_mixed 低而 rate_window 高=持续期缩短,归因分支不记风暴消失。进度锚断言组(rev6,回截 36/37 应回 exp-30 失败形态,两页槽值 struct 复算判等): 0x66==0x66 且 0x6E==0x6E 且 0x6F==0x6F(setconf/md0/IOFindBSDRoot 链达)、0x67==0 且 0x68==0xef000013(vfs ENODEV)、0x5E==0(load_init 未达)、0xBA>=1(SHA256 fallback 在场,minicrypto 不在链);0x74..0x82 等待链槽同型在场作辅助。任一偏离=仪器改变存储路径,按行为中性复核失败分支处理,不得归普通扰动。exp-31 页 0x68=0/0xBA=0 是双变量形态,禁作期望值。
- C6 停止点终态(辅助,rev6 出口语义+rev6.2 量化阈值): 远期长睡证实=0xBF−0xC1 >= 19200000 ticks(1 s,与 0x6B 末值同量级)且 0xBE−0x8E >= 19200000 ticks(1 s,rev6.3 双域同阈值)且 CTL(0x25−1) enable=1/imask=0/istatus=0;终态非长睡=imask=1/istatus=1/CTL==0(读回 1)/出口 0xBF−0xC1 <= 192000 ticks(10 ms,负值一律贴脸;入口贴脸是正常预期,出口贴脸才是异常);两阈值之间=中间带,不判 C6 任何分支,输出观察量交 ADJUDICATION。0x26−0x8E 辅助区分末 tick resync 编程 vs 更早编程后跳过。禁跨域差分;末 tick 后 idle 再编程由 0x6B 间接推断标注。
- C7 窗归属(辅助): W>=2 且 0x4E/0x4F<W → 跨窗混叠证实入 LEARN;W=1 → 单窗衰减真实修订裁决 D 节;窗号>W → 仪器缺陷 INCONCLUSIVE。
- INCONCLUSIVE 清单: 缺必备槽 rc3/prefix 不匹配/无新鲜页/fastboot 超时/0xC0 非零 rc2;混合带 P/S∈(0.1,0.8) 或无桶占比>=0.8 且两路均不占优;S<5000 且 rate 边界附近;C2/量子多事件比值成立但 S<5000 或 rate_window<=5000=INCONCLUSIVE-SAMPLE(rev6.3);自洽失败(三桶和矛盾/窗号>W/0x69<0xC4−1);0x69/0x6A 双零而 0x8E 非零=INCONCLUSIVE-SHORT-BOOT(合法双零,非仪器故障;分类先于旧七槽齐全性,rev6.3;单零细化 rev6.4:0x6A=0 而 0x69>0 且 0x8E−0x88<38400000 同豁免,窗>=38400000 才是仪器故障 rc3);无桶=N_DEC==0 或三桶最大占比<0.8(rev6.4 冻结);窗号==W 归当前窗合法;C5 扰动不可排除;未覆盖组合=INCONCLUSIVE-UNLISTED,禁现场发明解释。全部不重试 boot,立即 device_run_allowed=false 进 ADJUDICATION。
- 带宽 0.8/1.25/0.1/0.2 冻结依据: exp-29/30 逐 tick 复现噪声约 0.004%,远小于机制间 38 倍数量级差。

## Rulings(设计裁决记录,随本计划入库)

1. 方案 A 链段截取: 实验 manifest 以 exp-30 pin blob 为基 append 观测补丁(实验链 order 36),不含 36/37;契约节 flags 取 pin 三项(--y35a-a53/--phase-a-amfi/--y35a-storage-fallback),禁抄主链五项;否决方案 B(全链构建关 flag,36/37 conf/files 与编译单元变更仍进镜像,单变量声明不成立)。
2. package 门参数化(接线变更项,预注册,rev6 三件套): ①y35a-ci-package.yml:561-571 workflow 白名单 case append 实验 manifest 路径;②build_y35a_ci_package.py:51-55 ALLOWED_NATIVE_MANIFESTS append 同路径(真正拦 package job 的门,resolve_native_manifest :463-471 在 :1013 主构建路径调用,集外直接 ValueError)+契约测试正负用例(照 tests/test_ci_y35a_package.py:1001 模板);三处准入同步验收(rev6.6 audit P2):workflow case 白名单/ALLOWED_NATIVE_MANIFESTS/PACKAGE_SOURCE_FILES 三道闸契约测试各自独立断言(test_workflow_manifest_selection_admits_variant 锁 workflow case arm+exit 1 拒绝臂);③可选顺手项:prelink-diagnostic job(:1216 起,实验 run 不执行)的 :1321 payload 校验硬编码参数化为 needs.validate.outputs.native_manifest_path。跨 job 引用一律 needs.validate.outputs(:333 导出,:1004 先例),禁 steps.native_manifest.outputs.path(package job 内不可达)。MINOR 同笔:实验 manifest+provenance 两文件 append 进 PACKAGE_SOURCE_FILES(:56 起,闭包 :1241-1243)+membership 测试(:975 起)加两断言。workflow 改动进契约测试与 paths 覆盖核对。替代路线(实验链写回 fallback-v3)违反 0..37 字节不动红线,不采纳。④rev6.3 第四件套(storage audit CI 批 P1,主线程实读证实): verify_r208_native_kernel.py:310-323 固定读主链 provenance 并对 staged copy 做主链字节比较,run_native_build.py:421-424 传所选 manifest 的 source_provenance——实验 provenance 必进此分支确定性 ValueError;修法=预期仓内文件从本次 manifest.source_provenance 解析,保留 containment/staged sha/内容合同校验,删固定 fallback-v3 比较;补实验正例+staged 篡改负例。
3. 页代判别钉死期望 KERNEL_PREFIX(映射表见 Identity),新槽存在性退出判别;合成「exp-30b prefix+新槽全零」页必须 rc3(负测试锁)。
4. 0x61/0x63 方案乙(内核零新增写入+49a6148 条件豁免+冻结前提),布防值 3 方案归后续仪器层专项。
5. DEC_HOSTS 证据绑定口径: 0x6B 两镜像都在(继承仪器)+三桶候选独有;INSTR_FUNCS 确定新增 _lck_mtx_sleep_deadline 与 arm_timer.c 两宿主。母本全路径 evidence/gates/2026-12-10T0015Z-exp30/gen_linked_gate.py。
6. cold-path __LINE__ 豁免(rev6 基线实测落数): 基线 disasm cold 符号 7643 条,两侧名单多重集相等;locks.c :1028 后受影响 cold 25 条(27 条中 lck_grp_init.cold.1/lck_grp_lckcnt_decr.cold.1 在插入点前豁免),宿主 lck_mtx_sleep_deadline 本体零 cold;arm_timer.c 4 条归属标 uncertain(制作时以 map/dSYM/__cstring xref 定);清单连各自预期 delta(按补丁实际插入行逐函数算,制作时回填)与 ORDER38_SHA 证据绑定,normalize 测试逐符号锁,离散命中 rc!=0。先实测再写死。rwlock/lck_grp 族本体都在 locks.c(lock_rw.c/lck_grp.c/lck_grp_lckcnt.c 本基线不存在),锚点脚本禁按这几个文件名写。
7. 时钟域纪律: 跨域差分禁入判据;0x8E−0xC1 差(入口对出口,≈域偏移+tick 处理时长)作旁证显式输出。
8. W 语义=受保护等待进入次数,无预期值预注册;判据只依赖 W>=2/W==1。
9. 观测扰动登记: 每 tick 约 7 store+3 mrs(五槽出口宿主)、DEC 每次 3 比较+1 store、0x26 仅真正重编程时写;先验=exp-30 加七槽后逐 tick 复现 exp-29;C5 触发按预注册处理(进度锚断言组区分存储路径变化),不事后解释。
10. 判据与接线全部预注册,BOUND 后现场不得增删改;矩阵未覆盖=INCONCLUSIVE-UNLISTED。
11. 停止点出口采样(rev6,semantics blocker 吸收): 0xBE/0xBF/0x25/0xC1/0x87 宿主=rtclock_intr 出口 timer_intr 返回后;入口锚 0x86/0x8E 字节不动;出口贴脸/负余量才是异常,入口贴脸是正常预期;末 tick 后 idle 再编程不可见由 0x6B 间接推断;「末 tick=风暴停止 tick」经验先验以 0x8E 静止间隔+0x86 对 0x6A 残量见证。
12. 0x26 刷新语义(rev6 F4): setPop 条件(:189-190)非每 tick 必中,同 deadline 重装与三 deadline 全清空成批跳过;0x26=最后一次真正重编程,判读禁按每 tick 刷新。
13. 0xC3/0xC4 与写序(rev6.3-6.5 storage audit,rev6.7 升级发布协议): 第 15 槽 0xC3=末次等待入口 0x86 基值+1,等待入口四 store 发布协议=Y35A_TIMER_SLOT(0x88,0) 失效旧窗→0x4D 递增→0xC3 基值+1→0x88=mach_absolute_time() 发布(任意两 store 间 tick 只见 0x88==0 或完整旧窗,永不撕裂配对;单纯三 store 换序被 audit 反例证伪——发布与 0xC3 间 tick 复制旧基值配新起点假高不可检出;rev6.3「WINDOW 宏见 0x88 非零时 0x4D 必已属当前窗」不变量保持);0xC3 每 wait 覆盖非 write-once,rev6.4 降末窗辅助量禁入判据(跨窗错配反例:首窗入口 0x86=1000、0x69=51000、末窗 0xC3=60000 → 0x69−0xC3=−9000 假自洽失败;非下溢 61000−20000=41000 压低真实 60000);第 16 槽 0xC4=0x69 同一 write-once 分支内复制已偏置 y35a_win[0xC3](rtclock.c:116),与 0x69 同窗同拍;rev6.5 两槽+1 偏置(零基值边界:等待入口可早于首个 tick,真基值 0 合法,读回 0 才是缺失,0xC4 只减一次);0xC2 保持候补金丝雀不占(audit 建议复用 0xC2,主线程裁决取 0xC4);0xC2/0xC3/0xC4/0xC9 全链 38 枚加号行写形态扫描零命中(python3 -I 实测)。
14. boot_args 与外部依赖闭包(rev6.3): binding 增 boot_args_sha256+expected_bytes(cpus=1/无 self-ipi 豁免前提机械化,现 exp31 系无此校验),pre-boot 从已验包读 boot-args.bin 判哈希不匹配拒启;external_tools 字段钉 fb2.py sha256=f7aa30e969cd32eefbc14e071a46643155134a8cb6928a422e597ff485a0c16d 与 usb_watch.py sha256=6200a81b9d74b3347530440e493edf5e469e50c1de823a6e585b8c0ffa27fa11(exp31_boot.py:22-23/:134-141 与 capture:15-16 实际依赖,主线程 shasum 判等),派生脚本启动验哈希+依赖变更拒绝测试。
15. normalizer 两修正(rev6.3,gen_linked_gate_30b.py 必改+红绿): 普通 hex 立即数保留(mov/位掩码/移位,只对已证地址操作数归一;母本 :388-390 一律 HEX_TOKEN.sub("ADDR") 使 #0x1/#0x2 归一相同,现有负测试只测十进制);符号多重集双向闭包(母本 :659-661 continue+:683 checked>0 放行整函数删除;改双向 diff,未豁免缺失/意外新增/空指令流均 AssertionError,补删除/新增负测试)。
16. 分支标签 token 冻结(rev6.3,真源=本条,gen_probe_gate_30b.py 与新解码器同批;rev6.6 补充:判据评估顺序 C1→C1-M→C2(含 C2-NA)→C3→C4→C5 冻结,PAGE_CONTRACTS 恰三键+EXP30B_KERNEL_PREFIX 唯一常量,占位期显式红,错误键负测试): C1/C1-M/C2/C2-NA/C3/C4/C5-DISAPPEARED/C5-DURATION-SHORTENED/C6-LONG-SLEEP/C6-NOT-LONG-SLEEP/C6-MIDBAND/INCONCLUSIVE-SAMPLE/INCONCLUSIVE-ATTRIBUTION/INCONCLUSIVE-SHORT-BOOT/INCONCLUSIVE-UNLISTED/RESERVED_SLOT_VIOLATION;打下手 45 页草稿 token 均建议值,契约测试从本表取字串。三桶全零而 0x6B 非零一律 rc3。

## 正负对照与离线验证闭包(推送后逐项填写)

- 三 CI run(native/package/validation)API success 与 head_sha 判等: [CI 回填 run id+sha]
- 哈希闭包: binding 全字段对 artifact API 判等 [回填];实验 manifest/provenance 四元组全等+哈希回写链核验 [回填]
- LINKED-GATE(gen_linked_gate_30b.py,母本 evidence/gates/2026-12-10T0015Z-exp30/gen_linked_gate.py): 15 处修复位点 POSITIVE 双绿;NEW_SLOTS 两组(七槽两镜像都在/十六槽候选独有);SHARED 归一化豁免集外全函数指令流相等;宿主可达性静态检查;cold 豁免 25+4 清单逐符号锁;rc=0 [回填输出 sha]
- normalize 契约测试接线(rev6): tests/test_y35a_linked_gate_normalize.py(现全部 11 workflow 零命中)与 gen_linked_gate_30b.py、tests/test_y35a_exp30b_instrumentation.py、改版 tests/test_y35a_page_decoder.py 同批进 unixnu-validation.yml pytest 清单;GATE_INPUTS 手工登记新 gate(声明驱动,evidence/ 不在 paths 通配) [回填 commit];接线顺序(rev6.3 打下手 ci-wiring-diff.md 实测):B 先 paths 两份(push+pull_request)加 evidence/** → A pytest 清单 32→35(exp30b/normalize/gates 三条)→ C GATE_INPUTS 与 REQUIRED_WORKFLOW_GLOBS 登记,反序会红;gate 测试文件定名 tests/test_y35a_exp30b_gates.py(独立文件,与 instrumentation 分开)
- native 验证器 provenance 参数化(rev6.3 第四件套,Rulings 2④): 实验 provenance 正例+staged copy 篡改负例契约测试 [回填红绿输出]
- boot_args/外部依赖拒绝测试(rev6.3 Rulings 14): boot-args.bin 哈希不匹配拒启+fb2/usb_watch 哈希变更拒绝,各一条 [回填红绿输出]
- normalizer hex 立即数与符号双向闭包负测试(rev6.3 Rulings 15): mov/and/orr/lsl hex 差异+整函数删除/新增 [回填红绿输出]
- 仪器契约测试红阶段留痕(三轮,内容逐字节同 /tmp 原始输出):
  - 第一轮(2026-12-10 13:23 CST,rev6.2 25 用例): 17 failed(FileNotFoundError=补丁/manifest 变体未落 26 处、AssertionError=解码器契约未实现 8 处,全部合法红)/1 passed(test_main_chain_prefix_bytes_unchanged 守护性)/7 skipped;日志 evidence/exp30b-tdd/red-instrumentation.log.txt sha256 `2505530094eebc3f9fa97a6a4fabc386af1216f2e8de0f352f31231b4dcd3876`(.txt 后缀因 .gitignore *.log 通配)
  - 第二轮(rev6.3 15 槽 32 用例): 24 failed/1 passed/7 skipped;日志 evidence/exp30b-tdd/red-instrumentation-rev63.log.txt sha256 `23b16363838edf19a3954c1330dfdb817449f14bf7f753d051c5c42dfed2db9a`
  - 第三轮(2026-12-10 14:03 CST,rev6.5 16 槽 36 用例,新增 0xC4 同拍分支/偏置复制/F8 隔壁函数/双链三宿主判等四用例): 25 failed(FileNotFoundError 42 处=补丁/manifest 未落、AssertionError 4 处=解码器契约未实现、AttributeError 0,全部合法红)/1 passed(冻结表守护性)/10 skipped(composition 层等 manifest 变体);日志 evidence/exp30b-tdd/red-instrumentation-rev65.log.txt sha256 `7a8875e0f2bff3f598cd768dcc997b948e3b6b3be619cfeb510939faad196ad1`
  - 第四轮(2026-12-10 14:35 CST,rev6.6 36 用例:四处断言表达修正——mrs 输出约束串剥离/裸 store 判据改「无 8ULL 项的裸写为零」/布防判零窗口含调用前 if 守卫/DEC 尾正则;PAGE_CONTRACTS 键封闭改精确三键+EXP30B_KERNEL_PREFIX 唯一常量占位显式红): 25 failed/1 passed/10 skipped,AttributeError 0,全部合法红;日志 evidence/exp30b-tdd/red-instrumentation-rev66.log.txt sha256 `25d3af3d14d2eab1cddc9b52a38262ca6826711a4bef6762fffe3b72d4688f64`
  - 第五轮(2026-12-10 14:37 CST,rev6.6 补遗 37 用例:workflow 白名单第三准入闸测试+0xBF/0xC1 之间独立 isb 形状锁): 26 failed/1 passed/10 skipped,AttributeError 0,全部合法红;日志 evidence/exp30b-tdd/red-instrumentation-rev66b.log.txt sha256 `b0bf413ce35c43cdbb4864a62700b787e61d42f3fe73ee79d5fbb32bc2a07a53`;入库日志文本规范化(2026-12-10 14:57 CST,storage audit CI 定位):Check tracked text 步骤对 push 增量跑 git diff --check,rev6.6 两 run(48488658551/48489046167)因入库红日志 pytest traceback 行尾随空白 63 行失败,后续验证全跳过;五份入库日志统一逐行去除行尾空格与 tab,分类/失败数/错误文本逐字保留,原始未改副本另存仓外 /tmp/exp30b-tdd/raw/,上列五 sha 为规范化副本重算值,历史 sha 以本行前版本 git 历史为据不改写
  - 绿第一轮(2026-12-10 14:55 CST,rev6.7 发布协议+观测补丁 v1 落地,37 用例): 11 failed/16 passed/10 skipped;转绿 15 项全部为形状/组合层(四 store 发布协议/偏置组/0xC4 同拍复制/isb 恰一条/裸写零/布防读判零/DEC 三桶/隔壁函数不动/入口锚字节不动/三宿主判等等);剩余 11 红全部为实现链未落:manifest/provenance 变体与 workflow/package 接线 9 项(FileNotFoundError/常量未扩)、解码器契约 2 项(slot 集合/PAGE_CONTRACTS);日志 evidence/exp30b-tdd/green-instrumentation-rev67.log.txt sha256 `dcbdd1f578e516044c3e20c3d97e951919614d4cce47599841e0ca3992d7e9bc`;观测补丁 patches/xnu/native-y35a-exp30b-instrumentation-v1.patch sha256 `ace03a54f32762b21878a144f6da8936bf8119f2cdb166492219112a2b205742`,tree35/tree37 两树 git apply --check rc=0 实测
- 解码器契约测试红绿闭包(rev6): 标签表/保留表/页代映射三处改动逐用例先红后绿记录;页代保留集用例组(rev6.3 修正,原「一律迁 0xC0」作废):旧代 0x83:0xDEAD 原用例保持绿(旧代 0x83 仍属保留),新增 30b 代 0x83 合法与 0xC0:0xDEAD rc2 两条;SHORT-BOOT 先序+单快照缺失对照两条;exp-31 prefix 回归参数化;旧解码器对六边界页行为基线已由打下手预演留痕(/tmp/exp30b-helper/rev6-boundary-baseline.md:默认保留集 rc2、空保留 rc0、负分母静默吞、0x68=0 无告警、C1-M/C2 不适用零痕迹),红测试断言表以该报告第 5 节为素材 [回填红绿输出]
- PROBE-GATE(gen_probe_gate_30b.py): 覆盖矩阵每分支合成页(齐全页 C1/C1-M/C2/C3/C4 标签/C2 不适用页/负测试全 rc 断言/带宽边界/混合带/负分母页/C4 S=5000 拒绝侧+矛盾页自洽失败(rev6.3 B2:命中侧不可观测)/C5 按 W 分支/C5 进度锚偏离页/出口贴脸阈值两侧页 0xBF−0xC1=192000/192001 与 19199999/19200000(rev6.2)/0xBE−0x8E 同阈值两侧(rev6.3)/C6 中间带页/rate_window 5000/5001(C4 形态)/0xC4 扣除页(等待前 6000 tick+首窗 0 tick)/0x69<0xC4−1 自洽失败页/首窗零基值正例页(0x69=5001、0xC4 读回 1,rev6.5)/0xC4 真零缺失负例页(rc3,rev6.5)/跨窗错配两页(W=2 下溢+压低形态,rate_window 用 0xC4 得正确值,rev6.4)/窗号==W 边界页/C1 全命中+RQn=0 页(必判 C1 非 C2-NA,rev6.6)/首窗双低+末窗满速反页+第二秒缺失+末窗满速反页(0x4E<W 必判 INCONCLUSIVE-ATTRIBUTION,rev6.6)/SHORT-BOOT 先序+单零短窗豁免页+单零长窗仪器故障页(rev6.4 B4)/真实页回归 exp-29 rc3+exp-30 amended rc0+exp-31 rc0);45 页矩阵补 0xC3/0xC4 载荷(均+1 偏置)重生成+prefix 回填后重生成,标签字串按 Rulings 16;rc=0 [回填输出 sha]
- binding 离线复演: 跨文件补丁 sha 同值锚+双 order 口径 [回填]
- pre-image 双口径: 两树预检已完成(/tmp/exp30b-helper/preimage-dual-tree.md): tree35(pin 36 枚)36/36 rc=0、tree37(HEAD 38 枚)38/38 rc=0,74 次 apply --check 零 offset 零 fuzz,12 个候选宿主文件两树 sha 全同值(pre-image 单态);基线锚 HEAD 干净态(exp25-scratch 树 28 条未提交改动禁作基);预检只证 pre-image 单态,观测补丁本体在两树 apply --check [制作时回填,禁拿预检结果直接填];order 37 hfs 补丁第 8 行 trailing whitespace 警告(rc=0)登记在案,已绑定字节不动

## HACK

- 条目: native-y35a-exp30b-instrumentation-v1.patch(order 38/实验链 36),16 槽纯观测,补丁内每插入点 HACK(Y35A-EXP30B) 注释(契约测试锁字样)。
- 替换计划(逐槽): DEC 三桶+P 导出驱动源裁决后随 exp-30c 移除(C4 命中保留至投递层裁决);窗号三槽随等待探针被真实 IOBSD provider 替换退役;RQ/RQn 成环点归属闭环后移除;停止点五槽停止机制闭环后移除(C6 非长睡终态命中保留至归因完成)。
- 退役纪律: 移除走新观测补丁或链段重排,不改本枚已绑定字节;历史证据与已裁决页永久保留原契约解码口径。

## Device operations (exactly once, BOUND 且永久批准覆盖,门禁不放松)

1. 确认本计划 BOUND 版已提交推送,输入闭包哈希逐一判等: binding 全引脚(含实验 manifest/provenance)、exp30b_boot.py/exp30b_capture.py(以 exp-31 版为模板派生,模板 sha 48ac73d9.../b521e8d5...,派生版哈希入闭包后才可执行)、观测补丁、解码器新版。然后运行 `python3 evidence/device-runs/Y35A-EXP-20261210-30B/exp30b_boot.py`(绝对路径)。
2. boot 脚本验证 boot3.img/kernel.macho/KERNEL_PREFIX,检查 worktree 与主仓根 .device.lock 均不存在后创建锁,验证 G0(lk2nd-msm8916、0.5、unlocked=yes、secure=no、efff9d92、max-download-size 以 binding img_size 动态判定),对照 baseline_allowed(526471c4... 单条目,exp-31 页),启动 usb_watch.py(240 s),download boot3.img,发出一次 boot,等待 27 s watchdog 后退出并保留 .device.lock。
3. 新进程运行 `python3 evidence/device-runs/Y35A-EXP-20261210-30B/exp30b_capture.py`(180 s fastboot 等待,最多 3 次 oem y35a panic+upload,间隔 10 s,每次 69632 B),finally 删除 .device.lock。
4. 立即 device_run_allowed=false 写回 STATE.md,运行新契约解码器(baseline=exp-30 对照页,candidate=新页,--expect-kernel-prefix [新 prefix],输出 exp30b-decode.txt 记录退出码),写 RESULT.md 与 SHA256SUMS,交独立只读裁决,ADJUDICATION+LEARN 后才设计 exp-30c。历史 exp29_analyze.py/exp30-decode.txt 与 exp-29/30/31 页不可变。

Forbidden: flash、erase、GPT 写、RPMB、eFuse、relock、adb 数据写、第二次 boot、boot 自动重试、`oem debug readq >= 0xa0000000`、修改或删除备份/LKG/账本。