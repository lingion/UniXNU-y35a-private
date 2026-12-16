// SPDX-License-Identifier: BSD-2-Clause-Patent
// AppleKeyStore P1 stand-in (W9-3). Publishes IOService:/IOResources/
// AppleKeyStore so MobileKeyBag's matching wait never hits its 30 s
// timeout, and answers the boot-path lock-state selectors as "unlocked
// since boot, no passcode, no timeout". All decisions live in
// KeyStoreCore.h (host-tested by Test/keystore_host.cpp).
#ifndef QCOM_NATIVE_KEYSTORE_H
#define QCOM_NATIVE_KEYSTORE_H

#include <IOKit/IOLocks.h>
#include <IOKit/IOService.h>
#include <IOKit/IOUserClient.h>

#include "KeyStoreCore.h"

class AppleKeyStore : public IOService {
  OSDeclareDefaultStructors(AppleKeyStore)

 public:
  bool start(IOService *provider) override;
  void free() override;
  IOReturn newUserClient(task_t owningTask, void *securityID, UInt32 type,
                         IOUserClient **handler) override;
  IOReturn dispatchCall(const keystorecore::Call &call);

 private:
  IOLock *gate = nullptr;
  keystorecore::Stats stats = {};
};

class AppleKeyStoreUserClient : public IOUserClient {
  OSDeclareDefaultStructors(AppleKeyStoreUserClient)

 public:
  bool start(IOService *provider) override;
  IOReturn clientClose() override;
  IOReturn externalMethod(uint32_t selector, IOExternalMethodArguments *args,
                          IOExternalMethodDispatch *dispatch, OSObject *target,
                          void *reference) override;

 private:
  AppleKeyStore *owner = nullptr;
};

#endif  // QCOM_NATIVE_KEYSTORE_H
