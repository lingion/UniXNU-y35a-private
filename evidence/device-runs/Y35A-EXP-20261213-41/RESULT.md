# Y35A-EXP-20261213-41 上机结果(事实层)

记录时间:2026-12-14T04:40:00+08:00。本文件只记录真实执行与真实输出。
根因分析与后续候选设计另行入账(ADJUDICATION.md,本批同落)。

## 身份与输入锚

- run:Y35A-EXP-20261213-41(exp41 首次真实 boot,RAM-only,零持久写;
  2026-12-14 日窗口第 1 次 boot,当日候选队列上限 100 已用 1)。
- head:b8479d0(执行时点本地 HEAD;G8 注册批 d6d6959+第五契约修复批 ddc3d43
  三 workflow 全绿收讫后执行)。
- 执行根:/Users/lingion_k/unixnu-ci-package-worktree(主 worktree 直接执行;
  boot exp41_boot.py 93b8b114/capture exp41_capture.py 9a21c265 与 binding
  entry_scripts sha 判等,双入口字节零改动)。
- boot3.img:/Volumes/Mobile/UniXNU-build/artifacts/49089541462/ramboot-unpacked/boot3.img
  56670208 B sha256 06a6bf9fcbd98e6b27be873a4b725833d42229830413fcb7282d5add77538b83;
  kernel.macho 13434992 B sha256 468a4f48f01ea4e22e2c87dbf33fea20661640fd6b167b6c7c3d2b151b954d36,
  prefix 468a4f48f01ea4e2 在 boot3.img@0xa68 实测判等(run-transcript :2)。
- G0 fresh(2026-12-14 03:56-03:58 CST RUN 时点执行,非预填):
  G0-a 包内 SHA256SUMS 29/29 OK;G0-b 三 sha+内嵌 prefix 判等;
  G0-c getvar 六项 OKAY(product=lk2nd-msm8916/version=0.5/unlocked=yes/
  secure=no/serialno=efff9d92/max-download-size=0x10000000>=56670208);
  G0-d 现留页 76649042 命中白名单单条目;G0-e 唯一入口门禁 fresh 过;
  G0-f BOUND+G8 当日函+boot_consumed 零消费三查过。
- 授权:12-14 日窗口函 a0a64825/5334 B+核验方确认件 0fc1fdaf/4247 B(附录 A)
  +用户 standing approval(2026-12-10 09:47 永久批准,RAM-only fastboot boot 范围)。

## boot(恰一次,exp41_boot.py 93b8b114,exit 0)

- 锁:O_CREAT|O_EXCL 创建 .device.lock,started=2026-12-13T19:58:12Z,pid=2232。
- pre-boot 设备页 69632 B sha256 76649042c6a32a36540f1ec28e24bef4c8a483ee6ffa89a8e8670550ed56453c,
  命中白名单冻结单条目(exp40 候选页),接受(transcript :16-17)。
- download OKAY elapsed_s=1.8;boot_sent 于 download OKAY 后、boot 命令发出前置位;
  boot OKAY elapsed_s=0.0 wall=2026-12-13T19:58:14Z(2026-12-14 03:58:14 CST)。
- 27s watchdog 窗口内无 re-enumeration(transcript :21)。
- 30.07s dra writeback landed:device_run_allowed=false,boot_consumed
  run_id=Y35A-EXP-20261213-41 result=OKAY(transcript :22;原子回写,
  authorization 日窗口记录保留)。
- usb-watch(240s)实测:2.1s removed 18d1:d00d,35.8s 同 VID:PID added
  (设备回 fastboot,无 XNU 再枚举),与 exp30/31/40(35.8/36.0/35.9s)同型。

## capture(独立进程,exp41_capture.py 9a21c265,exit 0)

- attempt 1 panic OKAY staged+upload OKAY size=69632。
- 候选页 sha256 55c11b52d0854e505270d9b7519629b36c5e8a08ced82726b7c931b5f1ede218,
  prefix 468a4f48f01ea4e2 判等,header Y35ACIN2-clean,69632 B(身份四验全过)。
- finally 代际判等删锁;ended 账落 device-lock.txt(started=2026-12-13T19:58:12Z/
  ended=2026-12-13T19:59:38Z/pid=2232)。
- boot_consumed.wall=2026-12-13T19:58:42Z 系回写时点记录,与 boot wall
  19:58:14Z 两键语义不同(五修正令 67.180 键形),如实分录不改写。

## 解码与判读(G10)

- 命令:python3 -I scripts/y35a/decode_y35a_page.py <exp40页> <exp41页>
  --expect-kernel-prefix 468a4f48f01ea4e2(不带 --reserved-slots,缺省唯一入口)。
- exp41-decode.txt sha256 b8217172a89abe1c190c9478142ef6b675c9da001334293bdb268fb864b775f1
  (11383 B),DECODE_RC=3。
- 关键槽:0xC5=3(exp40 S1 游标,停在 hfs_sysctl_register 调用内)/
  0xCE=9/0xCF=0xfffffff0077980c8/0xD0=3/0xD1=0xfffffff0077980c8/
  0xC0=0/panic=False/irq_storm=False/时基 27.275s 正常(effective_rate_hz=1409.5)/
  setconf_ret=0x66/md0_resolved=0x6f/vfs_mount_ok=0/load_init=0。
- 判读:M0-exp41 完备性检查 0xCE=0x9 越出预注册合法值集
  {0..8}∪{0x8000000000000000|k,k∈1..8},defect-branch=INCONCLUSIVE-INSTRUMENT,
  status=INCONCLUSIVE(M0 failure=no second boot shot)。
- 历史判读保持 INCONCLUSIVE-INSTRUMENT 不改写(预注册纪律:BOUND 后禁现场改判据)。
  值集缺陷根因与修正值集下的形态归属见 ADJUDICATION.md(本批同落)。
- 本候选恰一次合同已消费,禁同候选重试;新候选+新计划+全门禁+G0 才可重开。

## 收口

- boot 收口立即 device_run_allowed=false 回写(脚本原子回写已落,本批 binding
  notes.postboot_writeback+run_plan_status POSTBOOT 互锁+STATE.md 头部更新同笔);
  authorization 日窗口记录保留。
- 证据:exp41-run-transcript.txt/exp41-capture-transcript.txt/usb-watch.log/
  usb-watch-stderr.log/device-lock.txt/captures 三件(baseline-page.bin/
  pre-boot-page-check.bin 均 76649042 判等,candidate-page.bin 55c11b52)/
  exp41-decode.txt/RESULT.md/ADJUDICATION.md;SHA256SUMS 全量在目录内。
  历史 exp29/30/30b/31/40 页与解码输出不可变。