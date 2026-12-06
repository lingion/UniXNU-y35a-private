# UniXNU 实时目标

更新时间：2026-12-06T07:30:00Z。唯一目标仍是让 iOS 12.4.1 在 vivo Y35A 真机启动并可交互。D1、D2、D3 均 NOT_MET。

## 当前阶段：XNU 已过 PE_init_iokit，停在 IOService 匹配找不到平台专家

已上机九次，全部 RAM-only、零持久写。最近一次 `Y35A-EXP-20261206-09`：

- slot 22 首次落值 `0x16`，`Invalid mutex` 消失，`0x10008` 读到本内核哈希前缀
  `5e03eda9ec7dbf3a`，三条判据全部通过。
- 新的 panic 来自配置线程的普通服务匹配：
  `panic(cpu 0 caller 0xfffffff00765605c): "Unable to find driver for this platform: \"vivo,pd1502a\"."`

调用栈已对内核 `5e03eda9` 符号表解析：

```
IOPanicPlatform::start(IOService*) +0x40   <- panic
IOService::startCandidate(IOService*) +0x88
IOService::probeCandidates(OSOrderedSet*) +0x95c
IOService::doServiceMatch(unsigned int) +0x2bc
_IOConfigThread::main(void*, int) +0x1ac
```

## 根因（源码与二进制均已核对，非推断）

`iokit/KernelConfigTables.cpp` 已经写了 `ArmDTPlatform` 人格：
`IOProviderClass = IOPlatformExpertDevice`、`IONameMatch = 'device-tree'`、
score 5000；同时最后一条是 score 0 的 `IOPanicPlatform`。本包设备树根节点名正好是
`device-tree`，所以本该由 `ArmDTPlatform` 应答。

但 `ArmDTPlatform` 和 `ArmCpu` 在这个内核里根本不存在：`llvm-nm -n kernel.macho`
两个类名都是零符号，`strings` 里只有配置表那两条字面量。原因是
`scripts/ci/run_native_build.py` 只把 manifest 的
`--y35a-a53 --phase-a-amfi --y35a-storage-fallback` 传给
`scripts/build-xnu-4903-native.py`，而这个脚本没有任何 Arm archive 构建或
force-load 步骤；那套机制只存在于旧的 `scripts/build-xnu-4k-baseline.sh` 路径里
（`XNU_ARM_DT_PLATFORM`、`XNU_ARMCPU`）。`drivers/ArmDTPlatform` 和
`drivers/ArmCpu` 在本工作树也没有 checkout。

于是匹配器只剩 `IOPanicPlatform`，而它就是专门用来 panic 的。

## 唯一目标（exp-10）

把配置表已经点名的平台专家真正发布出来：用 4903 补丁构建 `ArmDTPlatform`，
连同 `ArmCpu` 一起 force-load 进 native 链接，然后单次 RAM-only 上机。
在 CI 与设备都同意之前，这一步视为未验证。

## 验收判据（可直接从现有通道读出）

- `0xF0B0` 读 `0x16`（保持）。
- `0x74` 起的文本不含 `Unable to find driver for this platform`。
- `0x74` 起给出新的停止点或前进证据。

## 禁止事项

- 不改 Xcode、模拟器、任何本地编译依赖的存放位置。编译在本地盘，产物生成后立刻搬到 `/Volumes/Mobile/UniXNU-build/`。
- 不搬、不删用户自己的 `/tmp` 目录（`/tmp/sysimg`、`/tmp/ipsw7`、`/tmp/com.apple.mobileassetd`、`/tmp/aws-quick-real-test`、`/tmp/bb.b64`、`/tmp/legacy-debs`）。
- 设备操作只在主线程，锁 + 已提交 RUN-PLAN + G0，零持久写。
- 禁 flash / erase / GPT / RPMB / eFuse / relock；禁 `oem debug readq >= 0xa0000000`。
- 本机编译结果只能作为加速诊断，不替代 CI 证据。

## 运行纪律

- push 由主线程统一负责；每次推送后核对 `origin/codex/unixnu-ci-package-v2` 与本地 HEAD 一致。
- 设备动作仍受 RUN-PLAN/G0 与 `device_run_allowed=false` 约束。
