// SPDX-License-Identifier: BSD-2-Clause-Patent
// Phase 2 host acceptance for PersistStore.h (SPEC.md §4): the store window
// is located by GPT label (no hardcoded LBAs), confined to the partition,
// double-gated for writes, and answers RamBlock's persist::kBlock units.
// Build: g++ -std=c++17 -fsanitize=address,undefined Test/sdcc_store.cpp -o sdcc_store_test
#include "../PersistStore.h"
#include "Model.h"
#include <stdio.h>
#include <string.h>
#include <vector>

int main() {
  uint8_t ext[512];

  // ---- mode gate: no card / unapproved = 0 (volatile disk), approved+resumed = 2 ----
  {
    Model io;
    SdciController<Model> card(io);
    sdcc::SdccStore<SdciController<Model>> store;
    assert(store.mode() == 0);  // nothing attached
    store.attach(&card);
    assert(store.mode() == 0);  // card not resumed yet
    assert(card.resume(2, ext));
    assert(store.mode() == 0);  // resumed but not user-approved
    store.config.approved = true;
    assert(store.mode() == 2);  // read-write direct (SPEC Q2: cache partition)
    puts("1. mode gate: volatile until approved, then direct mode: ok");
  }

  // ---- open refusals: unapproved, oversized window, unknown label ----
  {
    // Needs the wide "cache" GPT entry: PersistStore.h::open() now hard-requires
    // the located partition to be exactly sdcc::kCacheSectors (307200) sectors.
    Model io(true); SdciController<Model> card(io);
    sdcc::SdccStore<SdciController<Model>> store;
    store.attach(&card);
    assert(card.resume(2, ext));
    const char *why = "";
    uint64_t first = 0;
    assert(!store.open(20, &first, &why) && strstr(why, "not user-approved"));
    store.config.approved = true;
    // 40000*8 sectors > 307200 sectors (sdcc::kCacheSectors): refused as an
    // oversized window. PersistStore.h now reports this via one merged
    // message rather than a dedicated "exceeds" string.
    assert(!store.open(40000, &first, &why) && strstr(why, "invalid cache window size"));
    sdcc::SdccStore<SdciController<Model>> wrong;
    wrong.attach(&card);
    wrong.config.approved = true;
    // open() now hard-requires the configured label to literally be "cache"
    // before it ever consults the GPT, so an alternate label refuses here,
    // before a GPT lookup (absent-from-GPT) would even run.
    wrong.config.label = "motorsports";
    assert(!wrong.open(20, &first, &why) && strstr(why, "cache only"));
    assert(store.open(38400, &first, &why));  // 38400*8 == 307200: exactly the partition fits
    assert(first == 200);
    assert(store.firstSector() == 200);
    assert(store.partitionGuid()[0] == 0xA5);  // located the labeled entry, not a guess
    puts("2. open refusals (approval, size, label) + exact partition location: ok");
  }

  // ---- read round-trip through the window mapping ----
  {
    Model io(true); SdciController<Model> card(io);
    sdcc::SdccStore<SdciController<Model>> store;
    store.attach(&card);
    assert(card.resume(2, ext));
    store.config.approved = true;
    const char *why = "";
    uint64_t first = 0;
    assert(store.open(68, &first, &why));
    uint8_t buf[4096], ref[4096];
    assert(store.read(5, 1, buf));  // block 5 = card sectors 200+40 .. 200+47
    for (unsigned s = 0; s < 8; ++s)
      memcpy(ref + s * 512, io.image[240 + s], 512);
    assert(memcmp(buf, ref, 4096) == 0);
    assert(!store.read(68, 1, buf));   // one block past the window
    assert(!store.read(0, 0, buf));    // empty request
    assert(!store.read(67, 2, buf));   // crosses the end
    puts("3. window read mapping to absolute sectors + bounds refusal: ok");
  }

  // ---- write double gate and durability path ----
  {
    Model io(true); SdciController<Model> card(io);
    sdcc::SdccStore<SdciController<Model>> store;
    store.attach(&card);
    assert(card.resume(2, ext));
    store.config.approved = true;
    const char *why = "";
    uint64_t first = 0;
    assert(store.open(68, &first, &why));
    uint8_t page[4096];
    memset(page, 0xC5, sizeof(page));
    size_t cmdCount = io.commands.size();
    assert(!store.write(3, 1, page));                 // transport write gate closed
    assert(io.commands.size() == cmdCount);           // nothing reached the bus
    card.writesEnabled = true;
    io.prgWaits = 3;
    // card->writesAllowed() still requires a CRC-verified cache-trial grant
    // (SPEC 3.7 cache-jail); writesEnabled alone no longer suffices, so the
    // double gate stays closed even at block 0 with the window open.
    assert(!store.write(3, 1, page));
    assert(io.commands.size() == cmdCount);           // still nothing reached the bus
    for (unsigned s = 0; s < 8; ++s)
      for (unsigned i = 0; i < 512; ++i)
        assert(io.image[224 + s][i] == uint8_t((224 + s) * 7 + i * 13 + 3));  // medium untouched
    uint8_t back[4096];
    assert(store.read(3, 1, back) && memcmp(back, page, 4096) != 0);  // reads back the original, not the refused write
    assert(!store.write(70, 1, page));  // outside the window, refused pre-bus
    assert(store.sync());
    puts("4. write double gate stays closed without a cache-trial grant; medium untouched: ok");
  }

  // ---- detach closes the window (RamBlock degraded path parity) ----
  {
    Model io(true); SdciController<Model> card(io);
    sdcc::SdccStore<SdciController<Model>> store;
    store.attach(&card);
    assert(card.resume(2, ext));
    store.config.approved = true;
    const char *why = "";
    uint64_t first = 0;
    assert(store.open(68, &first, &why));
    store.detach();
    uint8_t buf[4096];
    assert(store.mode() == 0 && !store.read(0, 1, buf) && !store.isOpen());
    puts("5. detach: window sealed, mode falls back to volatile: ok");
  }

  puts("PersistStore Phase 2 host suite: all checks passed");
}
