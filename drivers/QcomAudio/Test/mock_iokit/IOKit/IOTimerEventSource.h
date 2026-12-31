// SPDX-License-Identifier: BSD-2-Clause-Patent
//
// mock_iokit -- IOTimerEventSource subset (IOKit/IOTimerEventSource.h,
// xnu-4903). The mock timer does not fire by itself: the host test calls
// mock_timer_fire() to deliver one timeout, after advancing the fake
// absolute time with mock_advance_ns().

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
  virtual IOReturn setTimeoutTicks(UInt32 ticks);
  virtual IOReturn setTimeoutMS(UInt32 ms);
  virtual IOReturn setTimeoutUS(UInt32 us);
  virtual IOReturn setTimeout(UInt32 interval, UInt32 scale_factor);
  virtual IOReturn cancelTimeout();
  virtual void free() override;

  void mockFire();
  /* true once setTimeout / setTimeoutUS / setTimeoutMS / setTimeoutTicks
   * has been called and not cancelled since */
  bool mockArmed() const { return _armed; }

 private:
  Action _timerAction;
  uint64_t _deadlineAbs;
  uint64_t _intervalAbs;
  bool _armed;
  uint32_t _setTimeoutCalls;
};

#endif  // MOCK_IOKIT_IOTIMEREVENTSOURCE_H
