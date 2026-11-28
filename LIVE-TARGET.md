# UniXNU 实时目标

更新时间：2026-11-28T20:29:55Z。最终目标仍是 iOS 12.4.1 在 vivo Y35A 真机启动并可交互。D1、D2、D3 均未达成；没有当前候选的真机启动或 SpringBoard 证据。

## 最终验收

- D1：同一精确镜像在 Y35A 上连续三次进入 launchd，每次稳定运行十分钟，并有绑定镜像的新鲜证据。
- D2：显示真实 SpringBoard 主屏幕，触摸和实体按键产生可观察响应。
- D3：完成驱动矩阵的功能性验收。
- CI、APFS 控制镜像、Data seed 和外置 root 诊断包都只是中间产物，不能替代真机验收。

## 当前阶段：System/Data APFS 镜像闭环

所有 UniXNU 编译、测试、静态门禁、package/image 验证只在 GitHub Actions。本机未运行 UniXNU 构建或测试；本轮未操作设备、TF、USB、fastboot、adb、串口或持久分区。`device_run_allowed=false`，持久写入为零。仓库 `lingion/UniXNU-y35a-private` 维持 PUBLIC。

当前 topic HEAD 为 `8332fc084e48c2a4930d0898fa020d7d61777f4e`。

- Native run `46125102281` 在 commit `76304d84a0f8b8eaf10b7fa72b1b75a194444535` 成功，产出 kernel SHA-256 `bfc2eb28c0b7631e715ae2ad17ceffa90bee0ca764dd2c023168e16743049be7`，artifact ID `15255419295`，digest `sha256:efa6c3565398c15df69e603ffc3b1273e13cd0d4b2e520810ccd52f8d9d3fb20`。
- Stock PD1502A boot 已被跟踪在 `evidence/y35a-20261102/stock-boot.img`，大小 67,108,864 bytes，历史全镜像 SHA-256 `92611f876a022fb5af1138f0591f5dafe2b359a226b2f0b28d292211f2fec012`。TF/APFS intermediate run `46171073681` 成功消费该路径并抽取 QCDT，artifact ID `15273349589`，digest `sha256:42a61eb341f50d56c8bf549df498a07524383599b6829a7ea0f7a562b2ed0f52`；这闭合 CI 中间输入来源，不等于物理卡绑定。
- Package run `46171304984` 成功生成 external-root diagnostic bundle，artifact ID `15274281293`，digest `sha256:1bf7de3b519ce84639fdf9efb9f5b5c17d5b5650a12a6ef29f97ab38f55611da`。内含 boot3 SHA-256 `6870b46e94f6aaa5be61592774a5d998508a581aeb9c7ef2ee19f4adfbf7aeb6`，绑定 kernel `bfc2…49be7`、stock boot `92611f…fec012` 和 QCDT `4e717950…42c010`。产物仍为 58-Mach-O launchd diagnostic closure，`bootable=false`、`runtime_qualified=false`、`device_run_allowed=false`；eMMC root UUID 不可用，fallback 未验证。
- Full-System APFS control run `46173739478` 在 commit `d9388f20531b2c8935f56b42382b259be17ea51f` 成功，消费 System-source run `46170560072` / artifact `15273247981` / digest `sha256:ebd79ae055dc2ea0fb18418411aac8e4363367064ee20ea6659dac5df7eb4dd5`。APFS control artifact ID `15276971756`，digest `sha256:ae39f7a198c4a0720acbaba5dc1ae8dc82b318c892c448ab61b23ba3f29bd0cb`，内部镜像 SHA-256 `fffe2679b29abd425ebfb62e2a2298414951822afbd086f4047a473cb655b6e5`，容量 6 GiB。System tree 171,048 entries、5,214,908,493 file bytes；source/target metadata-tree SHA-256 均为 `b8b9fb2c173f3c29f603e39261de648060406bf3a7bd5bc4623398510d57832e`。控制镜像明确不可启动、未绑定 Y35A/QCDT/root selection/card/fallback。
- Data-seed run `46184569736` 在 commit `8332fc084e48c2a4930d0898fa020d7d61777f4e` 成功，精确消费 System-source artifact `15273247981`。Data seed artifact ID `15278883359`，digest `sha256:1e8a07655ed3c8fc8e9b0e8ed5afbdc67eadfe9e9e3a1480cc5739c8f48bc121`。内部 APFS image SHA-256 `b66605c66bf250c080227872e044727529b022b4e313d70c00c9420c69b2207b`，volume UUID `8B5798E3-8806-4BC1-9002-648B9D2A4D2F`，配置容量 2 GiB。它复制 `private/var` 的 12,013 entries、253,789,176 file bytes，源/目标 tree SHA-256 均为 `6321b6ed4ac98bdd7355c78d8a2e00a6152c9cce8e13355371a92f2604fbe827`，元数据往返和 GPT/APFS 检查通过。它是独立 Data seed，未与 System 合并，没有 XNU mount/UUID 绑定。

## 下一步

建立一个 CI-only combined System+Data APFS image job，精确消费 System control artifact `15276971756` 和 Data seed artifact `15278883359`，在同一 GPT/APFS container 内生成两个独立 APFS volumes，并验证共享容器关系、不同 UUID 和两个 tree 的哈希。随后把两卷 UUID 接入候选 boot package，并在 pinned XNU 4903 中实现或绑定 `/private/var` 挂载路径、root selection 和 eMMC fallback。所有镜像仍标为离线候选，直到 linked gate、package/probe gate 和设备资格依次通过。

## 未闭合边界

- XNU 4903 的 root matching 使用 `boot-uuid-media` IOMedia 资源；仅有 APFS volume 或 UUID 不证明目标驱动发布了正确资源或 `vfs_mountroot()` 成功。
- 当前 full System source 来自 j96ap/iPad5,1 的 iOS 12.4.1/16G102；它不证明 Y35A 兼容。Data seed 来自该 System image 的 `/private/var`，不是设备 Data 分区读回。
- external-root bundle 仍是 58-Mach-O diagnostic closure，不含完整可写 Data 方案；SpringBoard 不在当前 root closure，触摸未验证。
- TF 卡尚未物理绑定；eMMC UUID/fallback runtime 未验证；全分区备份和 EDL/firehose 恢复仍未验证，持久分区和 GPT 写入禁止。
- `/Volumes/Mobile` 禁止访问；`/Volumes/Portable` 只用于暂存 CI 下载产物。本轮曾发现 `gh run download` 将 1.0 GB 临时 ZIP 写入内置 `/private/var/folders`，已中止并删除该命令生成的临时文件，未留下下载物。
