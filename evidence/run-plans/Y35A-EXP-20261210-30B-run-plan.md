# RUN-PLAN Y35A-EXP-20261210-30B — 纯观测判定 50 kHz 定时器风暴驱动源

状态:DRAFT(设计真源 docs/board/exp30b-observation-design.md rev6;DESIGN 冻结条件=协作对 rev6 最终 diff 核对(semantics/reachability/purity 三镜头与打下手三份审计、storage audit 进度锚均已实物核验吸收);本 DRAFT 随冻结升 BOUND 前全部 [CI 回填] 字段必须由真实 CI run API 记录填入,禁手抄)。

## Identity

- experiment_id: `Y35A-EXP-20261210-30B`
- parent candidate: `Y35A-EXP-20261209-30`(内核 SHA-256 `eb1c6a3f...` 前缀 `eb1c6a3fe29ec73c`,独立裁决 INCONCLUSIVE,仪器可达性缺口定性;风暴逐 tick 复现 exp-29:0x86=50016、约 49965.9 Hz)
- 设计真源: `docs/board/exp30b-observation-design.md`(rev6,commit [rev6 提交后回填];冻结时引脚最终 rev 的 commit 与文件 sha256:[冻结回填])
- source commit(实验链 pin head): `925773a151084628125edb1b143ae980414aaa4b`;pin manifest blob sha256 `0d00c59573869e151d05263c559b05ae6b03130c17f4a24ccca1f5d562b51640`(链 0..35 共 36 枚,flags `--y35a-a53 --phase-a-amfi --y35a-storage-fallback`,source_ref `494ffe1c29d37ca720c37328feb83069c9641b67` = xnu-4903.270.47;主线程 git show 实读判等)
- variable(唯一变量,纯观测非行为): `patches/xnu/native-y35a-exp30b-instrumentation-v1.patch`,sha256 [制作后回填];14 槽全部 gPanicBase 守卫、纯 store/比较、零控制流改动、mrs 单指令单 __asm__ volatile 语句;契约测试 `tests/test_y35a_exp30b_instrumentation.py` 锁死(照 exp-30 19 用例改锚+新增用例,清单见设计 §5)
- 双 order 口径: 主链 manifest/provenance order 38 append(0..37 条目字节不动);实验 manifest 变体内 order 36。两文件补丁 sha256 逐字节同值作跨文件锚,binding 离线复演核对
- 实验 manifest 变体: `ci/native-build-manifest.r208-exp30b-v1.json`,sha256 [制作后回填];配对 provenance `ci/native-source-provenance.r208-exp30b-v1.json`,sha256 [制作后回填](先落 provenance 再重算 sha 回写 manifest.source_provenance_sha256);变体契约节 flags 取 pin blob 三项,禁抄工作树主链五项
- package 门参数化(预注册接线变更项,Rulings 2 详述): y35a-ci-package.yml:561-571 白名单 case append 实验路径+build_y35a_ci_package.py ALLOWED_NATIVE_MANIFESTS append 同路径+契约测试正负用例+PACKAGE_SOURCE_FILES 补实验 manifest/provenance 两文件与 membership 断言;可选顺手项 prelink-diagnostic :1321 参数化为 needs.validate.outputs.native_manifest_path;改动 commit [制作后回填]
- kernel_sha / kernel_prefix: [CI 回填](新内核 SHA-256 与其前 16 hex;prefix 同时是页代判别键)
- img_sha / img_size: [CI 回填]
- native_run_id / native_artifact_digest / package_run_id / package_artifact_digest: [CI 回填,以 Actions artifact API 真实记录为准,禁重构或转抄]
- 解码器引脚: `scripts/y35a/decode_y35a_page.py` 新版 sha256 [TDD 落地后回填](现值 10df3515eb400062d4b43ed9a748cd9029bcb8652bc08577ae22b93887acc594 为改版前基线)
- prefix→判据代映射表(冻结条款): `eb1c6a3fe29ec73c`→exp-30 旧七槽口径(含 49a6148 条件豁免);`[CI 回填新 prefix]`→EXP30B 14 槽齐全性判据;其余 prefix 一律拒判。新槽存在性完全退出页代判别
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

## 仪器槽(order 38/实验链 36,14 槽,全部 gPanicBase 守卫,只写不读控制流)

槽表、宿主行号、写入语义、时钟域标注、+1 偏置语义、可达性登记表:逐字以设计真源 §3/§4 为准(冻结时哈希锁定)。行号口径:设计标 pin 树语义锚,制作以建链后真树实测锚为准(locks.c :1028→:1011、rtclock.c :358→:395 两处漂移已两树复核判等,arm_timer.c 零漂移;逐槽锚表见设计 §3 行号口径条款)。要点:
- 0x4D=W 受保护等待进入次数(locks.c:1028 与 0x88 同点同守卫);0x4E/0x4F=0x69/0x6A 快照归属窗号(同拍 write-once);0x69/0x6A 保持全 boot write-once 原语义。
- 0x83/0x84/0x85=DEC 三桶 N_MIN/N_LT/N_GE(互斥完备,sum>0 判活);0x87=past_deadline_timers 镜像+1 偏置(rtclock_intr 出口必达宿主,截至末 tick 出口,含末 tick 自身事件);0xBC/0xBD=RQ/RQn 两路重装计数+1 偏置(timer_intr 入口布防,expire 分支递增;RQn 真零=未布防合法观测,C2 判不适用非证伪;RQ+RQn 与 S 无恒等断言)。
- 停止点(rev6 出口采样): 0xBE=rtcPop(abstime 域)、0xBF=CNTP_CVAL(CNTPCT 域)、0xC1=CNTPCT(CNTPCT 域)、0x25=CNTP_CTL+1 偏置——四槽宿主=rtclock_intr 出口 timer_intr 返回后(rtclock.c:358-359),拍末 tick 处理完终态;入口锚 0x86/0x8E 不动。0x26=最后一次真正重编程 deadline(abstime 域,arm_timer.c:193 setPop 后;同 deadline 重装成批跳过,非每 tick 刷新)。硬件余量判读只用同域对 0xBF−0xC1;跨域差分禁入判据。末 tick 后 idle 路再编程不可见,0x6B 间接推断显式标注。
- 偏置读回语义: 0=仪器缺失 rc3;1=真零/布防合法;>=2 减 1。金丝雀 DEFAULT_RESERVED=(0xC0,),非零 exit 2。
- 测量量定义(判据直接使用,逐字以设计 §6 为准): S=0x86 截至末 tick 全程计数;P=0x87−1 截至末 tick 出口累计(S 同截断,P/S 同窗;cpus=1 计数交错最坏错 1 预注册);N_MIN/N_LT/N_GE=0x83/0x84/0x85,N_DEC=三桶和(含末 tick 后调用,截断差远小于带宽,登记);RQ=0xBC−1;RQn=0xBD−1;W=0x4D。比值统一累计对,分窗快照只用于归窗。

## 判据预注册(逐字以设计真源 §6 为准,BOUND 冻结后不得调)

- rate 定义: rate_storm=0x69/1s(同源快照,C1/C1-M/C3/C4 门槛与 C5 全用它);effective_rate(rate_mixed)=0x86/((0x8E−0x88)/19200000) 仅 W==1 可作判据,W>=2 只作全期平均标注;第 2 秒速率 (0x6A−0x69) Hz 仅 0x4E==0x4F 有定义,辅助观察量不入判据。负分母分支(rev6): 0x8E<0x88(末窗零 tick)或 elapsed=0 时 rate_mixed 无定义,风暴在场性由 rate_storm 判,C5 退化单条件 rate_storm<=5000 并显式输出「混合口径不可用」,不落 UNLISTED。
- C1 队列 past-deadline 自重装证实: 0.8<=P/S<=1.25 且 N_LT/N_DEC>=0.8 且 RQ/S∈[0.8,1.25] 且 rate_storm>5000 且周期约 384 ticks → 驱动源=队列过期回调自重装环,H-A1 字面/H-A2 证伪,H-EXP30-ASM 证伪补全 → ADJUDICATION+LEARN,exp-30c 单行为变量对准成环回调(不改 MIN/ICFGR)。
- C1-M 每 tick 多事件分支(rev6): P/S>1.25 且 N_LT/N_DEC>=0.8 且 RQ/S>=0.8 且 rate_storm>5000 → past-deadline 家族证实方向不变、一 tick 多次过期入队形态,成环结构待细分,ADJUDICATION+LEARN 后 exp-30c 逐条目观测;不落 UNLISTED 不当仪器故障。量子路多事件(P/S>1.25 且 RQn/S>=0.8 且 RQ/S<=0.2)归 C2 同型;RQn/S>1.25 以 >=0.8 作家族门槛、上界仅形态标注。
- C2 量子路证实: 0.8<=P/S<=1.25 且 0.8<=RQn/S<=1.25 且 RQ/S<=0.2 → 成环点=thread_quantum_expire 经 priority.c:236 重入队 → exp-30c 对准量子编程路径。前置(rev6): RQn==0(0xBD 读回 1)判「不适用(未布防或全程未到期)」非证伪——布防依赖调度器 enter(timer_call.c:747,上游 priority.c:236/sched_prim.c:2354/:3130),cpus=1 无 timesharing 时结构性为零。0x8D 是 CNTP_TVAL after-assert 快照(exp-30 页≈9.9 ms)非编程计数,只作矛盾旁证不入条件。
- C3 H-A1 字面: N_MIN/S>=0.8 且 P/S<=0.1 且 rate_storm>5000 → 非 past-deadline 贴 MIN 重编程;须解释 384 ticks 周期 → 先离线枚举 setPop 上游置过期路径,不足再议观测。
- C4 H-A2 复活: N_DEC/S<=0.1 且 P/S<=0.1 且 S>=5000(rev6 显式边界,「约 5 万」不可机械判定)且 rate_storm>5000 → 投递层观测(EOI 后 ISPENDR/ISACTIVER 逐 tick),不改 ICFGR。
- C5 风暴消失(双条件): rate_mixed<=5000 且 rate_storm<=5000(负分母分支单条件),仪器齐全+进度锚断言组 → INCONCLUSIVE-ATTRIBUTION,行为中性复核(LINKED-GATE 归一化重查),查出行为差异按失败分支;扰动敏感则登记「仪器开销即变量」教训,更轻观测再上机。仅 rate_mixed 低而 rate_storm 高=持续期缩短,归因分支不记风暴消失。进度锚断言组(rev6,回截 36/37 应回 exp-30 失败形态,两页槽值 struct 复算判等): 0x66==0x66 且 0x6E==0x6E 且 0x6F==0x6F(setconf/md0/IOFindBSDRoot 链达)、0x67==0 且 0x68==0xef000013(vfs ENODEV)、0x5E==0(load_init 未达)、0xBA>=1(SHA256 fallback 在场,minicrypto 不在链);0x74..0x82 等待链槽同型在场作辅助。任一偏离=仪器改变存储路径,按行为中性复核失败分支处理,不得归普通扰动。exp-31 页 0x68=0/0xBA=0 是双变量形态,禁作期望值。
- C6 停止点终态(辅助,rev6 出口语义): 远期长睡证实=0xBF−0xC1 远期(与 0x6B 末值同量级)且 0xBE−0x8E 远期且 CTL(0x25−1) enable=1/imask=0/istatus=0;终态非长睡=imask=1/istatus=1/CTL==0(读回 1)/出口 0xBF−0xC1 贴脸负余量(入口贴脸是正常预期,出口贴脸才是异常)。0x26−0x8E 辅助区分末 tick resync 编程 vs 更早编程后跳过。禁跨域差分;末 tick 后 idle 再编程由 0x6B 间接推断标注。
- C7 窗归属(辅助): W>=2 且 0x4E/0x4F<W → 跨窗混叠证实入 LEARN;W=1 → 单窗衰减真实修订裁决 D 节;窗号>W → 仪器缺陷 INCONCLUSIVE。
- INCONCLUSIVE 清单: 缺必备槽 rc3/prefix 不匹配/无新鲜页/fastboot 超时/0xC0 非零 rc2;混合带 P/S∈(0.1,0.8) 或无桶占比>=0.8 且两路均不占优;S<5000 且 rate 边界附近;自洽失败(三桶和矛盾/窗号>W);0x69/0x6A 双零而 0x8E 非零=INCONCLUSIVE-SHORT-BOOT(合法双零,非仪器故障);C5 扰动不可排除;未覆盖组合=INCONCLUSIVE-UNLISTED,禁现场发明解释。全部不重试 boot,立即 device_run_allowed=false 进 ADJUDICATION。
- 带宽 0.8/1.25/0.1/0.2 冻结依据: exp-29/30 逐 tick 复现噪声约 0.004%,远小于机制间 38 倍数量级差。

## Rulings(设计裁决记录,随本计划入库)

1. 方案 A 链段截取: 实验 manifest 以 exp-30 pin blob 为基 append 观测补丁(实验链 order 36),不含 36/37;契约节 flags 取 pin 三项(--y35a-a53/--phase-a-amfi/--y35a-storage-fallback),禁抄主链五项;否决方案 B(全链构建关 flag,36/37 conf/files 与编译单元变更仍进镜像,单变量声明不成立)。
2. package 门参数化(接线变更项,预注册,rev6 三件套): ①y35a-ci-package.yml:561-571 workflow 白名单 case append 实验 manifest 路径;②build_y35a_ci_package.py:51-55 ALLOWED_NATIVE_MANIFESTS append 同路径(真正拦 package job 的门,resolve_native_manifest :463-471 在 :1013 主构建路径调用,集外直接 ValueError)+契约测试正负用例(照 tests/test_ci_y35a_package.py:1001 模板);③可选顺手项:prelink-diagnostic job(:1216 起,实验 run 不执行)的 :1321 payload 校验硬编码参数化为 needs.validate.outputs.native_manifest_path。跨 job 引用一律 needs.validate.outputs(:333 导出,:1004 先例),禁 steps.native_manifest.outputs.path(package job 内不可达)。MINOR 同笔:实验 manifest+provenance 两文件 append 进 PACKAGE_SOURCE_FILES(:56 起,闭包 :1241-1243)+membership 测试(:975 起)加两断言。workflow 改动进契约测试与 paths 覆盖核对。替代路线(实验链写回 fallback-v3)违反 0..37 字节不动红线,不采纳。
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

## 正负对照与离线验证闭包(推送后逐项填写)

- 三 CI run(native/package/validation)API success 与 head_sha 判等: [CI 回填 run id+sha]
- 哈希闭包: binding 全字段对 artifact API 判等 [回填];实验 manifest/provenance 四元组全等+哈希回写链核验 [回填]
- LINKED-GATE(gen_linked_gate_30b.py,母本 evidence/gates/2026-12-10T0015Z-exp30/gen_linked_gate.py): 15 处修复位点 POSITIVE 双绿;NEW_SLOTS 两组(七槽两镜像都在/十四槽候选独有);SHARED 归一化豁免集外全函数指令流相等;宿主可达性静态检查;cold 豁免 25+4 清单逐符号锁;rc=0 [回填输出 sha]
- normalize 契约测试接线(rev6): tests/test_y35a_linked_gate_normalize.py(现全部 11 workflow 零命中)与 gen_linked_gate_30b.py、tests/test_y35a_exp30b_instrumentation.py、改版 tests/test_y35a_page_decoder.py 同批进 unixnu-validation.yml pytest 清单;GATE_INPUTS 手工登记新 gate(声明驱动,evidence/ 不在 paths 通配) [回填 commit]
- 解码器契约测试红绿闭包(rev6): 标签表/保留表/页代映射三处改动逐用例先红后绿记录;夹具迁移 tests/test_y35a_page_decoder.py:156 的 0x83:0xDEAD→0xC0:0xDEAD 同批落地(不迁则 30b 页 0x83 非零当场 RESERVED_SLOT_VIOLATION 整枚作废) [回填红绿输出]
- PROBE-GATE(gen_probe_gate_30b.py): 覆盖矩阵每分支合成页(齐全页 C1/C1-M/C2/C3/C4 标签/C2 不适用页/负测试全 rc 断言/带宽边界/混合带/负分母页/C4 S=5000 边界/C5 双条件两分支/C5 进度锚偏离页/出口贴脸页/SHORT-BOOT/真实页回归 exp-29 rc3+exp-30 amended rc0+exp-31 rc0);rc=0 [回填输出 sha]
- binding 离线复演: 跨文件补丁 sha 同值锚+双 order 口径 [回填]
- pre-image 双口径: 两树预检已完成(/tmp/exp30b-helper/preimage-dual-tree.md): tree35(pin 36 枚)36/36 rc=0、tree37(HEAD 38 枚)38/38 rc=0,74 次 apply --check 零 offset 零 fuzz,12 个候选宿主文件两树 sha 全同值(pre-image 单态);基线锚 HEAD 干净态(exp25-scratch 树 28 条未提交改动禁作基);预检只证 pre-image 单态,观测补丁本体在两树 apply --check [制作时回填,禁拿预检结果直接填];order 37 hfs 补丁第 8 行 trailing whitespace 警告(rc=0)登记在案,已绑定字节不动

## HACK

- 条目: native-y35a-exp30b-instrumentation-v1.patch(order 38/实验链 36),14 槽纯观测,补丁内每插入点 HACK(Y35A-EXP30B) 注释(契约测试锁字样)。
- 替换计划(逐槽): DEC 三桶+P 导出驱动源裁决后随 exp-30c 移除(C4 命中保留至投递层裁决);窗号三槽随等待探针被真实 IOBSD provider 替换退役;RQ/RQn 成环点归属闭环后移除;停止点五槽停止机制闭环后移除(C6 非长睡终态命中保留至归因完成)。
- 退役纪律: 移除走新观测补丁或链段重排,不改本枚已绑定字节;历史证据与已裁决页永久保留原契约解码口径。

## Device operations (exactly once, BOUND 且永久批准覆盖,门禁不放松)

1. 确认本计划 BOUND 版已提交推送,输入闭包哈希逐一判等: binding 全引脚(含实验 manifest/provenance)、exp30b_boot.py/exp30b_capture.py(以 exp-31 版为模板派生,模板 sha 48ac73d9.../b521e8d5...,派生版哈希入闭包后才可执行)、观测补丁、解码器新版。然后运行 `python3 evidence/device-runs/Y35A-EXP-20261210-30B/exp30b_boot.py`(绝对路径)。
2. boot 脚本验证 boot3.img/kernel.macho/KERNEL_PREFIX,检查 worktree 与主仓根 .device.lock 均不存在后创建锁,验证 G0(lk2nd-msm8916、0.5、unlocked=yes、secure=no、efff9d92、max-download-size 以 binding img_size 动态判定),对照 baseline_allowed(526471c4... 单条目,exp-31 页),启动 usb_watch.py(240 s),download boot3.img,发出一次 boot,等待 27 s watchdog 后退出并保留 .device.lock。
3. 新进程运行 `python3 evidence/device-runs/Y35A-EXP-20261210-30B/exp30b_capture.py`(180 s fastboot 等待,最多 3 次 oem y35a panic+upload,间隔 10 s,每次 69632 B),finally 删除 .device.lock。
4. 立即 device_run_allowed=false 写回 STATE.md,运行新契约解码器(baseline=exp-30 对照页,candidate=新页,--expect-kernel-prefix [新 prefix],输出 exp30b-decode.txt 记录退出码),写 RESULT.md 与 SHA256SUMS,交独立只读裁决,ADJUDICATION+LEARN 后才设计 exp-30c。历史 exp29_analyze.py/exp30-decode.txt 与 exp-29/30/31 页不可变。

Forbidden: flash、erase、GPT 写、RPMB、eFuse、relock、adb 数据写、第二次 boot、boot 自动重试、`oem debug readq >= 0xa0000000`、修改或删除备份/LKG/账本。