# Data resolver v2 设计：补充未决问题（主线程整理）

日期：2026-12-02
来源：ref-resolver 对 `data-mount-resolver-v2-design-20261202.md` 与 `data-mount-resolver-v2-design-crosscheck-20261202.md` 的独立复核。本文件为补充，不修改原设计或原交叉核验文件。

## 新增未决问题（建议并入原设计 §7 为第 7、8 项）

7. **IOMedia 属性附加时序**：direct `serviceMatching("IOMedia")` + UUID matching 可能在该 IOMedia 的 BSD Name/Major/Minor 属性被 IOKit 完整附加之前就匹配成功（matching 只保证 service 注册并通过属性匹配，不保证所有属性已就绪）。需要决定：
   - 是否需要一个 IOBSD barrier（等待 BSD 名称发布完成）；
   - 还是采用有界重试/再次 notification；
   - 或者在读到缺失属性时直接 fail-closed（视为匹配失败而非等待）。
   此项与 §7 第 1 项（duplicate UUID）接近但不同：duplicate 是数量问题，此项是单个匹配结果的属性完整性/时序问题，需独立裁决。

8. **实现 API/编译闭包**（与 crosscheck 报告第 3 节一致，重复确认为独立 blocker）：`setObject()` 返回值检查、`metaCast` 可见性、`NODEV`/`makedev` 类型、include closure 必须在精确 XNU exact-source/build 中验证，不能只凭设计文档断言。

## 复核范围确认

ref-resolver 独立抽查了 crosscheck 报告中的关键引用（`IOService.h:286-297,800-834`、`IOService.cpp:4959-5027`、`IOKitBSDInit.cpp:610-639` 等），确认均与参考源码相符；并确认 crosscheck 报告发现的 §4.1 gate 范围错误（禁止整个 `IOKitBSDInit.cpp` 出现 stock root 合法使用的 `IOUUIDMatching`/`publishResource`）是真实且必须修正的问题，负断言必须限定在 v2 resolver 的函数体/patch hunk/call graph 范围内。

## 状态

本文件只是三方（resolver-v2-design 的原设计、linked-gate-design 的 crosscheck、ref-resolver 的二次复核）汇总后的待办清单，不构成新的设计决策，也不更新原设计文件。进入 SOURCE 阶段前，需要对原设计 §7（含本文新增的第 7、8 项）逐条裁决，再生成实际 v2 patch。
