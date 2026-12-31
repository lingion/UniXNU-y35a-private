// SPDX-License-Identifier: BSD-2-Clause-Patent
//
// mock_iokit -- IOLib subset (IOKit/IOLib.h, xnu-4903).
// IOLog, IOMalloc, IOFree. The mock keeps every line and every
// outstanding allocation so the host test can assert the zero-allocation
// and log-budget promises of the driver.

#ifndef MOCK_IOKIT_IOLIB_H
#define MOCK_IOKIT_IOLIB_H

#include <IOKit/IOTypes.h>
#include <mach/vm_param.h>

extern "C" {
void IOLog(const char *format, ...);
void *IOMalloc(vm_size_t size);
void IOFree(void *address, vm_size_t size);
}

#endif  // MOCK_IOKIT_IOLIB_H
