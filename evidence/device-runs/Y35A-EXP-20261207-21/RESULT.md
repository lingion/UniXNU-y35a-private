# Y35A-EXP-20261207-21 RESULT — 等待调用仍未返回，0x73 落值、0x72 为空

执行时间：2026-12-07T02:12:59Z 起（Asia/Taipei 2026-12-07 10:12:59）。
主线程单次 RAM-only boot，零持久写。`.device.lock` 本轮创建、本轮释放。

## 绑定

- native run `47731995603`，head `123484141b751ec0e9b85596950dc5693e0d33d4`，
  conclusion `success`，artifact `unixnu-kernel-47731995603` id `16022118506`
  digest `sha256:47d801a075d931850ac433bd57161504b92cee8f0941a70d4a0e9564bbc7690c`
- package run `47732883750`，head 同上，conclusion `success`，artifact
  `y35a-ramboot-47732883750` id `16022866360`
  digest `sha256:822a66580395a103efcbe1cb294fe6e99e818e107093ef23c9548bf9567deeba`
- `boot3.img` 56,094,720 B
  `69a0963bb85017b7f20d9c73a62f17bd758e3ad91b6588714e8ae787c61f5fe5`
- `kernel.macho` 12,859,592 B
  `89e4f2622d315dceda9d90d98b0a83c562f9c34510ba6c605ebbe96b5906e004`
- 27 个补丁，末位 `patches/xnu/native-y35a-giobsd-return-probe-v1.patch`
  `d1b9394d1f23a9de888ec9d44e5a7cc92a5182f3f92d8d475934fa3f7af3e09b`
- `KERNEL_PREFIX` `89e4f2622d315dce`
- 本地产物 `/Volumes/Mobile/UniXNU-build/artifacts/47732883750/`；`boot3.img`
  偏移 57,952 起 12,859,592 B 与 `kernel.macho` 逐字节相同，打包闭环成立。

## G0（PASS）

serial `efff9d92`，product `lk2nd-msm8916`，version `0.5`，unlocked `yes`，
secure `no`，`max-download-size 0x10000000`，
`layout = Y35A XNU layout v1: ramdisk=0x85700000 tags=0x85800000`。

## 页面

| 项 | 值 |
| --- | --- |
| 基线页（download 前） | 69,632 B `7dadefba01732929f6d6919d6c5055ca3f69e54114f57d045a5979f7efab0fc8`（等于 exp-20 候选页，逐字节相同） |
| 候选页（复位后，独立进程） | 69,632 B `f29738396d4c99ed6f578bb89409f28cb97b652a4860920fbe5b2b3710d6ae18` |
| 页 magic | `0x100 = Y35ACIN2`，`0x10000 = Y35AXNU2` |
| 偏移 `0x10008` | `89e4f2622d315dce`，等于本轮 kernel SHA-256 前 8 字节 |
| panic 文本 | `panic(`、`Kernel data abort`、`!BSD` 均 0 命中 |
| 采样方式 | 独立 Python 按 `0xF000 + 8*slot` 小端 u64 逐槽解码，未采信旧结论 |

候选页与 exp-20 候选页的差异只有 3 段、共 11 字节：

- `0x10A..0x10B`：gPanicBase 低位，`0x2760 → 0x59A0`；
- `0xF398`：`0x73` store（`00 → 73`）；
- `0x10008..0x1000F`：kernel 前缀，`f6b6243ebb9cead3 → 89e4f2622d315dce`。

除这 11 字节外，两页逐字节相同。

## 槽位

| slot | 值 | 含义 |
| --- | --- | --- |
| `0x65`、`0x6C` | 自身 | 已进入挂载循环、已进入 `IOFindBSDRoot()` |
| `0x71` | `0x71` | 已到达 `waitForMatchingService()` 调用处（与 0x73 一致） |
| `0x73` | `0x73` | 本轮新到达槽，证明本轮执行到等待调用之前，不受旧页残留影响 |
| `0x72` | `0` | **等待函数没有返回** |
| `0x6D` | `0` | release/日志分支未执行 |
| `0x6E`、`0x6F`、`0x70` | `0` | 后续路径未执行 |
| `0x66`、`0x67`、`0x68` | `0` | `setconf()` 未返回，根挂载未发生 |

交叉校验槽 `0x20`、`0x41..0x4C`、`0x50..0x52`、`0x55`、`0x58..0x5A`
全部等于自身槽号；`0x38`、`0x39`、`0x5B`、`0x5C`、`0x25`、`0x26` 仍为零，
与 exp-19/20 一致。

## 时间戳（本轮新增，补齐 exp-20 的 caveat）

- boot 命令 OKAY：脚本内 2.71 s，约 `2026-12-07T02:13:01.7Z`。
- 设备重新枚举：抓页进程内 28.74 s 打开设备，约 `2026-12-07T02:13:37.0Z`。
- 因此 boot 后到设备重新枚举约 **35.3 s**，与本机历史上看门狗复位时间量级
  一致。整个这 35 秒窗口内 `0x72` 都是空的。

## 判读

`0x73` 落、`0x71` 落、`0x72` 空：等待函数在 boot 后约 35 秒内一直没有返回。
exp-20 的 caveat 是“单页无法区分是否在 1 秒超时后卡在 `service->release()`
或 `IOLog`”；本轮 `0x72` 为空已经排除这条：如果 1 秒超时生效并返回，
`0x72` 必然落值。因此停点在 `waitForMatchingService()` 返回之前的内部：

- `LOCKWRITENOTIFY()` 在 `gNotificationLock` 上；
- `copyExistingServices()` 遍历注册表；
- `setNotification()` 注册；
- `SLEEPNOTIFYTO()` 的睡眠未唤醒（时钟/唤醒路径）；
- `UNLOCKNOTIFY()` 之后的 `notify->remove()`，含 `_IOServiceNotifier::remove`
  内二次加锁与 `wait()`；
- 或在返回前被看门狗复位。

本轮仍不能区分以上六者；要切开必须在 `IOService::waitForMatchingService()`
内部插桩，按 exp-20 独立裁决的建议留作下一轮，并且开关只在目标构建生效。

需要注意的一点：`0x72` 为空也排除了“1 秒上限太短导致复位”这一方向，
因为复位发生在 boot 后约 35 秒，而不是 1 秒。

## 采集说明

- boot 脚本在打印 `boot -> OKAY` 后，等待重新枚举的代码调用了不存在的
  `Device.dispose_resources()`，抛出 `AttributeError` 并结束该进程；这不影响
  已经发出的 `boot` 命令，也不影响后续独立进程抓页。下一轮脚本已改用
  不依赖该方法的写法。
- 抓页进程为全新进程，28.74 s 打开设备，第一次 `oem y35a panic` +
  `get_staged` 即得到 69,632 B 页面，无重试。
- 原始 transcript：`exp21-run-transcript.txt`（boot 段，末尾为上述
  `AttributeError`）、`exp21-capture-transcript.txt`（抓页段）；
  `captures/SHA256SUMS`、`captures/SHA256SUMS.all` 保存全部哈希。
- 零持久写：只有 `getvar`、`oem y35a layout`、`oem help`、`oem y35a panic`、
  `get_staged`、`download`、`boot`；无 `flash`、`erase`、`reboot-bootloader`，
  无第二次 boot。
