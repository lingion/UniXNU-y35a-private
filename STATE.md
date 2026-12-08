# UniXNU Y35A 状态

更新时间：2026-12-08T11:39:00+08:00。`device_run_allowed=false`；已上机
二十七次，`.device.lock` 已释放，零持久写。D1、D2、D3 均 `NOT_MET`。

## 环境事实（已实测）

- 一切编译、单测、源码应用与静态检查均在 GitHub Actions 执行；本机仅存放
  工作树与 `/Volumes/Mobile/UniXNU-build/artifacts/` 产物。
- 连接设备 `efff9d92` 处于 `fastboot`（`lk2nd-msm8916`）。

## exp-27 独立裁决与 LEARN

- `1e0a3723` 独立只读裁决为 `PASS-WITH-CAVEATS`，主结论 `CONFIRMED_PPI19_MASKED`
  成立（内核前缀 `ac070b22c2df2616`，BOUND plan `829eb70`，无 panic，保留槽全 0）。
- 实测 `0xA2=1`、`0xA1=20`，`GICD_ISENABLER0=0x100001`（位 19 被屏蔽），
  `GICD_ICFGR1=0xfffffdff`（PPI 19 保持边沿触发 `0x3`）；`DAIF=0x200`（`I=0`）
  且 `CNTPCT > CNTP_CVAL`（`+277641`）、`GICD_ISPENDR0=0x80000`（PPI 19 已挂起），
  `GICC_HPPIR=0x3ff`、`ArmCpu::dispatch=0`、`rtclock_intr=0`。

## 下一动作

进入 `exp-28`（DESIGN/SOURCE）：编写 order 33 补丁修复 `GicV2.h`/`ArmCpu.cpp`
GICv2 非安全物理定时器 PPI 19 配置与分发（含电平触发、`ISENABLER0` 使能与内联汇编
`; isb` 拆分），提交推送触发 Actions 构建与门禁。

## 禁止
flash、erase、GPT、RPMB、eFuse、relock、adb 数据操作、第二次 boot、
`oem debug readq >= 0xa0000000`、覆盖备份/LKG/账本。
