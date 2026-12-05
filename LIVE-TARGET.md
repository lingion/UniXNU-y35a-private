# UniXNU 实时目标

更新时间：2026-12-06T06:10:00Z。唯一目标仍是让 iOS 12.4.1 在 vivo Y35A 真机启动并可交互。D1、D2、D3 均 NOT_MET。

## 当前阶段：XNU 已过早期引导，停在 PE_init_iokit 内部的普通顺序缺陷

已上机八次，全部 RAM-only、零持久写。最近一次 `Y35A-EXP-20261206-08`：

- `cpu_machine_idle_init(TRUE)` 首次返回，slot 3 落值，slot 4 到 slot 21 逐条落值（`PE_init_platform` 直至 `bsd_early_init`）。
- slot 22（`PE_init_iokit` 返回之后）缺失。
- 同一页读到真实 panic：`panic(cpu 0 caller 0xfffffff007246e04): "Invalid mutex 0xfffffff0077a8700"`。

调用栈已对内核 `b216f505` 符号表解析：

```
_lck_mtx_unlock+0x34            <- panic
_bdevsw_add+0xec
IOMediaBSDClientGlobals ctor +0xa0
OSRuntimeCallStructorsInSection
_OSRuntimeInitializeCPP+0xd0
_OSlibkernInit+0x28
_StartIOKit+0xd0
_PE_init_iokit+0x364
_kernel_bootstrap_thread+0x268
```

`0xfffffff0077a8700` = `_devsw_lock_list_mtx`。

## 根因（源码已核对，非推断）

`iokit/Kernel/IOStartIOKit.cpp:152-155`（xnu-4903.270.47，commit `494ffe1`）顺序是
`IOLibInit(); OSlibkernInit(); devsw_init();`。

`libkern/c++/OSRuntime.cpp:214` 让 `OSlibkernInit()` 执行全部内建 C++ 静态构造。
其中 `IOMediaBSDClientGlobals::IOMediaBSDClientGlobals()`（IOStorageFamily
`IOMediaBSDClient.cpp:3917`）第一件实质工作是 `devsw_add(...)`，而
`devsw_add()`（`bsd/kern/bsd_stubs.c:172`）立刻 `lck_mtx_lock_spin(&devsw_lock_list_mtx)`；
该互斥量要到 `devsw_init()`（`bsd/kern/bsd_stubs.c:424`）才 `lck_mtx_init`。

Apple 上 IOStorageFamily 作为 kext 在 `devsw_init()` 之后加载，所以不炸；本项目把
IOStorageFamily 静态链接进内核，构造函数提前进入 `OSlibkernInit()` 作用域。

## 唯一目标（exp-09）

消除该顺序缺陷，让 slot 22 落值。离线部分已完成：补丁 order 15
`patches/xnu/native-y35a-devsw-order-v1.patch`（SHA `c271efab`），在
`XNU_Y35A_A53` 下把 `devsw_init()` 前移到 `OSlibkernInit()` 之前并去掉原来那句，
manifest 与 provenance 已绑定，叠加在 order 0..14 上干净应用，测试结果与改动前完全一致。
`devsw_init()` 不幂等，所以两条分支各调用一次。剩余：native build、package、单次上机。

## 验收判据（可直接从现有通道读出）

- `0xF0B0` 读 `0x16`。
- `0x74` 起的文本不再含 `Invalid mutex`。

## 禁止事项

- 不改 Xcode、模拟器、任何本地编译依赖的存放位置。编译在本地盘，产物生成后立刻搬到 `/Volumes/Mobile/UniXNU-build/`。
- 不搬、不删用户自己的 `/tmp` 目录（`/tmp/sysimg`、`/tmp/ipsw7`、`/tmp/com.apple.mobileassetd`、`/tmp/aws-quick-real-test`、`/tmp/bb.b64`、`/tmp/legacy-debs`）。
- 设备操作只在主线程，锁 + 已提交 RUN-PLAN + G0，零持久写。
- 禁 flash / erase / GPT / RPMB / eFuse / relock；禁 `oem debug readq >= 0xa0000000`。
- 本机编译结果只能作为加速诊断，不替代 CI 证据。

## 运行纪律

- push 由主线程统一负责；设备动作仍受 RUN-PLAN/G0 与 `device_run_allowed=false` 约束。
- push 由主线程统一负责；每次推送后核对 `origin/codex/unixnu-ci-package-v2` 与本地 HEAD 一致。
