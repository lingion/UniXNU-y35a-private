// SPDX-License-Identifier: BSD-2-Clause-Patent
//
// mock_iokit -- IOBufferMemoryDescriptor subset
// (IOKit/IOBufferMemoryDescriptor.h, xnu-4903). withOptions rounds the
// capacity up to the alignment; the mock allocates that many bytes.

#ifndef MOCK_IOKIT_IOBUFFERMEMORYDESCRIPTOR_H
#define MOCK_IOKIT_IOBUFFERMEMORYDESCRIPTOR_H

#include <IOKit/IOMemoryDescriptor.h>
#include <mach/vm_param.h>

class IOBufferMemoryDescriptor : public IOMemoryDescriptor {
  OSDeclareDefaultStructors(IOBufferMemoryDescriptor)

 public:
  static IOBufferMemoryDescriptor *withOptions(IOOptionBits options,
                                               vm_size_t capacity,
                                               vm_size_t alignment = 1);
  static IOBufferMemoryDescriptor *withBytes(const void *bytes,
                                             vm_size_t withLength,
                                             IODirection withDirection);
  void free() override;
};

#endif  // MOCK_IOKIT_IOBUFFERMEMORYDESCRIPTOR_H
