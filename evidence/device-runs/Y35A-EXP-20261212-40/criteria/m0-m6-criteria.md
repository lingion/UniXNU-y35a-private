# order 40 mountroot 路径仪器 M0-M6 可执行核对表(v2,S7 落码后)

真源:round-swap-recon-20261212-1405/mountroot-instrumentation.md 第 5 节(预注册判据),槽语义按第 4 节。
本表消费新 8 槽(0xC5/0xC6/0xC7/0xC8/0xCA/0xCB/0xCC/0xCD)+ 既有 0x67/0x68/0x86/0x8E。
v2 变更(主线四裁决,2026-12-12 17:2x,裁决方=主线):S7/0xCC 已按 A1 阶梯值语义落码;M3-b 早退限定按 A3 改全覆盖口径。
评估顺序固定:M0 → M1 → M2 → M3 → M4 → M5 → M6。BOUND 后禁现场改判据。

## 裁决入账登记(裁决方=主线,时间 2026-12-12 17:2x)

- A1(已执行):S7/0xCC 锚改 hfs_mountfs 成功尾(基态 :1966-1968 ronly/flush 区域,实读确认零漂移)。三写点阶梯:进入成功尾(ronly 判断之前)写 1;ronly==0 分支内、flush 调用之前写 2;flush 返回之后写 3。单槽 0xCC 不变,守卫宏照既有形态,纯 store。
- A2(追认):S3/S4 bit0 已醒标记修正形态维持原样,一字不动。主线已对 pin 494ffe1c blob 实读核验:vm_param.h:179 VM_MIN_KERNEL_ADDRESS=0xffffffe000000000ULL(bit63 恒 1);zalloc.c compute_element_size 按 sizeof(vm_offset_t) 取整(:2150-2157,指针对齐);vfs_bio.c:2199 buf_hdr_zone=zinit(sizeof(struct buf),...)(bit0 恒 0 前提成立)。原偏差 D1 转为已追认裁决,不再是待裁决项。
- A3(已执行):S5 完成计数补两笔早退——memdev.c ENXIO 早退(基态 :259-:263 区域)与 EOF/越界早退(基态 :274-:280 区域),各在 buf_biodone 之前加与正常出口同型的 0xCA 高 32 位 RMW+1。M3-b「早退不计数」限定条款废止,改全覆盖口径(见 M3 节)。
- A4(维持):S6 写 5 的 journal 决定点读法不动(journal if 谓词求值前写 5,两路都过 5)。原偏差登记转维持裁决。

## 与规格预注册的已登记偏差

- D1(影响 M0/M2/M3,已获 A2 追认):已醒标记位从规格草案 bit63 改为 bit0。实证:arm64 内核堆 VA 下界 0xffffffe000000000(osfmk/mach/arm/vm_param.h:179),bp 指针 bit63 恒 1、bit62 恒 1;zalloc compute_element_size 按指针尺寸取整,buf 头 8 字节对齐,bit0 恒 0。解码时 0xC8 剥 bit0 得 bp。
- D2(影响 M0 合法值集):0xC6 除规格列出的值外,新增 0xE0|err(bdevvp 失败编码,规格 S2 括注要求)与 0x20|(idx<<8)|(err&0xFF)(调用返回覆盖写,规格 S2 锚行要求)。规格第 4.1 节语义段只写了 0x1X 简写,合法值集须按锚行完整定义收编,否则 M0 会误杀正常页。
- D3(v2 新增,由 A1 裁决直接定义,非偏离):0xCC 语义为成功尾阶梯覆盖写 0/1/2/3,替代规格原「hfs_mount 尾段游标」锚(原锚位于 MNT_UPDATE 分支,root 初次 mount 结构性不可达,主线已裁决改锚)。

## 槽位-判据映射总表

| 槽 | 宿主 | 语义 | 供给判据 |
| --- | --- | --- | --- |
| 0xC5 (S1) | y35a_hfs_glue.c y35a_hfs_register | write-once 游标 1..4;0xE0\|ret=vfs_fsadd 失败 | M1、M6 |
| 0xC6 (S2) | vfs_subr.c vfs_mountroot | 覆盖式游标 1/2/0x1X/0x2X/5/6/7/8;0xE0\|err=bdevvp 失败 | M0、M2、M4、M5、M6 |
| 0xC7 (S3) | vfs_bio.c buf_biowait 入口 | RMW +1 偏置进入计数(读回 n=全程 n-1 次等待) | M0、M2、M3-c、M4 |
| 0xC8 (S4) | vfs_bio.c buf_biowait | 进入写 bp 指针;循环出口后 \|=bit0 已醒标记 | M0、M2、M3-b |
| 0xCA (S5) | spec_vnops.c 低 32 位 / memdev.c 高 32 位 | 提交数 sub=低半区,完成数 done=高半区(三个 buf_biodone 出口全覆盖,A3),±1 带宽 | M3-a/b/c |
| 0xCB (S6) | hfs_vfsops.c hfs_mountfs | write-once 游标 1..7(4 仅 HFS-wrapper 路径;5 在 journal 分支决定点,journal-free 也写,A4 维持) | M2 交叉、M4 |
| 0xCC (S7) | hfs_vfsops.c hfs_mountfs 成功尾 | 阶梯覆盖写:0=未达成功尾;1=达尾但只读跳过 flush;2=flush 已调用未返回(H1 第一现场直接证据);3=flush 完成 | M0、M2 交叉、M6 |
| 0xCD (S8) | vfs_subr.c vnode_label 前后 | 1=调用前;2\|(err&0xFF)<<8=返回后 | M5、M6 |

## M0 仪器齐全性(先跑,失败即停)

逐条核对,任一失败 = INCONCLUSIVE(仪器缺陷),不上第二枪,先修仪器:

1. 页 prefix 判等(本候选页代契约,解码器 PAGE_CONTRACTS 新键;主链基 = exp-30b 16 槽 + 本候选 8 槽 + 保留集 (0xC0,) = 25 槽;S7 已落码,规格原案 8 槽齐全)。
2. panic == False。
3. 0xC0 == 0(金丝雀)。
4. 游标合法值集:
   - 0xC5 ∈ {0,1,2,3,4} ∪ {0xE0|e : e∈[1,255]}
   - 0xC6 ∈ {0,1,2,5,6,7,8} ∪ {0x10|(i<<8)|t} ∪ {0x20|(i<<8)|e} ∪ {0xE0|e}(i≥1,t=typenum,e=err&0xFF)
   - 0xCB ∈ {0,1,2,3,4,5,6,7}(4 可跳过:纯 HFS+ 无 wrapper)
   - 0xCC ∈ {0,1,2,3}(阶梯覆盖写;0=未达成功尾,是合法「未达」而非仪器缺失)
   - 0xCD ∈ {0,1} ∪ {2|(e<<8) : e∈[0,255]}
5. S3/S4 配对自洽:0xC7≥1 而 0xC8==0 = 仪器缺失 rc3;0xC7==0 则 0xC8 必为 0。
6. S5 反单调锁:done > sub+1 = rc3(±1 带宽内合法;done 现为三出口全覆盖,A3)。
7. S6/S7 阶梯一致性锁:0xCC≥1 蕴含 0xCB==7 之前必经成功尾——单页上 0xCC∈{1,2} 而 0xCB<6 = 仪器矛盾 rc3;0xCC==3 而 0xCB!=7 = 仪器矛盾 rc3(flush 完成后下一笔即 CB=7,除非恰停在两 store 之间,单页可容 CB==6 且 CC==3 的窄窗,登记不判死)。
8. 0xC8 bit0==1 时,剥位后的指针应落在内核堆 VA 区间 [0xffffffe000000000, 0xfffffff3ffffffff](sanity 检查,非硬判据)。

## M1 注册段挂起(H4)

| raw 形态 | 结论 | 下一步 |
| --- | --- | --- |
| 0xC5∈{1,2,3} 且 0xC6==0 | 挂在 y35a_hfs_register 对应调用内(1=vfs_fsadd,2=hfs_init_zones,3=hfs_sysctl_register) | 只对命中的那个函数加细粒度游标,或离线审其分配/锁路径 |
| 0xC5==0xE0\|ret | vfs_fsadd 失败但循环继续,hfs 未注册,vfs_mountroot 应 ENODEV 写 0x68 | 若 0x68 仍 0,归 M6 矛盾审查 |
| 0xC5==4 且 0xC6==0 | 注册全过,挂在 bsd_init 段 A 出口到 vfs_mountroot 入口之间(含 order 37 插入点) | 该缝隙无既有仪器,下一枚在此加两点 |
| 0xC5==0 且 0x66 已写 | 未进入 y35a_hfs_register,挂点更早 | 归 M6/UNLISTED,禁现场发明解释 |

## M2 buf 等待实锤(H1 证实)

判据:0xC7≥2(至少一次进入)且 0xC8 bit0==0 → 末次 buf_biowait 未返回,挂起=无期限 buf 等待。

S7 第一现场直接证据(v2 新增,A1):0xCC==2 → 挂起发生在 hfs_mountfs 成功尾的 hfs_flushvolumeheader(HFS_FVH_WAIT) 调用内(flush 已调用未返回),这是 H1 的第一现场直接证据,优先级高于下方间接交叉定位;与 0xC8 未醒、0xCA 的 sub/done 交叉印证。

交叉定位:
- 0xC6 终值 0x10|(i<<8)|t(t=hfs typenum)且 0xCB∈{2,3,4} → 等待发生在 hfs_mountfs 第 (0xCB-1) 阶段读之后:CB=2 → 首个 VH/MDB 读(:1294 区域);CB=3 → 首读之后、第二读/journal/MountHFSPlusVolume 之前的某次 buf 读(含 :1712 journal-FSK 读);CB=4 → 第二 MDB 读之后。
- 0xCB==5 或 6 且 0xCC==0 → 等待发生在 journal 决定点之后或 MountHFSPlusVolume 内(B-tree/catalog buf 读),尚未达成功尾。
- 0xCB==6 且 0xCC==1 → 已达成功尾且只读跳过 flush(root 初次 mount 预期 ronly==0,若出现 CC==1 说明 ronly 非 0,路径假设须复核,归 M6)。
- 0xCB==6 且 0xCC==2 → flush 内挂起(H1 第一现场,见上)。
- 0xCB==7 且 0xCC==3 且 0xC6∈{5,6} → mountfs 已成功(flush 已完成),等待在段 E 尾段。
- 0xC6==0x20|(i<<8)|0(某 FS 调用成功返回)而 0xC8 未醒 → 矛盾:成功返回后又有新 buf 等待未醒,查是谁在 mountroot 之外发起(归 M6)。

下一步:进 M3 细分,不改任何超时/锁参数。

## M3 等待三细分(消费 0xCA,sub=低 32 位,done=高 32 位,±1 带宽)

| 形态 | 型 | 下一步 |
| --- | --- | --- |
| sub-done ≥ 2 | M3-a 提交后 strategy 未完成/未被调 | 查 spec_strategy→mdevstrategy 路由(devsw 表、throttle);下一枚仪器加 spec_strategy 出口/mdevstrategy 入口两点 |
| \|sub-done\| ≤ 1 且 0xC8 bit0==0 | M3-b 丢唤醒竞态(biodone 已跑、msleep 未醒或同 buf 二次等待) | 离线审 4903 buf_biowait/buf_biodone 的 buf_mtxp 窗口与 hfs 块尺寸切换下同 bp 复用;先源码后上机 |
| sub==0 而 0xC7≥2 | M3-c 等待的 buf 不经 spec_strategy(路径假设错) | INCONCLUSIVE-UNLISTED,禁现场发明解释 |

早退计数口径(v2,A3 裁决已执行):mdevstrategy 的 ENXIO 早退(基态 :259-:263 区域)与 EOF/越界早退(基态 :274-:280 区域)两个 buf_biodone 已各补一笔与正常出口同型的 0xCA 高 32 位 RMW+1。done 现为三个 buf_biodone 出口全覆盖,原「done 仅计正常出口」限定条款废止,M3-b 结论不再附带早退盲区限定。

## M4 忙转/慢循环(H2)

判据:0xC7 读回 1(零次 buf 等待)且 0xC6==0x1X 且 0xCB 终值在 {5,6} 之前 → 无睡眠停在 hfs 计算段;结合 0x86 增量高(>100 Hz 持续)判 CPU 忙转。0xCC 必为 0(未达成功尾),非 0 即矛盾归 M6。
下一步:对 hfs_MountHFSPlusVolume/B-tree 打开路径加带上界的迭代计数槽;离线核 MDB 块尺寸字段与 DKIOCSETBLOCKSIZE 交互。

## M5 尾段挂起(H5)

| 形态 | 结论 | 下一步 |
| --- | --- | --- |
| 0xC6==5 | 停在 vfs_init_io_attributes 内(DK ioctl 族) | 对应调用内加两点细化 |
| 0xC6==6 | 停在 VFS_START 返回后的 getattr/能力探测段 | 同上 |
| 0xCD==1 且无 2 | vnode_label 内挂起(H5 证实) | 只读审 phase-a-amfi 的 mac_vnode_label 钩子实现 |
| 0xC6==7 且 0xCD==2\|e | 尾段全过 | 应与 0x67 同真,矛盾归 M6 |

M5 各形态均蕴含 0xCC==3(能进尾段则 mountfs 成功尾 flush 已完成);0xCC<3 而 0xC6∈{5,6,7} = 仪器矛盾归 M6。

## M6 成功矛盾/未覆盖

任一命中 = 仪器缺陷 rc3:
- 0xC6==8 而 0x67==0;
- 0x68 非零而 0xC5/0xC6 全零;
- 任何 write-once 游标回退(需两窗对照才可证,单页只能证值域);
- 0xCD==2 族而 0xC6 不为 7/8;
- 0xCC∈{1,2,3} 而 0xCB∉{6,7}(成功尾在 CB=6 之后、CB=7 之前,其余组合矛盾);
- 0xCC==3 而 0xCB∉{6,7}(6 仅限 flush 完成与 CB=7 两 store 之间的窄窗,见 M0 第 7 条)。

判据矩阵未覆盖组合一律 INCONCLUSIVE-UNLISTED 进 ADJUDICATION,禁重试 boot。

四问映射(照规格):等 root 设备/等 IOCatalogue 已被 exp-31 排除,仅当 0xC6==0 且 0xC5==4 且 0x6C 族回退才重开;等 AMFI = M5 的 0xCD==1 分支;死锁「谁持锁」本 8 槽不可证,M3-b 成立且源码指向锁序时下一枚再加锁持有者指针槽(本轮不预铺)。

## 观测者悖论纪律(R6)

若挂起在新候选上消失,唯一合法结论是「时序敏感,仪器开销即变量」进 ADJUDICATION,禁直接宣布修复;下一步用更轻观测(减 dsb、合并槽)复测。