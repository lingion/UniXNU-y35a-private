// SPDX-License-Identifier: BSD-2-Clause-Patent
//
// mock_iokit -- kernel time subset (osfmk/mach/mach_time.h and
// osfmk/kern/clock.h, xnu-4903). Absolute time is a fake counter driven by
// mock_advance_ns(); 1 ns is 1 absolute tick in the mock timebase.

#ifndef MOCK_MACH_MACH_TIME_H
#define MOCK_MACH_MACH_TIME_H

#include <stdint.h>

typedef uint64_t AbsoluteTime;

extern "C" {
uint64_t mach_absolute_time(void);
void absolutetime_to_nanoseconds(uint64_t abstime, uint64_t *result);
}

#endif  // MOCK_MACH_MACH_TIME_H
