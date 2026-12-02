# APFS Content 属性时序核查（coordinator 直接核实，替代原 apfs-content-timing 任务）

日期：2026-12-02
核查人：coordinator（主线程），因原 sub-agent 判断任务为注入攻击未执行，由主线程直接读取源码代替。

## 结论

**CONFIRMED，pre-launchd 读取可靠**：GPT 分区的 `Content` hint（即 `contentHint`/`getContentHint()`）是在分区发现阶段由 `IOGUIDPartitionScheme::instantiateMediaObject()` 同步计算的静态值，直接来自 GPT partition entry 的类型 GUID：

```cpp
uuid_unparse( partition->ent_type, partitionHint );
...
newMedia->init(
    /* base */ partitionBase,
    /* size */ partitionSize,
    /* preferredBlockSize */ mediaBlockSize,
    /* attributes */ media->getAttributes(),
    /* isWhole */ false,
    /* isWritable */ media->isWritable(),
    /* contentHint */ partitionHint )
```

`REF /Volumes/Mobile/unixnu-research/UniXNU-y35a/refer/IOStorageFamily/IOGUIDPartitionScheme.cpp`（`instantiateMediaObject` 函数体内，直接读取确认，见本轮核查）。

该值在 IOMedia 对象 `init()` 时一次性设定，不依赖 APFS 容器驱动、不依赖 `diskarbitrationd`、不依赖任何用户态组件。`message()` 处理 `kIOMessageMediaParametersHaveChanged` 时会用同样的 `partition->getContentHint()`（即原值）重新 `init()`，说明这个值在分区对象生命周期内是稳定不变的，不会被 APFS 容器驱动后续"确认"或覆盖。

## 对 resolver v2 设计的影响

v2 resolver 检查 `Content == "Apple_APFS"` 是安全且在 launchd 之前确定可读的——这是 GPT 分区类型 GUID 翻译结果，不是 APFS 运行时状态。§7 第 3 项未决问题解除，不需要额外的 barrier 或重试设计。

## 核验范围声明

本次核查只读取了 `IOGUIDPartitionScheme.cpp` 中 `instantiateMediaObject()` 与 `message()` 两处涉及 `contentHint` 的代码；未检索 APFS 容器驱动本身（IOStorageFamily 参考树不含 APFS 实现，APFS container/volume provider 是另一个子系统，不在当前参考仓库范围内）。因此结论只覆盖"GPT 层面的 Content hint 本身"，不覆盖"更深层 APFS 容器内部是否有独立的、可能延后的 Content 判定"——但 resolver v2 读取的正是 IOMedia 的 `Content` 属性（即这个 GPT hint），不是 APFS 容器内部状态，所以结论对 resolver v2 设计是完整且可用的。

本文档只新建，未修改任何既有文件，未运行构建/测试/git 写操作/设备命令。
