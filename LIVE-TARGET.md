# UniXNU 实时目标

更新时间：2026-12-07T02:14:00Z。唯一目标仍是让 iOS 12.4.1 在 vivo Y35A 真机启动
并可交互。D1、D2、D3 均 NOT_MET。

## 当前阶段：exp-21 已上机，gIOBSD 等待函数确认未返回

exp-21 单次上机完成。绑定 native `47731995603`、package `47732883750`，head
`1234841`；`boot3.img` `69a0963b`、`kernel.macho` `89e4f262`、27 补丁，末位
`native-y35a-giobsd-return-probe-v1.patch` `d1b9394d`。

槽位：`0x73` 落、`0x71` 落、`0x72` 空、`0x6D` 空，`0x6E/0x6F/0x70` 空，
`0x66/0x67/0x68` 空。候选页 `f2973839`。整页无 `panic(`、无
`Kernel data abort`、无 `!BSD`。boot 到设备重新枚举约 35.3 s。

结论：`waitForMatchingService()` 在 1 秒上限下 35 秒内没有返回。停点在该函数
返回之前的内部：`LOCKWRITENOTIFY()`、`copyExistingServices()`、
`setNotification()`、`SLEEPNOTIFYTO()`、`notify->remove()`/`wait()`，或在
返回前被看门狗复位。exp-20 关于“超时后卡在 release/IOLog”的分支已排除。

## 下一步：exp-22 函数内插桩

唯一变量改为在 `IOService::waitForMatchingService()` 内部加里程碑，开关只在
`XNU_Y35A_A53` 目标构建生效，非目标构建自动失效。先离线设计、构建、审查，
再单次上机。设备命令仍然只在已提交 RUN-PLAN、G0 PASS 和 `.device.lock`
存在时执行。

## 禁止
flash、erase、GPT、RPMB、eFuse、relock、adb 数据操作、第二次 boot、
`oem debug readq >= 0xa0000000`、删除或覆盖备份/LKG/账本。
