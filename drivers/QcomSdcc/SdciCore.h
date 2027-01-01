// SPDX-License-Identifier: BSD-2-Clause-Patent
// SDHCI transport core for the MSM8916 sdhc1 controller (vivo Y35A eMMC).
// Resumes the card configured by lk2nd; cold init is a separate, later path.
// Register facts and the resume sequence are device-proven; the extensions
// (multi-block, CMD6/CMD12/CMD13, writes) follow LK sdhci/mmc bit definitions
// (platform/msm_shared/include/sdhci.h, mmc.c:1198) re-derived here from the
// SoC data sheet layout, not copied. Template<class IO> so the exact code runs
// both in the host model tests and in the kernel driver.
#ifndef QCOMSDCC_SDICORE_H
#define QCOMSDCC_SDICORE_H
#include <stdint.h>
#include <string.h>

#ifndef Y35A_SDCC_CACHE_TRIAL_VERIFIED
#define Y35A_SDCC_CACHE_TRIAL_VERIFIED 0
#endif

namespace sdcc {

// Transfer directions for the engine. NONE: no data line use.
// RD1/RD_MULTI/WR_MULTI map onto the controller's MCI-flavoured TRANS_MODE
// bits (BIT(4)=read, BIT(5)=multi, BIT(1)=block count, BIT(2)=auto CMD12),
// matching the read-only single-block 0x10 proven on device.
enum Trans : uint16_t {
  TRANS_NONE = 0x00,
  TRANS_RD1 = 0x10,
  TRANS_RD_MULTI = 0x10 | 0x20 | 0x02 | 0x04,
  TRANS_WR_MULTI = 0x20 | 0x02 | 0x04,
};

// A CRC32 (IEEE, reflected, polynomial 0xEDB88320) over a GPT header with its
// own checksum field zeroed, and over the partition entry array.
inline uint32_t crc32(const uint8_t *p, unsigned n) {
  static uint32_t table[256];
  static bool init = false;
  if (!init) {
    for (uint32_t i = 0; i < 256; ++i) {
      uint32_t v = i;
      for (unsigned k = 0; k < 8; ++k) v = (v & 1) ? 0xEDB88320U ^ (v >> 1) : v >> 1;
      table[i] = v;
    }
    init = true;
  }
  uint32_t c = 0xffffffffU;
  for (unsigned i = 0; i < n; ++i) c = table[(c ^ p[i]) & 0xff] ^ (c >> 8);
  return ~c;
}

constexpr uint32_t kCacheSectors = 150u * 1024 * 1024 / 512;
constexpr uint32_t kTrialCardSectors = 30535680u;
static_assert(kCacheSectors == 307200u, "the trial covers exactly 150 MiB");

struct CacheTrialEvidence {
  uint16_t rca = 0;
  uint32_t finalOcr = 0;  // optional original R3, zero if unavailable on warm handoff
  bool approved = false;
  bool backupVerified = false;
  bool auditGreen = false;
  uint32_t first = 0;
  uint32_t last = 0;
  uint8_t typeGuid[16] = {};
  uint8_t digest[32] = {};  // SHA256(current 150 MiB || proposed first 4 KiB)
};

// Store window math for the persistent Data overlay (SPEC 3.7): writes
// outside the approved partition window are refused before touching the bus.
struct StoreWindow {
  uint32_t first = 0, last = 0;  // inclusive sector range (cache partition)
  bool enabled = false;          // set only with user approval (SPEC Phase 2)
  bool valid() const { return enabled && first <= last; }
  bool contains(uint32_t start, unsigned count) const {
    return valid() && start >= first && count > 0 &&
           uint64_t(start) + count - 1 <= last;
  }
};

// A partition located by label in the verified GPT entry array, with its
// inclusive sector range and 16-byte type GUID (PersistStore.h consumer).
struct StorePartition {
  uint32_t first = 0, last = 0;
  uint8_t typeGuid[16] = {};
};

} // namespace sdcc

template <class IO> class SdciController {
  IO &io;
  uint32_t capacity = 0;
  uint16_t rca = 0;
  bool ready = false;

 private:
  friend class NativeSdcc;
  static constexpr bool kCacheProtocolVerified = Y35A_SDCC_CACHE_TRIAL_VERIFIED == 1;
  static constexpr unsigned kFlushCache = 32;
  static constexpr unsigned kCacheCtrl = 33;
  static constexpr unsigned kExtCsdRev = 192;
  static constexpr unsigned kCacheSize = 249;  // LE32 at EXT_CSD[249..252]
  static constexpr uint32_t kCmdSetNormal = 0x01u;
  static constexpr uint32_t kFlushArg =
      (3u << 24) | (kFlushCache << 16) | (1u << 8) | kCmdSetNormal;
  static_assert(kFlushArg == 0x03200101u, "CMD6 FLUSH_CACHE requires CMD_SET_NORMAL");
  bool flushPending = false;
  // Sticky through CMD12, session teardown and subsequent proof failures.
  // Only the trial owner can consume this controller's single write.
  bool cacheWriteIssued = false;
  // Only the controller can establish this snapshot. A zero RCA means
  // unproven, including while the initial read-only scan is in progress.
  struct CacheLbaProof {
    uint16_t rca = 0;
    sdcc::StorePartition cache;
    uint32_t primaryCrc = 0, backupCrc = 0;
    uint8_t diskGuid[16] = {};
    uint8_t partitionGuid[16] = {};

    bool matches(const CacheLbaProof &other) const {
      return rca == other.rca && primaryCrc == other.primaryCrc && backupCrc == other.backupCrc &&
             cache.first == other.cache.first && cache.last == other.cache.last &&
             !memcmp(cache.typeGuid, other.cache.typeGuid, sizeof(cache.typeGuid)) &&
             !memcmp(diskGuid, other.diskGuid, sizeof(diskGuid)) &&
             !memcmp(partitionGuid, other.partitionGuid, sizeof(partitionGuid));
    }
  } cacheProof;
  struct CacheScan {
    CacheLbaProof sample;
    uint8_t sector[512];  // reuse the EXT_CSD buffer for the backup GPT
    // An independently mounted child can exclude aliases without arming a trial.
    const CacheLbaProof *mountPin = nullptr;
    uint32_t firstUsable = 0, lastUsable = 0;
  };
  sdcc::StoreWindow cachePage;  // populated only by a CRC-verified cache lookup

  using TickSource = uint64_t (*)();
  TickSource cacheNow = nullptr;
  uint64_t cacheTimeout = 0;
  sdcc::CacheTrialEvidence cacheEvidence{};

  void resetCacheSession() {
    closeCachePage();
    cacheProof = CacheLbaProof{};
    cacheEvidence = sdcc::CacheTrialEvidence{};
    cacheNow = nullptr;
    cacheTimeout = 0;
  }

  bool matchesUserArea(const uint8_t *ext) const {
    if (!ext || (ext[179] & 7u) || ext[61] != 0) return false;  // user area, 512 B sectors
    const uint32_t sectors = u32(ext + 212);
    return sectors > 0x400000u &&  // strictly above 2 GiB at 512 bytes per sector
           sectors == sdcc::kTrialCardSectors && sectors == capacity;
  }

  static bool canFlushCache(const uint8_t *ext) {
    return ext && ext[kExtCsdRev] >= 6 && u32(ext + kCacheSize) != 0 && (ext[kCacheCtrl] & 1u);
  }

  bool cacheSessionValid() const {
    const auto &p = cacheEvidence;
    const auto &target = cacheProof.cache;
    const uint8_t empty[16] = {};
    // A supplied R3 must agree (ready, sector mode). It cannot skip the proof.
    return kCacheProtocolVerified && p.approved && p.backupVerified && p.auditGreen &&
           ready && rca && rca == p.rca && rca == cacheProof.rca &&
           capacity == sdcc::kTrialCardSectors && cacheNow && cacheTimeout &&
           (!p.finalOcr || (p.finalOcr & 0xe0000000u) == 0xc0000000u) &&
           p.first && p.last >= p.first && p.last < capacity &&
           uint64_t(p.last) - p.first + 1 == sdcc::kCacheSectors &&
           p.first == target.first && p.last == target.last &&
           memcmp(p.typeGuid, empty, sizeof(empty)) != 0 &&
           !memcmp(p.typeGuid, target.typeGuid, sizeof(p.typeGuid));
  }

  using TakeApproval = bool (*)(uint16_t, sdcc::CacheTrialEvidence *);
  void bindCacheSession(TakeApproval takeApproval, const uint8_t *ext,
                        uint64_t timeout, TickSource now) {
    resetCacheSession();
    if (!kCacheProtocolVerified || !ready || !rca || !matchesUserArea(ext)) return;
    cacheNow = now;
    cacheTimeout = timeout;
    // Prove the live mapping before asking for independent authorization.
    // Never let a callback populate the proof or retain the bound evidence.
    sdcc::CacheTrialEvidence approval{};
    if (proveCacheAddressing() && takeApproval && takeApproval(rca, &approval)) {
      cacheEvidence = approval;
    }
    if (!cacheSessionValid()) resetCacheSession();
  }

  struct Deadline {
    uint64_t last;
    uint64_t end;
    TickSource now;  // child uses milliseconds, trial uses absolute ticks
  };
  // A clock that stops advancing must not hold the controller gate forever.
  static constexpr unsigned kMaxTimedPolls = 30000u * 1000u / 10u;  // 10 us delay

  bool beginDeadline(Deadline &d) {
    // The first timed CMD13 precedes the proof. CMD25 and CMD6 separately
    // require the completed proof before they can reach the command register.
    if (!kCacheProtocolVerified || !ready || !rca || !cacheNow || !cacheTimeout) {
      error = 12; return false;
    }
    d.now = cacheNow;
    d.last = d.now();
    if (cacheTimeout > UINT64_MAX - d.last) { error = 10; return false; }
    d.end = d.last + cacheTimeout;
    return true;
  }

  bool inTime(Deadline &d) {
    const uint64_t now = d.now();
    if (now < d.last || now >= d.end) { error = 10; return false; }
    d.last = now;
    return true;
  }

  // The timed CMD6/CMD13 path must not fall back to the fixed-count idle,
  // command-complete or DAT loops. Check time again after the MMIO sample.
  bool waitCacheEvent(Deadline &d, bool commandComplete) {
    constexpr uint32_t kHostErrors = 0xffff8000u;
    constexpr uint32_t kBusy = 0x1fu;  // CMD/DAT inhibit, DAT active, write/read active
    for (unsigned i = 0; i < kMaxTimedPolls && inTime(d); ++i) {
      status = io.read32(0x30);
      if (status & kHostErrors) { error = 5; return false; }
      if (commandComplete ? (status & 1u) : !(io.read32(0x24) & kBusy)) return inTime(d);
      io.delay();  // pacing only
    }
    error = 10;
    return false;
  }

  void closeCachePage() {
    writesEnabled = false;
    cachePage = sdcc::StoreWindow{};
    flushPending = false;
  }
  bool armCachePage(uint32_t approvedFirst) {
    if (!cacheSessionValid() || approvedFirst != cacheEvidence.first ||
        cachePage.first != approvedFirst || cachePage.last >= capacity ||
        uint64_t(approvedFirst) + 7 != cachePage.last) {
      closeCachePage();
      return false;
    }
    cachePage.enabled = true;
    writesEnabled = true;
    return true;
  }

  bool waitForTran(bool allowProgramming, Deadline &d) {
    constexpr uint32_t kTranReady = (4u << 9) | (1u << 8);
    constexpr uint32_t kProgramming = 7u << 9;
    for (unsigned i = 0; i < kMaxTimedPolls && inTime(d); ++i) {
      if (!runCommand(13, uint32_t(rca) << 16, sdcc::TRANS_NONE, nullptr, 1, &d)) return false;
      if (!inTime(d)) return false;  // a late TRAN is still a timeout
      const uint32_t cs = response;
      if (cs == kTranReady) return true;
      if (!allowProgramming || cs != kProgramming) {
        error = (cs & 0x80u) ? 11 : 5;
        return false;
      }
      io.delay();
    }
    error = 10;
    return false;
  }

  bool checkWriteTran(bool allowProgramming) {
    Deadline d;
    return beginDeadline(d) && waitForTran(allowProgramming, d);
  }

  // The only commands in the proof are CMD13, CMD8 and single-sector CMD17.
  // Bind before publication. Repeat under the gate, including after consuming
  // the one-page grant and before issuing CMD25. Never synthesize or replay CMD1.
  bool proveCacheAddressing(bool forWrite = false) {
    closeCachePage();
    if (!checkWriteTran(false)) return false;
    CacheScan scan;
    uint8_t *ext = scan.sector;
    if (!command(8, 0, sdcc::TRANS_RD1, ext, 1)) return false;
    if (!matchesUserArea(ext)) { error = 8; return false; }
    // Stage 1 requires an actual FLUSH_CACHE. Never enable a disabled cache
    // or accept a write for which we cannot issue the required barrier.
    if (forWrite && !canFlushCache(ext)) {
      error = 12; return false;
    }
    if (!scanGpt("cache", &scan.sample.cache, &scan) || !checkWriteTran(false)) return false;
    scan.sample.rca = rca;
    if (cacheProof.rca && !cacheProof.matches(scan.sample)) { error = 14; return false; }
    cacheProof = scan.sample;
    return true;
  }

  bool waitStatus(uint32_t mask, Deadline *budget = nullptr) {
    for (unsigned i = 0; i < 50000; ++i) {
      if (budget && !inTime(*budget)) return false;
      status = io.read32(0x30);
      if (status & 0xffff8000U) { error = 2; return false; }
      if ((status & mask) == mask) return !budget || inTime(*budget);
      io.delay();
    }
    error = 1; return false;
  }
  bool idle() {
    for (unsigned i = 0; i < 50000; ++i) {
      if (!(io.read32(0x24) & 3)) return true;
      io.delay();
    }
    error = 3; return false;
  }
  // DAT-line release after a busy (R1B / program) operation: PRESENT bit 3.
  bool waitDatRelease() {
    for (unsigned i = 0; i < 50000; ++i) {
      if (!(io.read32(0x24) & (1U << 3))) return true;
      io.delay();
    }
    error = 10; return false;
  }

 public:
  unsigned error = 0, lastCommand = 0;
  uint32_t status = 0, response = 0;
  bool writesEnabled = false;  // Phase 1 ships with writes refused (error 12).

 public:
  explicit SdciController(IO &port) : io(port) {}

  // Validate before narrowing or writing any command registers. Pair opcodes
  // with their only legal direction, including no-data and single-block cases.
  bool command(unsigned index, uint64_t argument, sdcc::Trans trans,
               uint8_t *data, uint64_t blocks) {
    return runCommand(index, argument, trans, data, blocks, nullptr);
  }

 private:
  bool runCommand(unsigned index, uint64_t argument, sdcc::Trans trans,
                  uint8_t *data, uint64_t blocks, Deadline *budget,
                  const sdcc::StoreWindow *child = nullptr) {
    if (!ready && !(index == 5 || index == 7 || index == 8)) { error = 4; return false; }
    // Sleep/wake or re-selection ends the attested card session.
    if (index == 5 || index == 7) resetCacheSession();
    const bool write = index == 24 || index == 25 || trans == sdcc::TRANS_WR_MULTI;
    if (argument > UINT32_MAX || !blocks || blocks > 65535 ||
        (trans != sdcc::TRANS_NONE) != (data != nullptr)) {
      if (write) closeCachePage();
      error = 4; return false;
    }
    if (child) {
      // Only the private v2 callbacks supply this window. Public command(),
      // writeSectors() and the one-shot trial never receive it.
      const bool transfer = (index == 25 && trans == sdcc::TRANS_WR_MULTI) ||
                            (index == 18 && trans == sdcc::TRANS_RD_MULTI);
      const bool flush = index == 6 && argument == kFlushArg &&
                         trans == sdcc::TRANS_NONE && blocks == 1;
      if (!budget || !ready || cacheSessionValid() || writesEnabled || cacheWriteIssued ||
          flushPending || !child->valid() || child->last >= capacity ||
          !(flush || (transfer && child->contains(static_cast<uint32_t>(argument),
                                                  static_cast<unsigned>(blocks))))) {
        error = 12; return false;
      }
    } else if (write) {
      // Only the complete first page, in one command. The source of this
      // absolute limit is the verified GPT, never the requested LBA or count.
      const bool allowed = index == 25 && trans == sdcc::TRANS_WR_MULTI &&
                           writesAllowed() && argument == cachePage.first && blocks == 8 &&
                           cachePage.contains(static_cast<uint32_t>(argument), 8) &&
                           argument + 8 <= capacity;
      closeCachePage();  // consume the grant before any polling or data I/O
      if (!allowed) { error = 12; return false; }
      if (!proveCacheAddressing(true)) {
        resetCacheSession(); ready = false; return false;
      }
    } else if (index == 6) {
      const bool pending = flushPending;
      flushPending = false;
      if (!budget || !pending || !cacheSessionValid() || argument != kFlushArg ||
          trans != sdcc::TRANS_NONE || blocks != 1) { error = 12; return false; }
    } else if (index == 8 || index == 17) {
      if (trans != sdcc::TRANS_RD1 || blocks != 1) { error = 4; return false; }
    } else if (index == 18) {
      if (trans != sdcc::TRANS_RD_MULTI) { error = 4; return false; }
    } else if ((index != 5 && index != 7 && index != 12 && index != 13) ||
               trans != sdcc::TRANS_NONE || blocks != 1) { error = 4; return false; }
    error = 0; lastCommand = index;
    if (budget ? !waitCacheEvent(*budget, false) : !idle()) return false;
    io.write32(0x30, 0xffffffffU);
    io.write8(0x2e, 0xe);
    if (data) {
      io.write32(0x04, (static_cast<uint32_t>(blocks) << 16) | 512);  // BLKSIZE:0x04 BLKCNT:0x06
      // Match LK's read-side DLL policy, preserving its tuned phase.
      io.write32(0x100, (io.read32(0x100) | (1U << 17)) & ~(1U << 19));
    }
    io.write32(0x08, static_cast<uint32_t>(argument));
    io.write16(0x0c, static_cast<uint16_t>(trans));
    if (budget && !inTime(*budget)) return false;
    // Command register encodings are byte-identical to the device-proven
    // read-only path: 0x1b for no-data R1/R1B (index<<8 | busy-response 0b11
    // | CRC 0x8 | idx 0x10) and 0x3a when a PIO data phase follows (0x20).
    if (index == 25 && !child) cacheWriteIssued = true;
    io.write16(0x0e, static_cast<uint16_t>((index << 8) | (data ? 0x3a : 0x1b)));
    if (budget ? !waitCacheEvent(*budget, true) : !waitStatus(1)) return false;
    response = io.read32(0x10);
    io.write32(0x30, 1);
    // The CMD13 wait validates the entire response. Fail closed on extra
    // flags in the immediate write and switch responses as well.
    if ((index == 25 || index == 6) && (response & ~0x1f00u)) { error = 5; return false; }
    if (index != 13 && (response & 0xfdffa080U)) { error = 5; return false; }
    if (data) {
      if (trans == sdcc::TRANS_WR_MULTI) {
        for (unsigned block = 0; block < blocks; ++block) {
          if (!waitStatus(0x10, budget) || !(io.read32(0x24) & (1u << 10))) {
            if (!child) recover(index);
            if (!error) error = 6;
            return false;
          }
          io.write32(0x30, 0x10);  // acknowledge this block's Buffer Write Ready
          for (unsigned i = 0; i < 512; i += 4) io.write32(0x20, u32(data + block * 512 + i));
        }
      } else {
        // Buffer Read Ready grants one block, including ordinary rootfs reads.
        // Re-poll and acknowledge every CMD18 block before touching the FIFO.
        const bool perBlock = index == 18;
        const unsigned bytes = static_cast<unsigned>(blocks) * 512;
        const unsigned unit = perBlock ? 512 : bytes;
        for (unsigned pos = 0; pos < bytes; pos += unit) {
          if (!waitStatus(0x20, budget)) {
            if (!child) recover(index);
            return false;
          }
          if (!(io.read32(0x24) & (1U << 11))) {
            if (!child) recover(index);
            error = 6;
            return false;
          }
          if (perBlock) io.write32(0x30, 0x20);
          for (unsigned i = pos; i < pos + unit; i += 4) {
            const uint32_t value = io.read32(0x20);
            for (unsigned b = 0; b < 4; ++b) data[i + b] = static_cast<uint8_t>(value >> (8 * b));
          }
        }
        if (!perBlock) io.write32(0x30, 0x20);
      }
      // On a child failure quarantine the controller at the caller. Never
      // start an untimed recovery command past the child's absolute deadline.
      if (!waitStatus(2, budget)) {
        if (!child) recover(index);
        return false;
      }
      io.write32(0x30, 2);
      if (status & 0x100) {  // auto-CMD12 error
        if (!child) recover(index);
        return false;
      }
      if (!budget && !waitDatRelease()) { recover(index); return false; }
    }
    if (budget) return waitCacheEvent(*budget, false);  // includes R1b DAT release
    if (!idle()) return false;
    if (index != 25) return true;
    if (!checkWriteTran(true)) { ready = false; return false; }
    // Only this successful, programmed CMD25 may request one FLUSH_CACHE.
    flushPending = true;
    const bool flushed = switchExtCsd(3, kFlushCache, 1);
    flushPending = false;
    if (!flushed) ready = false;
    return flushed;
  }

 public:

  // Abort an unfinished data transfer (CMD12, R1B, no data phase).
  void recover(unsigned failedIndex) {
    if (failedIndex == 18 || failedIndex == 25) {
      const unsigned savedError = error, savedCommand = lastCommand;
      const uint32_t savedStatus = status, savedResponse = response;
      bool savedReady = ready;
      command(12, 0, sdcc::TRANS_NONE, nullptr, 1);
      ready = savedReady != 0;
      // CMD12 has its own result; retain the triggering read/write failure.
      error = savedError; lastCommand = savedCommand;
      status = savedStatus; response = savedResponse;
    }
  }

  bool getCardStatus(uint32_t *out) {
    if (!command(13, uint32_t(rca) << 16, sdcc::TRANS_NONE, nullptr, 1)) return false;
    *out = response;
    return true;
  }

  // CMD6 WRITE_BYTE for FLUSH_CACHE only, with CMD_SET_NORMAL in bits [2:0].
  // Linux v6.12 uses CACHE_FLUSH_TIMEOUT_MS (30,000 ms) for flush busy.
  // A single deadline covers CMD6, R1b, DAT release and every nested CMD13.
  bool switchExtCsd(unsigned access, unsigned index, unsigned value) {
    if (!flushPending || access != 3 || index != kFlushCache || value != 1) {
      flushPending = false;
      error = 12; return false;
    }
    Deadline d;
    return beginDeadline(d) &&
           runCommand(6, kFlushArg, sdcc::TRANS_NONE, nullptr, 1, &d) && waitForTran(true, d);
  }

  bool resume(uint16_t address, uint8_t *extCsd) {
    resetCacheSession();  // a new resume must provide fresh addressing evidence
    ready = false; capacity = 0; rca = address;
    if (!address || !extCsd) { error = 4; return false; }
    io.enableHostMode();
    // The bootloader owns regulator, clocks and tuning. Refuse an absent clock
    // or power supply rather than silently assuming a usable handoff.
    if ((io.read16(0x2c) & 7) != 7 || !(io.read8(0x29) & 1)) { error = 7; return false; }
    io.write32(0x38, 0);  // Poll only, no CPU interrupt signal.
    io.write32(0x34, 0x03ff0033U);
    if (!command(5, uint32_t(address) << 16, sdcc::TRANS_NONE, nullptr, 1) ||
        !command(7, uint32_t(address) << 16, sdcc::TRANS_NONE, nullptr, 1) ||
        !command(8, 0, sdcc::TRANS_RD1, extCsd, 1)) return false;
    // Do not expose boot partitions or RPMB as the user area.
    if (extCsd[179] & 7) { error = 8; return false; }
    capacity = uint32_t(extCsd[212]) | uint32_t(extCsd[213]) << 8 |
               uint32_t(extCsd[214]) << 16 | uint32_t(extCsd[215]) << 24;
    if (!capacity) { error = 9; return false; }
    ready = true; return true;
  }

  uint32_t sectors() const { return capacity; }
  bool readyForStore() const { return ready; }
  bool writesAllowed() const {
    return !cacheWriteIssued && cacheSessionValid() && writesEnabled &&
           cachePage.enabled && cachePage.valid() &&
           cachePage.first == cacheEvidence.first && uint64_t(cachePage.first) + 7 == cachePage.last;
  }

  bool read(uint32_t sector, uint8_t *data) {
    if (!ready || !data || sector >= capacity) { error = 4; return false; }
    if (command(17, sector, sdcc::TRANS_RD1, data, 1)) return true;
    ready = false;  // No retry against a controller left in an unknown state.
    return false;
  }
  bool readSectors(uint32_t start, unsigned count, uint8_t *data) {
    if (!ready || !data || !count ||
        uint64_t(start) + count > capacity) { error = 4; return false; }
    while (count) {
      unsigned chunk = count > 65535 ? 65535 : count;
      if (!command(18, start, sdcc::TRANS_RD_MULTI, data, chunk)) {
        ready = false; return false;
      }
      start += chunk; data += chunk * 512; count -= chunk;
    }
    return true;
  }
  bool writeSectors(uint64_t start, uint64_t count, const uint8_t *data) {
    // Never split an oversized request into a permissible prefix and a tail.
    if (!writesAllowed() || !data || start != cachePage.first || count != 8) {
      closeCachePage(); error = 12; return false;
    }
    if (command(25, start, sdcc::TRANS_WR_MULTI, const_cast<uint8_t *>(data), count)) return true;
    ready = false;  // an issued write may already have reached the medium
    return false;
  }

  // GPT sanity for the store window (SPEC 3.7 gpt_check): protective MBR
  // signature at LBA0, header + entry-array CRC32 at LBA1.
  bool gptCheck() { return scanGpt(nullptr, nullptr); }

  bool findPartition(const char *name, uint32_t *first, uint32_t *last,
                     uint8_t typeGuid[16]) {
    if (!name || !*name || !first || !last || !typeGuid) return false;
    sdcc::StorePartition hit;
    if (!strcmp(name, "cache") && cacheSessionValid()) {
      if (!proveCacheAddressing()) { resetCacheSession(); return false; }
      hit = cacheProof.cache;
      cachePage.first = hit.first;
      cachePage.last = hit.first + 7;  // disarmed until the approved page is ready
    } else if (!scanGpt(name, &hit)) return false;
    *first = hit.first;
    *last = hit.last;
    memcpy(typeGuid, hit.typeGuid, 16);
    return true;
  }

 private:
  bool readGptHeader(uint32_t lba, uint8_t *sector, uint32_t &stored) {
    if (!read(lba, sector)) return false;
    const uint32_t headerSize = u32(sector + 12);
    if (memcmp(sector, "EFI PART", 8) || headerSize < 92 || headerSize > 512) {
      error = 13; return false;
    }
    stored = u32(sector + 16);
    sector[16] = sector[17] = sector[18] = sector[19] = 0;
    if (sdcc::crc32(sector, headerSize) != stored) { error = 13; return false; }
    return true;
  }

  // The only permitted header differences are the two CRCs (already
  // checked and zeroed), reciprocal self/alternate LBAs and array locations.
  bool checkGptMirror(const uint8_t *primary, uint8_t *backup, unsigned total,
                      CacheLbaProof &proof, uint32_t &backupArray) {
    const uint32_t end = capacity - 1;  // matchesUserArea pinned SEC_CNT
    if (!readGptHeader(end, backup, proof.backupCrc)) return false;
    const uint8_t empty[16] = {};
    const uint64_t array = u64(backup + 72);
    if (u64(primary + 24) != 1 || u64(primary + 32) != end ||
        u64(backup + 24) != end || u64(backup + 32) != 1 ||
        memcmp(primary, backup, 24) ||
        memcmp(primary + 40, backup + 40, 32) ||  // usable range and disk GUID
        !memcmp(primary + 56, empty, 16) ||
        memcmp(primary + 80, backup + 80, u32(primary + 12) - 80) ||
        array <= u64(primary + 48) || array >= end || array + (total + 511) / 512 > end) {
      error = 13; return false;
    }
    memcpy(proof.diskGuid, primary + 56, 16);
    backupArray = static_cast<uint32_t>(array);
    return true;
  }

  bool aliasesCache(const uint8_t *entry, uint32_t first, uint32_t last,
                    const CacheLbaProof *pin) const {
    // A NUL-terminated cache label with a dirty tail failed the strict match.
    const uint8_t cacheName[12] = {'c', 0, 'a', 0, 'c', 0, 'h', 0, 'e', 0, 0, 0};
    if (!memcmp(entry + 56, cacheName, sizeof(cacheName))) return true;
    // All scans after binding know the target even for entries before it.
    if (!pin && cacheProof.rca) pin = &cacheProof;
    if (!pin) return false;
    return (first <= pin->cache.last && last >= pin->cache.first) ||
           !memcmp(entry + 16, pin->partitionGuid, 16);
  }

  // A trial compares every declared array byte as it streams. The two
  // arrays then share one CRC calculation and one exact-name/overlap scan.
  bool scanGpt(const char *name, sdcc::StorePartition *hit, CacheScan *scan = nullptr) {
    closeCachePage();
    uint8_t sector[512];
    if (!read(0, sector)) return false;
    if (sector[510] != 0x55 || sector[511] != 0xAA) { error = 13; return false; }
    uint32_t stored = 0;
    if (!readGptHeader(1, sector, stored)) return false;
    // GPT layout: 72=PartitionEntryArrayLBA, 80=NumberOfEntries,
    // 84=SizeOfEntry, 88=PartitionEntryArrayCRC32.
    uint32_t arrayLba = u32(sector + 72);
    uint32_t numEntries = u32(sector + 80);
    uint32_t sizeEntry = u32(sector + 84);
    uint32_t arrayCrc = u32(sector + 88);
    if (numEntries == 0 || sizeEntry < 128 || sizeEntry > 512 ||
        uint64_t(numEntries) * sizeEntry > 16u * 1024 * 1024) { error = 13; return false; }
    const unsigned total = numEntries * sizeEntry;
    const uint64_t arrayEnd = uint64_t(arrayLba) + (total + 511) / 512;
    if (u32(sector + 76) || arrayLba < 2 || arrayEnd > capacity) { error = 13; return false; }
    const uint32_t firstUsable = u32(sector + 40), lastUsable = u32(sector + 48);
    if (name && (512 % sizeEntry || u32(sector + 44) || u32(sector + 52) ||
                 firstUsable < arrayEnd || firstUsable > lastUsable || lastUsable >= capacity)) {
      error = 14; return false;
    }
    uint32_t backupArray = 0;
    if (scan) {
      scan->sample.primaryCrc = stored;
      if (!checkGptMirror(sector, scan->sector, total, scan->sample, backupArray)) return false;
      scan->firstUsable = firstUsable;
      scan->lastUsable = lastUsable;
    }
    bool found = false;
    uint32_t acc = 0xffffffffU;
    // CRC over the whole entry array, streaming sector by sector.
    for (unsigned done = 0; done < total; done += 512) {
      uint32_t lba = arrayLba + done / 512;
      if (!read(lba, sector)) return false;
      unsigned take = total - done < 512 ? total - done : 512;
      if (scan) {
        if (!read(backupArray + done / 512, scan->sector)) return false;
        if (memcmp(sector, scan->sector, take)) { error = 13; return false; }
      }
      if (name) {
        for (unsigned i = 0; i < take; i += sizeEntry) {
          const uint8_t *entry = sector + i;
          const uint32_t first = u32(entry + 32), last = u32(entry + 40);
          const uint8_t empty[16] = {};
          const bool used = memcmp(entry, empty, 16) != 0;
          const bool wide = u32(entry + 36) || u32(entry + 44);
          if (!entryNameIs(entry, name)) {
            if (scan && used &&
                (wide || first > last || aliasesCache(entry, first, last, scan->mountPin))) {
              error = 14; return false;
            }
            continue;
          }
          if (found || !used || wide ||
              first < firstUsable || first > last || last > lastUsable) {
            error = 14; return false;
          }
          if (scan) {
            if (!memcmp(entry + 16, empty, 16) || uint64_t(last) - first + 1 != sdcc::kCacheSectors) {
              error = 14; return false;
            }
            memcpy(scan->sample.partitionGuid, entry + 16, 16);
          }
          found = true;
          hit->first = first;
          hit->last = last;
          memcpy(hit->typeGuid, entry, 16);
        }
      }
      for (unsigned i = 0; i < take; ++i) {
        acc ^= sector[i];
        for (unsigned k = 0; k < 8; ++k) acc = (acc >> 1) ^ ((acc & 1u) ? 0xEDB88320U : 0u);
      }
    }
    if ((~acc) != arrayCrc) { error = 13; return false; }
    if (name && !found) { error = 14; return false; }
    return true;
  }

  static uint32_t u32(const uint8_t *p) {
    return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24;
  }
  static uint64_t u64(const uint8_t *p) {
    return uint64_t(u32(p)) | (uint64_t(u32(p + 4)) << 32);
  }
  // At most 36 UTF-16LE code units, even if the field lacks a terminator.
  static bool entryNameIs(const uint8_t *entry, const char *name) {
    for (unsigned i = 0; i < 36; ++i) {
      if (entry[57 + 2 * i] || entry[56 + 2 * i] != static_cast<uint8_t>(name[i])) return false;
      if (!name[i]) {
        for (unsigned j = i + 1; j < 36; ++j) {
          if (entry[56 + 2 * j] || entry[57 + 2 * j]) return false;
        }
        return true;
      }
    }
    return !name[36];
  }
};

#endif
