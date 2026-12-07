# RESULT Y35A-EXP-20261208-25

结论：`ROUTE_NOT_REACHED`（独立裁决 `PASS-WITH-CAVEATS`）。exp-25 授权的一次
`G0+download+boot` 已完成，候选页无 panic，六个新增 ArmCpu/GIC 观测槽全部
为 0。boot-args 不含 `armcpu-skip-gic`，所以 `0x90=0` 证明没有 IRQ 通过
`ArmCpu::interrupt()` 的 skip 检查并到达计数点。`0x95=0` 只说明没有留下
非零 ISENABLER0 回读，不能单独区分"未到达"与"到达但回读为 0"。四个待验证
假设是驱动未启动、skip 设置、GIC 准备失败或 CPU 发布失败。
`device_run_allowed=false`，`.device.lock` 已释放。

## 镜像与页面身份

- BOUND plan commit：`72234ca7d0147ba50cad7afaa58faf342a57bfab`，已推送 origin。
- native run：`47879446244`，head
  `5926b80b40acfb2627fd77690efa27a307d01c83`，artifact id `16086729498`。
- package run：`47883658838`，head 同上，artifact id `16089487246`。
- `boot3.img`：56,137,728 B，SHA-256
  `514285aedf3dd36ae3310f3dc1ec551bab8b00b70318185ed3d52431120080be`。
- `kernel.macho`：12,903,472 B，SHA-256
  `d446098345e9011198412a4522a47983a628900deb5b7c8bd73bb7fb107a77a6`。
- `KERNEL_PREFIX`：`d446098345e90111`，即 SHA-256 前 8 字节。
- baseline：69,632 B，SHA-256
  `e57dc198c8fc51b0c05819046a1e3481dbd3879fd6f941392e80585c61084ff5`，属于
  BOUND 计划允许的 exp-24 候选页。
- candidate：69,632 B，SHA-256
  `ed3539e5637368bbc90dc618344923fe1c46bb050972e71ddb773a802056f6ae`。
  `0x10008` 读到 `d446098345e90111`，与绑定内核一致。
- 两页均无 `panic(`、`Kernel data abort` 或裸串 `panic`。

## 设备过程

设备 serial `efff9d92`。G0 读到 `lk2nd-msm8916`、version `0.5`、unlocked
`yes`、secure `no`、max-download-size `0x10000000`。基线页接受后，
`download` 于 1.8 s 返回 `OKAY`，`boot` 于 `2026-12-07T18:14:12Z` 返回
`OKAY`。随后由独立抓页进程重枚举，candidate SHA 绑定成功后释放
`.device.lock`。`usb-watch.log` 记录了设备消失，不是本轮判决的主要依据。

## 槽位读数

| 槽 | candidate | 含义 |
| --- | ---: | --- |
| `0x80` | `0x80` | exp-24 定时器等待入口标记 |
| `0x81` | `0x81` | `assert_wait_deadline()` 返回标记 |
| `0x82` | 0 | 解锁/睡眠分支后的标记未落 |
| `0x86` | 0 | `rtclock_intr()` 入口计数为 0 |
| `0x88` | `0x240c1c0192` | 等待入口时间 |
| `0x89` | `0x240d40f977` | deadline 参数 |
| `0x8A` | `0xffffffffffffffff` | `THREAD_WAITING(-1)` |
| `0x90` | 0 | `ArmCpu::interrupt()` 未进入 |
| `0x91` | 0 | 没有 INTID 被记录 |
| `0x92` | 0 | 配置 timer INTID 命中为 0 |
| `0x93` | 0 | 物理 PPI 30 命中为 0 |
| `0x94` | 0 | unexpected architectural IRQ 计数为 0 |
| `0x95` | 0 | 控制流未到达 redistributor `ISENABLER0` store/readback |

保留槽 `0x83/0x84/0x85/0x87` 均为 0。`0x8B=139`、`0x8C=140`、`0x8D=141`、
`0x8F=143` 是 order29 槽号常量，不是 exp-24 的坏 `mrs` 输出，也不是寄存器
读数。analyzer 因此输出 `RESERVED_SLOT_VIOLATION`；RUN-PLAN 把 `0x80..0x8F`
定义为已提交 exp-24 探针，本轮判决不依赖这四槽，所以归类差异不改结论。

## 静态反汇编核对

`/tmp/exp25.disasm` 已确认 `__ZN6ArmCpu9enableGicEv` 与
`__ZN6ArmCpu9interruptEv` 符号存在；`ArmCpu::interrupt()` 起点
`fffffff007659030`，PPI 30 分支调用 `_rtclock_intr` 的位置是
`fffffff0076591d4`。`0x95` 的地址偏移可能被编译器折叠进寄存器计算，按立即数
grep 不能证明 store 位置；该点只作为符号级事实，不做强定位断言。

## 判定与根因边界

固定优先级读法得到 `R0`：`0x90=0`，无 IRQ 到达 `ArmCpu::interrupt()`。
同时 `0x95=0` 说明新的 GIC 初始化代码没有执行到最后一个新增观测点。可能根因
只收窄为以下离线可测分支：

1. `ArmCpu::start()` 未执行或早退（待 exp-26 验证）；
2. `skipGic` 被设置；
3. `prepareGic()` 在 `mapGic()`、`initDistributor()` 或
   `wakeRedistributor()` 返回 false；
4. `IOCPU::start(provider)` 在 `prepareGic()` 后、`initCPU(true)` 前失败。

exp-24 的等待线程继续永久等待、`0x86=0`，与 R0 相容，但不能由本轮区分路由
失败和等待语义本身。物理结论仍然是 timer IRQ 未投递到 `rtclock_intr()`。

## 探针缺陷更正

原 analyzer 把 `KERNEL_PREFIX` 当成 18 个 hex 字符读取，导致一次身份门禁误报。
正确宽度是 8 字节，即 16 个 hex 字符 `d446098345e90111`。当前 analyzer 已按
此修正，并在本地重新通过两页身份、槽位和保留槽检查。该缺陷已追加
`docs/sop/LESSONS.md`。bound RUN-PLAN 和 `exp25-binding.json` 保留 9 字节旧
字符串，按不可改历史记录；执行身份门禁以 8 字节修正值为准。采集页 magic 是
`Y35AXNU2`；`Y35AXNU1` 在 `boot3.img + 0xa68`。

## 下一步

exp-26 用只写探针覆盖 `ArmCpu::start()` 入口、skip 判定、`prepareGic()` 入口、
每条 false 返回路径、`mapGic()` 关键失败点、`IOCPU::start()` 前后和
`enableGic()` 入口。同时保留 `0x90..0x95`，修复 exp-24 `mrs` 输出复用，使
`0x8B/0x8C/0x8D/0x8F` 真正记录 CNTP/CNTV。最终 CI 内核必须反汇编确认新槽
立即数唯一命中，且每条 `mrs` 真实存在。

## HACK

`HACK(Y35A-PHASE-A)-armcpu-gic-route-probe-0x90-0x95` 保持登记。exp-26 继续用
只写初始化路径探针定位未到达原因；确认真实中断和定时器语义后，与
exp-20..25 探针一起在 Phase B 删除。
