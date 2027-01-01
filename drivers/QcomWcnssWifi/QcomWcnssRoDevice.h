// SPDX-License-Identifier: BSD-2-Clause-Patent
#ifndef QCOM_WCNSS_RO_DEVICE_H
#define QCOM_WCNSS_RO_DEVICE_H

#include <IOKit/IOService.h>
#include <IOKit/IOUserClient.h>
#include <IOKit/IOLocks.h>
#include "QcomWcnssRoCore.h"

// Exact XNU IOService ABI. No networking-family superclass or replacement.
class QcomWcnssRoDevice : public IOService {
  OSDeclareDefaultStructors(QcomWcnssRoDevice)
public:
  bool init(OSDictionary *dictionary = nullptr) override;
  void free() override;
  bool start(IOService *provider) override;
  void stop(IOService *provider) override;
  IOReturn newUserClient(task_t owningTask, void *securityID, UInt32 type,
                         OSDictionary *properties, IOUserClient **handler) override;
  IOReturn newUserClient(task_t owningTask, void *securityID, UInt32 type,
                         IOUserClient **handler) override;
  // Platform caller must serialize configuration with start/stop. The spans
  // must refer to immutable kernel RAM valid until start() returns.
  IOReturn configureReadOnly(const qcom_wcnss_ro::Inputs *inputs);
  IOReturn configureStage3(const qcom_wcnss_ro::Stage3Request *request);
  bool copySummary(qcom_wcnss_ro::Summary *out);
  bool running();
private:
  bool publishProperties();
  void releaseResources();
  IOLock *_lock;
  qcom_wcnss_ro::Inputs _inputs;
  qcom_wcnss_ro::Summary _summary;
  qcom_wcnss_ro::Stage3Request _stage3Request;
  qcom_wcnss_ro::Stage3Context _stage3;
  bool _started;
};

class QcomWcnssRoUserClient : public IOUserClient {
  OSDeclareDefaultStructors(QcomWcnssRoUserClient)
public:
  bool initWithTask(task_t owningTask, void *securityID, UInt32 type) override;
  bool start(IOService *provider) override;
  void stop(IOService *provider) override;
  void free() override;
  IOReturn clientClose() override;
  IOReturn clientMemoryForType(UInt32 type, IOOptionBits *options,
                               IOMemoryDescriptor **memory) override;
  IOReturn externalMethod(uint32_t selector, IOExternalMethodArguments *args,
                          IOExternalMethodDispatch *dispatch, OSObject *target,
                          void *reference) override;
private:
  QcomWcnssRoDevice *_owner;
};

extern "C" {
struct QcomWcnssRoStats { uint32_t starts; uint32_t registered; uint32_t stops; };
extern QcomWcnssRoStats native_qcom_wcnss_ro_stats;
}
#endif
