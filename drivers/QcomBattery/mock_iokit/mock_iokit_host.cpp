// SPDX-License-Identifier: BSD-2-Clause-Patent
//
// mock_iokit -- host implementation of the mock IOKit. Host test only.
// Every counter here exists so the host test can prove the driver's
// promises (zero allocation and zero log while the gate is closed, zero
// allocation in externalMethod, every IOMalloc and IOLock freed).

#include <IOKit/IOBufferMemoryDescriptor.h>
#include <IOKit/IOLib.h>
#include <IOKit/IOLocks.h>
#include <IOKit/IOMemoryDescriptor.h>
#include <IOKit/IOReturn.h>
#include <IOKit/IOTimerEventSource.h>
#include <IOKit/IOWorkLoop.h>
#include <IOKit/pwr_mgt/IOPMPowerSource.h>
#include <IOKit/IOService.h>
#include <IOKit/IOUserClient.h>
#include <libkern/c++/OSArray.h>
#include <libkern/c++/OSBoolean.h>
#include <libkern/c++/OSDictionary.h>
#include <libkern/c++/OSNumber.h>
#include <libkern/c++/OSObject.h>
#include <libkern/c++/OSString.h>
#include <libkern/c++/OSSymbol.h>
#include <pexpert/pexpert.h>

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "mock_iokit_host.h"

extern "C" {
vm_size_t page_size = 4096;
}

namespace {

struct LockRecord {
  uint32_t magic;
  int locked;
};

const uint32_t kLockMagic = 0x4c4f434bu;

std::vector<const OSMetaClass *> g_metas;
uint32_t g_new_live = 0;
/* Pointer-to-size table so operator delete(size_t) can match the right
 * constructor call (C++14 sized deallocation, default in C++17). */
std::vector<std::pair<void *, size_t>> g_new_sizes;
uint32_t g_new_total = 0;
uint32_t g_super_start = 0;
uint32_t g_super_stop = 0;
uint32_t g_register_calls = 0;
const char *g_last_registered = "";
uint32_t g_attach = 0;
uint32_t g_detach = 0;
uint32_t g_terminate = 0;
std::vector<std::string> g_logs;
std::map<void *, vm_size_t> g_allocations;
uint32_t g_iomalloc_total = 0;
uint32_t g_iofree_unknown = 0;
uint32_t g_iolock_total = 0;
uint32_t g_iolock_live = 0;
uint32_t g_iolock_lock = 0;
uint32_t g_iolock_unlock = 0;
uint32_t g_buf_total = 0;
uint32_t g_buf_live = 0;
uint32_t g_wl_live = 0;
uint32_t g_timer_live = 0;
uint32_t g_timer_total = 0;
uint32_t g_timer_cancel = 0;
uint32_t g_timer_remove = 0;
uint32_t g_update_status_calls = 0;
uint32_t g_update_status_flushes = 0;
IOTimerEventSource *g_last_timer = nullptr;
IONotifier *g_last_notifier = nullptr;
uint32_t g_notifier_live = 0;
uint32_t g_notifier_removed = 0;
std::string g_notifier_type;
std::string g_notifier_match_class;
IOServiceMatchingNotificationHandler g_notifier_handler = nullptr;
void *g_notifier_target = nullptr;
void *g_notifier_ref = nullptr;
bool g_notifier_enabled = false;

std::string g_boot_key;
unsigned long long g_boot_value = 0;
int g_boot_present = 0;
std::string g_boot_line = "";
std::string g_last_boot_key;
uint32_t g_boot_calls = 0;

void *bufAlloc(size_t size) {
  g_buf_total++;
  g_buf_live++;
  return std::malloc(size == 0 ? 1 : size);
}

void bufFree(void *p) {
  if (p == nullptr) return;
  g_buf_live--;
  std::free(p);
}

}  // namespace

/* ------------------------------------------------------------------ */
/* OSObject / meta class                                              */
/* ------------------------------------------------------------------ */

OSObject::OSObject() : _retain(1) {}

OSObject::~OSObject() {}

void *OSObject::operator new(size_t size) {
  void *p = ::operator new(size);
  g_new_live++;
  g_new_total++;
  g_new_sizes.emplace_back(p, size);
  return p;
}

void OSObject::operator delete(void *p) {
  if (p != nullptr) {
    for (auto it = g_new_sizes.begin(); it != g_new_sizes.end(); ++it) {
      if (it->first == p) {
        g_new_live--;
        g_new_sizes.erase(it);
        break;
      }
    }
  }
  ::operator delete(p);
}

void OSObject::operator delete(void *p, size_t size) {
  (void)size;
  OSObject::operator delete(p);
}

void OSObject::free() {
  /* Match the constructor that ran: operator new bumped the live counter,
   * so the mock returns the slot through operator delete rather than a raw
   * ::operator delete (which would leave g_new_live permanently high). The
   * virtual destructor dispatch of delete this is what the real libkern
   * meta class does; the mock has no dynamic class table. */
  const_cast<OSObject *>(this)->~OSObject();
  OSObject::operator delete(static_cast<void *>(this));
}

const OSMetaClass OSObject::sMetaClass = {"OSObject", nullptr, false};

const OSMetaClass *OSObject::metaClass() {
  return &OSObject::sMetaClass;
}

void OSObject::retain() const { _retain++; }

void OSObject::release() const {
  _retain--;
  if (_retain <= 0) {
    const_cast<OSObject *>(this)->free();
  }
}

bool OSObject::isEqualTo(const OSObject *anObject) const {
  return anObject == this;
}

bool OSObject::instanceOf(const OSObject *object, const OSMetaClass *meta) {
  if (object == nullptr || meta == nullptr) return false;
  for (const OSMetaClass *mc = object->getMetaClass(); mc != nullptr;
       mc = mc->super) {
    if (mc == meta) return true;
  }
  return false;
}

extern "C" {
const OSMetaClass *mock_meta_class(const char *name) {
  if (name == nullptr) return nullptr;
  for (const OSMetaClass *mc : g_metas) {
    if (std::strcmp(mc->name, name) == 0) return mc;
  }
  return nullptr;
}

bool mock_object_conforms(const OSObject *object, const char *className) {
  if (object == nullptr || className == nullptr) return false;
  for (const OSMetaClass *mc = object->getMetaClass(); mc != nullptr;
       mc = mc->super) {
    if (std::strcmp(mc->name, className) == 0) return true;
  }
  return false;
}

void mock_register_meta(const OSMetaClass *meta) {
  if (meta != nullptr) g_metas.push_back(meta);
}

uint32_t mock_new_live_count() { return g_new_live; }
uint32_t mock_new_total_count() { return g_new_total; }
void mock_reset_counters() { g_new_total = 0; }

uint32_t mock_new_live() { return g_new_live; }
uint32_t mock_new_total() { return g_new_total; }
}

/* ------------------------------------------------------------------ */
/* IOService                                                          */
/* ------------------------------------------------------------------ */

OSDefineMetaClassAndStructors(IOService, OSObject)

bool IOService::init(OSDictionary *dictionary) {
  (void)dictionary;
  _props = nullptr;
  return true;
}

void IOService::free() {
  if (_props != nullptr) {
    _props->release();
    _props = nullptr;
  }
  OSObject::free();
}

bool IOService::start(IOService *provider) {
  (void)provider;
  g_super_start++;
  return true;
}

void IOService::stop(IOService *provider) {
  (void)provider;
  g_super_stop++;
}

IOReturn IOService::newUserClient(task_t owningTask, void *securityID,
                                  UInt32 type, OSDictionary *properties,
                                  IOUserClient **handler) {
  (void)owningTask;
  (void)securityID;
  (void)type;
  (void)properties;
  if (handler != nullptr) *handler = nullptr;
  return kIOReturnUnsupported;
}

IOReturn IOService::newUserClient(task_t owningTask, void *securityID,
                                  UInt32 type, IOUserClient **handler) {
  return newUserClient(owningTask, securityID, type, nullptr, handler);
}

void IOService::registerService(IOOptionBits options) {
  (void)options;
  g_register_calls++;
  g_last_registered = getMetaClass()->name;
}

bool IOService::attach(IOService *provider) {
  (void)provider;
  g_attach++;
  return true;
}

void IOService::detach(IOService *provider) {
  (void)provider;
  g_detach++;
}

void IOService::terminate(IOOptionBits options) {
  (void)options;
  g_terminate++;
}

bool IOService::setProperty(const char *aKey, OSObject *anObject) {
  if (aKey == nullptr || anObject == nullptr) return false;
  if (_props == nullptr) {
    _props = OSDictionary::withCapacity(16);
    if (_props == nullptr) return false;
  }
  return _props->setObject(aKey, anObject);
}

bool IOService::setProperty(const char *aKey, const char *aString) {
  if (aString == nullptr) return false;
  OSString *s = OSString::withCString(aString);
  if (s == nullptr) return false;
  bool ok = setProperty(aKey, s);
  s->release();
  return ok;
}

bool IOService::setProperty(const char *aKey, bool aBoolean) {
  return setProperty(aKey, aBoolean ? kOSBooleanTrue : kOSBooleanFalse);
}

bool IOService::setProperty(const char *aKey, unsigned long long aValue,
                            unsigned int aNumberOfBits) {
  OSNumber *n = OSNumber::withNumber(aValue, aNumberOfBits);
  if (n == nullptr) return false;
  bool ok = setProperty(aKey, n);
  n->release();
  return ok;
}

OSObject *IOService::getProperty(const char *aKey) const {
  if (_props == nullptr || aKey == nullptr) return nullptr;
  return _props->getObject(aKey);
}

OSDictionary *IOService::getPropertyTable() const { return _props; }

void IOService::removeProperty(const char *aKey) {
  if (_props == nullptr || aKey == nullptr) return;
  _props->removeObject(aKey);
}

bool IOService::setProperty(const OSSymbol *aKey, OSObject *anObject) {
  if (aKey == nullptr || anObject == nullptr) return false;
  return setProperty(aKey->getCStringNoCopy(), anObject);
}

OSObject *IOService::getProperty(const OSSymbol *aKey) const {
  if (aKey == nullptr) return nullptr;
  return getProperty(aKey->getCStringNoCopy());
}

extern "C" {
uint32_t mock_super_start_calls() { return g_super_start; }
uint32_t mock_super_stop_calls() { return g_super_stop; }
uint32_t mock_register_calls() { return g_register_calls; }
const char *mock_last_registered_class() { return g_last_registered; }
uint32_t mock_attach_calls() { return g_attach; }
uint32_t mock_detach_calls() { return g_detach; }
uint32_t mock_terminate_calls() { return g_terminate; }
void mock_reset_lifecycle_counters() {
  g_super_start = 0;
  g_super_stop = 0;
  g_register_calls = 0;
  g_last_registered = "";
  g_attach = 0;
  g_detach = 0;
  g_terminate = 0;
}
}

/* ------------------------------------------------------------------ */
/* IOUserClient                                                       */
/* ------------------------------------------------------------------ */

OSDefineMetaClassAndStructors(IOUserClient, IOService)

bool IOUserClient::initWithTask(task_t owningTask, void *securityID,
                                UInt32 type) {
  _task = owningTask;
  _securityID = securityID;
  _type = type;
  _provider = nullptr;
  return IOService::init(nullptr);
}

bool IOUserClient::start(IOService *provider) {
  _provider = provider;
  return IOService::start(provider);
}

void IOUserClient::stop(IOService *provider) { IOService::stop(provider); }

void IOUserClient::free() { IOService::free(); }

IOReturn IOUserClient::clientClose() { return kIOReturnSuccess; }

IOReturn IOUserClient::clientDied() { return kIOReturnSuccess; }

IOService *IOUserClient::getService() const { return _provider; }

IOReturn IOUserClient::registerNotificationPort(mach_port_t port, UInt32 type,
                                                io_user_reference_t refCon) {
  (void)port;
  (void)type;
  (void)refCon;
  return kIOReturnUnsupported;
}

#if __LP64__
IOReturn IOUserClient::registerNotificationPort(mach_port_t port, UInt32 type,
                                                UInt32 refCon) {
  return registerNotificationPort(port, type,
                                  static_cast<io_user_reference_t>(refCon));
}
#endif

void IOUserClient::releaseNotificationPort(mach_port_t port) { (void)port; }

IOReturn IOUserClient::clientMemoryForType(UInt32 type, IOOptionBits *options,
                                           IOMemoryDescriptor **memory) {
  (void)type;
  (void)options;
  (void)memory;
  return kIOReturnUnsupported;
}

IOReturn IOUserClient::externalMethod(uint32_t selector,
                                      IOExternalMethodArguments *arguments,
                                      IOExternalMethodDispatch *dispatch,
                                      OSObject *target, void *reference) {
  (void)selector;
  (void)arguments;
  (void)dispatch;
  (void)target;
  (void)reference;
  return kIOReturnUnsupported;
}

/* ------------------------------------------------------------------ */
/* OSDictionary                                                       */
/* ------------------------------------------------------------------ */

OSDefineMetaClassAndStructors(OSDictionary, OSObject)

OSDictionary *OSDictionary::withCapacity(unsigned int capacity) {
  OSDictionary *d = new OSDictionary;
  if (d == nullptr) return nullptr;
  if (!d->initWithCapacity(capacity)) {
    d->release();
    return nullptr;
  }
  return d;
}

bool OSDictionary::initWithCapacity(unsigned int capacity) {
  _count = 0;
  _capacity = capacity == 0 ? 1 : capacity;
  _keys = static_cast<char **>(std::calloc(_capacity, sizeof(char *)));
  _values = static_cast<OSObject **>(std::calloc(_capacity, sizeof(OSObject *)));
  if (_keys == nullptr || _values == nullptr) {
    std::free(_keys);
    std::free(_values);
    _keys = nullptr;
    _values = nullptr;
    _capacity = 0;
    return false;
  }
  return true;
}

void OSDictionary::free() {
  for (unsigned int i = 0; i < _count; i++) {
    std::free(_keys[i]);
    if (_values[i] != nullptr) _values[i]->release();
  }
  std::free(_keys);
  std::free(_values);
  _keys = nullptr;
  _values = nullptr;
  _count = 0;
  _capacity = 0;
  OSObject::free();
}

const char *OSDictionary::copyKey(const char *key) {
  size_t n = std::strlen(key);
  char *k = static_cast<char *>(std::malloc(n + 1));
  if (k == nullptr) return nullptr;
  std::memcpy(k, key, n + 1);
  return k;
}

bool OSDictionary::ensure(unsigned int need) {
  if (need <= _capacity) return true;
  unsigned int cap = _capacity == 0 ? 1 : _capacity;
  while (cap < need) cap *= 2;
  char **keys = static_cast<char **>(std::realloc(_keys, cap * sizeof(char *)));
  if (keys == nullptr) return false;
  OSObject **vals =
      static_cast<OSObject **>(std::realloc(_values, cap * sizeof(OSObject *)));
  if (vals == nullptr) return false;
  _keys = keys;
  _values = vals;
  _capacity = cap;
  return true;
}

bool OSDictionary::setObject(const char *aKey, const OSObject *anObject) {
  if (aKey == nullptr || anObject == nullptr) return false;
  for (unsigned int i = 0; i < _count; i++) {
    if (std::strcmp(_keys[i], aKey) == 0) {
      anObject->retain();
      _values[i]->release();
      _values[i] = const_cast<OSObject *>(anObject);
      return true;
    }
  }
  if (!ensure(_count + 1)) return false;
  char *k = const_cast<char *>(copyKey(aKey));
  if (k == nullptr) return false;
  anObject->retain();
  _keys[_count] = k;
  _values[_count] = const_cast<OSObject *>(anObject);
  _count++;
  return true;
}

bool OSDictionary::setObject(const OSSymbol *aKey, const OSObject *anObject) {
  if (aKey == nullptr) return false;
  return setObject(aKey->getCStringNoCopy(), anObject);
}

bool OSDictionary::setObject(const OSString *aKey, const OSObject *anObject) {
  if (aKey == nullptr) return false;
  return setObject(aKey->getCStringNoCopy(), anObject);
}

void OSDictionary::removeObject(const char *aKey) {
  if (aKey == nullptr) return;
  for (unsigned int i = 0; i < _count; i++) {
    if (std::strcmp(_keys[i], aKey) == 0) {
      std::free(_keys[i]);
      OSObject *removed = _values[i];
      for (unsigned int j = i + 1; j < _count; j++) {
        _keys[j - 1] = _keys[j];
        _values[j - 1] = _values[j];
      }
      _count--;
      _keys[_count] = nullptr;
      _values[_count] = nullptr;
      if (removed != nullptr) removed->release();
      return;
    }
  }
}

OSObject *OSDictionary::getObject(const char *aKey) const {
  if (aKey == nullptr) return nullptr;
  for (unsigned int i = 0; i < _count; i++) {
    if (std::strcmp(_keys[i], aKey) == 0) return _values[i];
  }
  return nullptr;
}

OSObject *OSDictionary::getObject(const OSSymbol *aKey) const {
  if (aKey == nullptr) return nullptr;
  return getObject(aKey->getCStringNoCopy());
}

OSObject *OSDictionary::getObject(const OSString *aKey) const {
  if (aKey == nullptr) return nullptr;
  return getObject(aKey->getCStringNoCopy());
}

bool OSDictionary::isEqualTo(const OSObject *anObject) const {
  const OSDictionary *other = OSDynamicCast(OSDictionary, anObject);
  return other != nullptr && isEqualTo(other);
}

bool OSDictionary::isEqualTo(const OSDictionary *other) const {
  if (other == nullptr || other->_count != _count) return false;
  for (unsigned int i = 0; i < _count; i++) {
    if (other->getObject(_keys[i]) != _values[i]) return false;
  }
  return true;
}

const char *OSDictionary::keyAt(unsigned int index) const {
  return index < _count ? _keys[index] : nullptr;
}

OSObject *OSDictionary::objectAt(unsigned int index) const {
  return index < _count ? _values[index] : nullptr;
}

/* ------------------------------------------------------------------ */
/* OSArray                                                            */
/* ------------------------------------------------------------------ */

OSDefineMetaClassAndStructors(OSArray, OSObject)

OSArray *OSArray::withCapacity(unsigned int capacity) {
  OSArray *a = new OSArray;
  if (a == nullptr) return nullptr;
  if (!a->initWithCapacity(capacity)) {
    a->release();
    return nullptr;
  }
  return a;
}

bool OSArray::initWithCapacity(unsigned int capacity) {
  _count = 0;
  _capacity = capacity == 0 ? 1 : capacity;
  _items = static_cast<OSObject **>(std::calloc(_capacity, sizeof(OSObject *)));
  if (_items == nullptr) {
    _capacity = 0;
    return false;
  }
  return true;
}

void OSArray::free() {
  for (unsigned int i = 0; i < _count; i++) {
    if (_items[i] != nullptr) _items[i]->release();
  }
  std::free(_items);
  _items = nullptr;
  _count = 0;
  _capacity = 0;
  OSObject::free();
}

OSObject *OSArray::getObject(unsigned int index) const {
  return index < _count ? _items[index] : nullptr;
}

bool OSArray::setObject(unsigned int index, const OSObject *anObject) {
  if (index >= _count || anObject == nullptr) return false;
  anObject->retain();
  _items[index]->release();
  _items[index] = const_cast<OSObject *>(anObject);
  return true;
}

void OSArray::setObject(const OSObject *anObject) {
  if (anObject == nullptr) return;
  if (_count >= _capacity) {
    unsigned int cap = _capacity == 0 ? 1 : _capacity * 2;
    OSObject **items =
        static_cast<OSObject **>(std::realloc(_items, cap * sizeof(OSObject *)));
    if (items == nullptr) return;
    _items = items;
    _capacity = cap;
  }
  anObject->retain();
  _items[_count++] = const_cast<OSObject *>(anObject);
}

/* ------------------------------------------------------------------ */
/* OSNumber / OSString / OSBoolean                                    */
/* ------------------------------------------------------------------ */

OSDefineMetaClassAndStructors(OSNumber, OSObject)

OSNumber *OSNumber::withNumber(unsigned long long value, unsigned int size) {
  OSNumber *n = new OSNumber;
  if (n == nullptr) return nullptr;
  n->_value = value;
  n->_bits = size;
  return n;
}

OSNumber *OSNumber::withNumber(unsigned int value, unsigned int size) {
  return withNumber(static_cast<unsigned long long>(value), size);
}

bool OSNumber::isEqualTo(const OSObject *anObject) const {
  const OSNumber *other = OSDynamicCast(OSNumber, anObject);
  return other != nullptr && other->_value == _value && other->_bits == _bits;
}

void OSNumber::free() { OSObject::free(); }

OSDefineMetaClassAndStructors(OSString, OSObject)

OSString *OSString::withCString(const char *cString) {
  if (cString == nullptr) return nullptr;
  return withCStringLen(cString, static_cast<unsigned int>(std::strlen(cString)));
}

OSString *OSString::withCStringLen(const char *cString, unsigned int length) {
  if (cString == nullptr) return nullptr;
  OSString *s = new OSString;
  if (s == nullptr) return nullptr;
  char *buf = static_cast<char *>(std::malloc(length + 1));
  if (buf == nullptr) {
    s->release();
    return nullptr;
  }
  std::memcpy(buf, cString, length);
  buf[length] = '\0';
  s->_string = buf;
  s->_length = length;
  s->_owned = true;
  return s;
}

OSString *OSString::withCStringNoCopy(const char *cString, unsigned int length,
                                      const void *freeWhenDone) {
  if (cString == nullptr) return nullptr;
  OSString *s = new OSString;
  if (s == nullptr) return nullptr;
  s->_string = const_cast<char *>(cString);
  s->_length = length;
  s->_owned = freeWhenDone != nullptr;
  return s;
}

void OSString::free() {
  if (_owned) std::free(_string);
  _string = nullptr;
  _length = 0;
  OSObject::free();
}

bool OSString::isEqualTo(const OSObject *anObject) const {
  const OSString *other = OSDynamicCast(OSString, anObject);
  if (other != nullptr) return isEqualTo(other);
  const OSSymbol *sym = OSDynamicCast(OSSymbol, anObject);
  if (sym != nullptr) return isEqualTo(sym->getCStringNoCopy());
  return false;
}

bool OSString::isEqualTo(const OSString *aString) const {
  if (aString == nullptr) return false;
  return _length == aString->_length &&
         std::memcmp(_string, aString->_string, _length) == 0;
}

bool OSString::isEqualTo(const char *aString) const {
  if (aString == nullptr) return false;
  return std::strlen(aString) == _length &&
         std::memcmp(_string, aString, _length) == 0;
}

OSDefineMetaClassAndStructors(OSBoolean, OSObject)

OSBoolean::OSBoolean(bool value) : _value(value) {}

OSBoolean *const kOSBooleanTrue = new OSBoolean(true);
OSBoolean *const kOSBooleanFalse = new OSBoolean(false);

/* ------------------------------------------------------------------ */
/* OSSymbol (interned, like the kernel)                               */
/* ------------------------------------------------------------------ */

OSDefineMetaClassAndStructors(OSSymbol, OSObject)

namespace {

struct SymbolTable {
  std::map<std::string, OSSymbol *> map;
  ~SymbolTable() {
    for (auto &entry : map) {
      if (entry.second != nullptr) {
        entry.second->free();
        entry.second = nullptr;
      }
    }
  }
};

SymbolTable g_symbols;

OSSymbol *internSymbol(const char *cString) {
  if (cString == nullptr) return nullptr;
  auto it = g_symbols.map.find(cString);
  if (it != g_symbols.map.end()) {
    it->second->retain();
    return it->second;
  }
  OSSymbol *s = new OSSymbol;
  if (s == nullptr) return nullptr;
  const size_t n = std::strlen(cString);
  char *buf = static_cast<char *>(std::malloc(n + 1));
  if (buf == nullptr) {
    s->release();
    return nullptr;
  }
  std::memcpy(buf, cString, n + 1);
  s->setString(buf, static_cast<unsigned int>(n));
  s->retain(); /* the table keeps one reference, the caller one */
  g_symbols.map[std::string(cString)] = s;
  return s;
}

}  // namespace

const OSSymbol *OSSymbol::withCString(const char *cString) {
  return internSymbol(cString);
}

const OSSymbol *OSSymbol::withCStringNoCopy(const char *cString) {
  return internSymbol(cString);
}

bool OSSymbol::isEqualTo(const OSObject *anObject) const {
  const OSSymbol *other = OSDynamicCast(OSSymbol, anObject);
  return other != nullptr && isEqualTo(other);
}

bool OSSymbol::isEqualTo(const char *aString) const {
  if (aString == nullptr) return false;
  return std::strlen(aString) == _length &&
         std::memcmp(aString, _string, _length) == 0;
}

bool OSSymbol::isEqualTo(const OSSymbol *aSymbol) const {
  if (aSymbol == nullptr) return false;
  return aSymbol == this || isEqualTo(aSymbol->getCStringNoCopy());
}

void OSSymbol::free() {
  std::free(_string);
  _string = nullptr;
  _length = 0;
  OSObject::free();
}

/* ------------------------------------------------------------------ */
/* IOMemoryDescriptor / IOBufferMemoryDescriptor                      */
/* ------------------------------------------------------------------ */

OSDefineMetaClassAndStructors(IOMemoryDescriptor, OSObject)

IOMemoryDescriptor *IOMemoryDescriptor::withAddress(void *address,
                                                    IOByteCount withLength,
                                                    IODirection withDirection) {
  IOMemoryDescriptor *m = new IOMemoryDescriptor;
  if (m == nullptr) return nullptr;
  m->_address = address;
  m->_length = withLength;
  m->_direction = withDirection;
  m->_owned = false;
  return m;
}

IOMemoryDescriptor *IOMemoryDescriptor::withPhysicalAddress(
    IOPhysicalAddress address, IOByteCount withLength, IODirection withDirection) {
  return withAddress(reinterpret_cast<void *>(static_cast<uintptr_t>(address)),
                     withLength, withDirection);
}

void *IOMemoryDescriptor::getBytesNoCopy() { return _address; }

void *IOMemoryDescriptor::getBytesNoCopy(vm_offset_t offset, vm_size_t length) {
  if (offset > _length || length > _length - offset) return nullptr;
  return static_cast<uint8_t *>(_address) + offset;
}

void IOMemoryDescriptor::free() {
  if (_owned) bufFree(_address);
  _address = nullptr;
  _length = 0;
  OSObject::free();
}

OSDefineMetaClassAndStructors(IOBufferMemoryDescriptor, IOMemoryDescriptor)

IOBufferMemoryDescriptor *IOBufferMemoryDescriptor::withOptions(
    IOOptionBits options, vm_size_t capacity, vm_size_t alignment) {
  (void)options;
  if (alignment == 0) alignment = 1;
  const vm_size_t rounded =
      ((capacity + alignment - 1) / alignment) * alignment;
  IOBufferMemoryDescriptor *m = new IOBufferMemoryDescriptor;
  if (m == nullptr) return nullptr;
  void *buf = bufAlloc(rounded);
  if (buf == nullptr) {
    m->release();
    return nullptr;
  }
  std::memset(buf, 0, rounded);
  m->_address = buf;
  m->_length = rounded;
  m->_direction = kIODirectionInOut;
  m->_owned = true;
  return m;
}

IOBufferMemoryDescriptor *IOBufferMemoryDescriptor::withBytes(
    const void *bytes, vm_size_t withLength, IODirection withDirection) {
  IOBufferMemoryDescriptor *m = new IOBufferMemoryDescriptor;
  if (m == nullptr) return nullptr;
  void *buf = bufAlloc(withLength);
  if (buf == nullptr) {
    m->release();
    return nullptr;
  }
  if (bytes != nullptr && withLength > 0) std::memcpy(buf, bytes, withLength);
  m->_address = buf;
  m->_length = withLength;
  m->_direction = withDirection;
  m->_owned = true;
  return m;
}

void IOBufferMemoryDescriptor::free() { IOMemoryDescriptor::free(); }

extern "C" {
uint32_t mock_buf_total() { return g_buf_total; }
uint32_t mock_buf_live() { return g_buf_live; }
void mock_reset_buf_counters() { g_buf_total = 0; }
}

/* ------------------------------------------------------------------ */
/* IOPMPowerSource (mirrors v135-stage-check/iokit/Kernel/IOPMPowerSource.cpp)
 * ------------------------------------------------------------------ */

OSDefineMetaClassAndStructors(IOPMPowerSource, IOService)

IOPMPowerSource *IOPMPowerSource::powerSource() {
  IOPMPowerSource *ps = new IOPMPowerSource;
  if (ps != nullptr) {
    if (!ps->init()) {
      ps->release();
      return nullptr;
    }
    return ps;
  }
  return nullptr;
}

bool IOPMPowerSource::init() {
  if (!IOService::init(nullptr)) return false;
  settingsChangedSinceUpdate = false;
  properties = OSDictionary::withCapacity(20);
  return properties != nullptr;
}

void IOPMPowerSource::free() {
  if (properties != nullptr) {
    properties->release();
    properties = nullptr;
  }
  IOService::free();
}

void IOPMPowerSource::updateStatus() {
  g_update_status_calls++;
  if (!settingsChangedSinceUpdate) return;
  if (properties == nullptr) return;
  g_update_status_flushes++;
  for (unsigned int i = 0; i < properties->getCount(); i++) {
    const char *key = properties->keyAt(i);
    OSObject *obj = properties->objectAt(i);
    if (key == nullptr || obj == nullptr) continue;
    setProperty(key, obj);
  }
  settingsChangedSinceUpdate = false;
}

void IOPMPowerSource::setPSProperty(const OSSymbol *key, OSObject *val) {
  if (key == nullptr || val == nullptr || properties == nullptr) return;
  OSObject *lastVal = properties->getObject(key);
  if (lastVal != nullptr) {
    if (!val->isEqualTo(lastVal)) settingsChangedSinceUpdate = true;
  } else {
    settingsChangedSinceUpdate = true;
  }
  /* The dictionary retains the value (setObject). The real XNU
   * setPSProperty stores the object and releases the old one; a
   * temporary from OSNumber::withNumber is therefore owned by the
   * dictionary, and a driver may hand over a stack object safely. */
  val->retain();
  properties->setObject(key, val);
  val->release();
}

OSObject *IOPMPowerSource::getPSProperty(const OSSymbol *key) {
  if (key == nullptr || properties == nullptr) return nullptr;
  return properties->getObject(key);
}

void IOPMPowerSource::setExternalConnected(bool b) {
  setPSProperty(OSSymbol::withCString(kIOPMPSExternalConnectedKey),
                b ? kOSBooleanTrue : kOSBooleanFalse);
}
void IOPMPowerSource::setExternalChargeCapable(bool b) {
  setPSProperty(OSSymbol::withCString(kIOPMPSExternalChargeCapableKey),
                b ? kOSBooleanTrue : kOSBooleanFalse);
}
void IOPMPowerSource::setBatteryInstalled(bool b) {
  setPSProperty(OSSymbol::withCString(kIOPMPSBatteryInstalledKey),
                b ? kOSBooleanTrue : kOSBooleanFalse);
}
void IOPMPowerSource::setIsCharging(bool b) {
  setPSProperty(OSSymbol::withCString(kIOPMPSIsChargingKey),
                b ? kOSBooleanTrue : kOSBooleanFalse);
}
void IOPMPowerSource::setAtWarnLevel(bool b) {
  setPSProperty(OSSymbol::withCString(kIOPMPSAtWarnLevelKey),
                b ? kOSBooleanTrue : kOSBooleanFalse);
}
void IOPMPowerSource::setAtCriticalLevel(bool b) {
  setPSProperty(OSSymbol::withCString(kIOPMPSAtCriticalLevelKey),
                b ? kOSBooleanTrue : kOSBooleanFalse);
}
void IOPMPowerSource::setCurrentCapacity(unsigned int v) {
  OSNumber *n = OSNumber::withNumber(v, 32);
  if (n == nullptr) return;
  setPSProperty(OSSymbol::withCString(kIOPMPSCurrentCapacityKey), n);
  n->release();
}
void IOPMPowerSource::setMaxCapacity(unsigned int v) {
  OSNumber *n = OSNumber::withNumber(v, 32);
  if (n == nullptr) return;
  setPSProperty(OSSymbol::withCString(kIOPMPSMaxCapacityKey), n);
  n->release();
}
void IOPMPowerSource::setTimeRemaining(int v) {
  OSNumber *n = OSNumber::withNumber(static_cast<unsigned int>(v), 32);
  if (n == nullptr) return;
  setPSProperty(OSSymbol::withCString(kIOPMPSTimeRemainingKey), n);
  n->release();
}
void IOPMPowerSource::setAmperage(int v) {
  OSNumber *n = OSNumber::withNumber(static_cast<unsigned int>(v), 32);
  if (n == nullptr) return;
  setPSProperty(OSSymbol::withCString(kIOPMPSAmperageKey), n);
  n->release();
}
void IOPMPowerSource::setVoltage(unsigned int v) {
  OSNumber *n = OSNumber::withNumber(v, 32);
  if (n == nullptr) return;
  setPSProperty(OSSymbol::withCString(kIOPMPSVoltageKey), n);
  n->release();
}
void IOPMPowerSource::setCycleCount(unsigned int v) {
  OSNumber *n = OSNumber::withNumber(v, 32);
  if (n == nullptr) return;
  setPSProperty(OSSymbol::withCString(kIOPMPSCycleCountKey), n);
  n->release();
}
void IOPMPowerSource::setAdapterInfo(int v) {
  OSNumber *n = OSNumber::withNumber(static_cast<unsigned int>(v), 32);
  if (n == nullptr) return;
  setPSProperty(OSSymbol::withCString(kIOPMPSAdapterInfoKey), n);
  n->release();
}
void IOPMPowerSource::setLocation(int v) {
  OSNumber *n = OSNumber::withNumber(static_cast<unsigned int>(v), 32);
  if (n == nullptr) return;
  setPSProperty(OSSymbol::withCString(kIOPMPSLocationKey), n);
  n->release();
}
void IOPMPowerSource::setErrorCondition(OSSymbol *s) {
  setPSProperty(OSSymbol::withCString(kIOPMPSErrorConditionKey), s);
}
void IOPMPowerSource::setManufacturer(OSSymbol *s) {
  setPSProperty(OSSymbol::withCString(kIOPMPSManufacturerKey), s);
}
void IOPMPowerSource::setModel(OSSymbol *s) {
  setPSProperty(OSSymbol::withCString(kIOPMPSModelKey), s);
}
void IOPMPowerSource::setSerial(OSSymbol *s) {
  setPSProperty(OSSymbol::withCString(kIOPMPSSerialKey), s);
}
void IOPMPowerSource::setLegacyIOBatteryInfo(OSDictionary *d) {
  setPSProperty(OSSymbol::withCString(kIOPMPSLegacyBatteryInfoKey), d);
}

bool IOPMPowerSource::externalConnected() {
  return kOSBooleanTrue == getPSProperty(OSSymbol::withCString(kIOPMPSExternalConnectedKey));
}
bool IOPMPowerSource::externalChargeCapable() {
  return kOSBooleanTrue == getPSProperty(OSSymbol::withCString(kIOPMPSExternalChargeCapableKey));
}
bool IOPMPowerSource::batteryInstalled() {
  return kOSBooleanTrue == getPSProperty(OSSymbol::withCString(kIOPMPSBatteryInstalledKey));
}
bool IOPMPowerSource::isCharging() {
  return kOSBooleanTrue == getPSProperty(OSSymbol::withCString(kIOPMPSIsChargingKey));
}
bool IOPMPowerSource::atWarnLevel() {
  return kOSBooleanTrue == getPSProperty(OSSymbol::withCString(kIOPMPSAtWarnLevelKey));
}
bool IOPMPowerSource::atCriticalLevel() {
  return kOSBooleanTrue == getPSProperty(OSSymbol::withCString(kIOPMPSAtCriticalLevelKey));
}

unsigned int IOPMPowerSource::currentCapacity() {
  OSNumber *n = OSDynamicCast(OSNumber,
       getPSProperty(OSSymbol::withCString(kIOPMPSCurrentCapacityKey)));
  return n == nullptr ? 0u : n->unsignedValue();
}
unsigned int IOPMPowerSource::maxCapacity() {
  OSNumber *n = OSDynamicCast(OSNumber,
       getPSProperty(OSSymbol::withCString(kIOPMPSMaxCapacityKey)));
  return n == nullptr ? 0u : n->unsignedValue();
}
unsigned int IOPMPowerSource::capacityPercentRemaining() {
  const unsigned int m = maxCapacity();
  return m == 0u ? 0u : (100u * currentCapacity()) / m;
}
int IOPMPowerSource::amperage() {
  OSNumber *n = OSDynamicCast(OSNumber,
       getPSProperty(OSSymbol::withCString(kIOPMPSAmperageKey)));
  return n == nullptr ? 0 : static_cast<int>(n->unsignedValue());
}
unsigned int IOPMPowerSource::voltage() {
  OSNumber *n = OSDynamicCast(OSNumber,
       getPSProperty(OSSymbol::withCString(kIOPMPSVoltageKey)));
  return n == nullptr ? 0u : n->unsignedValue();
}
unsigned int IOPMPowerSource::cycleCount() {
  OSNumber *n = OSDynamicCast(OSNumber,
       getPSProperty(OSSymbol::withCString(kIOPMPSCycleCountKey)));
  return n == nullptr ? 0u : n->unsignedValue();
}
int IOPMPowerSource::location() {
  OSNumber *n = OSDynamicCast(OSNumber,
       getPSProperty(OSSymbol::withCString(kIOPMPSLocationKey)));
  return n == nullptr ? 0 : static_cast<int>(n->unsignedValue());
}

/* ------------------------------------------------------------------ */
/* IOLib / IOLocks / pexpert                                          */
/* ------------------------------------------------------------------ */

extern "C" {

void IOLog(const char *format, ...) {
  char buf[1024];
  va_list ap;
  va_start(ap, format);
  const int n = std::vsnprintf(buf, sizeof(buf), format, ap);
  va_end(ap);
  if (n < 0) return;
  g_logs.push_back(std::string(buf));
}

void *IOMalloc(vm_size_t size) {
  void *p = std::malloc(size == 0 ? 1 : size);
  if (p == nullptr) return nullptr;
  g_allocations[p] = size;
  g_iomalloc_total++;
  return p;
}

void IOFree(void *address, vm_size_t size) {
  (void)size;
  if (address == nullptr) return;
  auto it = g_allocations.find(address);
  if (it == g_allocations.end()) {
    g_iofree_unknown++;
    return;
  }
  g_allocations.erase(it);
  std::free(address);
}

IOLock *IOLockAlloc(void) {
  LockRecord *r = static_cast<LockRecord *>(std::malloc(sizeof(LockRecord)));
  if (r == nullptr) return nullptr;
  r->magic = kLockMagic;
  r->locked = 0;
  g_iolock_total++;
  g_iolock_live++;
  return reinterpret_cast<IOLock *>(r);
}

void IOLockFree(IOLock *lock) {
  if (lock == nullptr) return;
  LockRecord *r = reinterpret_cast<LockRecord *>(lock);
  if (r->magic != kLockMagic) return;
  r->magic = 0;
  g_iolock_live--;
  std::free(r);
}

void IOLockLock(IOLock *lock) {
  LockRecord *r = reinterpret_cast<LockRecord *>(lock);
  if (r == nullptr || r->magic != kLockMagic) return;
  r->locked = 1;
  g_iolock_lock++;
}

void IOLockUnlock(IOLock *lock) {
  LockRecord *r = reinterpret_cast<LockRecord *>(lock);
  if (r == nullptr || r->magic != kLockMagic) return;
  r->locked = 0;
  g_iolock_unlock++;
}

int PE_parse_boot_argn(const char *arg_string, void *arg_ptr, int max_len) {
  g_boot_calls++;
  if (arg_string == nullptr || arg_ptr == nullptr || max_len < 4) return 0;
  g_last_boot_key = arg_string;
  if (!g_boot_present) return 0;
  if (g_boot_key != arg_string) return 0;
  *static_cast<int *>(arg_ptr) = static_cast<int>(g_boot_value);
  return 1;
}

uint32_t mock_log_count() { return static_cast<uint32_t>(g_logs.size()); }

const char *mock_log_line(uint32_t index) {
  return index < g_logs.size() ? g_logs[index].c_str() : "";
}

uint32_t mock_log_contains(const char *needle) {
  uint32_t hits = 0;
  for (const std::string &line : g_logs) {
    if (line.find(needle) != std::string::npos) hits++;
  }
  return hits;
}

void mock_log_clear() { g_logs.clear(); }

uint32_t mock_iomalloc_total() { return g_iomalloc_total; }
uint32_t mock_iomalloc_live() { return static_cast<uint32_t>(g_allocations.size()); }
uint32_t mock_iofree_unknown() { return g_iofree_unknown; }
void mock_reset_alloc_counters() {
  g_iomalloc_total = 0;
  g_iofree_unknown = 0;
}

uint32_t mock_iolock_total() { return g_iolock_total; }
uint32_t mock_iolock_live() { return g_iolock_live; }
uint32_t mock_iolock_lock_calls() { return g_iolock_lock; }
uint32_t mock_iolock_unlock_calls() { return g_iolock_unlock; }
void mock_reset_lock_counters() {
  g_iolock_total = 0;
  g_iolock_lock = 0;
  g_iolock_unlock = 0;
}

void mock_set_boot_arg(const char *key, unsigned long long value, int present) {
  g_boot_key = key == nullptr ? "" : key;
  g_boot_value = value;
  g_boot_present = present;
}

const char *mock_last_boot_arg_key() { return g_last_boot_key.c_str(); }
uint32_t mock_boot_arg_calls() { return g_boot_calls; }
void mock_reset_boot_arg() {
  g_boot_key.clear();
  g_boot_value = 0;
  g_boot_present = 0;
  g_last_boot_key.clear();
  g_boot_calls = 0;
  g_boot_line.clear();
}

void mock_set_boot_line(const char *line) {
  g_boot_line = line == nullptr ? "" : line;
}

char *PE_boot_args(void) {
  return g_boot_line.empty() ? const_cast<char *>("")
                             : const_cast<char *>(g_boot_line.c_str());
}

uint32_t mock_batt_workloop_live() { return g_wl_live; }
uint32_t mock_batt_timer_live() { return g_timer_live; }
uint32_t mock_batt_timer_total() { return g_timer_total; }
uint32_t mock_batt_timer_cancel_calls() { return g_timer_cancel; }
uint32_t mock_batt_timer_remove_calls() { return g_timer_remove; }
uint32_t mock_batt_timer_last_ms() {
  return g_last_timer != nullptr ? g_last_timer->mockLastMS() : 0u;
}
uint32_t mock_batt_timer_armed() {
  return (g_last_timer != nullptr && g_last_timer->mockArmed()) ? 1u : 0u;
}
int mock_batt_timer_fire() {
  if (g_last_timer == nullptr) return 0;
  g_last_timer->mockFire();
  return 1;
}
uint32_t mock_batt_update_status_calls() { return g_update_status_calls; }
uint32_t mock_batt_update_status_flushes() { return g_update_status_flushes; }
void mock_batt_reset_timer_counters() {
  g_timer_total = 0;
  g_timer_cancel = 0;
  g_timer_remove = 0;
  g_update_status_calls = 0;
  g_update_status_flushes = 0;
}

uint32_t mock_batt_notifier_live() { return g_notifier_live; }
uint32_t mock_batt_notifier_removed() { return g_notifier_removed; }
const char *mock_batt_notifier_type() { return g_notifier_type.c_str(); }
const char *mock_batt_notifier_match_class() {
  return g_notifier_match_class.c_str();
}
int mock_batt_fire_boot_ready() {
  if (g_last_notifier == nullptr || !g_notifier_enabled ||
      g_notifier_handler == nullptr) {
    return 0;
  }
  return g_notifier_handler(g_notifier_target, g_notifier_ref, nullptr,
                            g_last_notifier)
             ? 1
             : 0;
}
void mock_batt_reset_notifier_counters() {
  g_notifier_removed = 0;
  g_notifier_type.clear();
  g_notifier_match_class.clear();
}

}  // extern "C"

OSDefineMetaClassAndStructors(IONotifier, OSObject)

void IONotifier::remove() {
  if (g_last_notifier == this) {
    g_last_notifier = nullptr;
    g_notifier_handler = nullptr;
    g_notifier_target = nullptr;
    g_notifier_ref = nullptr;
    g_notifier_enabled = false;
  }
  if (g_notifier_live > 0u) g_notifier_live--;
  g_notifier_removed++;
  release();
}

bool IONotifier::enable(bool state) {
  bool prev = g_notifier_enabled;
  g_notifier_enabled = state;
  return prev;
}

void IONotifier::disable() {
  g_notifier_enabled = false;
}

OSDictionary *IOService::serviceMatching(const char *className,
                                         OSDictionary *table) {
  if (className == nullptr) return nullptr;
  OSDictionary *dict =
      (table != nullptr) ? table : OSDictionary::withCapacity(2u);
  if (dict == nullptr) return nullptr;
  if (table != nullptr) dict->retain();
  OSString *s = OSString::withCString(className);
  if (s == nullptr) {
    dict->release();
    return nullptr;
  }
  dict->setObject("IOProviderClass", s);
  s->release();
  return dict;
}

IONotifier *IOService::addMatchingNotification(
    const OSSymbol *type, OSDictionary *matching,
    IOServiceMatchingNotificationHandler handler, void *target, void *ref,
    SInt32 priority) {
  (void)priority;
  if (type == nullptr || matching == nullptr || handler == nullptr) {
    return nullptr;
  }
  IONotifier *n = new IONotifier;
  if (n == nullptr) return nullptr;
  g_last_notifier = n;
  g_notifier_live++;
  g_notifier_type = type->getCStringNoCopy() ? type->getCStringNoCopy() : "";
  OSString *cls = OSDynamicCast(OSString, matching->getObject("IOProviderClass"));
  g_notifier_match_class =
      (cls != nullptr && cls->getCStringNoCopy() != nullptr)
          ? cls->getCStringNoCopy()
          : "";
  g_notifier_handler = handler;
  g_notifier_target = target;
  g_notifier_ref = ref;
  g_notifier_enabled = true;
  return n;
}

/* ------------------------------------------------------------------ */
/* IOWorkLoop / IOEventSource / IOTimerEventSource                    */
/* ------------------------------------------------------------------ */

OSDefineMetaClassAndStructors(IOEventSource, OSObject)

bool IOEventSource::init() {
  return initEventSource(nullptr, nullptr);
}

bool IOEventSource::initEventSource(OSObject *inOwner, Action inAction) {
  _owner = inOwner;
  _action = inAction;
  _workLoop = nullptr;
  _enabled = true;
  return true;
}

IOWorkLoop *IOEventSource::getWorkLoop() const { return _workLoop; }
void IOEventSource::setWorkLoop(IOWorkLoop *inWorkLoop) { _workLoop = inWorkLoop; }
void IOEventSource::enable() { _enabled = true; }
void IOEventSource::disable() { _enabled = false; }
bool IOEventSource::isEnabled() const { return _enabled; }

OSDefineMetaClassAndStructors(IOWorkLoop, OSObject)

bool IOWorkLoop::init() {
  _eventSources = 0u;
  g_wl_live++;
  return true;
}

IOWorkLoop *IOWorkLoop::workLoop() {
  IOWorkLoop *wl = new IOWorkLoop;
  if (wl == nullptr) return nullptr;
  if (!wl->init()) {
    wl->release();
    return nullptr;
  }
  return wl;
}

void IOWorkLoop::free() {
  if (g_wl_live > 0u) g_wl_live--;
  OSObject::free();
}

IOReturn IOWorkLoop::addEventSource(IOEventSource *newEvent) {
  if (newEvent == nullptr) return kIOReturnBadArgument;
  newEvent->setWorkLoop(this);
  newEvent->retain();
  _eventSources++;
  return kIOReturnSuccess;
}

IOReturn IOWorkLoop::removeEventSource(IOEventSource *toRemove) {
  if (toRemove == nullptr) return kIOReturnBadArgument;
  g_timer_remove++;
  toRemove->setWorkLoop(nullptr);
  if (_eventSources > 0u) _eventSources--;
  toRemove->release();
  return kIOReturnSuccess;
}

OSDefineMetaClassAndStructors(IOTimerEventSource, IOEventSource)

bool IOTimerEventSource::init() {
  return initTimer(nullptr, nullptr);
}

bool IOTimerEventSource::initTimer(OSObject *owner, Action action) {
  if (!IOEventSource::initEventSource(owner, reinterpret_cast<IOEventSource::Action>(action))) {
    return false;
  }
  _timerAction = action;
  _armed = false;
  _lastMS = 0u;
  g_timer_live++;
  g_timer_total++;
  g_last_timer = this;
  return true;
}

IOTimerEventSource *IOTimerEventSource::timerEventSource(OSObject *owner,
                                                         Action action) {
  IOTimerEventSource *t = new IOTimerEventSource;
  if (t == nullptr) return nullptr;
  if (!t->initTimer(owner, action)) {
    t->release();
    return nullptr;
  }
  return t;
}

void IOTimerEventSource::enable() { IOEventSource::enable(); }
void IOTimerEventSource::disable() { IOEventSource::disable(); }

IOReturn IOTimerEventSource::setTimeoutMS(UInt32 ms) {
  _lastMS = ms;
  _armed = true;
  return kIOReturnSuccess;
}

IOReturn IOTimerEventSource::cancelTimeout() {
  g_timer_cancel++;
  _armed = false;
  return kIOReturnSuccess;
}

void IOTimerEventSource::mockFire() {
  if (!_armed || !_enabled || _timerAction == nullptr) return;
  _armed = false;
  _timerAction(_owner, this);
}

void IOTimerEventSource::free() {
  if (g_last_timer == this) g_last_timer = nullptr;
  if (g_timer_live > 0u) g_timer_live--;
  IOEventSource::free();
}
