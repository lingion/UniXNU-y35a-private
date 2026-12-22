# Y35A M7 显示黑屏的真正根因：内存耗尽杀 mediaserverd

日期：2026-12-22。设备实测，v49（prefix b62d59e3ff80e957）与 v50（1.5 GiB 窗口）。

## 结论

SpringBoard 桌面不显示，不是渲染协议、不是 QuartzCore 模式、不是 display 驱动。
真正原因是**物理内存窗口太小，系统长期缺页，jetsam 把 mediaserverd 杀掉，
SpringBoard 主线程永久阻塞在同步等待 mediaserverd 回复上**。

## 决定性证据一：SpringBoard 主线程的真实栈

v49 `m7-v49-lyrtree-live1` 里 SpringBoard pid 35 tid 0x13a，nf=24，
bt 三段共 24 帧。用 16G102 dyld cache 符号化（slide 0x40580000）得到：

```
0x1c0fd70f4  libsystem_kernel  mach_msg_trap
0x1c0fd65a0  libsystem_kernel  mach_msg
0x1c0e3b884  libdispatch       __dispatch_mach_send_and_wait_for_reply
0x1c0e3bd14  libdispatch       _dispatch_mach_send_with_result_and_wait_for_reply
0x1c109b91c  libxpc            _xpc_connection_send_message_with_reply_sync
0x1c4a6c514  CoreMedia         FigXPCRemoteClientSendSyncMessageCreatingReply
0x1c4a6c8b8  CoreMedia         figXPC_PingServerConnection
0x1c4a6cdd8  CoreMedia         FigXPCRemoteClientCreateWithConnectionCreatingBlock
0x1c4a6cbb8  CoreMedia         FigXPCRemoteClientCreate
0x1c5dfeaf8  MediaToolbox      __remoteXPCPlayerClient_EnsureClientEstablished_block_invoke
0x1c5c62190  MediaToolbox      FigPlayerRemoteCreate
0x1c5c61cd0  MediaToolbox      FigSharedPlayerCreate
0x1c6fb2ab8  Celestial         -[AVSystemController init]
0x1c6fb2974  Celestial         +[AVSystemController sharedAVSystemController]
（以下为 SpringBoard 自身帧，slide 0x40580000，未符号化到符号名）
```

也就是说：SpringBoard 主线程卡在 `+[AVSystemController sharedAVSystemController]`，
它经 CoreMedia 向 mediaserverd 发同步 XPC 并**等回复**。

## 决定性证据二：mediaserverd 已死

同一次运行里 mediaserverd pid 21：

```
y35a_stderr: pid=21 mediaserverd: terminating with uncaught exception of type std::bad_alloc: std::bad_alloc
y35a_exc: pid=21 mediaserverd exc=10 c0=0x6000000 c1=0x0
y35a_exit: pid=21 mediaserverd status=0x6
```

崩溃栈符号化后全是 abort 路径（`std::terminate -> default_terminate_handler -> abort`），
不是任何具体业务函数，符合"申请不到内存"。

另有运行是内核直接杀：

```
12664.452 memorystatus: killing_top_process pid 20 [fseventsd] (vm-pageshortage 3) - memorystatus_available_pages: 13101
12664.473 memorystatus: killing_top_process pid 18 [UserEventAgent] (vm-pageshortage 3) - memorystatus_available_pages: 13081
12664.741 memorystatus: killing_top_process pid 21 [mediaserverd] (vm-pageshortage 3) - memorystatus_available_pages: 13097
```

（`m7-v47-sbtrace-live1`）

## 决定性证据三：内存确实很小

`memorystatus_available_pages` 峰值 26214，低点 13079。页大小 4 KiB，
即约 102 MiB 到 51 MiB 可用。窗口配置是：

- boot_args memorySize = 0x40000000（1 GiB）
- ADT /chosen/dram-size = 0x40000000
- ADT /chosen/darwinboot-memory-size = 0x40000000

而实测可用物理范围是 `0xa0000000..0xfffff000`，约 1.5 GiB 连续。

## 交换空间全程不可用

```
VM Swap Subsystem is ON
Failed to open swap file 30
vm_swap_create_file failed @ 416 secs
vm_swap_create_file failed @ 416 secs
```

顺序上 `Failed to open swap file 30`（errno 30 = EROFS）出现在
`hfs: mounted Y35A_Var on device md0` **之前**，那时 `/private/var` 还没挂载，
所以第一次失败是预期的。之后 var 挂上（rc=0），但 `vm_swap_create_file failed`
在不同运行里出现在 416、1428、1816、2777、2966、3052、3432、7949、12470 秒，
说明后续重试仍然失败。var 卷 freeblks 只有 3022（约 11.8 MiB），
交换文件根本放不下。

## 修复一：内存窗口 1 GiB -> 1.5 GiB（已实测有效）

改动只在镜像层，内核不动：

| 字段 | 偏移 | 旧值 | 新值 |
|---|---|---|---|
| boot_args.memorySize | boot_args+0x18 | 0x40000000 | 0x5fe00000 |
| boot_args.memSizeActual | boot_args+0x178 | 0x40000000 | 0x5fe00000 |
| ADT /chosen/dram-size | entry.bin+0x570+0x288 | 0x40000000 | 0x5fe00000 |
| ADT /chosen/darwinboot-memory-size | entry.bin+0x570+0x2b4 | 0x40000000 | 0x5fe00000 |

新窗口 `0xa0004000..0xffe04000`，终点在实测可用范围 `0xfffff000` 之内，
且 2 MiB 对齐。RAMDisk 终点 0xa8fb4000、TrustCache 终点 0xa0c0ee00 都在窗口内。

设备实测（`m7-v50-mem15-live1`，image sha256 0ad10df1…）：

- 引导成功，`status: M7-REACHED-USERSPACE`
- **全程零 memorystatus 杀进程**
- mediaserverd pid 21 存活，并开始创建 IOSurface（id=4..8，128x128 BGRA）
- 第一次出现**第 3 次带图层的 SwapEnd**：
  `SwapEnd swaps=3 layers=1 ids=1,0,0 rc=0 why=0` + `BlitFull fullNz=40182`
- SpringBoard pid 35 打开 display 客户端、调 sel=18 成功

对比 v49 同条件：只有 2 次 SwapEnd，之后 mediaserverd 死、SpringBoard 卡死。

## 修复二：交换空间（待做）

var 镜像只有 128 MiB，freeblks 3022。需要：

1. 把 var 镜像做大（packager 上限 `VAR_RAMDISK_MAX=0xC000000`，192 MiB）
2. 在 var 里预先建好 `/private/var/vm/` 目录
3. 确认 HFS 支持 swapfile（`native-y35a-hfs-root-v1.patch` 里有
   `HFS_CS_SWAPFILE_PIN` 与 swapfile IO 的 truncate lock 例外处理）

## 排除项（不要再查）

- `connection_block_invoke_2: Connection invalid` 来自 libnetwork 系库，
  是网络连接错误，与渲染服务无关
- `+0x1b0 == -1` 不是失败条件（`cbz x8` 只判零）
- `0x540100` 是 `display+0x1c0`，不是 `+0x604`
- runningboardd 在 iOS 12 不存在
- FrontBoardServices.framework 只有 Info.plist 是正常现象（本体在 dyld cache）

## 工具

- 符号化：`/tmp/sym2.py --slide 0x40580000 <addr>...`（索引 `/tmp/dsc_ranges.json`）
- 镜像重建：`/tmp/w98-v47/rebuild.py`（五处同步：内核段、entry.bin+16、
  Y35AXNU1 prefix、header sha1、Android header kernel size）
