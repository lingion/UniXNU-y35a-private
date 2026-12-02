# Duplicate UUID 策略核查（coordinator 直接核实，替代原 duplicate-uuid-policy 任务）

日期：2026-12-02
核查人：coordinator（主线程），因原 sub-agent 判断任务为注入攻击未执行，由主线程直接读取源码代替。

## 核心发现

`IOService` 提供两类匹配 API，行为不同（直接读取确认）：

- `REF iokit/bsddev/IOKitBSDInit.cpp:610-639`：stock root resolver 使用 `IOService::waitForService(matching, &t)`——这是**单服务**等待 API，只返回"一个"匹配服务，语义上不保证是唯一匹配，也不报告匹配总数。如果有多个服务匹配同一字典，`waitForService` 的实现细节决定返回哪一个（通常是先注册的那个），resolver 完全无法感知"是否存在其他同样匹配的服务"。
- `REF iokit/Kernel/IOService.cpp:4656`（`IOService::getMatchingServices(OSDictionary *matching)`，直接读取确认）：这是**迭代器**API，返回 `OSIterator *`，可以遍历**所有**当前匹配的服务，从而统计数量。

```cpp
// public version
OSIterator *
IOService::getMatchingServices( OSDictionary * matching )
{
    OSIterator * iter;
    LOCKWRITENOTIFY();
    iter = (OSIterator *) copyExistingServices( matching, kIOServiceMatchedState );
    UNLOCKNOTIFY();
    return iter;
}
```

## stock 先例

**stock root resolver 本身不做 duplicate 检测**——它用 `waitForService` 直接接受第一个匹配，从未用 `getMatchingServices` 去验证数量恰好为 1。也就是说，stock iOS12/XNU 4903 的设计假设是"UUID 在实践中唯一，不需要防御性检查"。本参考树内没有找到任何内核态 resolver 对同一类 UUID matching 做 duplicate-count 校验的先例，`NONE-FOUND duplicate-count validation pattern query scope: iokit/bsddev/IOKitBSDInit.cpp 全文件`。

## 对 resolver v2 设计的结论

v2 如果要比 stock 更严格（这是合理的，因为 Y35A 场景下 GPT 表由本项目自己控制和验证，duplicate UUID 更可能是配置错误而非正常情况，值得主动检测），具体改法：

1. 不用 `waitForService(matching, &t)`，改用 `getMatchingServices(matching)` 拿到 `OSIterator`。
2. 用迭代器遍历一次，计数匹配的服务数：
   - 0 个：当前未匹配，进入原有的等待/超时逻辑（可能需要额外的 `waitForMatchingServices`/notification 机制，因为 `getMatchingServices` 本身不等待，是"立即查询当前状态"的 API，这点需要在实现阶段确认是否要与 `waitForService` 配合使用，而不是简单替换）。
   - 1 个：正常路径，继续后续 Content/Whole/父链校验。
   - ≥2 个：判定为配置异常，fail-closed（panic 或返回失败，不擅自选择"第一个"），因为这违反了"UUID 应唯一"的设计假设，选择任意一个都可能挂载错误的分区。

## 对现有草稿 patch 的具体修改点

v2 设计稿中原计划的 `matching->retain(); service = IOService::waitForService(matching, &t); matching->release();` 需要改为先用 `getMatchingServices` 做一次性计数检查，再决定是否继续走等待流程；或者在 `waitForService` 成功返回后，额外用 `getMatchingServices` 对同一 matching 字典做一次计数校验（返回的 iterator 在计数后即释放），作为"事后再确认"的轻量方案，不改变主路径的等待机制。两种方案都可行，具体选择应在实现阶段权衡（第一种更严谨但改动大，第二种改动小但有极小的 TOCTOU 窗口）。

## 核验范围声明

本次核查确认了两个 API 的存在和基本语义（直接读取 `IOService.cpp:4656` 的 `getMatchingServices` 实现），以及 stock resolver 未做 duplicate 检测这一事实；未进一步检索 `copyExistingServices`（`getMatchingServices` 内部调用）的完整实现细节，也未检索 `waitForMatchingServices`（notification 版本）与 `getMatchingServices`（immediate query 版本）配合使用的标准模式——这些是实现阶段需要补的细节，不影响本文档的核心结论（stock 无 duplicate 检测先例，v2 可选择新增更严格的检查）。

本文档只新建，未修改任何既有文件，未运行构建/测试/git 写操作/设备命令。
