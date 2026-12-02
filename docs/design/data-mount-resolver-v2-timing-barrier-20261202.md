# IOKit BSD 身份属性发布时序核查（coordinator 直接核实，替代原 timing-barrier-design 任务）

日期：2026-12-02
核查人：coordinator（主线程），因原 sub-agent 判断任务为注入攻击未执行，由主线程直接读取源码代替。

## 核心发现

`kIOBSDNameKey`("BSD Name")、`kIOBSDMajorKey`("BSD Major")、`kIOBSDMinorKey`("BSD Minor") 定义于 `REF /Volumes/Mobile/unixnu-research/UniXNU-y35a/upstream-refresh/2026-11-11/sources/xnu-ios12/repo/iokit/IOKit/IOBSD.h:36-39`（直接读取确认）。

写入点（repo 全树检索，直接读取确认）：
- `REF iokit/Kernel/IOPolledInterface.cpp:466,472`：`matching->setObject(kIOBSDMajorKey, num)` / `setObject(kIOBSDMinorKey, num)` —— 这是构造 **matching 字典**时写入期望值，不是服务对象本身被赋值的地方。
- `REF iokit/Kernel/IOService.cpp:360-362`：`gIOBSDNameKey = OSSymbol::withCStringNoCopy(kIOBSDNameKey)` 等，这是符号缓存初始化，不是属性赋值。
- `REF iokit/bsddev/IOKitBSDInit.cpp:195`：`dict->setObject(kIOBSDNameKey, (OSObject*)str)`，这是另一个 resolver（IONetworkInterface 相关）自己构造字典时写入，不是目标 service 的属性。
- `REF iokit/bsddev/IOKitBSDInit.cpp:659,663,667`：root resolver 在匹配成功后**读取** `service->getProperty(kIOBSDNameKey)` 等——这正是 resolver 消费这些属性的地方，但本身不是属性的写入点。
- `REF iokit/bsddev/IOKitBSDInit.cpp:959`：另一处读取。

**没有在本参考树（xnu-ios12/repo 的 iokit/ 目录）内找到对 IOMedia/IOBSD 子类对象本身调用 `setProperty(kIOBSDNameKey, ...)` 来发布 BSD 身份的代码**——这是因为 BSD 名称分配（`IOBSDNameAllocate`/`IORegisterBSDName` 这类机制）通常实现在 IOStorageFamily（IOMedia.cpp 等），不在本次能检索到的 IOKit 核心代码或 xnu-ios12 树里；本机的 `/Volumes/Mobile/unixnu-research/UniXNU-y35a/refer/IOStorageFamily/` 虽然有 IOGUIDPartitionScheme.cpp，但未检索到 IOMedia.cpp/IOBSDDev 的具体实现文件，`NONE-FOUND IOMedia BSD Name setter query scope: refer/IOStorageFamily 目录下可定位到的文件`。

## stock root resolver 自身的行为（关键证据）

`REF iokit/bsddev/IOKitBSDInit.cpp:640-672`（直接读取确认）：stock 的 `IOFindBSDRoot()` 在 `waitForService()` 匹配成功**之后**，不经过任何额外等待、barrier 或重试，直接调用：

```cpp
iostr = (OSString *) service->getProperty( kIOBSDNameKey );
if (iostr) { strlcpy(...); }
off = (OSNumber *) service->getProperty( kIOBSDMajorKey );
if (off) { mjr = off->unsigned32BitValue(); }
off = (OSNumber *) service->getProperty( kIOBSDMinorKey );
if (off) { mnr = off->unsigned32BitValue(); }
```

**这是乐观读取，不是有保证的读取**：代码对 `getProperty()` 返回 NULL（属性尚不存在）的处理方式是——`iostr`/`off` 为 NULL 时，相关字段保持初始值（`mjr=0, mnr=0`，`rootName` 不变），不报错、不等待、不重试。换句话说，**stock XNU 本身对这个时序问题的答案是"假设匹配时属性已经就位，不做防御性等待"**，这不是一个被证明的保证，而是一个被当前实现隐式接受的假设。

## 对 resolver v2 设计的结论

三个候选方案的真实状况：

1. **IOBSD barrier 等待**：本参考树内没有找到 stock 代码使用的等价 barrier 机制；如果要加，是 v2 的新增设计，不是对 stock 行为的复刻。
2. **有界重试/重新 notification**：同样没有 stock 先例；可以做，但要在设计里明确标注"这是比 stock 更保守的新增行为"。
3. **直接 fail-closed（视为匹配失败）**：**这是最贴近 stock 实际行为的选项**——因为 stock 代码本身在属性缺失时就是"静默使用默认值继续"，而不是"等待"。v2 若选择在 `kIOBSDNameKey` 缺失时直接判定 resolver 失败（而不是像 stock 那样用空字符串继续），其实是比 stock **更严格**的 fail-closed，不是对 stock 行为的破坏。

**推荐**：选方案 3（fail-closed），但在设计文档里必须明确写清楚——这不是"因为发现了 stock 有保证机制所以照搬"，而是"stock 本身没有保证机制，v2 选择用更严格的失败处理来补偿这一点"。不能把这个结论包装成"时序问题已经被 stock 证明安全"，那是不准确的。

## 核验范围声明

本次检索限于 `iokit/` 目录下用 grep 能定位到的 `kIOBSDNameKey` 等符号引用点，以及 `iokit/bsddev/IOKitBSDInit.cpp` 中 root resolver 的实际读取代码；未能定位到 IOMedia/IOBSD 子类对象的属性写入实现本身（该实现很可能在未被包含进本次可检索参考树的 IOStorageFamily 源文件中）。这是本轮核查的真实边界，如需更确定的写入时序证据，需要进一步定位 IOMedia.cpp 的完整源码（当前 refer/IOStorageFamily 目录下只确认存在 IOGUIDPartitionScheme.cpp 和两个版本号目录 IOStorageFamily-191、IOStorageFamily-317.40.2，未逐一核对里面是否含 IOMedia.cpp）。

本文档只新建，未修改任何既有文件，未运行构建/测试/git 写操作/设备命令。
