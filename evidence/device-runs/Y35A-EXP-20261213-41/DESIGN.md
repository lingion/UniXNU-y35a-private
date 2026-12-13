# exp41 设计:hfs_sysctl_register 细粒度游标探针(单变量,只加观测)

写于 2026-12-13 14:32 CST。父候选=exp40(Y35A-EXP-20261212-40,恰一次已消费,判读 M1-REGISTER-HANG)。
状态机位置:DESIGN。本文件是 exp41 的单一假设合同;BOUND 后禁现场改判据。

## 假设与竞争假设

- H-SR(主假设,离线审计支撑):hfs 内核内编译继承 XNU_KERNEL_PRIVATE,每个 hfs oid 双路径注册
  (__sysctl_set 于 sysctl_early_init + HFS_SYSCTL 构造器链于 hfs_sysctl_register);4903
  sysctl_register_oid 无重复注册检查,对已链入 oid 二次 SLIST_INSERT_AFTER 生成自环;
  设备挂在 hfs_sysctl_register 调用内(0xC5=3/0xC6=0),自旋位置待本候选钉死。
  证据:evidence/device-runs/Y35A-EXP-20261212-40/audit-hfs-sysctl-double-register.md;
  主线独立复跑 round-exp40-audit-recheck-20261213-1416(1470 set/89 ctor/8 自环判等)。
- H-LOCK(竞争):写锁等待(lck_rw_lock_exclusive 于 kern_newsysctl.c:187,patch 后 :211)。
  锁未初始化假说已被 exp40 TMARK 0x15 到达排除,但锁被他人持有的等待形态未排除。
- H-ELSE(竞争):挂点不在 register_oid 内部任何阶段,walk 正常推进但停在别处
  (仪器覆盖外的缝隙);本候选以 0xCE 返回标记+0xD0=5 组合排除或证实。

离线模拟边界(审计助手三函口径,主线已核源码接受):audit 脚本末行
「SELF-LOOPS-PRESENT but no scan hit them before walk end」是模拟结构的必然输出
(环在插入完成后才成立,模拟内后续注册绕开该链),既非零自旋证据,也非设备挂点悬置证据。
设备真实自旋位置只能由本候选的细粒度游标钉死。

## 变量(唯一)

新增 order-40 观测 patch:patches/xnu/native-y35a-sysctl-register-probe-v1.patch
sha256=6b49ec7b1fd9eb3b3cc0abb9b30d85c4866f9b5c269c4bf556a5ecdb47e30939(3611 B,6 hunk,2 文件)。
只加 store 观测,零行为变更:不改控制流、不改锁语义、不加全局符号、不动既有仪器宏字节。
基链 0..39 与 exp40 完全一致(同 8c9411fa 钉定 blob 族,同 driver pin 48965785414)。

## 仪器规格(槽语义真源=上述 patch)

宏 Y35A_SR_SLOT:与 order-39 Y35A_MR_SLOT 同型 store(gPanicBase+0xF000+8*slot,u64 LE,
dsb sy;gPanicBase==0 零访存;XNU_Y35A_A53 且非 16K 页才编译)。独立宏名,零既有字节改动。
四槽均空闲(全 patches SLOT 写点清点:0xCE/0xCF/0xD0/0xD1 零占用;hfs-root patch 内
0xCF/0xD0 字面是常量表数据,非槽写)。

| 槽 | 宿主 | 语义 |
| --- | --- | --- |
| 0xCE (S9) | hfs_vfsutils.c hfs_sysctl_register walk(patch 后 :4392/:4396) | 每进入一个 oid 覆盖写索引 1..8;该 oid 的 register 调用返回后覆盖写 0x8000000000000000\|索引(返回标记) |
| 0xCF (S9) | 同上(:4393) | 当前 walk oid 指针(e->oid,内核 VA) |
| 0xD0 (S10) | kern_newsysctl.c sysctl_register_oid | 阶段游标覆盖写:1=入口(:206) 2=取锁后(:212) 3=编号后/max-scan 完成(:239) 4=插入后(:257) 5=解锁后(:262) |
| 0xD1 (S10) | 同上(:207/:263) | 入口写 new_oidp;解锁后写解析后 oidp(OID2 路径两者同值) |

阶段边界与源码锚(pristine 行号,审计助手三函核对一致):取锁 :187;OID_AUTO max-scan
:194-201(仅 oid_number==OID_AUTO 时执行);插入定位 scan :216-222;SLIST_INSERT :223-227;
解锁 :230。walk 内 8 个 oid 在 early 注册后均已编号(非 OID_AUTO),故 walk 期 max-scan
结构性跳过,阶段 2→3 之间无扫描;阶段 3→4 之间恰是插入定位 scan。

## 预注册判读表(评估顺序固定;0xC5/0xC6 沿用 exp40 语义)

前置:身份四验+M0 沿用 exp40 口径(新四槽纳入合法值集,见 criteria 文件)。

| raw 形态 | 结论 | 下一步 |
| --- | --- | --- |
| 0xC5=3 且 0xD0=3 且 0xCE∈1..8(无返回标记) | SR-INSERT-SPIN:插入定位 scan 自旋实证(H-SR 核心形态),0xCE 钉死第几个 oid,0xCF/0xD1 钉死对象 | exp42 幂等化修复(跳过已编号 oid),单变量 |
| 0xC5=3 且 0xD0=2 且 0xCE∈1..8 | SR-MAXSCAN-SPIN:OID_AUTO max-scan 自旋(意味着某 walk oid 仍 OID_AUTO,与 early 全注册预期矛盾,须先审 early 段) | 先离线审 early 注册序,再定 exp42 形态 |
| 0xC5=3 且 0xD0=1 | SR-LOCK-WAIT:写锁等待实证(H-LOCK),锁持有者另查 | 离线审锁持有路径(lck_rw 调试或下一枚持锁者探针) |
| 0xC5=3 且 0xD0=4 | SR-UNLOCK-HANG:插入已完成,挂在解锁段 | 离线审 lck_rw_unlock 路径 |
| 0xC5=3 且 0xD0=5 且 0xCE=0x8000...\|k(k<8) | walk 第 k 个已返回,挂在第 k+1 个进入前(仪器缝隙)或 e->next 损坏 | 审构造器链 next 指针完整性,下一枚补缝 |
| 0xC5=3 且 0xD0=5 且 0xCE=0x8000...\|8 | walk 8 个全返回但 0xC5 未写 4:挂在 walk 返回到 S1 写 4 之间(printf 或返回路径) | 审 y35a_hfs_register 尾段 |
| 0xC5=4 | 注册全过(exp40 症状未复现,exp41 观测改变了时序或症状本有波动) | 按 exp40 M1 表 0xC5=4 行处理,禁归因观测本身 |
| 0xD0=0 且 0xC5=3 | 进入 hfs_sysctl_register 但从未进 register_oid:sysctl_list 空或首指针损坏 | 审构造器执行与链头 |
| 其余 | INCONCLUSIVE-UNLISTED | 禁现场发明解释,补样或修仪器 |

注:审计助手三函建议的四分支表以 0xD0=2 兼指两段扫描;本设计阶段粒度更细
(2=取锁后/max-scan 前,3=编号后/插入 scan 前),插入 scan 自旋对应 0xD0=3 而非 2,
max-scan 自旋对应 0xD0=2。其「调用外读取遍历」分支在内核源码无该路径(注册后对链的
遍历只在用户态 sysctl 读取,落点离开本调用),由本表 0xD0=5 两行以仪器缝隙口径覆盖。

## 成功/失败/不可判定条件

- 成功(候选目标达成):恰一次 boot 后回读页判读命中上表任一 SR-* 分支,自旋/等待位置
  钉到 oid 索引+阶段粒度;或 0xC5=4 症状消失并如实登记。
- 失败:boot 后无回读/看门狗复位且页不可解析;或判读 INCONCLUSIVE-UNLISTED。
  失败即置 dra=false,进入 ADJUDICATION/LEARN,禁同候选重试。
- 不可判定:页可解析但四新槽全零而 0xC5=3(仪器未生效,先审 patch 是否进链/宏是否编译)。

## 设备合同

- 恰一次 boot;最长等待沿用 exp40 口径(27s watchdog 观察窗+capture 独立进程);
  同输入禁重试;nonce 由 run-plan 绑定。
- 新鲜性基线=设备现留 exp40 页 76649042c6a32a36540f1ec28e24bef4c8a483ee6ffa89a8e8670550ed56453c;
  pre-boot 页判等白名单(baseline_allowed 双冻结条目沿用,新候选页 sha 必然不同)。
- Forbidden 全保留:flash/erase/GPT 写/RPMB/eFuse/relock/adb 数据写/第二次 boot/
  boot 自动重试/oem debug read readq >= 0xa0000000/修改删除备份 LKG 账本。
- 正式构建/链接/门禁/打包/哈希闭包只在 GitHub Actions;本机 apply 复演仅预演
  (round-exp41-design-20261213-1425:CHECK_OK/APPLY_OK/双文件判等/双应用拒绝)。

## 失败后的下一条离线动作

按判读表分支各自的下一步;若 INCONCLUSIVE,并行推进参考检索(hfs kext 注册序)与
源码差异(early 注册序真实顺序)两项,禁原地重复。

## 后续链(本文件不预填任何实测值)

SOURCE(精确源树 apply --check,CI)→ BUILD(dispatch unixnu-native-build,exp41 manifest)
→ LINKED-GATE → PACKAGE-GATE → PROBE-GATE → RUN-PLAN(新计划绑定全部 gate SHA)
→ G0 → RUN(恰一次)→ ADJUDICATION(独立执行体)→ LEARN。