# Duplicate UUID 策略独立交叉核验

日期：2026-12-02  
核验范围：只读核对 `data-mount-resolver-v2-duplicate-uuid-20261202.md` 的 API 引用、stock resolver 行为和“≥2 fail-closed”策略；未运行构建、测试或 Git 写操作。

## 结论

**有条件确认，需补充实现边界：** `IOService::getMatchingServices(OSDictionary *)` 确实存在，返回 `OSIterator *`，其实现通过 `copyExistingServices(matching, kIOServiceMatchedState)` 枚举当前已匹配服务；因此它可以用于遍历并计数当前快照中的所有匹配对象。stock `IOFindBSDRoot()` 的 root fallback 使用 `matching->retain(); waitForService(matching, &t);`，没有调用 `getMatchingServices()` 或任何计数/唯一性检查；它只取得一个匹配服务，不能证明匹配集合唯一。将重复 UUID 判为 fail-closed 是合理的安全策略，但候选文档把它描述成完整的“0/1/≥2 三态等待策略”仍遗漏了异步注册、快照一致性和 iterator ownership 等边界，需在实现合同中明确。

## 1. `getMatchingServices` 引用核对

候选引用写作 `REF iokit/Kernel/IOService.cpp:4656`。在本地 XNU 参考树 `/Volumes/Mobile/unixnu-research/UniXNU-y35a/refer/xnu`（顶层仓库 HEAD `9d3ba12296319ac7d37923e633a7ea8ef3e74e64`；`refer/xnu` 工作树文件内容来自 pinned XNU 4903 source）中，当前文件的函数实际位于约 6180 行，而不是 4656 行：

```cpp
// iokit/Kernel/IOService.cpp, local reference tree around 6178-6193
OSIterator *
IOService::getMatchingServices( OSDictionary * matching )
{
    OSIterator *        iter;

    LOCKWRITENOTIFY();
    iter = (OSIterator *) copyExistingServices( matching,
        kIOServiceMatchedState );
    UNLOCKNOTIFY();
    return iter;
}
```

`getMatchingServices` 的 API 声明也存在于 `iokit/IOKit/IOService.h`，并明确返回 `OSIterator *`。官方 pinned commit 的网页索引可定位到：

- [IOService.cpp at commit 494ffe1c](https://github.com/apple-oss-distributions/xnu/blob/494ffe1c29d37ca720c37328feb83069c9641b67/iokit/Kernel/IOService.cpp)
- [IOService.h at commit 494ffe1c](https://github.com/apple-oss-distributions/xnu/blob/494ffe1c29d37ca720c37328feb83069c9641b67/iokit/IOKit/IOService.h)

因此，**API 存在和“返回 iterator、可遍历当前匹配服务”这一行为确认；文档的具体 `:4656` 行号未在当前参考副本中复现，疑似对应另一份源文件版本/行号，不能作为稳定锚点。** 实现前应改用函数签名/上下文锚点，或用与实际 pinned checkout 一致的行号重新生成 REF。

`copyExistingServices()` 会在通知锁下收集当时匹配且处于 `kIOServiceMatchedState` 的对象，再转换成 iterator。这个语义是**即时快照**，不是等待未来注册，也不是跨 iterator 生命周期的原子“唯一性证明”。

## 2. stock root resolver 是否计数

在同一参考树的 `iokit/bsddev/IOKitBSDInit.cpp`，`IOFindBSDRoot()` root matching 路径为：

```cpp
matching->retain();
service = IOService::waitForService( matching, &t );
...
OSSafeReleaseNULL(matching);
...
service = (IOService *)service->getProperty(mediaProperty);
```

对应本地行约 891-930（候选文档引用的 pinned source 范围为 `:610-639`，该范围同样取决于具体 checkout）。该文件中 `getMatchingServices` 仅在另一个 `DINetBootHook.cpp` 网络启动辅助路径出现；`IOFindBSDRoot()` 本身没有 iterator、计数器或“必须恰好一个”分支。`waitForService` 的头文件契约还说明它消费 matching 的一份引用并返回未 retained 的单个 service。故候选文档关于 stock root resolver “不做 duplicate 检测、未经计数接受一个匹配”的结论成立。

这不能推出 `waitForService` 返回哪个服务的稳定排序保证；调用者只能依赖“一个满足 matcher 的服务返回”，不能依赖先注册/特定顺序来解决重复 UUID。

## 3. “≥2 fail-closed”策略的边界

### 3.1 统计窗口不是等待窗口

`getMatchingServices()` 立即查询当前 registry。若初始计数为 0，不能简单地把 0 当作最终失败并替代原有 `waitForService`；目标 IOMedia 可能稍后注册。相反，若先 `waitForService` 再计数，服务集合可能在两次查询之间变化。实现必须选定并记录顺序：

1. 先等待目标 service，再对当前匹配集合做计数；或
2. 使用匹配通知/等待机制，在目标出现后于受控窗口内重新枚举；或
3. 明确“枚举仅是 post-wait 防御性检查”，承认 TOCTOU 窗口。

不能把 iterator 的一次快照写成永久唯一性保证。

### 3.2 服务注销/重复出现竞态

在计数期间，匹配对象可能注册、完成匹配或注销。计数为 1 后，第二个对象可能马上出现；计数为 2 后，一个对象可能马上注销。若 fail-closed 是安全要求，至少应在计数和后续属性读取之间保持 service 引用/使用同步契约，并把检查定义为“当前 matched snapshot 中 ≥2 即拒绝”，而不是声称 registry 全局永远唯一。

### 3.3 只数匹配对象，不等于只数可挂载 APFS 分区

`IOPropertyMatch(UUID)` 的匹配集合通常已经限定 UUID，但 resolver 仍必须对唯一对象执行 UUID、`Whole == false`、`Content == Apple_APFS`、bounded whole-media ancestor 和完整 BSD identity 检查。若同 UUID 的两个对象中一个是错误类型、缺 BSD 属性或处于不完整注册状态，仍应按 duplicate/malformed fail-closed，不得因为“其中一个看起来可挂载”而选择它。

### 3.4 iterator/object ownership 必须闭合

遍历 `OSIterator` 时应按 XNU 版本的 `getNextObject()`/`OSDynamicCast` 语义读取对象；iterator 本身必须在所有 0/1/≥2/错误路径释放。不要对返回的未 retained service 盲目 `release()`，也不要把 iterator 中的裸对象指针跨出受控同步窗口保存。若需要异步等待或跨线程使用，必须建立显式 retain/notification contract。

### 3.5 “≥2”不是唯一的异常值

建议把 `iterator == NULL`、匹配查询错误、对象类型错误、属性缺失、计数溢出（实践中可饱和到 2）都归入 fail-closed，而不是把 iterator NULL 当作“0 个服务”。同时，“0 个”仅表示当前快照无匹配；若调用发生在等待前，应进入既有 timeout/notification 路径，不能立即把暂时未注册误判为永久缺失。

### 3.6 scope 必须与目标 matcher 一致

计数必须使用与等待完全相同的 matching dictionary（同一 `IOMedia` 类、同一 UUID property equality、同一 state），不能用宽泛的 `serviceMatching("IOMedia")` 计数后再把全体 IOMedia 数量当作 UUID duplicate。也应避免把 compatibility matcher/非 active services 混入计数。

## 4. 建议写入实现合同

- `getMatchingServices` 的 REF 改成与实际 pinned source 相符的函数锚点；保留 commit `494ffe1c29d37ca720c37328feb83069c9641b67`，但不要继续无证据使用 `:4656`。
- 明确这是 current matched snapshot enumeration；API 不等待未来服务。
- 0：进入既有等待/超时机制；1：继续全部 identity/topology/BSD checks；≥2、iterator/query error、malformed object：立即返回失败（fail-closed）。
- 明确 iterator 的释放和对象引用规则；count 可饱和为 2，避免无意义遍历。
- 在等待与计数之间承认并记录 TOCTOU；若必须严格防竞态，需要匹配通知/注册锁等更强合同，不能仅凭一次 enumeration 宣称全局唯一。
- duplicate 检测只证明“当前匹配集合无重复”；GPT 规范的持久 UUID 唯一性仍应由分区生成/验证流程另行保证。

## 最终核验判定

- `getMatchingServices` API 及 iterator 行为：**CONFIRMED；候选 `:4656` 行号未确认，需修正锚点。**
- stock root resolver 使用 `waitForService` 且不计数：**CONFIRMED。**
- “≥2 fail-closed”作为安全策略：**合理且建议保留，但必须补充快照、等待、竞态、ownership、错误值和 matcher scope 边界；不能作为无条件完整正确性证明。**

本文件为本次唯一新增文件；未修改其他文件，未运行构建/测试/git 写操作。
