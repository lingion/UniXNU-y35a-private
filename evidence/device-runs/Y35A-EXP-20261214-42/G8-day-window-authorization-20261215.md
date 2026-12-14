# G8 日窗口授权函(主线编排确认函,日窗口版)

日期: 2026-12-15 01:26 CST(2026-12-15 日窗口)
出具方: 主线(exp42 执行会话)。照 12-14 函先例 G8-day-window-authorization-20261214.md sha256=a0a64825f0dbfde04f95b02d36628f79b870bc1bc7187763d83365d86889110c/5334 B 体例(本批 fresh shasum 判等收讫;该函只覆盖 12-14,不可复用,本函为 12-15 新函)。核验方确认件待 58622 出具(12-14 先例 G8-verifier-confirmation-20261214-0309.md sha256=0fc1fdaf0e797d35ba946f5a966f8de9b7f4f98784e949c4abc1eb237f17ad5c/4247 B,本批 fresh 判等实读体例)。

## 授权凭据链(两层缺一不可)

1. 用户 standing approval(设备授权本身):2026-12-10 09:47 CST 永久批准(RAM-only fastboot boot 范围,免逐次申请,门禁不放松)+设备线指令与日百次上机令(wording normalized; the operator's verbatim requests are not reproduced in repository artifacts)+2026-12-15 00:48 CST 主线会话问框答复:用户选定「授权 12-15 日函」,明示沿用 12-14 函条款(当日至少 100 次不同产物启动授权,机械门禁全自动保留,恰一次 boot 纪律与 GOAL 禁止项全保留)。同问框用户直批 exp42 G6 翻转,裁定件 ADJUDICATION-user-exp42-G6-direct-approval-20261215-0116.md 已随 G6 批入库 EV42。
2. 编排确认链:本函(主线 12-15 日窗口函)+核验方确认件(待 58622 出具,到达前 G8 注册批不落、设备零动作)。

## 日窗口登记

- 窗口日期: 2026-12-15;候选队列上限: 100(不低于 100,依用户日百次指令);已用 0(12-15 零时至今零 boot;12-14 窗口终值 1/100 未消费 boot,跨日不复用)。
- 首候选: Y35A-EXP-20261214-42(BOUND,G6 翻转批 4ffd6f22b200cf2b34bb144578d2653e5b98fac4 落库,三件齐:编排签 1741+58622 签 1742+用户裁定件替代第三签,审计线不签署立场照录;CI 双绿 fresh 判等 validation n1116=49346202408+package n646=49346202525,head 均 4ffd6f22,completed success)。
- 后续候选: 每候选独立 run-plan 短表+sha 钉+G0 fresh,不再每 boot 一函;一日一函即本函。
- 每候选恰一次 boot;boot 收口立即 dra=false 回写(条件三加固批继承,双路径原子回写,authorization 记录保留);失败即下一候选,禁同候选自动重试;失败候选进 ADJUDICATION/LEARN,历史证据不改写。
- Forbidden 全保留: flash/erase/GPT 写/RPMB/eFuse/relock/adb 数据写/第二次 boot/boot 自动重试/oem debug read readq >= 0xa0000000/修改或删除备份 LKG 账本。可读窗口 0x859e0000..0x9fffffff。
- 机械门禁全保留: boot_sent 先置位/O_CREAT|O_EXCL 原子锁+inode 身份+quarantine+flock/capture 准入=回写后状态+锁代际一致(五修正令 67.180)/entry_scripts 自校验/键集闭集白名单/G0-e 由唯一入口在注册两写后 boot 前 fresh 执行。

## 出具时 fresh 实测(2026-12-15 01:25-01:26 CST,禁预填,全部程序实算)

1. HEAD==远端尖判等 4ffd6f22b200cf2b34bb144578d2653e5b98fac4(01:25:39 git ls-remote 镜像判等;父 0598ae1126bf44cb4b1857e50d638f6ee7adcd20 核验线第133笔 LOG-only;G6 首笔 22bcbf98 因 push 竞态 rebase,未推本地笔重做,四文件产物 sha 不变,旧 sha 作废照录)。
2. 冻结钉面(真树现尖实物 fresh):run-plan a78251d18a3d79a4e61cc4eb326092d04ca4270973386ba3f55eb78d8beaa0f0/29101 B/148 行(split("\n") 元素口径);exp42-binding 10d503f0cec4bc8cc36288c979c5bbc3da72ef89f0ea0f26decdd07c94c18546/16405 B;bf42 41d6267efb9aa68eee1d20a81a2bf5814c2ae816d3bfba9c5db306b38b1f1aad/58720 B;d2_d3 b506a699505b81352f2d4f35004b02bfa9e81d5f7fd66fd3f2ac210745d88937/43380 B;EV42 SHA256SUMS dd47bec3b094a9e7cef47253348e8c5aa3fe72e57797aa4df047b49599a005da/1946 B/21 行 shasum -c 全 OK rc0(01:25 实跑)。
3. 设备门现态: bound=true/bound_blockers=[]/device_run_allowed=false/authorization=null/boot_consumed=null(01:25 binding 实读);入口现值 boot 968d5345d3523eb32c3022c1131e1087a134ed18ab2f92ad2763287ac682e984/40223 B+capture bc093772c612d98f266c53a253a09334bb07622c9efa607ff4cd61595751b249/24248 B(与 entry_scripts 钉判等);白名单终值单条目 55c11b52d0854e505270d9b7519629b36c5e8a08ced82726b7c931b5f1ede218;img_sha a61f2df06dd10d2f957e531abc8963ba45a504254810ba82a295ba6aacea1698;kernel_sha 7566d8da7f2f9c0321cc9f48bc2ab801a9871d2f709b3e45c8a67b0edd427cf7。
4. CI 链(fresh gh api 01:22):G6 笔 4ffd6f22 双绿=run 49346202408(UniXNU validation n1116)+49346202525(Y35A CI RAM-boot package n646)均 completed success;核验线第133笔 0598ae11=run 49345761496(n1115)success;三面三元组 COUNT_AT 17:22:39Z:包面 wfid 432061221 n646/646、原生面 431514706 n220/220(head 44c04215)、链接闸 453045146 n3/3(head 42c08729)。
5. 双准入锁: WORKTREE/.device.lock 与 /Volumes/Mobile/unixnu-research/UniXNU-y35a/.device.lock 均 absent(01:25:39 实测;Mobile 卷未挂载,该路径 absent 属卷缺席,回挂后上机前须重查)。
6. 设备在场: fastboot devices 实测 efff9d92 fastboot(01:25:41,只读枚举,零 boot 零写)。
7. G0-a..f 物料门禁: 按 rp :129-135 契约由唯一入口在 G8 注册两写后、boot 前 fresh 逐项执行(G0-a 包内 SUMS 全量/G0-b 三 sha+prefix/G0-c getvar 五项+max-download-size 第六查/G0-d 现留页判等/G0-e 唯一入口 fresh/G0-f BOUND+当日函+恰一次合同未消费三查);本函不预填物料实测值,RUN 前以届时实物为准。G0-FRESH-PASS 结构化记录禁预填(C2),由 G0 全项 fresh PASS 后落笔。
8. 核验方确认件: 待 58622 出具(本函随消息送核验方,确认件 sha 到达后补登记于 G8 注册批 authorization 字段)。
9. G0 记录时序口径: d2_d3 registered_window_proven 开放窗(dra=true)须 plan 恰一行 G0-FRESH-PASS 记录判等;exp42_boot.py 无写 plan 路径(fresh grep 实测)。主线已向 58622 提请裁口径(拟两笔解:G8 注册批 dra 保持 false 落库 CI 绿;上机时点批 G0 设备项 fresh PASS 后写记录行+dra=true 同笔落库推送 CI 绿后才 boot),58622 裁复到达前 G8 批脚本按该拟解建草案,不落库。

## 30B 残锁 KEEP 裁决继承

exp40 正式裁决(951ed0b6 函附录)继承:evidence/device-runs/Y35A-EXP-20261210-30B/device-lock.txt.lock(0 B untracked sidecar)KEEP 不删除;EV40/EV41 同名 sidecar 同口径 KEEP。删源作业照旧暂停,新产 tip 目录只复制不删。

## 边界

本函登记授权凭证链,不放松任何执行门禁;每候选仍须完整门禁+G0+恰一次。binding authorization 字段将引用本函 sha+核验确认件 sha+用户 standing approval(G8 注册两写时落笔,受影响契约引脚同笔重钉)。G10 解码判读归 boot 后另批。本函不开设备动作;确认件到达+G8 两写+G0 fresh 齐备前设备零动作照旧。