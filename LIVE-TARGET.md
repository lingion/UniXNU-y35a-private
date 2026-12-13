# UniXNU 实时目标

更新时间：2026-12-13T19:29:00+08:00（第四勘误批:wb1e6k25o 收口,历史节 10:40 节坐标注）。唯一目标仍是让 iOS 12.4.1 在 vivo
Y35A 真机启动并可交互。D1、D2、D3 均 NOT_MET。

## 当前阶段：exp40 恰一次已消费判读 M1-REGISTER-HANG，exp41 DESIGN 批落库 CI 双绿，SOURCE 批推进中（2026-12-13 14:55）

exp40 首跑 13:20 CST boot OKAY wall=2026-12-13T05:20:26Z，capture 第 1 次
取页 76649042（prefix 6e4dc340cd2e8f48 判等），decode rc=0 判读
M1-REGISTER-HANG（0xC5=3/0xC6=0，挂在 hfs_sysctl_register 调用内），
device_run_allowed=false 立即回写；恰一次合同已消费禁同候选重试。
M1 根因三方确证（审计脚本 973430c+主线独立复跑 1470 set/89 ctor/8 自环
判等）：hfs 内核内编译继承 XNU_KERNEL_PRIVATE 双路径注册，4903
sysctl_register_oid 无重复保护，二次 SLIST_INSERT_AFTER 生成自环；
精确自旋位置由 exp41 游标钉死。exp41 DESIGN 批 697a31c（order-40 观测
patch 6b49ec7b+单假设合同+六分支预注册判读表）CI 双绿
（validation 49077455158+package 49077455222，gh fresh headSha 判等）；
SOURCE 批双清单已派生，契约测试+wiring 收编后落库→dispatch 构建→
LINKED/PACKAGE/PROBE-GATE→新 run-plan→G0→恰一次 boot（归主线唯一执行）。

设备门现态：bound=true/bound_blockers=[]/device_run_allowed=false/
authorization=G8 日窗口凭证链保留（非 null，872de21 登记）；入口
verify_bound 因 dra=false 按设计 REFUSE，exp41 上机须新候选完整门禁
+新 BOUND run-plan+G0。双锁 absent（30B 残锁 KEEP 裁决在账）。
第三勘误批（本批）：四缺陷十坐标行内注+LRS append-only 注记、时区缀
双落点奉改（16:44:59Z→08:44:59Z，原件判等）、三现态文档同步；
详见 LOG 14:55 节。17415 第三/四批+补充终裁与审计助手回写清单已收讫
并主线程序复核后收编。

## 历史阶段：P8 行号锚勘误批已落库（e2272e6）CI 双绿，四方复核三方回执收讫、17415 在途（2026-12-13 11:52）

G6 翻转批 0baf10b（10:19 CST，validation 49056360098+package
49056360133 双绿）已由编排三预告核验 PASS 收讫（10:41 函，身份/
四叶键/八处行面/互锁红绿/双锚全判等）。其后 P8 行号锚勘误确证
（审计 10:43 发现+编排实物确证+主线独立复核 CONFIRMED，三方一致，
双方独立发现等级并列照 notes.bound 先例）：run-plan :299 行内四组
行号 :242/:243/:231-233/:234-236 系母本 dfa26cab 坐标误冠派生
cb02a71f 名下，派生头恰 3 行注释致 +3 偏移，派生真值 :245/:246/
:234-236/:237-239；缺陷限 :299 行内字面量，双锚/脚本本体/语义面零
影响。处置=显式后继勘误对象 e2272e6（parent 574c84f 五状态件同步
批，validation 49057907328 success），不倒改 0baf10b 历史字节：
run-plan 恰 [299] 一行（程序断言）+binding 恰一叶 /run_plan_status
（leafdiff 程序断言，bound/blockers/dra/auth 零触碰）+backfill 三处
常数重钉；g1 绿 577P+1S+32sub rc0（126.71s），g2 回滚红 2F575P+1S
rc1 两红全症状句（status 整串钉+整文件 sha 钉）零 DID NOT RAISE，
恢复三 sha 判等后 g1 fresh 复绿（142.79s）；当日双锚 fresh 63/63
rc0+负控恰 1 FAIL（entry script exp40_boot.py，新态合成夹具
23719f21），双输出 sha 1ca28458/b8f96f01 与翻转批归档逐字节判等
（确定性输出）；归档 round-exp40-p8-erratum-20261213-1052 SUMS
11/11 OK（172acf01），restore 三件判等 a7055fc3/2e550a88/4103bc89；
编排在途预核收讫（10:56 函，其沙盒同型手术 1075 行判等差恰三行 sha
字面量，其档 SUMS 9/9）。e2272e6 validation 49059436436+package
49059436443 双 success（watch btiuuj2ss rc0+gh 实查 headSha 判等），
LOG 收口 d6d9709。HEAD=origin PUSH_EQUAL。

当前冻结三元组（勘误批后）：run-plan f7db7b8e…/58952 B/305 行；
binding a3044ab1…/19264 B；backfill 0c714d85…/57370 B/38 用例；段3
(266-288) sha 9309b3e2…/8194 B。boot_capture 144ae9ed/normalize
8cffbfa1/disasm_pins 110f96ba 零触碰。bound=true/
bound_blockers=[]；device_run_allowed=false/authorization=null，
入口 verify_bound 按设计 REFUSE，G8 注册批前零设备操作（14:55 注：本段系
P8 时点历史原文；现态 authorization=G8 日窗口凭证链非 null，见当前节）。notes.bound
落库版 1171 字符零触碰（长度口径备案见 LOG 10:40 节：1171 真实坐标/
826 演练占位/747 修正前，三版均含 bound stays true 修正句与 30B
:117 不继承登记）。（19:29 勘误注:「LOG 10:40 节」当日不存在,长度口径备案实落
LOG 10:26 节 :8787——当日 10:xx 节头仅 10:26(:8775)与 10:58(:8790),程序扫描
10:40 零命中;1171/826/747 三值本身与冻结 binding a3044ab1 判等无误,缺陷仅
节坐标。wb1e6k25o coordinates:38 P2 由本注闭合,历史原文保留。）

四方复核（勘误落库函 11:02-11:03 齐发，均对新终值）分栏现态
（11:52 更新）：编排终验 PASS 收讫（11:12 P8 六项+11:36 措辞勘误批
六项，主线独立复核全判等）+58622 67.148 P8 两对象分栏另签 PASS
收讫（11:14，登记号 67.148，g2 独立复跑与双锚双逐字节判等，其
ADJUDICATION 挂起解除，对象级 BOUND 放行以 e2272e6 重出维持至
HEAD）+审计助手四锚点复算全中收讫（10.274 系列：run-plan f7db7b8e
恰[299]/binding a3044ab1 恰一叶/backfill 0c714d85 恰[485,487,527]/
段3 9309b3e2 沿旧；7cd5ad9 内容身份确认函收讫：21 仓+9885 对象零
命中，内容身份唯一等于父版 run-plan 1d37f6c9，属沙盒侧标识）+
17415 当轮冻结复核（七项判据）回执在途（其 ef1b495 P12 延续发现
已由 a558f13 闭合，已回函告知）。任一新缺陷/越界/互锁失配
即走预注册 ADJUDICATION 回退路径，历史只追加。G0-a..d 物料门禁
主线 fresh 复核 13/13 MATCH 已在账（落库前按检查单逐项重核）。
下一步：17415 回执收讫→G8 编排另行确认授权+授权函正式出具（草案
已备，九项实测占位禁预填+两层凭据+同笔三写授权+30B 残锁 KEEP
裁决附录；手术常数以勘误后新态重算，演练 OLD_B=0afa9692 已过时）
→G8 注册批同笔三写（dra=true/authorization 非 null/入口
verify_bound 增 authorization 检查 AUTH_GATE_HUNK+受影响契约引脚
同笔重钉）→P3/P4 入口 sha 回填→58622 条款③其核→G9 恰一次 boot
（RAM-only 全门禁+G0）→立即回写 dra=false（bound 保持 true，
authorization 记录保留）→G10 解码判读（--expect-kernel-prefix
6e4dc340cd2e8f48，基线 exp-31 526471c4/69632 B，含 C9 IGROUPR
RAZ/WI 判别）。G10 后第二加固批（68e9f52 归属已裁入内+gate 四修+
第 9 :3082 注释 328→339+p3 头 :7 措辞精化）与 P11 实跑回填
（P12 状态行改写已随翻转批同笔执行，run-plan :302 MEASURED，
不再列待办；11:32 措辞勘误）。双锁 absent（30B 残锁 device-lock.txt.lock 未跟踪 30B
KEEP 不入，归 G0 前锁协议批，正式裁决随 G8 落 LOG）。零设备动作
维持。

## 历史阶段：G6 恰四叶键 BOUND 翻转批已落库（0baf10b）CI 绿，四方落库后复核在途（2026-12-13 10:40）

GREEN 三信号收讫（清单 Q 节）：17415 正式条件式 READY 函 23f259c1/
3643 B/31 行（四条件在函面，编排独立核验 11/11 PASS）+编排时序裁决
（本会话裁决一，LOG 29294a4，30B 先例 e9fbdd0 16:42:06 独立实证）+
本会话收讫登记；58622 67.143 两裁收讫+排批确认在账（台账前缀
abad1b8e/764030 B 判等）。翻转批 0baf10b 落库 10:19 CST：真树
run-plan 八处（:3/:260/:270/:281/:294/:299/:300/:302，真实收讫坐标
替占位），binding 恰四叶键（bound/bound_blockers/notes.bound/
run_plan_status，notes.linked_gate_closure 行尾逗号系 JSON 分隔符
解析值零变化），backfill 七处重钉（六处改值常数程序实算：两枚
整文件 sha 钉+BLOCKERS_PIN+status 整串锚+行 3 状态行钉+段3钉；
第七处为 _STATUS_RE 正则扩 LANDED-(?:DRAFT|BOUND)，系正则非常数；
11:32 措辞勘误，严格口径）；g1 绿 577P+1S+32sub
rc0 两遍（60.35s/61.62s），g2 回滚红 8F569P+1S rc1 零
DID NOT RAISE（五钉+三条件锁腿合法扩散；其中七红为症状断言，
第八红 reject_pseudo_authorization 腿为 pytest.raises Regex 失配：
期望「伪授权」实得 dra 纪律句症状——回滚态下先咬共享纪律钉，
仍系真症状非环境错；11:32 措辞勘误，原「全症状句」口径过宽），
恢复判等后 fresh 复绿；
当日双锚 fresh 63/63 rc0+负控恰 1 FAIL（entry script exp40_boot.py）
按检查名全 MATCH；归档 round-exp40-g6-flip-landing-20261213-1020
SUMS 12/12 OK（673a800f），restore 三件对翻转前身份逐字节判等。
validation 49056360098 success（watch bym2f8zct rc0+gh 实查 headSha
判等）。彼时三元组 run-plan a7055fc3…/58558 B、binding 2e550a88…、
backfill 4103bc89…（已由 P8 勘误批 e2272e6 显式后继更新，见当前
阶段）。四方复核当时余 17415/58622/审计助手在途，编排 PASS 收讫。

## 历史阶段：批 B+A2 三域+两前提修+G8 措辞批全落库全 CI 绿，余三方 READY 单 blocker（2026-12-13 08:04）

硬化战役自 05:34 同步点以来全部落库（LOG 05:55-08:00 各节为真源）：
P2 存在性持久锁 28bf7ee+P13 勘误 3c0d0ae→G6 binding 离线复演 63 项
全 MATCH+负控制恰 1 FAIL（91cae82，归档 9/9 OK）→17 项加固裁决
（6151f74，硬化批提前至 BOUND 前）→硬化批 A 六笔 fabc868/f3acf42
三线 CI 绿→六项发现终裁+批 B 注册批 66e3bef+批 A2 两域
00da533/68e9f52→预置红窗先行小笔 4ed61af→批 A2 backfill 域
dcc6494+前提修 4acc647（同缺陷类第二处，负控前提合成显式）两线 CI 绿
（49042055220/49042055236）→LOG 收口 3452c1f CI 绿→G8 措辞注册批
8f55ab2（run-plan :270-271 注册步明文+三文件 sha 互锁同笔重钉，
r1 红 3F162P→g1/g2 全绿）→LOG a927003 validation 49043254931
success+CI 补记 0090dc5 validation 49043465794 success。8f55ab2 package
49043150468 success；其 validation 49043150463 系同分支新推
concurrency 按设计取消，载荷由 a927003 判等覆盖。

新冻结身份三元组（G8 批后）：run-plan
1d37f6c9417cb3c1403e6e66ff45f7a6555aed110b459136e31ea0759d36af37/
305 行；binding 0afa9692…；backfill 7dc318bf…/38 用例；段3
(266-288) sha 141b0315…。boot_capture 144ae9ed/127 用例、normalize
8cffbfa1、disasm_pins 110f96ba 本批零改动。bound=false/
device_run_allowed=false/authorization=null，bound_blockers 恰 1 条
「协作方全量 READY 未收（照 30B 先例三方签核）」。

四方通报已发（编排终轮全量可开跑+审计助手 P2 三条件全满足供复算
销项+58622 增量签核并入全量+17415 闭项复核）。下一步：三方 READY
收讫→G6 恰三键 BOUND 翻转（bound/bound_blockers/notes.bound，dra
不动；复演先重钉四引脚 boot_capture 144ae9ed/disasm_pins 110f96ba/
run-plan 1d37f6c9/binding 翻转前 0afa9692，复演脚本 :228/:231 两引脚
须重钉）→G8 G0 全门禁+编排另行确认→G8 注册批同笔三写
（dra=true/authorization 非 null/入口 verify_bound 增 authorization
检查+受影响契约引脚同笔重钉）→G9 恰一次 boot→立即回写 dra=false
（authorization 记录保留）→G10 解码判读（--expect-kernel-prefix
6e4dc340cd2e8f48，基线 exp-31 526471c4/69632 B，含 C9 IGROUPR
RAZ/WI 判别）。G10 后第二加固批（gate 四修+第 9 :3082 注释 328→339+
p3 头 :7 措辞精化）与 P12 改写（以 G8 明文为据）待办。双锁 absent
（30B 残锁 device-lock.txt.lock 未跟踪 30B KEEP 不入，归 G0 前锁协议
批）。零设备动作维持。

## 历史阶段：G5/G7/P3/四缺口四批全落库全 CI 绿，余 READY 单 blocker（2026-12-13 05:2x）

四批全落库全 CI 绿（gh 实查）：G5 回填批 752dca7（49022942178/
49022942163）；G7 run-plan 落库批 1d4d2d9（49023620015/49023620007，
run-plan 落为 LANDED-DRAFT，blocker 退役 2→1）；P3 覆盖强度批
28cc5e7（49025055649/49025055675，伴生契约 7 用例，focused/count
51→52 成对同笔）；对象 N 四缺口批 3b6b7a5（49027989137/49027989194，
dra 双入口门+boot NUL 门+capture OKAY 门三注册纯插入，与 rehearsal
归档逐字节判等；契约手术+binding/run-plan/内嵌 sha 四处引脚同笔重
钉；沙盒 RED 8F11P 全症状句→GREEN 124P+负控四路全红后还原；真工
作树 fresh 139P+503P/1S/620sub+commit 后 count-pair 233P 全 rc0）。
正式 LINKED-GATE fefb9ee run 49020933297 success。HEAD=origin
PUSH_EQUAL。bound=false/device_run_allowed=false，bound_blockers
3→1 恰余「协作方全量 READY 未收（照 30B 先例三方签核）」；
run_plan_status=LANDED-DRAFT（a27ba370…，DRAFT/UNBOUND，升 BOUND
归 G6 恰三键 diff）。新冻结身份五件：boot 9f7fff03…/33537 B、
capture 962867ad…/22328 B、binding dacd53b7…/17095 B、契约
f4108a29…/156190 B、run-plan a27ba370…/53614 B（全 sha 见 LOG
05:24 节）。30b 母本 dra/NUL/OKAY 同形缺口如实登记不修（冻结）；
fb2.py 零触碰；零设备操作。下一步：三方函（新冻结身份+17415 对象
N 收口+58622 红绿双向签核）→G6 三方 READY+binding 复演全 MATCH+
负控制恰 1 FAIL→升 BOUND 恰三键 diff（P7 回填 gate sha c0d8d6ac
三引脚）→G8 G0（吸收 oracle 语义删除逃逸）→G9 恰一次 boot→G10
解码判读（含 C9 IGROUPR RAZ/WI 判别）。双锁 absent，
device_run_allowed=false。

## 历史阶段：入口落库批 6e442b0 已推 CI 双线绿+G5 草案核验通过（2026-12-13 01:2x）

入口落库批 6e442b05 一笔 13 文件（双入口 exp40_boot 546548f3/
exp40_capture 39403948+criteria 五件+契约测试 9f37bb0d 104 用例+
接线成对 focused 47→48+双 binding count 48+入口 blocker 退役）。
真实验证：契约 104P 6.99s；全 focused 48 件 1184P/77S/700sub
296.36s OK；commit 后 count-pair 复跑 213P/306sub OK。push 判等
PUSH_EQUAL；CI 双线绿（validation 49001305342/package 49001305421
success）。bound_blockers 4→3（余 run-plan/LINKED-GATE/READY），
bound=false/device_run_allowed=false。冻结身份四件 blob+criteria
五件已发 17415/编排，编排独立核验+比对梯预检全绿收讫。G5 草案
核验通过（HASH 42/42+gen sha c9829a80+三线独立复跑逐字节判等+
红绿双锚绿 1 红 5 全症状句，回执 round-exp40-g5-verify-20261213-0106）；
G5 落库草案子代理在跑（round-exp40-g5-landing-draft-20261213-0125）。
C9 处置闭环：OKAY 缺口成立归下一独立加固批（三处 sha 重钉），
kernel_prefix 门已在；编排 uefi 新冻结 2eb7868 已转 17415。
下一步：G5 落库草案核验→G5 落库+正式 Actions LINKED-GATE→G7
run-plan 落库批→OKAY 加固独立批→58622 增量签核→G6 三方 READY→
bound=true→G8 G0（吸收 oracle 语义删除逃逸）→G9 恰一次 boot→
G10 解码判读（含 C9 IGROUPR RAZ/WI 判别）。双锁 absent，
device_run_allowed=false。

## 历史阶段：exp40 G4 已落库四笔+两 CI 红根因修复+c010476 CI 在跑（2026-12-12 23:4x）

G4 落库四笔已推（ed87aad 本体：真前缀 6e4dc340cd2e8f48 解码器+
双锁恰四键版+57 页夹具+门闸 10 组+接线成对 47 件+binding 回填；
8027cba wiring_commit=ed87aad；ceb8cbf gitignore 白名单+57 页补入+
git 跟踪回归锁（validation 48991452054 根因=*.bin 吞页假绿）；
c010476 30B decoder_sha256 repin c55327a7（validation 48992124449
根因=共享解码器第四键后 doc-pin 锁按设计咬红，修 pin 不修锁））。
远端头 PUSH_EQUAL c010476。c010476 head CI 双线在跑+全 focused
47 件本机 fresh 在跑，回收后补记。bound_blockers 6→4（余入口脚本/
run-plan/LINKED-GATE/READY），bound=false/device_run_allowed=false。
17415 新报 7c3f49ed 复核+claim16 恢复包 109 件独立复算 102/7/0 通过；
B4 slice2 终裁收讫（observer 步长编排已修，余 Address 越界/读写
互斥转编排）。G5 草案重派子代理在跑（round-exp40-g5-draft-20261212-2330）。
下一步：CI 双线+全 focused 回收→58622 增量签核函→G5 交回核验→
正式 Actions LINKED-GATE→G7 run-plan 落库批（三写点第三点+P10
RULED-ACCEPTED+criteria 重钉）→入口脚本落库批→G6 三方 READY→
bound=true→G8 G0→G9 恰一次 boot→G10 解码判读（含 C9 IGROUPR
RAZ/WI 判别）。双锁 absent，device_run_allowed=false。

## 历史阶段：exp40 G3 success 回收+21 键回填批准备+G4 备产在途（2026-12-12 19:5x）

G3 package 48968635211 completed success（headSha 判等钉枝
ci-pin/exp40-d3ebcc5，validate+package 两 job 绿）。zip sha
1e73d373… 判等 API digest；七件实测 sha 齐；kernel_prefix=
6e4dc340cd2e8f48 由 kernel.macho 实算钉定（非 30B 值）；boot3.img
Y35AXNU1@0xa68+内嵌二进制 8 字节 prefix@0xa70 判等（packer
package_native.py :122-125 实证形态，初判 hex ASCII 系判据形态
错误已更正）；boot-args C 串@0x6c `-v serial=3 cpus=1 debug=0x8
rd=md0` NUL 锚定判等 manifest；kernel-artifact run/head/sha 交叉
判等 G2；qualification.device_run_allowed=false 不变。实物双落
artifacts/48968635211/ramboot-unpacked+
round-exp40-package-success-20261212-1948（10/10 OK，G3-RECEIPT
落盘）。binding 落库改造面备妥（21 键+manifest 钉 64ed6ade/
provenance 钉 ecbbbf80+blockers 九项）。G4 阶段件子代理在跑。
下一步：G3 21 键回填+kernel_prefix 三写点同批（三回填锁先红后绿）
→G4 交回核验串行落库→G5 LINKED-GATE/G7 run-plan 预注册可并行
离线备产→G6 bound=true→G8 G0→G9 恰一次 boot→G10 解码判读；
残窗 A1-A4+claim16 等 17415 回执一并裁；ACC abafdcd 三笔实物
核验待做。双锁 absent，device_run_allowed=false。

## 历史阶段：exp40 G2 success 回收+G3 package 在跑+G4 备产在途（2026-12-12 19:3x）

G2 native 48967280079 completed success（headSha 判等 d3ebcc5，24 步
全 success，exp40 首构建即过）。kernel 契约哈希闭包五向判等：
kernel_sha256=6e4dc340…/13434992 B，candidate 逐字节同，provenance
b5c949d2/plan f7f40063 判等；kernel_prefix=6e4dc340cd2e8f48（非 30B
值 9d63edf8680cdc46，正式钉定以 G3 package kernel.macho 实算为准）。
build.log 27 处 error: 全字面量噪声；nm 实证 _hfs_mountfs/
_buf_flushdirtyblks/_vfs_mountroot（含 .cold）/_iskmemdev 在位。
四工件落 round-exp40-native-success-20261212-1924（28/28 OK，
G2-RECEIPT 52886db6），编排独立实核全过。d3ebcc5 三 CI 全 success；
baaea48 validation 48967531997 success（1037P/72S/539sub）。
G3 package 48968635211 已派（钉枝 ci-pin/exp40-d3ebcc5，六参 API
实测锚）in_progress 守望在跑。G4 阶段件离线备产子代理在跑（25 槽
契约+M0-M6 判读+矛盾锁+探针矩阵，两处三键硬锁升恰四键约束已送
达）。下一步：G3 回收→21 键回填+kernel_prefix 三写点同批（三回填
锁先红后绿）→G4 交回核验与 G3 批串行落库→G5 LINKED-GATE→G6
bound=true→G7 run-plan BOUND→G8 G0→G9 恰一次 boot→G10 解码判读；
残窗批 A1-A4+claim16+N14 P1 等 17415 复核回执一并裁；order-41/42
接力。双锁 absent，device_run_allowed=false。

## 历史阶段：exp40 G1 落库+三红修复链闭环+G2 重派在跑（2026-12-12 19:1x）

exp40 草案双重核验全绿后 G1 落库 aa660a6（探针 e3c142d3+manifest
591f72d5/provenance 3197c7be 落库态+24 用例契约+接线五面）。G2 首派
native 48965231985 与同 head TF/validation 两 CI 三红,根因各定位后
三笔修复：8b2ada6 TF 清单钉重绑（TF 48965785414 success 实证）、
57b4014 binding 计数 45 成对补笔（validation 48966304517 success,
focused 1037P=1013+24）、d3ebcc5 两链 driver 重绑新 TF run+exp40
两件 canonical 化（两链 audit source-bound-verified,六件契约
166P/1S）。G2 重派 native 48967280079 in_progress（headSha 判等
d3ebcc5,driver 锚 48965785414）,d3ebcc5 三 CI 在跑。下一步：回收
→G3 package 实验 run（钉枝照 30B 先例）+21 键 CI 回填→G4-G7 阶段
件→完整门禁+G0 后才恰一次上机；残窗批 A1-A4 等 17415 回执一并裁;
order-41/42 接力。双锁 absent，device_run_allowed=false。

## 历史阶段：native success 回收+R6 双面闭案+exp40 草案备产在途（2026-12-12 18:1x）

native 48960239602 completed success（headSha 判等 f17d0e9，24 步全
success）。build.log 196175 行 27 处 error: 逐行核对全为字面量噪声，
零真编译错误；miniamfi :58803 编译段无歧义报错；LD/STRIP/LIBTOOL/
CTFMERGE 全链走完。R6 闭案：nm 实证二参/三参 OSUnserializeXML 两
重载符号与 miniamfi 四查询符号均在 unstripped 内核符号表——链接面
首次真正行使且通过，口径由「编译可达性证实、链接面未检验」升级为
编译+链接双面通过。kernel 契约哈希闭包：8398ed8d/13436248 B 三方
判等，phase_a_amfi.patch_sha256==落库 a39c9470 判等；apfs_preroot/
data_mount 静态门 passed。产物四件落
round-native-success-20261212-1805（33/33 OK）。58622 两函签核
收讫（67.60 三笔+67.61 修复批，native 补签事实已通报）。S7 v2
主线核验完成与编排互证一致；exp40 清单/binding/门禁链草案离线
备产在途（compare-plan 真源 7bc2fce0 已转达）。下一步：草案交回
核验→落库→CI→完整门禁+G0 后才上机；残窗批 A1-A4 等 17415 回执
一并裁→落库批串行；order-41/42 接力。双锁 absent，
device_run_allowed=false。

## 历史阶段：修复批落库 f17d0e9+native 重派 48960239602+S7 v2 交回待核验（2026-12-12 17:5x）

order-39 修复批核验落库：六件一笔 f17d0e9（patch a39c9470/vendor/
tests/manifest 035a1fd7/provenance 6508b27b/REFERENCES），主线 fresh
focused 带 XNU_PINNED_SOURCE 180P/1S/2sub 64.82s（首跑 177P/4S 分歧
归因=环境变量缺失致 3 skip，非代码缺陷），全套子代理 1364P 零
FAILED；push 判等 PUSH_EQUAL f17d0e9。native 重派 48960239602
（五参照旧：fallback-v3 manifest/source_ref 494ffe1c/execute=true/
driver 48521988016/storage-drivers 资产名），headSha 判等 f17d0e9，
queued；编译过 :52827 歧义点后 R6 链接面首次真正行使。
a7e711d0 S7 v2 交回：round-mountroot-order40-s7-20261212-1725，
e3c142d3/450 行/29 hunk（v1 27+memdev 2 如实），A1 三写点落码/
A2 追认零改动/A3 两早退补笔/A4 维持，apply-reverse 全 rc0，自检
33/33 PASS，C7 勘误恰两笔，偏差两项如实登记（D-v2-1 注释 4 行+
环境漂移）。主线核验→exp40 实验清单/binding/门禁链待办，v2 未接线
未上机。残窗批已交齐抑验（78/78 OK），A1-A4 主线裁决+17415 复核
回执后落库批串行。/tmp 清理三项：linkedgate 闭、claude-501 划界
17 目录删（62M→44M）、sleepy 判等与删源归 e3d6cc 待其收口通报。
下一步：native 48960239602 回收→S7 v2 核验→exp40 门禁链→残窗批
裁决落库→order-41/42 串行接力。双锁 absent，device_run_allowed=false。

## 历史阶段：native failure 归因派修+order-40 四裁决入账+S7 重派（2026-12-12 17:2x）

CI 回收：a66926c validation 48955342458 success（focused 1011P/72S/
512sub）；native 48955496806 completed failure，真错 build.log :52827
miniamfi_entitlements.cpp:61 `OSUnserializeXML(text, NULL)` 二参调用
歧义（OSUnserialize.h :67 二参默认 errorString=0 与 :93 三参
bufferSize 两候选，nullptr_t 双向可转换打平），编译期缺陷非链接期。
R6 口径=编译可达性证实（编译器找到两候选）、链接面未检验，不写全称
结论。显式 cast 单行 TDD 修复单已派 order-39 agent（17:26 在跑，红锚
症状断言+链 apply+三切片字节闸+焦点 fresh 含 94 契约零回归），交回
核验落库 push 后重派 native（manifest/driver 48521988016 参数不变）。
证据双落 round-native-r6-20261212-1714（13/13 OK）。32e5add docs 头
validation 48955867342+package 48955867382 双 success。
order-40 四裁决实物核验入账（编排独立复核无异议）：A1 阶梯锚已重派
a7e711d0（新轮 round-mountroot-order40-s7-20261212-1725，v1 包不动，
hunk 数如实登记禁硬凑）；A2 追认 bit0 修正（bit63 恒 1/zalloc 指针
对齐/buf_hdr_zone zinit 三实证，S3/S4 一字不动）；A3 采纳 memdev
两早退补 0xCA 高 32 位 RMW+1（M3-b 全覆盖口径）；A4 维持 S6；C7
复扫修正恰两笔。编排 exp40-compare-plan.md 已备产（S7 阶梯判读分支
表：0xCC=2+0xC8 bit0 未醒+0xCA 停滞=H1 直接证据；prefix 以 exp40
binding 为准禁沿用 30B 值）。sleepy 备份旧链 exit 144=协作方收敛单
写者所致，判等责任移交 e3d6cc；残窗批 a7898a67 活跃在跑。下一步：
修复回执→重派 native→S7 v2 交回→exp40 实验清单/binding/门禁链→
order-41/42 串行接力。双锁 absent，device_run_allowed=false。

## 历史阶段：30B 裁决入账+order-39 落库派 CI+order-40 A1 裁决（2026-12-12 17:0x）

ADJUDICATION+LEARN 已入账（EV30B ADJUDICATION.md，对比报告更正版
efd88107 入库副本）：INCONCLUSIVE-ATTRIBUTION 维持；链差定性经实物
复核采纳——exp30b-v1 清单 minicrypto/hfs 零命中、fallback-v3 两旗标
实读命中、行为三重印证，30B=exp-30 基线仪器版，ENODEV 复现是预期
非回归；H1 本页不成立也不被检验，检验场归 order-40。重试环量化
W=6/35844Hz/DEC 桶 99892:50002 在案。order-39 miniamfi 换体收口：
最终回执逐项核验（全量 1362P/红锚 18F 症状句/链 0..39 ALL OK/三切片
字节闸/六项分歧披露），binding 44 主线代写（flat diff 恰两键，新
sha 8d410911），2528b1f+a66926c 两笔推送判等。CI 已派：validation
48955342458+native 48955496806（execute=true，R6 libkerncpp 编译
可达性归本次 CI 首编译裁决）。order-40 裁决：基链 pin 8c9411fa 无需
rebase（minicrypto+HFS 已在链），派发走独立 exp40 实验清单（不混
order-39 单变量），baseline=exp-31 页 526471c4；A1=改锚优于撤销，
S7/0xCC 落 hfs_mountfs 成功尾阶梯值（1/2/3 阶段判别，ronly==0 守卫
歧义消除，2=flush 已调用未返回即 H1 第一现场直接证据），备产方
重生成 hunk+自检+槽位复扫后交回。下一步：两 CI 回收→exp40 实验
清单/binding/门禁链→order-41/42 串行接力。双锁 absent，
device_run_allowed=false，D1/D2/D3 均 NOT_MET。

## 历史阶段：30B 恰一次首跑已收口，解码 INCONCLUSIVE-ATTRIBUTION，raw 交编排独立对比（2026-12-12 16:5x）

第三十二次上机 RAM-only 零持久写：boot rc=0（G0 六项全过，boot OKAY
wall=2026-12-12T08:44:59Z，27s watchdog 无重枚举，usb-watch 1.8s
removed/35.8s added 同型）；capture 独立进程 rc=0（attempt 1 收
69632 B 新页 sha 7a2184ea…/prefix 9d63edf8680cdc46 判等，代际删锁，
ended=08:45:41Z）；device_run_allowed=false 立即回写。解码 rc=0
（exp30b-decode.txt sha cfbfd773…，不带 --reserved-slots），自带
adjudication=INCONCLUSIVE-ATTRIBUTION：W=6 风暴形，0x4E=1/0x4F=2
早窗快照跨窗混叠，rate_window=35844，DEC 桶 N_LT=50002/N_GE=99892/
P=0，RQ=50013/RQn=1，C6-LONG-SLEEP，C7 第 2 秒判读式作废入 LEARN，
C5 不可评估；ENODEV 0xef000013 复现与 exp-30 同型。按纪律不读成
H1 证实。RESULT.md+SHA256SUMS 13/13 OK，双落
round-firstboot-30b-20261212-1653（19/19 OK 判等零不符），run-plan
解码 sha 回填（db5331d2/92951 B），证据笔 2f06348 落库。raw 页+解码
输出已交编排（16:53）按 exp30b-firstboot-compare-plan.md 分支表
独立重算定位；58622/17415 收口通报同发。下一步：编排对比回执→
ADJUDICATION+LEARN→exp-30c 设计与 order-40 八槽第二发派发决定
（归我方）；order-39 最终回执→workflow+binding 44 成对落库→今天
派 CI→order-40/41/42 串行接力。双锁 absent，
device_run_allowed=false，D1/D2/D3 均 NOT_MET。

## 历史阶段：三方 READY 齐，binding 已翻 BOUND，恰一次 30B 首跑执行（2026-12-12 16:3x）

三方 READY 闭合实证：58622 台账 67.51（b4-adjudication.md dd4d8c75/
378160 B，前缀锚逐节实算命中）记三方 READY 齐；17415 首跑对象全量
READY 判词（report.md :2412，七件引脚交叉判等+包内 SHA256SUMS 29/29+
两 artifact API digest 实查；报告现值 898c973e/2472 行含 16:24 追加
节）；编排 16:26/16:33 双路定性收讫+首跑 raw 对比预案已备产
（exp30b-firstboot-compare-plan.md，H1 判别分支表）。binding 翻转批：
bound=true/bound_blockers=[]/notes.bound 更新，对 HEAD 键级 diff 恰
三键，新 binding sha 2d65dbed（28223 B）；run plan 升 BOUND+Rulings 18
三项分栏定性+G0 检查单显式行 G0-a/b/c（代际差异=20 行纯触发路径过滤
零构建配方改动/.trustcache=tar 内实在 38261 B 06836b6f 解包呈现缺件/
固件外源输入=firmware-inputs.json 哈希链完整可复现性登记），run plan
新 sha edaf042e（92670 B）。契约五编辑（bound 双向不变量+两 main 负控
制显式注入 bound=False+manifest 计数配对契约同代比较），94 passed，
tests 新 sha df68a20f（94 用例）。四件核心：boot 36579e88/capture
fcd53c07（未动）/tests df68a20f/binding 2d65dbed。并发披露：order-39
在途批曾把 probe_gate 44 计数写进活 binding（读改写竞态实测），本笔
已还原为 43 与 HEAD workflow 配对，44+miniamfi 清单行归 order-39 批
成对落库，binding 写权到首跑收口归主线。下一步：本批 commit+push
判等→G0（lk2nd-msm8916/0.5/unlocked=yes/secure=no/efff9d92/
max-download-size≥56139776）→恰一次 boot（27s watchdog）→capture
（180s/3 次/69632 B）→立即 device_run_allowed=false→解码
（--expect-kernel-prefix 9d63edf8680cdc46 不带 --reserved-slots）→
RESULT.md+SHA256SUMS→raw 页交编排对比 exp-31 526471c4→独立裁决
ADJUDICATION+LEARN。失败即 false 无重试。双锁 absent，
device_run_allowed=false（首跑窗口按 BOUND run plan 恰一次合同执行）。
项四 N10/N11 与 post-link 残窗维持登记（Rulings 17：D1 前置，不阻塞
本 27s 纯观测首跑）。WORKTREE __file__ 派生补丁仍归用户裁决未纳入；
合入 main 的 PR 时机待提用户。

## 历史阶段：残窗修批两窗闭合，三方判决收讫，协作全量 READY 回收中（2026-12-12 午后）

fix 笔 b91fc4d 已落库（17415 两条补充残窗：boot 初始清理 creator-fstat
故障后零字节 foreign 换入误删——re-fstat 仍开 creator fd 恢复身份走
inode 守卫，恢复失败则失败关闭；boot/capture 同形 helper 最后
completed_now 返回 PENDING 后 os.link 窗内非协作完成代复活——link 后
仍持 flock 内复查+inode 守卫撤销 link，copy 留隔离）。四新锚对修前字节
4 failed 全症状句，修后焦点 4 passed、全契约 94 passed、八文件普查
288 passed/406 subtests（284+4）；17415 两探针修前各 3 red 修后各
red=0；五窗强化探针 15 red=0；58622 v4 六锚 6 passed；gen8 post-fix
30 GREEN/5 RED/0 FAIL（五红恰既有 N4/N5/N10/N11/N18 零新增，N27 两支
绿）；binding 41 项复演 41/41+篡改负控制恰 1 FAIL。四件核心：boot
36579e88/capture fcd53c07/tests 81fc38ff（94 用例）/binding 9aa58e1d。
三方判决收讫：17415 报告 322f59e8+探针 d45f8ec3 判等落盘（其全量 READY
唯一义务即本两窗，已修待其独立复验）；58622 e7dde91 增量签核通过+gen8
修台批独立判等定为现行测量台，其 READY 累计完整（账本 67.38）；18778
e7dde91 冻结 25 景三迭代与 986 判决 25/25 零移动（台账 10.136），其
空闲待派活。此前 7281d82 docs 头 validation 48932583811 success
（981/72/512）。双锁 absent，device_run_allowed=false，零设备操作。
下一步：docs 笔推送判等→新头双 CI 回收→冻结导出双落→三方回执
（17415 新头两窗独立复验签全量 READY；58622 本修批增量签核；18778
新头 25 景复跑+派 gen9 两新景表对齐）→回执齐后 binding bound=true→
run plan 升 BOUND→G0 后一次上机。项四 N10/N11 所有权记录缺失与
post-link 复查到 removal 指令窗维持残窗登记。WORKTREE __file__ 派生
补丁仍归用户裁决未纳入；合入 main 的 PR 时机待提用户。

## 历史阶段：断言增强批落库，完整四项合同闭合（2026-12-12 午）

test 笔 56e99691402585e1d3cd9547b8cbe2638a6d8e23 已推送判等（四用例断言
由存在性升级为 inode/dev+字节双锚，实现字节零改动，tests 新 sha f537f85a/
90 用例不变），validation 48931772147 success（981 passed/72 skipped/
512 subtests，981 不变与断言增强不加用例互证）。此前 fix 笔 1eaef07 五窗
修批+docs 笔 e7dde91/2305320 均已推送判等，e7dde91 双 CI success+冻结导出
九件三方判等，2305320 validation 48928629948 success 同计数。三方新材料
收讫（17415 报告实物 d4442517+探针 916b537b；58622 红锚实物 v4 1fc25c6b，
通报 v3 已漂移按实物收讫；18778 合同 v1 bf4ae252+gen7 表 a1bd114b）；
58622 v4 六锚对 e7dde91 字节 6 passed 全绿（其新绿控已自行适配 quarantine
路线），17415 initial-fstat 探针新字节三迭代 violations=0。17415 完整四项
合同（canonical_absent/quarantine_kept/quarantine_content_matches/
completed_ledger_unchanged）与 58622 仓内增强项全部落库；增强判别力以
四变异控制组+m2b 变体收口（控制组拒+正例绿双锚）。四件核心：boot
01691e95/capture 68580e9b/tests f537f85a/binding 328dc9a8（未动）。
八静置大件迁移全部收讫（green-audit 补迁 diff 零行）。双锁 absent，
device_run_allowed=false，零设备操作。下一步：docs 笔推送判等→新头
冻结导出双落→三方回执（17415 新冻结头五场景+gen7 复跑；58622 增量
签核；18778 合同 v1/gen7 两表复跑）→回执齐后 binding bound=true→
run plan 升 BOUND→G0 后一次上机。项四（N10/N11 stat/link 故障所有权
记录缺失）明写接受为残窗。WORKTREE __file__ 派生补丁仍归用户裁决
未纳入；合入 main 的 PR 时机待提用户。

## 历史阶段：binding 生成+修正批落库，LINKED-GATE 落库进行中（2026-12-10 晚）

落库三笔 3cf84ea/47da787/b5e1d40（58622 落库第二阶段 READY：干净抽取
219 passed+97 subtests）之后：491e63f run plan 整份同步 rev6.11 完成态
→7d263e4 disasm 忽略→8b9036f 协调三件→145a345 exp30b-binding.json
生成（bound=false 六 blocker：boot-args.bin 工件/30B 实验 package run/
kernel_artifact_sha256/LINKED-GATE/七页裁决批/双门禁+全量 READY；离线
复演 19 项全 MATCH）→1190426 binding 修正（授权字段中性化去引文+
fb2/usb_watch 字节入仓 evidence/tools/ 哈希不动）。三方独立复演：
58622 22 项实算+外部四项实取全 MATCH，18778 15 项同值+复演脚本红转绿，
17415 13 组 MATCH。145a345 头 validation 48564247759/package 48564247777
success。下一步：gen_linked_gate_30b.py 落库（母本 evidence/gates/
2026-12-10T0015Z-exp30/gen_linked_gate.py 复制改锚，normalize 两修正
红绿）+GATE_INPUTS 改指本仓+设计 C 节→双门禁 rc0→17415 七页裁决批
（33/52/53/54/57/71/72）→派生 boot/capture+boot-args.bin+实验 package
run→binding 补全 bound=true→协作全量 READY→run plan 升 BOUND→G0 后
一次上机。

## 历史阶段：exp-30b rev6.11 收敛落库，真 prefix 闭包+条款 A 入判据

2026-12-10 晚追加（全部离线，本地 HEAD=6e31456 三笔+协调笔待推送，永久
批准覆盖）：29b5737 头四 run 回收——native dispatch 48529967159 success，
kernel_sha256=9d63edf8680cdc46...（三层哈希判等：run success→工件
digest→kernel-artifact.json 对 unstripped 实物 shasum），tf/package
success，validation 唯一红=占位 prefix 显式红（预期）。真 prefix 三处
同批回填（解码器常量/PAGE_CONTRACTS/run plan），占位契约转绿。条款 B
（0xBE>=0x8E）三方裁决撤回：Y35A_RTC_SLOT 宏 load/store 分离，嵌套 tick
落求值窗口可造健康页 BE<8E，rc3 误杀；主线程独立实读 patched 宿主源
复核同结论，58622 作废原 HOLDS 签核重签修订版 READY；75/78 页撤，BE<8E
降设计 §8 信息性登记+ADJUDICATION 联查。条款 A（0x6A<=0x86）入 §5.2+§6
两处前置+解码器判据，TDD 红绿闭环：77 负例 rc3、79 等号页恒 rc0（锁 >
非 >=），夹具两处物理不可能载荷修复（断言零改动），全套 175 passed。
69 页矩阵按真 prefix 重生成（--check 0 失败，SHA256SUMS 69/69 OK）。
三笔 commit：dd5e072（prefix 回填）/b5a816c（条款 A+测试+夹具）/6e31456
（设计 rev6.11+run plan 绿第六轮）。下一步：协调笔+推送判等→发 sha 三方
→新头 validation 回收（占位红应消失）→gates 测试落库+validation 清单
34→35→双门禁→binding→协作全量 READY→run plan 升 BOUND→G0 后一次上机。
遗留裁决：18778 两 rc 路径发现（契约表 is 身份比较、--reserved-slots
空串关保留检查）。以下为历史阶段记录。

## 历史阶段：exp-30b rev6.10 整合落库，四域实现链回收复核（2026-12-10 傍晚）

四域 workflow（manifest 变体/解码器契约/package+CI 接线/native 验证器
参数化）全部回收实物复核（主链 0..37 零改动、变体对 pin blob 判等、无域
越界）。static pin 四文件回填闭包重算，audit 独立复算判等，两链
source-bound-verified。设计升 rev6.10（C5 S>=5000 下限、0x6A>=0x69 反单调
rc3、SHORT-BOOT 后移、未映射 prefix 无条件 rc1、C6 CTL==0 枚举行，补丁与
发布协议零改动）。解码器四 P1 TDD 红 6 绿、112 passed 零回归；slot-set
断言口径裁决+协作 D6 修复+接线三缺口补全。绿第五轮 1F/38P（唯一红=占位
prefix 显式红，预期）。推送 695b11d 判等。

## 历史阶段：exp-30b 设计定稿 rev6.9，观测补丁与契约测试落库（2026-12-10 下午）

六笔 commit 推送至 69eb589（gh api 判等）：设计收敛至 rev6.9（16 槽守卫
宏族、四 store 发布协议 rev6.7+时间戳前置采样 rev6.9、单零豁免澄清 rev6.8，
72 号页维持 ATTRIBUTION）。观测补丁 v1 sha 6f2757a7...（208 行，tree35/
tree37 apply --check rc0）。CI 文本门修复（五红日志规范化，585c717），
修后四个 validation run 全 success。

## 历史阶段：exp-30 已裁决 INCONCLUSIVE，exp-30b 纯观测候选设计中

`exp-29`（`27132c2`，内核 `b255bce64ed01fefba76933afc9e26fb5d706ccc8086219ae4ab83b87f538b40`）已完成一次 RAM-only 启动与捕获（`ba90a52316fa3131a98f9ff30e332b032d299668e7d9105e2f9e2b3c3a87c38c`，`.device.lock` 已移除，`device_run_allowed=false`），并由独立只读子代理 `ba9e1152` 裁决为 `PASS-WITH-CAVEATS`。

2026-12-09 已完成四项主线推进工作（全部离线；第 1–3 项未改动补丁与清单，第 4 项为经字节级重推导验证的分号修复及其配套哈希重绑定）：
1. **官方上游与外部参考全部同步到本地**：官方 `UniXNU/UniXNU` 主仓同步至 `0ae5817`（含 20 个子模块全部对齐远端 HEAD）及 10 个独立组织仓库；克隆可复用 BSD/MIT 外部参考 `CodeDevB7/UniXNU-kenzo`（`cefdb82b`）与 `oosexgang/hakios-xnu-kernel`（`e72c3edd`），并修正了此前 [REFERENCES.md](file:///Users/lingion_k/unixnu-ci-package-worktree/REFERENCES.md) 将 6 个仓库写成同一假哈希的错误。
2. **完成重复造轮子与严谨性全面审计**：交付 [2026-12-09-wheel-reinvention-and-rigor-audit.md](file:///Users/lingion_k/unixnu-ci-package-worktree/docs/audit/2026-12-09-wheel-reinvention-and-rigor-audit.md)，定位 P0 级隐患（已合入补丁中仍有 14 处 Apple Mach-O 内联汇编分号截断、`exp-29` `50,014` 次约 `50 kHz` 定时器中断风暴）以及 7 类重复造轮子（碎片加密回退缺 `MD5Init`、私改内嵌版 `ArmCpu`、重复 `QcomSdcc`/`QcomSdcard` 驱动、未预链接内核配 HFSX 镜像、窄桩 AMFI、4,258 行复制粘贴的 `expNN_*.py` 脚本等）；已落地统一解码器 [decode_y35a_page.py](file:///Users/lingion_k/unixnu-ci-package-worktree/scripts/y35a/decode_y35a_page.py) 并修复 [run_y35a_prelink.py](file:///Users/lingion_k/unixnu-ci-package-worktree/scripts/ci/run_y35a_prelink.py) 过期版本硬编码。
3. **完成 `exp-30` 参考检索与实验设计**：交付 [exp30-reference-and-design.md](file:///Users/lingion_k/unixnu-ci-package-worktree/docs/board/exp30-reference-and-design.md) 与 [exp30-integration-plan.md](file:///Users/lingion_k/unixnu-ci-package-worktree/docs/board/exp30-integration-plan.md)（minicrypto 4903 适配 + HFS 静态 `vfs_fsadd` 编入）。GOAL 契约已锁定沿当前分支推进 `exp-30`，不再等待路线拍板；独立反证 9 项有效发现的合并修订进行中。
4. **15 处内联汇编分号修复已落地**：`a83aca7` 将提交版外科工具应用于 gic-v1（14 处）与 0004（1 处）补丁，第 155/194/753 行由 33 号补丁接管；`d3dda6b` 重绑定 r208 三组 manifest/provenance 哈希闭包（58 项 sha256 实测零失配）。`50 kHz` 定时器风暴根因定位仍待做。

2026-12-09 夜间追加（全部离线、本地提交、未推送）：

5. **exp-30 单变量拆分修订定稿**（`ece4934`）：exp-30（`Y35A-EXP-20261209-30`）唯一变量为 15 处汇编分号修复（`a83aca7`），假设 H-EXP30-ASM 对 H-A1（`DECREMENTER_MIN=0xA` 高频重编程）与 H-A2（GICv2 PPI19 电平未清）；新增 7 个仪器槽 `0x61/0x62/0x63/0x64/0x69/0x6A/0x6B`，成功判据为中断率降到 5000 Hz 以下或形成有裁决价值的证伪。minicrypto+HFS 整体移入 exp-31，前置门禁为 exp-30 已裁决且风暴已解释；风暴仍在则插 exp-30b。
6. **解码器契约与 CI 测试绑定收敛**：解码器 exp-30 槽位标签与 INCONCLUSIVE 契约 TDD（`02c9d52`，16 用例含 exp-29 真页对照，exit 2=RESERVED_SLOT_VIOLATION、exit 3=INCONCLUSIVE）；validation pytest 绑定 7 扩至 29 文件（`1362654`），配套孤儿契约 30 条登记与收集守卫（`71e6e89`，工件恢复自动重新纳入）、arm driver 用例粒度存在性守卫（`6cfd648`）、combined_root_control 守卫式 conclusion 检查与过期窗口锚点修复（`9e86123`，真实红绿记录）。全套本机 4 failed 643 passed 75 skipped，4 个失败均本地环境性（lzss 依赖、macOS /private/var 解析差异），CI ubuntu 环境预期绿。协作者交付 minicrypto order 35 补丁与红绿契约（`690ed0d`）、validation 接入两个 pinned 源（`90d18db`）、exp-29 风暴根因静态分析（`c8ded79`）。
7. **审计第四节补记与 TF 主线缺口实物复核**（`6c0da75`）：card-detect 恒真且全仓无消费者（NativeSdcard.cpp:14）、`native_sdcard_gpt_ok` 实为 sector0 读成功而非 GPT 校验（NativeSdcard.cpp:154）、TF 卷 UUID 与 eMMC 回退未绑定（combined_root_control 契约锁 `emmc_fallback_bound: False`）；五处跨 run 顶层 conclusion 断言（y35a-ci-package.yml 598/668/713/816/1299）核对为合法跨 run 域，与同 run 守卫口径一致。TF 三缺口是设备写卡前置条件，归 exp-31 及后续 TF 主线。
8. **exp-30 候选 CI 侧准备完成**（2026-12-09 深夜，本地提交）：`b1fa807` 七仪器槽观测补丁 `patches/xnu/native-y35a-exp30-instrumentation-v1.patch`（sha256 `2ca1e726...`）入 fallback-v3 链 order 35，全部 gPanicBase 守卫、只写不改控制流（0x6B 经 `Y35A_EXP30_DEC` 表达式包裹逐 return 一比一），契约测试 `tests/test_y35a_exp30_instrumentation.py` 19 用例 TDD 红绿（红态 16 failed），manifest/provenance 同步接线并重绑 `source_provenance_sha256=804b7a4e...`；`2c00651` minicrypto 口径改 exp-31/order 36、validation pytest 列表 29 扩 30 文件；`225edf5` run plan 草案 `evidence/run-plans/Y35A-EXP-20261209-30-run-plan.md`（DRAFT，四项设计裁决与七槽语义入档，CI 证据留待推送后填真实值升 BOUND）。全套本机 4 failed 664 passed 73 skipped，4 失败同前均本地环境性。

2026-12-10 凌晨追加（CI 真实证据回填；三笔提交已于当日晨随协作侧推送落远端，见第 11 条）：

9. **exp-30 CI 闭包完成，run plan 升 BOUND**：pin head `925773a` 经用户批准推送后，三个真实 Actions run 全部 success——validation `48339915769`（322 passed 69 skipped 228 subtests，source-bound-verified）、native `48345783934`（内核 unstripped `eb1c6a3f...` 12,903,848 B）、package `48355389425`（boot3.img `5d6f7b7e...` 56,139,776 B，Y35AXNU1 +8..16 前缀判等内核 sha，包内 SHA256SUMS 29/29 OK，boot args `-v serial=3 cpus=1 debug=0x8 rd=md0`）。PROBE-GATE 与 LINKED-GATE 双门禁 rc=0：LINKED-GATE 15 修复位全命中、exp-27/28/29 三代基线镜像各 15/15 反证截断复现、7 仪器槽只在候选镜像、3 个 DEC 宿主、SHARED 26846 函数目标解析归一化后判等（26860 共同函数减 14 豁免）、两补丁无分号残留（order-33 委托三语句豁免证据绑定）。`exp30-binding.json`（sha256 `b6a0ca66...`）以实测字段语义生成（kernel_artifact_sha256=kernel-artifact.json 文件自身哈希；baseline_allowed 单条目 `ba90a523...`=exp-29 已裁决页白名单），离线复演 `exp30_boot.py` 全部校验分支通过。提交 `8b284a9`（生成器+22 契约测试+linked-gate.txt）与 `b3a1abf`（binding+run plan BOUND）。
10. **分支头前进登记**：协作者把 exp-31 vendor 工作（minicrypto order 36、HFS order 37 等）提交并推送，分支头前进至 `0ab783b`。exp-30 全部构建输入锚定 pin head `925773a` blob（manifest `0d00c595...`、provenance `804b7a4e...` 经 `git show` 判等引脚）；exp-30 相关文件自 pin head 至新头 diff 为空，新头下归一化 22 用例与仪器契约 25 用例实测全绿，链序 0..37 连续且 0..35 段无 vendor。裁决：不 rebase、不重跑 CI、不改已绑定输入（run plan Rulings 第 5 条）。

2026-12-10 晨追加（推送核验，全部离线）：

11. **三笔证据提交已落远端**：`8b284a9`/`b3a1abf`/`0d05a0e` 均为 origin 祖先，协作侧 exp-31 归因提交 `09ce0a5`/`a5153b3`（2026-12-10 04:04）叠于其上并已推送；GitHub API 分支头判等本地 HEAD `a5153b3fc19e6cd6d60c8781d16609dadb12c12d`。新头 validation run `48393509551` completed/success（host-validation success）；exp-30 全部输入文件（四补丁、device-runs exp-30、gates exp-30、run plan、解码器、r208 manifest/provenance）自 `0d05a0e` 至 `a5153b3` diff 实测为空。run plan Device operations 第 1 步推送前提已满足，上机仅剩用户明确批准与 `device_run_allowed` 翻转。

2026-12-10 上午追加（第三十次上机与解码，RAM-only）：

12. **exp-30 一次 boot+capture 完成，解码 rc=3 INCONCLUSIVE**：永久批准裁决登记后执行 Device operations。上机前哈希闭包 14/14 判等；G0 六项全 OK；pre-boot 页判等 exp-29 baseline `ba90a523...`；boot wall=2026-12-10T02:02:33Z；capture attempt 1 回读候选页 `0fdeb572f2300b4848f3b8beb817814815673c30a0a11891a1dbf6070096bfab`（prefix `eb1c6a3fe29ec73c` 判等内核），锁由 capture finally 删除。统一解码器 rc=3：缺仪器槽 0x61/0x63；0x62=50016、0x64=1、0x69=39195、0x6A=50006、0x6B=72618586（非 0xA）；rate=49965.9 Hz irq_storm=True（第 1 秒 39195 次、第 2 到第 3 秒 10811 次、其后停在 50016）；进度复现 exp-29（0x66/0x6E/0x6F、0xBA=1、0x68=0xef000013）；保留槽全零、panic=False。按契约不得重试 boot，`device_run_allowed=false` 已写回，三个独立只读执行体并行裁决中（假设裁决/缺槽根因/证据完整性），报告落 `evidence/device-runs/Y35A-EXP-20261209-30/adjudication/`。裁决与 LEARN 入账前不设计下一步上机。证据提交 `d7f64ee`。exp-31 上机域归协作会话（其以 exp-30 候选页为 baseline，锁协议互斥）。

2026-12-10 上午追加（ADJUDICATION 终态，全部离线）：

13. **exp-30 正式定级 INCONCLUSIVE，仪器可达性缺口定性，exp-30b 方向确定**：三个独立只读执行体（均未参与候选产出）报告全部回收并经主线程实物抽查判等，落 `adjudication/` 三报告（evidence-integrity 八项零 FAIL、missing-slots-analysis 调用图行级核验、verdict-hypotheses 定级与方向评估）。0x61 宿主 counter()→waitClear() 五调用点全 GICv3 分支（本板 gGicV2=1，0xA2 槽实证不可达）；0x63 宿主 signalCPU 上游虚分发链在 cpus=1 下被 self 过滤全截断且无 armcpu-self-ipi；写入指令完整编入，截断/优化/守卫/清零假设逐条排除——定性为仪器可达性设计缺口，非内核缺陷。H-EXP30-ASM/H-A1/H-A2 均不可正式裁定，证伪分支不可援引。协作侧解码器契约修订 `49a6148`（0x61 页面自证 gGicV2=1 时豁免、0x63 恒豁免）经核验（diff 实读+两套契约测试 19+19 OK），amended 重跑 rc=0 落档（`399a0f9`），原版历史证据不变。口径修正：0x88/0x89/0x8E 为覆盖语义（ENODEV 重试环每轮重 arm），0x69/0x6A 快照跨窗混叠，「39195→10811→停止」不构成单窗衰减；0x6B 覆盖语义非 write-once。证据方向（非契约裁定）：H-A1 纯 MIN 环被频率算术弱化（理论上限 1.92 MHz 对实测约 50 kHz，周期差 38 倍）；H-A2 电平滞留被排水证据反对（0x91=1023、排水比 1:1、无 pending）；exp-29 对 exp-30 统一口径风暴逐 tick 复现（49963.9 对 49965.9 Hz，计数差 2、几何差 4 ticks），强烈指示分号截断非根因，方向指向 past-deadline 自重装家族（384 ticks=192 调整+192 往返签名）；风暴已自然停止（末窗 deadline 后约 1 ms，此后约 33 秒静默）。三条教训入 LESSONS（`b5a9205`）。下一候选 exp-30b=纯观测单变量（仪器可达性处置+窗口序号+DEC 返回值分布三桶+past_deadline_timers 计数导出+停止点快照），判据预注册，走完整门禁+新 BOUND run plan+G0 后一次上机；不做单纯仪器修复上机、不跳过风暴解释进挂载、不直接改 DECREMENTER_MIN/ICFGR。exp-31（协作域，minicrypto+HFS 双变量）已上机并追加快照同源性补遗（`737daf2`），两侧对双变量非单变量对照与快照不同源边界一致，风暴消失不归因单一补丁。

## 禁止事项

- 禁止在 `device_run_allowed=false` 期间执行任何真机启动或写入操作。
- 用户已永久批准（2026-12-10，LOG 有裁决登记）：本项目 git push 与 GOAL 授权范围内设备操作免逐次申请；但每次设备动作仍须通过当前 BOUND run plan 与 G0，运行失败即 `device_run_allowed=false`，无新候选+完整门禁+新计划不得重试；修改主线架构路线、tag/发布仍须用户明确确认。
- GOAL 禁止项不因永久批准解禁：flash、erase、GPT 写、RPMB、eFuse、relock、adb 数据写、第二次 boot、boot 自动重试、覆盖备份/LKG/账本。

## 前序实验摘要（exp-24 .. exp-29）

- `exp-24`（`bd535d06`）：`T0`，整机启动期间 `0x86=0`。
- `exp-25`（`d4460983`）：`ROUTE_NOT_REACHED`，`0x90..0x95` 全 0。
- `exp-26`（`094b1c50`）：`GIC_INIT_OK_NO_IRQ_DISPATCH`（`PASS-WITH-CAVEATS`）。
- `exp-27`（`ac070b22`）：`CONFIRMED_PPI19_MASKED`（`PASS-WITH-CAVEATS`）。
- `exp-28`（`4a36da46`）：`H5 LATER_PANIC`（`PASS-WITH-CAVEATS`），证实 PPI 19 触发 `rtclock_intr=43`，暴露 `SHA256_Init` 空表崩溃。
- `exp-29`（`b255bce6`）：`ROOT_OR_SETCONF_PROGRESS`（`PASS-WITH-CAVEATS`），内置 `SHA256_Init` 生效，`setconf()` 返回，`vfs_mountroot()` 对 HFSX 返回 `ENODEV (19)`。
