# lk2nd: 保留显示链路, 跳过 target_display_shutdown() 的核实与方案

源码: `/Users/lingion_k/unixnu-format2-line/refs/lk2nd` (origin = https://gh.qdp.qzz.io/msm8916-mainline/lk2nd, HEAD 14de0e39, 2026-12-09)。只读核实, 未修改。

## 1. 已核实事实

| 项 | 位置 | 内容 |
|---|---|---|
| 调用点 | `app/aboot/aboot.c:1283-1286` | `#if DISPLAY_SPLASH_SCREEN target_display_shutdown(); #endif`, 在 `target_uninit()` 与跳转内核之前 |
| 宏开启 | `target/msm8916/rules.mk:14` | `DEFINES += DISPLAY_SPLASH_SCREEN=1`, 所以调用点在 msm8916 上会编进去 |
| 原始实现 | `target/msm8916/target_display.c:668-671` | `gcdb_display_shutdown()`, 会关掉 MDP/DSI/面板 |
| 弱符号 | `target/init.c:197` | `__WEAK void target_display_shutdown(void) {}`, 空函数 |
| lk2nd 默认后端 | `lk2nd/project/lk2nd.mk:3` | `LK2ND_DISPLAY ?= cont-splash` |
| 后端替换 | `lk2nd/display/cont-splash/rules.mk:5` | `OBJS := $(filter-out target/$(TARGET)/target_display.o, $(OBJS))`, 去掉了 msm8916 的原始 target_display.o |
| cont-splash 本身 | `lk2nd/display/cont-splash/target_display.c` | 只定义 `target_display_init()`, 不定义 `target_display_shutdown()` |
| Y35A 实机日志 | `evidence/device-runs/Y35A-EXP-20261206-11/captures/lk2nd-log.bin` | `MDP continuous splash detected: pipe RGB_0, base: 0x83200000, stride: 2160, 720x1280, format 0x2243f (bpp: 3)`; `Display refresh: cmd mode: 0, auto refresh: 0`; 面板 `pd1502a_nt35521_720p_video` |

## 2. 结论

- 在默认 `LK2ND_DISPLAY=cont-splash` 构建里, `target_display_shutdown()` 链接到 `target/init.c` 的空弱符号, 所以 lk2nd 交棒时**本来就不会关掉显示**。
- Y35A 面板是 video mode (cmd mode 0), MDP 从 0x83200000 持续扫描, 不需要 lk2nd 的 cmd-mode 刷新线程, XNU 直接写这块内存就能上屏。这跟 W3-3 的 Retained-SimpleFB 假设一致。
- **未确认**: CI 构建 lk2nd 时是否覆盖了 `LK2ND_DISPLAY`。在 `.github/workflows/*.yml` 里没搜到 `LK2ND_DISPLAY`, 默认值应该生效, 但构建日志或产物符号表还没核过。
- **未确认**: 走 `lk2nd/boot/extlinux.c:652` 路径时 `boot_linux()` 位于 aboot.c 内的哪一段 (1285 行是否就在它里面), 只按行号上下文推断。不过不管走哪条路径, 实际执行的都是空弱符号, 结论不变。

## 3. 扩展 patches/lk2nd/ 的可行思路 (草案, 未生成补丁)

本来就是 no-op, 所以不需要功能补丁。建议只加一道**防回归护栏**:

1. `msm8916-retain-display.patch`: 在 `project/msm8916.mk` 加 `RETAIN_DISPLAY ?= 1`; 当 `RETAIN_DISPLAY=1` 且 `LK2ND_DISPLAY` 不等于 `cont-splash` 时直接 `$(error ...)`, 防止有人切回原始 target_display.o 后把显存关掉。
2. CI 构建后加一项检查: 反汇编 `target_display_shutdown`, 断言它是单条 `ret`/`bx lr`, 或者 lk2nd 日志里没有 `gcdb_display_shutdown` 相关输出。
3. 保留帧缓冲区间 0x83200000 + 2160*1280 = 0x833A3000 (2,764,800 字节) 必须保持在 XNU 拥有的 RAM 之外。W3-3 契约测试 `test_splash_window_not_in_owned_ram` 已覆盖这一点。
