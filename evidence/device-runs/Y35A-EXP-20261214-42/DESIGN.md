# exp42 设计:hfs_sysctl_register 幂等化(单变量,跳过已编号 oid)

写于 2026-12-14 06:05 CST。父候选=exp41(Y35A-EXP-20261213-41,恰一次已消费;
勘正后重解码判读 SR-INSERT-SPIN,58622 裁决函 2d92f10f/7070 B+收口 PASS 函
a3453699/7087 B+exp42 规划裁决函四前置)。状态机位置:DESIGN。
BOUND 后禁现场改判据。

## 前置完成登记(58622 exp42 规划裁决四前置)

- 前置一(值集勘正):已落 013cd8b7,五处 9 版+全链成对笔;勘正后对现有页
  55c11b52 重解码 rc0 落 SR-INSERT-SPIN(放行条件实证,取证
  unixnu-offline-scratch/exp42-correction/)。
- 前置二即本候选(幂等化单变量+新 run-plan/binding/G6/G8 全链+G0 fresh+恰一次)。
- 前置三(audit 静态基座):已落 0124840,ROOT-CAUSE-CONFIRMED。
- 前置四(白名单重裁):已完成,双次只读 staging 探针实测判等(本目录
  captures/,6/6 SUMS OK),新 baseline_allowed 单条目以实测为准(见下)。

## 假设与竞争假设

- H-IDEM(主假设):walk 内跳过已编号 oid(oid_number != OID_AUTO)后,
  hfs_sysctl_register 对 9 成员全部跳过二次注册,父链不再自环,函数返回,
  0xC5 推进到 4,挂载路径继续(0xC6 推进 vfs_mountroot 探针面)。
  依据:9 成员全部在 early 集内且全部注册(EV41 ADJUDICATION 勘误注八+
  主线二进制实证 set#656-664 NOAUTO 位全 False);「跳过已编号 oid」判据
  对 9 成员(含 allocated)全真(pristine 4903 kern_newsysctl.c
  register_oid :143/register_set :298 仅跳 NOAUTO/early_init :338,
  58622 补充源证,台账 67.240/67.241)。
- H-PARTIAL(竞争):存在未被 early 编号的链成员(number 仍 OID_AUTO),
  guard 放行其注册,若该 oid 已被其他路径链入则仍自环;判读落 SR 行族。
- H-ELSE(竞争):挂点不在重复注册,幂等化后仍停在别处;0xC5=3+游标
  组合按 exp41 SR 表如实判读,禁现场发明解释。

## 变量(唯一)

新增 order-41 行为 patch:patches/xnu/native-y35a-sysctl-idempotent-v1.patch
sha256=8bbba3e647421acb33e39a938c63f1f656e467f2f517246d9b7963352b612d1c(1069 B,
1 hunk,1 文件 bsd/hfs/hfs_vfsutils.c)。唯一行为变更:walk 内
`sysctl_register_oid(e->oid)` 调用加 guard `if (e->oid->oid_number == OID_AUTO)`。
零新增 store、零新增全局符号、零锁语义变更;exp41 S9/S10 仪器宏与游标字节
零触碰(walk 仍逐 oid 写 0xCE/0xCF 与返回标记,guard 只包住 register 调用)。
OID_AUTO 经既有 #include <sys/sysctl.h>(order-37 文件 :50)可见。
基链 0..40 与 exp41 完全一致(exp41 manifest 41 链,base 8c9411fa 钉定 blob 族,
driver pin 与 exp41 manifest 实际引用 run 49085193084 同)。
本机文件级 apply 复演(仅预演,正式 SOURCE gate 在 CI):order-37 新文件提取
-> order-40 hfs 段 CHECK_OK/APPLY_OK -> order-41 CHECK_OK/APPLY_OK/
与预期终文件 cmp 判等(round-exp42-pre2-design-20261214-0603)。

## HACK 登记(GOAL Phase A 义务)

- HACK(Y35A-SR-IDEM):本 guard 是重复注册的幂等化处置,不是消除重复注册源。
  替换计划:D1 路径证实后,在源头消除双路径之一(hfs oid 移出 linker set
  early 注册面,或移除 ctor 链 walk),对照 xnu-current 现行实现
  (REF 见下)重裁注册架构;届时本 guard 与 exp41 探针一并退役。
- HACK(Y35A-SR)(继承):exp41 order-40 观测探针仍在链上(本候选判读依赖),
  替换计划沿 exp41 原文:注册挂点裁决完成后退役。

## REF(参考检索登记)

- REF xnu-current/repo/bsd/kern/kern_newsysctl.c:206-212(2026-11-11 快照,
  2026-12-14 05:56 实读):现行 XNU 对已占用槽位直接
  panic("attempting to register a sysctl at previously registered slot"),
  即上游以显式拒绝处理重复注册;4903 无此检查是本缺陷根源。本候选取
  幂等跳过而非 panic,因 early+ctor 双注册在本移植面是结构性现状,
  panic 会把挂死换成必崩,不满足单变量推进。
- REF pristine 4903 kern_newsysctl.c register_oid :143/scan :217-223
  等号不 break/SLIST_INSERT_AFTER :224(58622 补充源证+主线 06:00 实读判等)。
- REF vendored hfs 407.30.1 core/hfs_vfsutils.c:4259/:4364(未解子项坐标,见下)。

## 仪器与判读(预注册,BOUND 后冻结)

仪器=exp41 S9/S10 原样(0xCE/0xCF/0xD0/0xD1+exp40 面 24 槽,28 槽合同)。
exp42 内核前缀必然不同:CI native run 实测后,解码器按封闭键纪律新增恰一
exp42 键(第六键),槽语义与判读表逐字继承 exp41(勘正后 9 版),禁复制旧前缀。

判读表(评估顺序固定,继承 exp41 勘正后表,零新行):
1. 仪器未生效(0xC5=3 且四新槽全零)-> INCONCLUSIVE-INSTRUMENT,先审 patch 进链。
2. M0 四槽合法性(值集 {0..9}∪{RET|k,k∈1..9},D0∈{0..5},VA 窗口,配对)。
3. 0xC5=3 -> exp41 SR 行族按表序(SR-INSERT-SPIN/SR-MAXSCAN-SPIN/SR-LOCK-WAIT/
   SR-PRE-STAGE1/SR-UNLOCK-HANG/SR-WALK-GAP(k<9)/SR-WALK-TAIL(k==9)/
   SR-CHAIN-EMPTY/SR-NOT-EFFECTIVE)。
4. 0xC5=4 -> exp40 M1 表逐字(REGISTRATION-PASSED/H1-PINNED/POST-FLUSH-HANG/
   M1-GAP 族);此时 0xCE 预期 RET|9(walk 全访问全返回标记),0xD0=5/0xD1
   停留在 early 段最后一次真实 register 的终值(guard 全跳过时 walk 不再进
   register_oid,游标不更新——此为预期形态,非仪器缺陷)。
5. 结构性不可达防御与 INCONCLUSIVE-UNLISTED 沿 exp41。

- 成功条件:0xC5=4 且 0xCE=RET|9(walk 九成员全访问全返回),0xC6 推进
  vfs_mountroot 探针面(具体落点按 exp40 M1 表如实判读,不预设 H1)。
- 失败条件:0xC5=3 落任一 SR 行(幂等化不足或另有挂点),按该行分支进入
  ADJUDICATION;禁同候选重试。
- 不可判定:仪器未生效/表外组合,按 exp41 原文。

## 必须携带的口径与未解子项(58622 裁决原文义务)

- 11 源面/9 编译面口径差:补丁面 HFS_SYSCTL 宏调用 11 处,PROC 两处
  (alloc_tracing/alloc_trace_info)在 #if HFS_MALLOC_DEBUG 守卫内
  (native-y35a-hfs-root-v1.patch :74181 开/:74337 闭),本构建未启用不发射;
  编译面=8 ctor+1 静态基座 allocated=9 链节。值集一律以编译面 9 为准。
- allocated 源级未解子项原文(EV41 ADJUDICATION 第五节,照录):
  「allocated 静态基座的源级来源未定位:vendored 参考源
  /Users/lingion_k/unixnu-ref-hfs-407.30.1/core/hfs_vfsutils.c:4259 的
  allocated 走 HFS_SYSCTL 宏(应发射 ctor),core/hfs_vfsutils.c:4364 的
  sysctl_list 是 tentative definition,无初始化语句。补丁面 :74339 同样是
  宏调用形态;全补丁面 sysctl_list 出现点仅 6 处(extern/宏两行/定义/两
  walk),无静态初始化语句。scripts/ci/vendor_hfs_core.py(294 行)只有
  journal sysctlbyname 变换,无 sysctl_list/allocated 变换。但二进制静态态
  实证:allocated 无 ctor、sysctl_list 静态头指向其链、全镜像引用恰 2 处。
  实际构建源与参考源/补丁面在 allocated 注册形态上存在差异,产生该静态
  初始化的源级语句尚未定位。此子项不阻塞 exp42 值集勘正与幂等化(二者只
  依赖二进制实证链)。」58622 已同意不阻塞,本候选如实携带。

## 设备合同

- 恰一次 boot;27s watchdog 观察窗+capture 独立进程沿 exp40/41 口径;
  同输入禁重试;nonce 由新 run-plan 绑定;G0 fresh。
- 新鲜性基线=前置四实测:baseline_allowed 单条目
  55c11b52d0854e505270d9b7519629b36c5e8a08ced82726b7c931b5f1ede218
  (captures/baseline-decision.json,双探针 byte_equal=true);
  pre-boot 页判等该白名单,新候选页 sha 必然不同。
- Forbidden 全保留:flash/erase/GPT 写/RPMB/eFuse/relock/adb 数据写/
  第二次 boot/boot 自动重试/oem debug read readq >= 0xa0000000/
  修改删除备份 LKG 账本。
- 正式构建/链接/门禁/打包/probe/哈希闭包只在 GitHub Actions;
  本机 apply 复演仅预演(本文件变量节已登记)。

## 失败后的下一条离线动作

按判读表分支各自的下一步;若 INCONCLUSIVE,并行推进 allocated 源级语句
定位(构建源差异)与参考检索(hfs kext 注册序)两项,禁原地重复。

## 后续链(本文件不预填任何实测值)

SOURCE(精确源树 apply --check,CI)→ BUILD(dispatch unixnu-native-build,
exp42 manifest=exp41 41 链+order-41)→ LINKED-GATE → PACKAGE-GATE →
PROBE-GATE → RUN-PLAN(新计划绑定全部 gate SHA)→ G0 fresh → RUN(恰一次)
→ ADJUDICATION(独立执行体)→ LEARN。

勘误注(2026-12-14 15:35 CST G3 回填批,driver pin 口径;58622 裁决措辞照录):DESIGN :43 原文写 driver pin 与 exp41 manifest 实际引用 run 49085193084 同。实测 exp42 manifest 引用重建 run 49178406474(head 33dacb75,2026-12-13T23:26:28Z)。两 run 的 QcomSdcard/QcomSdcc 八关键键(object_sha256/object_size/source_sha256/source_files/xnu_commit/iostorage_commit/force_load/required_symbols)逐项判等(58622 与主线双端程序化),payload byte-equal,差异仅 ci_provenance/compile_report/driver_manifest_sha256 报告面。单变量声明不受影响;本注不改冻结判据面。原文保留,以本注为准。