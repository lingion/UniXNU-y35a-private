# Y35A-EXP-20261207-18 RESULT — bsd_init 停在 bsd_autoconf 之后

执行时间：2026-12-07 22:34:28Z 起（Asia/Taipei 06:34），主线程单次 RAM-only，
零持久写。`.device.lock` 本轮创建、本轮释放。

## 绑定

- native run `47708366676`，head `97335eb248dda20ad540ecd5cb40e0ec16f69a6b`
- package run `47709557635`，artifact `y35a-ramboot-47709557635`
- `boot3.img` 56,094,720 B `90fdde5a0eabb576564f3b9ca68eb9d0f9f4565788be0a166b9d59b3444bade4`
- `kernel.macho` 12,859,592 B `be4d3e0ac702203b2ca97a2745aefdba24343cc1d96503f68baf9c2a198cb946`
- 24 个补丁，末位 `native-y35a-bsd-milestone-probe-v1.patch` `5ebbb37e9c958d795b846de11963e41efe902611872e95ac3af435bc1de02277`
- `KERNEL_PREFIX` `be4d3e0ac702203b`

## G0（PASS）

serial `efff9d92`，product `lk2nd-msm8916`，version `0.5`，unlocked `yes`，
secure `no`，`max-download-size 0x10000000`，
`layout = Y35A XNU layout v1: ramdisk=0x85700000 tags=0x85800000`。

## 页面

| 项 | 值 |
| --- | --- |
| 基线页（download 前） | 69,632 B `357951fb3e0a53bfc26d074ccd275bf58028b4b536fb1ff3ab6d77955ac3e174`（等于 exp-17 候选页） |
| 候选页（复位后） | 69,632 B `2fe8efc738077dfb590562e6b82753eefc442a743eafc99861155f7074398850` |
| `0x10008` | `be4d3e0ac702203b`，等于本轮 kernel.macho SHA-256 前 8 字节 |
| panic 文本 | 整页 0 命中 |

## 槽位

落值且等于自身槽号：`0x20..0x24`、`0x27..0x37`、`0x40..0x4C`、`0x50..0x52`、`0x55`、`0x58`、`0x59`、`0x5A`。

保持全零：`0x25`、`0x26`、`0x30`、`0x38`、`0x39`、`0x3A`、`0x3B..0x3F`（历史未用槽）、`0x53`、`0x54`、`0x56`、`0x57`、`0x5B`、`0x5C`、`0x5D`、`0x5E`、`0x5F`、`0x60`。

## 判读

补丁确认进入镜像（`0x58` 落值，旧槽 `0x41..0x4C`、`0x50..0x52` 全落）。

- bootstrap 链 `58 → 59 → 5A → 5B → 60`：`0x58`、`0x59`、`0x5A` 落值，
  `0x5B` 未落。即 `throttle_init()`、`domaininit()`、`bsd_autoconf()` 都返回了，
  `bsd_init()` 没有走到 `init_system_override()` 返回点。
- PID 1 链 `5C → 5D → 5E → 5F`：一个都没落，PID 1 线程从未创建。
  `0x3A`（同一返回点的旧标记）与 `0x60` 同时为空，交叉校验一致。

结论：卡点区间收缩为 `bsd_autoconf()` 返回之后、`bsd_init()` 结束之前，
也就是根文件系统挂载（`bsd_init.c` 926–971）、`bsd_utaskbootstrap()`
（1025）、`init_system_override()`（1041）这一段。launchd 的 `execve`、
代码签名校验、crypto/effaceable storage 都还没有被触及，全部排除。

## 时序

- 22:34:36Z 左右 `download` OKAY，`boot` OKAY
- 设备从 fastboot 消失，USB 记录 32.9 s 处一次枚举变化，未出现 Apple
  vendor `0x05ac`
- 22:35:12Z 设备重新出现在 fastboot（约 36 s）
- 复位后新进程 `oem y35a panic` + `get_staged` 一次成功，页面 69,632 B

## 限定

单次 boot，无重试；无 panic 文本，因此"看门狗复位"是按时间与 USB 行为推断，
不是从日志读出的。停止原因（挂起等待设备、死锁或页面回收）本轮不可区分。
