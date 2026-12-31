// SPDX-License-Identifier: BSD-2-Clause-Patent
//
// mock_iokit -- host-test and arm64-syntax stand-in for the XNU 4903
// IOKit surface used by QcomAudioNullSinkDriver.cpp.
//
// Nothing in this directory is built into the kernel. The constants and
// signatures follow the XNU 4903 public headers (Apple open source, see
// osfmk/device/iokit/IOKit/IOReturn.h); a value here that disagrees with
// the 4903 SDK is a mock defect, not a driver behaviour.

#ifndef MOCK_IOKIT_IORETURN_H
#define MOCK_IOKIT_IORETURN_H

#include <IOKit/IOTypes.h>

typedef kern_return_t IOReturn;
typedef int IOOptionBits;

#endif  // MOCK_IOKIT_IORETURN_H
