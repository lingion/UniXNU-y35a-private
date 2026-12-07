# CURRENT — UniXNU Y35A

派生摘要。权威来源是 `LIVE-TARGET.md`、`STATE.md` 和
`docs/coordination/claude-codex-sync/LOG.md`。更新时间：2026-12-07T16:00:00Z。

## 任务状态

D1、D2、D3 均 `NOT_MET`。已上机二十三次，全部 RAM-only，零持久写。exp-24 已
BOUND，正在执行第二十四次上机（一次 `G0+download+boot`，不重试）。

## exp-24 绑定（进行中）

native `47828253307`（id `16063054193`，digest `sha256:3ffed0ab…`）、package
`47830306968`（id `16064409987`），两者 head `d947421`，均 `success`。
zip SHA `c9f7db9e…` 与 CI digest 逐字节一致，29/29 内容 OK。`boot3.img`
56,111,104 B `d0f9d2d6…`，`kernel.macho` 12,876,224 B `bd535d06…`，
`KERNEL_PREFIX=bd535d06165e8d72`。30 补丁链末位 order 29 `8058fa29…`。
反汇编（Xcode `llvm-objdump --macho --section=__text -d`）实测：12 个槽全部落在
`_lck_mtx_sleep_deadline` 与 `_rtclock_intr`，4 个保留槽零命中，store 后紧跟
`dsb sy`，守卫是 `gPanicBase` + 线程身份 `ccmp/b.eq`。

## exp-23 结果

`boot3.img` `4d9662f6`，内核 `54158271`，native `47771329378`，
package `47773891891`，head `e150207`，29 补丁。BOUND 计划在 boot 前以
`8c70635` 提交。基线页 `872c097e`（exp-22 候选页），候选页 `9b5b12d7`。
`0x7B` 落，`0x7C..0x7F` 全空（S2）；`0x74..0x76` 落，`0x77..0x7A` 空。
两页差 12 字节，无 panic 文本。

判读：页面证明代码到达 `IORecursiveLockSleepDeadline()` 内、调用
`lck_mtx_sleep_deadline()` 前的 `0x7B` store，且没有返回证据。页面本身
不能证明 `lck_mtx_sleep_deadline()` 已调用或一定未返回；未观测窗口是
`0x7B` store 到调用之间，以及 `thread_block()` 返回到 `0x7F` store 之间。
`0x7F` 在 `thread_block()` 返回之后，为空只说明没有到达重新加锁路径的
证据。只有在排除上述两段内的异常或复位后，才能判定调用未返回，并把停点
收窄到 `lck_mtx_sleep_deadline()` 内部的 `assert_wait_deadline`、
`lck_mtx_unlock` 或 `thread_block()`。在排除之前，停点也可能是上述窗口内的
异常或复位。届时 exp-22 的“停在 `SLEEPNOTIFYTO` 内部”才可升级为页面直读。

时间：boot 08:11:10Z，USB 缺席窗口约 33 s，候选页 08:15:46Z 一次抓到。

## 下一动作

exp-24 单次上机（`exp24_boot.py` → 独立 `exp24_capture.py`），随后
`exp24_analyze.py --expect-kernel-prefix bd535d06165e8d72` 解码，写 RESULT.md，
按 T0/T4/T5/T1/T2/T3/T6 定判读，再派独立裁决。目标是把停点从 exp-23 的
“停在 `0x7B` 之后”收窄到“定时器中断根本没发生”或“发生了但没唤醒本线程”。

## 仍然有效的环境规则

- Xcode 固定在 `/Applications/Xcode.app`（13 GiB，内置盘），禁止迁移、软链到
  外盘，也禁止把模拟器、SDK 或任何本地编译依赖搬到外盘。
- 内盘只做本机工作树和临时件；产物一生成就放
  `/Volumes/Mobile/UniXNU-build/artifacts/`。
- 本机编译结果不能替代 GitHub Actions 的正式证据。
