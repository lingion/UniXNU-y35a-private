# Phase 2: 最小 IOMobileFramebuffer kext 接口设计 (Y35A, 保留 lk2nd 显存)

状态: 设计草案。下文的选择器编号和属性名, 凡标注"待逆向"的, 都要拿 iOS 12 的 `IOMobileFramebuffer.framework` 和 `backboardd` 做实际逆向核对, 不能当已知事实用。

## 1. 硬件前提 (已核实)

- 扫描源: MDP RGB_0 pipe, video mode, lk2nd 不刷新也不关闭显示。
- 显存: 物理地址 0x83200000, 720x1280, 24bpp 打包 (RGB888, format 0x2243f), stride 2160, 大小 0x2A3000。
- 没有 GPU 合成, 没有 IOSurface 硬件扫描切换。Phase 2 只做 CPU 拷贝 (从客户端 surface 拷到保留显存)。

## 2. 用户态需要的最小表面

`backboardd` 和 QuartzCore 通过 `IOMobileFramebuffer.framework` 访问显示, 底层是 `IOMobileFramebufferUserClient` 的 `IOConnectCallMethod` 调用。最少需要下面这些:

| 用户态 API | 内核侧职责 | 最小实现 |
|---|---|---|
| `IOMobileFramebufferGetMainDisplay` / `GetServiceObject` | IORegistry 里匹配到一个 `IOMobileFramebuffer` 类服务, 带 `built-in` 和 `external = No` | 服务类名 `AppleY35AFramebuffer : IOMobileFramebuffer` (父类名要能被 IOServiceMatching 匹配到) |
| `IOMobileFramebufferGetID` | 返回 display ID | 固定返回 0 |
| `GetDisplaySize` / `GetCanvasSizes` | 720x1280 | 常量, 来自 ADT `display` 节点 |
| `GetLayerDefaultSurface` | 返回一个 IOSurface ID | 启动时建一个 720x1280 的 BGRA IOSurface, 作为默认图层 |
| `SwapBegin` / `SwapSetLayer` / `SwapEnd` / `SwapWait` | 接收客户端 surface, 提交一帧 | SwapEnd 时把 surface (BGRA 32bpp) 用 CPU 转成 RGB888 拷进 0x83200000; SwapWait 等这次拷贝完成 |
| VSync 回调 (`EnableVSyncNotifications` + async port) | 周期性异步通知, 带时间戳 | 内核定时器 60Hz (16.666ms) 模拟; 面板是 video mode, 没有可用的 TE/vsync 中断 |
| `GetGammaTable` / `SetGammaTable`, `SetBrightness` | 被调用但可以没有效果 | 返回 kIOReturnSuccess, 存起来不生效 |
| `IsMainDisplay`, `GetSupportedDigitalOutModes` | 状态查询 | 恒定值 |

外部选择器编号: 待逆向。实现顺序是先建一个只打日志的 UserClient, 记下 backboardd 实际调用的选择器序列, 再一个个实现。

## 3. 怎么挂到保留显存上

1. XNU 侧沿用 Phase 1: `PE_state.video` 的 base 是 0x83200000|1 (bit0 表示物理地址)。
2. kext 的 `start()` 从 ADT `display` 节点读 `reg = <0x83200000 0x2A3000>`, 用 `IODeviceMemory::withRange` + `map(kIOMapWriteCombineCache)` 映射。
3. 接管时序: kext 起来之后调用 `PE_initialize_console(NULL, kPEDisableScreen)`, 关掉 Phase 1 的文本控制台, 防止 `vc_paint_char_24` 和 swap 拷贝同时写显存。可以加一个 `Y35A_TMARK` 新槽位记录接管时刻, 槽位要先过 `[D marker-slots]` 检查, 0xE5 及以后用之前要先查空闲。
4. 不碰 MDP 寄存器, 不改 pipe 配置, 不触发 DSI。Phase 2 只写内存, 风险跟 Phase 1 相同。

## 4. 已知风险

- iOS 12 的 QuartzCore 可能要求 IOSurface 由 `IOMobileFramebuffer` 直接扫描 (零拷贝), 拷贝路径能不能被接受还待验证。
- 每帧 CPU 转换 2.7MB 在 A53 上大约要几个毫秒, 远达不到 60fps 全屏重绘, 但可以只拷脏区 (SwapSetLayer 带 dirty rect)。
- vsync 是模拟的, 会有撕裂, Phase 2 先接受。

## 5. 验收标准

1. backboardd 启动后不因为找不到 IOMobileFramebuffer 服务而 abort。
2. 收到第一次 SwapEnd 时 TMARK 槽位被写入。
3. 屏幕从 lk2nd splash 或 Phase 1 文本控制台切换到 SpringBoard 画面。
