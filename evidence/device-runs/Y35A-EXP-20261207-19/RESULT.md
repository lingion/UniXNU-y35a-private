# Y35A-EXP-20261207-19 RESULT — 到达 IOFindBSDRoot 入口，未到达 gIOBSD 等待之后

执行时间：2026-12-06T23:26:45Z 起（Asia/Taipei 2026-12-07 07:26:45），
主线程单次 RAM-only，零持久写。`.device.lock` 本轮创建、本轮释放。

## 绑定

- native run `47713787965`，head `a0340ab`（`native-kernel-artifact.json` 与
  `package-provenance.json` 的 run_id/head_sha 一致）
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
| 基线页（download 前） | 69,632 B `2fe8efc738077dfb590562e6b82753eefc442a743eafc99861155f7074398850`（等于 exp-18 候选页） |
| 候选页（复位后） | 69,632 B `1cfbcc4b64141bbe393e89c73c9ca4e022b82bac0f70a22ea799a14ea8d4aa65` |
| 偏移 `0x10008` | 候选页 `0x5afce08265f4f576`，按小端即 `76f5f46582e0fc5a`，等于本轮 kernel SHA-256 前 8 字节；基线页该值是上一轮 kernel |
| panic 文本 | 两页 `panic(` 与 `Kernel data abort` 均 0 命中 |
| 采样方式 | 主线程按 `0xF000 + 8*slot` 小端 u64 逐槽解码，未依赖 `exp19_analyze.py` |

两页逐槽比较只有三处不同：槽 `0x65`、槽 `0x6C`、槽 `0x201`（`0x10008`）。
页面偏移 `0x108` 的 `gPanicBase` 在两页不同（`0xfffffff03ea01000` 与
`0xfffffff058201000`），说明候选页是本次启动重写的。

## 槽位

候选页在 `0x00..0x70` 内落值且等于自身槽号的共 69 个：
`0x01..0x17`、`0x19`、`0x1B`、`0x1D`、`0x20..0x24`、`0x27..0x2F`、
`0x31..0x37`、`0x40..0x4C`、`0x50..0x52`、`0x55`、`0x58..0x5A`、
`0x65`、`0x6C`。

同一区间内全零 43 个：`0x18`、`0x1A`、`0x1C`、`0x1E..0x1F`、`0x25..0x26`、
`0x30`、`0x38..0x3F`、`0x4D..0x4F`、`0x53..0x54`、`0x56..0x57`、
`0x5B..0x64`、`0x66..0x6B`、`0x6D..0x70`。

本轮重点槽：`0x65` 落值、`0x6C` 落值；`0x6D`、`0x6E`、`0x6F`、`0x70`、
`0x66`、`0x67`、`0x68` 全零；`0x56`、`0x57` 仍为空（run plan Pass criteria）。
槽内没有 `0xEF` 前缀的值。

## 判读

补丁已进入镜像：`0x65`（`bsd_init()` 挂载循环入口）与 `0x6C`
（`IOFindBSDRoot()` 第一条语句）落值。

观测边界：执行到 `IOFindBSDRoot()` 入口，但没有到达 `0x6D`。

`0x6D` 按补丁位于 `waitForMatchingService(matching, 30 * kSecondScale)` 的
if/else（含超时时的 `IOLog("!BSD\n")`）之后、`matching->release()` 之前。

最可能的停点是该 30 秒等待内部，但不能作为定论。同区间还存在的候选：

- `waitForMatchingService` 在限时睡眠之前先取锁、`copyExistingServices`、
  `setNotification`，这几步不受 30 秒约束，任何一步被卡住的线程挡住都表现为同样页面。
- 等待已超时但 `IOLog("!BSD\n")` 阻塞。
- 设备在 30 秒内就被复位，无论卡在哪一段页面都一样；本轮没有记录证明存活超过 30 秒。
- `serviceMatching()`、`assert`、`setObject()` 分配内存并取 OSSymbol 池锁，
  不是严格非阻塞。
- `gPanicBase` 失效或槽被覆盖的可能性很低：`0x6C` 用同一宏、同一保护、同一
  `dsb sy` 且已落值；全树只有 `IOKitBSDInit.cpp` 一处写 `0x6D`。

`0x6E`、`0x6F`、`0x70` 与内核侧 `0x66`、`0x67`、`0x68` 全零与该推断不矛盾，
但它们是 `0x6D` 为空的下游结果，不是独立证据。

若 `0x6D` 的零值是可信的控制流观测，则 `/chosen`、ramdisk、rootdev 解析在
本轮没有执行；该结论以没有异常跳转为前提。

## 时序

- `download` OKAY（1.8 s）、`boot` OKAY；由基线页文件时间推得 boot 约在
  07:26:57（推算值，非记录值）。
- 候选页文件时间 07:28:32，所以 boot 到取页至多约 95 秒，这是唯一时间上限。
- `usb-watch.log` 只有一条快照，无时序价值，不作证据；设备重新出现在 fastboot
  只证明 lk2nd 重新运行，不证明复位原因。
- `boot` 之后第一次 post-boot 取页在 `claim_interface` 报 Errno 13，与
  exp-17/18 同类；不是第二次 boot。
- 三份 transcript 与 `SHA256SUMS` 的修改时间晚于事件，属于事后整理的文件。

## 限定

单次 boot，无重试；无 panic 文本。本轮不能区分等待是否真的耗尽、是否被复位
打断、是否卡在等待前置步骤或 `IOLog`，也不能证明 `0x6D` 之后的分支。
`boot3.img` 是否包含该 `kernel.macho` 只由 `package-manifest.json` 关联，
本轮没有重新解包核对。
