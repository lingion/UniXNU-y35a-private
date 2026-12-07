# UniXNU 实时目标

更新时间：2026-12-07T00:33:00Z。唯一目标仍是让 iOS 12.4.1 在 vivo Y35A 真机启动
并可交互。D1、D2、D3 均 NOT_MET。

## 当前阶段：exp-19 已上机判读完成，停点锁定为 gIOBSD 30 秒等待

exp-16 已完成单次上机：`0x52` 落值、`0x53`/`0x54` 空，pthread panic 消失，
新卡点是 `_tcp_init + 0x11c` 下游 `_aes_encrypt_key128 + 0x24` 的
kernel data abort（`far=0x78`）。反汇编与符号表已确认
`0xfffffff00760e2bc` 加载 `_g_crypto_funcs`，该指针全程为 NULL。

exp-17 单次上机完成：`0x55` 落值、`0x56`/`0x57` 空，`0x41..0x52` 与
`0x10008` 全部符合预期，整页没有 panic 文本。AES 密钥调度确实被跳过，
原 data abort 消失；设备在 boot 后约 35 s 被看门狗复位，停点未知。
证据在 `evidence/device-runs/Y35A-EXP-20261207-17/`，待独立裁决。

exp-18 独立裁决 PASS-WITH-CAVEATS，并把上界收窄：旧标记 `0x38`（`setconf`
返回后）与 `0x39` 也为空，所以停点在 `bsd_autoconf()` 返回之后、`setconf()`
返回之前，即 `IOFindBSDRoot()` 内部。

exp-19 已完成单次上机（native `47713787965`、package `47715339681`，head
`a0340ab`；`boot3 a0f66b8f`、`kernel 76f5f465`、25 补丁；候选页 `1cfbcc4b`）。
结果：`0x65`（挂载循环入口）与 `0x6C`（`IOFindBSDRoot()` 入口）落值，
`0x6D`（30 s `gIOResources/gIOBSD` 等待之后）为空，`0x6E/0x6F/0x70` 全空，
内核侧 `0x66/0x67/0x68` 全空，整页无 panic 文本。

判读：本平台没有 `gIOResources/gIOBSD` 匹配服务，`IOFindBSDRoot()` 把整个
上机窗口耗在 30 秒有界等待里，`/chosen` 与 ramdisk 解析从未执行。

exp-19 独立裁决 PASS-WITH-CAVEATS：观测成立，但"没有 provider、30 秒等待吃掉
整个窗口、看门狗复位"只是推断；等待前置锁、`copyExistingServices`、
`IOLog` 阻塞、30 秒内复位同样能产生同一页面。

exp-20 已完成单次上机（native `47719263217`、package `47720425825`，head
`c8ba672`；`boot3 5aeea426`、`kernel f6b6243e`；候选页 `7dadefba`）。
结果：`0x71` 落值、`0x6D` 仍为空。代码确实到达了 `waitForMatchingService()`
调用点，但 1 秒上限内没有返回。把 30 秒压到 1 秒后页面完全不变，因此
"超时太长" 被否定；卡点在等待函数内部或返回后的
`notify->remove()` / `IOLog` / `service->release()`，本轮无法再细分。
`device_run_allowed=false`，`.device.lock` 已释放。

下一动作：exp-21 直接用第二个标记把等待函数返回点切开，先离线设计再上机。

exp-15 已确认 H1：`0x41..0x4C`、`0x50`、`0x51` 全部落值且等于自身索引，
commpage 通过。该镜像随即在新的位置 panic：

```
panic(cpu 0 caller 0xfffffff00750cbac): "pthread kernel extension not loaded (function table is NULL)."
_kernel_bootstrap_thread + 0x4f4 -> _bsd_init + 0xb78 -> _pthread_init + 0x24
```

exp-16 只改一个变量：补上 pthread 内核扩展函数表，或者绕开
`pthread_init + 0x24` 处的 provider 调用。先读 pinned `pthread_init` 源码与
本 build 的 kext 列表再定方案；不得与 max_cpus 改动合并，不得顺带改别的。

- exp-15 产物：`boot3.img` `4deaeb0c`，内核 `bcc27c26`，
  native run `47691828008`，package run `47692874752`
- exp-16 变量：order 21，patch sha256 `5f56789f...a70936`；RUN-PLAN 提交
  `1cc88d0`、绑定 `d333a56`；native `47696516587`、package `47697603959`；
  `boot3.img` `13c8fa11`，内核 `f6371beb`；已单次上机，候选页 `4fc565d3`
- source_ref: `494ffe1c29d37ca720c37328feb83069c9641b67`
- build flags: `--y35a-a53 --phase-a-amfi --y35a-storage-fallback`

## 判据

- 先给出 pinned 源码里 `pthread_init` 的完整调用链，以及 `function table is
  NULL` 的确切来源。
- exp-16 的 RUN-PLAN 必须写明唯一变量、基线与候选页允许值、单次 boot、
  期望的新标记和失败分支。
- exp-15 已由独立裁决判定 PASS-WITH-CAVEATS；exp-16 待独立裁决。
- 新卡点：`_tcp_init + 0x11c` 下游 `far=0x78` 的数据访问异常，下一次实验先做
  反汇编与源码定位，再决定唯一变量。

## 禁止事项

- 工具链固定 `/Applications/Xcode.app`（内置盘，`dev=16777220`）。禁迁移、禁软链
  到外盘、禁 `DEVELOPER_DIR=/Volumes/*`。
- 编译在本机或 runner 内置盘；产物一 link 完立刻搬到
  `/Volumes/Mobile/UniXNU-build/`，不在内盘留产物。
- 107.4 GB 是 GPT 空洞，不是垃圾文件；重写 GPT 属破坏性操作，未授权前禁止尝试。
- 设备操作只在主线程，锁 + 已提交 RUN-PLAN + G0，零持久写。
- 禁 flash / erase / GPT / RPMB / eFuse / relock；禁 `oem debug readq >= 0xa0000000`。
- 不搬、不删用户自己的 `/tmp` 目录；只清理本轮自己产生的临时文件。

## 验收判据（可直接从现有通道读出）

- 基线页允许值 `357951fb...`（exp-17 候选页）或全零。
- `0x55` 落值、`0x56`/`0x57` 空；`0x41..0x52` 保持落值；
  `0x10008` 为新内核前缀。
