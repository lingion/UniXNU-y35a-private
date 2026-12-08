# RESULT Y35A-EXP-20261208-27

结论：`CONFIRMED_PPI19_MASKED`（独立裁决 `PASS-WITH-CAVEATS`）。`exp-27`
授权的一次 RAM-only `G0+download+boot` 与独立抓页已完成，`.device.lock` 已释放，
`device_run_allowed=false`，全程零持久写。候选页无 `panic(` 或
`Kernel data abort`，保留槽全 0，`0x10008` 读到绑定内核前缀
`ac070b22c2df2616`。

实测彻底证实根因定位：设备在 `enableGic()` 走 GICv2 路径（`0xA2=1`），
`armcpu_timer_intid` 为 `20`（`CNTV` PPI 4）；`prepareGic()` 中
`gicV2().initialize()` 写 `GICD_ICFGR1`（`enableGic()` 读回
`0xAD=0xfffffdff`）只清除了 PPI 20 边沿触发位而保持 PPI 19 为边沿触发
（`0x3`）；`enableGic()` 写 `GICD_ISENABLER0=0x100001`（`0xA7`，开启
PPI 20 与 INTID 0，但 **`ppi19_enabled=0`**）。尽管分发器/CPU 接口
（`0xA8=1`、`0xA9=1`、`0xAA=0xf0`）、PPI 优先级（`0xAE=0x80808080`）、
CPU 目标（`0xB0=0x01010101`）及 CPU 中断使能（`0xB2=0x200`、`0xB3=0x200`，
即 `DAIF`: `D=1, A=0, I=0, F=0`）均已打开，且等待点实测非安全物理定时器
已有更早超期 deadline 滞留触发（`0x8F=5`、`0xB4 < 0x88`，`CNTPCT_EL0 -
CNTP_CVAL_EL0 = +277641` 滴答，物理定时器 PPI 19 已在分发器置位挂起
`0xB6=0x80000`），但因 PPI 19 在 `GICD_ISENABLER0` 中被屏蔽，等待点读回
`GICC_HPPIR=0x3ff`（1023，无有效中断送达 CPU），`ArmCpu::dispatch()` 与
`rtclock_intr()` 从未触发（`0xAB=0`、`0x90=0`、`0x86=0`）。

## 镜像与页面身份

- BOUND plan commit：`829eb7044e86c8134fb67effe8fa7242475bd4e7`，已于上机前推送至
  `origin/codex/unixnu-ci-package-v2`。
- native commit：`c77051a3453f05b0cb532c2c0e90ba672f98911b`
- native run：`47975703174`，artifact `unixnu-kernel-47975703174` id
  `16130097738`，digest `sha256:4c7cf5a05fe5ee4c4f16f8d5e5c0eba18c082dc41ecf7f2d8e7c5ac641efd121`。
- package run：`47977353978`，artifact `y35a-ramboot-47977353978` id
  `16131306312`，digest `sha256:5ea43fbc0c640a3f0f8e7dce5e8c1881b83d147f32c5cf400ba85b0a0f09c1d5`。
- `boot3.img`：`56,137,728` B，SHA-256
  `259d915e3e6e777a2799d8fb0ea5e0ca6a067449de6a85d127c4484e6da3cd1d`。
- `kernel.macho`：`12,903,728` B，SHA-256
  `ac070b22c2df2616883103fcbe52c5dcaa7ea89cc7174148ab8536d968a08b9e`。
- `KERNEL_PREFIX`：`ac070b22c2df2616`。
- baseline：`69,632` B，SHA-256
  `315223cc7083d4de2fd459eeb3ae2325c3b95e6bf1a1792358a43e20307ccf62`（属于
  BOUND 计划允许的 `baseline_allowed` 集合）。
- candidate：`69,632` B，SHA-256
  `1584628b681a3e75739761acc1bce0ab3b95e96f196de2e9c63f119c4a59e910`，
  `0x10008` 读到 `ac070b22c2df2616`。两页 magic 均为 `Y35ACIN2` 与
  `Y35AXNU2`，无 panic 证据。

## 设备过程

设备序列号 `efff9d92`。G0 读到 `product=lk2nd-msm8916`、`version=0.5`、
`unlocked=yes`、`secure=no`、`max-download-size=0x10000000`。接受基线页后
于 1.8 s 完成 `download` 并于 `2026-12-08T03:29:51Z` 执行单次 `boot OKAY`；
`usb-watch.log` 记录 `1.9s` USB 断开、`35.8s` 重新枚举为 `0x18d1:0xd00d`。
独立抓页进程于第 1 次尝试即取得 `69,632` B candidate 页并于
`2026-12-08T03:30:26Z` 释放 `.device.lock`。本轮零持久写，未重试 `boot`。

## 实测槽位读数（`exp27_analyze.py` 解码）

| 槽 | 值（十进制 / 十六进制） | 含义与解释 |
| --- | ---: | --- |
| `0x80` | `128` (`0x80`) | 等待路径入口 |
| `0x81` | `129` (`0x81`) | `assert_wait_deadline()` 返回 |
| `0x82` | `0` | 睡眠解锁分支未越过 `thread_block()` |
| `0x86` | `0` | `rtclock_intr()` 入口计数 |
| `0x88` | `213570498648` (`0x31b9cb3058`) | 等待入口时间戳 |
| `0x89` | `213589698625` (`0x31baf02841`) | 等待 deadline |
| `0x8A` | `0xffffffffffffffff` | `THREAD_WAITING(-1)` |
| `0x8B` | `5` (`0x5`) | assert 后 `CNTP_CTL_EL0`（ENABLE=1, IMASK=0, ISTATUS=1） |
| `0x8C` | `0` | `CNTV_CTL_EL0` disabled |
| `0x8D` | `4294689665` (`0xfffbc381`) | `CNTP_TVAL_EL0`（`-277631` 有符号滴答） |
| `0x8E` | `0` | `latest rtclock timestamp` |
| `0x8F` | `5` (`0x5`) | assert 前 `CNTP_CTL_EL0` |
| `0x90..0x95` | `0` | `ArmCpu::interrupt()` 未进入；未走 GICv3 分支 |
| `0x96..0x9F` | `1,0,1,0,0,0,0,0,1,1` | `ArmCpu` 初始化链与 `enableGic()` 通过 |
| `0xA0` | `654311426` (`0x27000002`) | `exp-27` 构建与到达标记 |
| `0xA1` | `20` (`0x14`) | `armcpu_timer_intid`（虚拟定时器 PPI 4） |
| `0xA2` | `1` (`0x1`) | `gGicV2=1` |
| `0xA3..0xA6` | `0, 0, 0xf0, 0` | `prepareGic()` 后 GICv2 状态 |
| `0xA7` | `1048577` (`0x100001`) | `enableGic()` 后 `GICD_ISENABLER0`（bit 19 为 0，bit 20 为 1） |
| `0xA8` | `1` (`0x1`) | `GICD_CTLR`（Distributor enabled） |
| `0xA9` | `1` (`0x1`) | `GICC_CTLR`（CPU interface enabled） |
| `0xAA` | `240` (`0xf0`) | `GICC_PMR` |
| `0xAB` | `0` | `ArmCpu::dispatch()` 未进入 |
| `0xAC` | `0` | `GICD_IGROUPR0`（NS 只读/写忽略视角） |
| `0xAD` | `4294966783` (`0xfffffdff`) | `GICD_ICFGR1`（PPI 20 电平 bits[9:8]=`0x1`，PPI 19 边沿 bits[7:6]=`0x3`） |
| `0xAE` | `2155905152` (`0x80808080`) | `GICD_IPRIORITYR4`（INTID 16..19 优先级 `0x80`） |
| `0xAF` | `2155905152` (`0x80808080`) | `GICD_IPRIORITYR5`（INTID 20..23 优先级 `0x80`） |
| `0xB0` | `16843009` (`0x1010101`) | `GICD_ITARGETSR4`（全部目标 CPU 0） |
| `0xB1` | `16843009` (`0x1010101`) | `GICD_ITARGETSR5`（全部目标 CPU 0） |
| `0xB2` | `512` (`0x200`) | `enableGic()` 末尾 `DAIF`（`D=1, A=0, I=0, F=0`） |
| `0xB3` | `512` (`0x200`) | 等待点 `DAIF`（`D=1, A=0, I=0, F=0`） |
| `0xB4` | `213570221158` (`0x31b9c6f466`) | 等待点 `CNTP_CVAL_EL0` |
| `0xB5` | `213570498799` (`0x31b9cb30ef`) | 等待点 `CNTPCT_EL0`（`CNTPCT - CVAL = +277641`） |
| `0xB6` | `524288` (`0x80000`) | 等待点 `GICD_ISPENDR0`（`1 << 19`，PPI 19 正在挂起） |
| `0xB7` | `1023` (`0x3ff`) | 等待点 `GICC_HPPIR`（无有效待决中断送达 CPU） |
| `0xB8` | `0` | `GICD_ISACTIVER0` |
| `0xB9` | `240` (`0xf0`) | `GICC_RPR` |

保留槽 `0x83/0x84/0x85/0x87` 与 `0xBA..0xBF` 均为 0。

## 独立裁决

独立只读子代理 `1e0a3723-1fd2-44ba-a069-c1be4640c28a` 复算全部本地文件哈希、
package `29/29`、Mach-O `__TEXT_EXEC` 指令、两页尺寸/magic/前缀/panic 扫描及
`0x80..0xBF` 槽位与位域，裁决结果为 `PASS-WITH-CAVEATS`，确认
`CONFIRMED_PPI19_MASKED` 成立。所附保留意见仅因只读沙箱无网络而无法在线复查
GitHub REST API（本地 closure 全通过）、以及初版 `RESULT.md` 文案细节（已在
本版全部修正并重新纳入 `SHA256SUMS`）。

## 下一步

进入 `exp-28`：在 `GicV2.h` 与 `ArmCpu.cpp` 将 GICv2 路径的非安全物理定时器从
virtual PPI 20（`armcpuVirtualTimerInterrupt`）切为非安全物理定时器 PPI 19
（`armcpuPhysicalTimerInterrupt` 解析 `/timer` `cells[3..5]`，在
`GICD_ICFGR1` 清除 PPI 19 的边沿触发位、在 `GICD_ISENABLER0` 开启位 19，并确认
`ArmCpu::interrupt()` 对 INTID 19 调度 `rtclock_intr(0)`；同步拆分触及路径
中内联汇编里的 `; isb`），经 CI、门禁与新 BOUND 计划上机验证定时器中断恢复。

## HACK

`HACK(Y35A-PHASE-A)-armcpu-exp27-irq-probe-0xA0-0xB9` 继续保持登记，将在 Phase B 与前序探针一并清理。
