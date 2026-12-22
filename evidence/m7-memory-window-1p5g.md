# v51：1.5 GiB 窗口下 SpringBoard 主线程恢复健康

日期：2026-12-22。镜像 `boot3-v51-mem15-trace.img`，sha256 `ceba86a6…`，
kernel prefix `b62d59e3ff80e957`（内核未改动），boot-args 带 `y35a_exec_trace=1`。
证据目录 `m7-v47-runs/m7-v51-mem15-trace-live1`。

## 与 v49 的对比（同为 y35a_exec_trace=1，slide 不同）

| 观测 | v49（1 GiB 窗口） | v51（1.5 GiB 窗口） |
|---|---|---|
| memorystatus 杀进程 | mediaserverd 被杀 | **0 次** |
| mediaserverd | 已死（std::bad_alloc） | 存活，线程 0x13d/0x19a/0x499 正常 |
| SpringBoard 主线程 | 卡在 `+[AVSystemController sharedAVSystemController]` 同步等 XPC | **`FBSystemAppMain → UIApplicationMain → CFRunLoopRun`，健康事件循环** |
| 图层 dump 行数 | 8 行（2 个 context，都属 backboardd） | **110 行（7 个 context，其中 2 个属 SpringBoard pid 35）** |
| 带 contents 的图层 | 1 个（225x278 转圈） | 1 个（64x64，`cid=0x40/40`） |
| SwapEnd | 2 次 | 5 次（第 3、4、5 次仍是 why=2 空帧） |

## v51 SpringBoard 主线程完整栈（slide 0x1f6a8000）

```
0x1a00ff0f4  libsystem_kernel  mach_msg_trap
0x1a00fe5a0  libsystem_kernel  mach_msg
0x1a04ff120  CoreFoundation   ___CFRunLoopServiceMachPort
0x1a04fa030  CoreFoundation   ___CFRunLoopRun
0x1a04f97c0  CoreFoundation   _CFRunLoopRunSpecific
0x1a26fa79c  GraphicsServices _GSEventRunModal
0x1ccbb2c38  UIKitCore        _UIApplicationMain
0x1b61a8a70  FrontBoard       _FBSystemAppMain
0x19ffbd8e0  libdyld.dylib    _start
```

这是 iOS 应用主线程的标准栈。AVSystemController 已经初始化完毕。

## 说明

主线程恢复健康，说明**内存耗尽就是之前 SpringBoard 卡死的唯一原因**，
不是渲染协议问题。剩下的是图层内容问题：SpringBoard 的 context 里
大多数图层的 `cnt=0x0`（没有 backing store），只有一个小图层有内容。

下一个要查的是：SpringBoard 已经跑起 run loop，为什么没有提交带内容的图层。
这与内存无关，属于内容生成路径。

## 内存窗口改动（可复用）

| 字段 | 偏移 | 旧值 | 新值 |
|---|---|---|---|
| boot_args.memorySize | boot_args+0x18 | 0x40000000 | 0x5fe00000 |
| boot_args.memSizeActual | boot_args+0x178 | 0x40000000 | 0x5fe00000 |
| ADT /chosen/dram-size | entry.bin+0x570+0x288 | 0x40000000 | 0x5fe00000 |
| ADT /chosen/darwinboot-memory-size | entry.bin+0x570+0x2b4 | 0x40000000 | 0x5fe00000 |

镜像脚本 `/tmp/w99-mem15/patch_entry.py` 逻辑：读 v49 的 `entry.bin`，
改这四处，再交给 `rebuild.py` 重建（五处同步不变）。
