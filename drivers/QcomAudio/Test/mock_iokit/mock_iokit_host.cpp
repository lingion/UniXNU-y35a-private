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
#include <IOKit/IOService.h>
#include <IOKit/IOTimerEventSource.h>
#include <IOKit/IOUserClient.h>
#include <IOKit/IOWorkLoop.h>
#include <mach/mach_time.h>
#include <mach/message.h>
#include <libkern/c++/OSArray.h>
#include <libkern/c++/OSBoolean.h>
#include <libkern/c++/OSDictionary.h>
#include <libkern/c++/OSNumber.h>
#include <libkern/c++/OSObject.h>
#include <libkern/c++/OSString.h>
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

std::string g_boot_key;
unsigned long long g_boot_value = 0;
int g_boot_present = 0;
std::string g_boot_line = "";
std::string g_last_boot_key;
uint32_t g_boot_calls = 0;

uint64_t g_abs_time = 0;
uint32_t g_workloop_live = 0;
uint32_t g_timer_live = 0;
uint32_t g_timer_add_calls = 0;
uint32_t g_timer_remove_calls = 0;
uint32_t g_timer_cancel_calls = 0;
uint32_t g_timer_disable_calls = 0;
uint32_t g_timer_settimeout_calls = 0;
uint64_t g_timer_settimeout_us_total = 0;
uint32_t g_timer_fire_calls = 0;
IOTimerEventSource *g_last_timer = nullptr;
/* every live timer in creation order; mock_timer_fire() picks the last
 * armed one, so freeing a newer timer does not hide an older live one */
std::vector<IOTimerEventSource *> g_live_timers;

struct NoteRecord {
  uint32_t port;
  unsigned long ref;
  uint32_t type;
  std::vector<uint8_t> wire;
  std::vector<uint8_t> kernel_wire;
  int32_t option;
  uint32_t timeout;
};
std::vector<NoteRecord> g_notes;
int32_t g_note_send_result = MACH_MSG_SUCCESS;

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
  g_new_live++;
  g_new_total++;
  return ::operator new(size);
}

void OSObject::operator delete(void *p) {
  if (p != nullptr) {
    g_new_live--;
  }
  ::operator delete(p);
}

void OSObject::free() { delete this; }

const OSMetaClass *OSObject::metaClass() {
  static const OSMetaClass mc = {"OSObject", nullptr, false};
  return &mc;
}

void OSObject::retain() const { _retain++; }

void OSObject::release() const {
  _retain--;
  if (_retain <= 0) {
    const_cast<OSObject *>(this)->free();
  }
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

IOReturn IOUserClient::releaseNotificationPort(mach_port_t port) {
  (void)port;
  return kIOReturnSuccess;
}

extern "C" mach_msg_return_t mach_msg_send_from_kernel_with_options(
    mach_msg_header_t *msg, mach_msg_size_t send_size,
    mach_msg_option_t option, mach_msg_timeout_t timeout_val) {
  if (msg == nullptr || msg->msgh_remote_port == MACH_PORT_NULL) {
    return -1;
  }
  if (g_note_send_result != MACH_MSG_SUCCESS) {
    return g_note_send_result;
  }
  if (send_size < sizeof(*msg) || send_size != msg->msgh_size ||
      msg->msgh_bits != MACH_MSGH_BITS(MACH_MSG_TYPE_COPY_SEND, 0) ||
      msg->msgh_local_port != 0u || msg->msgh_voucher_port != 0u) {
    return -1;
  }
  NoteRecord rec;
  rec.port = static_cast<uint32_t>(msg->msgh_remote_port);
  rec.ref = 0ul;
  rec.type = static_cast<uint32_t>(msg->msgh_id);
  const uint8_t *p = reinterpret_cast<const uint8_t *>(msg);
  rec.kernel_wire.assign(p, p + send_size);
  /* Simple COPY_SEND/no-reply subset of XNU ipc_kmsg_copyin_from_kernel,
   * ipc_kmsg_copyout_header and ipc_kmsg_put: kernel 32B -> user 24B,
   * body unchanged; receive header swaps destination/reply and rights. */
  const uint32_t userHeader[6] = {
      17u << 8u, send_size - 8u, 0u, rec.port, 0u, rec.type};
  const uint8_t *h = reinterpret_cast<const uint8_t *>(userHeader);
  rec.wire.assign(h, h + sizeof(userHeader));
  rec.wire.insert(rec.wire.end(), p + sizeof(*msg), p + send_size);
  rec.option = option;
  rec.timeout = timeout_val;
  g_notes.push_back(rec);
  return MACH_MSG_SUCCESS;
}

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
  (void)aKey;
  (void)anObject;
  return false;
}

bool OSDictionary::setObject(const OSString *aKey, const OSObject *anObject) {
  if (aKey == nullptr) return false;
  return setObject(aKey->getCStringNoCopy(), anObject);
}

OSObject *OSDictionary::getObject(const char *aKey) const {
  if (aKey == nullptr) return nullptr;
  for (unsigned int i = 0; i < _count; i++) {
    if (std::strcmp(_keys[i], aKey) == 0) return _values[i];
  }
  return nullptr;
}

OSObject *OSDictionary::getObject(const OSSymbol *aKey) const {
  (void)aKey;
  return nullptr;
}

OSObject *OSDictionary::getObject(const OSString *aKey) const {
  if (aKey == nullptr) return nullptr;
  return getObject(aKey->getCStringNoCopy());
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

void OSNumber::free() { OSObject::free(); }

OSDefineMetaClassAndStructors(OSString, OSObject)

OSString *OSString::withCString(const char *cString) {
  if (cString == nullptr) return nullptr;
  const unsigned int length = static_cast<unsigned int>(std::strlen(cString));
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
  /* Kernel IOLog appends a trailing newline when the format has none and
   * keeps each call as its own entry; the capture joins fragments the way
   * the serial console shows them: a call that does not end with a newline
   * continues the previous open line, so one logical log line is one
   * entry (the driver emits a long line as several IOLog calls because
   * kern_IOLog varargs are 32-bit only). */
  const std::string text(buf);
  if (!g_logs.empty() && !g_logs.back().empty() &&
      g_logs.back()[g_logs.back().size() - 1u] != '\n') {
    g_logs.back() += text;
  } else {
    g_logs.push_back(text);
  }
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

void mock_reset_time() { g_abs_time = 0; }
void mock_advance_ns(uint64_t ns) { g_abs_time += ns; }
uint64_t mock_abs_time() { return g_abs_time; }

uint32_t mock_workloop_live() { return g_workloop_live; }
uint32_t mock_timer_live() { return g_timer_live; }
uint32_t mock_timer_add_calls() { return g_timer_add_calls; }
uint32_t mock_timer_remove_calls() { return g_timer_remove_calls; }
uint32_t mock_timer_cancel_calls() { return g_timer_cancel_calls; }
uint32_t mock_timer_disable_calls() { return g_timer_disable_calls; }
uint32_t mock_timer_settimeout_calls() { return g_timer_settimeout_calls; }
uint32_t mock_timer_settimeout_us_total() {
  return static_cast<uint32_t>(g_timer_settimeout_us_total);
}
uint32_t mock_timer_fire_calls() { return g_timer_fire_calls; }
void mock_reset_timer_counters() {
  g_timer_add_calls = 0;
  g_timer_remove_calls = 0;
  g_timer_cancel_calls = 0;
  g_timer_disable_calls = 0;
  g_timer_settimeout_calls = 0;
  g_timer_settimeout_us_total = 0;
  g_timer_fire_calls = 0;
}

int mock_timer_fire() {
  /* the most recently created armed timer; a fired timer is disarmed by
   * mockFire() until its callback re-arms it */
  IOTimerEventSource *t = nullptr;
  for (size_t i = g_live_timers.size(); i > 0u; --i) {
    if (g_live_timers[i - 1u]->mockArmed()) {
      t = g_live_timers[i - 1u];
      break;
    }
  }
  if (t == nullptr) return 0;
  g_timer_fire_calls++;
  t->mockFire();
  return 1;
}

uint32_t mock_note_count() { return static_cast<uint32_t>(g_notes.size()); }
int mock_note_get(uint32_t index, uint32_t *port, unsigned long *ref,
                  uint32_t *type) {
  if (index >= g_notes.size()) return 0;
  const NoteRecord &rec = g_notes[index];
  if (port != nullptr) *port = rec.port;
  if (ref != nullptr) *ref = rec.ref;
  if (type != nullptr) *type = rec.type;
  return 1;
}
uint32_t mock_note_contains(uint32_t fourcc) {
  uint32_t hits = 0;
  for (const NoteRecord &rec : g_notes) {
    if (rec.type == fourcc) hits++;
  }
  return hits;
}
void mock_note_clear() { g_notes.clear(); }

uint32_t mock_note_copy(uint32_t index, uint8_t *out, uint32_t capacity,
                        int32_t *option, uint32_t *timeout) {
  if (index >= g_notes.size()) {
    return 0u;
  }
  const NoteRecord &rec = g_notes[index];
  if (out != nullptr && capacity >= rec.wire.size()) {
    std::memcpy(out, rec.wire.data(), rec.wire.size());
  }
  if (option != nullptr) { *option = rec.option; }
  if (timeout != nullptr) { *timeout = rec.timeout; }
  return static_cast<uint32_t>(rec.wire.size());
}

void mock_note_set_send_result(int32_t result) { g_note_send_result = result; }

uint32_t mock_note_kernel_copy(uint32_t index, uint8_t *out, uint32_t capacity) {
  if (index >= g_notes.size()) { return 0u; }
  const std::vector<uint8_t> &wire = g_notes[index].kernel_wire;
  if (out != nullptr && capacity >= wire.size()) {
    std::memcpy(out, wire.data(), wire.size());
  }
  return static_cast<uint32_t>(wire.size());
}

}  // extern "C"

/* ------------------------------------------------------------------ */
/* Kernel time                                                        */
/* ------------------------------------------------------------------ */

extern "C" uint64_t mach_absolute_time(void) { return g_abs_time; }

extern "C" void absolutetime_to_nanoseconds(uint64_t abstime, uint64_t *result) {
  if (result != nullptr) *result = abstime;
}

/* ------------------------------------------------------------------ */
/* IOWorkLoop / IOEventSource / IOTimerEventSource                    */
/* ------------------------------------------------------------------ */

OSDefineMetaClassAndStructors(IOEventSource, OSObject)

bool IOEventSource::init() {
  _owner = nullptr;
  _action = nullptr;
  _workLoop = nullptr;
  _enabled = true;
  return true;
}

bool IOEventSource::initEventSource(OSObject *inOwner, Action inAction) {
  if (!init()) return false;
  _owner = inOwner;
  _action = inAction;
  return true;
}

IOWorkLoop *IOEventSource::getWorkLoop() const { return _workLoop; }

void IOEventSource::setWorkLoop(IOWorkLoop *inWorkLoop) {
  _workLoop = inWorkLoop;
}

void IOEventSource::enable() { _enabled = true; }

void IOEventSource::disable() { _enabled = false; }

bool IOEventSource::isEnabled() const { return _enabled; }

OSDefineMetaClassAndStructors(IOWorkLoop, OSObject)

bool IOWorkLoop::init() { return true; }

IOWorkLoop *IOWorkLoop::workLoop() {
  IOWorkLoop *loop = new IOWorkLoop;
  if (loop == nullptr) return nullptr;
  if (!loop->init()) {
    loop->release();
    return nullptr;
  }
  loop->_eventSources = 0;
  g_workloop_live++;
  return loop;
}

IOReturn IOWorkLoop::addEventSource(IOEventSource *newEvent) {
  if (newEvent == nullptr) return kIOReturnBadArgument;
  if (newEvent->getWorkLoop() == this) return kIOReturnSuccess;
  newEvent->setWorkLoop(this);
  _eventSources++;
  g_timer_add_calls++;
  return kIOReturnSuccess;
}

IOReturn IOWorkLoop::removeEventSource(IOEventSource *toRemove) {
  if (toRemove == nullptr) return kIOReturnBadArgument;
  if (toRemove->getWorkLoop() != this) return kIOReturnBadArgument;
  toRemove->setWorkLoop(nullptr);
  if (_eventSources > 0u) _eventSources--;
  g_timer_remove_calls++;
  return kIOReturnSuccess;
}

IOReturn IOWorkLoop::runAction(Action action, OSObject *target, void *arg0,
                               void *arg1, void *arg2, void *arg3) {
  if (action == nullptr) return kIOReturnBadArgument;
  action(target, arg0, arg1, arg2, arg3);
  return kIOReturnSuccess;
}

OSDefineMetaClassAndStructors(IOTimerEventSource, IOEventSource)

IOTimerEventSource *IOTimerEventSource::timerEventSource(OSObject *owner,
                                                         Action action) {
  IOTimerEventSource *timer = new IOTimerEventSource;
  if (timer == nullptr) return nullptr;
  if (!timer->initTimer(owner, action)) {
    timer->release();
    return nullptr;
  }
  g_timer_live++;
  g_last_timer = timer;
  g_live_timers.push_back(timer);
  return timer;
}

bool IOTimerEventSource::init() {
  _timerAction = nullptr;
  _deadlineAbs = 0;
  _intervalAbs = 0;
  _armed = false;
  _setTimeoutCalls = 0;
  return IOEventSource::init();
}

bool IOTimerEventSource::initTimer(OSObject *owner, Action action) {
  if (!init()) return false;
  _timerAction = action;
  _owner = owner;
  return true;
}

void IOTimerEventSource::enable() { IOEventSource::enable(); }

void IOTimerEventSource::disable() {
  g_timer_disable_calls++;
  IOEventSource::disable();
}

IOReturn IOTimerEventSource::setTimeoutTicks(UInt32 ticks) {
  return setTimeout(ticks, 1u);
}

IOReturn IOTimerEventSource::setTimeoutMS(UInt32 ms) {
  return setTimeout(ms, 1000000u);
}

IOReturn IOTimerEventSource::setTimeoutUS(UInt32 us) {
  return setTimeout(us, 1000u);
}

IOReturn IOTimerEventSource::setTimeout(UInt32 interval, UInt32 scale_factor) {
  if (_timerAction == nullptr) return kIOReturnNoResources;
  g_timer_settimeout_calls++;
  _setTimeoutCalls++;
  _intervalAbs = static_cast<uint64_t>(interval) *
                 static_cast<uint64_t>(scale_factor);
  g_timer_settimeout_us_total += _intervalAbs / 1000u;
  _deadlineAbs = g_abs_time + _intervalAbs;
  _armed = true;
  return kIOReturnSuccess;
}

IOReturn IOTimerEventSource::cancelTimeout() {
  g_timer_cancel_calls++;
  _armed = false;
  return kIOReturnSuccess;
}

void IOTimerEventSource::mockFire() {
  if (_timerAction == nullptr) return;
  /* a fired timeout disarms the timer, as in xnu: it stays silent until
   * the callback arms it again */
  _armed = false;
  _timerAction(_owner, this);
}

void IOTimerEventSource::free() {
  if (g_timer_live > 0u) g_timer_live--;
  if (g_last_timer == this) g_last_timer = nullptr;
  for (size_t i = g_live_timers.size(); i > 0u; --i) {
    if (g_live_timers[i - 1u] == this) {
      g_live_timers.erase(g_live_timers.begin() +
                          static_cast<std::ptrdiff_t>(i - 1u));
      break;
    }
  }
  IOEventSource::free();
}

void IOWorkLoop::free() {
  if (g_workloop_live > 0u) g_workloop_live--;
  OSObject::free();
}
