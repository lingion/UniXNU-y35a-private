// SPDX-License-Identifier: BSD-2-Clause-Patent
#ifndef Y35A_SDCC_CACHE_SUBDEV_V1_H
#define Y35A_SDCC_CACHE_SUBDEV_V1_H

#include "y35a_cache_blk_guard_v2.h"
#include "y35a_sdcc_cache_rw_jail_v1.h"

namespace sdcc {

// Trusted boot owner supplies only the independent part of the v2 proof.
// unixnu,cache-mount-v2 is a fixed byte record, never a native struct with
// pointers or a saved session. Advance incarnation even on storage reuse.
struct CacheMountRecord {
  uint8_t version[8];                 // Y35ACM02
  uint8_t incarnation[8];             // nonzero LE64
  uint8_t diskGuid[16], typeGuid[16], partitionGuid[16];  // GPT wire order
  uint8_t backupBytes[8], backupSha256[32];              // LE64, raw digest
  uint8_t backupVerified, volumeVerified, userAuthorized, reserved;
};
static_assert(sizeof(CacheMountRecord) == 108, "cache mount record layout");
static_assert(Y35A_SDCC_CACHE_SECTORS == Y35A_CACHE_V2_SECTORS &&
              Y35A_SDCC_CACHE_SECTOR_BYTES == Y35A_CACHE_V2_SECTOR_BYTES &&
              Y35A_CACHE_V2_MAX_BLOCKS <= 65535, "cache transport geometry");

// One stable instance per controller. Serialize every call, including status,
// verification, descriptor copies and shutdown, on the controller gate.
class CacheSubdevice {
 public:
  // Check both live GPTs, the card and flush support. Fill only media evidence
  // on mount. A null output requests a fresh check of the same pin.
  using Verify = bool (*)(void *, const y35a_cache_v2_target &, y35a_cache_v2_proof *);
  CacheSubdevice() = default;
  CacheSubdevice(const CacheSubdevice &) = delete;
  CacheSubdevice &operator=(const CacheSubdevice &) = delete;

  bool mount(const CacheMountRecord &record, const char *line, size_t lineBytes,
             bool trial, const y35a_cache_v2_ops &ops, Verify verify) {
    if (attempted) return false;
    attempted = true;
    if (trial || !verify || !ops.ctx || !y35a_sdcc_cache_rw_requested(line, lineBytes) ||
        memcmp(record.version, "Y35ACM02", 8) || record.reserved ||
        record.userAuthorized != 1) return false;
    domain.incarnation = little64(record.incarnation);
    auto &pin = domain.pin;
    pin.first_lba = Y35A_SDCC_CACHE_FIRST_LBA;
    pin.last_lba = Y35A_SDCC_CACHE_LAST_LBA;
    memcpy(pin.partition_guid, record.partitionGuid, 16);
    memcpy(pin.type_guid, record.typeGuid, 16);
    memcpy(pin.disk_guid, record.diskGuid, 16);
    y35a_cache_v2_proof proof{};
    if (y35a_cache_v2_begin(&domain, &proof) != Y35A_CACHE_V2_OK) return false;
    if (!verify(ops.ctx, pin, &proof)) {
      y35a_cache_v2_revoke(&domain);
      return false;
    }
    proof.backup_bytes = little64(record.backupBytes);
    memcpy(proof.backup_sha256, record.backupSha256, sizeof(proof.backup_sha256));
    proof.backup_verified = record.backupVerified;
    proof.volume_verified = record.volumeVerified;
    proof.user_authorized = record.userAuthorized;
    proof.rw_enabled = 1;  // strict boot-word parser above
    if (y35a_cache_v2_init(&domain, &proof, &ops, &grant) != Y35A_CACHE_V2_OK) return false;
    target.first_lba = pin.first_lba;
    target.last_lba = pin.last_lba;
    memcpy(target.partition_guid, pin.partition_guid, 16);
    target.y35a_cache_rw = proof.rw_enabled;
    target.gpt_verified = proof.mirrors_verified;
    if (domain.mode != Y35A_CACHE_V2_RW ||
        y35a_sdcc_cache_check_lba(&target, pin.first_lba, Y35A_SDCC_CACHE_SECTORS,
                                  Y35A_SDCC_CACHE_BYTES)) {
      y35a_cache_v2_revoke(&domain);
      return false;
    }
    recheck = verify;
    return true;
  }

  bool active() const {
    return recheck && !failure && domain.mode == Y35A_CACHE_V2_RW &&
           y35a_cache_v2_live(&domain, grant);
  }

  bool isWritable() {
    if (!active() || domain.busy) return false;
    if (!y35a_cache_v2_accept(&domain, grant) || !y35a_cache_v2_writable(&domain, grant) ||
        !recheck(domain.ops.ctx, domain.pin, nullptr) || !active()) {
      revoke(EIO);
      return false;
    }
    return true;
  }

  // A private controller callback may issue commands only inside v2 I/O.
  bool dispatching(bool write) const {
    return active() && domain.busy && (!write || domain.dirty);
  }

  void revoke(int reason) {
    if (!failure) failure = reason ? reason : EIO;
    if (domain.mode != Y35A_CACHE_V2_CLOSED) y35a_cache_v2_revoke(&domain);
  }

  int synchronizeCache() {
    if (!isWritable()) return failure ? failure : EROFS;
    return finish(y35a_cache_v2_sync(&domain, grant));
  }

  int close() {
    if (!active()) return failure;
    const int rc = synchronizeCache();
    if (!rc) y35a_cache_v2_revoke(&domain);
    return rc;
  }

  // Descriptor has the IOMemoryDescriptor getLength/readBytes/writeBytes API.
  // Sector indices are relative. Check the whole range before the first GPT
  // read, descriptor copy or narrowing conversion.
  template <class Descriptor>
  int transfer(unsigned op, uint64_t block, uint64_t count, Descriptor &buffer,
               void *stage, size_t stageBytes, uint64_t &actual) {
    actual = 0;
    if (!active()) return EROFS;
    const bool write = op == Y35A_CACHE_V2_WRITE;
    uint64_t absolute = 0;
    if ((!write && op != Y35A_CACHE_V2_READ) ||
        y35a_sdcc_cache_map_child(&target, block, count, buffer.getLength(), &absolute))
      return EINVAL;
    const uintptr_t addr = reinterpret_cast<uintptr_t>(stage);
    const uintptr_t state = reinterpret_cast<uintptr_t>(this);
    if (!stage || addr % 512 || stageBytes < 512 || stageBytes % 512 ||
        stageBytes - 1 > UINTPTR_MAX - addr ||
        (addr <= state ? state - addr < stageBytes : addr - state < sizeof(*this)))
      return EINVAL;
    const uint64_t limit = stageBytes / 512 < Y35A_CACHE_V2_MAX_BLOCKS
                               ? stageBytes / 512 : Y35A_CACHE_V2_MAX_BLOCKS;
    if (!isWritable()) return failure ? failure : EROFS;
    // After map_child, done, absolute + done and done * 512 are bounded
    // by the verified extent. The staging area is reused at offset zero.
    for (uint64_t done = 0; done < count;) {
      const uint64_t chunk = count - done < limit ? count - done : limit;
      const size_t bytes = static_cast<size_t>(chunk * 512);
      const uint64_t offset = done * 512;
      if (write && buffer.readBytes(offset, stage, bytes) != bytes) {
        revoke(EIO);
        return failure;
      }
      const int rc = finish(y35a_cache_v2_io(&domain, grant, Y35A_CACHE_V2_ABSOLUTE,
                                              op, absolute + done, chunk, stage, bytes));
      if (rc) return rc;
      if (!write && buffer.writeBytes(offset, stage, bytes) != bytes) {
        revoke(EIO);
        return failure;
      }
      done += chunk;
      if (!write) actual = done * 512;
    }
    // Preserve v1 write-through semantics. A failed flush leaves the written
    // prefix uncertain. Never report it as durable or retry it here.
    if (write) {
      const int rc = finish(y35a_cache_v2_flush(&domain, grant));
      if (rc) return rc;
      actual = count * 512;
    }
    return 0;
  }

 private:
  static uint64_t little64(const uint8_t *p) {
    uint64_t value = 0;
    for (unsigned i = 0; i < 8; ++i) value |= uint64_t(p[i]) << (8 * i);
    return value;
  }
  int finish(int rc) {
    if (rc == Y35A_CACHE_V2_OK && active()) return 0;
    revoke(rc == Y35A_CACHE_V2_TIMEOUT ? ETIMEDOUT : EIO);
    return failure;
  }
  y35a_cache_v2_domain domain{};
  y35a_cache_v2_guard grant{};
  y35a_sdcc_cache_target target{};
  Verify recheck = nullptr;
  bool attempted = false;
  int failure = 0;
};
}  // namespace sdcc

#if defined(Y35A_SDCC_CACHE_SUBDEV_SELFTEST) && !defined(KERNEL)
#include <initializer_list>
#include <stdio.h>
#include <stdlib.h>

namespace {
void check(bool ok, int line) {
  if (!ok) {
    fprintf(stderr, "cache subdevice check failed on line %d\n", line);
    exit(1);
  }
}
#define CHECK(x) check((x), __LINE__)
constexpr unsigned Read = Y35A_CACHE_V2_READ, Write = Y35A_CACHE_V2_WRITE;
constexpr char enabled[] = "-v y35a_cache_rw=1";
alignas(512) uint8_t stage[65536 * 512];

sdcc::CacheMountRecord testRecord() {
  const uint8_t guid[16] = {0xf4,0x9a,0xa0,0xff,0x61,0x1e,0xae,0x61,
                            0xec,0x82,0x31,0xbc,0x1a,0x3c,0x7d,0xa3};
  const uint8_t sha[32] = {
    0x25,0x0c,0x9e,0xfd,0xd9,0xf3,0x23,0xd2,0x7c,0x25,0x15,0x07,0x82,0xdf,0xfc,0x19,
    0x9c,0x93,0x9b,0xc6,0xe8,0xb2,0x86,0x9c,0xb9,0xb6,0x34,0xe7,0x7a,0x52,0xe8,0xef
  };
  sdcc::CacheMountRecord rec{};
  memcpy(rec.version, "Y35ACM02", 8);
  rec.incarnation[0] = rec.diskGuid[0] = rec.typeGuid[1] = 1;
  memcpy(rec.partitionGuid, guid, 16);
  memcpy(rec.backupSha256, sha, 32);
  for (unsigned i = 0; i < 8; ++i) rec.backupBytes[i] = uint8_t(157286400ULL >> (8 * i));
  rec.backupVerified = rec.volumeVerified = rec.userAuthorized = 1;
  return rec;
}

// Generate a sector-specific pattern and check every byte on readback.
struct Pattern {
  uint64_t bytes;
  unsigned pass;
  uint64_t getLength() const { return bytes; }
  void fill(uint64_t offset, uint8_t *p) const {
    const uint64_t sector = offset / 512;
    memset(p, int((sector + pass) % 251), 512);
    memcpy(p, &sector, sizeof(sector));
  }
  size_t readBytes(uint64_t offset, void *dst, size_t n) const {
    CHECK(offset <= bytes && n <= bytes - offset);
    for (size_t i = 0; i < n; i += 512) fill(offset + i, static_cast<uint8_t *>(dst) + i);
    return n;
  }
  size_t writeBytes(uint64_t offset, const void *src, size_t n) const {
    CHECK(offset <= bytes && n <= bytes - offset);
    uint8_t expected[512];
    for (size_t i = 0; i < n; i += 512) {
      fill(offset + i, expected);
      CHECK(!memcmp(expected, static_cast<const uint8_t *>(src) + i, 512));
    }
    return n;
  }
};

struct Media {
  enum Fault { None, ShortSecond, IoError, Late, FlushError, DatError, BadR1, LateFlush, Stuck };
  Fault fault = None;
  uint64_t now = 1;
  unsigned calls = 0, probes = 0, flushes = 0, polls = 0;
  bool pair = true, ready = true;
  uint32_t lbas[8]{}, counts[8]{};
  uint8_t *pending = nullptr, *durable = nullptr;
  static Media &get(void *p) { return *static_cast<Media *>(p); }
  static bool verify(void *ctx, const y35a_cache_v2_target &pin, y35a_cache_v2_proof *p) {
    Media &m = get(ctx);
    ++m.probes;
    if (!p) return m.pair;
    p->card_sectors = 30535680;
    p->sector_bytes = 512;
    p->first_usable = 34;
    p->last_usable = 30535646;
    p->primary.target = pin;
    p->primary.verified = 1;
    for (unsigned i = 0; i < 5; ++i) p->primary.name_utf16le[i * 2] = "cache"[i];
    p->backup = p->primary;
    p->backup.verified = m.pair;
    p->media_verified = p->mirrors_verified = p->unique_nonoverlap = 1;
    p->cache_enabled = p->flush_supported = 1;
    return true;
  }
  static uint64_t io(void *ctx, unsigned op, uint32_t lba, uint32_t n, void *p, uint64_t end) {
    Media &m = get(ctx);
    CHECK(n && n <= 65535 && lba >= 6946816 && uint64_t(lba) + n <= 7254016);
    CHECK(m.calls < 8 && m.now < end);
    m.lbas[m.calls] = lba;
    m.counts[m.calls++] = n;
    const size_t bytes = size_t(n) * 512;
    if (m.fault == ShortSecond && m.calls == 2) return bytes - 1;
    if (m.fault == IoError) return 0;
    if (m.fault == Late) m.now = end;
    if (m.pending) {
      uint8_t *at = m.pending + size_t(lba - 6946816) * 512;
      if (op == Write) memcpy(at, p, bytes);
      else memcpy(p, at, bytes);
    }
    return bytes;
  }
  static int flush(void *ctx, uint32_t arg, uint64_t end) {
    Media &m = get(ctx);
    CHECK(arg == 0x03200101u && end - m.now == 30000);
    ++m.flushes;
    if (m.fault == LateFlush) m.now = end;
    return m.fault != FlushError;
  }
  static uint32_t status(void *ctx, uint64_t) {
    Media &m = get(ctx);
    ++m.polls;
    if (m.fault == BadR1) return 0x980;
    if (m.fault == Stuck || m.polls % 2) return 0xe00;
    if (m.pending) memcpy(m.durable, m.pending, 157286400);
    return 0x900;
  }
  bool mount(sdcc::CacheSubdevice &dev, const sdcc::CacheMountRecord &record,
             const char *line = enabled, bool trial = false) {
    const y35a_cache_v2_ops ops = {
      this, [](void *ctx) { return get(ctx).now; }, 1000, io,
      [](void *ctx) -> int { return get(ctx).ready; }, flush,
      [](void *ctx, uint64_t) -> int { return get(ctx).fault != DatError; }, status
    };
    return dev.mount(record, line, strlen(line) + 1, trial, ops, verify);
  }
};

void checkGates() {
  Media m;
  const auto rec = testRecord();
  for (const char *line : {"", "y35a_cache_rw=0", "y35a_cache_rw=01",
                          "y35a_cache_rw=1 y35a_cache_rw=0"}) {
    sdcc::CacheSubdevice disabled;
    CHECK(!m.mount(disabled, rec, line) && !disabled.isWritable());
  }
  sdcc::CacheSubdevice trial, unverified, wrongGuid, noBackup, noVolume;
  CHECK(!m.mount(trial, rec, enabled, true) && !trial.isWritable() && !m.probes);
  m.pair = false;
  CHECK(!m.mount(unverified, rec) && !unverified.isWritable());
  m.pair = true;
  auto bad = rec;
  bad.partitionGuid[15] ^= 1;
  CHECK(!m.mount(wrongGuid, bad));
  bad = rec;
  bad.backupSha256[0] ^= 1;
  CHECK(!m.mount(noBackup, bad));
  bad = rec;
  bad.volumeVerified = 0;
  CHECK(!m.mount(noVolume, bad));
  sdcc::CacheSubdevice dev;
  CHECK(m.mount(dev, rec) && dev.isWritable());
  const unsigned before = m.probes;
  struct Request { uint64_t block, count, bytes; };
  const Request badRanges[] = {
    {307200, 1, 512}, {307199, 2, 1024}, {1, 307200, 157286400}, {0, 0, 0},
    {0, 1, 511}, {0, 1, 513}, {6946816, 1, 512}, {UINT64_MAX, 2, 1024},
    {0, UINT64_MAX, UINT64_MAX}, {0, (1ULL << 55) + 1, 512}, {0, 65536, 512}
  };
  uint64_t done = 1;
  for (auto req : badRanges) {
    Pattern b{req.bytes, 1};
    for (unsigned op : {Read, Write}) {
      CHECK(dev.transfer(op, req.block, req.count, b, stage, sizeof(stage), done) == EINVAL);
      CHECK(!done && !m.calls && !m.flushes && before == m.probes);
    }
  }
  Pattern one{512, 1};
  CHECK(dev.transfer(Write, 0, 1, one, stage + 1, 512, done) == EINVAL);
  CHECK(!dev.transfer(Write, 0, 1, one, stage, 512, done) && done == 512);
  CHECK(!dev.transfer(Write, 307199, 1, one, stage, 512, done) && done == 512);
  CHECK(m.lbas[0] == 6946816 && m.lbas[1] == 7254015 && m.flushes == 2);
  Pattern large{65536ULL * 512, 1};
  CHECK(!dev.transfer(Write, 307200 - 65536, 65536, large, stage, sizeof(stage), done));
  CHECK(done == large.bytes && m.calls == 4 && m.flushes == 3);
  CHECK(m.lbas[2] == 7254016 - 65536 && m.counts[2] == 65535);
  CHECK(m.lbas[3] == 7254015 && m.counts[3] == 1);
  m.pair = false;
  CHECK(!dev.isWritable());
  m.pair = true;
  CHECK(!dev.isWritable() && !m.mount(dev, rec));
  CHECK(dev.transfer(Write, 1, 1, one, stage, 512, done) == EROFS && m.calls == 4);
}

void checkFailures() {
  for (auto fault : {Media::ShortSecond, Media::IoError, Media::Late, Media::FlushError,
                     Media::DatError, Media::BadR1, Media::LateFlush, Media::Stuck}) {
    Media m;
    sdcc::CacheSubdevice dev;
    CHECK(m.mount(dev, testRecord()));
    m.fault = fault;
    Pattern p{1536, 1};
    uint64_t done = 0;
    const bool late = fault == Media::Late || fault == Media::LateFlush || fault == Media::Stuck;
    const int expected = late ? ETIMEDOUT : EIO;
    const unsigned op = fault == Media::IoError ? Read : Write;
    CHECK(dev.transfer(op, 71, 3, p, stage, 512, done) == expected);
    CHECK(done == 0 && !dev.isWritable() && dev.synchronizeCache() == expected);
    if (fault == Media::ShortSecond) CHECK(m.calls == 2 && !m.flushes);
    if (fault == Media::Stuck) CHECK(m.polls == 65535);
    const unsigned before = m.calls;
    m.fault = Media::None;
    CHECK(dev.transfer(Write, 71, 3, p, stage, 512, done) == EROFS && before == m.calls);
    CHECK(!m.mount(dev, testRecord()));
  }
  Media m;
  sdcc::CacheSubdevice dev;
  CHECK(m.mount(dev, testRecord()));
  m.now = UINT64_MAX - 5;
  Pattern p{512, 1};
  uint64_t done = 0;
  CHECK(dev.transfer(Write, 0, 1, p, stage, 512, done) == ETIMEDOUT);
  CHECK(!m.calls && !dev.isWritable());
}

void checkPersistence() {
  auto *disk = static_cast<uint8_t *>(calloc(1, 157286400));
  auto *ram = static_cast<uint8_t *>(malloc(157286400));
  CHECK(disk && ram);
  for (unsigned pass = 1; pass <= 2; ++pass) {
    Media m;
    m.durable = disk;
    m.pending = ram;
    memcpy(ram, disk, 157286400);
    auto rec = testRecord();
    rec.incarnation[0] = uint8_t(pass);
    sdcc::CacheSubdevice dev;
    CHECK(m.mount(dev, rec) && dev.isWritable());
    uint64_t done = 0;
    Pattern all{157286400, pass - 1};
    if (pass == 2) {
      CHECK(!dev.transfer(Read, 0, 307200, all, stage, sizeof(stage), done));
      CHECK(done == all.bytes && m.calls == 5);
    }
    all.pass = pass;
    m.calls = 0;
    CHECK(!dev.transfer(Write, 0, 307200, all, stage, sizeof(stage), done));
    CHECK(done == all.bytes && m.calls == 5 && m.flushes == 1 && m.polls == 2);
    for (unsigned i = 0; i < 5; ++i) {
      CHECK(m.lbas[i] == 6946816 + i * 65535);
      CHECK(m.counts[i] == (i < 4 ? 65535u : 45060u));
    }
    CHECK(!dev.synchronizeCache());
    memset(ram, 0, 157286400);
    memcpy(ram, disk, 157286400);
    m.calls = 0;
    CHECK(!dev.transfer(Read, 0, 307200, all, stage, sizeof(stage), done));
    CHECK(done == all.bytes && m.calls == 5 && !dev.close() && !dev.isWritable());
    memset(ram, 0, 157286400);
    printf("pass %u: 157286400 bytes, 65535 x 4 + 45060 sectors, flushed and read back\n", pass);
  }
  free(ram);
  free(disk);
}
#undef CHECK
}  // namespace

int main() {
  checkGates();
  checkFailures();
  checkPersistence();
  puts("PASS: mount, range, revocation, timeout, flush, multi-write and persistence");
  return 0;
}
#endif

#endif  // Y35A_SDCC_CACHE_SUBDEV_V1_H
