// SPDX-License-Identifier: BSD-2-Clause-Patent
// Compile this unchanged file against either baseline or patched SdciCore.h.
// The inherited fixture supplies bytes; this model supplies SDHCI block pacing.
#include "Test/Model.h"
#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>

struct BlockPacedModel : Model {
  bool paced = false, available = false, acknowledged = false;
  unsigned gap = 3, pending = 0, completed = 0;
  unsigned overreads = 0, acknowledgements = 0;
  unsigned failAtBlock = 0, stallAtBlock = 0;

  uint32_t read32(unsigned reg) {
    if (reg == 0x24 && paced && !available)
      return Model::read32(reg) & ~(1u << 11);
    if (reg != 0x20 || !paced) return Model::read32(reg);
    if (!available) {
      ++overreads;
      status |= 0x208000u;  // data CRC + error summary, never access invalid FIFO
      return 0;
    }
    const uint32_t value = Model::read32(reg);
    if (offset % 512 == 0) {
      ++completed;
      available = false;
      if (acknowledged) status &= ~0x20u;  // hide an immediate next-block event
      if (completed < blocks && acknowledged) pending = gap + 1;
    }
    return value;
  }

  void write32(unsigned reg, uint32_t value) {
    if (reg == 0x30 && value == 0x20 && paced) {
      if (status & 0x20) ++acknowledgements;
      acknowledged = true;
      // An acknowledgement after draining a block may schedule the next.
      if (!available && completed < blocks && !pending) pending = gap + 1;
    }
    Model::write32(reg, value);
  }

  void write16(unsigned reg, uint16_t value) {
    Model::write16(reg, value);
    if (reg != 0x0e) return;
    paced = (value >> 8) == 18;
    available = paced;
    acknowledged = false;
    pending = completed = 0;
  }

  void delay() {
    Model::delay();
    if (!paced || !pending || --pending) return;
    if (stallAtBlock && completed + 1 == stallAtBlock) return;
    if (failAtBlock && completed + 1 == failAtBlock) {
      status |= 0x208000u;
      return;
    }
    available = true;
    acknowledged = false;
    status |= 0x20u;
  }
};

static unsigned checks = 0, failures = 0;
static bool check(bool ok, const char *name) {
  ++checks;
  if (!ok) ++failures;
  std::printf("%s %s\n", ok ? "PASS" : "FAIL", name);
  return ok;
}

static bool sameBytes(const Model &io, unsigned start, unsigned blocks,
                      const std::vector<uint8_t> &data) {
  for (unsigned sector = 0; sector < blocks; ++sector)
    for (unsigned byte = 0; byte < 512; ++byte)
      if (data[sector * 512 + byte] !=
          io.image[(start + sector) % Model::Sectors][byte]) return false;
  return true;
}

static void pacedRead(unsigned blocks, unsigned gap) {
  auto io = std::make_unique<BlockPacedModel>();
  io->gap = gap;
  SdciController<BlockPacedModel> card(*io);
  uint8_t ext[512];
  if (!check(card.resume(2, ext), "paced fixture resume")) return;
  std::vector<uint8_t> data(blocks * 512, 0xa5);
  const bool ok = card.readSectors(100, blocks, data.data());
  char name[160];
  std::snprintf(name, sizeof(name),
                "ordinary CMD18 blocks=%u gap=%u returns exact bytes without FIFO overread",
                blocks, gap);
  check(ok && sameBytes(*io, 100, blocks, data) && !io->overreads &&
        io->acknowledgements == blocks && card.readyForStore(), name);
  std::printf("  ok=%u overreads=%u BRR_ack=%u complete_blocks=%u ready=%u\n",
              unsigned(ok), io->overreads, io->acknowledgements,
              io->completed, unsigned(card.readyForStore()));
  if (!ok) return;
  const bool again = card.readSectors(1016, blocks, data.data());
  check(again && sameBytes(*io, 1016, blocks, data) && !io->overreads,
        "later request remains readable across backing-fixture wrap");
}

int main() {
  for (unsigned blocks : {1u, 2u, 8u, 128u})
    for (unsigned gap : {0u, 1u, 17u}) pacedRead(blocks, gap);

  {
    auto io = std::make_unique<BlockPacedModel>();
    SdciController<BlockPacedModel> card(*io);
    uint8_t ext[512], data[512];
    check(card.resume(2, ext) && card.read(6, data) &&
          !std::memcmp(data, io->image[6], 512) && !io->overreads,
          "single-block CMD17 still returns exact bytes");
    const size_t before = io->commands.size();
    check(!card.readSectors(8191, 2, data) &&
          !card.readSectors(0, 0, data) &&
          !card.readSectors(0, 1, nullptr) &&
          io->commands.size() == before, "invalid range rejected before bus access");
    card.writesEnabled = true;
    check(!card.writeSectors(100, 1, data) &&
          io->commands.size() == before, "writes remain refused without grant");
  }

  for (bool stall : {false, true}) {
    auto io = std::make_unique<BlockPacedModel>();
    if (stall) io->stallAtBlock = 2;
    else io->failAtBlock = 2;
    SdciController<BlockPacedModel> card(*io);
    uint8_t ext[512], data[4 * 512];
    check(card.resume(2, ext), "late-failure fixture resume");
    const bool ok = card.readSectors(100, 4, data);
    check(!ok && !io->overreads && !card.readyForStore() && io->delays < 100010,
          stall ? "late BRR stall fails within poll bound without overread"
                : "late data CRC fails without overread or successful short read");
    const size_t before = io->commands.size();
    check(!card.readSectors(100, 1, data) && io->commands.size() == before,
          "unproven recovery never silently re-enables controller");
  }

  {
    auto io = std::make_unique<BlockPacedModel>();
    SdciController<BlockPacedModel> card(*io);
    uint8_t ext[512], data[512];
    check(card.resume(2, ext), "command-fault fixture resume");
    io->fault = 1;
    check(!card.readSectors(100, 1, data) && !card.readyForStore(),
          "command CRC still fails closed");
    io->fault = 0;
    const size_t before = io->commands.size();
    check(!card.readSectors(100, 1, data) && io->commands.size() == before,
          "one transient fault otherwise disables subsequent requests for this boot");
  }

  std::printf("rootfs PIO regression: %u checks, %u failures\n", checks, failures);
  return failures ? 1 : 0;
}
