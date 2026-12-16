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

 private:
  IOMemoryMap *fbMap = nullptr;
  IOLock *gate = nullptr;
  displaycore::Session session;
  displaycore::Fb fb = {};
  bool clientOpen = false;
};

class IOMobileFramebufferUserClient : public IOUserClient {
  OSDeclareDefaultStructors(IOMobileFramebufferUserClient)

 public:
  bool start(IOService *provider) override;
  IOReturn clientClose() override;
  IOReturn externalMethod(uint32_t selector, IOExternalMethodArguments *args,
                          IOExternalMethodDispatch *dispatch, OSObject *target,
                          void *reference) override;

 private:
  NativeDisplay *owner = nullptr;
};

#endif  // QCOMDISPLAY_NATIVEDISPLAY_H
