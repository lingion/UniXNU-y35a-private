# UniXNU 实时目标

更新时间：2026-12-01T03:17:12Z。唯一目标仍是让 iOS 12.4.1 在 vivo Y35A 真机启动并可交互。目前没有本轮 Y35A launchd PID 1、SpringBoard 或触摸响应证据；D1、D2、D3 均未达成。

## 最终验收

- D1：同一组镜像连续三次进入 launchd PID 1，每次稳定十分钟且无 panic 或看门狗复位。
- D2：显示 SpringBoard 主屏幕，触摸和实体按键产生可观察响应。
- D3：P0、P1 驱动取得功能性确认；P2 通过升级阶梯或形成有证据的暂不可行结论。

## 当前阶段：native kernel 成功；prelink segment placement 修复待 Actions 验证

仓库 `lingion/UniXNU-y35a-private` 按用户要求保持 PUBLIC。所有 UniXNU 构建、测试、静态门禁、打包和哈希闭包只在 GitHub Actions。本轮没有操作设备、TF、USB、fastboot、adb、串口或持久分区；`device_run_allowed=false`。本机只读核对了用户指出的移动盘精确 stock-boot 路径，没有扫描或写入整个卷。

- 分支 `codex/unixnu-ci-package-v2` 当前推送 tip 为 `f6ba1d8b24b61bdaa2e8257829af956d8429f0a7`。native plan `46556790185` 与 execute build `46557884877` 均成功。kernel artifact `15445146043`，API digest `sha256:a9ed15972b0ae96669d5fded5d72776a95a91a01e7337d87f6ddf960ff012ab7`；kernel SHA-256 `bb0ecfd4e25f9de12c0853040f4f7834b736c3d06022b4ec01e592b1e309bbff`，12,852,272 bytes。provenance 绑定 XNU 4903.270.47、八个 ordered patches、统一 TF/eMMC `libQcomStorage.a`，以及 APFS pre-root source patch；runtime qualification 仍为 false。
- 同 SHA package run `46559490953` 成功，生成 RAM diagnostic package、root-tree 和 System source artifacts；stock-QCDT TF/APFS intermediate run `46560211369` 成功，artifact `15446012023`，digest `sha256:e4c76bc7f436b0947c36ca3e8680a9151a38da2a22874d596c11f7c9846be6f6`。其 APFS image SHA-256 `973f5932667e227c0e2ea6469be244d42fd428cf04ef31e8d5f55cf4eaa599c3`，大小 4,294,967,296 bytes。报告资格仍为 intermediate/unqualified：root selection 与 root mount 未验证、card binding pending、eMMC fallback 未验证、bootable=false、device_run_allowed=false。
- 精确 prelink consumer run `46561877532` 失败，原始报告 artifact `15445059026`，digest `sha256:fa3ce872178007259ab9dbb8ae4eb1ca0dad989a287af2bde06baf9b59db2ed3`。pinned XnuPrelink 收到默认 `slide=0` 后，在 selected component segment 与 native `__TEXT_EXEC` 相交检查处中止；因异常发生在 planner 完成 inventory 之前，报告里的空 `selected_components` 不能解释为 root selection 为空。
- 根因已对照 native provenance、16G102 kernelcache 段记录和 pinned XnuPrelink 源码：两边的 `__PRELINK_TEXT` 起点不同。native 空 placeholder 为 `0xfffffff004004000`，16G102 原段为 `0xfffffff005ca0000`；唯一 anchor-derived slide 为 `-0x1c9c000`。空 placeholders 是 emitter 要求的段插槽，并非必须预先有非零容量。修复不使用任意 slide，而从本次实际 Mach-O segment commands 推导，并在 CI 报告每个 selected KEXT segment、未映射范围和 native collision witness。
- 用户指出的 `/Volumes/Mobile/unixnu-research/evidence/y35a-20261102/stock-boot.img` 已按精确路径只读复核：67,108,864 bytes，SHA-256 `92611f876a022fb5af1138f0591f5dafe2b359a226b2f0b28d292211f2fec012`。跟踪副本大小与 SHA 完全一致；Actions run `46323458287` 已从该输入提取 stock QCDT。该资产没有丢失，也不需要重做 intake。
- 当前未提交改动包括 anchor-derived prelink placement、四个 coalesced segment 与 section-slot 校验、所有 cache component overlap 和 selected component collision 诊断、emitter 输出 VA/size 复核、正负合同测试、prelink workflow 强制证据和中英文 prelink 说明修正。它们尚无 Actions 结果。

## 下一步

1. 将当前 prelink placement 修复、对应 lesson 和状态同步为一个主题清楚的提交，推送到现有 PUBLIC topic；先看该 SHA 的 host/package validation 终态，尤其是新增 prelink 合同测试。
2. 对通过验证的最终 SHA 执行一次 `execute=false` native plan，确认八个 patch、双驱动 archive 与来源绑定；随后执行一次同 SHA native build，因为 package consumer 的精确提交门禁要求 kernel 与 package source SHA 一致。
3. 用新 kernel artifact 和同 SHA package source 运行 prelink consumer。必须看到 anchor-derived slide、四个 coalesced ranges、每个 selected KEXT segment 的碰撞/映射报告及 emitted segment geometry 全部通过；之后继续处理实际报告中的符号闭包或 emitter 错误，不重复旧的 `slide=0` 输入。
4. prelink 通过仍不代表系统可启动。继续闭合 APFS KEXT root 前注册、TF root selection、`/private/var` 挂载、eMMC root 与 fallback，再按设备合同和 G0 申请一次真机验证。

设备资格仍关闭；所有离线产物均未获真机启动资格。D1/D2/D3 保持 NOT_MET。
