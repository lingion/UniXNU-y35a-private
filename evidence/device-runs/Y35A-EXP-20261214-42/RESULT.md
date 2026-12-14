# Y35A-EXP-20261214-42 上机结果(事实层)

记录时间:2026-12-15T02:20:00+08:00。本文件只记录真实执行与真实输出。
判读与后续候选方向另行入账(ADJUDICATION.md,本批同落)。

## 身份与输入锚

- run:Y35A-EXP-20261214-42(exp42 首次真实 boot,RAM-only,零持久写;
  2026-12-15 日窗口第 1 次 boot,当日候选队列上限 100 已用 1)。
- head:483c4543607e91af372a73aa837347e1e918b67c(执行时点本地 HEAD==远端尖,
  gh api branch sha 02:04:43 判等;G8 批一 8fc542c0 CI 双绿(n1122+n647)+
  批二 483c4543 CI 双绿(validation run 49355662064 n1124 completed success
  +package 49355662048 n648 completed success,02:07:14 fresh 实读)后执行,
  58622 C5 两笔时序裁定口径)。
- 执行根:/Users/lingion_k/unixnu-ci-package-worktree(主 worktree 直接执行;
  boot exp42_boot.py 968d5345/capture exp42_capture.py bc093772 与 binding
  entry_scripts sha 判等,双入口字节零改动)。
- boot3.img:/Users/lingion_k/unixnu-offline-scratch/exp42-package-49229907388/unpacked/boot3.img
  56670208 B sha256 a61f2df06dd10d2f957e531abc8963ba45a504254810ba82a295ba6aacea1698;
  kernel.macho 13434992 B sha256 7566d8da7f2f9c0321cc9f48bc2ab801a9871d2f709b3e45c8a67b0edd427cf7,
  prefix 7566d8da7f2f9c03 在 boot3.img 内嵌实测判等(magic Y35AXNU1@0xa68,
  prefix=blob[off+8:off+16]@0xa70,run-transcript :2;boot :395-401 契约)。
- G0 fresh(批二前置 2026-12-15 02:02 CST 实测+唯一入口 boot 前 fresh 复跑):
  G0-a 包内 SHA256SUMS 29/29 OK;G0-b 三 sha+内嵌 prefix 判等;
  G0-c getvar 六项 OKAY(product=lk2nd-msm8916/version=0.5/unlocked=yes/
  secure=no/serialno=efff9d92/max-download-size=0x10000000>=56670208);
  G0-d 现留页 55c11b52 命中白名单冻结单条目;G0-e 唯一入口门禁 fresh 过
  (transcript :5-17,全部先于 boot_sent 置位);G0-f BOUND+G8 当日函+
  boot_consumed 零消费三查过(批二落库态实读)。
  G0-FRESH-PASS 结构化记录 :136(at=2026-12-14T18:02:25Z,plan_sha256 两遍构造)。
- 授权:12-15 日窗口函 aaf3ca42/6688 B+核验方确认件 c2edbd2f/6968 B(附录 A
  C1-C5)+用户 standing approval(2026-12-10 09:47 永久批准,RAM-only
  fastboot boot 范围)+2026-12-15 00:48 问框授权(wording normalized)。

## boot(恰一次,exp42_boot.py 968d5345,exit 0)

- 锁:O_CREAT|O_EXCL 创建 .device.lock,started=2026-12-14T18:08:24Z,pid=10784。
- pre-boot 设备页 69632 B sha256 55c11b52d0854e505270d9b7519629b36c5e8a08ced82726b7c931b5f1ede218,
  命中白名单冻结单条目(exp41 候选页),接受(transcript :16-17)。
- download OKAY elapsed_s=1.8;boot_sent 于 download OKAY 后、boot 命令发出前置位;
  boot OKAY elapsed_s=0.1 wall=2026-12-14T18:08:26Z(2026-12-15 02:08:26 CST)。
- 27s watchdog 窗口内无 re-enumeration(transcript :21)。
- 30.09s dra writeback landed:device_run_allowed=false,boot_consumed
  run_id=Y35A-EXP-20261214-42 result=OKAY(transcript :22;原子回写,
  authorization 日窗口记录保留;writeback-failure.txt 未产生,主线 02:09:23 实查)。
- usb-watch(240s)实测:2.1s removed 18d1:d00d,35.8s 同 VID:PID added
  (设备回 fastboot,无 XNU 再枚举),与 exp30/31/40/41(35.8/36.0/35.9/35.8s)同型。

## capture(独立进程,exp42_capture.py bc093772,exit 0)

- 准入三闸主线 02:09:23 fresh 判等:dra=false+boot_consumed.lock_started
  ==lock.started(18:08:24Z)+ledger==lock_text+"ended=PENDING\n"。
- attempt 1 panic OKAY staged+upload OKAY size=69632。
- 候选页 sha256 9a7ce7a3c68a360fa1f125718801094d7bf10bcd2a408e0aa480fed32b91fd93,
  prefix 7566d8da7f2f9c03 判等,header KNUF-paniclog(panic 页),69632 B。
  候选页与 baseline 页 sha 不同(新候选页,新鲜性合同满足)。
- finally 代际判等删锁;ended 账落 device-lock.txt(started=2026-12-14T18:08:24Z/
  ended=2026-12-14T18:09:29Z/pid=10784)。
- boot_consumed.wall=2026-12-14T18:08:54Z 系回写时点记录,与 boot wall
  18:08:26Z 两键语义不同(五修正令 67.180 键形),如实分录不改写。

## 解码与判读(G10)

- 命令:python3 -I scripts/y35a/decode_y35a_page.py <baseline页> <candidate页>
  --expect-kernel-prefix 7566d8da7f2f9c03(不带 --reserved-slots,缺省唯一入口)。
- exp42-decode.txt sha256 4df4447099fcee14c05b837b9138b20b10016864cf06719ac80d8e108239fd3a
  (17336 B),DECODE_RC=3。
- 机器判读:INCONCLUSIVE-INSTRUMENT(M0-2 panic 页+M0-7 0xCC=1 而 0xCB=7
  阶梯一致性矛盾两条 failure),历史判读不改写。
- 关键槽(全部自 exp42-decode.txt 实读):0xC5=4(S1 注册段全过)/
  0xC6=8(vfs_mountroot 成功返回里程碑)/0xC7=22(S3 等待 21 次,+1 偏置)/
  0xC8=0xfffffff05e8fb111(bit0=1 末次等待已醒)/0xCA=0x900000009
  (sub=9 done=9 零停滞)/0xCB=7(hfs_mountfs 七阶段全过)/0xCC=1
  (成功尾梯停 1,flush 未执行)/0xCD=2(vnode_label post,err=0)/
  0xCE=0x8000000000000009(RET|9,walk 九成员全访问全返回)/
  0xCF=0xfffffff0077980c8/0xD0=5/0xD1=0xfffffff000c68910/
  0x66=0x66/0x67=0x67(vfs_mount_ok 真)/0x68=0(vfs_err 零)/0xC0=0(canary)。
- 时基:rtclock_intr=35818,elapsed_ticks=19200188 对 wait_span 0.999998s
  判等(19.2MHz 口径自洽),effective_rate_hz=35817.6,irq_storm=True
  (仪器如实报告;exp41 页 1409.5Hz 系其挂死早期场景,不可直接类比)。
- panic 现场(KNUF paniclog 原文,decode :171-213):
  Kernel data abort,pc=0xfffffff00751d188,far=0x0000000000000040,
  esr=0x96000005(level1 translation fault,NULL+0x40 字段读),
  x0=x19=0xfffffff000cc1bf0,kernel_task pid 0,30 threads,
  OS version: Not set yet(launchd 前),
  Darwin Kernel Version 18.7.0 Mon Dec 14 00:40:29 UTC 2026,
  Kernel UUID 1995981C-056A-3B6E-A366-34D4AA848BD6,backtrace 14 帧。

## 证据件(本批入库)

- RESULT.md(本件)/ADJUDICATION.md/exp42-decode.txt/
  exp42-run-transcript.txt/exp42-capture-transcript.txt/device-lock.txt/
  usb-watch.log/usb-watch-stderr.log(.gitignore 点名白名单)/
  captures 三件(baseline-page.bin 与 pre-boot-page-check.bin 均 55c11b52
  判等,candidate-page.bin 9a7ce7a3);SHA256SUMS 全量在目录内。
  历史 exp29/30/30b/31/40/41 页与解码输出不可变。