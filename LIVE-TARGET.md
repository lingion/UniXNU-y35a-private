# UniXNU 实时目标

更新时间：2026-12-08T04:05:00+08:00。唯一目标仍是让 iOS 12.4.1 在 vivo
Y35A 真机启动并可交互。D1、D2、D3 均 NOT_MET。

## 当前阶段：exp-26 已独立裁决，准备 exp-27 离线探针

exp-26 已完成 BOUND 计划授权的一次 `G0+download+boot`。native run
`47893970778` 与 package run `47896670848` 均在 `ea91a847…` 成功。BOUND
plan commit 是 `97b7e610…`。`boot3.img` SHA `c9fd7e16…`，`kernel.macho`
SHA `094b1c50…`，候选页 SHA
`315223cc7083d4de2fd459eeb3ae2325c3b95e6bf1a1792358a43e20307ccf62`，
内核前缀一致，无 panic。初始化链全部成功：`0x96=1`、`0x97=0`、
`0x98=1`、`0x99=0`、`0x9A..0x9D=0`、`0x9E=1`、`0x9F=1`；但
`0x90..0x95=0`、`0x86=0`，判定 `GIC_INIT_OK_NO_IRQ_DISPATCH`。独立裁决
`PASS-WITH-CAVEATS`。`device_run_allowed=false`；`.device.lock` 已释放。

exp-27 必须继续区分 `enableGic()` 之后的中断未投递：GIC distributor /
redistributor timer enable、CPU interface enable、PPI target/priority/
group、PSTATE mask、CNTP_CVAL 与 pending 状态。先做只写观测探针，不改
驱动语义；新槽优先使用 `0xA0` 以后。

exp-24 已完成 BOUND 计划授权的一次 `G0+download+boot`。候选页
`e57dc198c8fc51b0c05819046a1e3481dbd3879fd6f941392e80585c61084ff5` 的内核前缀
`bd535d06165e8d72` 与绑定镜像一致；保留槽全空，页面无 panic。`0x86` 为 0，
判定 `T0`：整机启动期间 `rtclock_intr()` 从未执行。`0x80`、`0x81` 落，
`0x8A=-1`（`THREAD_WAITING`），`0x82` 与 `0x7F` 空；停点收窄为线程已进入
解锁/`thread_block()` 等待路径并永久睡眠，唤醒依赖的通用定时器中断未投递。
`device_run_allowed=false`；`.device.lock` 已释放。

exp-25 的早期路由控制流假设已被 exp-26 排除。exp-26 已确认
`0x8B=5`、`0x8C=0`、`0x8D=4294692004`、`0x8F=5`，反汇编存在四条目标
`mrs`；analyzer 缺陷已修正并纳入最终 evidence closure。

## exp-25 BOUND 镜像（已完成）

绑定 native run `47879446244`（artifact id `16086729498`）与 package run
`47883658838`（artifact id `16089487246`），两者 head
`5926b80b40acfb2627fd77690efa27a307d01c83`，conclusion `success`。
`boot3.img` 56,137,728 B `514285ae…`，`kernel.macho` 12,903,472 B
`d446098345e9011198…`，`KERNEL_PREFIX=d446098345e90111`。BOUND 计划在 boot
之前提交并推送。

## exp-24 历史结论

绑定 native run `47828253307`（artifact id `16063054193`，digest
`sha256:3ffed0ab…`）与 package run `47830306968`（artifact id `16064409987`），
两者 head 均为 `d9474215bf3b3b226e0efc60c7f060c3200287cc`，conclusion
`success`。zip SHA-256 `c9f7db9e…` 与 CI digest 逐字节一致，解包 29/29 `OK`。
`boot3.img` 56,111,104 B `d0f9d2d622739edd…`，`kernel.macho` 12,876,224 B
`bd535d06165e8d72…`，`KERNEL_PREFIX=bd535d06165e8d72`，内核逐字节内嵌于
`boot3.img+0xe270`。30 补丁链末位 order 29 `8058fa29…`，三处 provenance SHA
实测一致。BOUND 计划在 boot 之前提交并推送。

exp-24 候选页 `e57dc198…`，`0x86=0`，判定 T0：`rtclock_intr()` 从未执行。
exp-23 候选页 `9b5b12d7`；`0x7B` 落，`0x7C..0x7F` 全空。两级探针把停点收窄到
永久等待且定时器中断未投递。exp-25 的新路由控制流更早停住。

order 29 定义了标记槽 `0x80/0x81/0x82`、寄存器槽 `0x8B/0x8C/0x8D/0x8F`、
入口值槽 `0x88/0x89/0x8A`、arming 值槽 `0x8F` 和无守卫 tick 槽 `0x86/0x8E`。
实际命中固定优先级最高项 T0。`0x8B/0x8C/0x8D/0x8F` 是探针缺陷值，不参与
T0 判决。

## 禁止

flash、erase、GPT、RPMB、eFuse、relock、adb 数据操作、第二次 boot、
`oem debug readq >= 0xa0000000`、删除或覆盖备份/LKG/账本。
