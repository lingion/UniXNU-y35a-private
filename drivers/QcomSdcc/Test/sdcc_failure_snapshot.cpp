// SPDX-License-Identifier: BSD-2-Clause-Patent
#include "Test/Model.h"
#include <cstdio>
#include <memory>

struct ReadFaultModel : Model {
  bool stall = false, stopFails = false;
  uint32_t read32(unsigned reg) {
    if (reg == 0x30 && !commands.empty() && commands.back() == 18 && offset >= 512)
      return stall ? 0u : 0x208000u;
    return Model::read32(reg);
  }
  void write16(unsigned reg, uint16_t value) {
    Model::write16(reg, value);
    if (stopFails && reg == 0x0e && (value >> 8) == 12) status = 0x20000u;
  }
};

int main() {
  unsigned failures = 0;
  for (bool stall : {false, true}) {
    for (bool stopFails : {false, true}) {
      auto io = std::make_unique<ReadFaultModel>();
      io->stall = stall;
      io->stopFails = stopFails;
      SdciController<ReadFaultModel> card(*io);
      uint8_t ext[512], data[4 * 512];
      if (!card.resume(2, ext)) return 2;
      const bool read = card.readSectors(100, 4, data);
      const unsigned error = stall ? 1u : 2u;
      const uint32_t status = stall ? 0u : 0x208000u;
      const bool ok = !read && !card.readyForStore() && card.error == error &&
                      card.status == status && card.lastCommand == 18 &&
                      card.response == 0x900 && io->commands.back() == 12;
      std::printf("%s primary %s survives CMD12 %s: err=%u status=0x%x cmd=%u r1=0x%x\n",
                  ok ? "PASS" : "FAIL", stall ? "timeout" : "data CRC",
                  stopFails ? "failure" : "success", card.error, card.status,
                  card.lastCommand, card.response);
      if (!ok) ++failures;
    }
  }
  std::printf("failure snapshot regression: 4 checks, %u failures\n", failures);
  return failures ? 1 : 0;
}
