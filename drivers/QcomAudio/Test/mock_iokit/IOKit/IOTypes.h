// SPDX-License-Identifier: BSD-2-Clause-Patent
//
// mock_iokit -- see IOReturn.h in this directory. Freestanding: no libc,
// no STL. Layout of kern_return_t (int), IOByteCount (unsigned long long)
// and the kIOReturn values matches the XNU 4903 SDK.

#ifndef MOCK_IOKIT_IOTYPES_H
#define MOCK_IOKIT_IOTYPES_H

#include <stdint.h>

typedef unsigned int uint;
typedef int kern_return_t;
typedef unsigned long long IOByteCount;
typedef IOByteCount IOPhysicalAddress;
typedef IOByteCount IOPhysicalLength;
typedef unsigned int task_t;
typedef unsigned int mach_port_t;
typedef unsigned long io_user_reference_t;
/* vm_types (osfmk/mach/vm_types.h) and the IOKit option types that
 * IOMemoryDescriptor.h / IOBufferMemoryDescriptor.h use; identical to the
 * declarations in mach/vm_param.h, IOReturn.h and IOService.h. */
typedef unsigned long vm_size_t;
typedef uintptr_t vm_offset_t;
typedef uintptr_t vm_address_t;
typedef int IODirection;
typedef int IOOptionBits;

#define MACH_PORT_NULL 0u

#define KERN_SUCCESS 0
#define KERN_INVALID_ADDRESS 1
#define KERN_FAILURE 5

#define kIOReturnSuccess ((kern_return_t)0x00000000)
#define kIOReturnError ((kern_return_t)0xe00002bc)
#define kIOReturnNoMemory ((kern_return_t)0xe00002bd)
#define kIOReturnBadArgument ((kern_return_t)0xe00002c2)
#define kIOReturnUnsupported ((kern_return_t)0xe00002c7)
#define kIOReturnNotOpen ((kern_return_t)0xe00002cd)
#define kIOReturnNotPermitted ((kern_return_t)0xe00002e2)
#define kIOReturnNotAttached ((kern_return_t)0xe00002e3)
#define kIOReturnNotFound ((kern_return_t)0xe00002f0)
#define kIOReturnNotReady ((kern_return_t)0xe00002f2)
#define kIOReturnNoResources ((kern_return_t)0xe00002fe)
#define kIOReturnTimeout ((kern_return_t)0xe00002d6)

enum {
  kIODirectionNone = 0x0,
  kIODirectionIn = 0x1,
  kIODirectionOut = 0x2,
  kIODirectionOutIn = kIODirectionOut | kIODirectionIn,
  kIODirectionInOut = kIODirectionIn | kIODirectionOut
};

enum {
  kIOMapAnywhere = 0x00000001
};

enum {
  /* IOBufferMemoryDescriptor options (IOKit/IOBufferMemoryDescriptor.h,
   * xnu-4903). */
  kIOMemoryKernelUserShared = 0x00004000
};

#endif  // MOCK_IOKIT_IOTYPES_H
