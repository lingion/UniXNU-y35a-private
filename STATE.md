# UniXNU Y35A 状态

更新时间：2026-12-09T20:50:00+08:00。`device_run_allowed=false`；已上机
二十九次（`Y35A-EXP-20261208-29` 已裁决为 `PASS-WITH-CAVEATS`），零持久写，
`.device.lock` 不存在。D1、D2、D3 均 `NOT_MET`。

## 环境事实（已实测）

- 一切编译、单测、源码应用与静态检查均在 GitHub Actions 执行；本机仅存放
  工作树与 `/Volumes/Mobile/UniXNU-build/artifacts/` 产物。
- 官方 `UniXNU` 上游已本地同步至 `0ae5817`（20 个子模块匹配远端 HEAD）及
  10 个独立仓；外部参考 `UniXNU-kenzo`（`cefdb82b`）与 `hakios-xnu-kernel`
  （`e72c3edd`）已镜像至本机。
- 设备 `efff9d92` 处于 `fastboot`（`lk2nd-msm8916`），`device_run_allowed=false`。

## 2026-12-09 审计与 exp-30 设计已就绪

- 完成全面审计（`docs/audit/2026-12-09-wheel-reinvention-and-rigor-audit.md`）：
  定位 7 类重复造轮子与 P0/P1/P2 缺陷（含 14 处未修内联汇编分号截断、`exp-29`
  约 `50 kHz` 定时器风暴、缺失 `MD5Init`、CI 只跑 5/74 测试与 `prelink` 跳过）。
- 已交付统一解码器 `scripts/y35a/decode_y35a_page.py`，修正 `REFERENCES.md`
  假哈希与 `scripts/ci/run_y35a_prelink.py` 过期硬编码，并完成 `exp-30`
  `REFERENCE` 与 `DESIGN`（`docs/board/exp30-reference-and-design.md`）。

## 下一动作

GOAL 契约已锁定沿当前分支推进 `exp-30`。15 处汇编分号修复已应用
（`a83aca7`），r208 三组 manifest/provenance 哈希闭包已重绑定并实测
（`d3dda6b`，58 项零失配）。接下来：

1. 合并独立反证 9 项有效发现进 exp-30 单变量设计（冻结共同加载器/仪器、
   HFS 专用 patch、同内核正负对照、全返回路径槽位、完整 provenance）。
2. 解码器 TDD 回归测试入 CI，补齐 validation 只跑 5/74 测试的绑定缺口。
3. 定位 `50 kHz` 定时器风暴根因后，再接入完整加密提供者与 HFSX 根挂载。

本地提交自主；push 与上机仍受用户批准与 `device_run_allowed=false` 约束。

## 禁止

flash、erase、GPT、RPMB、eFuse、relock、adb 数据操作、`device_run_allowed=false`
期间任何上机、`oem debug readq >= 0xa0000000`、覆盖备份/LKG/账本。
