# LONG-RUN-STATE — UniXNU Y35A

面向恢复的派生摘要。权威细节在
`docs/coordination/claude-codex-sync/LOG.md`。更新时间：
2026-12-12T19:51:00+08:00。

## 实验序列

| 实验 | 内核 | 结果 |
| --- | --- | --- |
| 01 | probe shim | 传输与新鲜度确认 |
| 02 | `fe2d8421` | 到达 `br x1` 到 `0xa02520a0` |
| 03 | `893211c1` | `0x859f0280` 读到 `0x0104`，冷启动阶段 4 已执行 |
| 04 | MMU witness | `0x0105..0x0108` 落值，fault recorder 静默 |
| 05 | arm_init ladder | 十二个阶梯标记和 `0x0680` 落值 |
| 06 | EL3 finding | `_monitor_call` 的 `smc #0x11` 把 CPU 停住 |
| 07 | EL3 guard | 槽 3 仍未出现；下一站 `panic("No sleep token buffer")` |
| 08 | `b216f505` | 槽 0..21 落值，停在 `PE_init_iokit`：`Invalid mutex` |
| 09 | `5e03eda9` | 槽 22 为 `0x16`，`Invalid mutex` 消失，停在 IOService 匹配 |
| 10 | `d2dbf42e` | 平台匹配已应答，停在 `read_random`，PRNG 互斥量为空 |
| 11 | `ae8a1242` | 六条判据通过；运行纪律总体 FAIL（越界 readq） |
| 12 | `be24c401` | `0x27..0x29` 落值，`0x2A` 空，卡点缩小到 `vm_commpage_init()` |
| 13 | `dea1132a` | 停在 `commpage_init_cpu_capabilities()` 的 `ml_get_max_cpus()` |
| 14 | `2c7fa850` | INCONCLUSIVE：v1 标记不可读 |
| 15 | `bcc27c26` | `0x41..0x4C`、`0x50`、`0x51` 全落值 |
| 16 | `f6371beb` | `0x52` 落、`0x53/0x54` 空；改在 `_aes_encrypt_key128+0x24` 中止 |
| 17 | `81e00247` | `0x55` 落、`0x56/0x57` 空；整页无 panic，约 35 s 复位 |
| 18 | `be4d3e0a` | 上界收窄到 `setconf()` 返回之前 |
| 19 | `76f5f465` | `0x65`/`0x6C` 落、`0x6D` 空；30 秒 gIOBSD 等待 |
| 20 | `f6b6243e` | 1 秒上限下 `0x71` 落、`0x6D` 仍空 |
| 21 | `89e4f262` | `0x73`/`0x71` 落、`0x72` 空；等待函数在 35 s 内未返回 |
| 22 | `5a38a388` | `0x74..0x76` 落、`0x77..0x7A` 空；停在 `0x77` 之前，34 s 后重新枚举 |
| 23 | `54158271` | S2：`0x7B` 落、`0x7C..0x7F` 空，没有返回证据；33 s 后重新枚举 |
| 24 | `bd535d06` | T0：`0x86=0`，`rtclock_intr()` 从未执行；等待路径永久睡眠 |
| 25 | `d4460983` | ROUTE_NOT_REACHED：`0x90..0x95` 全 0，未到达 `enableGic()` 观测点 |
| 26 | `094b1c50` | GIC_INIT_OK_NO_IRQ_DISPATCH：初始化链完整成功，仍无 IRQ dispatch |
| 27 | `ac070b22` | CONFIRMED_PPI19_MASKED：`GICD_ISPENDR0=0x80000` 证实 PPI 19 已挂起但被屏蔽（`PASS-WITH-CAVEATS`） |
| 28 | `4a36da46` | H5 LATER_PANIC：PPI 19 触发 `rtclock_intr=43`，推进至 `NativeSdcc::start` 的 `SHA256_Init` 空 `_g_crypto_funcs` 中止（`PASS-WITH-CAVEATS`） |
| 29 | `b255bce6` | `ROOT_OR_SETCONF_PROGRESS`（`PASS-WITH-CAVEATS`，`ba9e1152`）：`0xBA=1` 消除崩溃，`rtclock_intr=50014`，`setconf()` 返回（`0x66`/`0x38`），`vfs_mountroot()` 返回 `ENODEV (19)`（`0x68=0xef000013`） |
| 30 | exp-30 页 `0fdeb572` | `0x86=50016`，等待窗 1.001002 s，rate 49965.9 Hz storm，`vfs_mountroot` ENODEV（详见 EV30 RESULT） |
| 31 | `78773227` | 等待窗 27.263789 s 不返回，rate 1521.5 Hz 无 storm，`0x67/0x68` 双 0（两里程碑均未达），时钟持续运行（详见 EV31 RESULT） |
| 30B | `9d63edf8` | 首跑（第三十二次上机）：boot/capture 双 rc0，新页 `7a2184ea`，解码 rc0 自带 `INCONCLUSIVE-ATTRIBUTION`（W=6 风暴形，早窗快照跨窗混叠，C6-LONG-SLEEP，C7 作废入 LEARN），ENODEV 复现与 exp-30 同型；raw 交编排独立对比，裁决待入 |

## 长期约束

任何构建、打包、回读或设备动作前，按顺序读取 `GOAL.md`、`LIVE-TARGET.md`、
`STATE.md`。设备工作只由主线程执行，并且需要已提交的 RUN-PLAN、通过的 G0
和 `.device.lock`。零持久写。禁止 flash、erase、GPT、RPMB、eFuse、relock，
禁止 `oem debug readq` 读取 `0xa0000000` 及以上地址。可读窗口是
`0x859e0000..0x9fffffff`。

编译在 GitHub Actions 上执行；本机只做工作树、临时件和产物下载。
`/Volumes/Mobile/UniXNU-build/` 放源码缓存、产物、备份和原始捕获。
Xcode 固定在 `/Applications/Xcode.app`（13 GiB，内置盘），禁止迁移或软链。

## 当前卡点

30B 首跑裁决已入账（17:05，EV30B ADJUDICATION.md）：
INCONCLUSIVE-ATTRIBUTION 维持；30B=exp-30 基线仪器版，ENODEV 复现
是预期非回归；H1 检验场归 order-40（exp-31 形态）。order-39 已落库
（2528b1f+a66926c，binding 44 新 sha 8d410911）。CI 回收（17:1x）：
validation 48955342458 success（focused 1011P）；native 48955496806
failure——build.log :52827 miniamfi_entitlements.cpp:61
OSUnserializeXML 二参 NULL 调用歧义（OSUnserialize.h :67/:93 两
候选），编译期缺陷；R6=编译可达性证实、链接面未检验。修复批已
核验落库 f17d0e9（六件一笔，patch a39c9470/manifest 035a1fd7/
provenance 6508b27b；主线 fresh focused 带 XNU_PINNED_SOURCE
180P/1S 64.82s，分歧归因=环境变量缺失；全套子代理 1364P），push
判等 PUSH_EQUAL f17d0e9；native 48960239602 已回收 success（24 步
全 success，零真编译错误，nm 实证两重载+miniamfi 四查询符号在位，
R6 编译+链接双面闭案；kernel 8398ed8d/13436248 B 契约三方 sha 判
等，phase_a_amfi.patch_sha256==a39c9470；产物落
round-native-success-20261212-1805，33/33 OK）；证据
round-native-r6-20261212-1714（13/13 OK）+
round-miniamfi-fix-20261212-1725（12 件）。32e5add 双 CI
48955867342/48955867382 双 success。order-40 四裁决入账（编排独立
复核无异议）：A1 阶梯锚（1=达尾/2=flush 调用前/3=flush 返回后）已
重派 a7e711d0（round-mountroot-order40-s7-20261212-1725，v1 不动）；
A2 追认 bit0 修正（bit63 恒 1/zalloc 指针对齐/buf_hdr_zone 三实证，
S3/S4 不动）；A3 采纳 memdev 两早退补 0xCA 高 32 位计数（M3-b 全
覆盖）；A4 维持 S6；C7 复扫修正恰两笔。基链 pin 8c9411fa 无需
rebase，独立 exp40 清单不混 order-39，baseline=exp-31 页 526471c4；
编排 exp40-compare-plan.md 已备产。a7e711d0 S7 v2 已交回
（e3c142d3/29 hunk/自检 33 PASS/apply-reverse 全 rc0，偏差两项
如实登记），主线核验与 exp40 清单/binding/门禁链待办，未接线未
上机。sleepy 备份旧链 bu4u1bf01 exit 144=协作方 17:19 收敛单写者
所致，判等与删源均归 e3d6cc 待其收口通报；残窗批 a7898a67 已交齐
抑验（78/78 OK），A1-A4 待主线裁决（等 17415 复核回执一并裁）。
/tmp 清理：linkedgate 闭、claude-501 划界 17 目录删（62M→44M）。
58622 两函签核收讫（67.60/67.61）。exp40 草案已交回并双重核验
全绿（12/12 OK+基链 8c9411fa 99 版恰一命中+主线独立重放 rc0 ALL
GREEN，MAINLINE-VERIFY 53fdec79），G1 落库 aa660a6（24 用例契约+
接线五面）。G2 首派 native 48965231985 与同 head 两 CI 三红已修复
三笔：8b2ada6 TF 清单钉重绑（TF 48965785414 success）、57b4014
binding 计数 45 成对补笔（validation 48966304517 success focused
1037P=1013+24）、d3ebcc5 两链 driver_artifact 重绑 TF run
48965785414+exp40 两件 canonical 化（两链 audit
source-bound-verified；exp30b-v1 冻结链不动；新 sha provenance
ecbbbf80/manifest 64ed6ade/fallback-v3 c30211d6）。G2 已回收：native
48967280079 completed success（headSha 判等 d3ebcc5，24 步全
success；kernel 契约哈希闭包五向判等 6e4dc340…/13434992 B，
candidate 逐字节同；build.log 27 处 error: 全字面量噪声；nm 实证
_hfs_mountfs/_buf_flushdirtyblks/_vfs_mountroot（含 .cold）/
_iskmemdev 在位；四工件落 round-exp40-native-success-20261212-1924，
28/28 OK，G2-RECEIPT 52886db6，编排独立实核全过）。d3ebcc5 三 CI
48967255171/175/179 全 success；baaea48 validation 48967531997
success（1037P/72S/539sub）。G3 package 48968635211 已派已回收
success（钉枝 ci-pin/exp40-d3ebcc5，六参 API 实测锚；zip sha
1e73d373… 判等 API digest；七件实测 sha 齐；kernel_prefix=
6e4dc340cd2e8f48 由 kernel.macho 实算钉定，非 30B 值；boot3.img
Y35AXNU1@0xa68+内嵌二进制 8 字节 prefix@0xa70 判等（packer
package_native.py :122-125 实证形态）；boot-args C 串@0x6c NUL
锚定判等；kernel-artifact run/head/sha 交叉判等；qualification
device_run_allowed=false 不变；实物双落 artifacts/48968635211/
ramboot-unpacked+round-exp40-package-success-20261212-1948，
10/10 OK，G3-RECEIPT 落盘）。G4 阶段件离线备产子代理在跑（25 槽
契约+M0-M6+矛盾锁+探针矩阵+两处三键硬锁升恰四键约束已送达）。
下一步：G3 21 键回填+kernel_prefix 三写点同批（三回填锁先红后绿，
binding 落库改造 experiment_manifest_sha256→64ed6ade/
experiment_source_provenance_sha256→ecbbbf80）→G4 交回核验与 G3
批串行落库→G5 LINKED-GATE→G6 bound=true→G7 run-plan BOUND→G8
G0→G9 恰一次 boot→G10 解码判读→残窗批裁决落库→order-41/42
串行接力。
双锁 absent，device_run_allowed=false，失败即 false 无重试。/tmp
三大件呈批与 __file__ 落库两问仍悬置等用户。历史根挂载卡点由
order-40 仪器发与后续预链接批处置，详见 LOG。
