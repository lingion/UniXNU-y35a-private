// SPDX-License-Identifier: BSD-2-Clause-Patent
//
// QcomAudioNullSinkDriver.cpp -- thinnest IOAudio2Device / user client kernel
// shell around qcom_audio_nullsink (QcomAudioNullSinkV3). No MMIO access, no
// volatile register, no dynamic allocation on the externalMethod path, no
// libc call.
//
// Class names (KIMITK-16g102-coreaudio-consumer-contract.md section 5.1,
// 5.6, and drivers/HidShim4903/IOHIDDevice4903.cpp:17 for the local
// stand-in precedent):
//   IOAudio2Device            local stand-in, : IOService. Declared here
//                             because the 4903 tree has no IOAudio2Family
//                             source. Never registered under this name.
//   IOAudio2DeviceUserClient  local stand-in, : IOUserClient.
//   KimitkAudioNullSinkDevice : IOAudio2Device. Registered subclass.
//   KimitkAudioNullSinkUserClient : IOAudio2DeviceUserClient.
// The HAL matches with IOServiceMatching("IOAudio2Device") and then calls
// IOObjectConformsTo(service, "IOAudio2Device") (contract lines 110-111,
// 154), which walks the superclass chain, so the registered class may be a
// subclass. The IORegistry class string of the registered object is
// "KimitkAudioNullSinkDevice"; an IOKit personality must therefore name
// IOClass = KimitkAudioNullSinkDevice (see the shell report).
//
// Gate: y35a_audio_nullsink must be present and non-zero. Closed gate:
// start() returns false before any allocation, log line or registration.
//
// Four kernel-side facts are unverified (v3 report section 4.4): the
// IOAudio2Device registration match, the Engine Running offset, the 4CC
// notifications and the semantics of selectors 0 / 1 / 9 / 11 (and the
// 8 / 12 handlers). Each one is logged with an "UNVERIFIED" line under a
// per-event budget and answered with a safe return code; none is faked.

#include <IOKit/IOBufferMemoryDescriptor.h>
#include <IOKit/IOLib.h>
#include <IOKit/IOLocks.h>
#include <IOKit/IOMemoryDescriptor.h>
#include <IOKit/IOService.h>
#include <IOKit/IOUserClient.h>
#include <libkern/c++/OSArray.h>
#include <libkern/c++/OSBoolean.h>
#include <libkern/c++/OSDictionary.h>
#include <libkern/c++/OSNumber.h>
#include <libkern/c++/OSString.h>
#include <mach/vm_param.h>
#include <pexpert/pexpert.h>

#include "QcomAudioNullSinkDriver.h"

extern "C" {
qcom_audio_nullsink_driver::DriverStats native_qcom_audio_stats = {};
}

namespace qcom_audio_nullsink_driver {

namespace {

using namespace qcom_audio_nullsink;

/* ------------------------------------------------------------------ */
/* Log strings                                                        */
/* ------------------------------------------------------------------ */

const char kLogPrefix[] = "Y35A-AUDIO: ";

const char kLogGateClosed[] =
    "start gate closed: boot-arg y35a_audio_nullsink absent or 0, no "
    "registration, allocation or log";
const char kLogStartFailed[] =
    "start failed: resource or dictionary setup error, no registration";
const char kLogStartOk[] =
    "start ok: class KimitkAudioNullSinkDevice conforms to IOAudio2Device, "
    "registered";
const char kLogUnverifiedRegistration[] =
    "UNVERIFIED registration: IOClass KimitkAudioNullSinkDevice and "
    "IOMatchCategory IOAudio2Device need the 0011 personality; no "
    "IOAudio2Family binary on 16G102 to prove the match";
const char kLogUnverifiedEngineRunning[] =
    "UNVERIFIED Engine Running: status page +0x28 and beyond are untouched; "
    "running state is only the is running property";
const char kLogUnverifiedNotifications[] =
    "UNVERIFIED 4CC notifications: goin halt prop cval conf are never sent";
const char kLogUnverifiedSelectors[] =
    "UNVERIFIED selectors: 0 and 1 pass to deviceStart and deviceEnd; 8 9 11 "
    "12 refused with kErrSelector; 9 and 11 semantics unknown";
const char kLogUnverifiedTransport[] =
    "UNVERIFIED transport type: 'null' (0x6e756c6c) enters 16G102 "
    "VirtualAudio NullDevice; post-open route unverified";
const char kLogUnverifiedAsbd[] =
    "UNVERIFIED ASBD wire layout: 40 bytes copied field by field in "
    "QcomAudioNullSinkV3 Asbd order; the HAL field offsets are not pinned";
const char kLogUnverifiedNoPump[] =
    "UNVERIFIED pump: no timer, deviceTick is never called by this shell";
const char kLogClientOpen[] =
    "newUserClient ok type 0, 1 client open, the 4CC notifications are "
    "still UNVERIFIED";
const char kLogClientRefused[] =
    "newUserClient refused: device not started or wrong type";
const char kLogNotePort[] =
    "registerNotificationPort accepted, notes_sent stays 0, the 4CC "
    "notifications are UNVERIFIED and never sent";
const char kLogMapRefused[] =
    "clientMemoryForType refused: not started, wrong stream or unsupported "
    "type";
const char kLogMapStream[] =
    "clientMemoryForType stream ring mapped, options from the stream "
    "dictionary buffer mapping options";

/* ------------------------------------------------------------------ */
/* Log budget: kLogLinesPerPhase lines per event kind per boot, for    */
/* the event kinds that can repeat (start attempts, selectors, memory  */
/* mappings, client opens). The start-time UNVERIFIED block is logged  */
/* once per boot.                                                      */
/* ------------------------------------------------------------------ */

struct LogBudget {
  uint32_t lines;
};

enum LogKind {
  kLogStart = 0,
  kLogSelectorNote = 1,
  kLogSelectorFail = 2,
  kLogClient = 3,
  kLogMemory = 4,
  kLogHandshake = 5,
  kLogKindCount = 6
};

LogBudget g_budgets[kLogKindCount];
bool g_unverifiedLogged = false;

bool budgetAllow(LogKind kind) {
  const uint32_t limit =
      (kind == kLogHandshake) ? kLogHandshakeLines : kLogLinesPerPhase;
  if (g_budgets[kind].lines >= limit) {
    native_qcom_audio_stats.logs_suppressed++;
    return false;
  }
  g_budgets[kind].lines++;
  native_qcom_audio_stats.logs_written++;
  return true;
}

/* Emit one start-time line once per boot. */
void logOnce(const char *text) {
  if (g_unverifiedLogged) {
    native_qcom_audio_stats.logs_suppressed++;
    return;
  }
  native_qcom_audio_stats.logs_written++;
  IOLog("%s%s\n", kLogPrefix, text);
}

/* v3 configLog() writes each line as several fragments (label, "=",
 * value, "\n"). Collect them on the stack and emit one IOLog per line. */
struct ConfigLogLine {
  char buf[160];
  uint32_t len;
};

void configLogWrite(void *ctx, const char *text) {
  ConfigLogLine *line = static_cast<ConfigLogLine *>(ctx);
  if (line == nullptr || text == nullptr) {
    return;
  }
  for (uint32_t i = 0u; text[i] != '\0'; ++i) {
    const char c = text[i];
    if (c == '\n') {
      line->buf[line->len] = '\0';
      IOLog("%s%s\n", kLogPrefix, line->buf);
      native_qcom_audio_stats.logs_written++;
      line->len = 0u;
    } else if (line->len + 1u < sizeof(line->buf)) {
      line->buf[line->len++] = c;
    }
  }
}

/* ------------------------------------------------------------------ */
/* Status -> IOReturn                                                 */
/* ------------------------------------------------------------------ */

IOReturn statusToReturn(Status st) {
  switch (st) {
    case kOk:
      return kIOReturnSuccess;
    case kErrNull:
    case kErrState:
      return kIOReturnNotReady;
    case kErrControlId:
    case kErrStream:
      return kIOReturnNotFound;
    case kErrValue:
    case kErrArgLength:
    case kErrArg:
      return kIOReturnBadArgument;
    case kErrSampleRate:
    case kErrFormat:
    case kErrSelector:
    case kErrMapType:
      return kIOReturnUnsupported;
    case kErrGate:
      return kIOReturnNotPermitted;
    default:
      return kIOReturnError;
  }
}

bool selectorUnverified(uint32_t selector) {
  return selector == kSelectorSetControlValueExtended ||
         selector == kSelectorSelector9 || selector == kSelectorSelector11 ||
         selector == kSelectorSelector12;
}

bool selectorCoreUnverified(uint32_t selector) {
  return selector == kSelectorStart || selector == kSelectorEnd ||
         selector == kSelectorSelector9 || selector == kSelectorSelector11;
}

/* ------------------------------------------------------------------ */
/* v3 Dict -> OSObject. Node-backed views only: dictArrayItems and    */
/* dictMembers keep the node; dictArray / dictDict lose it.           */
/* ------------------------------------------------------------------ */

const Kv *memberAt(const Dict *view, uint32_t i) {
  if (view->node != nullptr) {
    const Kv *pool = (view->base != nullptr) ? view->base : view->items;
    return &pool[view->node->items[i]];
  }
  return &view->items[i];
}

OSObject *valueToObject(const Dict *view, const Kv *kv, unsigned int depth);

OSArray *arrayToObject(const Dict *view, unsigned int depth) {
  OSArray *arr = OSArray::withCapacity(view->count == 0u ? 1u : view->count);
  if (arr == nullptr) {
    return nullptr;
  }
  for (uint32_t i = 0u; i < view->count; ++i) {
    OSObject *child = valueToObject(view, memberAt(view, i), depth + 1u);
    if (child == nullptr) {
      arr->release();
      return nullptr;
    }
    arr->setObject(child);
    child->release();
  }
  return arr;
}

OSDictionary *dictToObject(const Dict *view, unsigned int depth) {
  OSDictionary *dict =
      OSDictionary::withCapacity(view->count == 0u ? 1u : view->count);
  if (dict == nullptr) {
    return nullptr;
  }
  for (uint32_t i = 0u; i < view->count; ++i) {
    const Kv *m = memberAt(view, i);
    if (m->key == nullptr) {
      dict->release();
      return nullptr;
    }
    OSObject *child = valueToObject(view, m, depth + 1u);
    if (child == nullptr) {
      dict->release();
      return nullptr;
    }
    const bool set = dict->setObject(m->key, child);
    child->release();
    if (!set) {
      dict->release();
      return nullptr;
    }
  }
  return dict;
}

/* XNU 4903 OSString only provides withCString(const char *), not
 * withCStringLen. Use the pointer directly when already NUL-terminated at
 * len; otherwise copy into a bounded stack buffer. */
OSString *makeOSString(const char *text, uint32_t len) {
  if (text == nullptr) {
    return nullptr;
  }
  if (text[len] == '\0') {
    return OSString::withCString(text);
  }
  char buf[256];
  if (len >= sizeof(buf)) {
    return nullptr;
  }
  for (uint32_t i = 0u; i < len; ++i) {
    buf[i] = text[i];
  }
  buf[len] = '\0';
  return OSString::withCString(buf);
}

OSObject *valueToObject(const Dict *view, const Kv *kv, unsigned int depth) {
  /* The v3 dictionary is three levels deep (device, stream, format). */
  if (depth > 6u) {
    return nullptr;
  }
  switch (kv->kind) {
    case kValueString:
      if (kv->text == nullptr) {
        return nullptr;
      }
      return makeOSString(kv->text, kv->text_len);
    case kValueSint32:
      return OSNumber::withNumber(kv->num_lo, 32u);
    case kValueUint64:
      return OSNumber::withNumber(
          (static_cast<unsigned long long>(kv->num_hi) << 32) | kv->num_lo,
          64u);
    case kValueBool:
      return (kv->num_lo != 0u) ? kOSBooleanTrue : kOSBooleanFalse;
    case kValueArray:
    case kValueDict: {
      Dict child;
      child.base = (view->base != nullptr) ? view->base : view->items;
      child.items = nullptr;
      child.node = kv;
      child.count = kv->count;
      if (kv->kind == kValueArray) {
        return arrayToObject(&child, depth);
      }
      return dictToObject(&child, depth);
    }
    default:
      return nullptr;
  }
}

/* Copy the member named `key` (an Array or a Dict) into an OSObject. */
OSObject *copyMember(const Dict *root, const char *key) {
  const Kv *k = dictFind(root, key);
  if (k == nullptr) {
    return nullptr;
  }
  return valueToObject(root, k, 0u);
}

/* externalMethod never reads beyond four scalars: the largest fixed
 * shape in the v3 selector table is three inputs (selector 7). */
enum : uint32_t { kScalarMax = 4u };

}  // namespace

int gateOpenFromBootArg(const BootArgOps *ops) {
  return qcomAudioNullSinkBootArgParse(ops);
}

void resetLogBudgetsForTest() {
  for (uint32_t i = 0u; i < static_cast<uint32_t>(kLogKindCount); ++i) {
    g_budgets[i].lines = 0u;
  }
  g_unverifiedLogged = false;
}

}  // namespace qcom_audio_nullsink_driver

OSDefineMetaClassAndStructors(IOAudio2Device, IOService)
OSDefineMetaClassAndStructors(IOAudio2DeviceUserClient, IOUserClient)

#pragma push_macro("super")
#undef super
#define super IOAudio2Device
OSDefineMetaClassAndStructors(KimitkAudioNullSinkDevice, IOAudio2Device)

bool KimitkAudioNullSinkDevice::init(OSDictionary *dictionary) {
  _lock = nullptr;
  _device = nullptr;
  _ring = nullptr;
  _ringFrames = 0u;
  _ringMem = nullptr;
  _inputRing = nullptr;
  _inputRingFrames = 0u;
  _inputRingMem = nullptr;
  _statusMem = nullptr;
  _started = false;
  _clients = 0u;
  return super::init(dictionary);
}

void KimitkAudioNullSinkDevice::releaseResources() {
  if (_ringMem != nullptr) {
    _ringMem->release();
    _ringMem = nullptr;
  }
  if (_inputRingMem != nullptr) {
    _inputRingMem->release();
    _inputRingMem = nullptr;
  }
  if (_statusMem != nullptr) {
    _statusMem->release();
    _statusMem = nullptr;
  }
  if (_device != nullptr) {
    IOFree(_device, sizeof(qcom_audio_nullsink::Device));
    _device = nullptr;
  }
  if (_lock != nullptr) {
    IOLockFree(_lock);
    _lock = nullptr;
  }
  _ring = nullptr;
  _ringFrames = 0u;
  _inputRing = nullptr;
  _inputRingFrames = 0u;
  _started = false;
}

void KimitkAudioNullSinkDevice::free() {
  releaseResources();
  super::free();
}

bool KimitkAudioNullSinkDevice::failStart(IOService *provider) {
  using namespace qcom_audio_nullsink_driver;
  native_qcom_audio_stats.start_failures++;
  releaseResources();
  super::stop(provider);
  if (budgetAllow(kLogStart)) {
    IOLog("%s%s\n", kLogPrefix, kLogStartFailed);
  }
  return false;
}

bool KimitkAudioNullSinkDevice::start(IOService *provider) {
  using namespace qcom_audio_nullsink;
  using namespace qcom_audio_nullsink_driver;

  native_qcom_audio_stats.start_calls++;

  /* Gate first: a closed gate leaves no allocation, no registration, no
   * super::start() and one budgeted log line. */
  BootArgOps ops;
  ops.parse = &PE_parse_boot_argn;
  ops.override_value = nullptr;
  if (gateOpenFromBootArg(&ops) == 0) {
    native_qcom_audio_stats.gate_closed++;
    if (budgetAllow(kLogStart)) {
      IOLog("%s%s\n", kLogPrefix, kLogGateClosed);
    }
    return false;
  }

  if (!super::start(provider)) {
    native_qcom_audio_stats.start_failures++;
    return false;
  }

  _lock = IOLockAlloc();
  if (_lock == nullptr) {
    return failStart(provider);
  }

  /* PCM ring: one kernel/user shared buffer, kRingBytes rounded up to the
   * page size by IOKit. Never reallocated. */
  _ringMem = IOBufferMemoryDescriptor::withOptions(
      kIODirectionInOut | kIOMemoryKernelUserShared, kRingBytes, page_size);
  if (_ringMem == nullptr) {
    return failStart(provider);
  }
  _ring = static_cast<uint8_t *>(_ringMem->getBytesNoCopy());
  if (_ring == nullptr || _ringMem->getLength() < kRingBytes) {
    return failStart(provider);
  }
  _ringFrames = kIoBufferFrameSize;

  /* Input PCM ring: zero-filled 1ch 48 kHz 16-bit silence buffer. Never
   * populated with fabricated hardware ADC samples. */
  _inputRingMem = IOBufferMemoryDescriptor::withOptions(
      kIODirectionInOut | kIOMemoryKernelUserShared, kInputRingBytes,
      page_size);
  if (_inputRingMem == nullptr) {
    return failStart(provider);
  }
  _inputRing = static_cast<uint8_t *>(_inputRingMem->getBytesNoCopy());
  if (_inputRing == nullptr || _inputRingMem->getLength() < kInputRingBytes) {
    return failStart(provider);
  }
  for (uint32_t i = 0u; i < kInputRingBytes; ++i) {
    _inputRing[i] = 0u;
  }
  _inputRingFrames = kIoBufferFrameSize;

  _device =
      static_cast<qcom_audio_nullsink::Device *>(IOMalloc(sizeof(Device)));
  if (_device == nullptr) {
    return failStart(provider);
  }
  Config cfg;
  if (configDefaults(&cfg) != kOk || configValidate(&cfg) != kOk) {
    return failStart(provider);
  }
  if (qcomAudioNullSinkInit(_device, _ring, _ringFrames, kStatusV2Bytes, 1,
                            &cfg) != kOk) {
    return failStart(provider);
  }
  if (deviceSetInputRing(_device, _inputRing, _inputRingFrames) != kOk) {
    return failStart(provider);
  }
  if (qcomAudioNullSinkDescribe(_device) != kOk) {
    return failStart(provider);
  }

  /* Self check of the dictionary this shell is about to publish. */
  Dict root;
  Format expect;
  if (qcomAudioNullSinkDeviceDict(_device, &root) != kOk ||
      formatDefault(&expect) != kOk ||
      deviceDictValidate(&root, &_device->config, &expect) != kOk) {
    return failStart(provider);
  }

  /* Status page descriptor: the live wire bytes of the v3 device. Made
   * once; the HAL writes position_a / position_b through it. */
  const uint8_t *page = nullptr;
  uint32_t pageBytes = 0u;
  if (qcomAudioNullSinkStatusPage(_device, &page, &pageBytes) != kOk ||
      page == nullptr || pageBytes != kStatusV2Bytes) {
    return failStart(provider);
  }
  _statusMem = IOMemoryDescriptor::withAddress(const_cast<uint8_t *>(page),
                                               pageBytes, kIODirectionInOut);
  if (_statusMem == nullptr) {
    return failStart(provider);
  }

  if (!publishProperties()) {
    return failStart(provider);
  }

  _started = true;
  registerService();
  native_qcom_audio_stats.registered++;

  if (budgetAllow(kLogStart)) {
    IOLog("%s%s\n", kLogPrefix, kLogStartOk);
  }
  logOnce(kLogUnverifiedRegistration);
  logOnce(kLogUnverifiedEngineRunning);
  logOnce(kLogUnverifiedNotifications);
  logOnce(kLogUnverifiedSelectors);
  logOnce(kLogUnverifiedTransport);
  logOnce(kLogUnverifiedAsbd);
  logOnce(kLogUnverifiedNoPump);
  g_unverifiedLogged = true;
  ConfigLogLine line;
  line.len = 0u;
  LogSink sink;
  sink.write = &configLogWrite;
  sink.ctx = &line;
  qcomAudioNullSinkConfigLog(_device, &sink);
  return true;
}

void KimitkAudioNullSinkDevice::stop(IOService *provider) {
  native_qcom_audio_stats.stop_calls++;
  if (_lock != nullptr) {
    IOLockLock(_lock);
    _started = false;
    IOLockUnlock(_lock);
  } else {
    _started = false;
  }
  super::stop(provider);
}

void KimitkAudioNullSinkDevice::lockState() {
  if (_lock != nullptr) {
    IOLockLock(_lock);
  }
}

void KimitkAudioNullSinkDevice::unlockState() {
  if (_lock != nullptr) {
    IOLockUnlock(_lock);
  }
}

bool KimitkAudioNullSinkDevice::startedLocked() const {
  return _started && _device != nullptr;
}

uint32_t KimitkAudioNullSinkDevice::outputStreamId() const {
  if (_device == nullptr) {
    return qcom_audio_nullsink::kDefaultStreamId;
  }
  return _device->config.output_stream_id;
}

uint32_t KimitkAudioNullSinkDevice::inputStreamId() const {
  if (_device == nullptr) {
    return qcom_audio_nullsink::kDefaultInputStreamId;
  }
  return _device->config.input_stream_id;
}

/* IORegistry properties: the v3 device dictionary members plus the
 * optional properties the contract lists. "class" is not published as a
 * property: the IORegistry class string comes from the meta class name.
 * No device-level "sample rate" property: the HAL reads it as a CFNumber
 * double (contract 5.2) and OSNumber cannot carry a double. */
bool KimitkAudioNullSinkDevice::publishProperties() {
  using namespace qcom_audio_nullsink;
  using namespace qcom_audio_nullsink_driver;
  if (_device == nullptr) {
    return false;
  }
  Dict root;
  if (qcomAudioNullSinkDeviceDict(_device, &root) != kOk) {
    return false;
  }
  const char *uid = nullptr;
  uint32_t uidLen = 0u;
  if (dictString(&root, "device UID", &uid, &uidLen) != kOk ||
      uid == nullptr) {
    return false;
  }
  uint32_t priv = 1u;
  if (dictBool(&root, "is private", &priv) != kOk) {
    return false;
  }
  OSString *uidObj = makeOSString(uid, uidLen);
  if (uidObj == nullptr) {
    return false;
  }
  bool ok = setProperty("device UID", uidObj);
  uidObj->release();
  if (!ok) {
    return false;
  }
  if (!setProperty("is private", priv != 0u)) {
    return false;
  }
  OSObject *streams = copyMember(&root, "output streams");
  if (streams == nullptr) {
    return false;
  }
  ok = setProperty("output streams", streams);
  streams->release();
  if (!ok) {
    return false;
  }
  OSObject *inStreams = copyMember(&root, "input streams");
  if (inStreams == nullptr) {
    return false;
  }
  ok = setProperty("input streams", inStreams);
  inStreams->release();
  if (!ok) {
    return false;
  }
  OSObject *controls = copyMember(&root, "controls");
  if (controls == nullptr) {
    return false;
  }
  ok = setProperty("controls", controls);
  controls->release();
  if (!ok) {
    return false;
  }
  if (!setProperty("transport type",
                   static_cast<unsigned long long>(kTransportTypeNull),
                   32u)) {
    return false;
  }
  if (!setProperty("io buffer frame size",
                   static_cast<unsigned long long>(kIoBufferFrameSize), 32u)) {
    return false;
  }
  /* Engine Running is unverified: the property is always false. */
  return setProperty("is running", false);
}

void KimitkAudioNullSinkDevice::noteClientOpen() {
  using namespace qcom_audio_nullsink_driver;
  _clients++;
  if (budgetAllow(kLogClient)) {
    IOLog("%s%s open=%u refused=%u\n", kLogPrefix, kLogClientOpen,
          static_cast<unsigned>(native_qcom_audio_stats.client_open),
          static_cast<unsigned>(native_qcom_audio_stats.client_open_refused));
  }
}

void KimitkAudioNullSinkDevice::noteClientClosed() {
  _clients--;
}

bool KimitkAudioNullSinkDevice::clientAllowed() {
  if (_lock == nullptr) {
    return false;
  }
  IOLockLock(_lock);
  const bool ok = startedLocked();
  IOLockUnlock(_lock);
  return ok;
}

IOReturn KimitkAudioNullSinkDevice::newUserClient(task_t owningTask,
                                                  void *securityID,
                                                  UInt32 type,
                                                  OSDictionary *properties,
                                                  IOUserClient **handler) {
  (void)properties;
  return newUserClient(owningTask, securityID, type, handler);
}

IOReturn KimitkAudioNullSinkDevice::newUserClient(task_t owningTask,
                                                  void *securityID,
                                                  UInt32 type,
                                                  IOUserClient **handler) {
  using namespace qcom_audio_nullsink_driver;
  if (handler == nullptr) {
    return kIOReturnBadArgument;
  }
  *handler = nullptr;
  if (!clientAllowed()) {
    native_qcom_audio_stats.client_open_refused++;
    if (budgetAllow(kLogClient)) {
      IOLog("%s%s type=%u\n", kLogPrefix, kLogClientRefused,
            static_cast<unsigned>(type));
    }
    return kIOReturnNotReady;
  }
  if (type != kUserClientType) {
    native_qcom_audio_stats.client_open_refused++;
    if (budgetAllow(kLogClient)) {
      IOLog("%s%s type=%u\n", kLogPrefix, kLogClientRefused,
            static_cast<unsigned>(type));
    }
    return kIOReturnUnsupported;
  }
  KimitkAudioNullSinkUserClient *client = new KimitkAudioNullSinkUserClient;
  if (client == nullptr) {
    native_qcom_audio_stats.client_open_refused++;
    return kIOReturnNoMemory;
  }
  if (!client->initWithTask(owningTask, securityID, type) ||
      !client->attach(this)) {
    client->release();
    native_qcom_audio_stats.client_open_refused++;
    return kIOReturnError;
  }
  if (!client->start(this)) {
    client->detach(this);
    client->release();
    native_qcom_audio_stats.client_open_refused++;
    return kIOReturnError;
  }
  *handler = client;
  native_qcom_audio_stats.client_open++;
  noteClientOpen();
  return kIOReturnSuccess;
}

/* User-client memory router. Status and stream go through the v3 core
 * (qcomAudioNullSinkMapMemory) and then through the descriptor made once in
 * start(); exchange and control blocks have no backing buffer in v3 and
 * are refused. No allocation here. */
IOReturn KimitkAudioNullSinkDevice::mapClientMemory(UInt32 type,
                                                    IOOptionBits *options,
                                                    IOMemoryDescriptor **memory) {
  using namespace qcom_audio_nullsink;
  using namespace qcom_audio_nullsink_driver;
  if (memory == nullptr) {
    native_qcom_audio_stats.memory_refused++;
    return kIOReturnBadArgument;
  }
  *memory = nullptr;
  if (_lock == nullptr) {
    native_qcom_audio_stats.memory_refused++;
    return kIOReturnNotReady;
  }
  IOLockLock(_lock);
  if (!startedLocked()) {
    IOLockUnlock(_lock);
    native_qcom_audio_stats.memory_refused++;
    if (budgetAllow(kLogMemory)) {
      IOLog("%s%s type=0x%x\n", kLogPrefix, kLogMapRefused,
            static_cast<unsigned>(type));
    }
    return kIOReturnNotReady;
  }
  MapTypeDecoded dec;
  const Status decSt = mapTypeDecode(type, &dec);
  if (decSt != kOk) {
    IOLockUnlock(_lock);
    native_qcom_audio_stats.memory_refused++;
    if (budgetAllow(kLogMemory)) {
      IOLog("%s%s type=0x%x\n", kLogPrefix, kLogMapRefused,
            static_cast<unsigned>(type));
    }
    return statusToReturn(decSt);
  }
  const uint8_t *base = nullptr;
  uint32_t bytes = 0u;
  const Status st = qcomAudioNullSinkMapMemory(_device, type, &base, &bytes);
  if (st != kOk) {
    IOLockUnlock(_lock);
    native_qcom_audio_stats.memory_refused++;
    if (budgetAllow(kLogMemory)) {
      IOLog("%s%s type=0x%x kind=%u id=%u\n", kLogPrefix, kLogMapRefused,
            static_cast<unsigned>(type), static_cast<unsigned>(dec.kind),
            static_cast<unsigned>(dec.id));
    }
    return statusToReturn(st);
  }
  if (dec.kind == kMapKindStatus) {
    if (bytes != kStatusV2Bytes || _statusMem == nullptr) {
      IOLockUnlock(_lock);
      native_qcom_audio_stats.memory_refused++;
      return kIOReturnNoMemory;
    }
    IOMemoryDescriptor *desc = copyStatusMemoryLocked();
    IOLockUnlock(_lock);
    if (desc == nullptr) {
      native_qcom_audio_stats.memory_refused++;
      return kIOReturnNoMemory;
    }
    if (options != nullptr) {
      *options = 0;
    }
    *memory = desc;
    native_qcom_audio_stats.memory_maps[0]++;
    if (budgetAllow(kLogHandshake)) {
      IOLog("%sclientMemoryForType status ok type=0x%x bytes=%u map0=%u\n",
            kLogPrefix, static_cast<unsigned>(type),
            static_cast<unsigned>(bytes),
            static_cast<unsigned>(native_qcom_audio_stats.memory_maps[0]));
    }
    return kIOReturnSuccess;
  }
  if (dec.kind == kMapKindStream) {
    IOMemoryDescriptor *desc = nullptr;
    if (dec.id == _device->config.output_stream_id) {
      if (bytes != kRingBytes || base != _ring || _ringMem == nullptr) {
        IOLockUnlock(_lock);
        native_qcom_audio_stats.memory_refused++;
        return kIOReturnNoMemory;
      }
      _ringMem->retain();
      desc = _ringMem;
    } else if (dec.id == _device->config.input_stream_id) {
      if (bytes != kInputRingBytes || base != _inputRing ||
          _inputRingMem == nullptr) {
        IOLockUnlock(_lock);
        native_qcom_audio_stats.memory_refused++;
        return kIOReturnNoMemory;
      }
      _inputRingMem->retain();
      desc = _inputRingMem;
    } else {
      IOLockUnlock(_lock);
      native_qcom_audio_stats.memory_refused++;
      return kIOReturnNotFound;
    }
    /* Mapping options come from the stream dictionary key
     * "buffer mapping options" (contract 3: default 1). */
    const uint32_t mapOptions = _device->config.buffer_mapping_options;
    IOLockUnlock(_lock);
    if (options != nullptr) {
      *options = static_cast<IOOptionBits>(mapOptions);
    }
    *memory = desc;
    native_qcom_audio_stats.memory_maps[1]++;
    if (budgetAllow(kLogMemory)) {
      IOLog("%s%s type=0x%x options=%u\n", kLogPrefix, kLogMapStream,
            static_cast<unsigned>(type), static_cast<unsigned>(mapOptions));
    }
    return kIOReturnSuccess;
  }
  /* v3 deviceMapMemory refuses exchange and control blocks with kErrMapType
   * (base == nullptr), so this point is not reachable; fail closed. */
  IOLockUnlock(_lock);
  native_qcom_audio_stats.memory_refused++;
  return kIOReturnUnsupported;
}

IOMemoryDescriptor *KimitkAudioNullSinkDevice::copyStatusMemoryLocked() {
  if (_statusMem == nullptr) {
    return nullptr;
  }
  _statusMem->retain();
  return _statusMem;
}

#undef super
#pragma pop_macro("super")

#pragma push_macro("super")
#undef super
#define super IOAudio2DeviceUserClient
OSDefineMetaClassAndStructors(KimitkAudioNullSinkUserClient,
                              IOAudio2DeviceUserClient)

bool KimitkAudioNullSinkUserClient::initWithTask(task_t owningTask,
                                                 void *securityID,
                                                 UInt32 type) {
  _owner = nullptr;
  _closed = false;
  return super::initWithTask(owningTask, securityID, type);
}

bool KimitkAudioNullSinkUserClient::start(IOService *provider) {
  _owner = OSDynamicCast(KimitkAudioNullSinkDevice, provider);
  if (_owner == nullptr) {
    return false;
  }
  _owner->retain();
  if (!super::start(provider)) {
    _owner->release();
    _owner = nullptr;
    return false;
  }
  return true;
}

void KimitkAudioNullSinkUserClient::releaseOwner() {
  if (_owner != nullptr) {
    _owner->release();
    _owner = nullptr;
  }
}

void KimitkAudioNullSinkUserClient::stop(IOService *provider) {
  super::stop(provider);
}

void KimitkAudioNullSinkUserClient::free() {
  releaseOwner();
  super::free();
}

IOReturn KimitkAudioNullSinkUserClient::clientClose() {
  if (_owner != nullptr && !_closed) {
    _closed = true;
    _owner->noteClientClosed();
    native_qcom_audio_stats.client_close++;
  }
  releaseOwner();
  terminate();
  return kIOReturnSuccess;
}

IOReturn KimitkAudioNullSinkUserClient::registerNotificationPort(
    mach_port_t port, UInt32 type, io_user_reference_t refCon) {
  using namespace qcom_audio_nullsink_driver;
  (void)port;
  (void)refCon;
  native_qcom_audio_stats.notify_ports++;
  if (budgetAllow(kLogClient)) {
    IOLog("%s%s type=%u\n", kLogPrefix, kLogNotePort,
          static_cast<unsigned>(type));
  }
  /* The port is not armed and no 4CC notification is ever sent. */
  return kIOReturnSuccess;
}

#if __LP64__
IOReturn KimitkAudioNullSinkUserClient::registerNotificationPort(
    mach_port_t port, UInt32 type, UInt32 refCon) {
  return registerNotificationPort(port, type, io_user_reference_t(refCon));
}
#endif

IOReturn KimitkAudioNullSinkUserClient::clientMemoryForType(
    UInt32 type, IOOptionBits *options, IOMemoryDescriptor **memory) {
  if (_owner == nullptr) {
    return kIOReturnNotAttached;
  }
  return _owner->mapClientMemory(type, options, memory);
}

/* externalMethod: zero allocation. Scalars are copied into stack arrays,
 * the 40-byte ASBD is decoded field by field (no reinterpret_cast of user
 * bytes), the v3 core does the shape check and the dispatch. */
IOReturn KimitkAudioNullSinkUserClient::externalMethod(
    uint32_t selector, IOExternalMethodArguments *args,
    IOExternalMethodDispatch *dispatch, OSObject *target, void *reference) {
  using namespace qcom_audio_nullsink;
  using namespace qcom_audio_nullsink_driver;
  (void)dispatch;
  (void)target;
  (void)reference;

  if (_owner == nullptr) {
    return kIOReturnNotAttached;
  }
  if (args == nullptr) {
    return kIOReturnBadArgument;
  }
  native_qcom_audio_stats.external_calls++;

  /* The v3 shapes are scalars plus one small inline struct. Descriptor
   * backed or oversized arguments are refused, never copied. */
  if (args->structureInputDescriptor != nullptr ||
      args->structureOutputDescriptor != nullptr) {
    native_qcom_audio_stats.selector_failed++;
    if (budgetAllow(kLogSelectorFail)) {
      IOLog("%sselector %u refused: descriptor backed argument\n", kLogPrefix,
            static_cast<unsigned>(selector));
    }
    return kIOReturnUnsupported;
  }
  if (args->scalarInputCount > kScalarMax ||
      args->scalarOutputCount > kScalarMax) {
    native_qcom_audio_stats.selector_failed++;
    if (budgetAllow(kLogSelectorFail)) {
      IOLog("%sselector %u refused: scalar count in=%u out=%u\n", kLogPrefix,
            static_cast<unsigned>(selector),
            static_cast<unsigned>(args->scalarInputCount),
            static_cast<unsigned>(args->scalarOutputCount));
    }
    return kIOReturnBadArgument;
  }
  if ((args->scalarInputCount > 0u && args->scalarInput == nullptr) ||
      (args->scalarOutputCount > 0u && args->scalarOutput == nullptr)) {
    native_qcom_audio_stats.selector_failed++;
    return kIOReturnBadArgument;
  }
  if (static_cast<uint64_t>(args->structureInputSize) > 0xffffffffull ||
      static_cast<uint64_t>(args->structureOutputSize) > 0xffffffffull) {
    native_qcom_audio_stats.selector_failed++;
    return kIOReturnBadArgument;
  }

  uint32_t scalars[kScalarMax] = {0u, 0u, 0u, 0u};
  for (uint32_t i = 0u; i < args->scalarInputCount; ++i) {
    scalars[i] = static_cast<uint32_t>(args->scalarInput[i]);
  }
  const uint32_t scalarIn = args->scalarInputCount;
  const uint32_t structIn = static_cast<uint32_t>(args->structureInputSize);
  const uint32_t scalarOut = args->scalarOutputCount;
  /* The v3 selector table has exactly one struct output: selector 4,
   * exactly 8 bytes (variable shape: scalar output at least 0). Every
   * other shape is a shape mismatch. A structure output buffer that is
   * requested (size non-zero) but null is malformed: the size is passed
   * through so the core refuses the shape and nothing is written through
   * the null buffer. Any other selector asking for a struct output passes
   * its real size through so the core refuses the shape. */
  uint32_t structOut = 0u;
  if (args->structureOutputSize != 0u) {
    if (args->structureOutput != nullptr &&
        selector == kSelectorMapEngineStatus && args->structureOutputSize >= 8u) {
      structOut = 8u;
    } else {
      structOut = static_cast<uint32_t>(args->structureOutputSize);
    }
  }

  /* Selector 5: the 40-byte ASBD, decoded field by field in the
   * QcomAudioNullSinkV3 Asbd order. The wire field offsets are unverified
   * (CI item); this is the v3 struct layout. */
  Asbd asbd;
  const Asbd *asbdPtr = nullptr;
  if (selector == kSelectorSetStreamCurrentFormat && structIn == 40u) {
    if (args->structureInput == nullptr) {
      native_qcom_audio_stats.selector_failed++;
      return kIOReturnBadArgument;
    }
    const uint8_t *p = static_cast<const uint8_t *>(args->structureInput);
    asbd.format_id = loadLe32(p + 0u);
    asbd.format_flags = loadLe32(p + 4u);
    asbd.bytes_per_packet = loadLe32(p + 8u);
    asbd.frames_per_packet = loadLe32(p + 12u);
    asbd.bytes_per_frame = loadLe32(p + 16u);
    asbd.channels_per_frame = loadLe32(p + 20u);
    asbd.bits_per_channel = loadLe32(p + 24u);
    asbd.sample_rate.bits = loadLe64(p + 32u);
    asbdPtr = &asbd;
  }

  uint32_t scalarOutValues[kScalarMax] = {0u, 0u, 0u, 0u};
  uint32_t result = 0u;
  _owner->lockState();
  Device *dev = _owner->device();
  const Status st =
      (dev == nullptr)
          ? kErrNull
          : qcomAudioNullSinkDispatch(dev, selector, scalarIn, structIn,
                                      scalars, scalarOut, structOut,
                                      scalarOutValues, asbdPtr, &result);
  _owner->unlockState();

  if (st == kOk) {
    native_qcom_audio_stats.selector_ok++;
    for (uint32_t i = 0u; i < scalarOut; ++i) {
      args->scalarOutput[i] = scalarOutValues[i];
    }
    if (selector == kSelectorMapEngineStatus && structOut == 8u &&
        args->structureOutput != nullptr) {
      storeLe64(static_cast<uint8_t *>(args->structureOutput),
                static_cast<uint64_t>(scalarOutValues[0]));
      args->structureOutputSize = 8u;
    }
    if (selectorCoreUnverified(selector) && budgetAllow(kLogSelectorNote)) {
      IOLog("%sselector %u ok, semantics UNVERIFIED (0 1 pass to "
            "deviceStart deviceEnd, 9 11 refused, see the start log)\n",
            kLogPrefix, static_cast<unsigned>(selector));
    }
    if (budgetAllow(kLogHandshake)) {
      IOLog("%shandshake sel=%u in=%u/%u out=%u/%u rc=0 ext=%u ok=%u fail=%u "
            "unk=%u\n",
            kLogPrefix, static_cast<unsigned>(selector),
            static_cast<unsigned>(scalarIn), static_cast<unsigned>(structIn),
            static_cast<unsigned>(scalarOut), static_cast<unsigned>(structOut),
            static_cast<unsigned>(native_qcom_audio_stats.external_calls),
            static_cast<unsigned>(native_qcom_audio_stats.selector_ok),
            static_cast<unsigned>(native_qcom_audio_stats.selector_failed),
            static_cast<unsigned>(native_qcom_audio_stats.selector_unknown));
    }
    return kIOReturnSuccess;
  }

  if (selectorUnverified(selector) && st == kErrSelector) {
    native_qcom_audio_stats.selector_unknown++;
    if (budgetAllow(kLogSelectorNote)) {
      IOLog("%sselector %u refused with kErrSelector: UNVERIFIED, no handler "
            "on 16G102\n", kLogPrefix, static_cast<unsigned>(selector));
    }
    return kIOReturnUnsupported;
  }
  if (selectorUnverified(selector) && st == kErrArgLength) {
    /* e.g. selector 12 in its two-scalar form (evidence line 102). */
    native_qcom_audio_stats.selector_unknown++;
    if (budgetAllow(kLogSelectorNote)) {
      IOLog("%sselector %u shape mismatch, UNVERIFIED selector\n", kLogPrefix,
            static_cast<unsigned>(selector));
    }
    return kIOReturnBadArgument;
  }
  if (selector == kSelectorMapEngineStatus && st == kErrArgLength) {
    /* Shape mismatch of selector 4: a struct output of a size other than
     * 8 bytes (including a requested but null 8-byte buffer), or a scalar
     * output count below the table minimum. The scalar output count is
     * passed through unchanged; the core table decides. */
    native_qcom_audio_stats.selector_failed++;
    return kIOReturnBadArgument;
  }
  if (st == kErrSelector) {
    native_qcom_audio_stats.selector_failed++;
    if (budgetAllow(kLogSelectorFail)) {
      IOLog("%sselector %u unknown: out of 0..12\n", kLogPrefix,
            static_cast<unsigned>(selector));
    }
    return kIOReturnUnsupported;
  }
  native_qcom_audio_stats.selector_failed++;
  const IOReturn rc = statusToReturn(st);
  if (budgetAllow(kLogSelectorFail)) {
    IOLog("%sselector %u core status %u result %u\n", kLogPrefix,
          static_cast<unsigned>(selector), static_cast<unsigned>(st),
          static_cast<unsigned>(result));
  }
  if (budgetAllow(kLogHandshake)) {
    IOLog("%shandshake sel=%u in=%u/%u out=%u/%u st=%u rc=0x%x ext=%u ok=%u "
          "fail=%u unk=%u\n",
          kLogPrefix, static_cast<unsigned>(selector),
          static_cast<unsigned>(scalarIn), static_cast<unsigned>(structIn),
          static_cast<unsigned>(scalarOut), static_cast<unsigned>(structOut),
          static_cast<unsigned>(st), static_cast<unsigned>(rc),
          static_cast<unsigned>(native_qcom_audio_stats.external_calls),
          static_cast<unsigned>(native_qcom_audio_stats.selector_ok),
          static_cast<unsigned>(native_qcom_audio_stats.selector_failed),
          static_cast<unsigned>(native_qcom_audio_stats.selector_unknown));
  }
  return rc;
}

#undef super
#pragma pop_macro("super")
