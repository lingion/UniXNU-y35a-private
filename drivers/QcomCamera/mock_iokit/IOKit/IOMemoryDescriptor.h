// SPDX-License-Identifier: BSD-2-Clause-Patent
//
// mock_iokit -- IOMemoryDescriptor subset (IOKit/IOMemoryDescriptor.h,
// xnu-4903). Host only: the mock descriptor holds a host pointer.

#ifndef MOCK_IOKIT_IOMEMORYDESCRIPTOR_H
#define MOCK_IOKIT_IOMEMORYDESCRIPTOR_H

#include <IOKit/IOTypes.h>
#include <libkern/c++/OSObject.h>

class IOMemoryDescriptor : public OSObject {
  OSDeclareDefaultStructors(IOMemoryDescriptor)

 public:
  static IOMemoryDescriptor *withAddress(void *address, IOByteCount withLength,
                                         IODirection withDirection);
  static IOMemoryDescriptor *withPhysicalAddress(IOPhysicalAddress address,
                                                 IOByteCount withLength,
                                                 IODirection withDirection);
  void *getBytesNoCopy();
  void *getBytesNoCopy(vm_offset_t offset, vm_size_t length);
  IOByteCount getLength() const { return _length; }
  IODirection getDirection() const { return _direction; }
  void free() override;

 protected:
  void *_address;
  IOByteCount _length;
  IODirection _direction;
  bool _owned;
};

#endif  // MOCK_IOKIT_IOMEMORYDESCRIPTOR_H
