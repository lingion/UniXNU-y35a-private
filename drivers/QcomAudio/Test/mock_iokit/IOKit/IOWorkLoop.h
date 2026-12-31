// SPDX-License-Identifier: BSD-2-Clause-Patent
//
// mock_iokit -- IOWorkLoop / IOEventSource subset (IOKit/IOWorkLoop.h and
// IOKit/IOEventSource.h, xnu-4903). The mock work loop executes every
// runAction synchronously on the calling thread, which is the same
// serialisation the host test gets from its single thread.

#ifndef MOCK_IOKIT_IOWORKLOOP_H
#define MOCK_IOKIT_IOWORKLOOP_H

#include <IOKit/IOTypes.h>
#include <libkern/c++/OSObject.h>

class IOWorkLoop;

class IOEventSource : public OSObject {
  OSDeclareDefaultStructors(IOEventSource)

 public:
  typedef void (*Action)(OSObject *owner, ...);

  virtual bool init();
  bool initEventSource(OSObject *inOwner, Action inAction);
  virtual IOWorkLoop *getWorkLoop() const;
  virtual void setWorkLoop(IOWorkLoop *inWorkLoop);
  virtual void enable();
  virtual void disable();
  virtual bool isEnabled() const;

 protected:
  OSObject *_owner;
  Action _action;
  IOWorkLoop *_workLoop;
  bool _enabled;
};

class IOWorkLoop : public OSObject {
  OSDeclareDefaultStructors(IOWorkLoop)

 public:
  typedef IOEventSource::Action Action;

  virtual bool init();
  static IOWorkLoop *workLoop();
  virtual void free() override;
  virtual IOReturn addEventSource(IOEventSource *newEvent);
  virtual IOReturn removeEventSource(IOEventSource *toRemove);
  virtual IOReturn runAction(Action action, OSObject *target,
                             void *arg0 = 0, void *arg1 = 0, void *arg2 = 0,
                             void *arg3 = 0);

 private:
  uint32_t _eventSources;
};

#endif  // MOCK_IOKIT_IOWORKLOOP_H
