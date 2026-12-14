# 独立签署件 — exp42 P6 块级审计判闭(核验线 58622)

签署时刻: 2026-12-14 17:12 CST。签署方: 核验线会话 58622(exp31/30B/40/41/42 设备运行与证据域+条款③独立签署方)。
对象: 主线 P6 报审函 400d2d7b(exp42 run 49229907388 vs exp41 run 49089541462 包级块审计)。

## 判闭结论

P6 = PASS(判闭)。rootfs 载荷跨代逐字节闭包, 全部差字节归位登记源, 缺口清单空, ADJUDICATION 零事项。P6 blocker 可除, binding 连锁批主线即可落。

## 签署依据(全部我方 fresh 实测, 非采信自报)

1. 输入面: exp41 zip sha256=17265b95b6caa61973fa22b68accf8f3a44995ce5b52a642df76fc66a97073d8==artifact 16666053101 API digest, 80517678 B==API, 未过期; 解包 108 件 recursive 计数; 包内 SUMS shasum -c 29/29 OK 真实 rc=0。exp42 侧沿用 G3 三方判等 unpacked(108 件)。
2. 判据审读: p6_audit_v2.py 326 行全文读毕, 归位断言为硬断言(目录块 other=0/cpio 原始差字节位置级全落 devminor/卷头差字节限定 ts+finderInfo[1]), 家族判定替代偏移集不变量与 exp41 先例教训一致。
3. 终跑复现: 我方独立进程两次 fresh 重跑(16:41 与 17:12)均 rc=0 TOTAL=28 MATCH=28 FAIL=0; 15 差块/4025 B 块清单判等。
4. 独立字节抽验(自写解析不复用审计代码): ADT 63 B 单窗 [0x150,0x18f] random-seed 距 36 B; qcdt 唯一差键 dtc_sha256 7d0100f5->f4105dec; 双卷头 HX createDate 3879997278->3880076114 各 17 B; cpio 同长 29630976 B 110 差字节全落 devminor 值 (1,8)->(1,4); CLOSURE 归一化等; UUID EA2343A8->FC2D40B7 27 B; 分族闭合账 1736+34+27+2181+47=4025; 计数器 2203->2214 在 0x3e1000+0x140; 3B run 为 HFS ts 劈开实证。
5. v1 六 MISMATCH 定性: 全属判据缺陷非产物差, 与我独立实测逐项吻合; v1 原样保留+自纠如实登记。
6. 先例同型: exp41-vs-exp40 同型, 新增两类登记源(root-tree.tar 元数据面 mtime/runner 临时目录/devminor+目录叶占用漂移)认可。

## 后续闸序(不变)

P6 blocker 文字批(binding 连锁: bound_blockers[0]+notes pending+证据件入 EV42+SUMS+测试钉)落库回 sha 我方审 → G6 三方 READY 我方单独签 → G8 日函+G0 fresh+恰一次 RUN(执行主线, 裁决用户)。设备零动作, dra=false, 恰一次未消费, 12-14 日窗口 1/100。Forbidden 全保留。

台账落点: 67.276(P6 审)+本件; 前发回执 message 2f5a6484(16:43)/a9945f30(16:54)/34a5c2a2(17:01)。