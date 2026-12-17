// SPDX-License-Identifier: BSD-2-Clause-Patent
// NativeDisplay — Phase-2 IOMobileFramebuffer shell over the retained lk2nd
// splash (0x83200000, 720x1280 r8g8b8). The class chain carries the name
// IOMobileFramebuffer so the 16G102 framework's
// IOServiceMatching("IOMobileFramebuffer") finds it; the user client
// answers the extracted selectors through DisplayCore.h::dispatch.
// No MDP/DSI register is touched: memory writes only (design doc §3.4).
#ifndef QCOMDISPLAY_NATIVEDISPLAY_H
#define QCOMDISPLAY_NATIVEDISPLAY_H

#include <IOKit/IOLocks.h>
#include <IOKit/IOService.h>
#include <IOKit/IOUserClient.h>

#include "DisplayCore.h"

class IOMemoryMap;

// Kernel-owned default-layer surface from QcomIOSurface (weak: QcomDisplay
// loads and works without it). Never called while holding NativeDisplay::gate.
extern "C" uint32_t qcom_iosurface_create_kernel(uint32_t w, uint32_t h, uint32_t fourcc,
                                                 uint32_t *outId) __attribute__((weak_import));

class IOMobileFramebuffer : public IOService {
  OSDeclareDefaultStructors(IOMobileFramebuffer)
};

class NativeDisplay : public IOMobileFramebuffer {
  OSDeclareDefaultStructors(NativeDisplay)

 public:
  bool start(IOService *provider) override;
  void stop(IOService *provider) override;
  void free() override;
  IOReturn newUserClient(task_t owningTask, void *securityID, UInt32 type,
                         IOUserClient **handler) override;

  IOReturn dispatchCall(const displaycore::Call &call);
  void clientGone();
  // Runtime surface provider hook (QcomIOSurface registers here; no header
  // dependency). fn == nullptr unregisters: every layer is then dropped.
  IOReturn setSurfaceResolver(displaycore::SurfaceResolverFn fn, void *ctx);

 private:
  IOMemoryMap *fbMap = nullptr;
  IOLock *gate = nullptr;
  IOLock *defaultSurfInitLock = nullptr;  // serialises lazy default-surface create
  volatile uint32_t defaultSurfaceId = 0;
  displaycore::Session session;
  displaycore::Fb fb = {};
  bool clientOpen = false;
};

class IOMobileFramebufferUserClient : public IOUserClient {
  OSDeclareDefaultStructors(IOMobileFramebufferUserClient)

 public:
  bool start(IOService *provider) override;
  IOReturn clientClose() override;
  IOReturn registerNotificationPort(mach_port_t port, UInt32 type, UInt32 refCon) override;
  IOReturn externalMethod(uint32_t selector, IOExternalMethodArguments *args,
                          IOExternalMethodDispatch *dispatch, OSObject *target,
                          void *reference) override;

 private:
  NativeDisplay *owner = nullptr;
};

// C-linkage registration entry for a surface provider. A provider declares
// this prototype itself, so neither driver includes the other's headers.
extern "C" IOReturn native_display_set_surface_resolver(
    displaycore::SurfaceResolverFn fn, void *ctx);

#endif  // QCOMDISPLAY_NATIVEDISPLAY_H
