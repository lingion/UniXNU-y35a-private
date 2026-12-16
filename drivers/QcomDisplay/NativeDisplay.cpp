// SPDX-License-Identifier: BSD-2-Clause-Patent
// NativeDisplay — see NativeDisplay.h. Kernel shell; every decision on the
// user-client path is DisplayCore.h::dispatch (locked by display_host).
//
// Diagnostics: worker TMARK slots 0xE5/0xE6 are mirrored as exported
// checkpoints (native_display_tmark_e5 = splash mapped + service
// registered, native_display_tmark_e6 = first accepted SwapEnd). Wiring
// them into Y35A_TMARK is left to the integrator (slot check [D marker-slots]).
#include <IOKit/IODeviceMemory.h>
#include <IOKit/IOLib.h>
#include <IOKit/IOMemoryDescriptor.h>

#include "NativeDisplay.h"

extern "C" {
volatile uint32_t native_display_started = 0;
volatile uint32_t native_display_tmark_e5 = 0;
volatile uint32_t native_display_tmark_e6 = 0;
volatile uint32_t native_display_swaps = 0;
volatile uint32_t native_display_rejects = 0;
volatile uint32_t native_display_last_selector = 0;
volatile uint32_t native_display_dropped_layers = 0;
}

namespace {
// Published once start() has a gate; cleared in stop() before teardown.
NativeDisplay *volatile gNativeDisplay = nullptr;
}  // namespace

namespace {
IOReturn toIOReturn(uint32_t e) {
  switch (e) {
    case displaycore::Ok: return kIOReturnSuccess;
    case displaycore::ErrBounds: return kIOReturnNoSpace;
    case displaycore::ErrState: return kIOReturnNotReady;
    case displaycore::ErrSelector: return kIOReturnUnsupported;
    default: return kIOReturnBadArgument;
  }
}
}  // namespace

OSDefineMetaClassAndStructors(IOMobileFramebuffer, IOService)
OSDefineMetaClassAndStructors(NativeDisplay, IOMobileFramebuffer)
OSDefineMetaClassAndStructors(IOMobileFramebufferUserClient, IOUserClient)

bool NativeDisplay::start(IOService *provider) {
  using namespace displaycore;
  if (!IOService::start(provider)) return false;
  if (!validateGeometry(kSplashBase, kWidth, kHeight, kStride, kDepth))
    return false;
  gate = IOLockAlloc();
  if (!gate) return false;
  IODeviceMemory *mem = IODeviceMemory::withRange(kSplashBase, kSize);
  if (!mem) return false;
  fbMap = mem->map(kIOMapWriteCombineCache);
  mem->release();
  if (!fbMap || fbMap->getLength() < kSize) return false;
  fb.px = reinterpret_cast<uint8_t *>(fbMap->getVirtualAddress());
  fb.bytes = kSize;
  fb.w = kWidth;
  fb.h = kHeight;
  fb.stride = kStride;
  fb.order = Order::RGB;  // r8g8b8 byte order: unverified on panel (REPORT)

  setProperty("built-in", true);
  setProperty("external", false);
  setProperty("CanvasWidth", static_cast<unsigned long long>(kWidth), 32);
  setProperty("CanvasHeight", static_cast<unsigned long long>(kHeight), 32);
  setProperty("DisplayPipePlaneBase", static_cast<unsigned long long>(kSplashBase), 64);
  setProperty("DisplayPipePlaneBaseAlignment", 4096ull, 32);
  setProperty("DisplayPipeStrideRequirements", static_cast<unsigned long long>(kStride), 32);
  setProperty("IOMFBMaxSrcPixels", static_cast<unsigned long long>(kWidth) * kHeight, 32);
  setProperty("MaxSrcRectWidth", static_cast<unsigned long long>(kWidth), 32);
  setProperty("MaxSrcRectTotal", static_cast<unsigned long long>(kWidth) * kHeight, 32);
  setProperty("native-display-format", static_cast<unsigned long long>(kFormat), 32);

  gNativeDisplay = this;
  registerService();
  native_display_tmark_e5 = 1;
  native_display_started = 1;
  return true;
}

void NativeDisplay::stop(IOService *provider) {
  if (gNativeDisplay == this) gNativeDisplay = nullptr;
  setSurfaceResolver(nullptr, nullptr);
  IOService::stop(provider);
}

IOReturn NativeDisplay::setSurfaceResolver(displaycore::SurfaceResolverFn fn,
                                           void *ctx) {
  if (!gate) return kIOReturnNotReady;
  IOLockLock(gate);
  session.resolver.fn = fn;
  session.resolver.ctx = fn ? ctx : nullptr;
  IOLockUnlock(gate);
  return kIOReturnSuccess;
}

extern "C" IOReturn native_display_set_surface_resolver(
    displaycore::SurfaceResolverFn fn, void *ctx) {
  NativeDisplay *d = gNativeDisplay;
  return d ? d->setSurfaceResolver(fn, ctx) : kIOReturnNotReady;
}

void NativeDisplay::free() {
  if (fbMap) { fbMap->release(); fbMap = nullptr; }
  fb.px = nullptr;
  if (gate) { IOLockFree(gate); gate = nullptr; }
  IOService::free();
}

IOReturn NativeDisplay::newUserClient(task_t owningTask, void *securityID,
                                      UInt32 type, IOUserClient **handler) {
  if (!handler || !gate) return kIOReturnBadArgument;
  IOLockLock(gate);
  const bool busy = clientOpen;
  if (!busy) clientOpen = true;
  IOLockUnlock(gate);
  if (busy) return kIOReturnExclusiveAccess;
  IOMobileFramebufferUserClient *uc = new IOMobileFramebufferUserClient;
  if (!uc || !uc->initWithTask(owningTask, securityID, type) || !uc->attach(this) ||
      !uc->start(this)) {
    if (uc) { uc->detach(this); uc->release(); }
    clientGone();
    return kIOReturnNoMemory;
  }
  *handler = uc;
  return kIOReturnSuccess;
}

void NativeDisplay::clientGone() {
  if (!gate) return;
  IOLockLock(gate);
  session.swapCancel();
  clientOpen = false;
  IOLockUnlock(gate);
}

IOReturn NativeDisplay::dispatchCall(const displaycore::Call &call) {
  if (!gate || !fb.px) return kIOReturnNotReady;
  IOLockLock(gate);
  native_display_last_selector = call.sel;
  const uint32_t before = session.swaps;
  const uint32_t rc = displaycore::dispatch(session, &fb, call);
  if (session.swaps != before && !native_display_tmark_e6) native_display_tmark_e6 = 1;
  native_display_swaps = session.swaps;
  native_display_rejects = session.rejected;
  native_display_dropped_layers = session.dropped;
  IOLockUnlock(gate);
  return toIOReturn(rc);
}

bool IOMobileFramebufferUserClient::start(IOService *provider) {
  owner = OSDynamicCast(NativeDisplay, provider);
  if (!owner) return false;
  return IOUserClient::start(provider);
}

IOReturn IOMobileFramebufferUserClient::clientClose() {
  if (owner) { owner->clientGone(); owner = nullptr; }
  terminate();
  return kIOReturnSuccess;
}

IOReturn IOMobileFramebufferUserClient::externalMethod(
    uint32_t selector, IOExternalMethodArguments *args,
    IOExternalMethodDispatch *, OSObject *, void *) {
  if (!owner) return kIOReturnNotAttached;
  if (!args) return kIOReturnBadArgument;
  // 0x278 < 4 KiB, so the framework passes SwapEnd inline (IOKit has
  // already copied it into kernel memory; parseSwapEnd reads each field
  // once). An out-of-line descriptor is outside the extracted ABI: refuse.
  if (args->structureInputDescriptor || args->structureOutputDescriptor)
    return kIOReturnUnsupported;
  displaycore::Call call;
  call.sel = selector;
  call.in = args->scalarInput;
  call.nIn = args->scalarInputCount;
  call.out = args->scalarOutput;
  call.nOut = &args->scalarOutputCount;
  call.st = args->structureInput;
  call.stBytes = args->structureInputSize;
  return owner->dispatchCall(call);
}
