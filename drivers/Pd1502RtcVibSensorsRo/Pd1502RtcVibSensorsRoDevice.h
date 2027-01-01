// SPDX-License-Identifier: BSD-2-Clause-Patent
// PD1502 (XINGCHI-P) read-only IOService shell for RTC, vibrator, sensors and
// Synaptics virtual keys. Structure mirrors drivers/QcomWcnssWifi/QcomWcnssRoDevice.h:
// exact XNU IOService ABI, no family superclass, no replacement.
//
// No hardware is touched anywhere in this class. There is no MMIO mapping, no
// I2C/SPMI transaction, no RTC access and no write selector. Every reported
// value is a DTB10 declaration with hardware_verified = 0.
#ifndef PD1502_RTC_VIB_SENSORS_RO_DEVICE_H
#define PD1502_RTC_VIB_SENSORS_RO_DEVICE_H

#include <IOKit/IOService.h>
#include <IOKit/IOUserClient.h>
#include <IOKit/IOLocks.h>
#include "Pd1502RtcVibSensorsRoCore.h"

class Pd1502RtcVibSensorsRoDevice : public IOService {
  OSDeclareDefaultStructors(Pd1502RtcVibSensorsRoDevice)
public:
  bool init(OSDictionary *dictionary = nullptr) override;
  void free() override;
  bool start(IOService *provider) override;
  void stop(IOService *provider) override;
  IOReturn newUserClient(task_t owningTask, void *securityID, UInt32 type,
                         OSDictionary *properties, IOUserClient **handler) override;
  IOReturn newUserClient(task_t owningTask, void *securityID, UInt32 type,
                         IOUserClient **handler) override;
  bool copySummary(pd1502_ro::Summary *out);
  bool copyRtc(pd1502_ro::RtcSummary *out);
  bool copyVib(pd1502_ro::VibSummary *out);
  bool copySensors(pd1502_ro::SensorsSummary *out);
  bool copyVkeys(pd1502_ro::VkeysSummary *out);
  bool running();
private:
  bool publishProperties();
  void releaseResources();
  IOLock *_lock;
  pd1502_ro::Summary _summary;
  pd1502_ro::RtcSummary _rtc;
  pd1502_ro::VibSummary _vib;
  pd1502_ro::SensorsSummary _sensors;
  pd1502_ro::VkeysSummary _vkeys;
  bool _started;
};

class Pd1502RtcVibSensorsRoUserClient : public IOUserClient {
  OSDeclareDefaultStructors(Pd1502RtcVibSensorsRoUserClient)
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
  Pd1502RtcVibSensorsRoDevice *_owner;
};

extern "C" {
struct Pd1502RtcVibSensorsRoStats { uint32_t starts; uint32_t registered; uint32_t stops; };
extern Pd1502RtcVibSensorsRoStats native_pd1502_rtc_vib_sensors_ro_stats;
}
#endif
