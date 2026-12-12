# Y35A-EXP-20261210-30B 首跑上机结果（事实层）

记录时间：2026-12-12T16:53:00+08:00。本文件只记录真实执行与真实输出。
裁决层（ADJUDICATION+LEARN）待编排独立对比后另行入账，本文件不预写
裁决结论；解码器自带 adjudication 输出原样收录于 exp30b-decode.txt。

## 身份与输入锚

- run：Y35A-EXP-20261210-30B（第三十二次上机，RAM-only，零持久写）。
- 首跑执行时工作树 HEAD：`14ab5e4de8c1a598ff91368c76792dd4ef446410`
  （BOUND 翻转批三笔 e9fbdd0/2c87d6a/14ab5e4 已推 origin，PUSH_EQUAL）。
- 候选构建：native run `48529967159`、package run `48834203118`，
  head 均 `29b5737073866b1f39e900a9b95046b3dff30ab5`。
- boot3.img：`/Volumes/Mobile/UniXNU-build/artifacts/48834203118/ramboot-unpacked/boot3.img`
  56,139,776 B，sha256
  `c6c3a7a8f3358c2ec1211ca62561ebb09a7f8082848f72977266f6a0693d2ffa`。
- kernel.macho：12,903,840 B，sha256
  `9d63edf8680cdc464641cdd0e2b1cccbe77a66781aa9e5dd15700db53b546b5f`，
  prefix `9d63edf8680cdc46` 在 boot3.img@0xa68 实测判等（transcript 第 2 行）。
- binding：`exp30b-binding.json` sha256
  `2d65dbed65044f9efad3f27b31f33301e9d36ecbf851714def79603ccc051544`
  （28223 B），bound=true、bound_blockers=[]。
- run plan：`evidence/run-plans/Y35A-EXP-20261210-30B-run-plan.md` sha256
  `edaf042ea9d237bb1612bc2d0d6fe89130c52bee8dbd802cbf8c94eca0b28555`
  （92670 B，BOUND，Rulings 18，G0-a/b/c 显式行）。
- entry 两引脚实测 MATCH：boot `exp30b_boot.py` sha256
  `36579e88d73ac73bc7d3ceb3454c564377ba33ca6d2ea3f5c4109a3a28df4e87`、
  capture `exp30b_capture.py` sha256
  `fcd53c075cd0a7277cd756912198250c2f67862e49bffec8184ceaff98ab1f11`。
- 解码器：`scripts/y35a/decode_y35a_page.py` sha256
  `e0a701045c21ee29684893a5635870c3b7e111c4409c9fc8ec4daf9101353ec2`
  （与 binding decoder_sha256 判等）。
- baseline 复用 exp-31 候选页
  `526471c47decd36e2a81750f10d0b5c8f64083411e800273580afdb33c98fcbf`；
  pre-boot 设备页回读 69632 B 与之判等，accepted（设备自 exp-31 后无外来启动）。
- 授权：standing operator approval（2026-12-10 09:47 CST 登记），
  RAM-only fastboot boot，恰一次合同；授权原文不入库（uploads 禁引文规则）。

## boot（exp30b_boot.py，rc=0）

- G0 六项全 OK：product=lk2nd-msm8916、version=0.5、unlocked=yes、
  secure=no、serialno=efff9d92、max-download-size=0x10000000。
- oem y35a layout：ramdisk=0x85700000 tags=0x85800000。
- download OKAY elapsed_s=1.8；boot OKAY wall=2026-12-12T08:44:59Z。
- boot 脚本 27s watchdog 窗口内无 re-enumeration，boot 步骤结束。
- usb-watch（240s 窗口）实测：1.8s fastboot 设备（0x18d1:0xd00d）removed；
  35.8s 同一 VID:PID added（设备回到 fastboot）。全文见 usb-watch.log。
  watchdog（27s）先到期、设备 35.8s 才回 fastboot，与 exp-30（35.8s 回）、
  exp-31（36.0s 回）同型；capture 独立进程在回枚举后即连上。
- 锁：.device.lock O_EXCL 创建于 boot，device-lock.txt 记录
  started=2026-12-12T08:44:56Z ended=2026-12-12T08:45:41Z（pid=68725）。

## capture（exp30b_capture.py，独立进程，rc=0）

- attempt 1 即成功：panic 命令 OKAY staged，upload OKAY size=69632。
- 候选页 sha256
  `7a2184ea3a11556d8c6b953a43b0cef31bac3df38d8de5f276fd60929e49ca8f`，
  prefix `9d63edf8680cdc46` 判等内核。
- .device.lock 由 capture finally 代际判等删除，实测双锁 absent。
- 首跑收口立即回写 STATE.md `device_run_allowed=false`（16:46 CST）。

## 解码（统一解码器，rc=0）

命令（run plan Device operations 第 4 步旗标纪律：不带 --reserved-slots，
30b 页代保留集 (0xC0,) 自动生效）：

```
python3 -I scripts/y35a/decode_y35a_page.py \
  --expect-kernel-prefix 9d63edf8680cdc46 \
  evidence/device-runs/Y35A-EXP-20261209-30/captures/candidate-page.bin \
  evidence/device-runs/Y35A-EXP-20261210-30B/captures/candidate-page.bin
```

输出全文见 exp30b-decode.txt（decode rc=0 记录在文件末行）。
两页 header=Y35ACIN2-clean，panic=False；保留检查 0xC0=0，reserved_bad=False。

### 关键数值（baseline=exp-30 页 vs exp-30b 新页；exp-31 列为编排对比锚，
### 引自 exp-31 RESULT.md 已落库实测值）

| 槽位/量 | 语义 | exp-30 | exp-31（锚） | exp-30b |
|---|---|---|---|---|
| 0x86 | rtclock_intr 计数 | 50016 | 41481 | 50014 |
| 0x8E−0x88 | 等待窗时长 | 1.001002 s | 27.263789 s | 1.000000 s |
| rate | 平均中断率（19.2 MHz 时基） | 49965.9 Hz storm | 1521.5 Hz 无 storm | 49963.9 Hz storm=True |
| 0x67/0x68 | vfs_mountroot ok/err | 0 / 0xef000013 | 0 / 0 | 0 / 0xef000013（ENODEV 复现） |
| 0x65/0x66 | setconf entry/returned | — | — | 101 / 102 |
| 0x6C..0x6F | IOFindBSDRoot 至 md0 resolved | — | — | 108..111 全落 |
| 0xBA | SHA256_Init fallback | 1 | 0 | 1 |
| 0x5E | load_init_program | 0 | 0 | 0（未达） |
| 0x4D | protected wait-entry W | — | — | 6 |
| 0x4E/0x4F | 0x69/0x6A 快照窗号 | — | — | 1 / 2（不等） |
| 0x69/0x6A | 第 2/3 秒 rtclock 快照 | 39195/50006 | 38853/38954 | 35847/50005 |
| 0x84/0x85 | DEC 桶 N_LT/N_GE | — | — | 50002 / 99892 |
| 0x6B | deadline_to_decrementer 最近返回 | 72618586 | 191956 | 70217662 |
| 0x62 | EOI path 执行计数 | — | — | 50014 |
| 0xBC/0xBD | RQ/RQn（+1 偏置） | — | — | 50014 / 2 |
| 0xBE/0xBF | rtcPop/CNTP_CVAL 出口 | — | — | 171018133887 / 171018133894 |
| 0xC1 | CNTPCT 出口 | — | — | 170902568301 |
| 0xC3/0xC4 | 末窗基值/首快照基值（+1 偏置） | — | — | 50014 / 4 |

### 解码器自带 adjudication（原样转录，非本文件裁决）

- P=0，RQ=50013，RQn=1，CTL=1，末窗基值=50013，首快照基值=3。
- 窗归属 0x4E=1、0x4F=2、W=6；0x4E!=0x4F，第 2 秒速率辅助行抑制。
- rate_window=35844；rate_storm=35847（含等待前历史，仅标注）。
- 末窗形态标注 0x69-(0xC3-1)=-14166（辅助，禁入判据）。
- 停止点硬件余量 0xBF-0xC1=115565593（CNTPCT 域）；
  域偏移旁证 0x8E-0xC1=-154 ticks。
- 首快照属早窗、末窗速率缺失：C5 任何分支不可评估；C6-LONG-SLEEP；
  C7 跨窗混叠在场（快照属早窗），第 2 秒判读式作废入 LEARN。
- branch/status = INCONCLUSIVE-ATTRIBUTION。

按 run plan 纪律：INCONCLUSIVE 一律不读成 H1 证实；ADJUDICATION+LEARN
完成后才设计 exp-30c。raw 候选页与解码输出交编排按
exp30b-firstboot-compare-plan.md 分支表独立重算定位（W=6 属风暴形分支，
ENODEV 复现需查链差禁双变量归因）。

## 证据清单

- captures/baseline-page.bin（526471c4…，exp-31 页复用）
- captures/pre-boot-page-check.bin（526471c4…，boot 前设备回读）
- captures/candidate-page.bin（7a2184ea…，新页）
- exp30b-run-transcript.txt / exp30b-capture-transcript.txt /
  usb-watch.log / usb-watch-stderr.log（空）/ device-lock.txt（ended 账）
- exp30b-decode.txt（rc=0）/ exp30b-binding.json
- device-lock.txt.lock 为 0 B 锁标记残件（O_EXCL 辅助文件），不入
  SHA256SUMS 与 Git（exp-31 同型未入库），原件随证据双落机械盘留档。
- 全件哈希见 SHA256SUMS（13 项，shasum -a 256 -c 全 OK 后落库）。