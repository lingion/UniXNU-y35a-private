// SPDX-License-Identifier: BSD-2-Clause-Patent
//
// mock_iokit -- IOService subset (IOKit/IOService.h, xnu-4903).
// IODirection is declared here for IOMemoryDescriptor (the real header
// declares it in osfmk/device/device_types.h via IOTypes.h).

#ifndef MOCK_IOKIT_IOSERVICE_H
#define MOCK_IOKIT_IOSERVICE_H

#include <IOKit/IOReturn.h>
#include <libkern/c++/OSObject.h>

typedef int IODirection;

class OSDictionary;
class OSSymbol;
class IOUserClient;
class IOMemoryDescriptor;
class IONotifier;
class IOService;

typedef bool (*IOServiceMatchingNotificationHandler)(void *target,
                                                     void *refCon,
                                                     IOService *newService,
                                                     IONotifier *notifier);

class IONotifier : public OSObject {
  OSDeclareDefaultStructors(IONotifier)

 public:
  virtual void remove();
  virtual bool enable(bool state);
  virtual void disable();
};

struct IOExternalMethodArguments;

class IOService : public OSObject {
  OSDeclareDefaultStructors(IOService)

 public:
  virtual bool init(OSDictionary *dictionary);
  virtual void free() override;
  virtual bool start(IOService *provider);
  virtual void stop(IOService *provider);

  virtual IOReturn newUserClient(task_t owningTask, void *securityID,
                                 UInt32 type, OSDictionary *properties,
                                 IOUserClient **handler);
  virtual IOReturn newUserClient(task_t owningTask, void *securityID,
                                 UInt32 type, IOUserClient **handler);

  virtual void registerService(IOOptionBits options = 0);
  virtual bool attach(IOService *provider);
  virtual void detach(IOService *provider);
  virtual void terminate(IOOptionBits options = 0);

  virtual bool setProperty(const char *aKey, OSObject *anObject);
  virtual bool setProperty(const char *aKey, const char *aString);
  virtual bool setProperty(const char *aKey, bool aBoolean);
  virtual bool setProperty(const char *aKey, unsigned long long aValue,
                           unsigned int aNumberOfBits);
  virtual OSObject *getProperty(const char *aKey) const;
  virtual void removeProperty(const char *aKey);
  virtual OSDictionary *getPropertyTable() const;
  virtual bool setProperty(const OSSymbol *aKey, OSObject *anObject);
  virtual OSObject *getProperty(const OSSymbol *aKey) const;

  static OSDictionary *serviceMatching(const char *className,
                                       OSDictionary *table = 0);
  static IONotifier *addMatchingNotification(
      const OSSymbol *type, OSDictionary *matching,
      IOServiceMatchingNotificationHandler handler, void *target,
      void *ref = 0, SInt32 priority = 0);

 private:
  OSDictionary *_props;
};

#endif  // MOCK_IOKIT_IOSERVICE_H
