# Y35A-EXP-20261207-19 RESULT — 卡在 IOFindBSDRoot 的 gIOResources/gIOBSD 30 秒等待

执行时间：2026-12-07 23:26:45Z 起（Asia/Taipei 07:26），主线程单次 RAM-only，
零持久写。`.device.lock` 本轮创建、本轮释放。

## 绑定

- native run `47713787965`，head `a0340ab`
- package run `47715339681`
- `boot3.img` 56,094,720 B `a0f66b8f4d8d6390333740352830daca70c2846accf78a4beb4ac2e370003c33`
- `kernel.macho` 12,859,592 B `76f5f46582e0fc5aca498ff9ef3a5c0d71253e68a938663524799118a0e8b1f3`
- 25 个补丁，末位 `patches/xnu/native-y35a-root-mount-probe-v1.patch`
  `74e1f15ef65d575ef146f604adcb7dd25647ff02325020628ff4da3b44ba4469`
- `KERNEL_PREFIX` `76f5f46582e0fc5a`

## G0（PASS）

serial `efff9d92`，product `lk2nd-msm8916`，version `0.5`，unlocked `yes`，
secure `no`，`max-download-size 0x10000000`，
`layout = Y35A XNU layout v1: ramdisk=0x85700000 tags=0x85800000`。

## 页面

| 项 | 值 |
| --- | --- |
| 基线页（download 前） | 69,632 B `2fe8efc738077dfb590562e6b82753eefc442a743eafc99861155f7074398850`（等于 exp-18 候选页，被接受） |
| 候选页（复位后） | 69,632 B `1cfbcc4b64141bbe393e89c73c9ca4e022b82bac0f70a22ea799a14ea8d4aa65` |
| panic 文本 | 整页 `panic(` 与 `Kernel data abort` 均 0 命中 |
| 主线程复核 | 直接按 `0xF000 + 8*slot` 小端 u64 解码，结果与 `exp19_analyze.py` 一致 |

## 槽位

- 落值且等于自身槽号：`0x20`、`0x41..0x4C`、`0x50`、`0x51`、`0x52`、`0x55`、`0x58`、`0x59`、`0x5A`、`0x65`、`0x6C`
- 保持全零：`0x25`、`0x26`、`0x38`、`0x39`、`0x5B`、`0x5C`、`0x66`、`0x67`、`0x68`、`0x6D`、`0x6E`、`0x6F`、`0x70`

## 判读

补丁已进入镜像：`0x65`（`bsd_init` 挂载循环入口）落值，`0x6C`
（`IOFindBSDRoot()` 函数入口）落值。

按 `patches/xnu/native-y35a-root-mount-probe-v1.patch` 的插入点：

- `0x6C` 在 `IOFindBSDRoot()` 第一条语句，`0x6D` 在
  `IOService::waitForMatchingService(matching, 30 * kSecondScale)` 之后、
  `IOLog("!BSD\n")`/`matching->release()` 之后。
- `0x6D` 为空，所以停点在该 30 秒 gIOResources/gIOBSD 匹配等待之内或之前；
  函数入口与等待之间只有 `serviceMatching()`、`setObject()` 两条非阻塞语句。
- 由此 `0x6E`（`/chosen` 与 `mdevadd` 之后）、`0x6F`（`rd=mdX` 成功 goto 前）、
  `0x70`（根介质等待一次无果）全部不可能落值，与实测一致。
- 内核侧 `0x66`（`setconf()` 返回）、`0x67`（`vfs_mountroot()` 成功）、
  `0x68`（errno 编码）全空，与本轮停点一致。

结论：本平台上 `gIOResources/gIOBSD` 没有匹配的服务，`IOFindBSDRoot()`
在 30 秒有界等待里消耗掉整个上机窗口，随后被看门狗复位。`/chosen`、
ramdisk、rootdev 解析代码在本轮从未执行。

## 时序

- `download` OKAY（1.8 s）、`boot` OKAY；启动前句柄在复位后再次
  `Access denied`，与 exp-17/18 相同，不是第二次 boot（见
  `captures/run-transcript.txt` 末尾 Traceback）。
- 设备回到 fastboot 的时刻没有独立时间戳；`exp19_capture.py` 在
  `23:47` 本地成功取页。
- `captures/usb-watch.log` 只有一条快照，无时序价值，不作证据使用。

## 限定

单次 boot，无重试；无 panic 文本，因此"看门狗复位"是按时间与 USB 行为推断。
本轮不能区分 30 秒等待是否真的耗尽（看门狗可能在等待结束前触发），
也不能证明 `waitForMatchingService()` 返回后会走 `/chosen` 分支。
`0x65` 到 `0x66` 之间是否存在 `setconf()` 之前的其它阻塞点，本轮未细分。

## 下一步（exp-20 候选）

把该 30 秒等待在 `XNU_Y35A_A53` 下缩短为 1 秒（单变量），让
`0x6D`、`0x6E`、`0x6F` 有机会落值，从而暴露 `/chosen` 与 ramdisk 路径是否可走。
