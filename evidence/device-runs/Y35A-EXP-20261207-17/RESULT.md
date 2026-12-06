# Y35A-EXP-20261207-17 上机结果

- 执行：主线程，单次 boot，RAM-only，零持久写。锁于 `2026-12-06T21:35:18Z`
  创建、`2026-12-06T21:36:24Z` 释放。
- 序列号：`efff9d92`。

> 更正（2026-12-07，独立裁决后）：本文件的“整页 `0x0..0x1000` 全零”不成立——该区间有 23 个非零字节，位于 `[0x100,0x118)`，以 ASCII `Y35ACIN2` 开头；“H1 成立”也应收窄为“NULL 分支执行、AES 调度被跳过、原 data abort 消失”，不能推出 `tcp_init()` 已返回。以 `VERDICT.md` 与账本的 SUPERSEDES 段为准。

## 产物

| 项 | 值 |
| --- | --- |
| native run | `47702151354`（headSha `924b068`），artifact `16009649418` |
| package run | `47703332975`，artifact `16010855958` |
| `boot3.img` | 56,094,720 B，`7852b07960758df0326f548761567c33d5e7d0302fb68ae03f666a286a4ea852` |
| `kernel.macho` | 12,859,592 B，`81e002478bdd3f7b0b78d7edff6f412c6e5e77ddea0e58f0da258acf75254cd8` |
| 补丁 | 23 个，末位 `native-y35a-tfo-crypto-guard-v1.patch` `3af5d914` |

## G0

`product lk2nd-msm8916`、`version 0.5`、`unlocked yes`、`secure no`、
`max-download-size 0x10000000`、`serialno efff9d92`、
layout `ramdisk=0x85700000 tags=0x85800000`。全部通过后才会 `download`。

## 基线

`download` 前读取的页 SHA-256 为
`4fc565d3201e7901fdc8e9e267b021e17e79711e98576131c8dc6c82e9a0d28a`，
正是 exp-16 的候选页，属于 RUN-PLAN 列出的允许值。

## 时序

- `21:35:22Z` 发出 `download` + `boot`，均返回 `OKAY`。
- 设备随后从 fastboot 消失，`21:35:57Z` 重新以 fastboot 枚举（约 35 s），
  与 APCS 看门狗复位窗口一致。
- 新进程读取 `oem y35a panic` + `get_staged`，一次成功，69632 B。

## 候选页

- SHA-256 `357951fb3e0a53bfc26d074ccd275bf58028b4b536fb1ff3ab6d77955ac3e174`。

| slot | offset | 值 | 判定 |
| --- | --- | --- | --- |
| `0x41`..`0x4C` | `0xF208`..`0xF260` | 各自索引 | 与 exp-15 一致，未被破坏 |
| `0x50` | `0xF280` | `0x50` | 保持 |
| `0x51` | `0xF288` | `0x51` | 保持 |
| `0x52` | `0xF290` | `0x52` | 保持 |
| `0x53` | `0xF298` | 0 | 空 |
| `0x54` | `0xF2A0` | 0 | 空 |
| `0x55` | `0xF2A8` | `0x55` | 本实验唯一新证据：NULL provider 分支被执行 |
| `0x56` | `0xF2B0` | 0 | 空，provider 确实不存在 |
| `0x57` | `0xF2B8` | 0 | 空，密钥调度未执行 |
| `0x10008` | `0x10008` | `81e002478bdd3f7b` | 与内核 SHA-256 前 8 字节一致 |

## 判读

- H1 成立：守卫分支按设计执行，AES 密钥调度被跳过。
- 整页 `0x0..0x1000` 全零：本次 boot 没有写下任何 panic 文本，
  即不再出现 `pc 0xfffffff00760e2c0` 的 kernel data abort。
- 设备在 boot 后约 35 s 被看门狗复位，说明内核在更后面的位置停住或空转；
  具体停在哪个子系统尚不知道。

## 未取得 / 局限

- 没有记录 boot 期间的 USB 枚举，无法证明是否进入 launchd 之前的 iOS 阶段。
- 单次 boot，无 nonce，无法复核“只启动一次”的过程性证据。
- 候选页是在看门狗复位后由新进程读取的，不能排除复位写入了额外状态。
