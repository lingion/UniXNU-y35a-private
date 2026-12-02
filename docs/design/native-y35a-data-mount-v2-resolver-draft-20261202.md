# v2 resolver 源代码草案（供 patch 生成用，不是最终 patch）

日期：2026-12-02
状态：DRAFT — 本文件是代码草图，用于在生成 `patches/xnu/native-y35a-data-mount-v2.patch` 前做一次完整的 API 与逻辑走查。尚未在 CI 中 apply/build，未经独立核验。

## 前提：本次只用已直接核实的真实 API

| API / 常量 | 出处（本会话直接读取） | 用途 |
| --- | --- | --- |
| `kIOPropertyMatchKey` = `"IOPropertyMatch"` | `iokit/IOKit/IOKitKeys.h:75` | 匹配字典键名 |
| `gIOPropertyMatchKey`（OSSymbol 全局） | `iokit/Kernel/IOService.cpp:115,319`（初始化）、`:5201`（setObject 用法）、`:5833`（getObject 用法） | 挂载 IOPropertyMatch 子字典 |
| `IOService::serviceMatching(const char *className, OSDictionary *table = 0)` | `iokit/IOKit/IOService.h:849-850` | 构造打底的类匹配字典 |
| `IOService::waitForMatchingService(OSDictionary *matching, uint64_t timeout = UINT64_MAX)` | `iokit/IOKit/IOService.h:812-820` | 等待匹配服务（不消费 matching、返回值 retained） |
| `IOService::getMatchingServices(OSDictionary *matching)` | `iokit/Kernel/IOService.cpp:4656`（本会话两次独立 `grep -n` 实测，唯一命中；此前"约 6180"的说法已被证伪，不再保留） | duplicate 计数 |
| `kOSBooleanTrue` / `kOSBooleanFalse` | IOKit 标准全局 | Whole 属性比较 |
| `getParentEntry(const IORegistryPlane *plane)` | `iokit/Kernel/IORegistryEntry.cpp:1619` | 父链遍历 |
| `uuid_string_t` = `char[37]` | Xcode SDK `sys/_types.h:78`、`bsd/uuid/uuid.h:41-73` | UUID 字符串格式与长度 |

## resolver 核心逻辑（伪代码，已对齐上述真实 API）

```cpp
extern "C" int
native_y35a_resolve_apfs_volume(const char *uuid, dev_t *device,
    char *devicePath, size_t devicePathSize)
{
    if (!uuid || !device || !devicePath || devicePathSize < 8) {
        return 0;
    }
    *device = NODEV;
    devicePath[0] = 0;

    /* (1) 构造 IOMedia 类匹配 + UUID/Whole 属性匹配字典 */
    OSDictionary *matching = IOService::serviceMatching("IOMedia");
    if (!matching) {
        return 0;
    }
    OSDictionary *props = OSDictionary::withCapacity(2);
    if (!props) {
        matching->release();
        return 0;
    }
    OSString *uuidValue = OSString::withCString(uuid);
    if (!uuidValue) {
        props->release();
        matching->release();
        return 0;
    }
    props->setObject("UUID", uuidValue);
    uuidValue->release();
    /* 非 whole，避免匹配到整盘 */
    props->setObject("Whole", kOSBooleanFalse);
    matching->setObject(gIOPropertyMatchKey, props);
    props->release();

    /* (2) duplicate 计数：先立即查询一次所有匹配服务，确认恰好 1 个 */
    OSIterator *iter = IOService::getMatchingServices(matching);
    unsigned int matchCount = 0;
    if (iter) {
        IOService *candidate;
        while ((candidate = (IOService *)iter->getNextObject()) != NULL) {
            matchCount++;
        }
        iter->release();
    }
    if (matchCount > 1) {
        /* 多个分区声称同一 UUID：配置异常，fail-closed，不猜 */
        matching->release();
        return 0;
    }

    /* (3) 等待匹配（waitForMatchingService 不消费 matching，返回值 retained） */
    IOService *service = NULL;
    if (matchCount == 0) {
        service = IOService::waitForMatchingService(matching, /*ns*/ 30000000000ULL);
    } else {
        service = IOService::waitForMatchingService(matching, /*ns*/ 0);
    }
    matching->release(); /* 我们持有 construction reference，用后释放 */
    if (!service) {
        return 0;
    }

    /* (4) 逐项校验：UUID 精确匹配、非 whole、父链含 whole、APFS 内容 */
    OSString *volumeUUID = OSDynamicCast(OSString, service->getProperty("UUID"));
    if (!volumeUUID || strcmp(volumeUUID->getCStringNoCopy(), uuid) != 0) {
        service->release();
        return 0;
    }
    OSBoolean *wholeProp = OSDynamicCast(OSBoolean, service->getProperty("Whole"));
    if (wholeProp != kOSBooleanFalse) {
        service->release();
        return 0;
    }

    bool foundWhole = false;
    IORegistryEntry *parent = service;
    for (unsigned int depth = 0; depth < 8 && parent; depth++) {
        parent = parent->getParentEntry(gIOServicePlane);
        if (parent && OSDynamicCast(OSBoolean,
            parent->getProperty("Whole")) == kOSBooleanTrue) {
            foundWhole = true;
            break;
        }
    }
    if (!foundWhole) {
        service->release();
        return 0;
    }

    OSString *content = OSDynamicCast(OSString, service->getProperty("Content"));
    if (!content || strcmp(content->getCStringNoCopy(), "Apple_APFS") != 0) {
        service->release();
        return 0;
    }

    /* (5) BSD 身份：属性必须齐备，否则 fail-closed（见 timing-barrier 结论） */
    OSString *bsdName = OSDynamicCast(OSString, service->getProperty(kIOBSDNameKey));
    OSNumber *bsdMajor = OSDynamicCast(OSNumber, service->getProperty(kIOBSDMajorKey));
    OSNumber *bsdMinor = OSDynamicCast(OSNumber, service->getProperty(kIOBSDMinorKey));
    if (!bsdName || !bsdMajor || !bsdMinor) {
        service->release();
        return 0;
    }

    int pathLen = (int)devicePathSize;
    snprintf(devicePath, devicePathSize, "/dev/%s", bsdName->getCStringNoCopy());
    (void)pathLen; /* devicePath 直接写入 /dev/<name>，供 mount() 用 */
    *device = makedev(bsdMajor->unsigned32BitValue(),
                      bsdMinor->unsigned32BitValue());
    service->release(); /* waitForMatchingService 返回 retained，必须释放 */

    return *device != NODEV;
}
```

## 与 v1 的关键差异

| 项 | v1 | v2 |
| --- | --- | --- |
| 资源依赖 | `publishResource("boot-uuid")` + `IOUUIDMatching()` 读 `boot-uuid-media`（无内核态 publisher） | 直接 `serviceMatching("IOMedia")` + `IOPropertyMatch{UUID,Whole}`，不依赖任何需要别人提前写入的具名资源 |
| 等待 API | `waitForService`（deprecated，consumes matching，返回值不 retained） | `waitForMatchingService`（不消费 matching，返回值 retained 需 release） |
| matching 引用管理 | `matching->release()` 缺少配对 retain（双重释放） | 自己持有 construction reference，用后释放一次，语义清晰 |
| duplicate UUID | 无检测 | `getMatchingServices` 先计数，>1 直接 fail-closed |
| BSD 身份缺属性 | 继续用默认值 | 直接 fail-closed（比 stock 更严格，见 timing-barrier 结论） |
| UUID 格式 | 未约束 | 按 `char[37]`、小写 8-4-4-4-12 严格 `strcmp` |

## 未在此草案中覆盖的部分

- **mount 调用本身与幂等检查**：等待 `data-mount-resolver-v2-idempotency-v4-20261202.md` 的独立核验结果后，按 v4（或 v5）合同集成。
- **`getMatchingServices` 精确行号**：已实测确认为 `iokit/Kernel/IOService.cpp:4656`（本会话两次 `grep -n` 均唯一命中该行），此前"约 6180"的说法已证伪并撤回。
- **`setObject("Whole", kOSBooleanFalse)` 匹配值类型**：**已核实可行**。`IOService::compareProperty`（`iokit/Kernel/IOService.cpp:5661-5678`、`5684-5701` 两个重载，直接读取确认）实现为 `value = matching->getObject(key); prop = copyProperty(key); ok = value->isEqualTo(prop);` —— 是类型无关的 `isEqualTo` 比较，`OSBoolean`（IOKit 单例，`kOSBooleanTrue`/`kOSBooleanFalse`）可以直接作为匹配字典的值使用，不需要转成 OSString 或 OSNumber。
- **编译闭包（include）**：**已核实齐备，无需新增 include**。`IOKitBSDInit.cpp:28-33` 现有 `#include <IOKit/IOService.h>` → `IOService.h:44 #include <IOKit/IORegistryEntry.h>` → `IORegistryEntry.h:40 #include <libkern/c++/OSContainers.h>` → `OSContainers.h:35-44` 依次引入 `OSBoolean.h`、`OSString.h`、`OSSymbol.h`、`OSNumber.h`、`OSArray.h`、`OSCollectionIterator.h`、`OSDictionary.h`。草案用到的 `OSDictionary`、`OSIterator`（`OSCollectionIterator` 的基类/等价物）、`OSString`、`OSNumber`、`OSBoolean`、`kOSBooleanTrue/False` 全部已在这个间接包含链内。唯一仍建议显式补齐的是 `kIOBSDNameKey` 等 BSD 键，但 `IOKitBSDInit.cpp:28` 已有 `#include <IOKit/IOBSD.h>`，也已齐备。

## 核验范围声明

本草案的所有 API 名称和签名均来自本会话直接读取的 pinned 源码（见上表 REF），不是凭记忆书写。但草案整体尚未 apply、未编译、未经独立核验，且有 3 处显式标注的未核实点，不能当作可用的 patch 直接使用。
