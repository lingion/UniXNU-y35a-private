// SPDX-License-Identifier: BSD-2-Clause-Patent
//
// mock_iokit -- OSReadLittleInt32 subset (libkern/OSByteOrder.h, xnu-4903).
// Host only: reads a little-endian 32-bit word from host memory.

#ifndef MOCK_IOKIT_OSBYTEORDER_H
#define MOCK_IOKIT_OSBYTEORDER_H

#include <stdint.h>

static inline uint32_t OSReadLittleInt32(const void *base, uintptr_t offset)
{
  const uint8_t *p = (const uint8_t *)base + offset;
  return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
         ((uint32_t)p[3] << 24);
}

#endif  // MOCK_IOKIT_OSBYTEORDER_H
