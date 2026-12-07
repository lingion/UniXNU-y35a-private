# Y35A-EXP-20261207-22 — 停点收窄到 IORecursiveLockSleepDeadline

Status: `CONFIRMED`（单次 boot，仅限本页证据）。读数合法，只授权一次设备
运行已经用完。

## 结论

七个新槽的落值集合是 `0x74`、`0x75`、`0x76` 落，`0x77..0x7A` 全空。按
RUN-PLAN 判读表，这是 **R4**：

- 第一次 `LOCKWRITENOTIFY()` 已返回；
- `copyExistingServices()` 已返回且返回空；
- `setNotification()` 已返回且非空；
- `SLEEPNOTIFYTO()` **没有返回**。

`0x77` 的 store 在反汇编里的位置是
`_IORecursiveLockSleepDeadline` 的 `bl` 返回之后（`0xfffffff007624b8c`），
紧跟一条 `cbz` 和 `b 0xfffffff007624a8c`。因此线程停在
`IORecursiveLockSleepDeadline(gNotificationLock, &result,
deadline, THREAD_UNINT)` 内部，没有回到 `waitForMatchingService()` 的循环出口。

`_IORecursiveLockSleepDeadline` 的实际行为是
`lck_mtx_sleep_deadline(...)`（`0xfffffff007138754`）一次 mtx 睡眠，返回后
重新绑定当前线程并恢复递归锁的 owner 字段。卡在这个函数里意味着：

1. 线程在 1 秒 deadline 到期后没有被调度回来，或
2. `lck_mtx_sleep_deadline` 的唤醒路径没有把该线程从等待队列取出，或
3. 线程被唤醒但在返回前再次阻塞在 `current_thread()` 之后的重入检查上
   （`0x…1cf4` 的 `cbnz w8` 分支会走 `.cold.3` 的
   `_panic`，本页没有 panic 文本，所以这一支不成立）。

第三种被页面内容排除：candidate 页不含 `panic(` 与 `Kernel data abort`。

## 与 exp-21 的对比

| 项 | exp-21 | exp-22 |
| --- | --- | --- |
| `0x71` 调用前 | 落 | 落 |
| `0x73` 调用点 | 落 | 落 |
| `0x72` 调用返回 | 空 | 空 |
| `0x74..0x76` | 不存在 | 落 |
| `0x77` 睡眠返回 | 不存在 | 空 |
| `0x6D` release/IOLog 之后 | 空 | 空 |
| 复位时刻（host UTC） | 未记录 | boot 04:08:18 → 重新枚举 04:08:52，约 34 s |

本轮首次给出复位时间戳：`usb-watch.log` 里 `present=False` 在 04:08:18，
`present=True` 在 04:08:52。整个 boot 存活约 34 秒，与历史 35 秒一致。

## 绑定

- native run `47743097435`，head `cbb0c27aaee49489d3f37cc4d61df70f32e78847`
- native artifact `unixnu-kernel-47743097435` id `16026768102`
  `sha256:d71fd9205436a0e1dc9417a69a66577ea2d47f300f81f6c930fe8607f8e810e8`
- package run `47745355488`，head 同上
- package artifact `y35a-ramboot-47745355488` id `16027622400`
  `sha256:6a6532d83b0eeb6686a0f626c65e5603ec62ffa724be0dee225723a574419580`
- `boot3.img` 56,094,720 B
  `7e3eb931fb93e1cfd50c37d5861fc195194d6a9f7817187f183d7f38efcfed21`
- `kernel.macho` 12,859,752 B
  `5a38a38898c8b11c5a1a980ad8331ef7392baa5d5e8d48192176cf3e6bbfe16b`
- 28 补丁，末位 order 27
  `66d5105d50e47c4c49194add64e00e79a2f661309649e47a9e4cbcf9098e3398`
- `KERNEL_PREFIX` `5a38a38898c8b11c`

## 页面

- baseline 69,632 B
  `f29738396d4c99ed6f578bb89409f28cb97b652a4860920fbe5b2b3710d6ae18`
  等于 exp-21 候选页，逐字节相同。
- candidate 69,632 B
  `872c097ed7cafec070136d76558f592ba3db8475dc1b18e9f53e0b7c34df9e7e`
- 两页差异 12 字节：`0x10B`（gPanicBase 低位）、`0xF3A0`
  `0xF3A8` `0xF3B0`（三个新槽）、`0x10008..0x1000F`（kernel 前缀）。
- `0x10008` = `5a38a38898c8b11c`，等于 `kernel.macho` SHA-256 前 8 字节。
- 两页 magic 都在：`0x100 = Y35ACIN2`，`0x10000 = Y35AXNU2`。
- 两页都不含 `panic(` 与 `Kernel data abort`。
- 既有槽全部保持自身值：`0x10..0x17`、`0x19`、`0x1B`、`0x1D`、`0x20..0x24`、
  `0x27..0x2F`、`0x31..0x37`、`0x40..0x4C`、`0x50..0x52`、`0x55`、
  `0x58..0x5A`、`0x65`、`0x6C`、`0x71`、`0x73`。

## 操作序列

`run-transcript.txt` 与 `capture-transcript.txt` 的原始行：

- `getvar` product/version/unlocked/secure/max-download-size/serialno 六次
- `oem y35a layout`、`oem help`
- `oem y35a panic` + `get_staged`（基线）
- `download` 56,094,720 B，`boot` 一次
- 复位后独立进程 `oem y35a panic` + `get_staged` 一次

没有任何 `flash`、`erase`、`reboot-bootloader`、GPT、RPMB、eFuse、relock、
adb 数据操作、第二次 boot。`.device.lock` 由 boot 脚本创建、capture 脚本
释放，`device-lock.txt` 有 `ended=2026-12-07T04:09:14Z`。

## 限制

- 单次 boot，没有重复。R4 是否每次都出现，本轮没有验证。
- 页面只证明 store 序列停在 `0x77` 之前。`IORecursiveLockSleepDeadline`
  内部是 mtx 睡眠，页面无法区分「deadline 到期没唤醒」与「唤醒后二次阻塞」。
- 存活约 34 秒等于历史复位窗口，但没有第二个时间点证明是看门狗还是固件
  复位；本轮只记录到 fastboot 重新枚举。
- 本实验的 store 是 HACK(Y35A-PHASE-A) 插桩，不改变语义，但仍需在 Phase B
  移除。

## 下一步建议（未执行）

`IORecursiveLockSleepDeadline` 内部再切一层会落在 `lck_mtx_sleep_deadline`
的调用前后，需要新的槽位段（`0x7B` 起）。这属于 exp-23 变量，不在本轮。
