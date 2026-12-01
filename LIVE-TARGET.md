# UniXNU 实时目标

更新时间：2026-12-01T05:24:37Z。唯一目标仍是让 iOS 12.4.1 在 vivo Y35A 真机启动并可交互。当前没有 Y35A launchd PID 1、SpringBoard 或触摸响应证据；D1、D2、D3 均未达成。

## 最终验收

- D1：同一组镜像连续三次进入 launchd PID 1，每次稳定十分钟且无 panic 或看门狗复位。
- D2：显示 SpringBoard 主屏幕，触摸和实体按键产生可观察响应。
- D3：P0、P1 驱动逐项取得功能性确认；P2 通过升级阶梯或形成有证据的暂不可行结论。

## 当前阶段：prelink-only package 修复已通过 package gates；EOF 状态文档修正待 host validation

分支 `codex/unixnu-ci-package-v2` 的功能修复已推送于 SHA `4a85020115532d940a78891befa28c76232873c0`；当前仅有状态同步与 EOF 空行修正待推送。仓库 `lingion/UniXNU-y35a-private` 按用户要求保持 PUBLIC。所有 UniXNU 构建、测试、静态门禁、打包和哈希闭包只在 GitHub Actions。本轮没有操作设备、TF 卡、USB、fastboot、adb、串口或持久分区；`device_run_allowed=false`。

- Native execute run `46577663252` succeeded on parent SHA `302aba040ed97efcdd6dc4bee74aa61ca5c5c281`, not on the current branch tip. Kernel SHA-256 `f51eb83e3ca9b3146d2b4b880a1593062dce397589eb46f0c2cc2324b99cbf03`, 12,852,272 bytes; artifact `15453941641`, digest `sha256:41212985610d85cb1dab58b9cb7e74abd376c1051ec732e6bd1c6f0d80d2cd9f`.
- Package run `46579694266` also belongs to parent SHA `302aba040ed97efcdd6dc4bee74aa61ca5c5c281`. Its package job succeeded; after rerunning only the failed TF job, it produced TF artifact `15455625337`, digest `sha256:de0be457e808904274f2e2f34c93b30d341ea9186b3325e7dcb8b4fccc5c57a7`. The internal 4 GiB image SHA-256 is `7ac5a1292feff20796a1039e47f72acee7e9308865ee1be6286b6fbf99f531d8`, APFS UUID `148A8CE6-4BB8-4FF8-9DD6-097B130E4907`. Its report remains `bootable=false`, root selection unverified, card binding pending and eMMC fallback unverified. Do not consume these parent-SHA artifacts for the current branch tip.
- 确切 stock boot 输入 `/Volumes/Mobile/unixnu-research/evidence/y35a-20261102/stock-boot.img` 已只读核对，Git 跟踪副本一致；无需重做 intake。`/Volumes/Mobile` 上用户给出的精确路径允许只读复核，不做整卷扫描或写入。
- Prelink-only 默认 TF branch 修复已在 `4a85020` 推送。Package validation run `46582382894` 在该 SHA 成功：package contracts、fallback-v3 exact-XNU source gate 和 APFS pre-root gates 全通过；因为是 push 事件，package/prelink/TF artifact jobs 均跳过，没有新产物。Host validation run `46582382884` 失败在 `Check tracked text`：Actions 报 `LOG.md:3654: new blank line at EOF`。当前只移除这处末尾空行并补记该 CI 失败的 lesson，待下一 SHA 的 Actions 验证；本机未运行 diff check 或测试。

## 下一步

1. 推送仅修正文末空行与状态记录的后续提交，等待该 SHA 的 `Check tracked text` 和 package validation 终态。
2. 对最终 SHA 运行 native plan/execute、prelink、package/root-tree、stock-QCDT TF intermediate，再让精确 prelink candidate 进入 TF external-root `boot3` consumer；所有输入必须绑定同一目标 SHA。
3. 继续闭合 APFS root selection、`/private/var` Data mount、card binding 和 eMMC root/fallback；任何当前 CI artifact 都不等于设备启动证据。

PUBLIC、CI-only、无设备/TF/持久写入约束保持有效。D1/D2/D3 仍为 NOT_MET。
