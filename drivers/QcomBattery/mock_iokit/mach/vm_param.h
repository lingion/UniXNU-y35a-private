// SPDX-License-Identifier: BSD-2-Clause-Patent
//
// mock_iokit -- page_size / round_page / vm_size_t subset
// (osfmk/mach/vm_param.h and osfmk/mach/vm_types.h, xnu-4903).

#ifndef MOCK_MACH_VM_PARAM_H
#define MOCK_MACH_VM_PARAM_H

#include <stdint.h>

typedef unsigned long vm_size_t;
typedef uintptr_t vm_offset_t;
typedef uintptr_t vm_address_t;

#define PAGE_SHIFT 12
#define PAGE_SIZE 4096u
#define round_page(x) \
  ((vm_size_t)((((vm_offset_t)(x)) + (PAGE_SIZE - 1u)) & ~((vm_offset_t)(PAGE_SIZE - 1u))))

extern "C" {
extern vm_size_t page_size;
}

#endif  // MOCK_MACH_VM_PARAM_H
