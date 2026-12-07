# UniXNU Y35A 状态

更新时间：2026-12-07T00:55:00Z。`device_run_allowed=false`（exp-20 已用完）；
D1、D2、D3 均 `NOT_MET`。已上机二十次，零持久写，`.device.lock` 已释放。

## 环境事实（已实测）
- Xcode 在内置盘 `/Applications/Xcode.app`（25.0 GB，`dev=16777220`，与
  `/System/Volumes/Data` 同设备），`xcode-select -p` 指向它，`DEVELOPER_DIR`
  为空；`/Volumes/Mobile` 下无 `Xcode*.app`；本机不编译 XNU，
  build/link/package 只走 GitHub Actions。
- 编译产物在 `/Volumes/Mobile/UniXNU-build`（artifacts 9.6 GB + local-archive 23 GB）；
  内盘本项目只剩工作树 92 MB。`/private/tmp` 已清掉 3.4 GB 本项目解包残留。

## 独立裁决
exp-14 INCONCLUSIVE。exp-15/16/17/18/19 均 PASS-WITH-CAVEATS。exp-19 的裁决
把结论降级为观测边界：到达 `IOFindBSDRoot()` 入口，未到达 `0x6D`；30 秒等待
只是最可能停点，等待前置锁、`copyExistingServices`、`setNotification`、
`IOLog` 阻塞、30 秒内复位都产生同一页面。

## 当前启动状态
exp-17 镜像 `boot3 7852b079`、内核 `81e00247`：越过 AES，35 s 看门狗复位。
exp-18 镜像 `boot3 90fdde5a`、内核 `be4d3e0a`：卡点在 `bsd_autoconf()` 之后、
`setconf()` 返回之前。

## 唯一目标（exp-19 已上机，判读完成）
exp-19 镜像 `boot3 a0f66b8f`、内核 `76f5f465`、25 补丁；候选页 `1cfbcc4b`。
`0x65`（挂载循环入口）、`0x6C`（`IOFindBSDRoot()` 入口）落值；`0x6D`
（30 s `gIOResources/gIOBSD` 等待之后）为空；`0x6E/0x6F/0x70` 全空；
内核侧 `0x66/0x67/0x68` 全空；整页无 panic 文本。

判读：本平台没有 `gIOResources/gIOBSD` 匹配服务，`IOFindBSDRoot()` 把整个
上机窗口耗在 30 秒有界等待里，`/chosen` 与 ramdisk 解析从未执行。

## 下一动作
exp-20 结果：`0x71` 落值、`0x6D` 仍为空，候选页 `7dadefba`。1 秒上限没有让
等待返回，页面与 30 秒版本一致，因此"超时太长"被否定；卡点在
`waitForMatchingService()` 内部或其后 `notify->remove()`/`IOLog`/
`service->release()`。exp-21 计划在等待返回点加 `0x72` 切开这两段，先离线
设计、构建、审查，再单次上机。

## HACK 与未证明事项
`read_random()` 无 provider 走 `read_frandom()`；`pthread_init()` NULL 分支
直接返回；`tcp_tfo_init()` 无 crypto provider 时跳过 AES；提前调用
`ml_init_max_cpus()`。无 launchd、SpringBoard、触摸证据。
