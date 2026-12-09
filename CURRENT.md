# CURRENT — UniXNU Y35A

派生摘要。权威来源是 `LIVE-TARGET.md`、`STATE.md` 和
`docs/coordination/claude-codex-sync/LOG.md`。更新时间：
2026-12-09T20:50:00+08:00。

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

## 下一动作

会话目标指令（GOAL 契约）已锁定沿当前分支推进 `exp-30`，无需再等待路线拍板。
15 处汇编分号修复已应用并提交（`a83aca7`，gic-v1 14 处 + 0004 1 处，第 155/194/753
行由 33 号补丁接管），manifest 哈希闭包已重绑定（`d3dda6b`，58 项实测零失配）。
下一步：把独立反证的 9 项有效发现合并进 exp-30 单变量设计（冻结共同加载器、
HFS 专用 patch、同内核正负对照、全返回路径槽位、完整 provenance），补齐解码器
回归测试与 CI 测试绑定，再定位 `50 kHz` 定时器风暴。本地提交持续自主进行；
`git push` 与任何上机仍分别受用户批准闸门与 `device_run_allowed=false` 约束。

## 仍然有效的环境规则

- Xcode 固定在 `/Applications/Xcode.app`（13 GiB，内置盘），禁止迁移、软链到
  外盘，也禁止把模拟器、SDK 或任何本地编译依赖搬到外盘。
- 内盘只做本机工作树和临时件；产物一生成就放
  `/Volumes/Mobile/UniXNU-build/artifacts/`。
- 本机编译结果不能替代 GitHub Actions 的正式证据。
