# Y35A-EXP-20261213-41 ADJUDICATION(候选失败后根因定案)

记录时间:2026-12-14T04:45:00+08:00。触发:exp41 恰一次 RUN 收口,
decode 判读 INCONCLUSIVE-INSTRUMENT(M0-exp41 完备性失败,0xCE=0x9 越预注册合法值集)。
本文件不改写任何历史证据与历史判读;exp41-decode.txt/RESULT.md 原文保持。

## 一、结论摘要

1. 仪器值集缺陷成立:exp41 DESIGN/audit 预注册的 S9 walk 合法值集
   {0..8}∪{0x8000000000000000|k,k∈1..8} 把 walk 元素总数钉成 8,
   而冻结内核二进制实证链长为 9。0xCE=9 是真实链长的如实记录,不是乱值。
2. 修正值集(含 9)下,本次槽组合形态归属 SR-INSERT-SPIN(H-SR 核心形态):
   前 8 个 ctor 链 oid 被二次插入损坏父链,第 9 个元素(allocated 静态基座)
   在 sysctl_register_oid 插入定位 scan 中死循环。
3. 历史判读 INCONCLUSIVE-INSTRUMENT 保持不变(BOUND 后禁现场改判据);
   本文件为事后 ADJUDICATION,归属结论仅作为 exp42 候选设计输入。
4. 初判修正:12-14 04:03 通报的「11 oid」系按补丁面宏调用数粗算,
   fresh 二进制复核后修正为 9(见第二节)。修正函待发 58622 与审计方。

## 二、9-oid 实证链(全部 fresh 二进制解析,非源码推断)

对象:/Volumes/Mobile/UniXNU-build/artifacts/49089541462/ramboot-unpacked/kernel.macho
sha256 468a4f48f01ea4e22e2c87dbf33fea20661640fd6b167b6c7c3d2b151b954d36,13434992 B
(与 exp41 boot 候选 prefix 468a4f48f01ea4e2 同源)。
解析方法:struct 遍历 LC_SEGMENT_64/LC_SYMTAB,nlist_64 16B/项,
过滤 N_STAB(n_type=0x20,val=0)调试符号后按符号值判成员(教训见第六节)。

### 2.1 补丁面宏调用 11 个,其中 2 个被条件编译裁掉

patches/xnu/native-y35a-hfs-root-v1.patch 的 HFS_SYSCTL 宏调用共 11 处,
其中 PROC 两处(alloc_tracing/alloc_trace_info)位于 `#if HFS_MALLOC_DEBUG` 块内,
本构建未启用该宏,不发射。allocated QUAD 宏调用在 #endif(:74337)之外(:74339),
参与构建。故源码面参与注册的宏调用 = 9。

### 2.2 __DATA_CONST,__mod_init_func 实证:8 个 hfs ctor

该 section 共 89 项(注意:__mod_init_func 同名 section 在多 segment 出现三份,
89 项这份在 __DATA_CONST,须按 segment 名选)。[0]..[7] 恰为 8 个 hfs ctor:

| idx | ctor 符号 | 入口 VA |
|---|---|---|
| 0 | hfs sysctl ctor(hfs) | 0xfffffff0075362e8 |
| 1 | kdebug | (同段连续) |
| 2 | kdebug_allocation | (同段连续) |
| 3 | jnl | 0xfffffff00754f2b4 |
| 4 | jnl_kdebug | (同段连续) |
| 5 | jnl_kdebug_trim | (同段连续) |
| 6 | jnl_trim_flush | (同段连续) |
| 7 | always_do_fullfsync | 0xfffffff0075704f0 |

[8] 起为 __GLOBAL__sub_I_OSDebug.cpp 等非 hfs ctor。
关键实证:_hfs_sysctl_register__vfs_generic_hfs_allocated ctor 符号 ABSENT——
allocated 虽有宏调用文本,但二进制中没有它的 ctor。

### 2.3 sysctl_list 静态头 = allocated 链(第 9 元素的真实来源)

- sysctl_list@0xfffffff007798128 的静态值 = 0xfffffff007798118
  = _hfs_sysctl__vfs_generic_hfs_allocated_chain。
- 该链节内 oid 指针 = 0xfffffff0077980c8 = _sysctl__vfs_generic_hfs_allocated,
  name 字段实读 "allocated",number=-1(OID_AUTO),kind=0x80c00004,
  arg1=0xfffffff00783cd40,next=0。
- 全镜像扫描:qword 引用 allocated chain 地址(0xfffffff007798118)恰 2 处
  ——sysctl_list 槽本体 + symtab 区。无其他写入点。
- 其余 8 条链(含 fullfsync chain@0xfffffff007798200)静态 next 全 0:
  链由 ctor 运行时头插建立;唯 allocated 是链接期就在 sysctl_list 上的静态基座。
- 全部链结构位于 __DATA,__data(flags=0,可写)。

### 2.4 __DATA,__sysctl_set 交叉验证:恰 9 个 hfs 成员

该 section 共 1470 项。按符号值域判定(非名字子串):索引 656-663 为 8 个
_sysctl__vfs_generic_hfs*(hfs/kdebug/kdebug_allocation/jnl/jnl_kdebug/
jnl_kdebug_trim/jnl_trim_flush/allocated),另 always_do_fullfsync
(parent=_vfs_generic)@0xfffffff0077981b0 亦属 hfs 注册面,合计 9 个 hfs 相关成员。
early 注册 1457 项(13 项 NOAUTO 跳过),hfs 9 成员不在 early 集内,
由 hfs_sysctl_register 运行时注册——与 S9/S10 仪器面对齐。

### 2.5 walk 序与第 9 元素身份

hfs_sysctl_register@0xfffffff00757024c 反汇编亲验:
adrp x8,0xfffffff007798000 + ldr x19,[x8,#0x128] 直读 sysctl_list;
x20=gPanicBase 指针@0xfffffff007814a90;S9 槽 store(str 寄存器偏移)+dsb;
bl 0xfffffff0075bcf44 = sysctl_register_oid;
返回标记 orr x9,x21,#0x8000000000000000(b24102a9);
walk 推进 ldr x19,[x19,#8] + add x21,x21,#1。

ctor 数组序执行头插后,walk 从头遍历为逆序:
fullfsync → trim_flush → trim → jnl_kdebug → jnl → kdebug_allocation →
kdebug → hfs → allocated(第 9)。
即前 8 个元素来自 ctor 头插,第 9 个元素 = 链接期静态基座 allocated。

### 2.6 现场槽与实证链逐一对上

- 0xC5=3:exp40 S1 游标停在 hfs_sysctl_register 调用内(stage 3),与 exp40 一致。
- 0xCE=9:S9 walk 计数走到第 9 个元素——真实链长 9,仪器值集只认 8。
- 0xCF=0xfffffff0077980c8:S9 当前元素 oid 指针,与 allocated oid 地址精确判等。
- 0xD1=0xfffffff0077980c8:S10 stage1 new_oidp 同址——第 9 次 register_oid
  的入参就是 allocated。
- 0xD0=3:S10 游标停在 stage 3。对照 pristine kern_newsysctl.c(exp24-clean2 源树):
  sysctl_register_oid 无重复注册检查,OID_AUTO max-scan 后进入插入定位
  scan(SLIST_FOREACH);stage 3 = 编号完成/插入定位 scan 段。
- 0xCE 无返回标记(0x8000... 位未置):第 9 次 register_oid 未返回。
- panic=False/irq_storm=False/时基 27.275s 正常(effective_rate_hz=1409.5):
  非 panic 非中断风暴,是单核在 scan 内空转,与 27s watchdog 后回 fastboot 一致。

## 三、修正值集下的形态归属:SR-INSERT-SPIN(H-SR)

合法值集应为 {0..9}∪{0x8000000000000000|k,k∈1..9}。在该值集下:
前 8 个 oid 已被 early/ctor 路径编号并挂入父链,hfs_sysctl_register 二次插入
损坏父链结构(SLIST 自环),第 9 个 allocated 的插入定位 scan 沿自环死循环,
表现为 0xCE=9 + 0xCF==0xD1==allocated oid + 0xD0=3 + 无返回标记。
这与 exp40 audit-hfs-sysctl-double-register.md 预注册的 H-SR 核心形态一致
(该文档原文已写「hfs 相关 9 项(含节点与 allocated)」,但其 walk 枚举只数了
8 个 ctor 元素——盲区见第四节)。

## 四、仪器缺陷根因:audit 脚本 walk 枚举遗漏静态基座

scripts/ci/audit_hfs_sysctl_double_register.py 复跑坐实:walk 枚举只沿
ctor 发射面数元素(8 个),未把 sysctl_list 静态头指向的 allocated 基座计入,
DESIGN 值集 {0..8} 由此而来。缺陷是枚举口径缺陷,不是内核行为异常。
修正方向(exp42):枚举 = ctor 发射集 ∪ 静态基座集,值集上界 9;
同笔修正解码器合法集、gates 契约、DESIGN 勘误注与全部连锁钉值(成对笔纪律)。

## 五、未解子项(如实登记,禁猜测)

allocated 静态基座的源级来源未定位:
- vendored 参考源 /Users/lingion_k/unixnu-ref-hfs-407.30.1/core/hfs_vfsutils.c:4259
  的 allocated 走 HFS_SYSCTL 宏(应发射 ctor),core/hfs_vfsutils.c:4364 的
  sysctl_list 是 tentative definition,无初始化语句。
- 补丁面 :74339 同样是宏调用形态;全补丁面 sysctl_list 出现点仅 6 处
  (extern/宏两行/定义/两 walk),无静态初始化语句。
- scripts/ci/vendor_hfs_core.py(294 行)只有 journal sysctlbyname 变换,
  无 sysctl_list/allocated 变换。
- 但二进制静态态实证:allocated 无 ctor、sysctl_list 静态头指向其链、
  全镜像引用恰 2 处。实际构建源与参考源/补丁面在 allocated 注册形态上存在差异,
  产生该静态初始化的源级语句尚未定位。此子项不阻塞 exp42 值集勘正与幂等化
  (二者只依赖二进制实证链),但 exp42 DESIGN 须携带本未解子项原文。

## 六、过程教训(供后续解析复用)

1. mach-o symtab 含 N_STAB 调试符号(n_type=0x20,val=0)与真符号同名双条目;
   naive val2name 字典被 0 值 stab 覆盖会得出「ctor 0 命中」假象。
   必须过滤 val=0/按 n_type,成员判定用符号值集合不用名字子串。
2. __mod_init_func 同名 section 在多 segment 出现(89/1/1 项三份),
   须按 segment 名(__DATA_CONST)选,否则枚错数组。
3. 「11 oid」初判(按补丁面宏调用数粗算,未扣条件编译与静态基座)已修正为 9;
   教训:链长结论必须自冻结二进制实证,禁源码面粗算。

## 七、处置与下一步(交 58622 裁决)

- exp41 恰一次合同已消费,device_run_allowed=false 已回写,禁同候选重试。
- exp42 候选方向:①M0 值集勘正({0..8}→{0..9},返回标记 k∈1..9);
  ②audit 脚本 walk 枚举补 allocated 静态基座;③H-SR 修复本体 =
  hfs_sysctl_register 幂等化(跳过已编号 oid),消除二次插入自环。
  解码器/gates 契约/DESIGN 勘误注同笔连锁重钉;新 BOUND run-plan+全门禁+G0
  才准再 boot。2026-12-14 日窗口已用 1/100。
- 历史 exp40 audit 文档、exp41-decode.txt、RESULT.md 判读原文均不改写。

## 八、勘误注(2026-12-14 05:36 CST 纯文档勘误批,58622 收口 PASS 函 a3453699/7087 B 第六节;追加注,历史原文不改写)

1. :117 路径勘误:本文第四节「scripts/ci/audit_hfs_sysctl_double_register.py」系误写,仓内实际路径 scripts/y35a/audit_hfs_sysctl_double_register.py(git ls-tree 判真,scripts/ci 无此件;本主线勘正批亦曾按误写路径 shasum 报 No such file 后 find 实读纠正,同一教训)。
2. §2.4 末句勘误:「hfs 9 成员不在 early 集内,由 hfs_sysctl_register 运行时注册」与二进制实证相反,且与本文 §三「前 8 个 oid 已被 early/ctor 路径编号」自相矛盾。勘正句(照 58622 函第六节):「early 注册 1457 项(13 项 NOAUTO 跳过),hfs 9 成员全部在 early 集内且全部注册;set 内静态 number=-1 为链接期值,运行时已由 early 编号;walk 二次插入才触环」。主线独立复核(2026-12-14 05:35 CST,冻结内核 468a4f48 fresh 解析):__sysctl_set set#656-664 九成员 kind 逐项解析 NOAUTO(0x02000000)位全 False,全部进 early 注册;与 58622 源级+二进制双证一致。该事实再证幂等化(跳过已编号 oid)判据对 9 成员(含 allocated)全真,exp42 DESIGN 采勘正句,禁采原误句。
3. 两项勘误均不改变根因结论(9-oid 链/SR-INSERT-SPIN/audit 枚举盲区)与 exp42 方向;本注为追加,§一至§七原文保持。
