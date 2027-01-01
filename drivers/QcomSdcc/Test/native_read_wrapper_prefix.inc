// SPDX-License-Identifier: BSD-2-Clause-Patent
// Prefix for compiling the exact extracted NativeSdcc::readSectors body.
#include <cstdint>
#include <cerrno>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
using IOReturn = int;
constexpr int kIOReturnSuccess = 0, kIOReturnBadArgument = 1, kIOReturnIOError = 2;
constexpr unsigned kTransferBytes = 65536;
volatile uint32_t native_sdcc_ready = 1;
volatile uint32_t native_sdcc_read_failures = 0, native_sdcc_read_requests = 0;
volatile uint64_t native_sdcc_sectors_read = 0;
static std::vector<std::string> messages;
// v142: the extracted body now calls PE_parse_boot_argn to gate the bounded
// read-retry. This stub always reports the boot-arg absent, so this
// existing wrapper regression keeps exercising the pre-v142, single-attempt
// path byte-for-byte. native_retry_wrapper_prefix.inc carries a scriptable
// version dedicated to the v142 bounded-retry regression.
extern "C" int PE_parse_boot_argn(const char *, void *, int) { return 0; }
static void IOLog(const char *fmt, ...) {
  char line[1024];
  va_list args;
  va_start(args, fmt);
  std::vsnprintf(line, sizeof(line), fmt, args);
  va_end(args);
  messages.emplace_back(line);
}
struct NativeSdcc {
  bool online = true;
  uint64_t capacity = 8192;
  uint8_t staging[kTransferBytes] = {};
  struct Card {
    bool succeed = false, ready = false;
    unsigned error = 2, lastCommand = 18, calls = 0;
    uint32_t status = 0x208000u, response = 0x900u;
    bool readSectors(uint32_t, unsigned, uint8_t *) { ++calls; return succeed; }
    bool readyForStore() const { return ready; }
  } card;
  struct Cache {
    bool enabled = true;
    unsigned revokes = 0;
    bool active() const { return enabled; }
    void revoke(int) { ++revokes; enabled = false; }
  } cache;
  struct Ports {
    unsigned samples = 0;
    uint32_t read32(unsigned reg) { ++samples; return reg == 0x24 ? 0x800 : 0; }
    uint16_t read16(unsigned reg) { ++samples; return reg == 0x2c ? 7 : 0; }
  } ports;
  IOReturn readSectors(uint64_t sector, uint32_t bytes);
};
