// SPDX-License-Identifier: BSD-2-Clause-Patent
// NativeSdcc — IOBlockStorageDevice over the MSM8916 sdhc1 (eMMC) controller,
// resuming the lk2nd-configured card (SPEC.md §3, Phase 1: resume + read +
// publish, write-refusing). The register transport is SdciCore.h's template,
// the identical code exercised by Test/sdcc_host.cpp under ASan/UBSan.
#include <IOKit/IODeviceMemory.h>
#include <IOKit/IOLib.h>
#include <IOKit/storage/IOBlockStorageDevice.h>
#include <libkern/c++/OSData.h>
#include <libkern/crypto/sha2.h>
#include <libkern/libkern.h>
#include <kern/clock.h>
#include <mach/mach_time.h>
#if !defined(__arm64__) && !defined(__aarch64__)
#include <pexpert/arm/boot.h>
#endif
#include <pexpert/pexpert.h>

#include "PersistStore.h"
#include "SdciCore.h"
#include "y35a_sdcc_cache_subdev_v1.h"

#ifndef Y35A_SDCC_CACHE_RESTORE_ALLOWED
#define Y35A_SDCC_CACHE_RESTORE_ALLOWED 0
#endif
#if Y35A_SDCC_CACHE_RESTORE_ALLOWED != 0 && Y35A_SDCC_CACHE_RESTORE_ALLOWED != 1
#error "Y35A_SDCC_CACHE_RESTORE_ALLOWED must be 0 or 1"
#endif

// Boot-time checkpoints (read via the proven fastboot staging / GDB observer
// path, same discipline as native_virtio_*): each records one SPEC §4 Phase 1
// acceptance item without perturbing control flow.
extern "C" {
volatile uint32_t native_sdcc_probe_bound = 0;      // compatible matched the sdhc1 nub
volatile uint32_t native_sdcc_started = 0;          // start() reached publication
volatile uint32_t native_sdcc_ready = 0;            // resume + EXT_CSD sane
volatile uint32_t native_sdcc_resume_error = 0;     // SdciCore error code on failure
volatile uint32_t native_sdcc_gpt_ok = 0;           // gptCheck() verdict
volatile uint32_t native_sdcc_read_requests = 0;
volatile uint32_t native_sdcc_read_failures = 0;
volatile uint64_t native_sdcc_capacity = 0;         // sectors from EXT_CSD[215..212]
volatile uint64_t native_sdcc_sectors_read = 0;
volatile uint32_t native_sdcc_store_attached = 0;   // transport attached to the store contract
unsigned char native_sdcc_first_sector_sha256[32] = {};
// Stage cursor, mirrored to TMARK slot 0xF6 on XNU_NATIVE_SDCC (4K-page) builds. Bits:
// 0 probe matched, 1 MMIO mapped, 2 card.resume ok, 3 gptCheck ok,
// 4 first sector read ok, 5 registerService reached; [15:8] SdciCore error.
volatile uint64_t native_sdcc_stage = 0;
void native_sdcc_read_checkpoint(void *device) {
  __asm__ volatile("" : : "r"(device) : "memory");
}
#if defined(XNU_NATIVE_SDCC) && XNU_NATIVE_SDCC && !defined(__ARM_16K_PG__)
extern vm_offset_t gPanicBase;  // pexpert/arm/pe_init.c, statically linked kernel
#endif
}

namespace {
constexpr uint64_t kStageProbe = 1u << 0, kStageMmio = 1u << 1, kStageResume = 1u << 2,
                   kStageGpt = 1u << 3, kStageFirstRead = 1u << 4, kStageReady = 1u << 5;
// Overwrite semantics: the slot always holds the full cumulative cursor.
inline void sdccStage(uint64_t bits, unsigned error = 0) {
  uint64_t v = native_sdcc_stage | bits;
  if (error) v = (v & ~0xff00ULL) | (uint64_t(error & 0xff) << 8);
  native_sdcc_stage = v;
#if defined(XNU_NATIVE_SDCC) && XNU_NATIVE_SDCC && !defined(__ARM_16K_PG__)
  if (gPanicBase != 0)
    *reinterpret_cast<volatile uint64_t *>(static_cast<uintptr_t>(gPanicBase + 0xF000ULL + 8ULL * 0xF6)) = v;
#endif
}
}

namespace {
constexpr unsigned kTransferBytes = 65536;   // same staging budget as VirtioBlock
constexpr uint16_t kHandoffRca = 2;          // lk2nd's assigned RCA (probe-proven; SPEC Q1: adopt)
inline void writeBarrier() { __asm__ volatile("dsb oshst" ::: "memory"); }
}

// Kernel IO shim for SdciController: hc window is index 0, core window index 1
// (ADT reg order hc,core per SPEC §3.4 — do not reorder). Inhibited-cache
// mapping, writes posted behind dsb oshst exactly like NativeVirtioBlock.
class SdccPorts {
 public:
  uintptr_t hc = 0, core = 0;
  uint32_t read32(unsigned r) const { return *reinterpret_cast<volatile uint32_t *>(hc + r); }
  uint16_t read16(unsigned r) const { return *reinterpret_cast<volatile uint16_t *>(hc + r); }
  uint8_t read8(unsigned r) const { return *reinterpret_cast<volatile uint8_t *>(hc + r); }
  void write32(unsigned r, uint32_t v) { *reinterpret_cast<volatile uint32_t *>(hc + r) = v; writeBarrier(); }
  void write16(unsigned r, uint16_t v) { *reinterpret_cast<volatile uint16_t *>(hc + r) = v; writeBarrier(); }
  void write8(unsigned r, uint8_t v) { *reinterpret_cast<volatile uint8_t *>(hc + r) = v; writeBarrier(); }
  uint32_t coreRead32(unsigned r) const { return *reinterpret_cast<volatile uint32_t *>(core + r); }
  void coreWrite32(unsigned r, uint32_t v) { *reinterpret_cast<volatile uint32_t *>(core + r) = v; writeBarrier(); }
  void delay() { IODelay(10); }  // ~10 us, matching the probe's 192 cntpct ticks at 19.2 MHz

  // The device-proven preserve-restore across the HC_MODE boundary
  // (scripts/y35a/emmc_probe.cpp enableHostMode, run 2026-11-04: state 3,
  // 34/34 sectors). Enabling host mode resets power/SDCLK/DLL unless restored.
  // Deviation from the RAM probe, deliberate and SPEC-mandated (§2.1): the
  // probe's DLL_CONFIG_2 read/write at 0x1b4 lies OUTSIDE both DT windows
  // (hc ends 0x7824a1c); in a mapped kernel context it would abort. That
  // access was a same-value read-modify-write, so skipping it is equivalent.
  void enableHostMode() {
    uint8_t host = read8(0x28), power = read8(0x29);
    uint16_t clock = read16(0x2c), host2 = read16(0x3e);
    uint32_t dll = read32(0x100), vendor = read32(0x10c);
    coreWrite32(0x78, coreRead32(0x78) | 1);        // HC_MODE select
    write32(0x38, 0);                                // no interrupt signalling yet
    write16(0x2c, static_cast<uint16_t>(clock & ~4U));  // drop SDCLK across the boundary
    write32(0x10c, vendor);
    write8(0x28, host); write16(0x3e, host2);
    write32(0x100, dll);
    write8(0x29, power);
    // LK's power-event acknowledgement; regulators stay as the loader set them.
    uint32_t pending = coreRead32(0xdc);
    coreWrite32(0xe4, pending);
    uint32_t ack = coreRead32(0xe8);
    if (pending & 3) ack |= 1;
    if (pending & 12) ack |= 4;
    coreWrite32(0xe8, ack);
    for (unsigned i = 0; i < 50000 && !(read16(0x2c) & 2); ++i) delay();
    write16(0x2c, clock);  // restore the loader's full clock control last
  }
};

class NativeSdcc : public IOBlockStorageDevice {
  OSDeclareDefaultStructors(NativeSdcc)
  SdccPorts ports;
  // The transport core lives inline (repo kernel-C++ precedent avoids
  // placement new; the in-class initializer binds after `ports` is default-
  // constructed, declaration order). OSMetaClass::construct runs ctors.
  SdciController<SdccPorts> card{ports};
  IOMemoryMap *hcMapping = nullptr, *coreMapping = nullptr;
  IOLock *gate = nullptr;
  uint8_t *extCsd = nullptr, *staging = nullptr;
  uint64_t capacity = 0;
  bool online = false;
  friend class NativeSdccCache;
  sdcc::CacheSubdevice cache;
  void publishCacheChild(IOService *provider);
  bool trialActive();
  bool cacheReady();
  bool cachePinCurrentLocked(const y35a_cache_v2_target &pin, y35a_cache_v2_proof *out);
  uint64_t cacheTransfer(unsigned op, uint32_t lba, uint32_t count, void *data, uint64_t end);
  bool cacheFlush(uint32_t argument, uint64_t end);
  bool cacheDat(uint64_t end);
  uint32_t cacheStatus(uint64_t end);
  sdcc::SdccStore<SdciController<SdccPorts>> store;  // Phase 2 contract surface
  IOReturn readSectors(uint64_t sector, uint32_t bytes);
 public:
  IOService *probe(IOService *provider, SInt32 *score) override;
  bool stageCacheEvidence(const sdcc::g5rw::Observations &fs);
  bool start(IOService *provider) override;
  void stop(IOService *provider) override;
  void free() override;
  IOReturn doEjectMedia() override { return kIOReturnUnsupported; }
  IOReturn doFormatMedia(UInt64) override { return kIOReturnNotWritable; }
  UInt32 doGetFormatCapacities(UInt64 *, UInt32) const override { return 0; }
  char *getVendorString() override { return const_cast<char *>("Qualcomm"); }
  char *getProductString() override { return const_cast<char *>("Y35A eMMC sdhc1"); }
  char *getRevisionString() override { return const_cast<char *>("sdci-1-resume"); }
  char *getAdditionalDeviceInfoString() override { return const_cast<char *>("MSM8916 SDHCI PIO, lk2nd handoff"); }
  IOReturn reportBlockSize(UInt64 *value) override { *value = 512; return kIOReturnSuccess; }
  IOReturn reportEjectability(bool *value) override { *value = false; return kIOReturnSuccess; }
  IOReturn reportMaxValidBlock(UInt64 *value) override { *value = capacity - 1; return kIOReturnSuccess; }
  IOReturn reportMediaState(bool *present, bool *changed) override {
    *present = online; if (changed) *changed = false; return kIOReturnSuccess;
  }
  IOReturn reportRemovability(bool *value) override { *value = false; return kIOReturnSuccess; }
  IOReturn reportWriteProtection(bool *value) override { *value = true; return kIOReturnSuccess; }
  IOReturn doSynchronizeCache() override { return online ? kIOReturnSuccess : kIOReturnNotReady; }
  IOReturn doSynchronize(UInt64, UInt64, IOOptionBits) override { return doSynchronizeCache(); }
  IOReturn getWriteCacheState(bool *value) override { *value = false; return kIOReturnSuccess; }
  IOReturn setWriteCacheState(bool) override { return kIOReturnUnsupported; }
  IOReturn doAsyncReadWrite(IOMemoryDescriptor *, UInt64, UInt64, IOStorageAttributes *, IOStorageCompletion *) override;
  // Store-contract accessors (RamBlock PersistOverlay through the C shims at
  // the bottom of this file). Units are persist::kBlock (4096 B). Every call
  // serializes on the same gate as media I/O.
  unsigned storeMode();
  int storeOpen(uint64_t blocks, uint64_t *first, const char **why);
  bool storeRead(uint64_t block, uint32_t count, void *dst);
  bool storeWrite(uint64_t block, uint32_t count, const void *src);
  bool storeSync();
  unsigned storeGptCheck();
  bool cacheTrial(uint64_t approvedFirst, const uint8_t *approvedDigest, const void *page);

 private:
#if Y35A_SDCC_CACHE_TRIAL_VERIFIED == 1
  bool configureCacheTrial(IOService *provider);
  bool checkCacheImage(uint32_t first);
  bool runCacheTrial();
#endif
};
OSDefineMetaClassAndStructors(NativeSdcc, IOBlockStorageDevice)

// One sdhc1 per supported board; the store C shims resolve through it.
static NativeSdcc *gSdccInstance = nullptr;

#if Y35A_SDCC_CACHE_TRIAL_VERIFIED == 1
namespace {
constexpr uint32_t kPageBytes = 4096;
constexpr uint32_t kCacheBytes = 157286400;
constexpr uint16_t kExt4Magic = 0xEF53;
static_assert(sdcc::kCacheSectors == 307200 && sdcc::kCacheSectors * 512 == kCacheBytes,
              "cache-orig-efff9d92.manifest.json length");
static_assert(kPageBytes == 8 * 512, "exactly one eight-sector page");

// Both independent reads in cache-orig-efff9d92.manifest.json have this SHA-256.
// 250c9efdd9f323d27c25150782dffc199c939bc6e8b2869cb9b634e77a52e8ef
// The independently issued grant and the reconstructed golden bytes must agree.
constexpr uint8_t kGoldenSha256[32] = {
    0x25, 0x0c, 0x9e, 0xfd, 0xd9, 0xf3, 0x23, 0xd2,
    0x7c, 0x25, 0x15, 0x07, 0x82, 0xdf, 0xfc, 0x19,
    0x9c, 0x93, 0x9b, 0xc6, 0xe8, 0xb2, 0x86, 0x9c,
    0xb9, 0xb6, 0x34, 0xe7, 0x7a, 0x52, 0xe8, 0xef,
};

#if Y35A_SDCC_CACHE_RESTORE_ALLOWED == 1
enum class TrialMode : uint8_t { Off = 0, Verify = 2, Restore = 3 };
#else
enum class TrialMode : uint8_t { Off = 0, Write = 1 };
#endif

// One fixed ADT property on the existing sdhc1 node. No page or pointer.
// LE32 inclusive LBAs, GPT wire GUIDs and three binary SHA-256 digests.
struct TrialGrant {
  char version[8], serial[8];
  uint8_t mode, approved, backupVerified, auditGreen;
  uint8_t first[4], last[4];
  uint8_t typeGuid[16], partitionGuid[16], diskGuid[16];
  uint8_t backupSha256[32], digest[32], originalPageSha256[32];
};
constexpr unsigned kAdtLimit = 16384;
constexpr unsigned kGrantBytes = 32 + 4 + ((sizeof(TrialGrant) + 3u) & ~3u);
static_assert(sizeof(TrialGrant) == 172 && sizeof(TrialGrant) <= 256, "Y35ASD02");
static_assert(kGrantBytes == 208 && 15776 + kGrantBytes <= kAdtLimit, "v118 ADT budget");

// Reserve sdhc1 before resume, but expose neither the store nor the C shims
// until the outcome is known. Only owner is released by free(), never state.
struct BootTrial {
  enum State : uint32_t { Idle, Loading, Staged, Running, Consumed, Rejected, Verified, Poisoned };
  NativeSdcc *owner = nullptr;
  uint32_t state = Idle;
  TrialMode mode = TrialMode::Off;
  TrialGrant grant{};
  uint8_t before[kPageBytes]{};
  uint8_t after[kPageBytes]{};

  bool willWrite() const {
#if Y35A_SDCC_CACHE_RESTORE_ALLOWED == 1
    return mode == TrialMode::Restore;
#else
    return mode == TrialMode::Write;
#endif
  }
  bool advance(State from, State to) {
    uint32_t expected = from;
    return __atomic_compare_exchange_n(&state, &expected, uint32_t(to), false,
                                       __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE);
  }
  bool poisoned() const { return __atomic_load_n(&state, __ATOMIC_ACQUIRE) == Poisoned; }
  bool claim(NativeSdcc *device) {
    NativeSdcc *empty = nullptr;
    return __atomic_compare_exchange_n(&owner, &empty, device, false,
                                       __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE) && !poisoned();
  }
  void release(NativeSdcc *device) {
    __atomic_compare_exchange_n(&owner, &device, nullptr, false, __ATOMIC_RELEASE, __ATOMIC_RELAXED);
  }
};
BootTrial trialBoot{};
} // namespace
#endif

IOService *NativeSdcc::probe(IOService *provider, SInt32 *score)
{
  // Both Y35A controllers use the same compatible. The ADT slot property is
  // the ownership discriminator: NativeSdcc owns sdhc1 only; NativeSdcard
  // owns removable sdhc2. Never let the eMMC driver probe the TF controller.
  OSData *slot = OSDynamicCast(OSData, provider->getProperty("unixnu,slot"));
  OSData *compatible = OSDynamicCast(OSData, provider->getProperty("compatible"));
  if (!slot || slot->getLength() != 4 ||
      *static_cast<const uint32_t *>(slot->getBytesNoCopy()) != 1 ||
      !compatible || compatible->getLength() != 15 ||
      memcmp(compatible->getBytesNoCopy(), "qcom,sdhci-msm", 15)) return nullptr;
  native_sdcc_probe_bound = 1;
  sdccStage(kStageProbe);
  IOLog("NativeSdcc: probe matched sdhc1 (unixnu,slot=1)\n");
  return IOBlockStorageDevice::probe(provider, score);
}

// Read-only cache-GPT print, gated by boot-arg y35a_sdcc_gpt_ro=1 (default 0:
// this whole block is unreachable, zero added card reads, zero added IOLog
// lines, zero behavior change). Source: JIM-efff9d92-gpt-cache-fields.md,
// section "v118 NativeSdcc collection point" -- Goal 5 Stage-1 PR-C
// cache-identity diagnostic. Media read-only: no unixnu,cache-grant, no
// write/restore path touched, no store.* call made.
//
// v2: the partition array is now byte-compared between the primary and
// backup GPT copies (not merely CRC-checked in isolation); any mismatch,
// including a backup array whose own recorded CRC32 was recomputed after
// tampering, rejects and prints nothing (AWS-sdcc-gpt-ro-v2-report.md).
static uint64_t cacheLba(const uint8_t *p) {
    uint64_t value = 0;
    for (unsigned i = 0; i < 8; ++i)
        value |= uint64_t(p[i]) << (8 * i);
    return value;
}

static void logCacheGpt(bool pairOK, uint64_t sectors,
                        const uint8_t *header, const uint8_t *entry) {
    if (!pairOK || sectors != 30535680 || !header || !entry) {
        IOLog("Y35A-GPT cache reject=pair-or-card\n");
        return;
    }
    const uint64_t first = cacheLba(entry + 32);
    const uint64_t last = cacheLba(entry + 40);
    if (!first || first % 8 || last >= sectors || last < first ||
        last - first != 307199) {
        IOLog("Y35A-GPT cache reject=range\n");
        return;
    }
    IOLog("Y35A-GPT cache first=%u last=%u\n", unsigned(first), unsigned(last));
    const uint8_t *guid[] = {entry, entry + 16, header + 56};
    const char *key[] = {"typeGuid", "partitionGuid", "diskGuid"};
    const char hex[] = "0123456789abcdef";
    for (unsigned i = 0; i < 3; ++i) {
        char raw[33] = {};
        for (unsigned j = 0; j < 16; ++j) {
            const uint8_t b = guid[i][j];
            raw[2 * j] = hex[b >> 4];
            raw[2 * j + 1] = hex[b & 15];
        }
        IOLog("Y35A-GPT cache %s=%s\n", key[i], raw);
    }
}

namespace {
// GPT header/entry byte offsets (UEFI 2.9 sections 5.3.2/5.3.3), decoded
// directly -- no new header dependency, same discipline as the gPanicBase
// forward declaration above. kBackupHeaderLba is the SPEC pairOK geometry
// (primary LBA 1, backup LBA 30,535,679, mutually pointing; JIM-efff9d92
// item 2).
constexpr unsigned kGptHeaderSizeOff = 12, kGptHeaderCrcOff = 16, kGptMyLbaOff = 24,
                   kGptAltLbaOff = 32, kGptLastUsableOff = 48, kGptDiskGuidOff = 56,
                   kGptEntryLbaOff = 72, kGptNumEntriesOff = 80, kGptEntrySizeOff = 84,
                   kGptTableCrcOff = 88;
constexpr unsigned kEntryNameOff = 56, kMaxEntryBytes = 128;
// v2: fixed bound on the stack snapshot used to hold the backup partition
// array for the byte-equality compare (128 entries x 128 bytes, the
// standard GPT table size); both arrays are rejected, not truncated, if
// either exceeds this.
constexpr unsigned kMaxGptTableBytes = 16384;
constexpr uint64_t kBackupHeaderLba = 30535679ULL;

inline uint32_t gptLe32(const uint8_t *p) {
  return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
}

// Streaming CRC32 (IEEE 802.3 / zip poly 0xEDB88320) -- the GPT header and
// partition-array checksum algorithm, split into init/update/final so the
// backup partition-array check below (verifyBackupTableStreaming) can run
// it sector-by-sector instead of materializing the whole table. No new
// header dependency.
inline uint32_t crc32Init() { return 0xffffffffu; }
inline uint32_t crc32Update(uint32_t crc, const uint8_t *data, uint32_t len) {
  for (uint32_t i = 0; i < len; ++i) {
    crc ^= data[i];
    for (unsigned b = 0; b < 8; ++b)
      crc = (crc >> 1) ^ (0xedb88320u & (uint32_t(0) - (crc & 1u)));
  }
  return crc;
}
inline uint32_t crc32Final(uint32_t crc) { return ~crc; }
uint32_t gptCrc32(const uint8_t *data, uint32_t len) {
  return crc32Final(crc32Update(crc32Init(), data, len));
}

bool gptHeaderValid(const uint8_t *h, uint64_t expectMyLba, uint64_t expectAltLba, uint64_t sectors) {
  if (memcmp(h, "EFI PART", 8)) return false;
  uint32_t headerSize = gptLe32(h + kGptHeaderSizeOff);
  if (headerSize < 92 || headerSize > 512) return false;
  uint8_t copy[512];
  for (unsigned i = 0; i < 512; ++i) copy[i] = h[i];
  for (unsigned i = 0; i < 4; ++i) copy[kGptHeaderCrcOff + i] = 0;
  if (gptCrc32(copy, headerSize) != gptLe32(h + kGptHeaderCrcOff)) return false;
  if (cacheLba(h + kGptMyLbaOff) != expectMyLba || cacheLba(h + kGptAltLbaOff) != expectAltLba) return false;
  if (cacheLba(h + kGptLastUsableOff) >= sectors) return false;
  return true;
}

// Boot-arg gate. Default (arg absent or 0) keeps this entire feature dark:
// the only unconditional side effect of calling sdccGptRoEnabled() is the
// boot-arg read itself -- no GPT reads, no new IOLog output, no change to
// the existing Phase 1 sequence below.
extern "C" int PE_parse_boot_argn(const char *arg_string, void *arg_ptr, int max_len);
bool sdccGptRoEnabled() {
  int v = 0;
  return PE_parse_boot_argn("y35a_sdcc_gpt_ro", &v, sizeof(v)) != 0 && v != 0;
}

// v3: compares the backup GPT partition array against the already-verified
// primary table (`expect`, `expectBytes` long) sector-by-sector, through a
// single 512-byte stack buffer, instead of materializing up to
// kMaxGptTableBytes (16 KiB) on the stack -- the confirmed live-silicon
// panic (sleh_invalid_stack <- sdccCollectCacheGpt <- __bzero <-
// NativeSdcc::start, v119 Run 1). noinline keeps this one 512-byte buffer
// out of sdccCollectCacheGpt's own frame: the two frames are never live at
// the same stack depth beyond an ordinary call, so splitting them does not
// add to the 16 KiB kernel thread stack budget. Any sector read failure or
// byte mismatch rejects immediately, without reading the remaining sectors.
__attribute__((noinline)) bool verifyBackupTableStreaming(
    SdciController<SdccPorts> &card, uint64_t backupEntryLba,
    uint64_t expectBytes, const uint8_t *expect, uint32_t expectCrc) {
  uint32_t sectorCount = static_cast<uint32_t>((expectBytes + 511) / 512);
  uint32_t crc = crc32Init();
  for (uint32_t s = 0; s < sectorCount; ++s) {
    uint8_t sector[512];
    if (!card.readSectors(static_cast<uint32_t>(backupEntryLba) + s, 1u, sector))
      return false;
    uint64_t off = uint64_t(s) * 512;
    unsigned chunk = static_cast<unsigned>(
        (expectBytes - off < 512) ? (expectBytes - off) : 512u);
    crc = crc32Update(crc, sector, chunk);
    if (memcmp(expect + off, sector, chunk)) return false;
  }
  return crc32Final(crc) == expectCrc;
}

// Orchestration: read primary (LBA 1) and backup (LBA 30,535,679) headers,
// validate pairOK (each header's own CRC32, mutual LBA cross-references,
// matching disk GUID), read both partition arrays and require them to be
// byte-for-byte identical (v2), locate the single "cache" entry in the
// primary table, then print via logCacheGpt. Read-only: card.readSectors
// only, zero write calls.
//
// v2 scope: the backup array's own CRC32 is still checked against its own
// recorded value, but that check alone is NOT trusted to prove the backup
// matches the primary -- a backup whose bytes were tampered with and whose
// CRC32 was then recomputed to match would still pass a CRC-only check.
// The memcmp below is what actually rejects that case; any mismatch in
// size or bytes rejects pairOK and logCacheGpt prints nothing.
void sdccCollectCacheGpt(SdciController<SdccPorts> &card, uint64_t sectors,
                          uint8_t *scratch, unsigned scratchBytes) {
  uint8_t primary[512], backup[512];
  if (!card.readSectors(1u, 1u, primary) ||
      !card.readSectors(static_cast<uint32_t>(kBackupHeaderLba), 1u, backup)) {
    IOLog("Y35A-GPT cache reject=read\n");
    return;
  }
  bool pairOK = gptHeaderValid(primary, 1, kBackupHeaderLba, sectors) &&
                gptHeaderValid(backup, kBackupHeaderLba, 1, sectors) &&
                !memcmp(primary + kGptDiskGuidOff, backup + kGptDiskGuidOff, 16);
  uint8_t entrySnapshot[kMaxEntryBytes] = {};
  const uint8_t *cacheEntry = nullptr;
  if (pairOK) {
    uint32_t numEntries = gptLe32(primary + kGptNumEntriesOff);
    uint32_t entrySize = gptLe32(primary + kGptEntrySizeOff);
    uint64_t entryLba = cacheLba(primary + kGptEntryLbaOff);
    uint64_t tableBytes = uint64_t(numEntries) * entrySize;
    uint32_t backupNumEntries = gptLe32(backup + kGptNumEntriesOff);
    uint32_t backupEntrySize = gptLe32(backup + kGptEntrySizeOff);
    uint64_t backupEntryLba = cacheLba(backup + kGptEntryLbaOff);
    uint64_t backupTableBytes = uint64_t(backupNumEntries) * backupEntrySize;
    if (!numEntries || !entrySize || entrySize > kMaxEntryBytes || !tableBytes ||
        tableBytes > scratchBytes || tableBytes > kMaxGptTableBytes ||
        entryLba >= sectors || tableBytes / 512 > sectors - entryLba ||
        numEntries != backupNumEntries || entrySize != backupEntrySize ||
        tableBytes != backupTableBytes || backupEntryLba >= sectors ||
        backupTableBytes / 512 > sectors - backupEntryLba ||
        !card.readSectors(static_cast<uint32_t>(entryLba),
                           static_cast<uint32_t>((tableBytes + 511) / 512), scratch) ||
        gptCrc32(scratch, static_cast<uint32_t>(tableBytes)) != gptLe32(primary + kGptTableCrcOff)) {
      pairOK = false;
    } else if (!verifyBackupTableStreaming(card, backupEntryLba, backupTableBytes,
                                            scratch, gptLe32(backup + kGptTableCrcOff))) {
      pairOK = false;
    } else {
      const uint8_t kCacheName[12] = {'c', 0, 'a', 0, 'c', 0, 'h', 0, 'e', 0, 0, 0};
      for (uint32_t i = 0; i < numEntries; ++i) {
        const uint8_t *e = scratch + uint64_t(i) * entrySize;
        if (!memcmp(e + kEntryNameOff, kCacheName, sizeof(kCacheName))) {
          for (unsigned j = 0; j < entrySize; ++j) entrySnapshot[j] = e[j];
          cacheEntry = entrySnapshot;
          break;
        }
      }
      if (!cacheEntry) pairOK = false;
    }
  }
  logCacheGpt(pairOK, sectors, primary, cacheEntry);
}
}  // namespace

bool NativeSdcc::start(IOService *provider)
{
  if (!IOBlockStorageDevice::start(provider)) return false;
#if Y35A_SDCC_CACHE_TRIAL_VERIFIED == 1
  if (!trialBoot.claim(this)) return false;
#endif
  if (provider->getResources() != kIOReturnSuccess) return false;
  hcMapping = provider->mapDeviceMemoryWithIndex(0, kIOMapAnywhere | kIOMapInhibitCache);
  coreMapping = provider->mapDeviceMemoryWithIndex(1, kIOMapAnywhere | kIOMapInhibitCache);
  if (!hcMapping || hcMapping->getLength() < 0x11c || !coreMapping || coreMapping->getLength() < 0x800)
    return false;
  ports.hc = static_cast<uintptr_t>(hcMapping->getVirtualAddress());
  ports.core = static_cast<uintptr_t>(coreMapping->getVirtualAddress());
  sdccStage(kStageMmio);
  gate = IOLockAlloc();
  extCsd = static_cast<uint8_t *>(IOMalloc(512));
  staging = static_cast<uint8_t *>(IOMallocAligned(kTransferBytes, 512));
  if (!gate || !extCsd || !staging) return false;

  // Phase 1 acceptance sequence (SPEC §4): resume the handed-over card,
  // confirm the user-area capacity, verify GPT against the byte-verified
  // table (emmc-gpt-verified-20261104.json), hash sector 0 for comparison.
  if (!card.resume(kHandoffRca, extCsd)) {
    native_sdcc_resume_error = card.error;
    sdccStage(0, card.error);
    IOLog("NativeSdcc: resume failed error=%u status=0x%08x cmd=%u\n",
          card.error, card.status, card.lastCommand);
    return false;
  }
  sdccStage(kStageResume);
  capacity = card.sectors();
  native_sdcc_capacity = capacity;
  bool gptOk = card.gptCheck();  // gptCheck clears ready on I/O loss
  native_sdcc_gpt_ok = gptOk ? 1 : 2;
  native_sdcc_resume_error = card.error;
  if (gptOk) sdccStage(kStageGpt); else sdccStage(0, card.error);
  IOLog("NativeSdcc: resume ok capacity=%llu sectors gpt=%s error=%u\n",
        static_cast<unsigned long long>(capacity), gptOk ? "ok" : "FAIL", card.error);
  if (sdccGptRoEnabled()) sdccCollectCacheGpt(card, capacity, staging, kTransferBytes);
  // ^ before any authorization judgment or write-trial switch early return
  //   (JIM-efff9d92 item 1); boot-arg default 0 means this line never fires.
  if (!capacity || card.error == 9) return false;
  // The transport is live from here; readSectors is gated on this flag.
  online = true;
  IOLockLock(gate);
  IOReturn first = readSectors(0, 512);
  IOLockUnlock(gate);
  if (first) {
    online = false;
    sdccStage(0, card.error);
    IOLog("NativeSdcc: first sector read failed ret=0x%x error=%u\n", first, card.error);
    return false;
  }
  SHA256_CTX hash;
  SHA256_Init(&hash);
  SHA256_Update(&hash, staging, 512);
  SHA256_Final(native_sdcc_first_sector_sha256, &hash);
  sdccStage(kStageFirstRead);
  const unsigned char *h = native_sdcc_first_sector_sha256;
  IOLog("NativeSdcc: sector0 sha256=%02x%02x%02x%02x%02x%02x%02x%02x\n",
        h[0], h[1], h[2], h[3], h[4], h[5], h[6], h[7]);
#if Y35A_SDCC_CACHE_TRIAL_VERIFIED == 1
  if (!configureCacheTrial(provider) || !card.readyForStore()) {
    online = false;
    card.resetCacheSession();
    card.ready = false;
    native_sdcc_ready = 0;
    native_sdcc_started = 0;
    native_sdcc_store_attached = 0;
    sdccStage(0, card.error);
    return false;
  }
#endif
  store.attach(&card);  // The shared store stays in volatile mode.
  native_sdcc_store_attached = 1;
  native_sdcc_ready = 1;
  native_sdcc_started = 1;
  gSdccInstance = this;
  native_sdcc_read_checkpoint(this);
  if (gptOk) publishCacheChild(provider);
  registerService();
  sdccStage(kStageReady);
  IOLog("NativeSdcc: ready, registerService done (read-only)\n");
  return true;
}

IOReturn NativeSdcc::readSectors(uint64_t sector, uint32_t bytes)
{
  if (!online || !bytes || (bytes & 511) || bytes > kTransferBytes ||
      sector >= capacity || bytes / 512 > capacity - sector) return kIOReturnBadArgument;
  // Boot-arg gate for a bounded, read-only retry on this path (v142). Default
  // (arg absent, or <=0) is 0 retries: the loop below always stops after the
  // first attempt, so behavior is byte-identical to the pre-v142 code -- the
  // only unconditional side effect of the gate read is PE_parse_boot_argn
  // itself. A present value of 1..3 retries a failed first attempt that many
  // additional times (values above 3 clamp to the internal cap); every
  // attempt stays on this read-only call, never a write. The original
  // attempt's register snapshot is latched before any retry's CMD12 abort
  // can overwrite it (XINGCHI-Z's observed failure mode), so a final
  // fail-closed diagnostic still reports the true first failure plus how
  // many retries were actually spent.
  int retryArg = 0;
  PE_parse_boot_argn("y35a_sdcc_read_retry_max", &retryArg, sizeof(retryArg));
  const unsigned retryMax = retryArg <= 0 ? 0u : (retryArg > 3 ? 3u : static_cast<unsigned>(retryArg));
  bool ok = card.readSectors(static_cast<uint32_t>(sector), bytes / 512, staging);
  const unsigned firstError = card.error;
  const uint32_t firstStatus = card.status, firstResponse = card.response;
  const unsigned firstCommand = card.lastCommand;
  unsigned attempts = 1;
  while (!ok && attempts <= retryMax) {
    ok = card.readSectors(static_cast<uint32_t>(sector), bytes / 512, staging);
    ++attempts;
  }
  if (!ok) {
    if (cache.active()) cache.revoke(EIO);
    native_sdcc_ready = card.readyForStore() ? 1 : 0;
    if (__atomic_fetch_add(&native_sdcc_read_failures, 1, __ATOMIC_RELAXED) == 0) {
      // One line per boot: keep the first real failure before error=4 cascades.
      // Register samples are post-abort, not the original error-time state.
      // The nine fields below still describe the first attempt, latched
      // above; `retries` is the only addition, the count of extra attempts
      // actually spent (0 whenever the gate above is off).
      IOLog("NativeSdcc: first-read-failure lba=%llu bytes=%u error=%u "
            "status=0x%08x cmd=%u r1=0x%08x ready=%u "
            "present_after_abort=0x%08x clock_after_abort=0x%04x retries=%u\n",
            static_cast<unsigned long long>(sector), bytes, firstError,
            firstStatus, firstCommand, firstResponse, native_sdcc_ready,
            ports.read32(0x24), unsigned(ports.read16(0x2c)), attempts - 1);
    }
    return kIOReturnIOError;
  }
  __atomic_fetch_add(&native_sdcc_read_requests, 1, __ATOMIC_RELAXED);
  __atomic_fetch_add(&native_sdcc_sectors_read, bytes / 512, __ATOMIC_RELAXED);
  return kIOReturnSuccess;
}

IOReturn NativeSdcc::doAsyncReadWrite(IOMemoryDescriptor *buffer, UInt64 block, UInt64 count,
                                      IOStorageAttributes *, IOStorageCompletion *completion)
{
  if (!buffer || !completion || !completion->action || !count || block >= capacity ||
      count > capacity - block || count > UINT64_MAX / 512 || buffer->getLength() < count * 512)
    return kIOReturnBadArgument;
  if (buffer->getDirection() != kIODirectionIn) return kIOReturnNotWritable;  // Phase 1: read-only
  uint64_t actual = 0;
  IOReturn result = kIOReturnNotReady;
  IOLockLock(gate);
  while (online && actual < count * 512) {
    uint32_t bytes = static_cast<uint32_t>(count * 512 - actual > kTransferBytes
                                               ? kTransferBytes : count * 512 - actual);
    result = readSectors(block + actual / 512, bytes);
    if (result) break;
    if (buffer->writeBytes(actual, staging, bytes) != bytes) {
      if (cache.active()) cache.revoke(EIO);
      result = kIOReturnIOError;
      break;
    }
    actual += bytes;
  }
  IOLockUnlock(gate);
  completion->action(completion->target, completion->parameter, result, actual);
  return kIOReturnSuccess;
}

// Re-read the user area and both GPT copies under the same lock as dispatch.
// scanGpt fills the unique partition GUID separately from StorePartition::typeGuid.
bool NativeSdcc::cachePinCurrentLocked(const y35a_cache_v2_target &pin, y35a_cache_v2_proof *out)
{
  // Exclude overlaps and duplicate GUIDs even before the named entry.
  decltype(card)::CacheLbaProof expected{};
  expected.cache.first = Y35A_SDCC_CACHE_FIRST_LBA;
  expected.cache.last = Y35A_SDCC_CACHE_LAST_LBA;
  memcpy(expected.partitionGuid, pin.partition_guid, sizeof(expected.partitionGuid));
  decltype(card)::CacheScan scan{};
  scan.mountPin = &expected;
  const auto &proof = scan.sample;
  const bool matches = cacheReady() &&
         card.command(8, 0, sdcc::TRANS_RD1, scan.sector, 1) &&
         card.matchesUserArea(scan.sector) && card.canFlushCache(scan.sector) &&
         card.scanGpt("cache", &scan.sample.cache, &scan) &&
         proof.cache.first == pin.first_lba && proof.cache.last == pin.last_lba &&
         !memcmp(proof.partitionGuid, pin.partition_guid, 16) &&
         !memcmp(proof.cache.typeGuid, pin.type_guid, 16) &&
         !memcmp(proof.diskGuid, pin.disk_guid, 16);
  if (!matches || !out) return matches;
  // scanGpt with CacheScan checked reciprocal headers, both CRCs, every
  // declared byte of the two arrays and the complete UTF-16LE label.
  const uint8_t name[] = {'c', 0, 'a', 0, 'c', 0, 'h', 0, 'e', 0};
  memcpy(out->primary.name_utf16le, name, sizeof(name));
  out->primary.target = pin;
  out->primary.verified = 1;
  out->backup = out->primary;
  out->card_sectors = card.sectors();
  out->sector_bytes = 512;
  out->first_usable = scan.firstUsable;
  out->last_usable = scan.lastUsable;
  out->media_verified = out->mirrors_verified = out->unique_nonoverlap = 1;
  out->cache_enabled = out->flush_supported = 1;
  return true;
}

namespace {
uint64_t cacheNowMs() {
  uint64_t ns = 0;
  absolutetime_to_nanoseconds(mach_absolute_time(), &ns);
  return ns / 1000000;
}

sdcc::StoreWindow cacheWindow() {
  sdcc::StoreWindow window;
  window.first = Y35A_SDCC_CACHE_FIRST_LBA;
  window.last = Y35A_SDCC_CACHE_LAST_LBA;
  window.enabled = true;
  return window;
}

IOReturn cacheResult(int result) {
  switch (result) {
    case 0: return kIOReturnSuccess;
    case EINVAL: return kIOReturnBadArgument;
    case EROFS: return kIOReturnNotWritable;
    case ETIMEDOUT: return kIOReturnTimeout;
    default: return kIOReturnIOError;
  }
}
}  // namespace

bool NativeSdcc::trialActive() {
  IOService *provider = getProvider();
  if (!provider || provider->getProperty("unixnu,cache-grant") ||
      card.cacheSessionValid() || card.writesEnabled || card.cacheWriteIssued)
    return true;
  // Any Stage-1 trial word on the boot line forbids the v2 mount even when the
  // ADT carries no cache-grant property. Absent boot args stay fail-closed.
  const auto *args = static_cast<const boot_args *>(PE_state.bootArgs);
  return !args || y35a_sdcc_cache_trial_line(args->CommandLine, sizeof(args->CommandLine));
}

bool NativeSdcc::cacheReady() {
  return online && card.readyForStore() && card.rca == kHandoffRca &&
         capacity == Y35A_CACHE_V2_CARD_SECTORS && !trialActive();
}

// Only the mounted domain can reach these synchronous callbacks. No trial
// flag, approved page, or public writeSectors() permission is ever armed.
uint64_t NativeSdcc::cacheTransfer(unsigned op, uint32_t lba, uint32_t count,
                                   void *data, uint64_t end) {
  const bool write = op == Y35A_CACHE_V2_WRITE;
  if ((!write && op != Y35A_CACHE_V2_READ) || !cache.dispatching(write) ||
      !cacheReady() || data != staging || !count || count > kTransferBytes / 512) return 0;
  const auto window = cacheWindow();
  decltype(card)::Deadline d{cacheNowMs(), end, cacheNowMs};
  const bool ok = card.runCommand(write ? 25 : 18, lba,
                                  write ? sdcc::TRANS_WR_MULTI : sdcc::TRANS_RD_MULTI,
                                  staging, count, &d, &window) &&
                  (!write || card.waitForTran(true, d));
  if (!ok) card.ready = false;
  const uint64_t transferred = ok ? uint64_t(count) * 512 : 0;
  if (write) cache.recordWrite(lba, count, transferred);
  return transferred;
}

bool NativeSdcc::cacheFlush(uint32_t argument, uint64_t end) {
  if (!cache.dispatching(true) || !cacheReady()) return false;
  const auto window = cacheWindow();
  decltype(card)::Deadline d{cacheNowMs(), end, cacheNowMs};
  return card.runCommand(6, argument, sdcc::TRANS_NONE, nullptr, 1, &d, &window);
}

bool NativeSdcc::cacheDat(uint64_t end) {
  if (!cache.dispatching(true) || !cacheReady()) return false;
  decltype(card)::Deadline d{cacheNowMs(), end, cacheNowMs};
  return card.waitCacheEvent(d, false);
}

uint32_t NativeSdcc::cacheStatus(uint64_t end) {
  if (!cache.dispatching(true) || !cacheReady()) return 0;
  decltype(card)::Deadline d{cacheNowMs(), end, cacheNowMs};
  if (!card.runCommand(13, uint32_t(card.rca) << 16, sdcc::TRANS_NONE, nullptr, 1, &d))
    return 0;
  return card.response;
}

// The filesystem observer supplies the final, measured marker snapshot
// before shutdown. Ordinary B3 captures only require the block summary.
bool NativeSdcc::stageCacheEvidence(const sdcc::g5rw::Observations &fs) {
  if (!gate) return false;
  IOLockLock(gate);
  const bool ok = online && cache.stageEvidence(fs);
  IOLockUnlock(gate);
  return ok;
}

extern "C" bool native_sdcc_cache_observe(NativeSdcc *device,
                                          const sdcc::g5rw::Observations *fs) {
  return device && device == gSdccInstance && fs && device->stageCacheEvidence(*fs);
}

// Both owners retain the controller until printing has completed. One
// raw console call per boot, with no formatting of untrusted data as code.
static void emitCacheTelemetry(const char *line) {
  if (line) printf("%s", line);
}

// A distinct 512-byte-sector device. IOBlockStorageDriver obtains the
// child's media writability from reportWriteProtection, never the parent.
class NativeSdccCache : public IOBlockStorageDevice {
  OSDeclareDefaultStructors(NativeSdccCache)
  NativeSdcc *owner = nullptr;
 public:
  bool start(IOService *provider) override {
    auto *device = OSDynamicCast(NativeSdcc, provider);
    if (!device || !IOBlockStorageDevice::start(provider)) return false;
    device->retain();
    owner = device;
    return true;
  }
  void stop(IOService *provider) override {
    IOLockLock(owner->gate);
    owner->cache.close();
    const char *line = owner->cache.takeTelemetry();
    IOLockUnlock(owner->gate);
    emitCacheTelemetry(line);
    IOBlockStorageDevice::stop(provider);
  }
  void free() override {
    if (owner) owner->release();
    IOBlockStorageDevice::free();
  }
  IOReturn doEjectMedia() override { return kIOReturnUnsupported; }
  IOReturn doFormatMedia(UInt64) override { return kIOReturnNotWritable; }
  UInt32 doGetFormatCapacities(UInt64 *, UInt32) const override { return 0; }
  char *getVendorString() override { return const_cast<char *>("Qualcomm"); }
  char *getProductString() override { return const_cast<char *>("Y35A eMMC cache"); }
  char *getRevisionString() override { return const_cast<char *>("1"); }
  char *getAdditionalDeviceInfoString() override { return const_cast<char *>("GPT cache"); }
  IOReturn reportBlockSize(UInt64 *value) override { *value = 512; return kIOReturnSuccess; }
  IOReturn reportMaxValidBlock(UInt64 *value) override {
    *value = Y35A_SDCC_CACHE_SECTORS - 1;
    return kIOReturnSuccess;
  }
  IOReturn reportEjectability(bool *value) override { *value = false; return kIOReturnSuccess; }
  IOReturn reportRemovability(bool *value) override { *value = false; return kIOReturnSuccess; }
  IOReturn reportMediaState(bool *present, bool *changed) override {
    IOLockLock(owner->gate);
    *present = owner->online && owner->cache.active();
    IOLockUnlock(owner->gate);
    if (changed) *changed = false;
    return kIOReturnSuccess;
  }
  bool isWritable() {
    IOLockLock(owner->gate);
    const bool writable = owner->cache.isWritable();
    IOLockUnlock(owner->gate);
    return writable;
  }
  IOReturn reportWriteProtection(bool *value) override {
    *value = !isWritable();
    return kIOReturnSuccess;
  }
  IOReturn getWriteCacheState(bool *value) override { *value = false; return kIOReturnSuccess; }
  IOReturn setWriteCacheState(bool) override { return kIOReturnUnsupported; }
  IOReturn doSynchronizeCache() override {
    IOLockLock(owner->gate);
    const int rc = owner->cache.synchronizeCache();
    IOLockUnlock(owner->gate);
    return cacheResult(rc);
  }
  IOReturn doSynchronize(UInt64 block, UInt64 count, IOOptionBits) override {
    if (block >= Y35A_SDCC_CACHE_SECTORS || count > Y35A_SDCC_CACHE_SECTORS - block)
      return kIOReturnBadArgument;
    return doSynchronizeCache();
  }
  IOReturn doAsyncReadWrite(IOMemoryDescriptor *buffer, UInt64 block, UInt64 count,
                            IOStorageAttributes *, IOStorageCompletion *completion) override {
    if (!buffer || !completion || !completion->action) return kIOReturnBadArgument;
    const auto direction = buffer->getDirection();
    if (direction != kIODirectionIn && direction != kIODirectionOut) return kIOReturnBadArgument;
    const unsigned op = direction == kIODirectionOut ? Y35A_CACHE_V2_WRITE : Y35A_CACHE_V2_READ;
    uint64_t actual = 0;
    IOLockLock(owner->gate);
    const int rc = owner->cache.transfer(op, block, count, *buffer, owner->staging,
                                          kTransferBytes, actual);
    IOLockUnlock(owner->gate);
    if (rc == EINVAL || rc == EROFS) return cacheResult(rc);
    completion->action(completion->target, completion->parameter, cacheResult(rc), actual);
    return kIOReturnSuccess;
  }
};
OSDefineMetaClassAndStructors(NativeSdccCache, IOBlockStorageDevice)

void NativeSdcc::publishCacheChild(IOService *provider) {
  const auto *args = static_cast<const boot_args *>(PE_state.bootArgs);
  auto *data = OSDynamicCast(OSData, provider->getProperty("unixnu,cache-mount-v2"));
  sdcc::CacheMountRecord record{};
  if (!args || !data || data->getLength() != sizeof(record) || !data->getBytesNoCopy()) return;
  memcpy(&record, data->getBytesNoCopy(), sizeof(record));
  // There is one sdhc1. Never replay its boot record after stop/free, even
  // if a fresh driver object is allocated at the same address after a fault.
  static uint64_t consumed = 0;
  const uint64_t incarnation = cacheLba(record.incarnation);
  uint64_t previous = __atomic_load_n(&consumed, __ATOMIC_ACQUIRE);
  if (incarnation <= previous) return;
  const y35a_cache_v2_ops ops = {
    this, [](void *) { return cacheNowMs(); }, 30000,
    [](void *ctx, unsigned op, uint32_t lba, uint32_t count, void *buf, uint64_t end) {
      return static_cast<NativeSdcc *>(ctx)->cacheTransfer(op, lba, count, buf, end);
    },
    [](void *ctx) -> int { return static_cast<NativeSdcc *>(ctx)->cacheReady(); },
    [](void *ctx, uint32_t arg, uint64_t end) -> int {
      return static_cast<NativeSdcc *>(ctx)->cacheFlush(arg, end);
    },
    [](void *ctx, uint64_t end) -> int { return static_cast<NativeSdcc *>(ctx)->cacheDat(end); },
    [](void *ctx, uint64_t end) { return static_cast<NativeSdcc *>(ctx)->cacheStatus(end); }
  };
  IOLockLock(gate);
  bool mounted = cache.mount(record, args->CommandLine, sizeof(args->CommandLine),
      trialActive(), ops, [](void *ctx, const y35a_cache_v2_target &pin, y35a_cache_v2_proof *out) {
        return static_cast<NativeSdcc *>(ctx)->cachePinCurrentLocked(pin, out);
      });
  if (mounted && !__atomic_compare_exchange_n(&consumed, &previous, incarnation, false,
                                               __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
    cache.revoke(EROFS);
    mounted = false;
  }
  IOLockUnlock(gate);
  if (!mounted) return;

  // Never call into matching, termination or completion under the PIO gate.
  auto *child = new NativeSdccCache;
  bool started = false;
  if (child && child->init(nullptr) && child->attach(this)) {
    started = child->start(this);
    if (started) child->registerService();
    else child->detach(this);
  }
  if (child) child->release();
  if (!started) {
    IOLockLock(gate);
    cache.revoke(EIO);
    IOLockUnlock(gate);
  }
}

void NativeSdcc::stop(IOService *provider)
{
  // Phase 1 PIO completes every transfer synchronously under the gate, so no
  // device operation can outlive the driver; quiescing is just closing state.
  if (gate) IOLockLock(gate);
  cache.close();
  const char *line = cache.takeTelemetry();
  card.resetCacheSession();
  online = false;
  native_sdcc_ready = 0;
  if (gate) IOLockUnlock(gate);
  emitCacheTelemetry(line);
  IOBlockStorageDevice::stop(provider);
}

void NativeSdcc::free()
{
  store.detach();
  if (gSdccInstance == this) gSdccInstance = nullptr;
  if (staging) { IOFreeAligned(staging, kTransferBytes); staging = nullptr; }
  if (extCsd) { IOFree(extCsd, 512); extCsd = nullptr; }
  if (gate) { IOLockFree(gate); gate = nullptr; }
  if (hcMapping) { hcMapping->release(); hcMapping = nullptr; }
  if (coreMapping) { coreMapping->release(); coreMapping = nullptr; }
#if Y35A_SDCC_CACHE_TRIAL_VERIFIED == 1
  trialBoot.release(this);
#endif
  IOBlockStorageDevice::free();
}

unsigned NativeSdcc::storeMode() {
  if (!gate) return 0u;
  IOLockLock(gate);
  unsigned result = store.mode();
  IOLockUnlock(gate);
  return result;
}
int NativeSdcc::storeOpen(uint64_t blocks, uint64_t *first, const char **why) {
  if (!gate || !first || !why) return 0;
  IOLockLock(gate);
  bool ok = store.open(blocks, first, why);
  IOLockUnlock(gate);
  return ok ? 1 : 0;
}
bool NativeSdcc::storeRead(uint64_t block, uint32_t count, void *dst) {
  if (!gate) return false;
  IOLockLock(gate);
  bool ok = store.read(block, count, dst);
  IOLockUnlock(gate);
  return ok;
}
bool NativeSdcc::storeWrite(uint64_t block, uint32_t count, const void *src) {
  if (!gate) return false;
  IOLockLock(gate);
  bool ok = store.write(block, count, src);
  IOLockUnlock(gate);
  return ok;
}
bool NativeSdcc::storeSync() {
  if (!gate) return false;
  IOLockLock(gate);
  bool ok = store.sync();
  IOLockUnlock(gate);
  return ok;
}
unsigned NativeSdcc::storeGptCheck() {
  if (!gate) return 0xff;
  IOLockLock(gate);
  unsigned result = store.gptCheck();
  if (result && cache.active()) cache.revoke(EIO);
  IOLockUnlock(gate);
  return result;
}

#if Y35A_SDCC_CACHE_TRIAL_VERIFIED == 1
namespace {
bool containsToken(const char *hay, const char *needle) {
  if (!hay || !needle || !needle[0]) return false;
  for (const char *h = hay; *h; ++h) {
    unsigned i = 0;
    while (needle[i] && h[i] == needle[i]) ++i;
    if (!needle[i]) return true;
  }
  return false;
}

// Match complete words on the final ARM boot field. A second spelling of a
// reserved key, including one buried in a larger word, invalidates the request.
// No numeric conversion, PE first/last-value policy or unbounded C-string read.
TrialMode requestedTrial() {
  const auto *args = static_cast<const boot_args *>(PE_state.bootArgs);
  if (!args || args->deviceTreeLength < kGrantBytes || args->deviceTreeLength > kAdtLimit)
    return TrialMode::Off;
  char line[256];
  static_assert(sizeof(args->CommandLine) == sizeof(line), "ARM boot field size");
  memcpy(line, args->CommandLine, sizeof(line));
  unsigned end = 0;
  while (end < sizeof(line) && line[end]) {
    const unsigned char c = static_cast<unsigned char>(line[end++]);
    // Do not interpret an apparent word inside a quoted or escaped value.
    if (c < 0x20 || c > 0x7e || c == '"' || c == '\'' || c == '\\') return TrialMode::Off;
  }
  if (end == sizeof(line)) return TrialMode::Off;
  for (unsigned i = end + 1; i < sizeof(line); ++i) {
    if (line[i]) return TrialMode::Off;  // embedded NUL with a hidden suffix
  }

  enum : unsigned { Enable = 1, Trial = 2, Mode = 4 };
#if Y35A_SDCC_CACHE_RESTORE_ALLOWED == 1
  constexpr unsigned Restore = 8;
#endif
  unsigned seen = 0;
  for (unsigned pos = 0; pos < end;) {
    if (line[pos] == ' ') { ++pos; continue; }
    char *word = line + pos;
    while (pos < end && line[pos] != ' ') ++pos;
    line[pos++] = 0;
    unsigned bit = 0;
    if (!strcmp(word, "sdccw=1")) bit = Enable;
    else if (!strcmp(word, "y35a_cache_trial=1")) bit = Trial;
#if Y35A_SDCC_CACHE_RESTORE_ALLOWED == 1
    else if (!strcmp(word, "y35a_cache_mode=verify-and-restore")) bit = Mode;
    else if (!strcmp(word, "y35a_cache_restore=1")) bit = Restore;
#else
    else if (!strcmp(word, "y35a_cache_mode=write")) bit = Mode;
#endif
    else {
      // Case folding is only for rejection. Accepted literals are case exact.
      for (char *p = word; *p; ++p) {
        if (*p >= 'A' && *p <= 'Z') *p += 'a' - 'A';
      }
      if (containsToken(word, "sdccw") || containsToken(word, "y35a_cache_trial") ||
          containsToken(word, "y35a_cache_mode") || containsToken(word, "y35a_cache_restore") ||
          containsToken(word, "y35a_cache_rw"))
        return TrialMode::Off;
      continue;
    }
    if (seen & bit) return TrialMode::Off;
    seen |= bit;
  }
  constexpr unsigned required = Enable | Trial | Mode;
#if Y35A_SDCC_CACHE_RESTORE_ALLOWED == 1
  if (seen == required) return TrialMode::Verify;
  if (seen == (required | Restore)) return TrialMode::Restore;
#else
  if (seen == required) return TrialMode::Write;
#endif
  return TrialMode::Off;
}

bool readProperty(IOService *provider, const char *name, void *dst, unsigned size) {
  OSData *data = OSDynamicCast(OSData, provider->getProperty(name));
  if (!data || data->getLength() != size || !data->getBytesNoCopy()) return false;
  memcpy(dst, data->getBytesNoCopy(), size);
  return true;
}

void makeSentinel(uint8_t *page) {
  constexpr char line[] = "Y35A efff9d92 cache Stage-1 sectors 0..7\n";
  for (unsigned i = 0; i < kPageBytes - 4; ++i)
    page[i] = static_cast<uint8_t>(line[i % (sizeof(line) - 1)]);
  const uint32_t crc = sdcc::crc32(page, kPageBytes - 4);
  for (unsigned i = 0; i < 4; ++i) page[kPageBytes - 4 + i] = uint8_t(crc >> (8 * i));
}

bool ext4Page(const uint8_t *page) {
  return (uint16_t(page[0x438]) | (uint16_t(page[0x439]) << 8)) == kExt4Magic;
}

uint32_t little32(const uint8_t *b) {
  return uint32_t(b[0]) | uint32_t(b[1]) << 8 | uint32_t(b[2]) << 16 | uint32_t(b[3]) << 24;
}

bool isSentinel(const uint8_t *page, const uint8_t *expected) {
  return little32(page + kPageBytes - 4) == sdcc::crc32(page, kPageBytes - 4) &&
         !memcmp(page, expected, kPageBytes);
}

bool originalPageMatches(const uint8_t *page) {
  if (!ext4Page(page)) return false;
  SHA256_CTX hash;
  uint8_t bytes[32];
  SHA256_Init(&hash);
  SHA256_Update(&hash, page, kPageBytes);
  SHA256_Final(bytes, &hash);
  return !memcmp(bytes, trialBoot.grant.originalPageSha256, sizeof(bytes));
}

#if Y35A_SDCC_CACHE_RESTORE_ALLOWED == 1
// Recovery builds alone may include an immutable external slot generated
// from bytes [0,4096) of the verified host golden. No ADT physical address.
bool loadRecoveryPage() {
#ifdef Y35A_SDCC_CACHE_RESTORE_PAGE_INCLUDE
  static const uint8_t page[] = {
#include Y35A_SDCC_CACHE_RESTORE_PAGE_INCLUDE
  };
  static_assert(sizeof(page) == kPageBytes, "recovery slot must be exactly one page");
  if (!originalPageMatches(page)) return false;
  memcpy(trialBoot.after, page, kPageBytes);
  return true;
#else
  return false;
#endif
}
#endif

bool stageGrant(IOService *provider, TrialMode mode) {
  auto &g = trialBoot.grant;
  uint32_t slot = 0;
  if (!readProperty(provider, "unixnu,slot", &slot, sizeof(slot)) || slot != 1 ||
      !readProperty(provider, "unixnu,cache-grant", &g, sizeof(g)) ||
      provider->getProperty("unixnu,cache-original") ||  // refuse a stale v1 recovery tree
      memcmp(g.version, "Y35ASD02", 8) || memcmp(g.serial, "efff9d92", 8) ||
      g.mode != uint8_t(mode) || g.approved != 1 || g.backupVerified != 1 || g.auditGreen != 1)
    return false;
  if (memcmp(g.backupSha256, kGoldenSha256, sizeof(kGoldenSha256))) {
    IOLog("NativeSdcc: cache grant SHA-256 disagrees with backup manifest\n");
    return false;
  }
  const uint32_t first = little32(g.first), last = little32(g.last);
  if (!first || first % 8 || last < first || last >= sdcc::kTrialCardSectors ||
      last - first != sdcc::kCacheSectors - 1) return false;
  trialBoot.mode = mode;
#if Y35A_SDCC_CACHE_RESTORE_ALLOWED == 1
  makeSentinel(trialBoot.before);
  if (mode == TrialMode::Restore) {
    if (!loadRecoveryPage()) return false;
  } else {
    // Preserve the read-only verification digest: live image || sentinel.
    memcpy(trialBoot.after, trialBoot.before, kPageBytes);
  }
#else
  makeSentinel(trialBoot.after);  // sole possible payload in a Stage-1 build
#endif
  return trialBoot.advance(BootTrial::Loading, BootTrial::Staged);
}
} // namespace

// v4 handoff ABI. The controller has already proved the addressing. Consume
// this boot's one independent, direction-bound grant even on a later failure.
extern "C" bool y35a_sdcc_take_trial_evidence(uint16_t rca, sdcc::CacheTrialEvidence *out) {
  if (!out || rca != kHandoffRca || !trialBoot.advance(BootTrial::Running, BootTrial::Consumed))
    return false;
  const auto &g = trialBoot.grant;
  *out = sdcc::CacheTrialEvidence{};  // no invented OCR on warm handoff
  out->rca = rca;
  out->approved = g.approved == 1;
  out->backupVerified = g.backupVerified == 1;
  out->auditGreen = g.auditGreen == 1;
  out->first = little32(g.first);
  out->last = little32(g.last);
  memcpy(out->typeGuid, g.typeGuid, sizeof(out->typeGuid));
  memcpy(out->digest, g.digest, sizeof(out->digest));
  return true;
}

bool NativeSdcc::configureCacheTrial(IOService *provider) {
  const TrialMode mode = requestedTrial();
  if (mode == TrialMode::Off || !trialBoot.advance(BootTrial::Idle, BootTrial::Loading))
    return !trialBoot.poisoned();
  if (!stageGrant(provider, mode)) {
    trialBoot.advance(BootTrial::Loading, BootTrial::Rejected);
    IOLog("NativeSdcc: cache Stage-1 grant rejected\n");
    return true;  // no trial, ordinary read-only service is still possible
  }
  const bool ok = cacheTrial(little32(trialBoot.grant.first), trialBoot.grant.digest,
                             trialBoot.after);
#if Y35A_SDCC_CACHE_RESTORE_ALLOWED == 1
  const char *operation = mode == TrialMode::Verify ? "verify" : "verify-and-restore";
#else
  const char *operation = "write";
#endif
  if (trialBoot.poisoned()) {
    IOLog("NativeSdcc: cache Stage-1 %s FAIL cmd25=%u, quarantined for this boot\n",
          operation, unsigned(card.cacheWriteIssued));
    return false;
  }
  IOLog("NativeSdcc: cache Stage-1 %s %s\n", operation, ok ? "PASS" : "rejected");
  return true;
}

// Hdir covers the unmodified live image followed by the proposed page.
// H0 covers the golden image, reconstructed with the external slot on restore.
bool NativeSdcc::checkCacheImage(uint32_t first) {
  constexpr uint32_t chunk = kTransferBytes / 512;
  static_assert(sdcc::kCacheSectors % chunk == 0, "whole cache chunks required");
  SHA256_CTX direction, golden;
  SHA256_Init(&direction);
#if Y35A_SDCC_CACHE_RESTORE_ALLOWED == 1
  const bool restoring = trialBoot.willWrite();
  if (restoring) SHA256_Init(&golden);
#endif
  for (uint32_t offset = 0; offset < sdcc::kCacheSectors; offset += chunk) {
    if (readSectors(first + offset, kTransferBytes) != kIOReturnSuccess) return false;
    SHA256_Update(&direction, staging, kTransferBytes);
#if Y35A_SDCC_CACHE_RESTORE_ALLOWED == 1
    if (offset == 0) {
      if (!isSentinel(staging, trialBoot.before)) return false;
      if (restoring) memcpy(staging, trialBoot.after, kPageBytes);
    }
    if (restoring) SHA256_Update(&golden, staging, kTransferBytes);
#else
    if (offset == 0) {
      if (!originalPageMatches(staging)) return false;
      memcpy(trialBoot.before, staging, kPageBytes);
    }
#endif
  }
  uint8_t digest[32];
#if Y35A_SDCC_CACHE_RESTORE_ALLOWED == 0
  golden = direction;
#endif
  if (trialBoot.willWrite()) {
    SHA256_Final(digest, &golden);
    if (memcmp(digest, kGoldenSha256, sizeof(digest))) return false;
  }
  SHA256_Update(&direction, trialBoot.after, kPageBytes);
  SHA256_Final(digest, &direction);
  return !memcmp(digest, card.cacheEvidence.digest, sizeof(digest));
}

bool NativeSdcc::runCacheTrial() {
  if (trialBoot.willWrite() && !card.canFlushCache(extCsd)) return false;
  uint64_t ticks = 0;
  clock_interval_to_absolutetime_interval(30000u, 1000000u, &ticks);
  card.bindCacheSession(y35a_sdcc_take_trial_evidence, extCsd, ticks,
                        []() -> uint64_t { return mach_absolute_time(); });
  const auto &permit = card.cacheEvidence;
  const auto &g = trialBoot.grant;
  if (!card.cacheSessionValid() || memcmp(card.cacheProof.diskGuid, g.diskGuid, 16) ||
      memcmp(card.cacheProof.partitionGuid, g.partitionGuid, 16)) return false;

  const uint32_t first = permit.first, last = permit.last;
  uint32_t found = 0, end = 0;
  uint8_t guid[16] = {};
  if (!card.findPartition("cache", &found, &end, guid) || found != first || end != last ||
      memcmp(guid, g.typeGuid, 16) || !checkCacheImage(first)) return false;

  // A pure verification must never arm a window. Recheck both GPT copies
  // after hashing even in this mode. For a write, open() does this lookup.
  if (!trialBoot.willWrite()) return card.proveCacheAddressing();
  decltype(store) trial;  // separate from the permanently read-only shared store
  trial.attach(&card);
  trial.config.approved = permit.approved;
  const char *why = nullptr;
  uint64_t base = 0;
  if (!trial.open(1, &base, &why) || base != first || trial.lastSector() != last ||
      memcmp(trial.partitionGuid(), guid, sizeof(guid))) return false;
  // Recheck the page after hashing. The caller never supplies the write buffer.
  if (!trial.read(0, 1, staging) || memcmp(staging, trialBoot.before, kPageBytes)) return false;
  if (!card.armCachePage(first) || !trial.write(0, 1, trialBoot.after)) return false;
  if (!trial.read(0, 1, staging) || memcmp(staging, trialBoot.after, kPageBytes)) return false;
#if Y35A_SDCC_CACHE_RESTORE_ALLOWED == 1
  return originalPageMatches(staging) && card.proveCacheAddressing();
#else
  return isSentinel(staging, trialBoot.after) && card.proveCacheAddressing();
#endif
}
#endif

bool NativeSdcc::cacheTrial(uint64_t approvedFirst, const uint8_t *approvedDigest, const void *page) {
#if Y35A_SDCC_CACHE_TRIAL_VERIFIED == 1
  if (this != __atomic_load_n(&trialBoot.owner, __ATOMIC_ACQUIRE) ||
      !gate || !approvedDigest || !page ||
      !trialBoot.advance(BootTrial::Staged, BootTrial::Running)) return false;
  IOLockLock(gate);
  const auto &g = trialBoot.grant;
  if (cache.active()) cache.revoke(EROFS);
  // The v4 caller can only request the exact staged operation. Never send a
  // caller-controlled buffer to the controller, even after a successful match.
  const bool ok = online && native_sdcc_gpt_ok == 1 &&
                  card.readyForStore() && capacity == sdcc::kTrialCardSectors &&
                  card.rca == kHandoffRca && approvedFirst == little32(g.first) &&
                  !memcmp(approvedDigest, g.digest, sizeof(g.digest)) &&
                  !memcmp(page, trialBoot.after, kPageBytes) && runCacheTrial();
  card.resetCacheSession();
  // A command-complete timeout can still mean the medium changed. An
  // independently authorized verification also checks an earlier write.
  const bool uncertain = card.cacheWriteIssued || Y35A_SDCC_CACHE_RESTORE_ALLOWED == 1;
  BootTrial::State outcome = ok ? BootTrial::Verified : BootTrial::Rejected;
  if (!ok && uncertain) {
    outcome = BootTrial::Poisoned;
    card.ready = false;
    online = false;
  }
  __atomic_store_n(&trialBoot.state, uint32_t(outcome), __ATOMIC_RELEASE);
  IOLockUnlock(gate);
  return ok;
#else
  (void)approvedFirst;
  (void)approvedDigest;
  (void)page;
  return false;
#endif
}

// The diagnostic caller holds a reference to the live sdhc1 instance.
extern "C" int native_sdcc_cache_trial(NativeSdcc *device, uint64_t first,
                                      const uint8_t *digest, const void *page) {
  return device && device == gSdccInstance && device->cacheTrial(first, digest, page) ? 1 : 0;
}

// The six weak-imported symbols RamBlock's PersistOverlay resolves at link
// time (drivers/RamBlock/NativeRamBlock.cpp). Same C contract, sdhc1
// transport. gpt_check's zero-is-intact convention is RamBlock's (SPEC 3.7).
extern "C" {
unsigned native_ufs_store_mode(void) {
  NativeSdcc *d = gSdccInstance;
  return d ? d->storeMode() : 0;
}
int native_ufs_store_open(uint64_t blocks, uint64_t *first, const char **why) {
  NativeSdcc *d = gSdccInstance;
  return d ? d->storeOpen(blocks, first, why) : 0;
}
int native_ufs_store_read(uint64_t block, uint32_t count, void *dst) {
  NativeSdcc *d = gSdccInstance;
  return d && d->storeRead(block, count, dst) ? 1 : 0;
}
int native_ufs_store_write(uint64_t block, uint32_t count, const void *src) {
  NativeSdcc *d = gSdccInstance;
  return d && d->storeWrite(block, count, src) ? 1 : 0;
}
int native_ufs_store_sync(void) {
  NativeSdcc *d = gSdccInstance;
  return d && d->storeSync() ? 1 : 0;
}
unsigned native_ufs_store_gpt_check(void) {
  NativeSdcc *d = gSdccInstance;
  return d ? d->storeGptCheck() : 0xff;
}
}
