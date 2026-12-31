// SPDX-License-Identifier: BSD-2-Clause-Patent
//
// mock_iokit -- IOLock subset (IOKit/IOLocks.h, xnu-4903).
// IOLockAlloc returns a counted mock lock; IOLockFree removes it.

#ifndef MOCK_IOKIT_IOLOCKS_H
#define MOCK_IOKIT_IOLOCKS_H

#include <IOKit/IOTypes.h>

struct _IOLock;
typedef struct _IOLock IOLock;

extern "C" {
IOLock *IOLockAlloc(void);
void IOLockFree(IOLock *lock);
void IOLockLock(IOLock *lock);
void IOLockUnlock(IOLock *lock);
}

#endif  // MOCK_IOKIT_IOLOCKS_H
