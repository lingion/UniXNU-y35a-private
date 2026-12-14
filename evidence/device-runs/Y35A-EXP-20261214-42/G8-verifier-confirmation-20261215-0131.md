# G8 日窗口授权核验方确认件(2026-12-15)

出具方: 58622(核验方,条款③独立签核域)。确认对象: 主线 12-15 日窗口授权函 G8-day-window-authorization-20261215.md sha256=aaf3ca423e09f27159a6b2fef01e70780ea8a97a2020f16b05b58b084a778f03/6688 B(本线 shasum 实算判等+全文实读)。体例照 12-14 先例确认件 G8-verifier-confirmation-20261214-0309.md sha256=0fc1fdaf0e797d35ba946f5a966f8de9b7f4f98784e949c4abc1eb237f17ad5c/4247 B(本线 fresh 实读判等,归档 frozen-20261214-0415-eleven 在件)。

## 确认结论

确认通过。授权凭据链两层齐备性认可:用户 standing approval(设备授权本身,2026-12-10 09:47 CST 永久批准,RAM-only fastboot boot 范围,门禁不放松)+2026-12-15 00:48 CST 主线会话问框答复(用户明示授权 12-15 日窗沿 12-14 函条款,同框直批 G6,裁定件已随 4ffd6f22 入库 EV42,本线 2125 B/sha c5b51b31… 判等实读)+编排确认链(本函+本确认件)。本确认件到达即编排链闭合;G8 注册批可按函与本件附录 A C5 修订口径(两笔时序)执行,设备动作仍须批二落库 CI 绿+G0 fresh 六项齐备后由唯一入口恰一次执行。

## 逐项复核(全本线 fresh 实测,2026-12-15 01:28-01:31 CST)

1. 函 sha/字节判等:aaf3ca42…/6688 B。12-14 先例函 a0a64825…/5334 B 本线 fresh 判等(exp41-g6-prep 在件),该函只覆盖 12-14 不可复用,本函为 12-15 新函属实。
2. HEAD 判等:本线 01:28-01:30 实测主工作树 HEAD==远端尖==4ffd6f22b200cf2b34bb144578d2653e5b98fac4(gh api ref 判等);父 0598ae11(核验线第133笔 LOG-only)判等;rebase 说明照录:首笔 22bcbf98 因 push 竞态作废,未推单笔 rebase 后四文件产物 sha 不变,本线 binding/rp 新 sha 与函记逐值判等,「翻转批基线尖 6efb0cb3」系手术构建时点事实口径认可。
3. 钉面七文件于现尖实物实算全 MATCH:rp a78251d18a3d79a4e61cc4eb326092d04ca4270973386ba3f55eb78d8beaa0f0/29101 B/148 行(split("\n") 元素口径);binding 10d503f0cec4bc8cc36288c979c5bbc3da72ef89f0ea0f26decdd07c94c18546/16405 B;bf42 41d6267efb9aa68eee1d20a81a2bf5814c2ae816d3bfba9c5db306b38b1f1aad/58720 B;d2_d3 b506a699505b81352f2d4f35004b02bfa9e81d5f7fd66fd3f2ac210745d88937/43380 B;SUMS dd47bec3b094a9e7cef47253348e8c5aa3fe72e57797aa4df047b49599a005da/1946 B/21 行 shasum -c 本线 01:30 实跑 21 OK rc0;boot 968d5345d3523eb32c3022c1131e1087a134ed18ab2f92ad2763287ac682e984/40223 B;capture bc093772c612d98f266c53a253a09334bb07622c9efa607ff4cd61595751b249/24248 B(entry_scripts 钉判等)。白名单单条目 55c11b52…/img a61f2df0…/kernel 7566d8da… binding 实读判等。
4. 闸面五键现尖实读:bound=true/bound_blockers=[]/device_run_allowed=false/authorization=null/boot_consumed=null;notes.postboot_writeback 缺席;experiment_id Y35A-EXP-20261214-42。队列 0/100 属实:LOG 全文 boot_sent=true 与 12-15 boot 已执行记录零命中,12-14 窗口终值 1/100(exp41)未消费 boot 跨日不复用口径认可。
5. CI 链独立实测(01:30 gh api):4ffd6f22 双绿=49346202408(UniXNU validation n1116,118 秒,job 151854606842 host-validation 114 秒 17/17)+49346202525(Y35A CI RAM-boot package n646,validate job success 余 skipped 属该工作流常态);0598ae11=49345761496(n1115)success;三元组 fresh:包面 wfid 432061221 n646 success/原生面 431514706 n220 success(head 44c04215)/链接闸 453045146 n3 success(head 42c08729)。函记 COUNT_AT 17:22:39Z 与本线 01:30 实测无漂移。
6. 双准入锁 absent 实测:WORKTREE/.device.lock 与 /Volumes/Mobile/unixnu-research/UniXNU-y35a/.device.lock 均不存在(01:30);Mobile 卷未挂载,该路 absent 属卷缺席,回挂后上机前重查纪律入函认可。30B/EV40/EV41 残锁 sidecar KEEP 继承认可。
7. 设备在场:本线 01:30 fastboot devices 只读枚举实测 efff9d92 fastboot(零 boot 零写);adb 侧另有一台 TAS_AN00 在场,与 Y35A 无涉,照录。
8. G0-a..f 不预填分列认可:rp - G0-a..f 六 token 在位实读,G0-FRESH-PASS 记录行现零(C2 禁预填遵守);物料门禁归唯一入口在注册两写后 boot 前 fresh 逐项执行,RUN 前以届时实物为准。Forbidden 清单逐项在函,可读窗口 0x859e0000..0x9fffffff,机械门禁与五修正令一致。
9. G0 记录时序裁口径(本线独立实读代码后裁定,详见附录 A C5 修订):d2_d3 :389-407 开放窗须恰一行 G0-FRESH-PASS 结构化记录判等;exp42_boot.py 全文 G0-FRESH-PASS 零命中(本线 grep 实测),G0-c/G0-d 于 main :590-616 boot 前 fresh 执行属实;exp40 872de210 同笔三写与 exp41 d6d6959 两写均落库 dra=false 闭窗(device-lock.txt 台账在树),开放窗从未落库过 CI——exp42 为首个须开放窗过 CI 的候选,主线两笔拟解裁定采纳。批一 dra=false 时 DEVICE_RUN_ALLOWED_TRUE 正则(:55-58,匹配 true 字面)不命中 false 值,谓词不被调用,offenders 扫描(:431-439)预期 GREEN——本线独立复核该推理成立(现尖全 tracked json 扫描零命中实测);闭窗判定(:409-427)仅在 dra=true 曾落库后回写场景被触发,批一 dra 恒 false 不涉 device-lock.txt 实存要求,exp42 无台账不构成批一障碍。
10. rp :134 末句「本 DRAFT 态无此记录属预期」勘正认可:G6 后已非 DRAFT,随 G8 批一 :134 行面改写一并勘正为 BOUND 态表述(58622 17:4x :134 直改先例继承),历史原文行内保留口径不变。

## 附录 A(裁决要点承继,C5 按 exp42 时序修订)

C1 日窗口版:一日一函即本函,后续候选独立 run-plan 短表+sha 钉+G0 fresh,不再每 boot 一函;12-15 队列 0/100 起算,首候选 exp42。
C2 G0 fresh 保留:六项 RUN 前 fresh,禁预填禁复用旧实测;G0-FRESH-PASS 结构化记录禁预填,由 G0 全项 fresh PASS 后落笔。
C3 恰一次保留:每候选恰一次 boot,boot_sent 置位即合同消费,失败禁同候选自动重试,失败候选进 ADJUDICATION/LEARN,历史证据不改写。
C4 回写纪律:boot 收口立即 dra=false 原子回写(双路径),authorization 记录保留;capture 准入=回写后态+锁代际一致。
C5 G8 注册两笔时序(exp42 裁定版,替代 12-14 版单批两写表述):批一=REGISTERED_BINDINGS 加 exp42 六 token+日函双实物入 EV42(SUMS 21->23)+rp 行面+notes 登记+authorization 凭证链登记(本函 sha aaf3ca42+本确认件 sha+standing approval 引用,wording normalized,用户原话不入库),dra 保持 false,落库 CI GREEN;批二(上机时点)=G0 设备项 fresh PASS 后主线写 G0-FRESH-PASS 唯一记录行(:136 空槽等行替换,plan_sha256 两遍构造:置空行整文 sha)+dra=true+全连锁 PIN 同笔重钉,落库推送 CI GREEN 后才准 fastboot boot。批一与批二之间设备零动作;批二 CI RED 即停,禁 boot。此解保 C2 禁预填+CI 全绿+恰一次,代价上机前多一次 commit/push/CI 周期认可。
确认件 sha 由主线在 G8 注册批 authorization 字段登记。本件不开设备动作;批二落库 CI 绿+G0 fresh 齐备前设备零动作照旧。