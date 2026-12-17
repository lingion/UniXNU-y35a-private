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
#include <pexpert/pexpert.h>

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
uint32_t gRejLog = 0;
uint32_t gSwapLog = 0;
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
  if (!IOService::start(provider)) {
    IOLog("Y35A-DISP: start failed reason=super\n");
    return false;
  }
  if (!validateGeometry(kSplashBase, kWidth, kHeight, kStride, kDepth)) {
    IOLog("Y35A-DISP: start failed reason=geometry\n");
    return false;
  }
  gate = IOLockAlloc();
  if (!gate) {
    IOLog("Y35A-DISP: start failed reason=gate-alloc\n");
    return false;
  }
  defaultSurfInitLock = IOLockAlloc();
  if (!defaultSurfInitLock) {
    IOLockFree(gate); gate = nullptr;
    IOLog("Y35A-DISP: start failed reason=defsurf-lock-alloc\n");
    return false;
  }
  IODeviceMemory *mem = IODeviceMemory::withRange(kSplashBase, kSize);
  if (!mem) {
    IOLog("Y35A-DISP: start failed reason=devmem\n");
    return false;
  }
  fbMap = mem->map(kIOMapWriteCombineCache);
  mem->release();
  if (!fbMap || fbMap->getLength() < kSize) {
    IOLog("Y35A-DISP: start failed reason=map len=%llu\n",
          fbMap ? static_cast<unsigned long long>(fbMap->getLength()) : 0ull);
    return false;
  }
  fb.px = reinterpret_cast<uint8_t *>(fbMap->getVirtualAddress());
  fb.bytes = kSize;
  fb.w = kWidth;
  fb.h = kHeight;
  fb.stride = kStride;
  uint32_t bgr = 0; (void)PE_parse_boot_argn("y35a_fb_bgr", &bgr, sizeof(bgr)); fb.order = bgr ? Order::BGR : Order::RGB; setProperty("native-display-order", bgr ? "BGR" : "RGB");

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
  IOLog("Y35A-DISP: start ok fb=0x%llx %ux%u stride=%u order=%s\n",
        static_cast<unsigned long long>(kSplashBase), kWidth, kHeight, kStride,
        bgr ? "BGR" : "RGB");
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
  if (defaultSurfInitLock) { IOLockFree(defaultSurfInitLock); defaultSurfInitLock = nullptr; }
  IOService::free();
}

IOReturn NativeDisplay::newUserClient(task_t owningTask, void *securityID,
                                      UInt32 type, IOUserClient **handler) {
  if (!handler || !gate) return kIOReturnBadArgument;
  IOLockLock(gate);
  const bool busy = clientOpen;
  if (!busy) clientOpen = true;
  IOLockUnlock(gate);
  if (busy) {
    IOLog("Y35A-DISP: newUserClient type=%u busy=1 rc=0x%x\n", uint32_t(type),
          uint32_t(kIOReturnExclusiveAccess));
    return kIOReturnExclusiveAccess;
  }
  IOMobileFramebufferUserClient *uc = new IOMobileFramebufferUserClient;
  if (!uc || !uc->initWithTask(owningTask, securityID, type) || !uc->attach(this) ||
      !uc->start(this)) {
    if (uc) { uc->detach(this); uc->release(); }
    clientGone();
    IOLog("Y35A-DISP: newUserClient type=%u busy=0 rc=0x%x\n", uint32_t(type),
          uint32_t(kIOReturnNoMemory));
    return kIOReturnNoMemory;
  }
  *handler = uc;
  IOLog("Y35A-DISP: newUserClient type=%u busy=0 rc=0\n", uint32_t(type));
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
  const bool isDefSurf = call.sel == displaycore::kSelGetLayerDefaultSurface;
  // Lazy kernel-owned default surface. Created under defaultSurfInitLock
  // only, NEVER under gate (IOSurface takes its own gate; lock order is
  // display gate -> IOSurface gate for SwapEnd resolution).
  if (isDefSurf && defaultSurfaceId == 0 && defaultSurfInitLock) {
    IOLockLock(defaultSurfInitLock);
    if (defaultSurfaceId == 0 && &qcom_iosurface_create_kernel != nullptr) {
      uint32_t id = 0;
      if (qcom_iosurface_create_kernel(720, 1280, 'BGRA', &id) == 0 && id != 0)
        defaultSurfaceId = id;
    }
    IOLockUnlock(defaultSurfInitLock);
  }
  IOLockLock(gate);
  session.defaultSurface = defaultSurfaceId;
  native_display_last_selector = call.sel;
  const uint32_t before = session.swaps;
  const uint32_t rejBefore = session.rejected;
  const uint32_t rc = displaycore::dispatch(session, &fb, call);
  if (session.swaps != before && !native_display_tmark_e6) native_display_tmark_e6 = 1;
  native_display_swaps = session.swaps;
  native_display_rejects = session.rejected;
  native_display_dropped_layers = session.dropped;
  // copy log fields under gate; IOLog only after unlock
  const uint32_t swaps = session.swaps, dropped = session.dropped;
  const uint32_t layers = session.lastSwapLayers;
  const uint32_t id0 = session.lastSwapIds[0], id1 = session.lastSwapIds[1],
                 id2 = session.lastSwapIds[2];
  const uint32_t defId = session.defaultSurface;
  const bool isSwapEnd = call.sel == displaycore::kSelSwapEnd;
  const uint32_t swapN = isSwapEnd ? gSwapLog++ : 0;
  const bool rejected = rc != displaycore::Ok || session.rejected != rejBefore;
  const uint32_t rejN = rejected ? gRejLog++ : 0;
  const uint64_t in0 = call.nIn > 0 && call.in ? call.in[0] : 0;
  const uint64_t in1 = call.nIn > 1 && call.in ? call.in[1] : 0;
  IOLockUnlock(gate);
  if (isDefSurf)
    IOLog("Y35A-DISP: GetLayerDefaultSurface in0=%llu in1=%llu id=%u\n",
          static_cast<unsigned long long>(in0), static_cast<unsigned long long>(in1), defId);
  if (isSwapEnd && (swapN < 5 || swapN % 30 == 0))
    IOLog("Y35A-DISP: SwapEnd swaps=%u layers=%u ids=%u,%u,%u rc=%u dropped=%u\n", swaps,
          layers, id0, id1, id2, rc, dropped);
  if (rejected && (rejN < 16 || (rejN & 0xff) == 0))
    IOLog("Y35A-DISP: reject sel=%u rc=%u n=%u\n", call.sel, rc, rejN);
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

IOReturn IOMobileFramebufferUserClient::registerNotificationPort(mach_port_t port, UInt32 type,
                                                                UInt32 refCon) {
  (void)port;
  (void)refCon;
  IOLog("Y35A-DISP: regNotifPort type=%u\n", uint32_t(type));
  return kIOReturnUnsupported;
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
