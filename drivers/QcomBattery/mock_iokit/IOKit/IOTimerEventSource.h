// SPDX-License-Identifier: BSD-2-Clause-Patent
//
// mock_iokit -- IOTimerEventSource subset for QcomBattery host tests.

#ifndef MOCK_IOKIT_IOTIMEREVENTSOURCE_H
#define MOCK_IOKIT_IOTIMEREVENTSOURCE_H

#include <IOKit/IOWorkLoop.h>

class IOTimerEventSource : public IOEventSource {
  OSDeclareDefaultStructors(IOTimerEventSource)

 public:
  typedef void (*Action)(OSObject *owner, IOTimerEventSource *sender);

  static IOTimerEventSource *timerEventSource(OSObject *owner,
                                              Action action = 0);

  virtual bool init() override;
  bool initTimer(OSObject *owner, Action action = 0);
  virtual void enable() override;
  virtual void disable() override;
  virtual IOReturn setTimeoutMS(UInt32 ms);
  virtual IOReturn cancelTimeout();
  virtual void free() override;

  void mockFire();
  bool mockArmed() const { return _armed; }
  UInt32 mockLastMS() const { return _lastMS; }

 private:
  Action _timerAction;
  bool _armed;
  UInt32 _lastMS;
};

#endif  // MOCK_IOKIT_IOTIMEREVENTSOURCE_H
