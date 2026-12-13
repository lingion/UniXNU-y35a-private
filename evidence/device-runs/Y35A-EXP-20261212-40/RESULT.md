# Y35A-EXP-20261212-40 上机结果(事实层)

记录时间:2026-12-13T13:24:00+08:00。本文件只记录真实执行与真实输出。
根因分析与后续候选设计另行入账(ADJUDICATION+LEARN 后才设计下一枚)。

## 身份与输入锚

- run:Y35A-EXP-20261212-40(exp40 首次真实 boot,RAM-only,零持久写)。
- head:93a376e(baseline 仪器勘误批);G8 注册批 872de21(12:54 CST)。
- 执行根:/tmp/g8exec(93a376e 逐字节克隆,入口字节 sha 判等后根 redirect 执行;
  主 worktree 有未提交改动禁写,redirect 不改入口字节,boot 10e7799c/34681 B+
  capture 620c88c9/22441 B 与 binding entry_scripts 判等)。
- boot3.img:/Volumes/Mobile/UniXNU-build/artifacts/48968635211/ramboot-unpacked/boot3.img
  56670208 B sha256 2ed8d2f0d85ad6329b1c023ac06e8fd3b3ffa25fed62c79159a2c6b85aef4001;
  kernel.macho 13434992 B sha256 6e4dc340cd2e8f48…,prefix 6e4dc340cd2e8f48
  在 boot3.img@0xa68 实测判等(transcript)。
- G0-a..d 物料门禁 16/16 fresh MATCH(12:36+12:53 两轮实测)。

## 首跑拒跑与仪器勘误(恰一次合同未消费)

- 13:06 首跑 pre-boot guard 拒跑:设备页 7a2184ea != 单条目基线 526471c4;
  boot_sent 未置位,锁按 aborted=pre-boot 清理(勘误 2026-12-13 14:09 CST:拒跑账本实在 exp40-run-transcript.txt(g8exec-boot-run.out 归档件)与 g8exec-boot-run2.out,仓库内 device-lock.txt 仅 run/started/host/pid/ended 五行,无 aborted 段(补限定 2026-12-13 14:15 CST:「五行无 aborted」仅对仓库内成功代际那份成立;1306 拒跑代际账本在归档 round-exp40-preboot-abort-20261213-1306/device-lock.txt,131 B/6 行,第 6 行即 aborted=pre-boot,代际 05:06:39Z→05:06:40Z/pid 40115,与同目录 transcript「aborted before boot; lock removed」互证);历史原文:账本在 device-lock.txt 首段)。
- 取证:双次只读 staging 探针页一致且与冻结 exp30B 候选页逐字节判等;
  本设备线最后一次真实 boot=exp30B(2026-12-12 16:45 CST,LOG 8206),
  exp31 系 2026-12-10 更早线,其页从未在本设备落驻。判定=基线登记错误,非外来启动。
- 勘误批 93a376e:baseline_allowed 双冻结条目(exp31 526471c4+exp30B 7a2184ea),
  guard 改白名单成员判定,白名单外仍拒跑;域绿 223P+244sub。

## boot(重开首跑,exp40_boot.py 10e7799c,exit 0)

- G0-e 六项全 OK:product=lk2nd-msm8916、version=0.5、unlocked=yes、secure=no、
  serialno=efff9d92、max-download-size=0x10000000(>=56670208)。
- oem y35a layout:ramdisk=0x85700000 tags=0x85800000。
- pre-boot 设备页 69632 B sha256 7a2184ea…,命中白名单冻结条目,接受。
- download OKAY elapsed_s=1.8;boot OKAY wall=2026-12-13T05:20:26Z(13:20:26 CST)。
- 27s watchdog 窗口内无 re-enumeration;usb-watch(240s)实测:2.1s removed,
  35.9s 同 VID:PID added(设备回 fastboot),与 exp30/31(35.8/36.0s)同型。
- 锁:O_CREAT|O_EXCL 创建,boot 后保留交 capture;usb_watch 240s 启动。

## capture(独立进程,exp40_capture.py 620c88c9,exit 0)

- attempt 1 panic OKAY staged+upload OKAY size=69632。
- 候选页 sha256 76649042c6a32a36540f1ec28e24bef4c8a483ee6ffa89a8e8670550ed56453c,prefix 6e4dc340cd2e8f48 判等,header Y35ACIN2-clean。
- finally 代际判等删锁;ended 账落(started=05:20:23Z/ended=05:21:05Z/pid=56202)。

## 解码与判读(G10)

- 命令:python3 -I scripts/y35a/decode_y35a_page.py <exp31页> <exp40页>
  --expect-kernel-prefix 6e4dc340cd2e8f48(不带 --reserved-slots,缺省唯一入口)。
- exp40-decode.txt sha256 54a555d70e747248e3297326b74a3230ab27e9e9e8e1c4bb41016527f1931605,rc=0。
- 身份四验:sha 对 binding/prefix 判等/header Y35ACIN2/69632 B 全过。
- 独立 struct 重算(MARKER_BASE=0xF000)19 关键槽全判等:
  0xC5=3/0xC6=0/0xC7=0/0xC8=0/0xCA=0/0xCB=0/0xCC=0/0xCD=0/0xC0=0/
  0x67=0/0x68=0/0x86=38299/0x62=38299/0x69=35670/0x6A=35771/
  0x8E/0xBE/0xBF/0xC1 时基四槽判等。
- M0 全过(合法值集/保留槽 0xC0==0/panic=False/irq_storm=False)。
- 判读:m0-m6-criteria M1 行「0xC5∈{1,2,3} 且 0xC6==0」命中,
  branch=M1-REGISTER-HANG,挂在 y35a_hfs_register 游标 3 对应调用内
  (3=hfs_sysctl_register)。
- 预注册下一步:只对命中的那个函数(hfs_sysctl_register)加细粒度游标,
  或离线审其分配/锁路径。禁同候选重试;新候选+新计划才可重开。
- timer rate:effective_rate_hz=1404.2 irq_storm=False(rate_window 口径)。

## 收口

- boot 收口立即 device_run_allowed=false 回写(binding+STATE.md,本批同笔);
  authorization 日窗口记录保留。恰一次合同本候选已消费。
- 证据:exp40-run-transcript.txt/exp40-capture-transcript.txt/usb-watch.log/
  usb-watch-stderr.log/device-lock.txt/captures 四件/exp40-decode.txt;
  SHA256SUMS 全量在目录内。历史 exp29/30/30b/31 页与解码输出不可变。
