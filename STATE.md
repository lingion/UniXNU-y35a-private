# UniXNU Y35A 状态

更新时间:2026-12-15 02:25+08:00。exp42 恰一次 RUN 收口批(本批):G8 两笔(批一 8fc542c0
n1122+n647 双绿/批二 483c4543 n1124+n648 双绿)后 02:08 CST 恰一次 boot
(12-15 日窗口第 1 次,已用 1/100),boot OKAY wall=2026-12-14T18:08:26Z,download 1.8s,
27s watchdog 无 re-enumeration,usb-watch 2.1s removed/35.8s added 回 fastboot;
capture attempt 1 取页 69632 B sha 9a7ce7a3(prefix 7566d8da 判等,KNUF-paniclog);
30.09s dra=false 原子回写 landed,锁 started 18:08:24Z/ended 18:09:29Z 已回收。
decode rc=3 机器判读 INCONCLUSIVE-INSTRUMENT(M0-2 panic 页+M0-7 阶梯矛盾);
主线事实判读=注册面全过(0xC5=4/0xCE=RET|9,exp41 SR-INSERT-SPIN 未复现)+
mountroot 成功(0xC6=8/0x67 真/CB=7)+其后真实 Kernel data abort
(pc=0xfffffff00751d188 far=0x40,launchd 前);值集缺口(0xCC=1 ronly 形态)与
panic 归因交 58622 裁决(02:12/02:13 两函已发)。RESULT.md/ADJUDICATION.md+
十一件 RUN 证据入 EV42(SUMS 23->34),互锁重钉同笔。恰一次合同已消费,
禁同候选重试;dra=false,日窗口 1/100。
下一步:58622 裁决回收->exp43 方向(panic 符号化 CI 侧 UUID 配对+ronly 挂载
flags 溯源)->新候选+新计划+全门禁+G0。

## 历史状态段落(RUN 收口批前原文):

更新时间:2026-12-14T09:17:00+08:00。第六键 m42 勘正成对批(本批):
ec50b84c6be18bbae423e0b8d3cde0c11d5db08b 已 push 双侧判等(10 件 83+/33-,
rebase 自 120a932,中间值作废);EXP42_KERNEL_PREFIX=7566d8da7f2f9c03
重绑 m42 native run 49185493956(head 9de27909,manifest pin 892f22cf),
旧前缀 f32de9dbc3a9f201 退役入禁复用集;新旧 kernel 字节差 1659 B 全为
构建元数据,__TEXT_EXEC 与数据段逐字节判等,槽集继承不变。decoder 新终值
b5d6dfaa/59022 B,三 binding 3e9626e1/b5203839/05227795,三 SUMS 13/21/20 OK;
RED 6F3P->GREEN 9P,commit 后连锁 784P+804 subtests,rebase 后六文件 450P。
GATE-001b 加固已落库 67124b51(四修法+G0-FRESH-PASS 互锁,39P,run939 绿),
58622 重签函已发等回音。validation run 49190472570(head ec50b84c)
in_progress,守望 b118c4b7t。设备零动作,dra=false,exp42 恰一次合同未消费,
日窗口 1/100。
下一步:run 收讫->MINOR-DOC-GLUE 独立笔->exp42 LINKED-GATE->PACKAGE(G3
确认 kernel.macho+boot3.img 嵌入前缀==7566d8da7f2f9c03)->PROBE->新 BOUND
run-plan(baseline_allowed=55c11b52)->G6 三方 READY->G8 两写(58622 重签后)
->G0 fresh->恰一次 RUN。

## 历史状态段落(第六键成对批原文):
更新时间:2026-12-14T08:30:00+08:00。第六键成对笔(本批):b8ea6cd76f9a981e013a504b7c99c9a00601bc12
已 push 双侧判等(18 件 381+/61-,中间值 d7156202/cf94a4e0 未推即作废);
EXP42_KERNEL_PREFIX=f32de9dbc3a9f201 单点常量+PAGE_CONTRACTS 恰六键,
槽集逐字继承 exp41,零新判读行;decoder 新终值 ef6ac809/58625 B,三 binding
00503912/e10063a2/09f454ba count 63->64,三 SUMS 13/21/20 OK;RED 7F2P->
GREEN 9P,连锁 824P+941 subtests,rebase 后动态腿 479P+573 subtests。
e9ca51e4 三 run(49180656927/932/49180657011)全绿收讫,producer 重绑收口。
新 run validation 49185164988+package 49185164912 in_progress,守望 bts6bt6go;
审计线预告+更正函已发,核验方领判真+冻结复算+RED 复演。设备零动作,
dra=false,exp42 恰一次合同未消费,日窗口 1/100。
下一步:新 run 收讫->以最新落库态 dispatch exp42 native build(m42 重派,
driver run 49178406474)->LINKED-GATE->PACKAGE->PROBE->新 BOUND run-plan
(baseline_allowed=55c11b52)->G6/G8->G0 fresh->恰一次 RUN;GATE-001 重签等待。


## 历史状态段落(exp42 前置二第一批原文):
更新时间:2026-12-14T06:15:00+08:00。exp42 前置二第一批(本批):四件
commit 08bba9c552e2661e54f6a472ca96c069fbb1bfc2 已 push 判等 TRUE
(order-41 幂等补丁 8bbba3e6/1069 B+exp42 manifest 3a29f528/42 链+EV42
DESIGN 27c97087/136 行+SUMS 7/7 OK,06:14 新鲜复算全等);native build
run 49170641775(head 08bba9c)已 dispatch,守望 b7n2lw2kt 盯;本机
apply 复演三段 CHECK_OK/APPLY_OK/FILE-EQUAL(仅预演)。核验线 06:12
回执:08bba9c 判真四件 blob 全等,run892 99s success,package628 success,
3d1acde 判真落账 10.669。设备零动作,dra=false,日窗口 1/100。
下一步:build 收讫->kernel sha256/前缀实测->解码器第六键+gates/binding
派生->新 run-plan/G0 fresh/恰一次;GATE-001 重签等待。

## 历史状态段落(exp42 前置四完成原文):
更新时间:2026-12-14T05:52:00+08:00。exp42 前置四完成(本批):双次只读
staging 探针(协议照 exp41 P4 同源)实测判等,probe1/probe2 sha256 全等
55c11b52d0854e505270d9b7519629b36c5e8a08ced82726b7c931b5f1ede218(69632 B),
五 getvar 判等,零写入零 boot;新 baseline_allowed 单条目以实测为准,
五件+baseline-decision.json 落 EV42(evidence/device-runs/Y35A-EXP-20261214-42)
与 SUMS 同批 6/6 OK;commit 6435d17 已 push 判等 TRUE。exp41 两 MINOR 勘误批
(65df188)+收口(0e2ccc9)审计线已判真;run884/885/886 全 success。
下一步:exp42 前置二(幂等化单变量候选+新 DESIGN/run-plan/binding/G6/G8
全链+G0 fresh+恰一次);GATE-001 重签等待;设备 boot 零动作,dra=false。

## 历史状态段落(exp41 收口 PASS+两 MINOR 勘误批原文):
更新时间:2026-12-14T05:42:00+08:00。exp41 收口 PASS+两 MINOR 勘误批(本批):
58622 收口 PASS 函 a3453699/7087 B 实物判等收讫;两 MINOR 独立核验判真
(:117 路径 scripts/ci->scripts/y35a;§2.4 hfs 9 成员全部在 early 集内,
468a4f48 二进制实证 set#656-664 NOAUTO 全 False);勘误注第八节文末追加
(ADJUDICATION 67e67999->cd0a856e/10546 B,历史原句零改写),EV41 SUMS :1
同笔重钉,勘误 commit 160ae17;243ea56 三 run 全部 success(882/625/227,
gh api 独立复核 headSha 判等);exp42 裁决函收讫含新增第四前置(白名单重裁,
双次只读 staging 探针实测判等,预期 55c11b52 以实测为准)。设备零动作,
dra=false 保持,当日队列 1/100。下一步:exp42 前置四(只读探针)+前置二
(幂等化单变量候选+新 run-plan/binding/G6/G8/G0 全链);GATE-001 重签等待。

## 历史状态段落(exp42 前置一勘正批原文):
更新时间:2026-12-14T05:32:00+08:00。exp42 前置一勘正批(本批,三 commit 已
rebase 到远端尖 b03604a 之上:勘正 cfebf78/audit 补项 17ad679/GATE-001 a3f9a35;
58622 裁决函最终版 sha256 2d92f10f/7070 B 实物判等收讫,勘正上界 9 版为准):
①解码器 S9 walk 值集上界 8->9 五处+四伴生文案(8680e523->b1e7a866/57472 B);
DESIGN 勘误注 5 文末追加(119->121 行,判读表区 dl[70:82] 字节零触碰,region
sha 0ff93643 不变;94f1d097->843ca513);夹具生成器独立转写五处同步+REGDONE/
08 页 RET|9+40 负例边界移 10,--check 判据零失败重生成 31 页(08/09/23/24/40
五 bin 联动);gates 负例 9->10/行7 RET|9(976c79df->b9c2ed37);三侧 binding
decoder_sha256 重钉+pin_rebackfill_history 各追加一条;bf41 行数断言 121+双
整文件 PIN+bf40 PIN+三目录 SUMS 行同笔;focused 清单数不变 62。
②前置一实证:勘正后对 exp41 现有页 55c11b52 离线重解码 rc0 落 SR-INSERT-SPIN
(58622 放行条件满足,取证 unixnu-offline-scratch/exp42-correction/);红绿
双向:摘第 1 处->行为红 rc3 INCONCLUSIVE(gates 33 绿如实登记,负例已移 10),
摘第 5 处->契约红 3 failed,复原全绿。
③audit 脚本补 sysctl_list 静态链尾(oid@0/next@8,环保护,只补链尾不改回放
语义),对 468a4f48 冻结内核实跑:walk#9 allocated,early 1457,walk#1-8
SELF-LOOP 逐字一致,HANG walk#9 insertion scan on kdebug,判语升
ROOT-CAUSE-CONFIRMED;与 58622 预演复跑 diff 判等。
④EXP41-GATE-001(P1,58622 新增修复项)谓词收紧:活动段(首个状态行第一个
历史原文前)判 BOUND/G8-REGISTERED 拒 REVOKED/PENDING/DRAFT;dra=true 只认
注册两写后 boot 前窗口;锁以合同声明+代际判等替代实物检查(CI 离线口径明写);
八腿负控 RED 7 failed->修后全文件 28 passed;修后须报 58622 另签。
rebase 后全套契约 586 passed/124 subtests+workflow 面 598 passed/658 subtests
全绿。设备零动作(前置一纯离线),dra=false 保持,当日队列 1/100 不变。
下一步:报 58622 复核勘正批+GATE-001 重签;exp42 前置二(幂等化修复单变量
候选+新 run-plan/binding/G6/G8/G0 全链)在复核过后开工;allocated 源级未解
子项原文随 exp42 DESIGN 携带。历史判读不改写,rp/exp41-decode/RESULT 零触碰。

历史状态段落(exp41 RUN 收口批原文):
更新时间:2026-12-14T04:45:00+08:00。exp41 恰一次 RUN 收口批(本批,head 基线
09ae016):2026-12-14 03:58 CST 恰一次 boot 已执行并收口(boot OKAY
wall=2026-12-13T19:58:14Z,download 1.8s,27s watchdog 无 re-enumeration,
usb-watch 2.1s removed/35.8s added 回 fastboot;capture attempt 1 取页
69632 B sha256 55c11b52,prefix 468a4f48 判等;decode rc=3 判读
INCONCLUSIVE-INSTRUMENT(M0-exp41:0xCE=0x9 越预注册值集 {0..8})。
ADJUDICATION 定案(fresh 二进制实证,见 EV41/ADJUDICATION.md):真实链=9 oid
(8 ctor+allocated 静态基座,2 PROC 被 HFS_MALLOC_DEBUG 裁掉;04:03 通报
「11 oid」初判修正为 9);0xCF==0xD1==allocated oid 0xfffffff0077980c8
精确判等,0xD0=3=插入定位 scan 段,修正值集下形态=SR-INSERT-SPIN(H-SR);
仪器缺陷根因=audit 脚本 walk 枚举遗漏静态基座;allocated 源级初始化语句
未定位,未解子项如实登记;历史判读不改写。dra=false 已回写(RUN 时点
30.07s 原子回写+本批互锁重钉:binding run_plan_status/postboot note+
rp :3 POSTBOOT 前插+:155/:158 余量闭+bf41 四钉+EV41 SUMS 9→20 行+
.gitignore EV41 usb 双 log 白名单;两处 dra=true 全称字面同笔退役为缩写,
吸取 exp40 STATUS-ERRATUM 教训)。恰一次合同已消费,禁同候选重试;
当日队列已用 1/100。下一候选=exp42:M0 值集勘正({0..8}→含 9)+audit
枚举补 allocated+hfs_sysctl_register 幂等化(跳过已编号 oid),解码器/
gates 契约/DESIGN 勘误注同笔连锁重钉,新 BOUND run-plan+全门禁+G0
才准再 boot;exp42 规划交 58622 裁决。

历史状态段落(12-13 14:55 第三勘误批+现态同步原文):
更新时间:2026-12-13T14:55:00+08:00。第三勘误批+现态同步(本批,head 基线
e491a20):四缺陷十坐标行内注/append-only 注记收口(链数三处+LRS 03:52Z 节、
g1 149 B 双落点、LT:129→134 两处、CURRENT:78 改面句两处,历史原句保留);
时区缀双落点奉改 16:44:59Z→08:44:59Z(原件 RESULT.md:44/transcript:20);
三现态文档推进到 exp40 boot 收口后现态。exp41 DESIGN 批 697a31c CI 双绿
(validation 49077455158+package 49077455222,gh fresh 判等);SOURCE 批
manifest/provenance 双件已程序派生(order-40 追加,互锁断言全过),契约
测试+wiring 收编后随批落库;下一候选=exp41 细粒度游标(新计划+G0+恰一次)。
19:29 第四勘误批(wb1e6k25o 四透镜扫描收口,LOG 19:29 节):下一动作旧待办段历史化
(30B 链已执行,原件 binding bound=true/RESULT.md:44/:60)+LT 10:40 节坐标勘误,
两 P2 闭;扫描 22 候选 20 裁决腿全清单与六腿驳回登记见 LOG。

历史状态段落(13:56 STATUS-ERRATUM 原文):
更新时间:2026-12-13T13:56:00+08:00。exp40 STATUS-ERRATUM 措辞勘误批
(本批,head 基线 b022d0e):dad13cd postboot 回写只改 JSON 键未退役
run_plan_status/notes.g8_registration 两处字符串残留 dra=true 全称
字面,门禁文本扫描 test_no_tracked_manifest_claims_device_run_allowed_true
regex 命中恰 2 致 93a376e/dad13cd/b022d0e package 三连红。本批两处
字面退役为 dra=true 缩写(历史注册语义保留,JSON 键 dra=false 零触碰),
backfill 三常量(BINDING_SHA256_PIN=f5978aa6/RUN_PLAN_STATUS_PIN/
G8_REGISTRATION_NOTE)+SHA256SUMS 同笔重钉;门禁零放松。域绿六文件
600P+1S+380sub rc0,门禁单跑 9P;复演派生 da15c3a9 63/63 MATCH+
负控恰 1 FAIL。另:另一会话本地两笔(81ccd81 门禁例外+7b2ac3e 单条目
基线勘误)被远端三笔超越,备份分支
backup/exp40-baseline-erratum-superseded-20261213 保命后 reset 对齐
b022d0e,四件撞路径 untracked 证据先迁
round-exp40-reconcile-20261213-1350 判等让位。exp40 恰一次已消费,
判读 M1-REGISTER-HANG,下一候选=hfs_sysctl_register 细粒度游标或
离线审分配/锁路径(新候选+新计划+G0),新鲜性基线=设备现留页 76649042。

历史状态段落(13:24 postboot 收口原文):
更新时间:2026-12-13T13:24:00+08:00。exp40 恰一次 boot 已执行并收口
(head 93a376e;G8 注册批 872de21 12:54 CST→首跑 pre-boot guard 拒跑
13:06(boot_sent 未置位,合同未消费)→baseline 仪器勘误批 93a376e
(设备驻留页=冻结 exp30B 页 7a2184ea,本线最后真实 boot=exp30B,
exp31 页从未在本设备落驻;baseline_allowed 双冻结条目白名单成员判定,
域绿 223P+244sub)→重开首跑 13:20 boot OKAY wall=05:20:26Z→capture
attempt 1 取页 76649042(prefix 6e4dc340cd2e8f48 判等)→decode rc=0
判读 M1-REGISTER-HANG(0xC5=3/0xC6=0,挂在 hfs_sysctl_register 调用内;
独立 struct 重算 19 关键槽全判等)→device_run_allowed=false 立即回写
(本批,binding+STATE 同笔;authorization 日窗口记录保留)。
RESULT.md c86b20ce/SHA256SUMS 6bbd42ec(19 件)/exp40-decode.txt 54a555d7。
本候选恰一次合同已消费,禁同候选重试;预注册下一步=只对
hfs_sysctl_register 加细粒度游标或离线审其分配/锁路径,ADJUDICATION+
LEARN 后才设计下一枚(新候选+新计划才可重开)。日窗口队列继续。
bound=true/bound_blockers=[];dra=false/authorization 非 null(记录保留),
入口 verify_bound 按设计 REFUSE。Forbidden 全保留。

历史状态段落:

更新时间：2026-12-13T11:52:00+08:00。G6 恰四叶键 BOUND 翻转批已落库
（0baf10b，10:19 CST，validation 49056360098+package 49056360133
双绿，编排三预告核验 PASS 收讫）；P8 行号锚勘误显式后继对象已落库
（e2272e6，:299 行内四组行号系母本 dfa26cab 坐标误冠派生 cb02a71f
名下，派生头 3 行注释致 +3 偏移，审计 10:43 发现+编排确证+主线实物
复核三方一致，双方独立发现等级并列；不倒改历史字节，脚本本体/双锚/
语义面零影响）：run-plan 恰 [299] 一行+binding 恰一叶 /run_plan_status
+backfill 三钉→g1 绿 577P+1S+32sub rc0→g2 回滚红 2F575P+1S rc1 两红
全症状句零 DID NOT RAISE→恢复判等复绿（fresh 142.79s）→当日双锚
fresh 63/63 rc0+负控恰 1 FAIL（entry script exp40_boot.py），双输出
与翻转批归档逐字节判等（确定性输出）→归档
round-exp40-p8-erratum-20261213-1052 SUMS 11/11 OK（172acf01）→
validation 49059436436+package 49059436443 双 success（watch
btiuuj2ss rc0+gh 实查 headSha 判等）→LOG 收口 d6d9709。
HEAD=origin PUSH_EQUAL。当前冻结三元组（勘误批后）：run-plan
f7db7b8e…/58952 B/305 行、binding a3044ab1…/19264 B、backfill
0c714d85…/57370 B/38 用例；段3 9309b3e2…(266-288)/8194 B；
boot_capture 144ae9ed/normalize 8cffbfa1/disasm_pins 110f96ba
零触碰。bound=true/bound_blockers=[]；dra=false/authorization=null，
入口 verify_bound 按设计 REFUSE，G8 注册批前零设备操作。四方落库后
复核（对勘误后新终值，落库函 11:02-11:03 齐发）分栏现态（11:52
更新）：编排终验 PASS 收讫（11:12/11:36 两函）+58622 67.148 P8
两对象另签 PASS 收讫（11:14）+审计助手四锚点复算全中+7cd5ad9
内容身份确认函收讫（10.274 系列）+17415 当轮冻结复核（七项判据）
在途；任一新缺陷即走预注册 ADJUDICATION
回退。G0-a..d 物料门禁主线 fresh 复核 13/13 MATCH 已在账。
下一步：17415 回执收讫→G8 编排另行确认授权+授权函正式出具（九项
实测占位禁预填，手术常数以勘误后新态重算）→注册批同笔三写
（dra=true/authorization 非 null/入口增 authorization 检查
AUTH_GATE_HUNK+引脚重钉）→P3/P4 入口 sha 回填→G9 恰一次 boot→
立即回写 dra=false（bound 保持 true，authorization 保留）→G10
解码判读。
硬化战役前史（08:04 同步点）：P2 存在性锁 28bf7ee→G6 复演 63 项全
MATCH+负控恰 1 FAIL（91cae82）→硬化批 A 六笔（fabc868/f3acf42 三线
绿）→批 B 注册批 66e3bef+批 A2 两域 00da533/68e9f52→预置红窗
4ed61af→backfill 域 dcc6494+前提修 4acc647（两线绿
49042055220/49042055236）→LOG 3452c1f 绿→G8 措辞注册批 8f55ab2
（a927003 载荷判等覆盖 49043254931 success）→CI 补记 0090dc5
validation 49043465794 success。`device_run_allowed=false`
（首跑收口立即回写），双锁 absent（capture finally 代际判等删锁；30B
残锁 KEEP 归 G0 前锁协议批），第三十二次上机 RAM-only 零持久写：2026-12-12 08:44:59Z（14:55 勘误：原「16:44:59Z」系东八区墙钟误缀 Z，原件 08:44:59Z）恰一次 boot OKAY+27s watchdog 无重枚举，capture 第 1 次即收 69632 B 候选页 sha 7a2184ea…/prefix 9d63edf8680cdc46 判等，锁按代际删除，ended 账落；此前三十一次上机全部 RAM-only 零持久写。D1、D2、D3
均 `NOT_MET`。exp40 已双重核验并 G1 落库 aa660a6（探针 e3c142d3 入仓+
manifest/provenance 变体+24 用例契约+接线五面，RED 6 接线红→GREEN
24P，focused 九件 298P/1S；草案 12/12 OK+基链 8c9411fa 99 版恰一
命中+主线独立重放 rc0 ALL GREEN，MAINLINE-VERIFY 53fdec79）。G2
首派 native 48965231985 failure 与同 head 两 CI 红已全部根因定位并
修复三笔：8b2ada6 TF 清单 source_files 单 sha 重绑（照 4c6cb80，
TF 48965785414 全 job success 实证）；57b4014 exp30b binding 计数
44→45 成对补笔（照 a66926c，恰两键，新 sha b7aa64ae；validation
48966304517 success focused 1037P=1013+24 恰为 exp40 用例数）；
d3ebcc5 两链 driver_artifact 重绑 TF run 48965785414（照 29b5737，
驱动二进制不变只换 producer 身份，archive f4a0027d/composition 全
等；exp30b-v1 被已 bound binding 冻结钉不动）+exp40 两件转
canonical ensure_ascii 序列化（audit canonical 判据；新 sha
provenance ecbbbf80/manifest 64ed6ade/fallback-v3 c30211d6，两链
audit source-bound-verified，六件契约 166P/1S）。G2 已回收：native
48967280079 completed success（headSha 判等 d3ebcc5，24 步全
success；kernel 契约哈希闭包五向判等 kernel_sha256=6e4dc340…/
13434992 B，candidate 逐字节同，provenance b5c949d2/plan f7f40063
判等；kernel_prefix=6e4dc340cd2e8f48 非 30B 值，正式钉定以 G3
package kernel.macho 实算为准；build.log 27 处 error: 全字面量
噪声零真错；nm 实证 _hfs_mountfs/_buf_flushdirtyblks/_vfs_mountroot
（含 .cold）/_iskmemdev 探针宿主符号在位；四工件落
round-exp40-native-success-20261212-1924，28/28 OK，G2-RECEIPT
52886db6，编排独立实核全过）。d3ebcc5 三 CI 48967255171/175/179
全 success；baaea48 validation 48967531997 success（focused
1037P/72S/539sub）。G3 package 48968635211 已派已回收 success（钉枝
ci-pin/exp40-d3ebcc5+native 六参 API 实测锚；zip sha 1e73d373…
判等 API digest；七件实测 sha 齐；kernel_prefix=6e4dc340cd2e8f48
由 kernel.macho 实算钉定非 30B 值；boot3.img Y35AXNU1@0xa68+
内嵌二进制 8 字节 prefix@0xa70 判等（packer :122-125 实证形态）；
boot-args C 串@0x6c NUL 锚定判等 manifest；kernel-artifact
run/head/sha 交叉判等；实物双落 artifacts/48968635211/
ramboot-unpacked+round-exp40-package-success-20261212-1948，
10/10 OK，G3-RECEIPT 落盘）。binding 落库改造面备妥（21 键+
manifest 钉改 64ed6ade/provenance 钉改 ecbbbf80+blockers 九项，
exp30b 已 bound 先例形态实读）。G4 阶段件离线备产子代理在跑
（25 槽契约+M0-M6+矛盾锁+探针矩阵+两处三键硬锁升恰四键约束
已送达），交回核验后与 G3 回填批串行落库；G5 LINKED-GATE/G7
run-plan 预注册可并行离线备产。ACC 两 P1 三笔修复闭环收讫
（9e6a895/a52186b/abafdcd，实物核验待做）。三方 READY 齐（58622 台账 67.51+17415 首跑全量 READY
判词 :2412+编排双路定性收讫），binding 已翻 bound=true（新 sha
2d65dbed，对 HEAD 恰三键），run plan 升 BOUND+Rulings 18+G0 检查单
G0-a/b/c（新 sha edaf042e），契约五编辑 94 passed（新 sha df68a20f），
恰一次 30B 首跑已执行完毕并收口：解码 rc=0（exp30b-decode.txt sha
cfbfd773…，自带 adjudication=INCONCLUSIVE-ATTRIBUTION，W=6 风暴形，
快照早窗跨窗混叠，C6-LONG-SLEEP，ENODEV 0xef000013 复现与 exp-30
同型），RESULT.md+SHA256SUMS 13/13 OK，证据双落机械盘
round-firstboot-30b-20261212-1653（19/19 OK 源备份判等零不符），
run-plan 解码 sha 回填（新 sha db5331d2/92951 B），raw 页+解码输出
已交编排独立重算（16:53）。ADJUDICATION+LEARN 已入账（EV30B
ADJUDICATION.md+LOG 17:05 节）：链差定性采纳并经实物复核——30B 是
exp-30 基线仪器版，ENODEV 复现是预期非回归；H1 本页不被检验，检验
场归 order-40（exp-31 形态）。order-39 miniamfi 换体已核验落库
（2528b1f 本体+a66926c workflow/binding 44 成对笔，binding 新 sha
8d410911，焦点 fresh 175P/提交态配对 94P，全量 1362P），push 判等
PUSH_EQUAL a66926c。今天派 CI 兑现并回收：validation 48955342458
success（focused 1011P/72S/512sub，981→1011 恰+30 与 order-39 新增
测试互证）；native 48955496806 completed failure——唯一失败步
"Run native build"，真错 build.log :52827 miniamfi_entitlements.cpp:61
OSUnserializeXML 二参 NULL 调用歧义（OSUnserialize.h :67/:93 两候选，
编译期类型歧义非链接期），R6 记「编译可达性证实、链接面未检验」；
修复批已核验落库 f17d0e9（六件一笔：patch a39c9470/vendor/tests/
manifest 035a1fd7/provenance 6508b27b/REFERENCES；主线 fresh focused
带 XNU_PINNED_SOURCE 180P/1S/2sub 64.82s，首跑 177P/4S 分歧归因=环境
变量缺失非代码缺陷；全套子代理 1364P 零 FAILED），push 判等
PUSH_EQUAL f17d0e9；native 48960239602 已回收 success（24 步全
success，build.log 27 处 error: 全字面量噪声零真错，LD/STRIP/
LIBTOOL/CTFMERGE 全链走完；nm 实证两重载符号+miniamfi 四查询符号
在位，R6 编译+链接双面闭案；kernel 8398ed8d/13436248 B 契约三方
sha 判等，phase_a_amfi.patch_sha256==a39c9470 判等；产物四件落
round-native-success-20261212-1805，33/33 OK）；证据双落
round-native-r6-20261212-1714（13/13 OK）+
round-miniamfi-fix-20261212-1725（12 件）。a7e711d0 S7 v2 已交回
（e3c142d3/29 hunk/自检 33 PASS/apply-reverse 全 rc0），主线核验与
exp40 清单/binding/门禁链待办，v2 未接线未上机。
32e5add docs 头双 CI 48955867342/48955867382 双 success。order-40
四裁决全部实物核验入账（编排 17:2x 独立复核无异议）：A1=S7/0xCC
改锚 hfs_mountfs 成功尾阶梯值（1=达尾/2=flush 调用前/3=flush 返回
后），已重派 a7e711d0 按新轮 round-mountroot-order40-s7-20261212-1725
重生成（v1 包不动）；A2 追认 bit0 修正（vm_param.h:179 bit63 恒 1/
zalloc.c:2150-57 指针对齐/vfs_bio.c:2199 buf_hdr_zone 三实证，S3/S4
一字不动）；A3 采纳 memdev 两早退各补 0xCA 高 32 位 RMW+1（M3-b 改
全覆盖口径）；A4 维持 S6 journal 决定点读法；C7 复扫多记一次修正
（221 行实文恰两笔）。基链 pin 8c9411fa 无需 rebase，独立 exp40
实验清单不混 order-39，baseline=exp-31 页；编排 exp40-compare-plan.md
已备产（S7 阶梯判读分支表+prefix 以 exp40 binding 为准）。sleepy
备份旧链 bu4u1bf01 exit 144=协作方 17:19 收敛单写者所致（非我方脚本
缺陷），完整性判等责任移交 e3d6cc，DST/SRC 差异=复制未完+块开销。
残窗批 a7898a67 已交齐并抑验（78/78 OK，A1-A4 待主线裁决，落库排
order-39 后串行）。落库链已推送（尾部五笔+两批：43e3f25 docs 笔+
c47fff6 capture 门禁修批（八项审计全吸收，RED 9F/25P→GREEN 34P，
boot 3778aa93/capture 93cc3856/契约 38b763c8）+6908aef binding 实验包
真值回填批（RED 3F/34P→GREEN 37P，binding 7dd2f9de/契约 1f6472b2，
前三 blockers 退役 5→2，bound 仍 false）+a570c61 docs 回填笔+
d76777b 灭失事故登记笔（远端头 PUSH_EQUAL d76777b 实证；双 CI 我
02:00 实查收口：validation 48841202365 success+package 48841202404
success，head 均判等 d76777bcee…；58622 增量重签 GREEN d76777b 收讫，
留档 inrepo-d76777b/incremental-verify.out；18778 提交态对账收讫：
四件哈希全对+37 用例实测绿+run plan :85/:86/:90 对 artifact API 逐
字符等，另指出「四件定型基线」应写 6908aef/d76777b 非 c47fff6，已
采纳）+c3f807e 陈旧钉更正批（binding 842f523c/契约 d8fb65b7 38 用例，
decoder 钉 e00216e1→e0a70104、design 钉 fc6cecd5→e4eb17f3 按 HEAD
blob 实测更正，RED 1F/37P→GREEN 38P，新增 HEAD blob 防陈旧契约锁；
binding 离线复演 fresh 39/39 全 MATCH rc0，输出 d8986c0a… 外置副本
同哈希；七文件普查 fresh 225 passed/331 subtests 51.98s）+4091415
docs 收口笔（远端头 PUSH_EQUAL 4091415 实证；58622 正式增量重签
GREEN 收讫：四件提交态判等+冻结面 diff 空+新锁红绿沙箱复现；其
实查 4091415 双 CI 48844051212/48844051295 双绿，我独立复核同值；
18778 两任务收讫：提交态差异表 7317772e…+独立复演 39/39 rc0 输出
35e349b9…，39 标签与我 fresh 输出逐行 diff 一致，STATE 快照差 272
字节系时点差非改写）+本 storage 四项 P1 锁修批（boot_sent 置位
前移保恰一次 boot/boot 锁 O_CREAT|O_EXCL 原子创建/capture finally
代际判等删锁+boot abort 同族守卫/binding entry_scripts 两键+两入口
设备访问前自校验，RED 8F/39P→GREEN 47P，boot 2bc9d12c/capture
547a984d/binding 25355260/契约 a0408800 47 用例，七文件普查 fresh
234 passed/331 subtests 49.52s）+7835847 CI 可移植性修笔（4069d2c
validation 48847756199 红 2F/929P，根因=boot 烘焙本机 WORKTREE 路径
BASELINE_SRC 导入期派生、沙盒不重派生，runner 无此路径；修法=夹具
monkeypatch BASELINE_SRC 为 repo 相对 EV31 路径，真页保留，契约新
sha 1fcce4d4/37103 B；runner 模拟导出 RED 2F 精确复现→修后 GREEN，
真工作树 47P/七文件 234+331 53.82s；58622 CONDITIONAL 重签+18778
ledger-1080 对账双收讫；35d8935 docs 登记笔推送后 validation
48849766479 success 我独立复核 headSha 判等，931P/72S/437 subtests
较红跑 929+2F 恰好闭合两例，package 路径未命中属预期、包线最新绿
仍 4069d2c 48847756023，58622 已升 INCREMENTAL_RESIGN_35D8935_
ALL_GREEN，18778 ledger-1081/1082 对账收讫）+本锁加固批（storage
残余两缺口+18778 六缺口三可判定项：capture 锁准入解析 run==EXP 并
对 device-lock.txt ended=PENDING 代际留痕全等判等，错实验/陈旧/
替换锁设备面前拒；capture finally 释放竞态加固（fd 读+stat inode
判等+unlink 后复查替换，新代幸存、ended 账只记真删的本代）；
entry_scripts 键集闭集白名单（boot/capture 双侧，真文件真 sha 的
第三键也拒）；新增十锁 RED 5F/52P→GREEN 57P，三修法逐项回退红
3F/1F/1F 复现；路径别名与全零引脚产品语义经实测已在场，补防御性
回归锁+probe_gate.test_sha256 对 HEAD blob 判等与非零格式两锁；
boot 6ff02460/13008 B、capture 8dc2b8d3/8500 B、binding cd3e9854/
14208 B（entry 两枚引脚同批重钉）、契约新 sha 见 LOG 本批节；
七文件普查 fresh 244 passed/331 subtests 51.78s；WORKTREE 源头
__file__ 派生补丁（18778 出文本+58622 复演全绿）属 boot/capture
本体架构变更，归用户裁决，本批未纳入，补丁存 /tmp 与机械盘）；
+本七页裁决批（LOG 03:50 节：write_order_violations W1-W10 机械写序断言落生成器（物理前提从两份插桩补丁源码实证），53 页正压低裁决物理不可构造重生为下溢变体、连带 59 页 C4 修 17，八页 33/52/53/54/57/59/71/72 重生四件套落位，其余 61 页零变，expected.tsv 不变；新测试 write_order 7 passed/69 subtests 红绿闭环；validation 清单 42→43、GATE_INPUTS/package paths 接线、binding SHA256SUMS 重钉 87507113...+blockers 2→1+manifest 计数 43；W=1 约四十页同型残余登记待下轮裁决）+本锁释放加固八项批（58622 台账六十五/六十七节八项规格,quarantine 路线落地裁决：capture finally 改隔离移动 os.replace 到 .device.lock.release-<pid>+隔离后 inode 判代际+外来 inode os.link 恢复+FileNotFoundError 全守卫+cleanup 异常不掩原异常链+账本写 ended 前判盘上仍本代 PENDING；boot except 同形加固+O_EXCL 拒启读文本守卫（规格第8项 exists→read 窗）；九条新负例（四注入点+第六窗 exists→open+boot 对称三形+O_EXCL 读窗）+一条替换控制组,共享 _destructive_race 注入器同语义点打两代实现,旧释放竞态锁改共享注入器并按加固语义更正账本断言；protocol_constants 契约 os.remove(lock) 字面量断言语义化；RED 9F/57P→GREEN 66P,回退红 capture 6F/60P+boot 4F/62P 恢复字节判等；boot fccfd34e/16717 B、capture f6b18873/11332 B、binding 15ee46ac/14476 B（entry 两枚引脚随字节重钉）、契约 ef3c7493/61759 B/66 用例；八文件正典普查 fresh 260 passed/406 subtests 52.21s（251→260 恰+9）；诚实残窗登记：账本读判到写 TOCTOU/隔离期正典路径短暂为空可容并发 O_EXCL/外来恢复输给并发创建时隔离文件留痕/隔离名 pid 可预测,均登记裁决不隐瞒；lane4 其余项 fsync 崩溃窗/失败也写 ended/transcript.close 跳过按现结构已闭或登记）+锁批收尾三件（2026-12-12 04:58 CST）：①新头 7547739 双 CI 我 gh 实查回收——validation 48870845149 headSha 判等 success（host-validation 单 job，focused verifier 957 passed/72 skipped/512 subtests 38.36s，948→957 恰+9 与本地 66 用例互证），package 48870845271 headSha 判等运行级 success（validate job success，其余八 job 条件跳过，口径分报不写双绿）；②PROBE-GATE blocker 两成分实证退役——正式 Actions rc0=上述 validation run 内 gates 34 组（binding 钉 4698fe88 对 HEAD blob 判等），run plan :105「上机新页解码 sha 待回填」按 Device operations 第 4 步原文裁决为 G0 后回填项非前置；离线复演 fresh 重演——02:04 生成器随 /tmp 清理丢失，只读重建 binding-replay-fresh-20261212-0452.py（sha 9d1e8f6f…，历史 39 项保序+entry 两引脚扩展 total=41），对新 binding 41/41 MATCH rc0（输出 sha dc9981ec…），篡改 entry 引脚负控制恰 1 FAIL rc1，脚本+双输出+CI 计数落 /Volumes/Mobile/unixnu-evidence-backup/round-lockbatch8-ci-20261212/；binding blockers 文本收窄为协作全量 READY 一项+notes.probe_gate_closure/offline_replay_closure 两节登记，bound 仍 false；③18778 签核台回执收讫（round-signoff-6543-20261212-0451）——八场景 landed 判决全符合期望表（其测量台双钩改造声明与我落库共享注入器同语义），41 页谓词措辞更正采纳：43→41 剔的是窗为负的 23/24 两页（0x6A>0 且 rc0 通过前两级），我从提交态载荷分阶段复算判等（51→43→41；省窗为正条件得 43），write_order docstring 已补精确谓词 0<0x8E-0x88<38400000，41 数值与成员清单不变；三契约文件 107 passed/166 subtests 复跑绿）+两残窗修复批（2026-12-12 05:39 CST，847e5f 贴窗探针两发现先经我独立复现三迭代全成立后修，证据 /Volumes/Mobile/unixnu-evidence-backup/round-s4-quarantine-20261212-0511/）：①S4 翻案——账本读判到写窗真实可命中，04:40 节「不可消灭微窗」定性以本批为准修正为「可命中已收窄」；修法=账本整段读判到写置于稳定旁文件 device-lock.txt.lock 的排他 flock 内（账本本体被 write_text 换代，锁其 inode 无效故锁旁文件），_new_generation_cycle 模型跑者同锁同纪律；诚实残窗改登记为「无视旁文件咨询锁的写者仍可竞态」；②隔离名证据销毁——预置 .device.lock.release-<pid> 被 os.replace 按 POSIX 语义静默覆盖后当本代隔离文件删除，正常释放即销毁在先证据；修法=隔离名改 pid+os.urandom(4).hex() 随机后缀+目的地先 O_CREAT|O_EXCL 占位（被占即拒换下一候选，16 次耗尽 SystemExit 锁留原位，绝不覆盖预置文件）；boot except 对称同形。RED 四负例（capture/boot 各两条：预置隔离名内容必须幸存+贴窗注入新代完整周期后新代账必须幸存，S4 注入用工作线程 join(0.5) 模型化 RED 窗内完成/GREEN 等锁语义）落库字节上 4 failed/66 deselected 双跑确认；GREEN 70 passed 2.31s（66 旧+4 新，binding entry 两引脚同批重钉 boot 9e80df55…/18513 B、capture 02805ec7…/13215 B）；回退红=HEAD 旧字节恢复后同 4 failed，GREEN 字节恢复 sha 判等；八文件正典普查 fresh 264 passed/406 subtests 53.97s（260→264 恰+4，movk 实名 test_y35a_movk_defect_k_contract.py 以 ls 实证）；_os_facade base 补 urandom/O_RDWR；修批摘要 sha b8b12f64… 落同目录；+boot 初始账竞态修批（2026-12-12 09:18 CST，17415 probe-c9d2cba-initial-ledger-race.py sha 619a7a8e…/输出 9975c487… 先经我独立三迭代复现全成立后修，证据 /Volumes/Mobile/unixnu-evidence-backup/round-initial-ledger-20261212-0913/）：初始 PENDING 账写系真实生产参与者，旧形裸写在旁文件 flock 纪律之外——旧 capture 移除本代锁后进入其持锁读判到写段，新 boot 合法 O_EXCL 建锁并裸写 PENDING 落进该窗，旧代 ended 写随即摧毁新代账而新锁幸存，属两真实协议参与者竞态非无视旁锁残窗。修法=boot 建锁至初始 PENDING 账写包进同一 _locked_ledger flock 生命周期（O_EXCL 拒启路径经 finally 释放锁）。RED 两负例（工作线程跑真实 boot.main 注入 capture 释放窗+初始账写持锁机制锚用非阻塞 flock 探针）落库 c9d2cba 字节上 2 failed/70 deselected 双跑确认，失败句均症状断言；GREEN 72 passed 2.79s（70 旧+2 新，boot 引脚重钉 6b1ae279…/19214 B，capture 02805ec7 不变）；回退红=HEAD 旧字节恢复后同 2 failed，GREEN 字节恢复 sha 判等；八文件正典普查 fresh 266 passed/406 subtests 51.76s（264→266 恰+2）；c9d2cba 双 CI 我 gh 实查回收——validation 48882234572 headSha 判等 host-validation success（focused verifier 961 passed/72 skipped/512 subtests 33.70s，957→961 恰+4），package 48882234772 headSha 判等 validate success 其余八 job 条件跳过口径分报；binding 41 项复演对新 binding 41/41 MATCH rc0+引脚全零负控制恰 1 FAIL rc1；binding 增 notes.initial_ledger_race_fix 节（终态 sha 58648212…），blockers 文本扩至 58622 67.17 正式签核收讫+67.19 八项红基线中一五已落、二三四六七归下一修批+17415 四段增量验收；58622 67.17 ALL_GREEN（八项锁批既定清单）与 18778 十七场景 post-fix 三迭代判等（GREEN 七 N1/N2/N3/N6/N7/N8/N17，RED 十 N4/N5 登记残窗+N9-N16 未修，rows-next-postfix 86a3db95/expectations 37b0f7db/compare ef980ffc，round-postfix-scenes-20261212-0915）收讫登记；17415 八案 24 迭代探针 0173ab2d/输出 90596006 收讫，其「拒绝全锁域通过」与本批口径一致）；+五窗修批（2026-12-12 09:35 CST，58622 67.19 红基线二三四六七+族A，17415 八案探针与 58622 补充探针先对 a8d6d27 独立重跑（八案 24 迭代六案仍复现、两族 6 迭代全红）后 TDD 落地，证据 /Volumes/Mobile/unixnu-evidence-backup/round-five-windows-20261212-0928/）：①item two 隔离路径换 inode——identity stat 后重开路径 fstat fd，inode/dev 任一不符即拒删留副本，替换 inode 绝不被当本代删除；诚实残窗：fd 复核到 remove 之间换路径仍可竞态；②item three 已结束外来代不复活——外来隔离 inode 仅当账本仍记录其为活代（无 ended 或 ended=PENDING）才 os.link 恢复，已完成代留隔离、正典留空、账本不动；③item six 清理 close 全守卫 _safe_close，注入 close 故障不再替换原异常链；④族A capture 成功 return 后账本收尾写失败改为 raise 不再吞——成功判别用 out() 在 candidate 摘要行置显式标志（retry 块保持与冻结 exp-31 模板字节判等，契约不弱化）；⑤族B/item seven boot 建锁到初始账写间故障先移除本代（精确文本守卫）再传播原故障，同一 flock 生命周期内；⑥item four restore-stat/link 失败在落库字节上已绿（原异常幸存+外来副本留隔离+账 PENDING），本批只加两条行为锁不改代码，正典可留空残窗登记。RED 八锚在落库字节上 8 failed/2 passed 双跑（两条 item four 行为锁绿属披露非缺陷）；GREEN 82 passed 3.03s（72 旧+10 新，boot 157d18bc…/23099 B、capture 033e9ad3…/17730 B 重钉）；回退红=HEAD 旧字节 8 failed 后 GREEN 字节恢复 sha 判等；八文件普查 fresh 276 passed/406 subtests 51.41s（266→276 恰+10）；修后探针重跑：quarantine-swap/completed-restore/close-fault 旧红形状消失，restore-stat/link 测量形状不变（登记残窗），补充探针两族均不再是旧红形状（族A raise 且 capture 已存、族B 锁已移除）；binding 41 项复演中间态 41/41 rc0；binding 增 notes.five_window_fix 节（终态 sha c5e029af…），blockers 收窄为 58622 两修批增量签核+17415 四段验收；18778 二十一场景 a8d6d27 判决收讫（绿十 N1/N2/N3/N6/N7/N8/N17/N19/N20/N21，红十一 N4/N5 登记残窗+N9-N16 本批已修待其重判+N18 降级为非合作写者参照——其冻结注入器复刻修批前裸写路径，新头上等价无视旁锁写者，任何实现清不掉，N19 初始账写持锁非阻塞探针跨头判别成立（a8d6d27 三迭代 True/c9d2cba 三迭代 False），我采纳该降级裁决；N20/N21 隔离名 16 候选耗尽契约两头同值绿；归档 round-a8d6d27-21-20261212-0931 十件 cmp SAME，台账 10.119 be46e453）；a8d6d27 双 CI 我 gh 实查回收——validation 48912433157 headSha 判等 host-validation success（focused verifier 963 passed/72 skipped/512 subtests 35.95s，961→963 恰+2），package 48912433140 headSha 判等 validate success 其余八 job 条件跳过；首轮守望 rc1 系机械盘 cwd 非 git 仓环境错，带 -R 重发后双 rc0）；+inode 守卫修批（2026-12-12 09:56 CST，44239b6 fix 笔+本 docs 笔，17415 c9d2cba 终裁报告 2a5948e3 判等收讫：其 N18/N14 两 P1 已分别由 a8d6d27/c6dea95 闭合，余「初始写失败按本代 inode 守卫回滚」与落库文本守卫的真实差异——同文本不同 inode 替换反例在落库字节双跑红（误删外来 inode），TDD 修：建锁 fd fstat 记 own_stat，清理重开正典路径 fstat，inode/dev 判等才 remove，不符留外来归其主，原异常保真，残窗登记 fd 复核到 remove 间换路径；boot a5f7ecf7/24374 B，capture 033e9ad3 不变，契约 ba9474bb/83 用例，binding 终态 662441da，GREEN 83 passed、回退红 1 failed 3 passed、普查 277 passed/406 subtests 恰+1，binding 41 项复演 41/41+负控制恰 1 FAIL，证据 round-inode-guard-20261212-0948）；c6dea95 双 CI 我 gh 实查回收——validation 48914363414 headSha 判等 host-validation success（focused verifier 973 passed/72 skipped/512 subtests 34.40s，963→973 恰+10 与五窗批互证），package 48914363412 headSha 判等 validate success 其余八 job 条件跳过；五窗批终态 binding 复演 41/41+负控制恰 1 FAIL 补记兑现（round-five-windows-20261212-0928）；18778 c6dea95 二十三场景判决收讫（round-c6dea95-23-20261212-0950 十五件 cmp SAME，台账 10.120 sha8 1e816bd6）：五项转绿 N9/N12/N13/N14/N16，六项维持红 N4/N5/N10/N11/N15/N18（N18 为修批前裸写参照，与 17415 已闭合的初始账竞态 N18 同名不同物），不回退十项全绿，新钉 N22/N23 close 故障双通道持久落账，跨头反证旧头八处 FAIL 恰为新判据项；其 N13 「boot 侧只进 stdout」旧判定更正收讫（out() 落 EV transcript 持久账））；986aeb8 双 CI 我 gh 实查回收——validation 48916091869 headSha 判等 host-validation success（focused verifier 974 passed/72 skipped/512 subtests 38.79s，973→974 恰+1 与 inode 守卫批互证），package 48916091856 headSha 判等 validate success 其余八 job 条件跳过；冻结导出九件三方判等 9 MATCH（frozen-export-986aeb8，run plan 源路径首版误拼已按 git ls-files 实证修正重导）；三方通报已发（17415 复跑验收请求+18778 二十三场景重跑请求+58622 签核范围延伸），bound=false 余一 blocker=三方对 986aeb8 回执；+6b08605 validation 回收与 18778 二十四场景收讫（2026-12-12 10:25 CST，LOG 10:25 节）：validation 48916437925 headSha 判等 host-validation success（focused verifier 974 passed/72 skipped/512 subtests 36.16s，docs-only 笔计数不变），该头无 package run 属 paths 过滤实证非缺失；18778 gen3 台二十四场景判决全实物核验收讫——归档 round-986aeb8-24-20261212-1015 十六件哈希判等，其两头快照三件与我落库/git blob 判等，我侧用其 scenes_c7.py 独立复跑两头各三迭代 72 行 rc0，compare 判决与其归档字节判等（sha256 211e4176 三方同值），十九绿五红（N4/N5/N10/N11/N18 均已登记），N17/N19/N20/N21 无回退，N18c 合作写者合同锁全 True，跨头零判决差；N15 由 23 场景红转 gen3 绿归属探测器代际（_ev_record_hits 注入原文逐字节探测替代旧字面 fault 关键字，与 N13 更正同根因），非实现变化，标注为不具跨头判别力合同锁；N23 close 计数我预告+1 作废，实测仍 3（新增 fd 复核在初始账失败清理路径，N23 注入 abort 清理路径不在窗内）；两问已答——N24 给编号作别名合同锁不另造场景（落库负例已锁形状），同意二十四场景表以 expectations-gen3（59bc9a18）为冻结基线升跨头正式合同，N24 行加入后升 25 场景待其新表哈希；我侧独立复跑证据 round-verify24-20261212-1022；18778 侧签核已齐，58622 增量签核与 17415 全项验收回执未到，bound 仍 false；+118cb68 validation 回收（2026-12-12 10:29 CST，LOG 10:29 节）：validation 48919214748 headSha 判等 host-validation success（focused verifier 974 passed/72 skipped/512 subtests 35.83s，纯 docs 笔计数不变），无 package run 属 paths 过滤预期；/tmp 静置大件迁移启动——八个凌晨静置 head 目录（head-db9938a 五变体+head-35d8935 两变体+wt-fix，find -newer 实证无近期写入）顺序 rsync+diff 判等后台批，linkedgate-verify 4.4G 先批仍进行中；活跃目录（current-fix-audit/signoff-harness/exp30b-snap-*）不动，本批只复制不删；推送判等以工作分支 codex/unixnu-ci-package-v2 为准（main 未前进）：d7a2ec1（gate+tests 原子批，section-26
四处修+缺陷 j+ldp 双目的消费顺序合同）+27d6c7a（decoder 累积诊断修）+
0a5452c（第五钉 xz+双腿契约）+8cff894（Actions 接线）+6a3e557
（merge-multiple 修复）+26e053f（取样步）+36b941b/7a38c4c/3fd13ee
（台账）+d8d6fd4（方言与缺陷 k 夹具入库）+e6a4c4f（LLVM17→14 规范化器
+movk 停扫修法+两新测试+三处接线，6 files 720 insertions）+48cedaf
（台账 rev6.17）+b0716cc（parse_symtab 剥 .hidden 前缀+锁七三用例）+
ad6b2be（workflow runner -t 取样步+tee 2>&1+两新锁）+aedae32（锁七
14 直通幂等控制）+af7641f（binding LINKED-GATE blocker 退役 6→5）+
ae1935f（双 peer 收讫 docs 笔）+44d2f48（exp30b_boot/capture 派生批，
8 files 625 insertions：boot 5a87125a/capture 464dc354/新契约 18 用例
红绿闭包 RED 13F/2P→15P+接线 RED 2F→18P/validation 清单 append+
GATE_INPUTS 七输入/binding 计数 36→42 实测更正+计数契约锁，新
binding sha a28257a3），origin/main 仍 2b272f9a，
合入 main 的 PR 未开。Rulings 14 两拒绝闸已实现：verify_boot_args
四拒一正+verify_external_tools 双侧
篡改拒，/private/tmp 运行时依赖清零，设备协议逐字保持，baseline
新鲜性源改 exp-31 页。30B 实验 package run 48834203118 success
（head 29b5737 判等 native pin，钉枝 ci-pin/exp30b-29b5737；前次
48833132786 failure 系 same-SHA 闸按设计拒），artifact 16550936622
digest f1adc406…（79552291 B）下载判等，包内实测：boot3.img
c6c3a7a8…/56139776 B、boot-args.bin 8f1c6cb7…/384 B（NUL 锚定字符串
在场）、native-kernel-artifact.json fbd9f8ac…、package-manifest
128f7dae…、package-provenance c5100383…、native-build-provenance
2298e864…，全部已回填 binding（package_*/img_*/boot_args/
kernel_artifact/build_provenance 系列键，notes.package_closure 登记）。
七文件 fresh 224 passed/331 subtests（58.33s，回填批后）。gate 现行 sha 18622b90…（.hidden 剥除修法，
规范化器函数族+main 接线+plain 回扫 bl/blr 且 n<=18 停扫），tests 现行 sha
07dad6d5…（287 用例，本批未动），test_y35a_dialect_normalizer.py
32126761…（21 用例=17+锁七四件）与 test_y35a_movk_defect_k_contract.py
8e307a3d…（9 用例）与 test_y35a_linked_gate_workflow.py c240f0d1…
（10 用例=8+取样/stderr 两新锁），decoder sha e0a70104…（107 用例）未动。
.hidden 根因（dispatch 48813926632 实测闭合）：17 的 objdump -t 把 ELF
visibility 打成符号名前导「.hidden 」token，14 的 -t 与两代 -d 注解均无；
failure-sample 逐行 diff 1926 行全部单一类别（注解侧 253 个不同符号，
含 25 零偏移形态）。修法=parse_symtab 仅剥已测前缀，其余前缀走下游
fail-closed。三重闭合：主线程端到端前缀模拟 sha 回 64744637+
58622 fresh 全文剥前缀 stripped=f9e032ab 我独立复算判等+锁七测量锚
fffffff0070f6690→_stackshot_init+0x6c。真实 17 -t 已回收判等
（48821128145 成功包 linked-gate-candidate-symtab.txt，sha a0ee02c5…/
7888331 B）：前缀行实测 479 行/479 个不同符号名、零 d 行带前缀（此前
「487 symtab 行」系推算口径，以实测 479 为准；253 是注解侧去重计数，
253 符号全部在 479 名单内，两数不同维度均真）；parse_symtab(真实 17 -t)
与 parse_symtab(冻结 14 夹具) 解析表 40167 条逐条相等、剥后零残留；
锁七重构行与 runner 真实行逐字节相等，无需新冻结批补锚。aedae32 头全量六文件 fresh 341 passed/226 subtests（106.00s）。
58622 重签 GREEN（e6a4c4f）收讫：resign-harness rc0/checked 26844/
IDENTITY 13/raw_equal 69/added 25/removed 4/unapproved 0，linked-gate.txt
51c37d5c 对旧 a8946a1d 仅 gate sha 一行，52 唯一流 semantic_red 空，
manifest 0c7b4b10（25/25 OK）。58622 aedae32 全量重签 GREEN 收讫
（00:40 时点，我独立核验）：manifest acceptance-manifest-aedae32.txt
现值 sha 20867642b6236ccdbfa84679f7dd74afaabfd6922df4ddd7b82ae9d1adc114ad
（6811 B/35 条，02:00 我 fresh shasum+逐条判等 35 OK/0 BAD/0 MISS+
去重实测 31 实核；演进链 5181f75d（行数口径更正前）→e6608dca（28
条目，行数口径已正）→842575dc（30 条目，storage 复核缺口闭合：补登
run.log 4a77c614 与 selftest.log 99ef9295 两条目，原 28 条目哈希全部
不变）→89d448b3（35 条=本代 30+跨代参考 5，6634 B）→20867642（去重
口径更正代：35 条去重 31 非 34，四对重复哈希=4a77c614/96afa0f1/
a3f57201/5653438f，上一代 30 条去重 29 成立；18778 审计发现口径错，
58622 按归档纪律先归档 89d448b3 再修正，ARCHIVE-PROVENANCE 升
rev4）。89d448b3 归档件 6634 B 与 842575dc 归档件 5862 B 我 shasum
判等在盘。前两代原件曾
灭失（58622 两次原地改写未留副本，00:35/01:38:44，18778 审计发现），
现已按编辑链逆向精确重建归档：acceptance-manifest-aedae32-e6608dca
.archived.txt（5403 B）与 -5181f75d.archived.txt（5219 B）重建字节
sha256 对注册历史值逐字符判等（我 01:52 独立 shasum 复核+各 28/28 OK
实跑+外置备份同哈希三件判等），ARCHIVE-PROVENANCE-aedae32.txt 写明
重建出处非幸存原件。整改生效：覆盖前先归档，每代独立文件名。清单
不入库（git ls-files 零行），实体 /tmp+机械盘双落，CI 无法复算；与
b0c 十四项清单 4902c3e8（1833 B，我实核判等）是两个对象不互证；harness VERDICT GREEN checked 26844/IDENTITY 13/raw_equal 69/
added 25/removed 4/unapproved 0；新 linked-gate.txt a56414f0 对
e6a4c4f 代 51c37d5c 我 diff 实证恰 1c1 gate sha 一行（8b9ce841→
18622b90）；disasm 64744637 逐字节等；测试面 40 passed+15 subtests+
母体 287；52 流 semantic_red 空；六锚 GREEN。18778 真实样本端到端
复核收讫：normalize(17 样本,真实 17 -t)=722de107…/93555245 B 与
成功包 disasm 逐字节等（我 shasum 判等，三方一致）；还原头行后
64744637 判等；parse 真实表=冻结 14 表 40167 条相等零残留；行数
口径三方定稿 wc -l=161768（161769 系 split 尾空串口径）；479 构成
我独立实测 l 476（F 413+O 63）+w 3（F 2+O 1）=F 415/O 64；487
口径根源=58622 名字后缀模拟含 8 条 d *UND* 行，runner 只给 l/w 行
加前缀（479+8=487 恰闭合）；18778 撤销前已落锁七三行锚经 58622
逐项核验成立作冗余互证保留，主线无需采用。LINKED-GATE 域双通道
全绿收口。成功包七件实算：output.txt=run.log=4a77c614…（10501 B）、
binding d4007c44、selftest 99ef9295、SHA256SUMS d1b3f06a。
PROBE-GATE 域 fresh 复跑 141 passed/97 subtests（44.13s，gates 34 组
+decoder 107 用例）。夹具 DIALECT.json
46c24b0b…+17 样本 xz e152ccd4…（未压缩 8d01612f…/96012633 B）+symtab xz
b286379e…（未压缩 abf54bcd…/7884494 B）+movk 夹具 268665bd… 判等入库。
CI 回收：2c97cfb 双 CI success（48767112014/48767112000）；8cff894
validation/package success（48781352193/48781352219）+linked-gate
48781352388 failure（嵌套布局，6a3e557 已修）；6a3e557 validation
48782584901 success+package 48782584924 success+linked-gate
48782584904 failure（selftest 全绿后 parse_rich :371 零指令断言，
runner Xcode 16.4 objdump=Apple LLVM 17.0.0 第三方言，本机冻结证据
LLVM 14.0.3；fail-closed 生效，处置已闭：取样步 26e053f 取实测样本
8d01612f 后按 58622 方案 B 落显式规范化器，e6a4c4f 已落库）。CI 回收
现值：e6a4c4f validation 48813926448/package 48813926829 success+
linked-gate 48813926632 failure（.hidden 前缀，已修 b0716cc）；48cedaf
validation 48817163065/package 48817163002 双 success；ad6b2be
validation 48821128155/package 48821128100 双 success+linked-gate
48821128145 success（修法后首跑转绿实证：全步 success，stripped 判等
步过，binding gate sha 18622b90/producer ad6b2be/offline-only，成功包
artifact 16542617551 digest 7b4df57d… 下载判等，SHA256SUMS 4/4 OK，
fresh stripped 独立复算=f9e032ab 逐字节等，run.log 10501 B 非空，
真实 17 -t 进包）；aedae32 validation 48821661328/package 48821661460
双 success（只动 dialect 测试不在 linked-gate paths）；ae1935f validation
48828035974 success（885 passed/71 skipped/416 subtests）+package
48828030572 success；44d2f48 validation 48832050558+package 48832050601
双 success（派生批 Actions 实证，新契约 18 用例与计数锁在 runner 实跑绿）；
43e3f25 validation 48832827494 success；c47fff6 validation 48835981412+
package 48835981252 双 success（修批 34 用例在 runner 实跑绿）；30B 实验
package 48834203118 success（head 29b5737，与接线轮分列，真值已回填
binding）；d76777b validation 48841202365+package 48841202404 双
success（02:00 我 gh run view 实查，head 逐字符判等 d76777bcee…；
6908aef/a570c61 为同链中间头，push 后 Actions 按最新头触发，d76777b
双绿即链尾收口）；本陈旧钉更正批落库后新头双 CI 待回收。
LINKED-GATE
正式 Actions 链条首次全绿闭合。58622 入库版 6a3e557 全量重签 GREEN
（manifest rev2 sha 2de8ee19，17 条产物，linked-gate.txt a8946a1d
与冻结代逐字节相等，44 形 semantic_red 空，缺陷 k 按已知缺陷登记）。
缺陷 k 三红五绿八形合同已实现并锁进
test_y35a_movk_defect_k_contract.py（C1/C2/C8 修后双空，C3-C7 五绿双
0x41，夹具 movk_generational_matrix.py sha 268665bd 逐字入库按 AST
提取 CASES，三代同判证历史继承非 bc2cb702 回归）。RED 先行 17 failed/
8 passed 实证后实现：规范化器 17/17 绿（锁 1 全文件判等=规范化器输出
替换 line 1 路径头后 sha 64744637 逐字节等，非抽样）+movk 合同 9/9 绿
+母体回归 331 passed/226 subtests+selftest 绿。95 形全普查（23+6+6+
13+9+14+16+8）冻结门对修后门逐形 diff 仅五形翻双空=movk_bl_barrier/
movk_blr_barrier（与 C1/C2 同流双登记）+C1/C2/C8，零错误零意外回归
（census_flips.json）。18778 独立端到端回放收讫：其调 8b9ce841 规范化
器输出 93555245 B 与冻结 64744637 逐行比仅第 2 行头路径差 5 字节，
换行后哈希回到 64744637；adrp 84323 注解+15 裸行全中失配 0，换打印
目标参照全失配（两量分离三方闭合）；其台账 10.64/10.65 自我更正收讫。
58622 重签请求已发（新 sha 表+52 唯一流验收含 C1/C2/C8 翻双空），
18778 已请完整新鲜验收。A 形双轨并行（58622 二十七节裁定
依然成立）：新夹具 ldr x8,[x20,x8]（窗口自消费，与 B 同流别名）期望
双 0x77；旧夹具 ldr x8,[x8]（裸绝对地址非窗口访问）期望双空，联合
台账 old_A_bare_absolute_boundary 单列，入库 gate 双轨实测确认；gap
块 rich-only 按 outline 独立入口契约登记非缺陷（58622 gap 驳回+
storage 最终残余矩阵红清单恰 movk 两项，三方一致）。18778 十七件
双侧印证全命中收讫（zs-expanded 复跑必带 expect-in-class 1）。
run plan 已升 rev6.18（.hidden visibility 前缀修法+workflow 取样面补全批，
判据面与发布协议零改动 sha 仍 6f2757a7；rev6.17 降历史引脚）。取样步 26e053f+台账笔 36b941b 已推送，
linked-gate 48789260949 预期红产出方言样本（disasm sha 8d01612f，
96012633 B，wc -l 1639150 行）已实读：LLVM 17 对 14 六类排印差异
（融合大端字节列/立即数十六进制但 lsl、lsr 移位量两代均十进制/
注释 124805 行全为等号注解其中十六进制 1232（cmp 899/add 190/sub 102/
cmn 30/adds 8/subs 3）非十六进制 123573（正十进制 118016+负数 5557，
全 mov 物化，14 侧无注释故规范化删除）/
adr 绝对地址对 14 相对位移 3201 行/adrp 注解选符号不同/
19 个新解码词=6 smc+13 SVE 伪解码），规范化对照 26855/26863 符号
完全相等、余 8 符号只差 19 词，语义完全同源。处置升级为 17→14
显式规范化器方案（58622 方案 B 裁定+五锁，锁六后补为六锁，已全部
实现落库），adrp 注解生成规则已
实测闭合（两量分离，18778 台账 10.65 更正后三方一致）：打印地址=
page(pc)+(imm21<<12) 两代 84338/84338 全中；注解符号查找参照=
pc+(imm21<<2)（LLVM 14 符号化位移 bug，与打印地址是两个量），过滤
d 调试项符号表最近前行符号同址取文件序最后，全量 84338/84338 行
命中含 15 裸行，规范化器确定性重算无需查表（同 target 83957 处
注解冲突证明注解依赖 pc）。58622 自写代码独立复核 GREEN；注解
三形态实测 sym+offset 81862/零偏移 sym 2461/裸 15；锁六（规则
单测六件）裁定收讫；runner 侧 17 的 -t 方言待下次 dispatch 取样，
符号表空表 fail-closed。本机 objdump --no-print-imm-hex 旗标
实测输出与冻结 64744637 逐字节等。验收集裁定三方一致取 52 全并集
（42 台账∪44 矩阵=44 唯一流+缺陷 k 8；共有同流 41，storage 消息中
40 系其报告自注的局部口径；「运行登记 52=44+8」仅历史运行口径）。
storage 报告盘上实测 sha 现值 109b9957（23:25 mtime，197754 B；
e72786d0 系 22:27 历史快照，其声明 1f7c75eb 仍待其复核）。
规范化器+六锁+缺陷 k 八形同批新冻结已落 e6a4c4f，RED 先行已实证。历史链：7a47626+8385ab3+b0c75b5+65d61ca+
99b3cb3（pre-mark 锁批，双 CI 48766137674/48766137708 success）。
LINKED-GATE 修复批+终版收口批已全落（LOG 18:05 条全登记）：P0-A
双方言解析（fix7 二支+零函数零指令双 assert）、P0-B post-call 新基址
放回、统一合同双模型、零缩放三锁、45 处吞异常锚+哨兵、HOST_SCOPED
案一+豁免退役、plain write-then-load 孪生、plain 残值基址拒绝、
PARSE_PINS 三层硬闸（函数数+指令数+空符号集合，候选 26863/1584032/2，
exp29 26862/1583615/2，exp28/27 26872/1587605 与 1587541/10）、
fired==pinned 显式空集常量、注释截断加固。工作树终版候选 gate sha
`9573412544acee4f...`、tests sha `105fdb1389e36bd7...`（239 用例=
226+13 新锁）。58622 v10 冻结首验确认「已批事项全落」零回归。
38 文件 CI 等价全套 fresh 790 passed/73 skipped/372 subtests
（86.56s）。实物 dry-run 已回收 rc0（候选 macho 9d63edf8/基线
eb1c6a3f sha 判等过，输出 /Volumes/Mobile/unixnu-work/
exp30b-final-dryrun/），现场生成候选 disasm sha 64744637 对钉值
判等且对冻结参照 cmp 逐字节同；对 b4-land/output.txt 冻结参照
diff 全落四类预期变更（gate sha 行/四补丁身份行新增/parse-pins
四行新增/negative 23 槽文案行），无未知变更。58622 v11 冻结对
首验全绿（239+18 夹具全 MATCH+118vs113 宿主口径差闭环，rowsets
无需重导获同意）。下一步：落 commit 推送发 58622 终版 sha 声明。run plan 现行 rev6.13（LINKED-GATE 修复批②+b3+b1
extent+b4/island 落地，设计文档字节未动仍 rev6.12，补丁与发布协议
零改动，sha `6f2757a7...`）。真 prefix `9d63edf8680cdc46` 已三层
哈希判等回填。LINKED-GATE 30b 落库推送链 914b943/699ebf6/83d834c/
8ad4bd2/2ff860f（正例 skipif 修 CI 环境红），2ff860f validation
48598863891 success；最近 package 证据=83d834c 48596377403 success。
rev6.13 批已落库 d9f4276（gate+测试耦合笔）：gate sha 19b93352...、
测试件 sha 328fd0b9...（99 用例=81 存量+18 新增，加母本 22=121
passed 1.98s fresh 实测；commit blob 对双 sha 判等）。
b4=慢路径 2222 函数 2758 分支行随同符号 run 起点差重定位放行，
run 锚取代块首锚；island=目标落 gap 的传递闭包证明，三行钉表
closure 56/517/1 词，三方独立解析器对账 bad 全 0（58622 两条修订
落地：闭包取代首终止即停、字同不是放行条件，四形态红绿）。
基线 macho 第三参 sha 钉 eb1c6a3f...（12,903,848 B，实物
/Volumes/Mobile/UniXNU-build/artifacts/48345783934/kernel-unpacked/
kernel/mach.development.t7001.unstripped），readers 缺任一 island
fail-closed。b3/b4 互斥（18778 完整路径重放实证，caller 集合交集空，
无去重）。双路径实物 dry-run rc0（/tmp/exp30b-gate-work/b4-land/
output.txt+run.log），对冻结参照 537589ad... diff 恰 15 行增删；
checked 26844 不变，raw_equal 名单 7→69。CI 等价全套 37 文件 fresh
复跑 645 passed/73 skipped/355 subtests（97.49s）。docs 笔 8d3cc3f 已 push（远端 sha 判等），新头 CI 双绿回收：
validation 48722707876 success（648 passed/70 skipped/355 subtests
22.96s，CI 有实物多绿 3 例）+package 48722707910 success（evidence/**
在 paths 内本轮触发）。三方终版材料已发（18778 四件+确切输出文本/
58622 增量重签请求/17415 新 sha+七页裁决批催办），签核 2/3 回收：58622 增量重签 READY（锚 7a257f4，RESIGN-READY.md，
身份头计数更正按 9 采纳）+18778 三线复核全过+八行口径钉死（分组键=
目标 run 符号名，样本元组第三字段=块基差 v1 废锚对照值，第四字段=
run 起点差；八行 branch/run delta 全 0x164，落库候选新鲜复算
multirun-verify.txt 判等，13:40 条计数分歧闭案）。17415 仓外验收+
七页裁决批待回收（其复核输入已备 /tmp/exp30b-helper/page-batch-7/）。
blocker 4 解法确认：validation 只跑契约测试，LINKED-GATE 正式产物
需新增 Actions 接线。
exp31-binding 同型引文属历史证据闭包锁定件，保留不改写
（LOG 22:27 裁决）。

## 环境事实（已实测）

- 一切编译、单测、源码应用与静态检查均在 GitHub Actions 执行；本机仅
  存放工作树与 `/Volumes/Mobile/UniXNU-build/artifacts/` 产物。
- 官方上游同步至 `0ae5817`（20 子模块对齐）及 10 独立仓；参考
  `UniXNU-kenzo`（`cefdb82b`）、`hakios-xnu-kernel`（`e72c3edd`）已镜像。
- 设备 `efff9d92` 处于 `fastboot`（`lk2nd-msm8916`）。

## 当前进度（详见 LOG 2026-12-10 20:20 条目）

- 2026-12-12 23:40 增补（详见 LOG 23:40 节）：exp40 G4 落库四笔已推
  （ed87aad 落库本体+8027cba wiring_commit 回填+ceb8cbf gitignore
  白名单/57 页/跟踪回归锁+ c010476 30B decoder pin repin c55327a7），
  远端头 PUSH_EQUAL c010476。两 CI 红均根因修复：48991452054=
  gitignore *.bin 吞 57 页假绿（#155 同型，LESSONS 已记）；
  48992124449=30B doc-pin 锁按设计咬红（共享解码器第四键纯增量）。
  c010476 head CI 双线在跑（validation/package），全 focused 47 件
  本机 fresh 在跑，回收后补记。exp40 bound_blockers 6→4（余入口
  脚本/run-plan/LINKED-GATE/READY），bound=false 保持。17415 新报
  7c3f49ed 耐久副本判等+claim16 恢复包 109 件独立复算 102 OK/7
  语义件 DIFF/0 MISSING 与自述一致；B4 slice2 终裁收讫（observer
  步长编排已修 a62d186，余 Address 越界/读写互斥两项转编排处置）。
  G5 草案重派离线子代理在跑（输出 round-exp40-g5-draft-20261212-2330）。

- 29b5737 头 CI 已回收：native 48529967159 success（kernel_sha256=
  9d63edf8680cdc46...，size 12903840，三层判等）、tf/package success、
  validation 唯一红=占位 prefix 显式红（回填后此红应消失，待新头
  run 验证）。
- 条款 B 撤回三方一致（18778 反例+主线程独立实读 patched 宿主源+
  58622 作废原 HOLDS 签核重签 READY）；69 页矩阵已按真 prefix 重生成
  （--check 0 失败，SHA256SUMS 69/69 OK，文件哈希 87507113...），20 页
  载荷修复同型，63 负例维持 rc3。
- 主链 order 38 append 观测补丁，0..37 零改动；变体链 0..36 落地，
  0..35 对 pin blob 判等；两链 static pin=d1e655e5...，provenance
  789939e8.../169b7a47...，audit 两链 source-bound-verified。
- 历史闭包：pin head `925773a` 三 run success；exp-31 上机完成
  rate=1521.5 Hz 非风暴，vfs_mountroot 双零；风暴归因待 exp-30b
  单变量对照裁决。
- 选择性残窗修批（2026-12-12 11:51，详见 LOG 同日 11:55 节）：
  五窗闭合（N14 partial 自锁/N14 fstat-remove 换代/N12 已完成代
  读故障失败关闭/N12 check-link 窗 flock 持到 link+复查/N14
  creator-fstat fd 泄漏与空锁遗留），共享 helper
  _restore_foreign_quarantine 对称落 boot 与 capture。落库契约
  90 用例全绿，八文件普查 284 passed/406 subtests，回退红七锚
  在 HEAD 旧字节全红，17415 四场景探针对新字节 6 行零违例，
  binding 41 项复演 41/41 rc0+篡改负控制恰 1 FAIL rc1。项四
  （N10/N11 stat/link 故障所有权记录缺失）按 58622 异议明写
  接受为残窗，binding notes.selective_residual_fix 已登记。
  boot 01691e95/capture 68580e9b/契约 b1943003/binding 328dc9a8。
- 断言增强批（2026-12-12 12:40，详见 LOG 同日 12:40 节）：四用例
  断言由存在性升级为 inode/dev+字节双锚（SAME_TEXT 补外来 inode/dev
  判等+字节保真；fstat-remove 补最终 inode/dev 判等；两 N12 补隔离
  保留非空+kept 字节等于外来代），17415 完整四项合同与 58622 仓内
  增强项闭合，实现字节零改动。焦点 4 passed、全契约 90 passed、
  八文件普查 284 passed/406 subtests、回退红对 986aeb8 旧字节
  3 failed 1 passed、四变异控制组+m2b 变体各拒对应断言且 m2b 对
  真实字节绿。58622 v4 六锚对 e7dde91 字节 6 passed 全绿，17415
  initial-fstat 探针新字节三迭代零违例。test 笔 56e9969 推送判等，
  validation 48931772147 success（981/72/512 不变）。契约新 sha
  f537f85a/90 用例，boot/capture/binding 未动。green-audit 静置
  补迁收讫（diff 零行），八静置大件迁移全部收口。
- 残窗修批（2026-12-12 13:40，详见 LOG 同日 13:40 节）：17415 对
  e7dde91 守护复核两条补充残窗闭合（报告 322f59e8/探针 d45f8ec3
  判等收讫）——①boot 初始清理 creator-fstat 故障后零字节 foreign
  换入误删：re-fstat 仍开 creator fd 恢复身份走 inode 守卫，恢复
  失败则失败关闭，空文本启发式删除，fd close 按 creator_fault_path
  键控防恢复成功后泄漏；②boot/capture 同形 helper 最后 completed_now
  返回 PENDING 后 os.link 窗内非协作完成代复活：link 后仍持 flock
  内复查+inode 守卫撤销 link，copy 留隔离，故障失败关闭。四新锚
  修前 4 failed 全症状句修后 4 passed；全契约 94 passed、八文件
  普查 288 passed/406 subtests（284+4）、17415 两探针修后各 red=0、
  五窗强化 15 red=0、58622 v4 六锚 6 passed、gen8 post-fix
  30 GREEN/5 RED/0 FAIL（五红恰既有零新增，N27 两支绿）、binding
  41 项复演 41/41+篡改负控制恰 1 FAIL。三方判决收讫：58622 对
  e7dde91 增量签核通过+gen8 判等（READY 累计完整，账本 67.38）；
  18778 e7dde91 冻结 25 景零移动（台账 10.136），空闲待派活；
  17415 全量 READY 唯一义务即本两窗，待其新头独立复验。7281d82
  docs 头 validation 48932583811 success（981/72/512）补记合入。
  fix 笔 b91fc4d 落库。boot 36579e88/capture fcd53c07/契约
  81fc38ff（94 用例）/binding 9aa58e1d（entry 两 pin 重钉+
  notes.residual_gaps_fix）。post-link 复查到 removal 指令窗与
  项四 N10/N11 维持残窗登记。
- BOUND 翻转批（2026-12-12 16:38，详见 LOG 同日 16:38 节）：三方
  READY 齐实证——58622 台账 67.51（b4-adjudication.md dd4d8c75/
  378160 B 前缀锚实算命中）、17415 首跑对象全量 READY（report.md
  :2412 判词+七件引脚交叉判等+SHA256SUMS 29/29 fresh+两 artifact
  API digest 实查，报告现值 898c973e/2472 行含 16:24 追加节）、
  编排 16:26/16:33 双路定性收讫（G0-b tar 直核 .trustcache 38261 B
  06836b6f 三方判等+G0-c firmware-inputs 哈希链完整）+raw 对比预案
  备产。17415 三项分栏定性入 Rulings 18+G0 检查单显式行 G0-a/b/c
  （①workflow 包时源代际差异=20 行纯 on.paths 触发过滤新增零构建
  配方改动，package_source pin 3d76711e 对 29b5737 blob 实算判等；
  ②解包呈现缺 .trustcache=tar 内实在，物料零缺件；③固件原始输入
  外源不内嵌=预期设计，可复现性登记）。binding 翻转 bound=true/
  bound_blockers=[]/notes.bound 更新（对 HEAD 键级 diff 恰三键，
  python json 规范化往返判等，新 sha 2d65dbed/28223 B）；run plan
  升 BOUND（新 sha edaf042e/92670 B）。契约五编辑：bound 断言改
  双向不变量（bound == blockers 空）+boot/capture 两 main 负控制
  显式注入 bound=False+manifest 计数配对契约同代比较，94 passed
  （tests 新 sha df68a20f/129605 B）。并发披露：order-39 在途批把
  probe_gate 44 写进活 binding（读改写竞态实测，我三键幸存），本笔
  还原 43 配对 HEAD workflow；44+miniamfi 清单行归 order-39 批成对
  落库，binding 写权到首跑收口归主线（已通告）。四件核心：boot
  36579e88/capture fcd53c07（未动）/tests df68a20f/binding 2d65dbed。
- exp-30b 恰一次首跑收口（2026-12-12 16:44-16:56，详见 LOG 同日
  16:56 节）：第三十二次上机 RAM-only 零持久写。boot rc=0（G0 六项
  全过+baseline accepted 判等 exp-31 526471c4+boot OKAY
  wall=08:44:59Z+27s watchdog 无重枚举，usb-watch 1.8s removed/
  35.8s added 同型）；capture 独立进程 rc=0（attempt 1 收 69632 B
  新页 7a2184ea…/prefix 判等，代际删锁，ended=08:45:41Z）；
  device_run_allowed=false 立即回写（16:46）。解码 rc=0（不带
  --reserved-slots），自带 adjudication=INCONCLUSIVE-ATTRIBUTION
  （W=6，0x4E=1/0x4F=2 早窗快照跨窗混叠，rate_window=35844，
  DEC 桶 50002/99892/P=0，RQ=50013/RQn=1，C6-LONG-SLEEP，C7 第 2 秒
  判读式作废入 LEARN，C5 不可评估），不读成 H1 证实。RESULT.md+
  SHA256SUMS 13/13 OK+双落 19/19 OK 判等零不符；run-plan 解码 sha
  回填（db5331d2）；raw 交编排独立对比（16:53 delivered），58622/
  17415 通报同发；17415 creator 包限定判词采纳登记。证据笔 2f06348
  落库（RESULT/SHA256SUMS/captures 三页/两转录/decode/ended 账+
  run-plan 回填恰十文件）。四件核心零改动。order-39 中间态通知
  收讫（其自身套件在跑，HEAD 配对 43==43 绿确认），最终回执待通知。

## 下一动作(历史清单:30B 链已执行完毕,19:29 注)

（19:29 注:本清单系 30B 时期旧待办,下列第 1 条链已全链执行——30B binding
bound=true/bound_blockers=[]、run-plan :3 BOUND(2026-12-12 16:36 CST)、
恰一次 boot OKAY wall=2026-12-12T08:44:59Z(RESULT.md:44)、首跑收口立即回写
device_run_allowed=false(RESULT.md:60,16:46 CST);第 2 条裁决批已落库(本段
已勾掉项自证)。原清单字节保留作历史,wb1e6k25o state:538 P2 由本注闭合;
当前活链见头部现态段与 LIVE-TARGET 当前节:下一候选=exp41,新计划+G0+恰一次。）

1. LINKED-GATE 域已双通道全绿收口（48821128145 全绿+58622 aedae32
   重签 GREEN manifest e6608dca+18778 真实样本复核，三方判等）。
   下一步：17415 新 sha+七页裁决批落库（催办已发）→17415 仓外验收
   回收→PROBE-GATE 正式产物走 Actions→30B 实验 package dispatch
   （native_manifest_path=ci/native-build-manifest.r208-exp30b-v1.json
   +native 锚五参已 API 实取判等）→实验包 artifact 下载解压后
   boot-args.bin shasum+期望字节串实测回填两键（禁预填），binding
   package_*/img_* 系列键以 artifact API 真值回填。派生
   exp30b_boot.py/exp30b_capture.py 已完成（44d2f48，boot 5a87125a/
   capture 464dc354，模板 sha 48ac73d9/b521e8d5 判等，仓内
   evidence/tools/ fb2/usb_watch 哈希先验后用）→五 blockers 全闭后
   binding 置 bound=true→
   协作全量 READY→run plan 升 BOUND→G0 后一次上机。合入 main 的
   PR 时机已可提用户裁决（方言批+缺陷 k 批+.hidden 批全落定全绿）。
2. 17415 七页跨窗物理冲突（33/52/53/54/57/71/72）裁决批：生成器与仓内
   构造器补机械写序卫生断言→重生页/expected/SHA256SUMS 一批落库；
   0x88=0/W>=1 瞬态吞并 0x87=0 残留点同轮裁决。
   已勾掉：N3 契约表 is 身份比较（8ac80a3 值比较+用例锁）、N4 空串
   关保留检查（d73cfbb fail-closed+用例锁）、gates 落库（3cf84ea，
   清单 36）。table.md 裁决：正式剔除（16:11 手工派生表陈旧，
   expected.tsv+probe-matrix.json 为机器可核真源；人类可读表如需
   由 gen_probe_pages.py 派生，禁手工维护）。

本地提交自主；push 已获用户永久批准（LOG 有裁决），上机仍受
BOUND run plan+G0 与 `device_run_allowed=false` 约束。

## 禁止

flash、erase、GPT、RPMB、eFuse、relock、adb 数据操作、`device_run_allowed=false`
期间任何上机、`oem debug readq >= 0xa0000000`、覆盖备份/LKG/账本。