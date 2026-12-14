# P6 块级审计闭案记录 — exp42 (run 49229907388) vs exp41 (run 49089541462)

时刻: 2026-12-14 16:39 CST。执行: 主线会话(设备零动作,dra=false)。
性质: 离线主机预演测量,正式证据以 CI 为准;本记录为 P6 blocker 的归位判读证据。

## 输入判等(fresh 实测)

- exp41 zip: /Users/lingion_k/unixnu-offline-scratch/exp41-package-49089541462/ramboot.zip
  sha256=17265b95b6caa61973fa22b68accf8f3a44995ce5b52a642df76fc66a97073d8
  == artifact 16666053101 API digest; size=80517678 B == API size。
  解包 108 件到独立空目录 unpacked/(路径安全检查后 extractall);
  包内 SHA256SUMS 29/29 OK(shasum -c 真实 rc=0,输出 p6-exp41-sums-check.txt)。
- exp42 zip: 此前 G3 已判等(910e77cd…/80521033 B),unpacked/ 108 件,包内 SUMS 29/29 OK。

## 首跑(v1)与根因

p6_audit.py 首跑 17 检查 6 MISMATCH(rc=1,输出 p6-audit-output.txt)。
逐项 fresh 字节实读定性,六个 MISMATCH 全部是 v1 判据缺陷,不是产物未归位差:

1. root-tree.tar byte_equal 假设错误。实测 114 成员集合相等;内容差恰两件:
   - ios12-root/CLOSURE.json: 全部差行是 origin 路径内嵌 runner 临时目录名
     (y35a-package-ylgm1squ -> y35a-package-aep2gsjy),归一化后逐字节相等。
   - ios12-root/rootfs.cpio.gz: 解压后同长 29630976 B,差 110 字节,
     逐字节定位全部落在 newc 头 devminor 字段(f[8]),值 (1,8)->(1,4),
     属构建宿主设备号;111 成员(含 TRAILER)全部 payload sha 相等,
     除 devminor 外全部头字段相等。tar 层其余差仅全成员 mtime。
2. ramdisk 偏移集不等于 exp41-vs-exp40 先例集:本代 0x3dd000 无差,
   0x3e4000/0x3e5000 有差(记录尺寸变化移动目录叶占用)。改为家族判定
   (卷头对+目录叶带+UUID 块+fseventsd 对),目录块数 10。
3. 卷头 createDate 0->0: v1 误按块首读。实测 HX 签名主卷头在块内 0x400,
   备份卷头在 0x28ffc00(块内 0xc00);createDate 3879997278->3880076114。
   每卷头差恰 17 B:时间戳字段(0x10..0x1f 内 9 B)+finderInfo[1] 8 B 卷 id
   (efd292ddf00eda0a -> 70696b3ab9ec7c24)。
4. 目录块 other 大量: v1 只认恰 4B run。实测 3B run 是 4B 时间戳等字节劈开;
   时间戳双时钟(HFS 1904 epoch 与 unix 1970 epoch,unix 值 0x6b1e5ee0 一带);
   另 UTF-16 十六进制记录名差(fseventsd id 每代重生成,cd66a5->cd5fcf 等)
   与 B-tree 节点计数器 u32(2203->2214)。十个目录块全量归位 other=0。
5. fseventsd 0x23c6000 tmp=False: 该块是 58 B 1SLD 流,内容
   .fseventsd/sl-compat,本无 .BC.D_/.BC.T_ 临时名;v1 误要求每块都有临时名。
6. (v2 首跑自纠)备份卷头偏移笔误 +0x400 应为 +0xc00,修正后全绿。

## 终跑(v2)结果

p6_audit_v2.py,输出 p6-audit-v2-output.txt,真实 rc=0:
TOTAL=28 MATCH=28 FAIL=0。

差量清单(全部归位到登记源):
- 逐字节相等四件: y35a.qcdt 25c4a5fb…/firmware-inputs.json fab243bb…/
  package-toolchain-manifest.json acaf5c2b…/boot-args.bin c27f36b9…
- y35a.qcdt.json: 唯一差键 dtc_sha256(7d0100f5… -> f4105dec…,dtc 二进制代际)
- board.adt: 同长 13192 B,63 差字节单 64B 窗 [0x150,0x18f],random-seed 邻近
- root-tree.tar: 载荷闭包全等(见上),差仅 mtime/临时目录名/devminor
- ramdisk-hfs.raw: 同长 42991616 B,15 差块/4025 B:
  0x0 与 0x28ff000 卷头对各 17 B(时间戳+卷 id);
  目录叶 10 块(0x3db000,0x3dc000,0x3de000..0x3e5000)全部
  ts/name/counter 归位 other=0;
  0x760000 UUID 块 27 B(EA2343A8-BBDF-4A37-8249-CAE0D6697F09 ->
  FC2D40B7-6BE4-444E-AF44-848401B5D5EF);
  0x23c5000 fseventsd 主 chunk 双侧 8666 B SLD+临时名,
  0x23c6000 sl-compat chunk 双侧 58 B SLD。

## 判读

P6(跨代际包差全部可归因到构建元数据/时间戳/卷 id/fseventsd 重建,
rootfs 载荷逐字节闭包)通过。与 exp41-vs-exp40 先例同型,另新增两类
登记源: root-tree.tar 元数据面(mtime/runner 临时目录/devminor)与
目录叶占用漂移(偏移集非不变量)。无未归位差块,无 ADJUDICATION 事项。

产物: p6_audit.py(v1 保留不改写)/p6_audit_v2.py/p6-audit-output.txt/
p6-audit-v2-output.txt/p6-exp41-sums-check.txt/本记录。

## 归属声明(审计线要求补笔)

本记录的 exp42 对照 run 49229907388(Y35A CI RAM-boot package,
workflow_dispatch,head_sha=9de279096d33eea9890d6a1efebcece3161da3ab,
2026-12-14T06:48:02Z,success)与存储审计线生产者工件
y35a-root-tree-49229907388(artifact 16725860057,37693928 B)属同一
run 的两类产物:对照包(本记录 exp42 侧输入 zip,artifact 16724174363
y35a-ramboot-49229907388,80521033 B)与根树容器(存储审计线生产者
工件)。同 run 另含 root-tree.tar(artifact 16725715421,37276672 B)与
y35a-ios12-system-root-49229907388(artifact 16725561688,2826122994 B),
四产物同 run 归属,以上元数据均 gh api fresh 实查(2026-12-14 17:28 CST)。

分行写死(审计线终裁件同段落账口径):
- exp42 对照 run = 49229907388(head_sha=9de279096d33eea9890d6a1efebcece3161da3ab)。
- exp41 对照 run = 49089541462(head_sha=02b9340026b6c6559f9f55aac6349f94d3def39b,
  workflow_dispatch,2026-12-13T08:53:26Z,success)。
- exp41 对照包 artifact = 16666053101(y35a-ramboot-49089541462,80517678 B,
  sha256=17265b95b6caa61973fa22b68accf8f3a44995ce5b52a642df76fc66a97073d8,未过期)。
- exp41 存储审计线生产者工件 = y35a-root-tree-49089541462(artifact 16665699427,
  37692161 B);与 exp42 侧 37693928 B 差 1767 B,属跨代 tar 元数据面,与 P6 定性一致。