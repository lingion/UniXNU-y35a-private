#ifndef AUDIT_TEST_OSBYTEORDER_H
#define AUDIT_TEST_OSBYTEORDER_H
#include <stdint.h>
extern unsigned test_mmio_load_count;
static inline uint32_t OSReadLittleInt32(const void *base, uintptr_t offset) {
    ++test_mmio_load_count;
    const uint8_t *p = (const uint8_t *)base + offset;
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
#endif
