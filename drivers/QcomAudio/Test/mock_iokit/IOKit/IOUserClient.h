// SPDX-License-Identifier: BSD-2-Clause-Patent
//
// mock_iokit -- IOUserClient subset (IOKit/IOUserClient.h, xnu-4903).
// IOExternalMethodArguments field order follows the 4903 header; the
// structure size fields are vm_size_t there and IOByteCount in this mock.
// The real types are a CI check item (see the shell report).

#ifndef MOCK_IOKIT_IOUSERCLIENT_H
#define MOCK_IOKIT_IOUSERCLIENT_H

#include <IOKit/IOMemoryDescriptor.h>
#include <IOKit/IOService.h>

struct IOExternalMethodDispatch;

struct IOExternalMethodArguments {
  enum { kIOExternalMethodArgumentsCurrentVersion = 2 };
  uint32_t version;
  uint32_t selector;
  mach_port_t asyncWakePort;
  io_user_reference_t *asyncReference;
  uint32_t asyncReferenceCount;
  const uint64_t *scalarInput;
  uint32_t scalarInputCount;
  const void *structureInput;
  vm_size_t structureInputSize;
  IOMemoryDescriptor *structureInputDescriptor;
  uint64_t *scalarOutput;
  uint32_t scalarOutputCount;
  void *structureOutput;
  vm_size_t structureOutputSize;
  IOMemoryDescriptor *structureOutputDescriptor;
  IOByteCount structureOutputDescriptorSize;
  uint64_t reserved1;
  OSObject *reserved2;
};

class IOUserClient : public IOService {
  OSDeclareDefaultStructors(IOUserClient)

 public:
  virtual bool initWithTask(task_t owningTask, void *securityID, UInt32 type);
  virtual void free() override;
  virtual bool start(IOService *provider) override;
  virtual void stop(IOService *provider) override;

  virtual IOReturn clientClose();
  virtual IOReturn clientDied();
  virtual IOService *getService() const;
  virtual IOReturn registerNotificationPort(mach_port_t port, UInt32 type,
                                            io_user_reference_t refCon);
#if __LP64__
  /* 64-bit IOUserClient.h declares both forms (the worktree driver
   * overrides both under #if __LP64__). */
  virtual IOReturn registerNotificationPort(mach_port_t port, UInt32 type,
                                            UInt32 refCon);
#endif
  /* Matches real xnu-4903 IOUserClient.h: static IOReturn helper. */
  static IOReturn releaseNotificationPort(mach_port_t port);
  virtual IOReturn clientMemoryForType(UInt32 type, IOOptionBits *options,
                                       IOMemoryDescriptor **memory);
  virtual IOReturn externalMethod(uint32_t selector,
                                  IOExternalMethodArguments *arguments,
                                  IOExternalMethodDispatch *dispatch = 0,
                                  OSObject *target = 0, void *reference = 0);

 private:
  task_t _task;
  void *_securityID;
  UInt32 _type;
  IOService *_provider;
};

#endif  // MOCK_IOKIT_IOUSERCLIENT_H
