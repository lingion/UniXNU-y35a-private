// SPDX-License-Identifier: BSD-2-Clause-Patent
// NativeKeyStore — see NativeKeyStore.h. Kernel shell only; every decision on
// the user-client path is KeyStoreCore.h::dispatch (locked by keystore_host).
//
// Diagnostics: TMARK slot 0xEE is mirrored as an exported checkpoint
// (native_keystore_tmark_ee = AppleKeyStore registered on IOResources).
// Wiring it into Y35A_TMARK is left to the integrator.
#include <IOKit/IOLib.h>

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
}  // namespace

OSDefineMetaClassAndStructors(AppleKeyStore, IOService)
OSDefineMetaClassAndStructors(AppleKeyStoreUserClient, IOUserClient)

bool AppleKeyStore::start(IOService *provider) {
  if (!IOService::start(provider)) return false;
  gate = IOLockAlloc();
  if (!gate) return false;
  setProperty("native-keystore-phase", 1ull, 32);
  registerService();
  native_keystore_tmark_ee = 1;
  native_keystore_started = 1;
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
  if (!handler || !gate) return kIOReturnBadArgument;
  if (type != 0) return kIOReturnUnsupported;
  AppleKeyStoreUserClient *uc = new AppleKeyStoreUserClient;
  if (!uc || !uc->initWithTask(owningTask, securityID, type) || !uc->attach(this) ||
      !uc->start(this)) {
    if (uc) { uc->detach(this); uc->release(); }
    return kIOReturnNoMemory;
  }
  OSIncrementAtomic(reinterpret_cast<volatile SInt32 *>(&native_keystore_clients));
  *handler = uc;
  return kIOReturnSuccess;
}

IOReturn AppleKeyStore::dispatchCall(const keystorecore::Call &call) {
  if (!gate) return kIOReturnNotReady;
  IOLockLock(gate);
  native_keystore_last_selector = call.sel;
  const uint32_t rc = keystorecore::dispatch(stats, call);
  native_keystore_calls = stats.calls;
  native_keystore_rejects = stats.rejected;
  IOLockUnlock(gate);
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
