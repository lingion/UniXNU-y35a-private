// SPDX-License-Identifier: BSD-2-Clause-Patent
// HidEventRing::bytesFor 32-bit truncation: capacity 2^28 and 2^31 make
// capacity * sizeof(RingSlot) a multiple of 2^32, so the untruncated size check
// passed with a header-only buffer and slots_ pointed past the mapping.
#include "../HidEventCore.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

namespace {

unsigned g_checks = 0;
unsigned g_failures = 0;

#define CHECK(c)                                                   \
  do {                                                             \
    ++g_checks;                                                    \
    if (!(c)) {                                                    \
      ++g_failures;                                                \
      fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); \
    }                                                              \
  } while (0)

void caseWrappedCapacityRejected() {
  const uint32_t caps[] = {1u << 28, 1u << 31};
  for (uint32_t cap : caps) {
    uint32_t mem[16];
    memset(mem, 0xa5, sizeof(mem));
    hidphaseb::HidEventRing ring;
    CHECK(!ring.attach(mem, sizeof(mem), true, cap, 4));
    CHECK(!ring.attached());
    CHECK(mem[0] == 0xa5a5a5a5u);
  }
}

void caseWrappedHeaderRejected() {
  const uint32_t caps[] = {1u << 28, 1u << 31};
  for (uint32_t cap : caps) {
    alignas(hidphaseb::RingHeader) uint8_t mem[sizeof(hidphaseb::RingHeader)] = {0};
    hidphaseb::RingHeader *h = reinterpret_cast<hidphaseb::RingHeader *>(mem);
    h->magic = hidphaseb::kRingMagic;
    h->version = hidphaseb::kRingVersion;
    h->capacity = cap;
    h->slotBytes = sizeof(hidphaseb::RingSlot);
    h->reserve = 4;
    hidphaseb::HidEventRing ring;
    CHECK(!ring.attach(mem, sizeof(mem), false, 0, 0));
    CHECK(!ring.attached());
  }
}

void caseBytesForBoundary() {
  // 2^23 is the largest power of two whose ring still fits in 32 bits.
  const uint64_t exact = uint64_t(sizeof(hidphaseb::RingHeader)) +
                         uint64_t(1u << 23) * sizeof(hidphaseb::RingSlot);
  CHECK(exact <= UINT32_MAX);
  CHECK(uint64_t(hidphaseb::HidEventRing::bytesFor(1u << 23)) == exact);
  CHECK(hidphaseb::HidEventRing::bytesFor(1u << 24) == 0);
  CHECK(hidphaseb::HidEventRing::bytesFor(1u << 28) == 0);
  CHECK(hidphaseb::HidEventRing::bytesFor(1u << 31) == 0);
}

void caseSmallRingStillWorks() {
  static uint64_t mem[2048];
  const uint32_t bytes = hidphaseb::HidEventRing::bytesFor(32);
  CHECK(bytes != 0 && bytes <= sizeof(mem));
  hidphaseb::HidEventRing writer;
  CHECK(writer.attach(mem, bytes, true, 32, 4));
  hidphaseb::HidEventRing reader;
  CHECK(reader.attach(mem, bytes, false, 0, 0));
}

}  // namespace

int main() {
  caseWrappedCapacityRejected();
  caseWrappedHeaderRejected();
  caseBytesForBoundary();
  caseSmallRingStillWorks();
  printf("hid_ring_trunc_host: %u checks, %u failures\n", g_checks, g_failures);
  return g_failures == 0 ? 0 : 1;
}
