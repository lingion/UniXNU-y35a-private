# exp43 设计:pthread shim NULL 守卫(单变量)+挂点窗两点游标+irq 上界计数槽

写于 2026-12-15 03:50 CST。父候选=exp42(Y35A-EXP-20261214-42,恰一次已消费;
58622 验收函 03:25 收讫,四侧全 PASS+CI 双绿闭案,定性 REGISTER-PASS+
MOUNTROOT-PASS+POST-MOUNT-DATA-ABORT)。方向依据=58622 三问裁决第 5 条
(EV42 ADJUDICATION 勘正注记一第 5 条照录):主轴=panic 归因(CI 侧 kernel
UUID 1995981C-056A-3B6E-A366-34D4AA848BD6 配对符号化 pc/lr,far=0x40 函数与
字段定位;挂点窗=mountroot 成功后 launchd 前,按 M1-GAP
法加两点游标;窗内 remount 事实按 58622 五点裁决第五点勘正,见判读表
行 7 与 ASCII 节:窗内无 remount 调用,remount-rw 预期在 launchd 后
用户态);副轴=ronly 语义复核+irq 上界计数槽。状态机位置:DESIGN。
BOUND 后禁现场改判据。

勘正批注记(2026-12-15 04:52 CST):本稿按 58622 exp43 DESIGN 五点裁决
(04:45 到达)修订。主线对裁决全部坐标与事实断言逐点独立实测后照单落地,
实测真源=exp43-prep 独立 clone(source_ref 494ffe1c pristine 经 git show
直读;42 链态=本地复演基线 d5e42a26;44 链态=两草稿已 apply 态)。
行号统一标注坐标系:pristine=494ffe1c 原树;42chain=exp42 42 补丁链后;
44chain=42 链+order-42/43 两草稿后。语义锚为权威,行号仅辅助。
原稿「exp25-scratch :330-353」引用经实测系已打补丁树非 pristine,
本批 REF 节勘正,原引用作废。

## 前置完成登记(符号化离线预演,正式证据留 CI)

主线 2026-12-15 03:39-03:47 离线预演(取证目录
unixnu-offline-scratch/exp43-symbolize-49185493956/,下载物与脚本分离):

1. 实物配对:run 49185493956 artifact 16706636245
   unixnu-native-kernel-candidate(zip sha256
   ae70946ab0df8e7eaec845b7ed32f95def575c03f6b93a01eb686cb692fefb4d,
   4860694 B)解包得 mach.development.t7001.unstripped(13434992 B),
   LC_UUID 实读=1995981C-056A-3B6E-A366-34D4AA848BD6,与 exp42 panic 页
   判等。本地旧目录 exp42-build-49174127143 同名文件 LC_UUID=
   811E0ACC-51AB-30ED-BA45-02F1198D8B45 不配(退役 run),弃用。
2. slide=0 判等:__TEXT vmaddr 0xfffffff007004000,panic 页寄存器/回溯
   地址全部直落符号区间,零 slide。
3. 全帧符号化(nm 最近符号法,41123 符号):
   pc 0xfffffff00751d188 = _pth_proc_hashinit+0x8;
   lr 0xfffffff0075a5bbc = _forkproc+0x57c(调用边实锤:
   0xfffffff0075a5bb8 bl _pth_proc_hashinit,lr 恰为下一指令);
   回溯链 _cloneproc+0x34 -> _bsd_init+0xfac ->
   _kernel_bootstrap_thread+0x4f4 -> _Call_continuation+0x34;
   panic 面 _panic+0x30/_panic_trap_to_debugger/_sleh_synchronous 族。
4. 崩溃指令(llvm-objdump 窗口反汇编):
   _pth_proc_hashinit: adrp x8, 0xfffffff00780e000;
   ldr x8, [x8, #776](即全局 _pthread_functions@0xfffffff00780e308,
   nm 实测);ldr x1, [x8, #64]; br x1。
   panic 现场 x1=0(x8 读出 NULL),far=0x40=64 恰为
   struct pthread_functions_s.pth_proc_hashinit 字段偏移
   (bsd/sys/pthread_shims.h :66 起:version int 0x0+pad,
   pthread_init 0x8,六个 unused 槽 0x10..0x38,pth_proc_hashinit 0x40,
   pth_proc_hashdelete 0x48)。esr=0x96000005 数据中止同级 EL1 读,
   三层证据(反汇编指令+全局符号+源级布局)闭环。
5. 源级调用链(坐标系=42chain):kern_fork.c :1421 forkproc 内
   pth_proc_hashinit(child_proc) 无守卫直调;pthread_shims.c :350-352
   (42chain)同样无守卫;Phase-A HACK
   (native-y35a-pthread-kpi-probe-v1.patch,order-21)只护了
   pthread_init(42chain :340 NULL 分支返回+TMARK 0x52),未护
   hashinit/hashdelete。
   本内核无 pthread kext,pthread_functions 恒 NULL(exp42 页 0x52 槽
   命中实录)。

以上为主机验证预演;正式符号化证据在 CI 侧对同一 artifact 复跑
(nm+llvm-objdump 同参数),随 BUILD 门禁留档。

## 假设与竞争假设

- H-PTH-GUARD(主假设):pth_proc_hashinit/pth_proc_hashdelete 加
  NULL 守卫(pthread_functions==NULL 时记录 marker 后返回)后,
  bsdinit_task 的 cloneproc->forkproc 路径越过本崩溃点,boot 推进到
  下一真实阻塞点或 launchd;0xC2 命中(hashinit NULL 分支实走),
  游标 B(0xD3)置位,no panic。依据:上文三层证据闭环+
  pthread_init 同型守卫先例(order-21,exp42 实证越过了 :899 调用点)。
- H-NEXT-BLOCKER(竞争一):守卫后 forkproc 继续,窗口内或
  load_init_program 路径存在下一个 NULL/缺失依赖阻塞;游标 A/B
  组合+新 panic 页(如有)按符号化流程归因,禁现场发明解释。
- H-ELSE(竞争二):守卫不足以越过(如 forkproc 后续还有
  pthread 依赖);0xC2 命中但 0xD3 不置位,按 M1-GAP 法读窗内位置。

## 变量(唯一行为变更)+观测面(零行为变更,分列登记)

行为 patch(新增 order-42):
patches/xnu/native-y35a-pthread-shim-null-guard-v1.patch,
1 文件 bsd/pthread/pthread_shims.c,2 hunk:
pth_proc_hashinit 与 pth_proc_hashdelete 各加
`if (!pthread_functions) { Y35A_TMARK(0xC2/0xC9); return; }`。
TMARK 宏由 order-21 已在同文件定义,零新 include。
零锁语义变更、零新全局符号;既有仪器槽字节零触碰。
patch sha256/字节数已按落地批落库文件实测回填(2026-12-15 05:25):
order-42 = 5523bd57f8d5a92b1c597e8dd370f99e4e7d3ef1749d16ae4daa6d93ad7fc4ad
(1369 B,单 diff hunk 区);order-43 =
e4c64bfb573327111d300af1d51f97a1dad33d2299fa0f6f0e7859de77fb5334
(2402 B,2 hunk);两值与离线复演草稿逐字节判等,组合件
f30163191bcd1de49601d45141261cbdef2226300c45ab8f6de6dc8cc8a112a9
(3771 B,43 先 42 后串接序)。

观测 patch(新增 order-43,纯 store,零行为变更):
patches/xnu/native-y35a-launchd-window-probe-v1.patch,
1 文件 bsd/kern/bsd_init.c(原稿写「2 文件」系把 irq 快照列为第二项,
实物同文件,按 58622 裁决第五点勘正为 1 文件两处):
1. 游标 A=bsd_utaskbootstrap 调用前 store 0xD2;游标 B=cloneproc
   返回后 initproc=proc_find(1) 取用前 store 0xD3。
   坐标勘正(58622 裁决第五点,原稿 :1155/:1281 两坐标均不中:
   42chain :1155 实为 #endif DEVFS 邻域,:1281 实为 ut 声明邻域):
   真坐标(语义锚为权威)——
   pristine:调用 :1025;cloneproc :1137;proc_find :1140。
   42chain:调用 :1162;bsd_utaskbootstrap 定义 :1278;cloneproc :1287;
   proc_find :1290。
   44chain(两草稿已 apply,坐标系=勘正修订后 order-43 草稿
   sha e4c64bfb):游标 A store :1174;调用 :1184;cloneproc :1309;
   游标 B store :1321;proc_find :1332。
   (修订前草稿 dae15568 坐标系为 :1171/:1181/:1306/:1318/:1329,
   注释勘正加 3 行整体后移,旧坐标仅作留痕,以本行新值为准。)
   BMARK 宏同文件既有(order-23),复用其 store 形态。
2. irq 上界计数槽:同文件游标 A/B 两点各读一次既有 0x86 槽
   (rtclock_intr count)与 0x8E 槽(latest rtclock timestamp)快照,
   A 点快照存 0xD4/0xD5,B 点快照存 0xD6/0xD7(真空位实测,
   见下选位登记)。判读用差分速率复核 35817.6Hz 是稳态还是瞬态;
   上界条款:速率>100000 Hz 或 count 差分>1000000 时只登记观察项
   SATURATED-IRQ,禁归因 panic(58622 裁决:35.8kHz 实测真,
   非阻断观察项,禁单变量归因)。

选位登记(全空位三重交集实测,2026-12-15 03:45-03:50,含全形复核勘正):
候选=解码器无键槽 ∩ 全补丁面无任何 store 宏形态占用(含 Y35A_ 全宏族
与 ARMDT_TMARK,含三目表达式两臂)∩ 非保留槽。
本候选用:0xC2(hashinit NULL 命中)/0xC9(hashdelete NULL 命中)/
0xD2(游标 A)/0xD3(游标 B)/0xD4(A 点 0x86 快照)/0xD5(A 点 0x8E
快照)/0xD6(B 点 0x86 快照)/0xD7(B 点 0x8E 快照),共 8 新槽。
勘正留痕:初稿曾选 0x17/0x18 作 B 点快照,03:49 全形复核发现
0x17-0x22 全族已被 ARMDT_TMARK 占用(native-y35a-armdt-platform-
builtin-v1.patch :237/:248/:254/:269/:272/:320/:323/:335/:337,
含三目两臂 0x19/0x18、0x1B/0x1A、0x20/0x1F),该族解码器无键但
补丁面已占,不可用;改选 0xD6/0xD7(03:50 双口径零占用确认:
marker 形态零命中+解码器 D6-DF 键零)。
0x4D/0x4E/0x4F 系 exp30b 已占(解码器 :681-683),0x61-0x64 系 exp30
已占(:41-44),同样不可用;0xC0 保留金丝雀不动。

基链 0..41 与 exp42 完全一致(exp42 manifest 42 链,source_ref
494ffe1c29d37ca720c37328feb83069c9641b67,driver pin 沿 exp42 勘误注
run 49178406474 口径)。exp43 manifest=44 链(42+order-42+order-43)。
本机文件级 apply 复演仅预演,正式 SOURCE gate 在 CI(patch 落地批做)。

## HACK 登记(GOAL Phase A 义务)

- HACK(Y35A-PTH-GUARD):本守卫是 NULL 分发表的跳过处置,不是提供
  pthread 功能。launchd 及其子进程一旦真正调用 bsdthread_create/
  psynch 族 syscall 仍会 NULL 解引用(shims 各 syscall 桩无守卫)。
  替换计划:Phase B 引入真实 pthread kext 注册(或内核内置
  pthread 实现),届时本守卫与 order-21 探针一并退役。本候选
  判读面已预注册该形态(见判读表行 5)。
- HACK(Y35A-PHASE-A)(继承):order-21 pthread_init NULL 守卫仍在链
  (本候选判读依赖 0x52 槽),替换计划沿其原文。
- HACK(Y35A-SR-IDEM)(继承):order-41 幂等化守卫仍在链,替换计划沿
  exp42 DESIGN 原文。

## REF(参考检索登记)

- REF pristine 4903 pthread_shims.c :313-332(坐标勘正,2026-12-15
  04:46 CST 主线 git show 494ffe1c 直读复核;58622 裁决第五点给出的
  :313-332 实测成立;原稿「:330-353」引自 exp25-scratch,该副本经
  04:45 实测系已打补丁树非 pristine,原引用作废):
  pristine :313 void/:314 pthread_init 定义/:316-318 原版对 NULL 直接
  panic("pthread kernel extension not loaded");:323 pth_proc_hashinit
  /:329 pth_proc_hashdelete 原版无任何检查——上游假设 kext 必在,
  本移植面无 kext 是结构性现状,守卫是 Phase A 唯一不引入新依赖的
  推进方式,与 order-21 先例同型。
- REF bsd/sys/pthread_shims.h :64-81(2026-12-15 03:44 实读):
  PTHREAD_FUNCTIONS_TABLE_VERSION 1,字段布局给出 far=0x40 的
  源级解释;PTHREAD_SHIMS_VERSION 面若 Phase B 注册须版本判等。
- REF kern_fork.c :1421/:1070 与 kern_exit.c :1194/:2706(03:44 实读):
  hashinit 调用点恰 1 处(forkproc),hashdelete 调用点 3 处
  (kern_fork 错误回退+kern_exit 两处)——守卫须两函数都加,
  否则 exit 路径同型崩溃只是换个位置。

## 仪器与判读(预注册,BOUND 后冻结)

仪器=exp42 28 槽合同原样继承+8 新槽(0xC2/0xC9/0xD2/0xD3/0xD4/0xD5/
0xD6/0xD7),共 36 槽。exp43 内核前缀必然不同:CI native run 实测后,
解码器按封闭键纪律新增恰一 exp43 键(第七键),新槽语义以本文件+
order-42/43 补丁 sha 为真源;exp40/41 冻结表零触碰,exp43 合同独立行。

判读表(评估顺序固定):
1. 仪器未生效(0xC5=3 且 SR 四槽全零,或 0x52 不命中)->
   INCONCLUSIVE-INSTRUMENT,先审 patch 进链。
   注(58622 裁决第三点非阻断小注采纳):0x52 系 order-21 pthread_init
   探针槽,不在 exp42 28 槽合同元组内,此处引用身份=辅助槽(合同外),
   合同本体仍是 28+8=36 槽,不因本行引用扩合同。
2. M0 值集合法性沿 exp41 勘正后表(含 M0-7 勘正 cb<6 口径);
   新槽值集:0xC2/0xC9/0xD2/0xD3 命中值=槽号自身(marker 语义),
   未命中=0;0xD4/0xD5/0xD6/0xD7 为快照值,合法性=单调性
   (B 点 0x86 快照>=A 点 0x86 快照;时间戳同理),违例=仪器矛盾 rc3。
3. panic 页出现-> M0-2 拦,符号化流程(本节前置登记的 CI 侧方法)
   归因新 pc/lr;0xC2/游标组合给出窗口位置,禁双变量归因。
4. 无 panic 且 0xC2 命中且 0xD2/0xD3 均置位-> 主假设实证,
   REGISTER-PASS+MOUNTROOT-PASS+PTH-GUARD-PASS,boot 终态按
   下一阻塞点如实判读(launchd 起否/新挂点/看门狗,均如实登记)。
5. 无 panic 但出现 bsdthread/psynch 族 NULL 崩溃形态(pc 落
   shims syscall 桩)或 launchd 反复重启-> HACK(Y35A-PTH-GUARD)
   预注册形态,定性 PTH-KEXT-REQUIRED,转 Phase B 立项,不算仪器缺陷。
6. 0xC2 命中但 0xD3 不置位且无 panic-> M1-GAP 法:挂点在
   A 与 B 之间,含 bsd_utaskbootstrap 前后段与 cloneproc 内部
   (58622 裁决第四点非阻断放宽采纳,原稿「cloneproc 内部」过窄),
   游标 A 已置位则窗内后段,按 exp40 M1 表族延伸,
   INCONCLUSIVE-UNLISTED 兜底沿 exp41。
7. irq 差分速率复核:rate=(B 点 count-A 点 count)/(B 点时间戳-
   A 点时间戳)换算 Hz;同上界条款,超界只登记 SATURATED-IRQ
   观察项。换算分母冻结(58622 裁决第四点(a),BOUND 前预登记):
   0x8E 槽存 mach_absolute_time 刻度非秒,Hz=delta_count*
   19200000/delta_ticks;分母常数 19200000(19.2 MHz)依据链
   (58622 复验裁决第四点勘正,2026-12-15 05:23-05:24 主线逐点独立
   实测后照单落地;原稿引「osfmk/arm/rtclock.c『fixed 19.2 MHz
   architected counter』注释」系溯源错标——该句为
   native-y35a-exp30-instrumentation-v1.patch :67 补丁新增注释,
   pristine 494ffe1c 无此文,原引用作废留痕):
   (a) 器件实测真源:docs/board/y35a-facts.md :16 CNTFRQ_EL0=
   0x124f800(=19200000,换算判等)+patches/xnu4570/
   0001-y35a-board.patch :122-123「CNTFRQ_EL0 = 19.2MHz
   (measured)」(:35 板卡注释同源);
   (b) 运行时生效链(冻结硬依据):scripts/y35a/make_adt.py :42
   向 ADT cpu0 节点打包 ('timebase-frequency',
   struct.pack('<I',19200000))→pristine
   pexpert/arm/pe_identify_machine.c :127-137 DT
   timebase-frequency 属性覆盖(:110 默认 24000000 被覆盖)→
   :139 dec_clock_rate_hz 同值——19200000 是本移植面 ADT 实际
   注入的内核 timebase,非注释宣称;
   (c) ml_get_timebase 实现:osfmk/arm64/machine_routines.c
   :1612-1615 =ml_get_hwclock()+cpu_base_timebase(arm64 目录
   前缀精确化;osfmk/arm 同名文件仅 1202 行,原稿不带目录系
   歧义,勘正);
   (d) 解码器既有 TIMER_FREQ_HZ=19_200_000
   (scripts/y35a/decode_y35a_page.py :25,:436 hz 换算同型先例)。
   本常数随本稿 BOUND 冻结,现场禁改。
   ronly 副轴:0xCC==1+0xCB==7 按勘正后判读表为合法终态。
   remount 括注勘正(58622 裁决第四点(b)+第五点,原稿「复核 root
   remount 链是否在本窗口内发生(游标 A 前)」撤回):窗口事实经主线
   04:45-04:52 独立实测——[mountroot 成功,游标 A] 段无 remount 调用;
   mountroot_post_hook 声明 bsd_init.c :466,全树+全 patches grep
   赋值零命中(恒 NULL),调用点 :1191-1192(44chain,修订后草稿
   坐标系)在游标 B 之后,
   本移植面永不执行;remount-rw 预期发生在 launchd 之后的用户态,
   不在本观测窗内。本行只如实登记 ronly 终态,不设新行为变量,
   不再以「窗内 remount 链」为判读输入。

- 成功条件:行 4(PTH-GUARD-PASS+双游标置位+no panic)。
- 失败条件:行 3/5/6 各自分支进入 ADJUDICATION;禁同候选重试。
- 不可判定:行 1/表外组合,沿 exp41 原文。

## 挂点窗 ASCII 布局(不变量口径,双线程标注)

勘正(58622 裁决第五点):原稿单线程画法把 load_init_program 画在
游标 B 直后,不确。实物(44chain 实读,修订后草稿坐标系):
bsd_utaskbootstrap 内 cloneproc 派生新线程,该线程走
bsdinit_task(:1207)->load_init_program(:1235);原线程在游标 B
与 initproc 取用后走到 task_clear_return_wait(:1348)才放行新线程。
故 B 先于 launchd
经此放行边成立,load_init_program 不在原线程时间轴上。
窗内 remount 表述同步撤改(判读表行 7 勘正同源)。

```
exp43 观测窗(顺序永远如下,游标随 boot 推进递增)

原线程(kernel_bootstrap_thread -> bsd_init)
────────────────────────────────────────────
vfs_mountroot 返回 0(0x67 置位,0xC6=8)
  |
  [窗内:bsd_init 后段;无 remount 调用,mountroot_post_hook
   恒 NULL 且其调用点在 B 之后,remount-rw 预期在 launchd 后用户态]
  |
游标 A(0xD2 置位;同点快照 0x86->0xD4,0x8E->0xD5)
  |
bsd_utaskbootstrap 调用
  |
  cloneproc -> forkproc
  |             |
  |             pth_proc_hashinit:NULL 守卫
  |               命中 -> 0xC2 置位,跳过 kext 调用
  |               未命中(表非 NULL)-> 原路调用
  |             (cloneproc 派生新线程 T2,初始处于 return wait)
  |
cloneproc 返回
  |
游标 B(0xD3 置位;同点快照 0x86->0xD6,0x8E->0xD7)
  |
initproc = proc_find(1) 取用
  |
task_clear_return_wait(T2)  ── 放行边 ──┐
                                        |
新线程 T2(bsdinit_task)               |
────────────────────────────────────    ▼
bsdinit_task 开跑(仅在被放行后)
  |
load_init_program(launchd 路径,在 T2 上,永远晚于游标 B)
```

不变量:0xD2 置位永远先于 0xD3;0xC2 若置位,其时点永远落在
A 与 B 之间;B 点快照值永远>=A 点快照值(单调);游标 B 永远先于
放行边,load_init_program 永远在放行边之后(T2 上)。

## 必须携带的口径与未解子项

- allocated 源级初始化语句未定位(EV41 ADJUDICATION 第五节原文,
  58622 已同意不阻塞),本候选继续如实携带。
- M6 :319/criteria :101 ronly 盲区开放项(RULING-M0-7-ERRATUM 第四节)
  已闭(勘正,原稿写作时点 03:50 未见 03:40 M6 裁函,「待裁决」句作废):
  58622 M6 裁决已照单落地为修码批 commit
  763dc1045c2bd1f4edffb84ecb8ab8798bbbc954(decoder/gen 同笔豁免
  cc==1 且 cb==7,红绿契约+57 页依赖面审计),勘误依据=
  RULING-M6-RONLY-ERRATUM.md(含第六节闭合注记,销账批
  2e1ee749f6ce44195a6a84d33e0dc1e0081ce36a)。本候选判读表行 7 沿
  勘正后口径,非预支。
- exp42 恰一次已消费(boot OKAY wall=2026-12-14T18:08:26Z),
  历史证据零改写;12-15 日窗已用 1/100。
- 551 vs 552 行数口径分歧照录非阻断(勘正注记二第 4 条)。

## 设备合同

- 恰一次 boot;27s watchdog 观察窗+capture 独立进程沿 exp40/41/42
  口径;同输入禁重试;nonce 由新 run-plan 绑定;G0 fresh。
- 新鲜性基线沿 exp42 前置四实测:baseline_allowed 单条目
  55c11b52d0854e505270d9b7519629b36c5e8a08ced82726b7c931b5f1ede218;
  pre-boot 页判等该白名单,新候选页 sha 必然不同。
- Forbidden 全保留:flash/erase/GPT 写/RPMB/eFuse/relock/adb 数据写/
  第二次 boot/boot 自动重试/oem debug read readq >= 0xa0000000/
  修改删除备份 LKG 账本。
- 正式构建/链接/门禁/打包/probe/哈希闭包只在 GitHub Actions;
  本机 apply 复演与符号化预演仅预演(本文件前置节已登记)。
- 12-15 日函条款沿 12-14 函:当日至少 100 次不同产物启动目标,
  机械门禁全自动保留,恰一次 boot 纪律不变。

## 失败后的下一条离线动作

按判读表分支各自的下一步;行 5(PTH-KEXT-REQUIRED)则并行推进
pthread kext 参考实现检索(xnu-current libpthread kext 面)与
内置化可行性评估;行 3 新 panic 则同法符号化归因;禁原地重复。

## 后续链(本文件不预填任何实测值)

SOURCE(精确源树 apply --check,CI)→ BUILD(dispatch unixnu-native-build,
exp43 manifest=exp42 42 链+order-42+order-43=44 链)→ LINKED-GATE →
PACKAGE-GATE → PROBE-GATE → RUN-PLAN(新计划绑定全部 gate SHA)→
G6 → G8 → G0 fresh → RUN(恰一次)→ ADJUDICATION(独立执行体)→ LEARN。

本稿为 DESIGN 草案,送 58622 验后按裁决修订;patch 落地批回填
order-42/43 sha 与本机 apply 复演记录,BOUND 前冻结判读表。

## 勘正(2026-12-15,RULING-EXP43-ROW2-DEFAULT-B)

判读表行 2 单调性条款原文未限定游标状态,与行 6 窗口形态存在读法歧义。勘正:快照单调性 B>=A(0xD6>=0xD4,0xD7>=0xD5)仅在双侧游标均已写入(0xD2/0xD3 均置位)时约束;游标 B 未写入时 B 快照缺省 0 属行 6 窗口形态(挂点在 A 与 B 之间),不构成仪器矛盾。解码器实现自 exp43 建批即以双游标守卫落地(decode_y35a_page.py adjudicate_exp43),本勘正使预注册文本与实现一致,判读语义零变化。显式契约用例:tests/test_y35a_exp43_decoder_key.py test_row2_default_b_snapshots_not_monotonic_violation(删守卫变异体红,真解码器绿)。

## 勘正(2026-12-15,RULING-EXP43-ROW5-REACHABILITY)

判读表行 5「无 panic」冠词使 panic 子形态永不可达:pc 落 shims syscall 桩的 NULL 崩溃必产 Kernel data abort panic 页,行 3 M0-2 先拦。勘正将行 5 拆两子形态:
- 5a:panic 页+Kernel data abort+pc 落 shims syscall 桩区间 -> PTH-KEXT-REQUIRED,系行 3 M0-2 拦的显式子分类(fails 原样保留,rc3 保持禁第二次 boot,status token 特判印 PTH-KEXT-REQUIRED);页级可达,HACK(Y35A-PTH-GUARD)预注册形态,定性 pthread kext 缺失,转 Phase B 立项。
- 5b:无 panic 的 launchd 反复重启 -> 多窗 ADJUDICATION 层判读,页内不发明判据。
行 3 交叉引用:pc 落桩区间时 M0-2 归因细化为 PTH-KEXT-REQUIRED 子分类,符号化流程不变。
桩区间钉值 [0xfffffff00751d1f0, 0xfffffff00751d5c4)(nm -n 预演口径:_bsdthread_create 起至 _kdp_pthread_find_owner 前;正式 CI 复核 PENDING,照符号化预演先例登记)。fchdir/chdir 另址不纳入(原文只收 bsdthread/psynch 族,不扩义)。
显式契约用例:tests/test_y35a_exp43_decoder_key.py test_row5a_data_abort_pc_in_stub_range_pth_kext_required(正例,删识别臂变异红)+test_row5a_data_abort_pc_outside_stub_range_stays_m0_2(区间外反例防扩义)+test_row5_explicit_panic_without_abort_stays_inconclusive(exp15 形态)。

## 勘正(2026-12-15,RULING-EXP43-ORDER42-HUNK-COUNT)

「变量」节 order-42 段原文「1 文件 bsd/pthread/pthread_shims.c,2 hunk」措辞有误:order-42 patch 实物(sha 5523bd57f8d5a92b1c597e8dd370f99e4e7d3ef1749d16ae4daa6d93ad7fc4ad,1369 B)只有一个 diff hunk(@@ -349,12 +349,36 @@ pthread_init(void)),hunk 内含 pth_proc_hashinit 与 pth_proc_hashdelete 两处守卫插入(TMARK 0xC2/0xC9)。勘正:「2 hunk」应读作「单 hunk 内两处守卫插入」,与同节后文「(1369 B,单 diff hunk 区)」一致;守卫语义、TMARK 槽位、patch 字节零变化。对照 order-43(2402 B)确为 2 hunk,原文该值无误。发现归属:守护线 10.1148 批 DESIGN hunk 数指控,主线实物复核成立(2026-12-15 06:00 UTC / 14:00 CST)。