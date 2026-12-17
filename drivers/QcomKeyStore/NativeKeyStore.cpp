// SPDX-License-Identifier: BSD-2-Clause-Patent
// NativeKeyStore — see NativeKeyStore.h. Kernel shell only; every decision on
// the user-client path is KeyStoreCore.h::dispatch (locked by keystore_host).
//
// Diagnostics: TMARK slot 0xEE is mirrored as an exported checkpoint
// (native_keystore_tmark_ee = AppleKeyStore registered on IOResources).
// Wiring it into Y35A_TMARK is left to the integrator.
#include <IOKit/IOLib.h>
#include <sys/proc.h>

#include "NativeKeyStore.h"

extern "C" {
volatile uint32_t native_keystore_started = 0;
volatile uint32_t native_keystore_tmark_ee = 0;
volatile uint32_t native_keystore_clients = 0;
volatile uint32_t native_keystore_calls = 0;
volatile uint32_t native_keystore_rejects = 0;
volatile uint32_t native_keystore_last_selector = 0;
}

namespace {
IOReturn toIOReturn(uint32_t e) {
  switch (e) {
    case keystorecore::Ok: return kIOReturnSuccess;
    case keystorecore::ErrBounds: return kIOReturnNoSpace;
    case keystorecore::ErrState: return kIOReturnNotReady;
    case keystorecore::ErrSelector: return kIOReturnUnsupported;
    default: return kIOReturnBadArgument;
  }
}

// Observability state; both guarded by AppleKeyStore::gate.
uint32_t gOkLoggedMask = 0;
uint32_t gRejectSeen = 0;

uint32_t selectorBit(uint32_t sel) {
  switch (sel) {
    case keystorecore::SelProbe: return 1u << 0;
    case keystorecore::SelGetLockState: return 1u << 1;
    case keystorecore::SelGetDeviceState: return 1u << 2;
    case keystorecore::SelGetExtendedDeviceState: return 1u << 3;
    case keystorecore::SelWrapKey: return 1u << 4;
    case keystorecore::SelUnwrapKey: return 1u << 5;
    case keystorecore::SelGetSystem: return 1u << 6;
    case keystorecore::SelAssertHold: return 1u << 7;
    case keystorecore::SelAssertDrop: return 1u << 8;
    case keystorecore::SelStashLoad: return 1u << 9;
    case keystorecore::SelAssertConsume: return 1u << 10;
    default: return 0;
  }
}
}  // namespace

OSDefineMetaClassAndStructors(AppleKeyStore, IOService)
OSDefineMetaClassAndStructors(AppleKeyStoreUserClient, IOUserClient)

bool AppleKeyStore::start(IOService *provider) {
  if (!IOService::start(provider)) {
    IOLog("Y35A-AKS: start fail super\n");
    return false;
  }
  gate = IOLockAlloc();
  if (!gate) {
    IOLog("Y35A-AKS: start fail lockalloc\n");
    return false;
  }
  setProperty("native-keystore-phase", 1ull, 32);
  registerService();
  native_keystore_tmark_ee = 1;
  native_keystore_started = 1;
  IOLog("Y35A-AKS: start ok\n");
  return true;
}

void AppleKeyStore::free() {
  if (gate) { IOLockFree(gate); gate = nullptr; }
  IOService::free();
}

// Shared by many daemons (backboardd, SpringBoard, lockdownd, securityd...),
// so no exclusivity: the core is stateless apart from counters.
IOReturn AppleKeyStore::newUserClient(task_t owningTask, void *securityID,
                                      UInt32 type, IOUserClient **handler) {
  const int pid = proc_selfpid();
  if (!handler || !gate) {
    IOLog("Y35A-AKS: newUserClient type=%u rc=0x%x pid=%d (badarg)\n",
          static_cast<unsigned>(type), kIOReturnBadArgument, pid);
    return kIOReturnBadArgument;
  }
  if (type != 0) {
    IOLog("Y35A-AKS: newUserClient type=%u rc=0x%x pid=%d (reject)\n",
          static_cast<unsigned>(type), kIOReturnUnsupported, pid);
    return kIOReturnUnsupported;
  }
  AppleKeyStoreUserClient *uc = new AppleKeyStoreUserClient;
  if (!uc || !uc->initWithTask(owningTask, securityID, type) || !uc->attach(this) ||
      !uc->start(this)) {
    if (uc) { uc->detach(this); uc->release(); }
    IOLog("Y35A-AKS: newUserClient type=%u rc=0x%x pid=%d (alloc fail)\n",
          static_cast<unsigned>(type), kIOReturnNoMemory, pid);
    return kIOReturnNoMemory;
  }
  OSIncrementAtomic(reinterpret_cast<volatile SInt32 *>(&native_keystore_clients));
  *handler = uc;
  IOLog("Y35A-AKS: newUserClient type=%u rc=0x%x pid=%d (ok)\n",
        static_cast<unsigned>(type), kIOReturnSuccess, pid);
  return kIOReturnSuccess;
}

IOReturn AppleKeyStore::dispatchCall(const keystorecore::Call &call) {
  if (!gate) return kIOReturnNotReady;
  // Snapshot shape inputs before dispatch (produce() rewrites the in/out sizes).
  const uint32_t sel = call.sel;
  const uint32_t nIn = call.nIn;
  const uint32_t nOut = call.nOut ? *call.nOut : 0;  // capacity, pre-dispatch
  const uint32_t stBytes = call.stBytes;
  const uint32_t soBytes = call.soBytes ? *call.soBytes : 0;
  bool logOk = false;
  bool logRej = false;
  IOLockLock(gate);
  native_keystore_last_selector = sel;
  const uint32_t rc = keystorecore::dispatch(stats, call);
  native_keystore_calls = stats.calls;
  native_keystore_rejects = stats.rejected;
  if (rc == keystorecore::Ok) {
    const uint32_t bit = selectorBit(sel);
    if (bit && !(gOkLoggedMask & bit)) {
      gOkLoggedMask |= bit;
      logOk = true;
    }
  } else {
    const uint32_t n = gRejectSeen++;
    logRej = (n < 32) || ((n % 256) == 0);
  }
  IOLockUnlock(gate);
  if (logOk || logRej) {
    const int pid = proc_selfpid();
    if (logOk)
      IOLog("Y35A-AKS: ok sel=0x%x pid=%d\n", sel, pid);
    else
      IOLog("Y35A-AKS: rej sel=0x%x nIn=%u nOut=%u st=%u so=%u rc=%u pid=%d\n",
            sel, nIn, nOut, stBytes, soBytes, rc, pid);
  }
  return toIOReturn(rc);
}

bool AppleKeyStoreUserClient::start(IOService *provider) {
  owner = OSDynamicCast(AppleKeyStore, provider);
  if (!owner) return false;
  return IOUserClient::start(provider);
}

IOReturn AppleKeyStoreUserClient::clientClose() {
  owner = nullptr;
  terminate();
  return kIOReturnSuccess;
}

IOReturn AppleKeyStoreUserClient::externalMethod(
    uint32_t selector, IOExternalMethodArguments *args,
    IOExternalMethodDispatch *, OSObject *, void *) {
  if (!owner) return kIOReturnNotAttached;
  if (!args) return kIOReturnBadArgument;
  // MobileKeyBag's largest reply buffer is 0x1000, which IOKit passes
  // inline; descriptors are outside the extracted ABI: refuse.
  if (args->structureInputDescriptor || args->structureOutputDescriptor)
    return kIOReturnUnsupported;
  // Inline structure input (SelWrapKey 32 B, SelUnwrapKey 72 B) is handed to
  // the core verbatim; KeyStoreCore::checkShape enforces the exact size and
  // refuses any struct on selectors whose shape expects stIn=0.
  keystorecore::Call call;
  call.sel = selector;
  call.in = args->scalarInput;
  call.nIn = args->scalarInputCount;
  call.out = args->scalarOutput;
  call.nOut = &args->scalarOutputCount;
  call.st = args->structureInput;
  call.stBytes = args->structureInputSize;
  call.so = args->structureOutput;
  call.soBytes = &args->structureOutputSize;
  return owner->dispatchCall(call);
}
