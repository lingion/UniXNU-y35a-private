# UniXNU 实时目标

更新时间：2026-12-09T20:50:00+08:00。唯一目标仍是让 iOS 12.4.1 在 vivo
Y35A 真机启动并可交互。D1、D2、D3 均 NOT_MET。

## 当前阶段：完成全面审计与上游本地同步，exp-30 进入 REFERENCE 与 DESIGN 就绪状态

`exp-29`（`27132c2`，内核 `b255bce64ed01fefba76933afc9e26fb5d706ccc8086219ae4ab83b87f538b40`）已完成一次 RAM-only 启动与捕获（`ba90a52316fa3131a98f9ff30e332b032d299668e7d9105e2f9e2b3c3a87c38c`，`.device.lock` 已移除，`device_run_allowed=false`），并由独立只读子代理 `ba9e1152` 裁决为 `PASS-WITH-CAVEATS`。

2026-12-09 已完成四项主线推进工作（全部离线；第 1–3 项未改动补丁与清单，第 4 项为经字节级重推导验证的分号修复及其配套哈希重绑定）：
1. **官方上游与外部参考全部同步到本地**：官方 `UniXNU/UniXNU` 主仓同步至 `0ae5817`（含 20 个子模块全部对齐远端 HEAD）及 10 个独立组织仓库；克隆可复用 BSD/MIT 外部参考 `CodeDevB7/UniXNU-kenzo`（`cefdb82b`）与 `oosexgang/hakios-xnu-kernel`（`e72c3edd`），并修正了此前 [REFERENCES.md](file:///Users/lingion_k/unixnu-ci-package-worktree/REFERENCES.md) 将 6 个仓库写成同一假哈希的错误。
2. **完成重复造轮子与严谨性全面审计**：交付 [2026-12-09-wheel-reinvention-and-rigor-audit.md](file:///Users/lingion_k/unixnu-ci-package-worktree/docs/audit/2026-12-09-wheel-reinvention-and-rigor-audit.md)，定位 P0 级隐患（已合入补丁中仍有 14 处 Apple Mach-O 内联汇编分号截断、`exp-29` `50,014` 次约 `50 kHz` 定时器中断风暴）以及 7 类重复造轮子（碎片加密回退缺 `MD5Init`、私改内嵌版 `ArmCpu`、重复 `QcomSdcc`/`QcomSdcard` 驱动、未预链接内核配 HFSX 镜像、窄桩 AMFI、4,258 行复制粘贴的 `expNN_*.py` 脚本等）；已落地统一解码器 [decode_y35a_page.py](file:///Users/lingion_k/unixnu-ci-package-worktree/scripts/y35a/decode_y35a_page.py) 并修复 [run_y35a_prelink.py](file:///Users/lingion_k/unixnu-ci-package-worktree/scripts/ci/run_y35a_prelink.py) 过期版本硬编码。
3. **完成 `exp-30` 参考检索与实验设计**：交付 [exp30-reference-and-design.md](file:///Users/lingion_k/unixnu-ci-package-worktree/docs/board/exp30-reference-and-design.md) 与 [exp30-integration-plan.md](file:///Users/lingion_k/unixnu-ci-package-worktree/docs/board/exp30-integration-plan.md)（minicrypto 4903 适配 + HFS 静态 `vfs_fsadd` 编入）。GOAL 契约已锁定沿当前分支推进 `exp-30`，不再等待路线拍板；独立反证 9 项有效发现的合并修订进行中。
4. **15 处内联汇编分号修复已落地**：`a83aca7` 将提交版外科工具应用于 gic-v1（14 处）与 0004（1 处）补丁，第 155/194/753 行由 33 号补丁接管；`d3dda6b` 重绑定 r208 三组 manifest/provenance 哈希闭包（58 项 sha256 实测零失配）。`50 kHz` 定时器风暴根因定位仍待做。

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
