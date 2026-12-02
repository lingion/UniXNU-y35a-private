# D2/D3 离线驱动证据矩阵（2026-12-02）

- 范围：vivo Y35A（LIVE-TARGET.md 唯一目标）D2 显示/背光/触摸/SpringBoard 与 D3 P0/P1/P2 驱动。
- 状态判定（不可协商）：`device_run_allowed=false`；D1、D2、D3 全部 `NOT_MET`。本文档是离线规划/门禁文件，不构成任何 runtime 证据，也不把任何静态结论升级为功能性 `CONFIRMED`。
- 证据基线：board #94（goal-triage-v2 全目标 triage）+ 本地只读仓库 `/Users/lingion_k/unixnu-ci-package-worktree`（分支 `codex/unixnu-ci-package-v2`，HEAD `89a98ed`，含未提交改动）。未运行本地 build/test/apply-check/diff-check。

## 0. 硬约束（来自 GOAL.md / LIVE-TARGET.md）

| 约束 | 出处 | 当前事实 |
|---|---|---|
| `device_run_allowed` 默认 false，仅在 G0 通过后短时为 true | GOAL.md:69,111 | false，无设备锁、无设备操作 |
| D1 = 同镜像连续 3 次到 launchd PID 1 且稳定 10 分钟 | GOAL.md:36 | NOT_MET |
| D2 = SpringBoard 主屏可见 + 触摸产生可观察响应 | GOAL.md:37 | NOT_MET |
| D3 = P0/P1 逐项 `CONFIRMED`；P2 逐项通过或给出证据充分的暂不可行结论 | GOAL.md:38 | NOT_MET |
| M6 = 显示、背光、触摸和 SpringBoard | GOAL.md:167 | 无 Y35A 运行证据 |
| Phase A 只追 D1+D2；stub/绕过必须登记 HACK + 替换计划 | GOAL.md:40 | Data resolver v1b REFUTED-AT-DESIGN，v2/v4/v5 仍在设计态 |
| 最终包资格 | LIVE-TARGET.md | `bootable=false`、`runtime_qualified=false`、`root_selection=unverified`、`emmc_fallback=unavailable` |

## 1. D2 显示 / 背光 / 触摸 / SpringBoard 矩阵

判定语义：`OFFLINE_CONFIRMED` = 仅静态/离线可核（源码、patch、CI 契约、哈希闭合产物）；`RUNTIME_CONFIRMED` = 真机 Y35A 上功能性 `CONFIRMED`，目前一律无。

### 1.1 显示（panel + framebuffer handoff）

| 项 | Y35A 目标硬件/契约 | 当前离线证据 | 缺失 runtime 证据 | 候选 CI gate | 判定 |
|---|---|---|---|---|---|
| 显示控制器/DSI 链路 | 未在 `devices.toml` 声明 Y35A 条目；repo 无 Y35A panel 驱动组件 | NONE-FOUND（`devices.toml` 无 y35a；`components.toml` 仅 sheng/alioth/ace6 等他板） | Y35A panel 型号、DSI 时序、`display=1`、实际分辨率/深度 | 组件注册 gate：`devices.toml` 必须出现 `y35a` 且 `components` 含显示项；无则 fail-closed | OFFLINE NOT_MET / RUNTIME NOT_MET |
| Framebuffer handoff | `GopFramebuffer`（`components.toml:208-227`，含 `NativeMobileDisplay`/`NativeLegacyDisplay`） | 组件契约存在；`scripts/check-gop-handoff-checkpoints.py` 已对 UEFI GOP→boot_args→XNU PE 做哈希闭合断言（`elf=54e699b7…`，`gop-native-launchd-main` 与 `video-headless-native-main` 正负对照） | Y35A 上 `physical_base/row_bytes/width/height/depth` 与 `qemu_ramfb_attached` 等价量的真实值；`NativeMobileDisplay` 在真机的 probe | 现有 `check-gop-handoff-checkpoints.py` 的 host/HVF 断言保持；新增 Y35A 专属 gate 前必须先有真机 `gdb-stop.json` 等价产物，否则 gate 只能是 `audit_only` | OFFLINE PARTIAL（host-only）/ RUNTIME NOT_MET |
| 背光 | GOAL.md P0 明列背光 | NONE-FOUND：`components.toml` 无 backlight 组件；`drivers/` 无 backlight 目录 | Y35A 背光 regulator/PWM 节点、上电解时序、亮度可调证据 | 注册 gate：显示链 `CONFIRMED` 前禁止声明背光；背光组件必须带 `board_dependencies=["display integration"]` 才能进 P0 矩阵 | OFFLINE NOT_MET / RUNTIME NOT_MET |
| SpringBoard 进程 | GOAL.md D2 | `scripts/check-springboard-process.py` 已定义离线进程表契约：`allproc` 读取、≥80 进程、必须含 launchd(pid=1)/backboardd/SpringBoard/runningboardd/usermanagerd/lsd/securityd/mobileassetd/logd | 该脚本消费 `build/darwinboot-armdt-proclist/gdb-stop.json`，即需要真机 stop 快照；当前树无 Y35A 版本 | 脚本本身作为 Phase A 守门器：无 fresh `gdb-stop.json` → gate fail-closed；不得用 mock 填充 | OFFLINE CONTRACT EXISTS / RUNTIME NOT_MET |

### 1.2 触摸

| 项 | Y35A 目标硬件/契约 | 当前离线证据 | 缺失 runtime 证据 | 候选 CI gate | 判定 |
|---|---|---|---|---|---|
| 触摸控制器 | `QcomTouch`（`components.toml:583-600`，Synaptics S3202 RMI4 over `qcom,i2c-msm-v2` @0x20）；`drivers/QcomTouch/NativeHidDigitizer.cpp` | 源码与 `DigitizerBoot.h`/`RmiCore.h` 在树；`patches/xnu/native-touch-personality.patch` 已注册 `NativeQupI2c` + `NativeHidDigitizer`（`IONameMatch='qcom,i2c-msm-v2'`，probe score 1000:32） | Y35A 真实 I2C 总线/中断/坐标事件；D2 要求的"点击或翻页产生响应" | patch-series gate：`native-touch-personality.patch` 必须实际进 ordered patch series（当前 `profiles/arch/arm64/patches/xnu/series` 不含 `native-y35a-*`，FINDING 已记录）；无 series 不得声明 touch 路径 | OFFLINE PARTIAL / RUNTIME NOT_MET |
| HID 事件发布 | `NativeHidDigitizer` → IOHIDDevice | 组件声明 `outputs=build/qcom-touch/libQcomTouch.a`；`source_files` 锚定 | 真机 digitizer 报点→SpringBoard 响应链 | 契约测试：组件 `verified_devices` 必须显式含 `y35a` 才能计入 D2 触摸项 | OFFLINE NOT_MET / RUNTIME NOT_MET |
| 触摸历史证据边界 | `evidence/y35a-20261102/.../touch-t02-20261109/` 多份 heartbeat | 仅历史记录，非功能性 `CONFIRMED`，且属旧分支/旧 run | 当前分支 SHA 上的 fresh run 证据 | 任何 touch 证据必须绑定 run id + kernel digest（参照 `sha256:a85b536e…` 链） | OFFLINE HISTORICAL ONLY / RUNTIME NOT_MET |

## 2. D3 驱动分级矩阵

分级定义照 GOAL.md：P0 = 中断、定时器、时钟、电源、pinctrl/GPIO、日志、eMMC、USB、显示、背光、触摸、按键；P1 = 电池、RTC、热管理、振动、音频；P2 = Wi-Fi、蓝牙、传感器、相机、基带、GPS。Y35A SoC 证据以 LIVE-TARGET/`devices.toml` 为准；当前 `devices.toml` 无 Y35A 条目，故 hardware 列标注为"待 Y35A 证据"。

### 2.1 P0（阻断 D3）

| 子项 | 仓库现状（离线） | 缺失 runtime 证据 | 候选 CI gate | 判定 |
|---|---|---|---|---|
| 中断控制器 / GIC | `ArmCpu`（`components.toml:1-27`，GICv3 + generic timer）在树；host/QEMU 路径已有 M2 级断言 | Y35A GIC 版本/ distributor 映射、真实中断触发 | 组件必须 `verified_devices∋y35a`；缺失则 P0 中断 `NOT_MET` | OFFLINE COMPONENT EXISTS / RUNTIME NOT_MET |
| 定时器 | 同 `ArmCpu` generic timer | Y35A timer 频率、`cntfrq` 实测 | 同上 | OFFLINE COMPONENT EXISTS / RUNTIME NOT_MET |
| 时钟 / 电源 / pinctrl / GPIO | NONE-FOUND（无 Y35A clock/power/pinctrl 组件；`drivers/` 仅 Qcom 系） | Y35A DTS/ACPI 时钟树、regulator、pin mux | gate：无对应组件则 P0 整组 fail-closed，禁止"以 P1/P2 项数抵扣 P0" | OFFLINE NOT_MET / RUNTIME NOT_MET |
| 日志（early console） | `VirtioMmioConsole`（`components.toml:373+`，QEMU 侧） | Y35A UART/早期控制台输出 | 早期控制台必须有真机日志哈希；否则只算 host 证据 | OFFLINE HOST-ONLY / RUNTIME NOT_MET |
| eMMC / 根文件系统 | R208 stock-QCDT TF 链已 hash-closed（LIVE-TARGET：kernel `15553727760`、root-tree `15554101762`、TF intermediate `15555131432`、consumer `15556165930`，4 GiB image SHA `0d35ceba…`，UUID `3A9B2106-…-9027F7505EB6`）；eMMC fallback `unavailable-no-eMMC-APFS-root-UUID` | Y35A 真机 eMMC APFS root UUID、真实挂载 | 保持 v3 fallback 为 offline source contract；CI 强制 fail-closed 矩阵，禁止声明 runtime fallback | OFFLINE HASH-CLOSED / RUNTIME NOT_MET |
| USB | `QcomXnuUsbDebug`（见 alioth 组件列表，未挂 Y35A） | Y35A USB 调试/枚举 | 组件绑定 gate | OFFLINE NOT_MET（对 Y35A）/ RUNTIME NOT_MET |
| 显示 / 背光 / 触摸 | 见 §1 | 见 §1 | 见 §1 | NOT_MET |
| 按键 | NONE-FOUND（无 Y35A keys 组件；仅 `ShengHidInput`/`PaganiInput` 属他板） | Y35A 按键 GPIO/事件 | 注册 gate | OFFLINE NOT_MET / RUNTIME NOT_MET |

### 2.2 P1

| 子项 | 仓库现状 | 缺失 runtime 证据 | 候选 CI gate | 判定 |
|---|---|---|---|---|
| 电池 / RTC / 热管理 / 振动 / 音频 | NONE-FOUND（`components.toml` 全表无对应 Y35A 组件） | 全部 Y35A 真实读数/事件 | P1 仅在 P0 全组 RUNTIME `CONFIRMED` 后才允许进入 run gate；当前一律 NOT_MET | OFFLINE NOT_MET / RUNTIME NOT_MET |

### 2.3 P2

| 子项 | 仓库现状 | 缺失 runtime 证据 | 候选 CI gate | 判定 |
|---|---|---|---|---|
| Wi-Fi | `Ath12kWifi` 在树（sheng 侧，`components.toml:530+`） | Y35A WLAN 芯片/固件 | 不得跨板复用为 Y35A 证据 | OFFLINE CROSS-BOARD ONLY / RUNTIME NOT_MET |
| 蓝牙 / 传感器 / 相机 / 基带 / GPS | NONE-FOUND | 全部 | 允许"证据充分的暂不可行结论"路径，但必须逐项写 NONE-FOUND + 升级阶梯，不得静默跳过 | OFFLINE NOT_MET / RUNTIME NOT_MET |

## 3. D1–D3 总闸

| 维度 | 状态 | 依据 |
|---|---|---|
| D1 | NOT_MET | 无 launchd PID 1 稳定 10 分钟证据；最近一次 UniXNU validation 成功是 2026-12-02 01:21 UTC on `89a98ed`，今日仅无关 `Sync device documentation` 失败 run `46855150133` |
| D2 | NOT_MET | SpringBoard/触摸/背光/显示均无 Y35A runtime 证据（§1） |
| D3 | NOT_MET | P0 时钟/电源/pinctrl/GPIO/按键/USB/背光对 Y35A 均无组件或证据；P1/P2 全空（§2） |
| `device_run_allowed` | false | 无设备锁、无候选、无 G0 通过记录 |
| 真机证据边界 | 全部 static/offline | board #94：项目从未验证真实 APFS（全部 mock）；Data mount 判 `WAITING_FOR_DEVICE_EVIDENCE`；v6/v7 设计冻结 |

## 4. 候选 CI gates（离线可落地，全部 CI-only）

以下 gate 不依赖真机，可在 GitHub Actions 落地；落地前必须先按 board #86/#95 处理 v1/v2 断言冲突，否则会把当前树变红。

1. **G-D2-REG** 组件注册 gate：`devices.toml` 必须出现 `[[device]] name="y35a"` 且 `components` 显式列出显示/触摸等 D2 项；缺失即 fail-closed。当前：失败（无 y35a 条目）。
2. **G-D2-PATCHSERIES** patch-series gate：`patches/xnu/native-touch-personality.patch` 与 `native-y35a-*` 必须出现在实际 ordered series（参考 `build_y35a_ci_package.py` 的 manifest ordered patches 而非 `profiles/.../series`）。当前：失败（series 不含 `native-y35a-*`）。
3. **G-D2-SB** SpringBoard 进程契约：复用 `scripts/check-springboard-process.py` 的进程表与 pid=1 断言；无 fresh `gdb-stop.json` 即 fail-closed，禁止 mock 填充。
4. **G-D2-DISPLAY** 显示 handoff gate：保持 `check-gop-handoff-checkpoints.py` 的 UEFI GOP→boot_args→PE 正负对照；Y35A 专属断言在拿到真机产物前只能标 `audit_only`，不得伪造 `display=1`。
5. **G-D3-P0CLOSED** P0 fail-closed 矩阵：P0 每个子项必须有"组件存在 + `verified_devices∋y35a` + RUNTIME `CONFIRMED` 证据链"三者齐备才算 MET；缺任一即整组 NOT_MET，禁止用 P1/P2 通过数抵扣。
6. **G-D3-EVIDENCECHAIN** 证据链 gate：任何 RUNTIME `CONFIRMED` 必须绑定 run id + kernel/root-tree/TF/consumer digest（现有链：`sha256:a85b536e…`/`6ad0fe3f…`/`85adf417…`/`1e45319b…`，image `0d35ceba…`）；无法绑定即降级为 OFFLINE。
7. **G-RUN-ALLOWED** run 闸门：CI 文本中任何声称 `device_run_allowed=true` 的路径必须同时给出 plan SHA、G0 通过记录和设备锁；否则强制回写 `false`。
8. **G-NOCLAIM** 防越权声明 gate：禁止在 docs/README/LIVE-TARGET 中把 `bootable=false`/`runtime_qualified=false` 的 hash-closed 包描述为可启动或 runtime qualified；文本断言与 LIVE-TARGET 资格字段必须一致。

## 5. 显式结论

- D2 显示/背光/触摸/SpringBoard：OFFLINE 仅存在 host/QEMU 侧契约与部分组件（`GopFramebuffer`、`QcomTouch`、SpringBoard probe 脚本），Y35A runtime 一律 NOT_MET；背光完全 NONE-FOUND。
- D3 P0：中断/定时器/显示/触摸/eMMC 有离线组件或 hash-closed 产物但无 runtime `CONFIRMED`；时钟/电源/pinctrl/GPIO/日志(Y35A)/USB/背光/按键对 Y35A NONE-FOUND 或仅跨板。
- D3 P1：全空。D3 P2：全空（仅 `Ath12kWifi` 跨板存在）。
- `device_run_allowed=false`、D1 NOT_MET、D2 NOT_MET、D3 NOT_MET。任何进一步结论必须来自 GitHub Actions 上的 exact-SHA 验证或按 G0 流程解锁的真机 run，不得由更多静态阅读闭合。
