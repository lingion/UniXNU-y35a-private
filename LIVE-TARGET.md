# UniXNU 实时目标

更新时间：2026-12-08T00:35:00+08:00。唯一目标仍是让 iOS 12.4.1 在 vivo Y35A
真机启动并可交互。D1、D2、D3 均 NOT_MET。

## 当前阶段：exp-24 已上机，判为 T0；准备 exp-25

exp-24 已完成 BOUND 计划授权的一次 `G0+download+boot`。候选页
`e57dc198c8fc51b0c05819046a1e3481dbd3879fd6f941392e80585c61084ff5` 的内核前缀
`bd535d06165e8d72` 与绑定镜像一致；保留槽全空，页面无 panic。`0x86` 为 0，
判定 `T0`：整机启动期间 `rtclock_intr()` 从未执行。`0x80`、`0x81` 落，
`0x8A=-1`（`THREAD_WAITING`），`0x82` 与 `0x7F` 空；停点收窄为线程已进入
解锁/`thread_block()` 等待路径并永久睡眠，唤醒依赖的通用定时器中断未投递。
`device_run_allowed=false`；`.device.lock` 已释放。

exp-25 必须同时修两个已证实缺陷：(1) ArmCpu/GIC 定时器中断路由未到
`rtclock_intr()`，区分 INTID 27、物理 PPI 30 与虚拟 PPI 20；(2) 内联汇编
`mrs` 输出被编译器复用，`0x8B/0x8C/0x8D/0x8F` 记录的是线程指针，不是
CNTP/CNTV 寄存器值。新内核反汇编必须在目标函数内确认真实 `mrs`。

## exp-24 BOUND 镜像（已完成）

绑定 native run `47828253307`（artifact id `16063054193`，digest
`sha256:3ffed0ab…`）与 package run `47830306968`（artifact id `16064409987`），
两者 head 均为 `d9474215bf3b3b226e0efc60c7f060c3200287cc`，conclusion
`success`。zip SHA-256 `c9f7db9e…` 与 CI digest 逐字节一致，解包 29/29 `OK`。
`boot3.img` 56,111,104 B `d0f9d2d622739edd…`，`kernel.macho` 12,876,224 B
`bd535d06165e8d72…`，`KERNEL_PREFIX=bd535d06165e8d72`，内核逐字节内嵌于
`boot3.img+0xe270`。30 补丁链末位 order 29 `8058fa29…`，三处 provenance SHA
实测一致。BOUND 计划在 boot 之前提交并推送。

## exp-23 历史结论

exp-23 候选页 `9b5b12d7`；`0x7B` 落，`0x7C..0x7F` 全空。页面当时只能证明到达
`lck_mtx_sleep_deadline()` 前的 store，不能证明调用已发生或一定未返回。
exp-24 用 `0x80/0x81/0x8A/0x82/0x86/0x7F` 把这条链补齐并收窄停点。

## exp-24 历史判读

order 29 定义了标记槽 `0x80/0x81/0x82`、寄存器槽 `0x8B/0x8C/0x8D/0x8F`、
入口值槽 `0x88/0x89/0x8A`、arming 值槽 `0x8F` 和无守卫 tick 槽 `0x86/0x8E`。
实际命中固定优先级最高项 T0。`0x8B/0x8C/0x8D/0x8F` 是探针缺陷值，不参与
T0 判决。

## 禁止

flash、erase、GPT、RPMB、eFuse、relock、adb 数据操作、第二次 boot、
`oem debug readq >= 0xa0000000`、删除或覆盖备份/LKG/账本。
