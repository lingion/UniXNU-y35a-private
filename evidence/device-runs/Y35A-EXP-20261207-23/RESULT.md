# Y35A-EXP-20261207-23 — 线程没有从有界睡眠返回

Status: `CONFIRMED`（单次 boot，仅限本页证据）。读数合法，一次设备运行已用完。

## 结论

落值集合是 `0x7B` 落、`0x7C..0x7F` 全空。按 RUN-PLAN 判读表，这是 **S2**：

- 线程已经进入 `IORecursiveLockSleepDeadline()`，执行到清零 `count`/`thread`
  之后、调用 `lck_mtx_sleep_deadline()` 之前；
- `lck_mtx_sleep_deadline()` 没有返回，因此 `0x7C`、`0x7D`、`0x7E` 全空；
- `thread_block()` 也没有返回，因此 `lck_mtx_sleep_deadline()` 内 `0x7F` 空。

exp-22 的“卡在 `SLEEPNOTIFYTO` 内部”现在是页面直读，不再是页面加反汇编的
联合推断。可能的停点只剩 `assert_wait_deadline` 之前的准备段、
`lck_mtx_unlock`、`thread_block()` 本身，以及唤醒后尚未执行的
`0x7F` store 之前的极短窗口；后两者都是“被阻塞或未被唤醒”，不是重新加锁
竞争，因为 `0x7F` 在重新加锁分支之前。

## 页面

- baseline 69,632 B
  `872c097ed7cafec070136d76558f592ba3db8475dc1b18e9f53e0b7c34df9e7e`
  等于 exp-22 候选页；这是预期基线。
- candidate 69,632 B
  `9b5b12d7cf8d4a3a5bfec20f521426cc022972def2ee6a80c873a38101d0117b`
- 两页差异 12 字节：
  - `0x10A..0x10B`：`a058 -> 2027`（页内 u32 字段从
    `0xfffffff058a01000` 变为 `0xfffffff027201000`，即启动时
    `gPanicBase` 低位；低位字节 `0x10B` 从 88 变为 57）
  - `0x110`：`a0 -> e0`（同字段的 u64 高位体现，`_arm_init` 由
    `0xfffffff0072401a0` 变为 `0xfffffff0072401e0`）
  - `0xF3D8`：`00 -> 7b`（新槽 `0x7B`）
  - `0x10008..0x1000F`：`5a38a38898c8b11c -> 541582714d13ffe6`
    （kernel SHA-256 前 8 字节）
- `0xF3E0`、`0xF3E8`、`0xF3F0`、`0xF3F8` 全零。
- 既有槽全部保持自身值：`0x02..0x09`、`0x6C`、`0x71`、`0x73`、`0x74`、
  `0x75`、`0x76` 落值；`0x6D`、`0x6E`、`0x6F`、`0x70`、`0x72`、
  `0x77..0x7A`、`0x7C..0x7F` 为空。
- 两页 magic 都在：`0x100 = Y35ACIN2`，`0x10000 = Y35AXNU2`。
- 两页都不含 `panic(`、`Kernel data abort`，连裸串 `panic` 也搜不到。
- `0x10008` 等于 `kernel.macho` SHA-256 前 8 字节
  `541582714d13ffe6`，与本轮绑定一致。

## 反汇编核对（Xcode `llvm-objdump`，最终 `kernel.macho`）

- `_IORecursiveLockSleepDeadline` 在 `0xfffffff007611c90`。
  - `0x7B` 的 store：`0xfffffff007611d10` `mov w9,#62424`、
    `0xfffffff007611d14` `mov w10,#123`、
    `0xfffffff007611d18` `str x10,[x8,x9]`、`dsb sy`，随后
    `0xfffffff007611d50` `bl _lck_mtx_sleep_deadline`。
  - `0x7C`：`0xfffffff007611d78-1d84`，`#62432`、`#124`。
  - `0x7D`：`0xfffffff007611db8-1dc4`，`#62440`、`#125`。
  - `0x7E`：`0xfffffff007611e08-1e14`，`#62448`、`#126`。
  - 四个 store 都带 `gPanicBase != 0`、armed、当前线程三重守卫，各自后跟
    `dsb sy`。
- `_lck_mtx_sleep_deadline` 在 `0xfffffff007138754`。
  - `0xfffffff0071387b8` `bl _assert_wait_deadline`；
    `0xfffffff0071387dc` `bl _lck_mtx_unlock`；
    `0xfffffff0071387e4` `bl _thread_block`。
  - `0x7F`：`0xfffffff00713882c-8838`，`#62456`、`#127`，位于
    `_thread_block` 返回之后、`0xfffffff00713883c` 的重新加锁分支之前。
- `gPanicBase` 在 `0xfffffff0077aa730`；`y35a_iolock_sleep_active` 在
  `0xfffffff0077a90e0`；arm 变量在 `0xfffffff0077a9278/9280`。

## 时间线

- `device-lock.txt`：创建 `2026-12-07T08:11:05Z`，释放
  `2026-12-07T08:15:46Z`。
- `boot` 返回 `OKAY` 墙钟 `2026-12-07T08:11:10Z`；`usb-watch.log` 在
  相对 5.2 s 记录 `removed=[('0x18d1','0xd00d')]`，在相对 38.4 s 记录
  `added=[('0x18d1','0xd00d')]`，对应约 33 s 的缺席窗口。
- 候选页由独立进程在 `08:15:46Z` 抓取，一次成功，69,632 B。
- 页面内 `0xF3D8` 有值但更后的槽全空，说明 store 在复位前完成并保有；
  时序上早于约 33 s 的重新枚举。

## 操作序列

`exp23-run-transcript.txt` 与 `exp23-capture-transcript.txt`：

- `getvar` product/version/unlocked/secure/max-download-size/serialno
- `oem y35a layout`、`oem help`
- `oem y35a panic` + `get_staged`（基线，`872c097e`，接受）
- `download` 56,094,720 B，`boot` 一次，`OKAY`
- `usb-watch` 240 s 独立进程
- 复位后独立进程 `oem y35a panic` + `get_staged` 一次成功

没有任何 `flash`、`erase`、`reboot-bootloader`、GPT、RPMB、eFuse、relock、
adb 数据操作、第二次 boot。`.device.lock` 由 boot 脚本创建、capture 脚本
释放。boot 脚本的 `dispose_resources()` 调用抛了 `AttributeError`，该异常
发生在 `boot` 命令已返回 `OKAY` 之后、仅在关闭 USB 句柄时触发，不影响
boot 本身；已原样记录在 transcript。

## 限制

- 单次 boot，没有重复。S2 是否每次都出现，本轮没有验证。
- 页面只能证明 `lck_mtx_sleep_deadline()` 未返回，无法区分停点在其内部的
  `assert_wait_deadline`、`lck_mtx_unlock` 还是 `thread_block()`。
- `0x7F` 位于 `thread_block()` 返回之后，所以 `0x7F` 空排除“已唤醒但卡在
  重新加锁”；本轮没有证据表明 1 秒 deadline 触发了任何唤醒。
- 约 33 s 是 USB 重新枚举窗口，不是精确复位时刻；本轮不判定是看门狗还是
  固件复位。
- 本实验的 store 是 HACK(Y35A-PHASE-A) 插桩，不改变语义，但仍需在 Phase B
  移除。

## 下一步建议（未执行）

定位 `lck_mtx_sleep_deadline` 内部更深一层：在 `assert_wait_deadline` 前后
与 `lck_mtx_unlock` 前后加槽，并对 `mach_absolute_time()` 与
`assert_wait_deadline` 的入参做同 boot 记录，区分时间基冻结、deadline
计算错误和定时器中断不投递。需要新的 RUN-PLAN 和新的单次授权。
