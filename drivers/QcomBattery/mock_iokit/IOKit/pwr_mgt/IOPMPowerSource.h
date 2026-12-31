// SPDX-License-Identifier: BSD-2-Clause-Patent
//
// mock_iokit -- IOPMPowerSource subset (IOKit/pwr_mgt/IOPMPowerSource.h,
// xnu-4903). Mirrors the real class surface the battery shell touches:
// the protected setters funnel through setPSProperty(), updateStatus()
// flushes the settings dictionary to IORegistry (setProperty) and clears
// settingsChangedSinceUpdate. The mock has no OSCollectionIterator, so
// updateStatus walks the settings dictionary linearly; the real class uses
// OSCollectionIterator, and a driver that only calls the public setters
// and updateStatus() sees identical behaviour.

#ifndef MOCK_IOKIT_PWR_MGT_IOPMPOWERSOURCE_H
#define MOCK_IOKIT_PWR_MGT_IOPMPOWERSOURCE_H

#include <IOKit/IOService.h>
#include <IOKit/pwr_mgt/IOPM.h>
#include <libkern/c++/OSBoolean.h>
#include <libkern/c++/OSDictionary.h>
#include <libkern/c++/OSNumber.h>
#include <libkern/c++/OSSymbol.h>

class IOPMPowerSource : public IOService {
  OSDeclareDefaultStructors(IOPMPowerSource)

 public:
  virtual bool init(OSDictionary *dictionary = 0) override;
  virtual void free() override;
  virtual void updateStatus();

  static IOPMPowerSource *powerSource();

  /* Public accessors (IOPMPowerSource.h). */
  bool externalConnected();
  bool externalChargeCapable();
  bool batteryInstalled();
  bool isCharging();
  bool atWarnLevel();
  bool atCriticalLevel();
  unsigned int currentCapacity();
  unsigned int maxCapacity();
  unsigned int capacityPercentRemaining();
  int amperage();
  unsigned int voltage();
  unsigned int cycleCount();
  int location();
  OSObject *getPSProperty(const OSSymbol *key);

 protected:
  void setExternalConnected(bool);
  void setExternalChargeCapable(bool);
  void setBatteryInstalled(bool);
  void setIsCharging(bool);
  void setAtWarnLevel(bool);
  void setAtCriticalLevel(bool);
  void setCurrentCapacity(unsigned int);
  void setMaxCapacity(unsigned int);
  void setTimeRemaining(int);
  void setAmperage(int);
  void setVoltage(unsigned int);
  void setCycleCount(unsigned int);
  void setAdapterInfo(int);
  void setLocation(int);
  void setErrorCondition(OSSymbol *);
  void setManufacturer(OSSymbol *);
  void setModel(OSSymbol *);
  void setSerial(OSSymbol *);
  void setLegacyIOBatteryInfo(OSDictionary *);

  void setPSProperty(const OSSymbol *, OSObject *);

  bool settingsChangedSinceUpdate;
  OSDictionary *properties;
};

#endif  // MOCK_IOKIT_PWR_MGT_IOPMPOWERSOURCE_H
