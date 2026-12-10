# CURRENT — UniXNU Y35A

派生摘要。权威来源是 `LIVE-TARGET.md`、`STATE.md` 和
`docs/coordination/claude-codex-sync/LOG.md`。更新时间：
2026-12-10T09:50:00+08:00。

## 任务状态

D1、D2、D3 均 `NOT_MET`。已上机二十九次，全部 RAM-only，零持久写，`.device.lock`
未持有，`device_run_allowed=false`。`exp-29`（`27132c2`，内核 `b255bce6...`）已裁决
为 `PASS-WITH-CAVEATS`：内置 `SHA256_Init` 回退 `0xBA=1` 生效，`IOFindBSDRoot` 找到
`md0`（`0x6E`/`0x6F`），`setconf()` 返回（`0x66`/`0x38`），`vfs_mountroot()` 因
`kernel.macho` `__PRELINK_*` 为空、`_vfstbllist` 仅有 `nfs`/`devfs`/`routefs` 而对
HFSX `ramdisk-hfs.raw` 返回 `ENODEV (19)`（`0x68=0xef000013`）。

2026-12-09 已完成官方 `UniXNU` 上游全量同步（主仓 `0ae5817`、20 个子模块与 10 个
独立仓库）、外部高匹配参考仓（`UniXNU-kenzo` `cefdb82b`、`hakios-xnu-kernel`
`e72c3edd`）本地镜像、全仓重复造轮子与严谨性审计（发现 14 处未修内联汇编分号、
`50 kHz` 定时器中断风暴、`MD5Init` 缺失与 CI 漏测等），并已交付统一解码器
`scripts/y35a/decode_y35a_page.py`、修正 `REFERENCES.md` 与
`scripts/ci/run_y35a_prelink.py`，完成 `exp-30` 参考检索与实验设计。

2026-12-09 夜间已完成：exp-30 单变量拆分修订定稿（`ece4934`，唯一变量 15 处
汇编分号修复，H-EXP30-ASM 对 H-A1/H-A2，7 新仪器槽，minicrypto+HFS 移入
exp-31）；解码器 exp-30 契约 TDD 入 CI（`02c9d52`）；validation pytest 绑定
7 扩至 29 文件（`1362654`）并配套孤儿契约守卫（`71e6e89`）、arm driver 存在性
守卫（`6cfd648`）、combined_root_control 守卫修复（`9e86123`）；审计第四节补记
整改终态与 TF 三缺口实物复核（`6c0da75`：card-detect 恒真、gpt_ok 名实不符、
TF UUID 与 eMMC 回退未绑定）。全套本机 4 failed 643 passed 75 skipped，
4 失败均本地环境性，CI 预期绿。

2026-12-10 凌晨完成 exp-30 CI 闭包并升 BOUND：pin head `925773a` 经用户批准
推送，三个真实 Actions run 全部 success（validation `48339915769` 322 passed
69 skipped 228 subtests；native `48345783934` 内核 `eb1c6a3f...`；package
`48355389425` boot3.img `5d6f7b7e...`，包内 SHA256SUMS 29/29 OK）。PROBE-GATE
与 LINKED-GATE（15 修复位全命中、三代基线镜像 15/15 反证、7 仪器槽、SHARED
26846 函数归一化判等）双门禁 rc=0；`exp30-binding.json`（sha256 `b6a0ca66...`）
生成并离线复演 boot 脚本全部校验分支通过，run plan 升 BOUND（`8b284a9`、
`b3a1abf`）。分支头被协作者 exp-31 vendor 工作推进至 `0ab783b`：exp-30 相关
文件自 pin head 至新头 diff 为空，引脚锚定 pin head blob，隔离已登记。
2026-12-10 晨核实：三笔证据提交（`8b284a9`/`b3a1abf`/`0d05a0e`）已随协作侧
exp-31 提交（`09ce0a5`/`a5153b3`）一并落远端，GitHub API 分支头判等本地
HEAD `a5153b3`；新头 validation run `48393509551` success，exp-30 全部输入
文件自 `0d05a0e` 至新头 diff 为空。

## 下一动作

会话目标指令（GOAL 契约）已锁定沿当前分支推进 `exp-30`。CI 侧闭包已齐备，
run plan 已 BOUND 且已在远端，Device operations 第 1 步的推送前提已满足。
下一步：用户明确批准后执行一次 G0+download+boot → capture → 解码 →
独立裁决；exp-30 裁决后按前置门禁进入 exp-31，风暴未解释则插 exp-30b。
本地提交持续自主进行；`git push` 与任何上机仍分别受用户批准闸门与
`device_run_allowed=false` 约束，BOUND 本身不构成上机许可。

## 仍然有效的环境规则

- Xcode 固定在 `/Applications/Xcode.app`（13 GiB，内置盘），禁止迁移、软链到
  外盘，也禁止把模拟器、SDK 或任何本地编译依赖搬到外盘。
- 内盘只做本机工作树和临时件；产物一生成就放
  `/Volumes/Mobile/UniXNU-build/artifacts/`。
- 本机编译结果不能替代 GitHub Actions 的正式证据。
