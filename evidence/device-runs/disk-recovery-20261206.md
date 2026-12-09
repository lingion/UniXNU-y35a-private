# Roon 与旧版 Claude 应用实体恢复检索

日期：2026-12-06

范围：只读排查。未删除文件，未修改 Time Machine 快照，未运行 diskutil，未挂载新镜像，未修改 /Applications，未重建软链。未执行任何 git 写命令；仅执行了一次只读 `git status` 用于确认改动范围。

## 结论

在本次允许检查的已挂载卷和 Time Machine 快照中，两个目标应用的实体都没有找到，目前无法从这些位置恢复。另有一个未挂载的迁移容器未能检查，不能绝对排除其内部仍有副本。

- `Roon.app`：在本次检查的已挂载卷和 Time Machine 备份快照中，只找到 `/Applications/Roon.app` 这条指向已清空外置目录的软链，没有找到实体。
- `Claude.app.previous-1.24012.11-20260825-110001`：同样只找到软链。Time Machine 中存在真实的 `Claude.app`，但版本分别是 6.28899.6、8.15166.0、8.19396.0、18.19841.1，没有任何一个等于 1.24012.11，因此没有复制，避免把错误版本当成目标旧版。
- 恢复目录 `/Users/lingion_k/Applications-restored-20261206/` 已创建但为空。

## 为什么 Time Machine 里没有

`tmutil isexcluded` 的实测输出：

```
[Excluded]    /System/Volumes/Data/Volumes/SleepyExternalData
[Excluded]    /System/Volumes/Data/Volumes/SleepyExternalData/Offloaded/Applications
```

`/Volumes/SleepyExternalData` 被 Time Machine 明确排除，因此该卷上的应用实体从未进入备份；备份只保留了主数据卷 `/Applications` 里的软链本身。

`/Applications` 中的两个条目均为软链，指向：

```
/Volumes/SleepyExternalData/Offloaded/Applications/Roon.app
/Volumes/SleepyExternalData/Offloaded/Applications/Claude.app.previous-1.24012.11-20260825-110001
```

目标目录 `/Volumes/SleepyExternalData/Offloaded/Applications` 的元数据：

```
birth=2026-11-20 17:51:48
modify=2026-12-06 14:59:07
size=64
```

目录当前为空。该卷是从 `/Volumes/Mobile/Software/SleepyExternalData.sparsebundle` 只读挂载的 APFS 卷；`tmutil listlocalsnapshots /Volumes/SleepyExternalData` 无任何本地快照，因此卷内也没有删除前的快照可回退。

## 查过的位置

- `/Applications`：`Roon.app` 和 Claude 旧版条目都是死链，不是实体。
- `/Users/lingion_k/Applications`：没有这两个应用实体。
- `/Volumes/SleepyExternalData`：顶层目录完整列出，`Offloaded/Applications` 为空；按名字限定查找无结果。
- `/Volumes/SleepyExternalData/.Trashes`：不存在。
- `/Volumes/Time Machine`：实际结构为 `2026-12-04-042253.previous` 和 `2026-12-06-011022.inprogress`，没有 `Backups.backupdb` 或 `.backupbundle`。其中 `/Applications` 也只保存死链。
- `/Volumes/.timemachine/641A2EDE-A2CA-4C16-92D4-B6A0AF40B8A7/` 下的 6 个可用备份：2026-11-25-070534、2026-11-28-001222、2026-11-29-025337、2026-11-30-113446、2026-12-02-012648、2026-12-04-042253。每个快照的 `Macintosh HD - 数据/Applications` 中，Roon 和 Claude 旧版条目都只是软链；Claude 另有真实 `Claude.app`，但版本均不是目标旧版。
- 每个快照的 `Macintosh HD - 数据/Volumes` 均为空，说明备份没有收录外置卷路径内容。
- `/Volumes/Mobile`：按名字限定查过 `Software` 和 `SSD整理-2026-11-10-222212`，没有目标应用或 24012 版本文件；手机盘 Spotlight 名字查询也无结果。
- `/Volumes/Mobile/SSD整理-2026-11-10-222212/ExternalDataHFS.sparsebundle`：未挂载的 189GB sparsebundle，是 2026-11-10 外置数据迁移使用的容器。该目录的 `整理结果与恢复入口.md` 明确列出这两个应用的迁移来源和目标，`开发数据说明.txt` 说明它挂载后就是 `/Volumes/SleepyExternalData`。因任务禁止挂载新镜像，本次没有打开其内部内容，无法逐字确认其中是否仍保留删除前后的应用副本。
- `~/Downloads`、`~/Desktop`、`~/Applications`：没有目标版本文件。`~/Desktop/压缩包/Claude.zip` 的 Info.plist 版本为 1.34493.1，不是 1.24012.11。
- Claude 更新器缓存 `~/Library/Caches/com.anthropic.claudefordesktop.ShipIt/update.z7Sz9kB/Claude.app`：版本 18.35363.2，签名 Anthropic PBC，属于新版更新缓存，不是目标旧版。
- 根卷本地快照只有 `com.apple.TimeMachine.2026-12-06-103608.local`，本次未挂载、未展开，因此不能确认其内部内容；它的来源是主数据卷，而外置卷已被 Time Machine 排除，不能从中取得外置卷实体。
- `/Volumes/Cockpit Tools 1.5.7`：只含 Cockpit Tools 安装盘内容，无目标应用。
- `/private/tmp/sleepy-ios7-devsupport/mnt`：旧 Xcode 开发支持盘，无目标应用。
- `/Library/Developer/CoreSimulator/Volumes/watchOS_20T253`：watchOS 模拟器卷，只含 SDK 与协议文件，无目标应用。

受限说明：`/Volumes/Time Machine/.Trashes` 和各快照内的 `.Trashes` 因权限拒绝无法列出，但 `.Trashes` 属于 Time Machine 标准排除路径，不是应用实体的正常存放位置。

另外，`ExternalDataHFS.sparsebundle` 内部的实体没有在本次只读约束下验证。它是最值得后续检查的未验证位置，但不能据此宣称应用实体仍然存在；需要用户明确允许挂载后才能继续。

## Roon 使用状态

- `~/Library/Roon` 存在，大小约 16MB，最后写入时间为 2026-07-31 13:19。
- `~/Library/Roon/Database` 只剩 `Registry/id`（36 字节），没有实际媒体库数据库。
- `~/Library/Application Support/Roon` 不存在；`~/Library/Application Support` 下也没有其他 Roon 目录。
- 当前没有 Roon 进程在运行。
- 日志 `~/Library/Roon/Logs/Roon_log.txt` 显示最后启动版本为 `Roon v2.47 (build 1510) production`，最后一次关闭窗口时间为 2026-07-31 13:19。

判断：Roon 仍留有配置和日志残留，但实际使用已停止，不是当前活跃应用。

## 恢复目录

```
/Users/lingion_k/Applications-restored-20261206/
```

本次为空。没有可安全复制的目标实体；同应用的更新版本若需要另行使用，建议从官方安装包重新安装，不要当作 1.24012.11 旧版恢复。

## SUPERSEDES：应用实体已在旧 HFS 镜像中找到并恢复到 `/Applications`

本段追加于 2026-12-06，只更正结论，不删除上文原文。`SUPERSEDES` 本文第 7 至
13 行的“两个目标应用的实体都没有找到”和“恢复目录为空”，以及第 63 行的
“不能据此宣称应用实体仍然存在”。

后续检查挂载了旧 HFS 镜像
`/Volumes/Mobile/SSD整理-2026-11-10-222212/ExternalDataHFS.sparsebundle`，
该镜像以只读方式挂载为 `/Volumes/SleepyExternalData`。应用实体就在这个旧 HFS
镜像里，不在此前检查的 APFS `SleepyExternalData.sparsebundle` 的
`Offloaded/Applications` 目录里。找到的两个实体是：

- `Roon.app`
- `Claude.app.previous-1.24012.11-20260825-110001`

两个实体已经从旧 HFS 镜像复制回 `/Applications`。当前核对结果：

- `/Applications/Roon.app` 是真实目录，不是软链；`Info.plist` 的
  `CFBundleShortVersionString` 为 `1.0`。
- `/Applications/Claude.app.previous-1.24012.11-20260825-110001` 是真实目录，
  不是软链；`Info.plist` 的 `CFBundleShortVersionString` 为 `1.24012.11`。
- `/Users/lingion_k/Applications-restored-20261206/` 为空这件事不再表示恢复
  失败；实际恢复目标是 `/Applications`。

当前挂载状态需要与恢复当时分开看：`/Volumes/SleepyExternalData` 现在挂载的是
APFS 镜像 `/Volumes/Mobile/Software/SleepyExternalData.sparsebundle`，其
`Offloaded/Applications` 为空；旧 HFS 镜像
`ExternalDataHFS.sparsebundle` 当前未挂载。因此再次直接查看
`/Volumes/SleepyExternalData/Offloaded/Applications` 会看到空目录，不能据此
否定旧 HFS 镜像中的实体和已经完成的恢复。
