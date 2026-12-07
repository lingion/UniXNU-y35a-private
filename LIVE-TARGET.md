# UniXNU 实时目标

更新时间：2026-12-07T04:20:00Z。唯一目标仍是让 iOS 12.4.1 在 vivo Y35A 真机启动
并可交互。D1、D2、D3 均 NOT_MET。

## 当前阶段：exp-22 已上机，停点收窄到 1 秒定时睡眠

exp-22 单次上机完成。绑定 native `47743097435`、package `47745355488`，head
`cbb0c27`；`boot3.img` `7e3eb931`、`kernel.macho` `5a38a388`、28 补丁，末位
`native-y35a-giobsd-wait-inner-probe-v1.patch` `66d5105d`。

槽位：`0x74`、`0x75`、`0x76` 落；`0x77`、`0x78`、`0x79`、`0x7A` 空；
`0x71`/`0x73` 落，`0x72` 空，`0x6D` 空。候选页 `872c097e`。整页无
`panic(`、无 `Kernel data abort`。boot 到设备重新枚举约 34 s。

结论（R4）：通知锁已获得，`copyExistingServices()` 已返回空，
`setNotification()` 已返回，存储序列停在 `0x77` 之前。页面单独只到 R4
两义；“返回非空且停在 `SLEEPNOTIFYTO`”是页面加反汇编的联合推断，依据是
`_IORecursiveLockUnlock` 在二进制里没有睡眠路径（另一解释是返回空停在
第一次 `UNLOCKNOTIFY` 内）。`0x77` 的 store 在 `0xfffffff007624bb4`，位于
`_IORecursiveLockSleepDeadline` 的 `bl` 返回之后。约 34 s 是 usb-watch
记录的重新枚举间隔，不是精确复位时刻。exp-22 boot 时已提交的 run plan
仍是 DESIGN-ONLY，BOUND 版本在 boot 后约 13.5 分钟才提交，本轮记为程序
门禁违规；exp-23 必须先提交 BOUND 计划再上机。

## 下一步：exp-23 验证定时唤醒

在 `IORecursiveLockSleepDeadline` 前后加槽位，并在同一 boot 内用
`mach_absolute_time()` 忙等对照，区分时间基冻结、deadline 计算错误和定时器
中断不投递。先离线设计、构建、审查，再单次上机。设备命令仍然只在已提交
RUN-PLAN、G0 PASS 和 `.device.lock` 存在时执行。

## 禁止
flash、erase、GPT、RPMB、eFuse、relock、adb 数据操作、第二次 boot、
`oem debug readq >= 0xa0000000`、删除或覆盖备份/LKG/账本。
