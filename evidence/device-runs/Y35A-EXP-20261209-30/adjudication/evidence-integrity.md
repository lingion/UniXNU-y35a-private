# Y35A-EXP-20261209-30 上机证据完整性核验报告

核验者:独立只读执行体,未参与本实验计划、镜像、脚本或捕获产出。
核验时间:2026-12-10 10:11 至 10:17(UTC+8)。
方法:全部结论来自本轮实测命令输出;python 一律以 -I 运行;git 一律 git -C;
唯一写入为本报告文件。未操作设备,未构建,未修改任何既有文件,
未进入 Y35A-EXP-20261210-31 目录。本报告只裁决证据链完整性与契约合规,
不裁决科学假设。

证据目录 EV = /Users/lingion_k/unixnu-ci-package-worktree/evidence/device-runs/Y35A-EXP-20261209-30

## 第 1 项 SHA256SUMS 哈希闭包 — PASS

命令:python3 -I 内联脚本,逐行解析 EV/SHA256SUMS,对每条相对路径实物
读字节并 hashlib.sha256 判等。
输出摘要:entries=13,13 条全部 MATCH,零 MISMATCH,零 MISSING。
覆盖 captures 三个 bin、两份 transcript、decode、usb-watch 两日志、
device-lock.txt、RESULT.md、exp30-binding.json、boot/capture 两脚本。
usb-watch-stderr.log 实测哈希 e3b0c44298fc1c14...(空文件标准哈希),
与 0 字节实物一致。

## 第 2 项 RESULT.md 事实与原始输出逐条对照 — PASS

方法:Read 全文 RESULT.md、exp30-run-transcript.txt、
exp30-capture-transcript.txt、exp30-decode.txt、device-lock.txt、
usb-watch.log,逐条人工 diff;数值另以 python3 -I 从页面实物重算。

- boot wall=2026-12-10T02:02:33Z:transcript 第 20 行
  「4.40s boot -> OKAY ... wall=2026-12-10T02:02:33Z」原文判等。一致。
- G0 六项:transcript 第 6 至 11 行 product=lk2nd-msm8916、version=0.5、
  unlocked=yes、secure=no、max-download-size=0x10000000、serialno=efff9d92,
  与 RESULT 所写六值逐项判等。一致。
- baseline 判等:transcript 第 16 至 17 行 pre-boot 页
  sha256=ba90a52316fa...、baseline accepted;RESULT 同值。一致。
- download 1.8s:transcript 第 19 行「download -> OKAY ... elapsed_s=1.8」。
  一致。
- capture attempt 1 size=69632:capture transcript 第 1 至 2 行
  attempt 1 panic OKAY staged、attempt 1 upload OKAY size=69632。一致。
- 候选页 sha 0fdeb572f2300b48...:capture transcript 第 3 行、decode
  identity 第 3 行、实物哈希三方判等。一致。
- decode rc=3 缺 0x61/0x63:本轮以同一解码器、同一参数只读重跑
  (见第 6 项),实测 rc=3,新输出与 EV/exp30-decode.txt 逐字节相同;
  decode 末两行「missing slots: 0x61, 0x63」「status: INCONCLUSIVE
  (exp-30 instrumentation slots missing)」与 RESULT 引文判等。一致。
- rate=49965.9:decode 第 150 行 effective_rate_hz=49965.9;本轮从页面
  0x86/0x88/0x8E 重算 50016/(19219233/19200000)=49965.9,irq_storm=True,
  elapsed=1.001002s,快照差 50006-39195=10811,均与 RESULT 一致。
- 锁 ended=2026-12-10T02:03:31Z:device-lock.txt 第 5 行原文判等;
  started=2026-12-10T02:02:30Z 与 RESULT 一致。
- 附带核对:RESULT 所写 boot3.img 尺寸/哈希、kernel.macho 尺寸/哈希、
  binding 哈希、CI 三 run 号与 pin head,均与 binding 字段及 run plan
  判等(实物核验见第 4 项)。

RESULT 与原始输出不一致处:未发现。
NOTE(不影响判定):RESULT 所记「首跑未遂一次,cwd 漂移 Errno 2,脚本
零执行」在留存证据中既无正面记录也无反证;boot 脚本在创建 transcript
之前即做绑定校验,零执行不留痕属脚本结构使然。现存 transcript 仅一条
boot 命令、锁时间戳单一,与「未遂不构成第二次 boot」的说法自洽。

## 第 3 项 契约合规(Device operations 与 Forbidden)— PASS

依据:evidence/run-plans/Y35A-EXP-20261209-30-run-plan.md 第 283 至 314 行。
方法:python3 -I 正则扫描两份 transcript,枚举全部实际发出并收到响应的
命令,统计 boot 命令行数,检索 flash/erase/GPT/RPMB/eFuse/relock/adb/
readq/writeq/reboot 痕迹。

- boot transcript 实际命令序列:getvar 六项、oem y35a layout、oem help、
  oem y35a panic(baseline 预检)、get_staged、download、boot。
  boot 命令行数实测为 1;capture transcript 中 boot 命令行数为 0。
  无第二次 boot,无 boot 重试。
- flash、erase、readq、writeq、reboot 等词仅出现在「oem help -> OKAY」
  返回的可用命令清单里(设备回显能力列表),不是发出的命令;无任何
  oem debug readq 调用,更无地址大于等于 0xa0000000 的读。GPT/RPMB/
  eFuse/relock/adb 零命中。
- capture 恰一次 attempt(协议允许最多 3 次,第 1 次即 69632 B 成功),
  随后「lock removed」;实测工作树 .device.lock 与外置卷 ALT_LOCK 均
  不存在,与 finally 删锁语义一致。
- usb-watch 自洽性:usb_watch.py(只读源码)每 0.25s 轮询、仅在 VID:PID
  集合变化时写日志。实测序列:0.1s 初始快照含 (6353,53261) 即
  0x18d1:0xd00d;1.9s 该对消失(removed);35.8s 同一 VID:PID 重新出现
  (added);此后 240s 窗口内再无事件。boot 命令在 boot 脚本 4.40s 发出,
  usb_watch 于 2.52s 启动,故 removed 绝对时刻约 31.8s,即 boot 后约
  27.4s 设备掉线,落在 27s watchdog 刚满之后,与 transcript
  「watchdog 27s reached without re-enumeration」(31.70s)不矛盾;
  added 绝对时刻约 35.8+2.5=38.3s,即 boot 后约 33.9s 回到 fastboot,
  早于 capture 进程开设备,与「boot 后设备回到 fastboot」自洽。
  capture 在 usb-watch 约 61s 时开设备且无新枚举事件,说明设备自 38.3s
  起持续在位,无矛盾。
- INCONCLUSIVE 后果:run plan 规定 exit 3 不得重试 boot、立即
  device_run_allowed=false、进入 ADJUDICATION。实测无重试;STATE.md
  现值 false(见第 7 项);本 adjudication 目录即裁决落点。已履行。

## 第 4 项 binding 判等 — PASS

命令:python3 -I 读 EV/exp30-binding.json 字节算 sha256,解析字段,
与 transcript 正则提取值及外置卷实物三方对照。

- 文件 sha256 实测 b6a0ca66bc02854d593523d44af62bcc950e9aea7ec271cef13946e744f69d93,
  与题面给定值判等。
- kernel_prefix=eb1c6a3fe29ec73c:与 binding kernel_sha 前 16 hex、
  boot transcript「verified in boot3.img@0xa68」、capture transcript
  候选页 prefix、候选页 0x10008..0x10010 实读五方判等。
- baseline_allowed 单条目 ba90a52316fa...:与 transcript pre-boot 页
  实测哈希、captures/baseline-page.bin 实物哈希判等。
- boot3.img:binding 所记路径/尺寸 56139776/sha 5d6f7b7e3aba... 与
  transcript 判等;本轮另对外置卷实物
  /Volumes/Mobile/UniXNU-build/artifacts/48355389425/ramboot-unpacked/boot3.img
  直接读字节重算:尺寸、sha 判等,Y35AXNU1 实测偏移 0xa68,+8..16 内嵌
  prefix 实读 eb1c6a3fe29ec73c。kernel.macho 实物 12903848 B、
  sha eb1c6a3fe29ec73c94ba... 判等 binding。
- bound=true,experiment_id=Y35A-EXP-20261209-30。
- 附加闭包抽验:四补丁中三枚(gic-v1、0004、order-35)与 LINKED-GATE
  三件、PROBE-GATE 两文件共 8 项工作树实物哈希,均与 run plan 引脚判等。

## 第 5 项 候选页身份 — PASS

命令:python3 -I 按 scripts/y35a/decode_y35a_page.py 同一口径只读解析
EV/captures/candidate-page.bin。

- 尺寸 69632;0x100 魔 Y35ACIN2、0xF000 魔 Y35ATL06、0x10000 魔 Y35AXNU2
  全部实读判等;KNUF 判 False,panic 判 False,header 判 Y35ACIN2-clean。
- +0x10008..0x10010 实读 eb1c6a3fe29ec73c。
- 与 decode.txt identity 第 3 行(size/sha/prefix/header/panic 五字段)
  逐项判等。
- baseline-page.bin 与 pre-boot-page-check.bin 逐字节比较结果 True,
  两者 sha256 均为 ba90a52316fa3131a98f9ff30e332b032d299668e7d9105e2f9e2b3c3a87c38c;
  与 exp-29 源页(evidence/device-runs/Y35A-EXP-20261208-29/captures/
  candidate-page.bin)亦逐字节相同,证明 boot 前设备页与已裁决 exp-29
  页完全一致、期间无外来 boot。

## 第 6 项 仪器槽复核 — PASS

命令:python3 -I struct.unpack_from("<Q", page, 0xF000+8*slot),与解码器
slot_value 完全同口径,直接从 candidate-page.bin 读原始值。

- 0x61=0、0x63=0,确为未写入(缺失)。
- 0x62=50016、0x64=1、0x69=39195、0x6A=50006、0x6B=72618586(0x454125a),
  五槽与 decode.txt 对应行逐项判等。
- 保留槽 0x83/0x84/0x85/0x87/0xBC/0xBD/0xBE/0xBF 实读全零。
- 辅助槽抽验 0x86=50016、0x90=50017、0x91=1023、0x92=50016、0xAB=50017、
  0x66=102、0x6E=110、0x6F=111、0xBA=1、0x68=0xef000013,与 decode 判等。
- 解码器只读重跑:python3 -I scripts/y35a/decode_y35a_page.py
  <exp-29 页> <exp-30 候选页> --expect-kernel-prefix eb1c6a3fe29ec73c,
  子进程实测 rc=3,stdout+stderr 与留存 exp30-decode.txt 逐字节相同。
  留存的解码输出可由实物完全复现。

## 第 7 项 git 状态与 STATE.md — NOTE(与题面预期不同,非缺陷)

命令:git -C /Users/lingion_k/unixnu-ci-package-worktree status --short、
git ls-files、git log --format='%h %ad %s' --date=iso-strict。

- 实测:exp-30 证据文件不是 untracked。14 个文件已全部被 git 跟踪且
  工作树干净:脚本与 binding 由 74c0a03(2026-12-09T23:55:33+08:00)与
  b3a1abf(2026-12-10T03:13:24+08:00)先行入库,其余 11 个上机产物
  (RESULT、SHA256SUMS、三 bin、两 transcript、decode、两 usb 日志、
  device-lock)由 d7f64ee(2026-12-10T10:14:14+08:00,恰在本核验开始
  之后)提交。题面「应全部 untracked/待提交」的预期与现状不符,
  属产出会话在核验期间完成了本地提交;文件内容与 SHA256SUMS 判等
  (第 1 项),提交本身不损害证据链,故记 NOTE 不记 FAIL。
- git status --short 全量仅 3 行:STATE.md 修改未提交、
  Y35A-EXP-20261210-31/ untracked(另一协作会话,未读未动)、
  linked-gate-candidate.disasm untracked(run plan 明言 93 MB 生成物
  不入库,属预期)。
- STATE.md 实读:第 3 行「device_run_allowed=false」,更新时间
  2026-12-10T10:04:00+08:00,与 RESULT 所写写回时刻一致。git diff 显示
  该 false 写回发生在未提交的工作树改动中(旧版本为 09:50 的 exp-29
  状态),即写回已落盘、尚未提交。只读,未改。

## 第 8 项 时间线自洽 — PASS

对齐锚:锁 started=02:02:30Z 写于 boot 脚本相对 1.71s,故脚本零点约
02:02:28.3Z(整秒截断,容差 1s 以内)。

- download 完成 4.36s 约 02:02:32.7Z,boot 响应 4.40s 约 02:02:32.7 至
  33.7Z,wall 整秒记 02:02:33Z,截断口径下无矛盾。
- watchdog 27s 自 boot 发起时刻起算,31.70s 结束,约 02:03:00Z;
  usb-watch removed 绝对约 31.8s(相对 usb 零点 2.5s),恰在 watchdog
  刚满后掉线,与「窗口内无 re-enumeration」原文一致。
- usb-watch added 绝对约 38.3s 约 02:03:06.6Z,设备回 fastboot;
  capture 为独立进程,锁 ended=02:03:31Z 即 capture finally 时刻,
  距设备回归约 24s,涵盖人工或调度启动新进程加 0.63s 捕获,量级合理。
  capture transcript 自身零点无绝对钟记录,该 24s 无法进一步逐秒复核,
  属留存粒度限制,非矛盾。
- 锁 started(02:02:30Z)早于 boot wall(02:02:33Z)3s,与脚本先建锁
  后 boot 的顺序一致;ended(02:03:31Z)晚于全部 usb 事件,顺序正确。
- 各文件 mtime(10:02 至 10:09 本地,即 02:02 至 02:09Z)与上述钟点
  相容。未发现任何时间矛盾。

## FAIL 清单

无。八项核验零 FAIL。

## NOTE 汇总

1. 第 7 项:exp-30 证据已由产出会话于 10:14:14 本地提交(d7f64ee),
   非题面预期的 untracked;STATE.md 的 false 写回已落盘未提交。
2. 第 2 项:RESULT 所记首跑未遂(Errno 2 零执行)无留存正面证据,
   亦无反证,与单 boot 记录自洽。
3. 第 3 项:capture transcript 无「device opened」行,系脚本对开设备
   成功只写 stdout 不写 transcript 的既有实现(exp-29 同款),非异常。

## 摘要

1. SHA256SUMS 13 条逐一与实物判等,全部一致。
2. RESULT.md 全部关键事实与 transcript、decode、锁文件原文判等,未发现不一致。
3. 恰一次 boot、一次 capture attempt;Forbidden 清单动作零发生,命中词均为 oem help 能力回显。
4. binding 哈希判等给定值;kernel prefix、baseline 白名单、boot3.img 与外置卷实物五方判等。
5. 候选页 Y35ACIN2-clean、panic False、prefix eb1c6a3fe29ec73c;baseline 与 pre-boot 页逐字节相同且判等 exp-29 已裁决页。
6. 0x61/0x63 实读为零,其余五槽与 decode 判等,保留槽全零;解码器只读重跑 rc=3 且输出与留存逐字节相同。
7. 证据文件已被产出会话提交入库(非预期 untracked,记 NOTE);STATE.md 实读 device_run_allowed=false。
8. 锁、transcript、usb-watch、boot wall 四方时间线在整秒截断与轮询粒度内自洽,无矛盾。
9. 总结论:证据链完整、契约合规,零 FAIL;可交科学裁决。