// SPDX-License-Identifier: BSD-2-Clause-Patent
#ifndef Y35A_SDCC_CACHE_SUBDEV_V1_H
#define Y35A_SDCC_CACHE_SUBDEV_V1_H

#include "y35a_cache_blk_guard_v2.h"
#include "y35a_sdcc_cache_rw_jail_v1.h"

namespace sdcc {

// v127 Goal 5. Bounded, freestanding port of the g5rw serializer.
namespace g5rw {
enum { G5RW_CAPACITY = 2048, G5RW_MAX_RANGES = 8, G5RW_MAX_EVENTS = 3 };

/* Raw UTF-8, including any embedded NUL or final newline in the observation. */
struct g5rw_text {
    const char *data;
    size_t len;
};

struct g5rw_event {
    struct g5rw_text op, path, nonce, marker, sha256;
    uint64_t bytes;  /* Observed I/O count, independent of marker.len. */
};

struct g5rw_range {
    uint64_t first, count;  /* Absolute sector and sector count at dispatch. */
};

// Supplied synchronously by the trusted filesystem observer. All slices
// stay valid only for the duration of stageEvidence(). No I/O counters or
// grant status can be injected by this caller.
struct Observations {
    uint64_t incarnation;
    g5rw_text device, volume_uuid;
    bool fsck_clean, boot2, cold_reboot;
    uint64_t ipad54_hits;
    size_t event_count;
    g5rw_event events[G5RW_MAX_EVENTS];
};

struct g5rw_boot {
    uint64_t incarnation;
    bool fault_latched;
    uint64_t outside_cache_writes, grant_revocations, timeouts, short_writes;
    size_t range_count;
    g5rw_range ranges[G5RW_MAX_RANGES];
    char guid[36];
};

// GPT stores the first three fields in little-endian order.
inline void partitionGuid(char *dst, const uint8_t *raw) {
    static const uint8_t order[] = {3,2,1,0, 5,4, 7,6, 8,9, 10,11,12,13,14,15};
    static const char hex[] = "0123456789ABCDEF";
    for (unsigned i = 0; i < 16; ++i) {
        if (i == 4 || i == 6 || i == 8 || i == 10) *dst++ = '-';
        const uint8_t byte = raw[order[i]];
        *dst++ = hex[byte >> 4];
        *dst++ = hex[byte & 15];
    }
}

struct writer {
    char *dst;
    size_t used, limit;
    bool failed;
};

inline void put(struct writer *out, char c)
{
    if (out->used == out->limit) {
        out->failed = true;
        return;
    }
    if (out->dst) out->dst[out->used] = c;
    ++out->used;
}

/* Only fixed syntax uses NUL termination. All observations are byte slices. */
inline void literal(struct writer *out, const char *s)
{
    while (*s) put(out, *s++);
}

inline void number(struct writer *out, uint64_t value)
{
    char digits[20];
    size_t n = 0;
    do {
        digits[n++] = (char)('0' + value % 10);
        value /= 10;
    } while (value);
    while (n) put(out, digits[--n]);
}

inline void escape_unit(struct writer *out, uint32_t unit)
{
    static const char hex[] = "0123456789abcdef";
    literal(out, "\\u");
    for (int shift = 12; shift >= 0; shift -= 4)
        put(out, hex[(unit >> shift) & 15]);
}

/* Decode one scalar. Reject truncated, overlong and surrogate encodings. */
inline uint32_t next_scalar(const unsigned char *bytes, size_t len, size_t *pos)
{
    unsigned lead = bytes[(*pos)++];
    if (lead < 0x80) return lead;
    if (lead < 0xc2 || lead > 0xf4) return UINT32_MAX;
    unsigned more = 1;
    if (lead >= 0xe0) more = 2;
    if (lead >= 0xf0) more = 3;
    if (more > len - *pos) return UINT32_MAX;
    uint32_t value = lead & (0x3fu >> more);
    for (unsigned i = 0; i < more; ++i) {
        unsigned byte = bytes[(*pos)++];
        if ((byte & 0xc0) != 0x80) return UINT32_MAX;
        value = (value << 6) | (byte & 0x3f);
    }
    if ((more == 2 && value < 0x800) || (more == 3 && value < 0x10000) ||
        (value >= 0xd800 && value <= 0xdfff) || value > 0x10ffff)
        return UINT32_MAX;
    return value;
}

inline void quoted(struct writer *out, struct g5rw_text text)
{
    /* ASCII JSON also protects splitlines() from U+0085, U+2028 and U+2029. */
    if (!text.data || !text.len || text.len > out->limit - out->used) {
        out->failed = true;
        return;
    }
    const unsigned char *bytes = (const unsigned char *)text.data;
    put(out, '"');
    for (size_t pos = 0; pos < text.len && !out->failed;) {
        uint32_t c = next_scalar(bytes, text.len, &pos);
        if (c == UINT32_MAX) {
            out->failed = true;
            return;
        }
        if (c >= 0x20 && c <= 0x7e) {
            if (c == '"' || c == '\\') put(out, '\\');
            put(out, (char)c);
        } else if (c <= 0xffff) {
            escape_unit(out, c);
        } else {
            c -= 0x10000;
            escape_unit(out, 0xd800 + (c >> 10));
            escape_unit(out, 0xdc00 + (c & 0x3ff));
        }
    }
    put(out, '"');
}

inline void event(struct writer *out, const struct g5rw_event *e)
{
    if (e->sha256.len != 64) {
        out->failed = true;
        return;
    }
    literal(out, "{\"op\":");
    quoted(out, e->op);
    literal(out, ",\"path\":");
    quoted(out, e->path);
    literal(out, ",\"nonce\":");
    quoted(out, e->nonce);
    literal(out, ",\"marker\":");
    quoted(out, e->marker);
    literal(out, ",\"bytes\":");
    number(out, e->bytes);
    literal(out, ",\"sha256\":");
    quoted(out, e->sha256);
    put(out, '}');
}

inline void render(struct writer *out, const g5rw_boot *boot, const Observations *fs)
{
    literal(out, "Y35A-G5-RW {\"device\":");
    // The B3 summary identifies the provisioned profile. The v2 mount
    // gate has already checked this one backup digest, GPT GUID and
    // volumeVerified. Full captures use the observer's actual identity.
    const g5rw_text profileDevice = {"efff9d92", 8};
    const g5rw_text profileVolume = {"DC3A5DF3-0510-3C87-97A0-A82731E3C777", 36};
    quoted(out, fs ? fs->device : profileDevice);
    literal(out, ",\"cache_rw\":");
    literal(out, "true");  // Only reachable after an accepted RW mount.
    literal(out, ",\"incarnation\":");
    number(out, boot->incarnation);
    literal(out, ",\"volume_uuid\":");
    quoted(out, fs ? fs->volume_uuid : profileVolume);
    literal(out, ",\"partition_guid\":");
    quoted(out, {boot->guid, sizeof(boot->guid)});
    if (fs) {
        literal(out, ",\"fsck_clean\":");
        literal(out, fs->fsck_clean ? "true" : "false");
        literal(out, ",\"ipad54_hits\":");
        number(out, fs->ipad54_hits);
    }
    literal(out, ",\"fault_latched\":");
    literal(out, boot->fault_latched ? "true" : "false");
    literal(out, ",\"outside_cache_writes\":");
    number(out, boot->outside_cache_writes);
    literal(out, ",\"grant_revocations\":");
    number(out, boot->grant_revocations);
    literal(out, ",\"timeouts\":");
    number(out, boot->timeouts);
    literal(out, ",\"short_writes\":");
    number(out, boot->short_writes);
    literal(out, ",\"write_lba_ranges\":[");
    for (size_t i = 0; i < boot->range_count; ++i) {
        const struct g5rw_range *range = &boot->ranges[i];
        if (!range->count || range->count - 1 > UINT64_MAX - range->first) {
            out->failed = true;
            return;
        }
        if (i) put(out, ',');
        put(out, '[');
        number(out, range->first);
        put(out, ',');
        number(out, range->first + (range->count - 1));
        put(out, ']');
    }
    put(out, ']');
    if (!fs) {
        literal(out, "}\n");
        return;
    }
    if (fs->boot2) {
        literal(out, ",\"cold_reboot\":");
        literal(out, fs->cold_reboot ? "true" : "false");
    }
    literal(out, ",\"events\":[");
    for (size_t i = 0; i < fs->event_count; ++i) {
        if (i) put(out, ',');
        event(out, &fs->events[i]);
    }
    literal(out, "]}\n");
}

inline size_t g5rw_format(char *dst, size_t capacity, const g5rw_boot *boot,
                           const Observations *fs) {
    if (!dst || !capacity || !boot || !boot->incarnation ||
        boot->range_count > G5RW_MAX_RANGES ||
        (fs && (!boot->range_count || fs->incarnation != boot->incarnation ||
                fs->event_count != (fs->boot2 ? G5RW_MAX_EVENTS : 1))))
        return 0;

    // Preflight immutable slices. No partial JSON is ever published.
    if (capacity > G5RW_CAPACITY) capacity = G5RW_CAPACITY;
    writer out = {nullptr, 0, capacity - 1, false};
    render(&out, boot, fs);
    if (out.failed) return 0;
    out.dst = dst;
    out.used = 0;
    render(&out, boot, fs);
    if (out.failed) return 0;
    dst[out.used] = 0;
    return out.used;
}
}  // namespace g5rw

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
        y35a_sdcc_cache_trial_line(line, lineBytes) ||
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
    trace.incarnation = domain.incarnation;
    g5rw::partitionGuid(trace.guid, target.partition_guid);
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
    if (!failure) {
      failure = reason ? reason : EIO;
      if (recheck) {
        trace.fault_latched = true;
        trace.grant_revocations = 1;  // one non-renewable grant per mount
        if (failure == ETIMEDOUT) trace.timeouts = 1;
      }
    }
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

  // Called once per write at the transport boundary. Record attempted
  // sectors even on a short return. A rejected map never reaches here.
  void recordWrite(uint32_t lba, uint32_t count, uint64_t transferred) {
    if (!recheck || taken) return;
    if (staged) trace.fault_latched = true;  // stale filesystem observation
    if (transferred != uint64_t(count) * 512) {
      trace.fault_latched = true;
      if (trace.short_writes != UINT64_MAX) ++trace.short_writes;
    }
    if (!count || lba < target.first_lba || uint64_t(lba) + count - 1 > target.last_lba) {
      trace.fault_latched = true;
      if (trace.outside_cache_writes != UINT64_MAX) ++trace.outside_cache_writes;
      return;
    }
    // Exact union of adjacent or overlapping half-open intervals. Both
    // endpoints are bounded by the validated 512-byte partition extent.
    uint64_t first = lba, end = first + count;
    for (size_t i = 0; i < trace.range_count;) {
      const g5rw::g5rw_range span = trace.ranges[i];
      const uint64_t limit = span.first + span.count;
      if (end < span.first || first > limit) {
        ++i;
        continue;
      }
      if (span.first < first) first = span.first;
      if (limit > end) end = limit;
      trace.ranges[i] = trace.ranges[--trace.range_count];
    }
    if (trace.range_count == g5rw::G5RW_MAX_RANGES) {
      trace.fault_latched = true;  // never grade a truncated set as complete
      return;
    }
    trace.ranges[trace.range_count++] = {first, end - first};
  }

  // Serialize while the caller owns its slices. A later write or revoke
  // invalidates the snapshot. Never keep caller pointers across this gate.
  bool stageEvidence(const g5rw::Observations &fs) {
    if (!active() || domain.busy || domain.dirty || trace.fault_latched || staged || taken)
      return false;
    staged = g5rw::g5rw_format(line, sizeof(line), &trace, &fs) != 0;
    if (!staged) trace.fault_latched = true;
    return staged;
  }

  // Both stop paths reach here after close(). A clean close retires the
  // grant normally. An I/O failure or unexpected revocation is a fault.
  const char *takeTelemetry() {
    if (!recheck || active() || domain.busy || taken) return nullptr;
    taken = true;
    if (failure || domain.poisoned || domain.dirty) trace.fault_latched = true;
    if (staged && !trace.fault_latched) return line;
    return g5rw::g5rw_format(line, sizeof(line), &trace, nullptr) ? line : nullptr;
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
  g5rw::g5rw_boot trace{};
  char line[g5rw::G5RW_CAPACITY]{};
  bool staged = false, taken = false;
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
  sdcc::CacheSubdevice mixed;
  CHECK(!m.mount(mixed, rec, "-v y35a_cache_rw=1 sdccw=1 y35a_cache_trial=1 y35a_cache_mode=write")
        && !mixed.isWritable() && !m.probes);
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

// Called by a trusted kernel observer holding a live reference to the controller.
class NativeSdcc;
extern "C" bool native_sdcc_cache_observe(NativeSdcc *, const sdcc::g5rw::Observations *);

#endif  // Y35A_SDCC_CACHE_SUBDEV_V1_H
