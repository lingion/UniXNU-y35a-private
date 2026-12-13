# exp40 M1-REGISTER-HANG 离线审计:hfs sysctl 双注册与 SLIST 自环

日期:2026-12-13 13:58 CST。审计对象:exp40 判读 M1-REGISTER-HANG(0xC5=3/0xC6=0,
挂在 y35a_hfs_register 游标 3 = hfs_sysctl_register 调用内)。
方法:预注册下一步「离线审其分配/锁路径」(m0-m6-criteria.md:56),零设备接触。
可复跑工具:scripts/y35a/audit_hfs_sysctl_double_register.py(只读解析冻结内核)。

## 证据链(全部来自冻结实物,非记忆)

1. hfs_sysctl_register 实现(钉住源 /Users/lingion_k/unixnu-ref-hfs-407.30.1
   core/hfs_vfsutils.c:4366):遍历 sysctl_list 构造器链,逐个 sysctl_register_oid。
   链由 HFS_SYSCTL 宏(core/hfs.h:1153)的 __constructor__ 头插建立。
2. 真基底 xnu-4903(upstream-refresh/2026-11-11/sources/xnu-ios12/repo,
   tag 钉住)bsd/sys/sysctl.h:295:XNU_KERNEL_PRIVATE 下 SYSCTL_OID 同时发射
   SYSCTL_LINKER_SET_ENTRY(__sysctl_set, ...)。makedefs/MakeInc.def:100 全局
   -DXNU_KERNEL_PRIVATE;hfs 内核内编译(vendor_hfs_core.py + Makefile.template
   补丁)继承该宏。因此每个 hfs oid 有两条注册路径:
   a. sysctl_early_init(bsd_init.c:419,osfmk/kern/startup.c:604 早期调用)
      → sysctl_register_set("__sysctl_set") 链接器集合注册;
   b. IOKit OSlibkernInit 执行 __mod_init_func 构造器建 sysctl_list 链,
      bsd_init setconf 之后 y35a_hfs_register → hfs_sysctl_register 再注册一遍。
   上游 hfs 是 kext(无 XNU_KERNEL_PRIVATE,路径 a 不存在),内核内 vendoring
   后两条路径同时生效 = 双注册。这是移植引入的结构性缺陷,不是上游 bug。
3. 冻结内核二进制铁证(artifacts/48968635211/ramboot-unpacked/kernel.macho,
   G0 已验 sha):__DATA,__sysctl_set 1470 项,其中 hfs 相关 9 项(含节点
   _vfs_generic_hfs 与 allocated);__DATA_CONST,__mod_init_func 89 项,其中
   hfs_sysctl_register_* 构造器 8 项。两条路径在同一个镜像里同时存在,实证。
4. 4903 sysctl_register_oid(kern_newsysctl.c:143)与新版不同:无重复注册
   检查(新版对已注册槽位直接 panic),OID_AUTO 重编号后 SLIST_INSERT_AFTER
   直接改指针。对已链入的 oid 再插入 = 指针手术制造自环/环:
   - q==oid 时 SLIST_INSERT_AFTER(oid,oid) → oid->next=oid 自环;
   - q!=oid 且 oid 已在链上 → 双前驱 rho 形,遍历可成环。
5. 真实顺序模拟(审计脚本,按二进制实测 set 序与构造器序):early 阶段 1457
   项注册成功(勘误 2026-12-13 14:52 CST:首版脚本 NOAUTO 掩码误用 0x00200000,
   4903 真值 bsd/sys/sysctl.h:163 CTLFLAG_NOAUTO=0x02000000;1470 项中 13 项
   NOAUTO 应跳过,旧掩码命中 0 致 early 多注册 13 项;修正后重跑 rc=0,
   8 处 SELF-LOOP 与 SELF-LOOPS-PRESENT 判语逐字不变,根因结论不受影响;
   重跑原始输出 audit-rerun-noauto-fixed.out 随批落档(15:07 CST 二次勘误替换:脚本打印改实计计数器,该件第 11 行现印 early phase: 1457 oids registered,与本文档一致;此前件印 len(early)=1470 与 :33 互斥,核验方 10.320 审出)。历史原文:early 阶段 1470
   项全注册成功);walk 阶段(构造器逆序)8 个 hfs oid 全部被二次插入,每个都
   制造自环(脚本输出 SELF-LOOP created x8)。本次模拟的编号组合下 walk 自身
   未触环(扫描在触环前 break),但父列表已永久损坏:此后任何同父列表的
   OID_AUTO max-scan/插入扫描/遍历都会死循环。设备实测挂死在 walk 内
   (0xC5=3/0xC6=0),与扫描触环假说一致但未实证(勘误 2026-12-13 16:35 CST:
   模拟编号组合下 walk 未触环,设备挂点亦可能落在取锁等待或阶段 1 前缝隙,
   触环与否及精确自旋槽位待 exp41 细粒度游标钉死,见下;历史原文:说明真实
   时序/编号下扫描触环(模拟与实测的残差 = 精确自旋槽位待细粒度游标钉死,
   见下))。

## 结论

根因(高置信):hfs 内核内编译继承 XNU_KERNEL_PRIVATE,oid 同时进
__sysctl_set(early 注册)与构造器链(hfs_sysctl_register 二次注册);
4903 sysctl_register_oid 无幂等保护,二次插入损坏 SLIST,扫描死循环。
锁路径(sysctl_geometry_lock)本身初始化正常(exp31 到达 IOFindBSDRoot
证明 IOKit 期 sysctl 注册可用),排除锁未初始化假说。

## 下一枚候选(预注册路径:只对命中函数加细粒度游标)

exp41 = 细粒度游标探针(单变量,只加观测不改行为):
- hfs_sysctl_register walk 内:每进入一个 e 写 0xCE=索引(1..8),
  0xCF=oid 指针;调用返回后 0xCE 高位标记。
- sysctl_register_oid 内:0xD0 阶段游标(1=入口 2=取锁后 3=编号后
  4=插入后 5=解锁后),0xD1=当前 oid 指针。
- 判读:0xCE/0xCF 钉死挂在第几个 oid;0xD0 钉死挂在取锁/扫描/插入哪段。
  判读细化(勘误 2026-12-13 15:07 CST,对齐 exp41 DESIGN 四分支表):0xD0=1=锁等待另查;0xD0=2 且 0xCE 停在某索引=OID_AUTO max-scan 自旋(walk 期 oid 均已编号,该支与 early 全注册预期矛盾须先审 early 段);0xD0=3 且 0xCE 停在某索引=插入定位 scan 自旋实证(H-SR 核心形态,239 写点后);0xD0=4=插入完成挂解锁段,审 lck_rw_unlock;0xD0=5 且 0xCE 带返回标记=walk 仪器缝隙或 e->next 损坏,按 DESIGN :60/:61 两行分读。历史原文:若 0xD0=2 且 0xCE 停在某索引 = 扫描自旋实证;若 0xD0=1 = 锁等待,另查。
exp42(条件:exp41 实证双注册自旋)= 修复候选,单变量:
hfs_sysctl_register 跳过已编号 oid(oid_number != OID_AUTO 即 early 已注册),
幂等化;或等价的 glue 侧去重。修复后预期 0xC5=4、0xC6 推进到 vfs_mountroot。

## 复跑

python3 scripts/y35a/audit_hfs_sysctl_double_register.py \
  --kernel /Volumes/Mobile/UniXNU-build/artifacts/48968635211/ramboot-unpacked/kernel.macho

输出含 walk 顺序、early 计数、SELF-LOOP 清单;本次运行 rc=0,
SELF-LOOPS-PRESENT(8 处),与设备 M1 判读一致(掩码勘误后 14:50 CST 重跑同判语,
见 audit-rerun-noauto-fixed.out)。