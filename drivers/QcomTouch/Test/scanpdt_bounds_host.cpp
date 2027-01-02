// SPDX-License-Identifier: BSD-2-Clause-Patent
// rmi::scanPdt: when every page-0 slot is populated the cursor reaches
// PDT_END (5); stepping by 6 must end the page instead of wrapping to 0xffff.
#include "../RmiCore.h"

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

struct FullPageBus {
  unsigned reads = 0;
  unsigned outOfWindow = 0;

  bool readBlock(uint16_t addr, uint8_t *buf, unsigned) {
    if (++reads > 4096) return false;
    const unsigned page = unsigned(addr >> 8);
    const unsigned low = unsigned(addr & 0xffu);
    const bool slot = page <= 1 && low >= 5 && low <= 0xe9 && (0xe9 - low) % 6 == 0;
    if (!slot) ++outOfWindow;
    const uint8_t terminator[6] = {0, 0, 0, 0, 0, 0xff};
    const uint8_t function11[6] = {0x0d, 0x0d, 0x0d, 0x0e, 0x02, 0x11};
    memcpy(buf, (!slot || page == 1) ? terminator : function11, 6);
    return true;
  }
};

}  // namespace

int main() {
  FullPageBus bus;
  rmi::FnDesc fns[64];
  const unsigned found = rmi::scanPdt(bus, fns, 64);
  CHECK(bus.outOfWindow == 0);
  CHECK(found == 39);       // (0xe9 - 5) / 6 + 1 slots on page 0
  CHECK(bus.reads == 40);   // plus the terminator that ends page 1
  printf("scanpdt_bounds_host: %u checks, %u failures\n", g_checks, g_failures);
  return g_failures == 0 ? 0 : 1;
}
