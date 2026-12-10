# Y35A-EXP-20261210-31 上机结果（事实层）

记录时间：2026-12-10T10:36:00+08:00。本文件只记录真实执行与真实输出。
缺槽根因分析与解码器修订另行入账（见「解码与缺槽根因」节与同日
`scripts/y35a/decode_y35a_page.py` 修订提交）。

## 身份与输入锚

- run：Y35A-EXP-20261210-31（第三十一次上机，RAM-only，零持久写）。
- head：`0ab783b`；native run `48378178888` success（LINKED-GATE rc=0）、
  package run `48383605424` success。
- boot3.img：`/Volumes/Mobile/UniXNU-build/artifacts/48383605424/ramboot-unpacked/boot3.img`
  56,653,824 B，sha256 `0241c8fe26bf283f95cf11e448810f6bec886d35e2c6f629be59417a0d6e973b`。
- kernel.macho：13,418,608 B，sha256
  `787732273eaf8d99a3becd1163d489f30f3ffbfa966861c66f29cec1db97ad96`，
  prefix `787732273eaf8d99` 在 boot3.img@0xa68 实测判等（transcript 第 2 行）。
- 官方 zip sha256 `b6b00ba1...` 判等 GitHub API digest；解包 108 项，
  SHA256SUMS 29/29 OK（下载核验记录见 binding 与上一轮归因报告）。
- binding：`exp31-binding.json`，bound=true，四元哈希齐备；
  用户永久批准已登记（LOG 09:59 条目），本 run 按该裁决执行。
- baseline 白名单单条目：exp-30 候选页
  `0fdeb572f2300b4848f3b8beb817814815673c30a0a11891a1dbf6070096bfab`。
- 相对 exp-30 的链上变量：order 36 minicrypto、order 37 HFS root
  （exp-31 打包控制变量归因报告
  `evidence/gates/2026-12-09T2000Z-exp31/package-control-variable-attribution.json`
  已判 20 文件差异全部为内核机械位移或环境非确定性，零载荷漂移）。

## boot（exp31_boot.py，exit 0）

- G0 六项全 OK：product=lk2nd-msm8916、version=0.5、unlocked=yes、
  secure=no、serialno=efff9d92、max-download-size=0x10000000。
- oem y35a layout：ramdisk=0x85700000 tags=0x85800000。
- pre-boot 设备页回读 69632 B，sha256 判等 baseline `0fdeb572...`，接受
  （设备自 exp-30 后无外来启动）。
- download OKAY elapsed_s=1.8；boot OKAY wall=2026-12-10T02:06:59Z。
- boot 脚本 27s watchdog 窗口内无 re-enumeration，boot 步骤结束。
- usb-watch（240s 窗口）实测：1.9s fastboot 设备（0x18d1:0xd00d）removed；
  36.0s 同一 VID:PID added（设备回到 fastboot）。全文见 usb-watch.log。
  watchdog（27s）先到期、设备 36.0s 才回 fastboot，与 exp-30（35.8s 回）
  同型；capture 独立进程在回枚举后即连上。
- 锁：.device.lock 创建于 boot，device-lock.txt 记录
  started=2026-12-10T02:06:56Z ended=2026-12-10T02:07:39Z。

## capture（exp31_capture.py，独立进程，exit 0）

- attempt 1 即成功：panic 命令 OKAY staged，upload OKAY size=69632。
- 候选页 sha256 `526471c47decd36e2a81750f10d0b5c8f64083411e800273580afdb33c98fcbf`，
  prefix `787732273eaf8d99` 判等内核。
- .device.lock 由 capture finally 删除，实测 absent。

## 解码（统一解码器）

命令：`python3 -I scripts/y35a/decode_y35a_page.py captures/baseline-page.bin
captures/candidate-page.bin --expect-kernel-prefix 787732273eaf8d99`。

- 原版解码器 rc=3（exp31-decode.txt）：`missing slots: 0x61, 0x63`，
  与 exp-30 缺槽完全同型。
- 修订版解码器 rc=0（exp31-decode-amended.txt）：0x61/0x63 判
  「path not reached (instrumentation live, alternate path proven) gGicV2=1」。
  修订依据与测试见下节。
- 两页 header=Y35ACIN2-clean，panic=False，保留槽
  0x83/0x84/0x85/0x87/0xBC/0xBD/0xBE/0xBF 全零。

### 关键数值（exp-30 页 vs exp-31 页，均为页面实物重算）

| 槽位 | 语义 | exp-30 | exp-31 |
|---|---|---|---|
| 0x86 | rtclock_intr 计数 | 50016 | 41481 |
| 0x8E−0x88 | 等待窗时长 | 1.001002 s | 27.263789 s |
| rate | 平均中断率 | 49965.9 Hz（storm=True） | 1521.5 Hz（storm=False） |
| 0x69 | 第 2 秒快照 | 39195 | 38853 |
| 0x6A | 第 3 秒快照 | 50006 | 38954 |
| 快照差 | 第 2→3 秒增量 | 10811 | 101 |
| 0x6B | deadline_to_decrementer 最近返回值 | 72618586（约 3.78 s） | 191956（约 10 ms） |
| 0x67/0x68 | vfs_mountroot ok/err | 0 / 0xef000013（ENODEV） | 0 / 0（两里程碑均未达） |
| 0xBA | SHA256_Init fallback | 1 | 0 |
| 0x5E | load_init_program | 0 | 0 |
| 0xA2 | gGicV2 | 1 | 1 |

- exp-31 第 3 秒后仍有 2527 次计数（约 105 Hz），时钟持续运行未停摆；
  exp-30 第 3 秒后仅 10 次即停。
- 进度链 0x6C..0x6F（IOFindBSDRoot md0 resolved）与 0x74..0x82
  （waitForMatchingService/IOLockSleepDeadline）两页同型全命中。
- boot-args 实物（包内 boot-args.bin）：`-v serial=3 cpus=1 debug=0x8 rd=md0`，
  无 armcpu-self-ipi。

## 解码与缺槽根因（0x61/0x63）

事实：exp-30 与 exp-31 两页缺槽完全同型（0x61=0、0x63=0，其余五槽有值），
两内核同含 order-35 仪器补丁（manifest 链序判等）。

根因（合成源码逐调用点核验，合成树
/tmp/exp31-armcpu-compose.AmQB6a/iokit/Kernel/ArmCpu.cpp，由
gic-v1 → init-probe → exp27-irq-probe → gicv2-phys-timer → exp30-instrumentation
五补丁依序 git apply 生成）：

- 0x61 唯一写入点在 `counter()`；`counter()` 唯一调用方是 `waitClear()`；
  `waitClear()` 全部调用点（initDistributor、wakeRedistributor、
  armcpu_spi_attach 的 else 分支）都在 GICv3 路径上。本机 gGicV2=1
  （0xA2 槽实证），走 `gicV2().initialize()`/`configureSpi()`，
  这些函数不含 waitClear/counter。0x61=0 是路径未达，不是仪器丢失。
- 0x63 唯一写入点在 `signalCPU()` 两分支；`signalCPU()` 唯一触发条件是
  boot-arg `armcpu-self-ipi=1`（gSelfIpi）。boot-args 无此参数、cpus=1，
  两代 GIC 均不会发送 SGI。0x63=0 同为路径未达。
- 结论：原解码器把「条件路径槽为零」一律判 INCONCLUSIVE 属契约缺陷。
  修订：0x61 在 gGicV2=1 时、0x63 恒为零时按「path not reached」豁免；
  无条件槽（0x62/0x64/0x69/0x6A/0x6B）缺失仍判 INCONCLUSIVE；
  GICv3 页 0x61=0 仍判 INCONCLUSIVE。红绿验证：新增 3 个契约测试先红
  （gicv2 豁免用例 3 != 0）后绿，全套 19 用例 OK；仪器补丁契约测试
  19 用例 OK（补丁本体零改动）。

## 裁决输入（供独立裁决，不在本文件下结论）

- 风暴消退与两个链上变量（minicrypto、HFS root）同时入链，本 run 不是
  单变量对照；风暴归因需 exp-30 侧裁决与后续单变量实验配合。
- vfs_mountroot 两里程碑均未达（exp-30 是 ENODEV 即返）：HFS root 入链后
  mountroot 不再立刻失败，27 s 观察窗内未返回；load_init 未达。
- sha256_fb=0：minicrypto 生效，SHA256 走真实现无 fallback。

## Forbidden 清单核验

- boot transcript 中 boot 命令恰 1 条；capture 0 条 boot；无重试。
- flash/erase/GPT/RPMB/eFuse/relock/adb/readq/writeq/reboot 零发出
  （oem help 回显清单中的词不计）。
- 全程 RAM-only：一次 download + 一次 boot + 一次 get_staged 捕获。
## 补遗（2026-12-10T10:47:00+08:00）：快照同源性保留意见（协作侧独立分析者提出，本侧复核采纳）

- 0x88 写入点（native-y35a-timer-wait-probe-v1.patch，lck_mtx_sleep_deadline
  内）非 write-once，每次等待窗覆写；0x69/0x6A 是 write-once 快照，锚定
  「首个跨越 1 s/2 s 的等待窗」，与终窗（页面留存的最末 0x88/0x89）不必同源。
- exp-31 实证：终窗 wait_span（0x89−0x88）= 0.999999 s（deadline 跨度 1 s），
  而快照存在（0x69/0x6A 非零）要求来源窗至少跨 2 s——快照必来自更早的
  更长等待窗。exp-30 同型（终窗 1.001 s）。
- 因此本文件对照表中「第 2→3 秒增量」「第 3 秒后增量」两行不能读作
  终窗内的时间序列；它们是来源窗内两快照时刻的累计计数差，与终窗
  时长（0x8E−0x88）不同窗。可保留的同窗事实：终窗平均率
  （exp-30 49965.9 Hz vs exp-31 1521.5 Hz）、0x6B 终值、vfs 里程碑、
  sha256_fb。快照差分（10811 vs 101）仍支持「早期启动阶段风暴强度
  大幅下降」的方向性观察，但精确归窗需 exp-30b 级仪器（逐窗编号）。
- 协作侧独立报告 evidence/device-runs/Y35A-EXP-20261209-30/adjudication/
  missing-slots-analysis.md 与本侧根因独立收敛，且补充 0x63 的虚分发
  上游链（PE_cpu_signal→cpu_signal_internal）在 cpus=1 下被 self 过滤
  截断的第二重不可达证据；其 0x9C/0x9D 入口哨兵缺失佐证与本侧一致。

## 补遗二（2026-12-10T10:52:00+08:00）：按 exp-30 裁决报告 D/E 节同口径重算 exp-31 停点几何与速率口径

依据：evidence/device-runs/Y35A-EXP-20261209-30/adjudication/
verdict-hypotheses.md（b32d660 落档）D 节口径混叠核定与 E 节统一口径
对照法。本节全部数值为页面实物重算（python3 -I）。

- 停点几何与 exp-30 完全不同意象：exp-30 最后 tick = 末窗 deadline 后
  19251 ticks（约 1.0026 ms）即静止约 33 s；exp-31 最后 tick =
  末窗 deadline 后 504,264,776 ticks（约 26.264 s）。exp-31 的定时器
  在 1 s deadline 兑现后仍持续低频运行至观察窗末端，不是「风暴自然
  停止后系统静止」，与 mountroot 未返回、系统仍活跃的行为一致。
- 速率口径修正（对补遗一的进一步收紧；2026-12-10T10:56 按协作侧
  指正二次修正）：0x86 是全程累计计数，0x8E−0x88 是末窗跨度；
  exp-31 的 1521.5 Hz = 41481/27.264 s 是「全程计数/末窗跨度」的
  混叠口径，不是任何单窗内速率。此前「即使全部计入末窗上界仍低于
  5000 Hz」一句算术错误：41481 次若全落在末窗 0.9999988 s，上界为
  41481 Hz，远超阈值；该句作废。irq_storm=False 标志本身分母依赖
  （exp-30 分母 1.001 s、exp-31 分母 27.264 s，覆盖语义不同源），
  不能单独作为「无风暴」的证据。可辩护的表述：全观察期 27.264 s
  平均 1521.5 Hz，无持续风暴迹象；计数总量级 exp-29/30 约 1.001 s
  内 50014/50016 次，exp-31 整个 boot 至捕获共 41481 次。
- 早期风暴强度几乎不变（协作侧发现，本侧页面复算采纳）：两页
  0x69/0x6A 快照同源语义下（均来自早期长窗，补遗一已证）可直接
  对比——exp-30 0x69=39195，exp-31 0x69=38853，差 342（0.87%）。
  剧变在衰减段（第 2→3 秒增量 10811 对 101）与尾部（停止点
  +1 ms 对 +26.26 s）。故「风暴消退」应改述为「风暴持续期缩短/
  衰减提前」，不是逐 tick 强度下降。归因收窄：minicrypto/HFS 之一
  改变的是重试环持续形态或重编程次数，不是逐 tick 机制本身；
  与 exp-30b 的 DEC 三桶+窗口序号+past_deadline 计数仪器对准。
- 量子与终值：exp-31 0x8D=145644 ticks（约 7.586 ms）、0xB4−0xB5=145632
  ticks、0x6B=191956（约 9.998 ms，正常量子量级）；exp-30 对应
  190216（约 9.9 ms）与 72618586（约 3.78 s 远期）。exp-30 的
  「TVAL 约 9.9 ms 与实际约 20 us 中断间隔不符」矛盾在 exp-31 不存在
  （低频运行，无高频重投递迹象）。
- 排水证据同型：0x91=1023（spurious）、0xB7 HPPIR=1023、0xB6
  ISPENDR0=0x20000000（仅 bit29，非 timer PPI19）、0x7F/0x7C 等待
  正常返回链齐全。两页均无电平滞留迹象，与裁决报告 C 节对 H-A2 的
  反对证据一致。
- 对 exp-30b 的输入：exp-31 证明「风暴依附于调度/定时器队列活动」的
  假说在双变量入链后活动仍在（tick 持续 26 s）而风暴持续期缩短/
  衰减提前（早期强度几乎不变，0x69 差 0.87%）——不能用「系统提前
  静止」或「逐 tick 机制改变」解释，指向 minicrypto/HFS 之一改变了
  重试环持续形态或重编程次数。单变量拆分仍是归因必经之路。
