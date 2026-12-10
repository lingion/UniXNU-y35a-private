# Y35A-EXP-20261209-30 上机结果（事实层，未裁决）

记录时间：2026-12-10T10:10:00+08:00。本文件只记录真实执行与真实输出，
不下假设裁决结论；裁决由独立只读执行体另行出具（见 adjudication/）。

## 身份与输入锚

- run：Y35A-EXP-20261209-30（第三十次上机，RAM-only，零持久写）。
- pin head：`925773a`；CI 三 run 全部 success：validation `48339915769`、
  native `48345783934`、package `48355389425`。
- boot3.img：`/Volumes/Mobile/UniXNU-build/artifacts/48355389425/ramboot-unpacked/boot3.img`
  56,139,776 B，sha256 `5d6f7b7e3aba5771848583539c03399822b37c1678295a8e896659348e96bc51`。
- kernel.macho：12,903,848 B，sha256 `eb1c6a3fe29ec73c94ba63a676636f34d875dc36da6c7a2a278c714a8dabd08c`，
  prefix `eb1c6a3fe29ec73c` 在 boot3.img@0xa68 实测判等。
- binding：`exp30-binding.json` sha256 `b6a0ca66bc02854d593523d44af62bcc950e9aea7ec271cef13946e744f69d93`；
  上机前哈希闭包 14/14 逐项判等（四补丁、boot/capture 脚本、manifest/provenance
  pin-head blob、baseline 页、LINKED-GATE 三件）。
- baseline 白名单单条目：exp-29 已裁决页
  `ba90a52316fa3131a98f9ff30e332b032d299668e7d9105e2f9e2b3c3a87c38c`。

## boot（exp30_boot.py，exit 0）

- 首跑未遂一次：会话恢复后 cwd 漂移，相对路径调用 Errno 2，脚本零执行，
  不构成实验失败（LESSONS 已登记）；绝对路径重跑即本条记录。
- G0 六项全 OK：product=lk2nd-msm8916、version=0.5、unlocked=yes、
  secure=no、serialno=efff9d92、max-download-size=0x10000000。
- oem y35a layout：ramdisk=0x85700000 tags=0x85800000。
- pre-boot 设备页回读 69632 B，sha256 判等 baseline `ba90a523...`，接受。
- download OKAY elapsed_s=1.8；boot OKAY wall=2026-12-10T02:02:33Z。
- boot 脚本 27s watchdog 窗口内无 re-enumeration，boot 步骤结束。
- usb-watch（240s 窗口）实测：1.9s fastboot 设备（0x18d1:0xd00d）removed；
  35.8s 同一 VID:PID added（设备回到 fastboot）。全文见 usb-watch.log。
- 锁：.device.lock 创建于 boot，device-lock.txt 记录
  started=2026-12-10T02:02:30Z ended=2026-12-10T02:03:31Z。

## capture（exp30_capture.py，独立进程，exit 0）

- attempt 1 即成功：panic 命令 OKAY staged，upload OKAY size=69632。
- 候选页 sha256 `0fdeb572f2300b4848f3b8beb817814815673c30a0a11891a1dbf6070096bfab`，
  prefix `eb1c6a3fe29ec73c` 判等内核。
- .device.lock 由 capture finally 删除，实测 absent。

## 解码（统一解码器，rc=3）

命令：`python3 -I scripts/y35a/decode_y35a_page.py <exp29页> <exp30页>
--expect-kernel-prefix eb1c6a3fe29ec73c`，输出全文 exp30-decode.txt。

- 两页 header=Y35ACIN2-clean，panic=False，保留槽
  0x83/0x84/0x85/0x87/0xBC/0xBD/0xBE/0xBF 全零。
- 仪器槽缺失：0x61（counter() 有效性标记）、0x63（signalCPU SGI 计数）
  从未写入；0x62/0x64/0x69/0x6A/0x6B 五槽有值。
- 关键值：0x62（EOI 路径执行数）=50016；0x64（enableCPUTimeBase 调用值）=1；
  0x69（第 2 秒快照）=39195；0x6A（第 3 秒快照）=50006；
  0x6B（deadline_to_decrementer 最近返回值）=72618586（0x454125a）。
- 0x86（rtclock_intr）=50016；0x90/0xAB（ArmCpu 中断/dispatch）=50017；
  0x92（configured timer INTID hits）=50016；0x91（latest INTID）=1023。
- 速率：elapsed=1.001002s，effective_rate_hz=49965.9，irq_storm=True。
  快照差分：第 1 秒 39195 次，第 2 到第 3 秒 10811 次，其后停在 50016。
- 进度复现 exp-29：0x66（setconf 返回）、0x6E/0x6F（md0 branch/resolved）、
  0xBA=1（SHA256 回退生效）、0x68=0xef000013（vfs_mountroot ENODEV 19）。
- 判定行原文：`missing slots: 0x61, 0x63` /
  `status: INCONCLUSIVE (exp-30 instrumentation slots missing)`。

## 契约后果（run plan 明文，已执行）

- INCONCLUSIVE（exit 3）：不得重试 boot；device_run_allowed 已立即写回
  false（STATE.md，2026-12-10T10:04:00+08:00）；进入 ADJUDICATION。
- 本 run 恰好一次 boot、一次 capture，无第二次 boot、无自动重试、
  无 Forbidden 清单动作（flash/erase/GPT/RPMB/eFuse/relock/adb 数据写/
  oem debug readq >= 0xa0000000 均未发生）。
- 独立裁决完成并记录 ADJUDICATION + LEARN 之前，不设计下一步上机。

## 产物清单

captures/baseline-page.bin、captures/candidate-page.bin、
captures/pre-boot-page-check.bin、exp30-run-transcript.txt、
exp30-capture-transcript.txt、exp30-decode.txt、usb-watch.log、
usb-watch-stderr.log（0 字节）、device-lock.txt、本文件；
哈希见 SHA256SUMS。