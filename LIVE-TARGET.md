# UniXNU 实时目标

更新时间：2026-12-09T23:14:00+08:00。唯一目标仍是让 iOS 12.4.1 在 vivo
Y35A 真机启动并可交互。D1、D2、D3 均 NOT_MET。

## 当前阶段：exp-30 候选 CI 侧准备完成，待批准推送后走真实 Actions 门禁

`exp-29`（`27132c2`，内核 `b255bce64ed01fefba76933afc9e26fb5d706ccc8086219ae4ab83b87f538b40`）已完成一次 RAM-only 启动与捕获（`ba90a52316fa3131a98f9ff30e332b032d299668e7d9105e2f9e2b3c3a87c38c`，`.device.lock` 已移除，`device_run_allowed=false`），并由独立只读子代理 `ba9e1152` 裁决为 `PASS-WITH-CAVEATS`。

2026-12-09 已完成四项主线推进工作（全部离线；第 1–3 项未改动补丁与清单，第 4 项为经字节级重推导验证的分号修复及其配套哈希重绑定）：
1. **官方上游与外部参考全部同步到本地**：官方 `UniXNU/UniXNU` 主仓同步至 `0ae5817`（含 20 个子模块全部对齐远端 HEAD）及 10 个独立组织仓库；克隆可复用 BSD/MIT 外部参考 `CodeDevB7/UniXNU-kenzo`（`cefdb82b`）与 `oosexgang/hakios-xnu-kernel`（`e72c3edd`），并修正了此前 [REFERENCES.md](file:///Users/lingion_k/unixnu-ci-package-worktree/REFERENCES.md) 将 6 个仓库写成同一假哈希的错误。
2. **完成重复造轮子与严谨性全面审计**：交付 [2026-12-09-wheel-reinvention-and-rigor-audit.md](file:///Users/lingion_k/unixnu-ci-package-worktree/docs/audit/2026-12-09-wheel-reinvention-and-rigor-audit.md)，定位 P0 级隐患（已合入补丁中仍有 14 处 Apple Mach-O 内联汇编分号截断、`exp-29` `50,014` 次约 `50 kHz` 定时器中断风暴）以及 7 类重复造轮子（碎片加密回退缺 `MD5Init`、私改内嵌版 `ArmCpu`、重复 `QcomSdcc`/`QcomSdcard` 驱动、未预链接内核配 HFSX 镜像、窄桩 AMFI、4,258 行复制粘贴的 `expNN_*.py` 脚本等）；已落地统一解码器 [decode_y35a_page.py](file:///Users/lingion_k/unixnu-ci-package-worktree/scripts/y35a/decode_y35a_page.py) 并修复 [run_y35a_prelink.py](file:///Users/lingion_k/unixnu-ci-package-worktree/scripts/ci/run_y35a_prelink.py) 过期版本硬编码。
3. **完成 `exp-30` 参考检索与实验设计**：交付 [exp30-reference-and-design.md](file:///Users/lingion_k/unixnu-ci-package-worktree/docs/board/exp30-reference-and-design.md) 与 [exp30-integration-plan.md](file:///Users/lingion_k/unixnu-ci-package-worktree/docs/board/exp30-integration-plan.md)（minicrypto 4903 适配 + HFS 静态 `vfs_fsadd` 编入）。GOAL 契约已锁定沿当前分支推进 `exp-30`，不再等待路线拍板；独立反证 9 项有效发现的合并修订进行中。
4. **15 处内联汇编分号修复已落地**：`a83aca7` 将提交版外科工具应用于 gic-v1（14 处）与 0004（1 处）补丁，第 155/194/753 行由 33 号补丁接管；`d3dda6b` 重绑定 r208 三组 manifest/provenance 哈希闭包（58 项 sha256 实测零失配）。`50 kHz` 定时器风暴根因定位仍待做。

2026-12-09 夜间追加（全部离线、本地提交、未推送）：

5. **exp-30 单变量拆分修订定稿**（`ece4934`）：exp-30（`Y35A-EXP-20261209-30`）唯一变量为 15 处汇编分号修复（`a83aca7`），假设 H-EXP30-ASM 对 H-A1（`DECREMENTER_MIN=0xA` 高频重编程）与 H-A2（GICv2 PPI19 电平未清）；新增 7 个仪器槽 `0x61/0x62/0x63/0x64/0x69/0x6A/0x6B`，成功判据为中断率降到 5000 Hz 以下或形成有裁决价值的证伪。minicrypto+HFS 整体移入 exp-31，前置门禁为 exp-30 已裁决且风暴已解释；风暴仍在则插 exp-30b。
6. **解码器契约与 CI 测试绑定收敛**：解码器 exp-30 槽位标签与 INCONCLUSIVE 契约 TDD（`02c9d52`，16 用例含 exp-29 真页对照，exit 2=RESERVED_SLOT_VIOLATION、exit 3=INCONCLUSIVE）；validation pytest 绑定 7 扩至 29 文件（`1362654`），配套孤儿契约 30 条登记与收集守卫（`71e6e89`，工件恢复自动重新纳入）、arm driver 用例粒度存在性守卫（`6cfd648`）、combined_root_control 守卫式 conclusion 检查与过期窗口锚点修复（`9e86123`，真实红绿记录）。全套本机 4 failed 643 passed 75 skipped，4 个失败均本地环境性（lzss 依赖、macOS /private/var 解析差异），CI ubuntu 环境预期绿。协作者交付 minicrypto order 35 补丁与红绿契约（`690ed0d`）、validation 接入两个 pinned 源（`90d18db`）、exp-29 风暴根因静态分析（`c8ded79`）。
7. **审计第四节补记与 TF 主线缺口实物复核**（`6c0da75`）：card-detect 恒真且全仓无消费者（NativeSdcard.cpp:14）、`native_sdcard_gpt_ok` 实为 sector0 读成功而非 GPT 校验（NativeSdcard.cpp:154）、TF 卷 UUID 与 eMMC 回退未绑定（combined_root_control 契约锁 `emmc_fallback_bound: False`）；五处跨 run 顶层 conclusion 断言（y35a-ci-package.yml 598/668/713/816/1299）核对为合法跨 run 域，与同 run 守卫口径一致。TF 三缺口是设备写卡前置条件，归 exp-31 及后续 TF 主线。
8. **exp-30 候选 CI 侧准备完成**（2026-12-09 深夜，本地提交）：`b1fa807` 七仪器槽观测补丁 `patches/xnu/native-y35a-exp30-instrumentation-v1.patch`（sha256 `2ca1e726...`）入 fallback-v3 链 order 35，全部 gPanicBase 守卫、只写不改控制流（0x6B 经 `Y35A_EXP30_DEC` 表达式包裹逐 return 一比一），契约测试 `tests/test_y35a_exp30_instrumentation.py` 19 用例 TDD 红绿（红态 16 failed），manifest/provenance 同步接线并重绑 `source_provenance_sha256=804b7a4e...`；`2c00651` minicrypto 口径改 exp-31/order 36、validation pytest 列表 29 扩 30 文件；`225edf5` run plan 草案 `evidence/run-plans/Y35A-EXP-20261209-30-run-plan.md`（DRAFT，四项设计裁决与七槽语义入档，CI 证据留待推送后填真实值升 BOUND）。全套本机 4 failed 664 passed 73 skipped，4 失败同前均本地环境性。

## 禁止事项

- 禁止在 `device_run_allowed=false` 期间执行任何真机启动或写入操作。
- 禁止在未取得用户明确确认前修改主线架构路线、执行 `git push`/tag/发布或重跑已锁定引脚的包（本地 commit 按 commit-sop 自主进行）。

## 前序实验摘要（exp-24 .. exp-29）

- `exp-24`（`bd535d06`）：`T0`，整机启动期间 `0x86=0`。
- `exp-25`（`d4460983`）：`ROUTE_NOT_REACHED`，`0x90..0x95` 全 0。
- `exp-26`（`094b1c50`）：`GIC_INIT_OK_NO_IRQ_DISPATCH`（`PASS-WITH-CAVEATS`）。
- `exp-27`（`ac070b22`）：`CONFIRMED_PPI19_MASKED`（`PASS-WITH-CAVEATS`）。
- `exp-28`（`4a36da46`）：`H5 LATER_PANIC`（`PASS-WITH-CAVEATS`），证实 PPI 19 触发 `rtclock_intr=43`，暴露 `SHA256_Init` 空表崩溃。
- `exp-29`（`b255bce6`）：`ROOT_OR_SETCONF_PROGRESS`（`PASS-WITH-CAVEATS`），内置 `SHA256_Init` 生效，`setconf()` 返回，`vfs_mountroot()` 对 HFSX 返回 `ENODEV (19)`。
