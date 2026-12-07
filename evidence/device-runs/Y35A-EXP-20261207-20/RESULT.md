# Y35A-EXP-20261207-20 RESULT — 到达 gIOBSD 等待调用，1 秒上限仍未返回

执行时间：2026-12-07T00:31:31Z 起（Asia/Taipei 2026-12-07 08:31:31），
主线程单次 RAM-only，零持久写。`.device.lock` 本轮创建、本轮释放。

## 绑定

- native run `47719263217`，head `c8ba6720de6daaaa35c78bb088b623b07d6a43f0`
- package run `47720425825`，head 同上，conclusion `success`
- `boot3.img` 56,094,720 B
  `5aeea4260a63d65d2216a2d03ca4fcc33d42907a29cf44eadfe80e92ef9f6d4d`
- `kernel.macho` 12,859,592 B
  `f6b6243ebb9cead303f26df1ad752f1d21150913fe21d06f6f29527fee95e1a1`
- 26 个补丁，末位 `patches/xnu/native-y35a-giobsd-wait-bound-v1.patch`
  `907f5c0c679358f443a9397db7a87c3a5aed8808f3eb534b9dfc2d377788536f`
- `KERNEL_PREFIX` `f6b6243ebb9cead3`

## G0（PASS）

serial `efff9d92`，product `lk2nd-msm8916`，version `0.5`，unlocked `yes`，
secure `no`，`max-download-size 0x10000000`，
`layout = Y35A XNU layout v1: ramdisk=0x85700000 tags=0x85800000`。

## 页面

| 项 | 值 |
| --- | --- |
| 基线页（download 前） | 69,632 B `1cfbcc4b64141bbe393e89c73c9ca4e022b82bac0f70a22ea799a14ea8d4aa65`（等于 exp-19 候选页） |
| 候选页（复位后） | 69,632 B `7dadefba01732929f6d6919d6c5055ca3f69e54114f57d045a5979f7efab0fc8` |
| 偏移 `0x10008` | `f6b6243ebb9cead3`，等于本轮 kernel SHA-256 前 8 字节 |
| panic 文本 | `panic(` 与 `Kernel data abort` 均 0 命中 |
| 采样方式 | 主线程按 `0xF000 + 8*slot` 小端 u64 逐槽解码 |

## 槽位（本轮重点）

| slot | 值 | 含义 |
| --- | --- | --- |
| `0x65` | `0x65` | 已进入 `bsd_init()` 挂载循环 |
| `0x6C` | `0x6C` | 已进入 `IOFindBSDRoot()` |
| `0x71` | `0x71` | 已到达 `waitForMatchingService()` 调用处 |
| `0x6D` | `0` | 该等待仍未返回 |
| `0x6E`、`0x6F`、`0x70` | `0` | 后续路径未执行 |
| `0x66`、`0x67`、`0x68` | `0` | `setconf()` 未返回，根挂载未发生 |

交叉校验槽 `0x41..0x4C`、`0x50..0x52`、`0x55`、`0x58..0x5A`、`0x20`
全部等于自身槽号；`0x38`、`0x39`、`0x5B`、`0x5C`、`0x25`、`0x26` 仍为零，
与 exp-19 一致。

## 判读

本轮唯一变量是把该等待的上限从 30 秒压到 1 秒，并在调用前加 `0x71`。

`0x71` 落值证明代码确实到达了 `waitForMatchingService()` 调用点，因此上一轮
"停在 `IOFindBSDRoot()` 入口到等待之间" 的说法被排除。

`0x6D` 仍为空，且上限只有 1 秒，说明这 1 秒内等待没有返回。结合 pinned
源码（`iokit/Kernel/IOService.cpp`，`waitForMatchingService`），从进入该函数
到返回只有四步：`LOCKWRITENOTIFY()`、`copyExistingServices()`、
`setNotification()`、`SLEEPNOTIFYTO(&result, deadline)`；返回之后还有
`notify->remove()`、`UNLOCKNOTIFY()`，再回到调用方执行
`service->release()` 或 `IOLog("!BSD\n")`。

因此候选停点是：写锁获取、`copyExistingServices()` 遍历、`setNotification()`
注册、限时睡眠本身没有超时唤醒、或返回后卡在 `notify->remove()` /
`IOLog` / `service->release()`。本轮只有一个 `0x71`，无法在这些点之间再切分。

**被否定或被削弱的说法**：

- "30 秒太长、把窗口吃掉" 不能作为唯一解释。把上限压到 1 秒后页面完全不变，
  说明耗时不在超时时长上。
- "平台没有 `gIOResources/gIOBSD` provider 所以必然超时" 仍未被证实；
  即使没有 provider，等待也应该在 1 秒后干净返回并让 `0x6D` 落值。它没有。
- 不能从这个页面得出"看门狗在 1 秒内复位"，因为复位时间在 exp-17..19 中稳定
  观察到约 35 秒，1 秒远在窗口内。

**仍未排除**：限时睡眠依赖的时钟/唤醒链路在本平台不工作；通知锁被长期持有；
`copyExistingServices()` 在无 provider 时遍历异常；`IOLog` 阻塞。

## 采集异常（记录，不影响结论）

`exp20_run.py` 在 boot 后立刻尝试用同一 USB 句柄抓页，遇到
`USBError: [Errno 13] Access denied`，这是因为设备正在复位、接口未重新可声明。
按 RUN-PLAN 第 4 步，改用独立进程 `exp20_capture.py` 等待重新枚举后抓页，
一次成功，页面 69,632 B。boot 本身只下发一次，未重试。

## 下一步（待独立裁决后执行）

exp-21 建议把"压缩超时"改为"完全跳过该等待"：在 `XNU_Y35A_A53` 下直接令
`service = NULL` 并跳过整个 if/else（含 `IOLog("!BSD\n")`），在块后加 `0x72`。
若 `0x72`、`0x6D` 落值而 `0x6E/0x6F/0x70` 有进展，就证明卡点在等待内部而非其
后继；若 `0x72` 仍为空，则卡点在 `serviceMatching()`/`setObject()`，与等待无关。
