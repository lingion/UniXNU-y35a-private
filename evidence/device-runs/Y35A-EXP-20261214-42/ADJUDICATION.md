# Y35A-EXP-20261214-42 判读与裁决(ADJUDICATION)

记录时间:2026-12-15T02:20:00+08:00。事实真源=RESULT.md+exp42-decode.txt
(sha256 4df4447099fcee14c05b837b9138b20b10016864cf06719ac80d8e108239fd3a/17336 B,
DECODE_RC=3)+captures/candidate-page.bin(sha256 9a7ce7a3c68a360fa1f125718801094d7bf10bcd2a408e0aa480fed32b91fd93)。
本件区分三层:机器判读(不改写)/主线事实判读(本件)/核验方裁决(58622,待回)。

## 一 机器判读(冻结,不改写)

decode rc=3,defect-branch INCONCLUSIVE-INSTRUMENT,两条 failure:
1. M0-2: panic 页,仪器现场不可判读(KNUF-paniclog header)。
2. M0-7: 0xCC=1 而 0xCB=7!=6:阶梯一致性矛盾(预注册值集:CB==7 蕴含
   CC∈{2,3},窄窗 CB==6 容许 CC==3;CC==1 不在 CB==7 的合法组合内)。

exp41 adjudication 段同时输出「SR 行8: 注册全过,exp40 症状未复现;
按 exp40 M1 表 0xC5=4 行处理,禁归因观测本身(R6)」。

## 二 主线事实判读(fresh 实物提取,非现场发明)

1. exp42 单变量(值集勘正+audit 补枚举+register 幂等化)在注册面实证生效:
   0xC5=4(注册段全过)+0xCE=0x8000000000000009(RET|9,walk 九成员
   全访问全返回,exp41 勘正后 9-oid 值集内合法)+0xD0=5。
   exp41 的 SR-INSERT-SPIN 形态(0xC5=3 停 register 调用内)未复现。
   此为主流进展事实:候选链首次通过 hfs_sysctl_register 全程。
2. 挂载面全程通过:0xC6=8(vfs_mountroot 成功返回)+0x67=0x67(vfs_mount_ok
   里程碑真)+0x68=0(零错误码)+0xCB=7(hfs_mountfs 七阶段全过)+
   0xCD=2(vnode_label post,err=0)+S3 等待 21 次全部已醒(0xC8 bit0=1)+
   S5 sub=9 done=9 零停滞。exp40 的 H1 停滞/M1 注册挂/exp31 ENODEV
   均未复现。
3. 真实 kernel panic 在 mountroot 成功之后:Kernel data abort,
   pc=0xfffffff00751d188,far=0x40(NULL 结构体+0x40 字段解引用),
   esr=0x96000005,kernel_task 30 threads,OS version Not set yet
   (bsd_init 后段/launchd 前)。这不是仪器缺陷页,是内核真实崩溃现场;
   panic 位置符号化需 CI 侧 exp42 kernel.macho(UUID
   1995981C-056A-3B6E-A366-34D4AA848BD6)配对,本机不做正式反汇编
   (GOAL:正式构建/链接/probe 只在 GitHub Actions)。
4. 0xCC=1 语义(exp40 冻结槽标注):成功尾梯停 1=root 只读挂载路径,
   flush(HFS_FVH_WAIT)未执行。按 exp40 M1 表 §2 行4,CC==1 落
   M2-RONLY-SKIP-FLUSH 分支(挂载 flags 来源复核路由,非 rc3)。
   与 0xCB=7 组合构成 M0-7 阶梯矛盾:预注册值集未覆盖「mountfs 全过
   而只读路径跳 flush」形态。主线观点:此为判读表值集缺口(ronly 形态
   未预注册),非仪器写入缺陷——0xCC 槽如实记录了 ronly 路径;是否
   勘正值集归 58622 裁决,本件不改判读表。
5. ronly 路径与 md0 ramdisk 预期冲突:exp40 路径假设 root 初次 mount
   ronly==0(ramdisk 可写)。CC==1 说明实际走了 ronly!=0 路径,单变量
   核对方向=ramdisk 读写属性/boot-args rd=md0 挂载 flags 来源。
   panic far=0x40 是否与 ronly 路径下游 NULL 解引用相关,待符号化+
   源级核对,本件不预断因果。
6. 时基口径:19.2MHz TIMER_FREQ_HZ 下 elapsed_ticks=19200188 对
   wait_span≈1s 判等,口径自洽;rtclock 35.8kHz 系真实中断速率
   (仪器如实报告 irq_storm=True)。与期望 tick 率(exp41 场景 1409.5Hz)
   的差异属场景差异(挂死早期 vs 活到 mount 后),是否另有 timer
   配置面问题归 58622 裁决;主线撤回「疑时基口径错」初判(02:12 通报
   已在 02:13 补函勘正)。

## 三 结论与下一步(核验方裁决位)

- 恰一次合同已消费(boot_sent=true,result=OKAY),禁同候选重试;
  历史证据不改写。
- 主线定性草案:REGISTER-PASS+MOUNTROOT-PASS+POST-MOUNT-DATA-ABORT
  (真实内核缺陷,非 exp41 型仪器缺陷);机器判读 INCONCLUSIVE-INSTRUMENT
  照录不改写,两者并列留档。最终定性归 58622 裁决(02:12/02:13 两函已发)。
- 待裁三问:①M0-7 值集是否勘正纳入 ronly 形态;②35.8kHz tick 是否
  配置面问题;③下一候选(exp43)方向:panic 符号化(CI 侧 UUID 配对
  disasm)+ronly 挂载 flags 溯源,是否并行 allocated 源级语句定位
  (exp41 遗留未解子项,不阻塞)。
- 未解子项如实携带:allocated 静态基座源级初始化语句未定位(EV41
  ADJUDICATION 第五节原文,58622 已同意不阻塞);exp42 panic pc/lr
  符号化未做(须 CI);ronly 路径成因未定位。

## 勘正注记(2026-12-15T03:20:00+08:00 追加,历史正文零改写)

58622 三问裁决(2026-12-15 02:22 CST 收讫,主线三层证据独立 fresh 实读
全 CONFIRMED)回收上文待裁三问,勘误依据=EV40 criteria/
RULING-M0-7-ERRATUM.md(sha256 89d9e44ad0716704471df540d9288c3a4ad872892b8e459b6e8512047615dd78):

1. M0-7 一条系解码器转录缺陷误判,非仪器矛盾:冻结文 m0-m6-criteria.md
   :49 原文是「0xCC∈{1,2} 而 0xCB<6」(小于 6),修前解码器 :303 转录为
   cb != 6;probe-v2 补丁 CC=1(:440)存于 ronly 判断前,hfs_free 后
   CB=7(:447),CB==7 且 CC==1 正是 ronly 路径合法终态。修码批同笔落库
   (cb<6 对齐+红绿边界契约 CB=5 红/6 绿/7 绿)。第一节机器判读系修前
   解码器输出,照录不改写;exp42-decode.txt 历史输出不可变。
2. 上文第二节第 5 条 ramdisk 读写属性单变量核对方向撤销:4903.270.47
   源级复核(vfs_subr.c :1022 vfs_rootmountalloc_internal 初挂 root 即置
   MNT_RDONLY|MNT_ROOTFS)实锤 CC==1 是预期行为,冻结表 :70「root 初次
   mount 预期 ronly==0」条款本身错。
3. M0-2 panic 拦仍真:exp42 主题=注册修复实证生效+mountroot 成功后真实
   Kernel data abort(pc=0xfffffff00751d188 far=0x40),RESULT.md 事实层
   不改写;exp42 整体不以 INCONCLUSIVE-INSTRUMENT 定性。
4. irq:19.2MHz 口径自洽,35817.6Hz 实测真,裁非阻断行为面观察项,
   exp43 带上界计数槽复核,禁据此单变量归因 panic。
5. exp43 方向:主轴=panic 归因(CI 侧 kernel UUID
   1995981C-056A-3B6E-A366-34D4AA848BD6 离线符号化 pc/lr,far=0x40 解引用
   函数与字段定位;挂点窗=mountroot 成功后 launchd 前含 root remount 链,
   按 M1-GAP 法加两点游标);副轴=ronly 语义复核。恰一次禁重试维持,
   exp43 走全 G 门。

## 勘正注记二(2026-12-15T03:30:00+08:00 追加,历史正文零改写)

58622 验收函(03:25 收讫,exp42 收口批四侧全 PASS+CI 双绿正式闭案)与守护
三十三批两项 P2,主线逐条 fresh 实证后采纳:

1. 第一节第 2 条括注「预注册值集:CB==7 蕴含 CC∈{2,3},窄窗 CB==6 容许
   CC==3;CC==1 不在 CB==7 的合法组合内」系主线转述时混入的推导文,非
   冻结文原文亦非 decode 输出原文:exp42-decode.txt :268 实际输出只有
   「M0-7: 0xCC=1 而 0xCB=7!=6:阶梯一致性矛盾」,冻结文 m0-m6-criteria.md
   :49 条件是 CB<6,并无「CB==7 蕴含 CC∈{2,3}」条款。该括注连同其推导
   一并撤销,机器判读事实以 decode 输出原文为准(历史正文照录不改写,
   以本注记为勘误依据)。
2. EXP30B-33-TEST-STALE-BASELINE-COMMENT-001 属实:bf42 注释块 G8 批一
   段「基线尖 af8dcda1」误标,git 实测 8fc542c0 直接父=23f4ee17(核验线
   138th),af8dcda1 系其祖父(137th)。同缺陷扩展自查:批二段基线尖
   8fc542c0 误标(483c4543 直接父=23f4ee17),收口段基线尖 483c4543 误标
   (e7e86b91 直接父=0b03276a,144th),G6 段基线尖 6efb0cb3 误标
   (4ffd6f22 直接父=0598ae11,133th)。四处同笔勘正为实测直接父,原误标
   值以「原误标」字样留痕于注释,不改写 git 历史。
3. EXP30B-33-TEST-EMPTY-G0-SLOT-CHANGE-CLAIM-001 属实:G8 批一 rp 变化
   行逐行判等恰七行 [3,30,116,118,134,145,147],:136 两版均空串;「八处
   行面含 :136 G0 记录」误,:136 G0-FRESH-PASS 记录系批二(483c4543)才落
   (批二变化恰 [3,136] 两行)。bf42 注释与 binding notes.g8_registration
   同笔勘正为七行并注明 :136 留空待批二。旁证:G6 批变化恰 [3] 一行,
   收口批变化恰 [3,116,145,148] 四行,与各自注释记载判等无误。
4. 收口批 18 文件行数口径小分歧(58622 报 551+/14-,主线曾报 552+/14-)
   照录非阻断,以 git show --stat 实测为真值,主线不复算改口径。

## 勘正注记三(2026-12-15T04:05:00+08:00 追加,历史正文零改写)

核验线代际勘正函与守护三十五批 EXP30B-35-BINDING-PREMATURE-P5-CLOSURE-001
两项 P2,主线逐条 fresh 实证(git log -1 --format=%P)后采纳:

1. 勘正注记二第 2 条「483c4543 直接父=23f4ee17」系再误标:git 实测
   483c4543 直接父=a89a40eba6816289db7f5ffe83f12e20e8415bbd(核验线 139th
   LOG 笔,02:00:26 落链,夹在批一 8fc542c0 与批二 483c4543 之间);
   a89a40eb 直接父=8fc542c0,8fc542c0 直接父=23f4ee17。23f4ee17 对批二
   的正确称谓=曾祖父(核验线八代+审计线四代互证),对批一仍为直接父。
   bf42 批二段基线注释与注释块批二项同笔再勘正为 a89a40eb,其余三处
   父指(G6 批/批一/收口)实测无误零触碰。同缺陷第三次形态教训:批链
   记忆不可靠,基线尖必须逐笔 git 实测直接父,勘正文书自身落链前须
   再验(58622 拦截属实)。
2. EXP30B-35-BINDING-PREMATURE-P5-CLOSURE-001 属实:exp42-binding.json
   notes.pending 在 483c4543 冻结时点写「P5 已闭(批一 12-15 日函+确认件
   收讫登记)」而当时 boot_consumed=null 设备执行开放,整体闭合措辞过早。
   勘正=append-only 追加注记:P5 闭合语义限定为 G8 registration 面,
   设备执行面按当时开放状态注记;exp42 现已正式闭案(58622 验收函 03:25
   收讫,四侧全 PASS+CI 双绿),boot 已消费/boot_consumed 已回填/result=OKAY。
   冻结原文零改写,binding 新 sha256=
   4dfab1abf8838a4af7e25a8550d222a90abd86ba0f14f06ef6908670e6989f73(21964 B),
   bf42 BINDING_SHA256_PIN 同笔重钉,EV42 SUMS binding/ADJUDICATION 两行
   重钉(34 行保持)。

## 勘正注记四(2026-12-15T06:27:00+08:00 追加,历史正文零改写)

1. 守护五十四批 P2 UNIXNU-54-G8-BATCH2-DIRECT-PARENT-001 处置=零改动:
   该 P2 以冻结头 6616b284(03:30 验收勘正批)为审计对象,所指
   「483c4543 直接父误写 23f4ee17」已于 04:05 P2 修正批闭环修复——
   本文件勘正注记三第 1 条与 bf42 注释(:548-549/:558-559/:588-591)
   现值均为 a89a40eba6816289db7f5ffe83f12e20e8415bbd,主线本批 fresh
   git rev-parse 483c4543^ 实测=a89a40eb,a89a40eb^=8fc542c0,
   8fc542c0^=23f4ee17,三代链与勘正注记三逐字一致。守护 resolution
   要求的终值已全部在位,无需再改任何字节;:113 勘正注记二原文系
   历史留痕,照「历史正文零改写」纪律保留,以注记三与本注记为勘误依据。
   冻结 commit raw 第 16 行不可改照录。审计对象时点与现值时点须分辨,
   防止对已修复面重复开批。