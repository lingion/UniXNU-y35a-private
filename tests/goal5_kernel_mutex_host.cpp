// Host red/green probe for the Goal 5 kernel-side trial/mount mutex gate.
// Compiles unchanged against the baseline headers (which accept trial+mount)
// and against the patched headers (which must refuse), under ASan/UBSan.
//
// Usage: goal5_kernel_mutex_probe <expect>
//   expect = baseline : every trial+mount line is accepted (RED proof)
//   expect = patched  : every trial+mount line is refused (GREEN proof)
// In both modes a clean rw line mounts and a line without the rw token is refused.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include "y35a_sdcc_cache_subdev_v1.h"

static bool verifyFn(void *, const y35a_cache_v2_target &pin, y35a_cache_v2_proof *p) {
  if (!p) return true;
  p->card_sectors = 30535680;
  p->sector_bytes = 512;
  p->first_usable = 34;
  p->last_usable = 30535646;
  static const uint8_t disk[16] = {0x32,0x1b,0x10,0x98,0xe2,0xbb,0xf2,0x4b,0xa0,0x6e,0x2b,0xb3,0x3d,0x00,0x0c,0x20};
  static const uint8_t type[16] = {0x94,0xc6,0x94,0x55,0x71,0xc8,0x5f,0x4b,0x90,0xb1,0x69,0x0a,0x6f,0x68,0xe0,0xf7};
  static const uint8_t part[16] = {0xf4,0x9a,0xa0,0xff,0x61,0x1e,0xae,0x61,0xec,0x82,0x31,0xbc,0x1a,0x3c,0x7d,0xa3};
  p->primary.target.first_lba = pin.first_lba;
  p->primary.target.last_lba = pin.last_lba;
  memcpy(p->primary.target.disk_guid, pin.disk_guid, 16);
  memcpy(p->primary.target.type_guid, pin.type_guid, 16);
  memcpy(p->primary.target.partition_guid, pin.partition_guid, 16);
  (void)disk; (void)type; (void)part;
  for (unsigned i = 0; i < 5; ++i) p->primary.name_utf16le[i * 2] = "cache"[i];
  p->primary.verified = 1;
  p->backup = p->primary;
  p->media_verified = p->mirrors_verified = p->unique_nonoverlap = 1;
  p->cache_enabled = p->flush_supported = 1;
  return true;
}

static sdcc::CacheMountRecord record() {
  static const uint8_t sha[32] = {
    0x25,0x0c,0x9e,0xfd,0xd9,0xf3,0x23,0xd2,0x7c,0x25,0x15,0x07,0x82,0xdf,0xfc,0x19,
    0x9c,0x93,0x9b,0xc6,0xe8,0xb2,0x86,0x9c,0xb9,0xb6,0x34,0xe7,0x7a,0x52,0xe8,0xef};
  static const uint8_t disk[16] = {0x32,0x1b,0x10,0x98,0xe2,0xbb,0xf2,0x4b,0xa0,0x6e,0x2b,0xb3,0x3d,0x00,0x0c,0x20};
  static const uint8_t type[16] = {0x94,0xc6,0x94,0x55,0x71,0xc8,0x5f,0x4b,0x90,0xb1,0x69,0x0a,0x6f,0x68,0xe0,0xf7};
  static const uint8_t part[16] = {0xf4,0x9a,0xa0,0xff,0x61,0x1e,0xae,0x61,0xec,0x82,0x31,0xbc,0x1a,0x3c,0x7d,0xa3};
  sdcc::CacheMountRecord r{};
  memcpy(r.version, "Y35ACM02", 8);
  r.incarnation[0] = 3;
  memcpy(r.diskGuid, disk, 16);
  memcpy(r.typeGuid, type, 16);
  memcpy(r.partitionGuid, part, 16);
  r.backupBytes[2] = 0x60; r.backupBytes[3] = 0x09;
  memcpy(r.backupSha256, sha, 32);
  r.backupVerified = r.volumeVerified = r.userAuthorized = 1;
  return r;
}

static int mountOne(const std::string &line, bool trialFlag) {
  y35a_cache_v2_ops ops{};
  ops.ctx = reinterpret_cast<void *>(1);
  ops.now_ms = [](void *) -> uint64_t { return 1; };
  ops.transfer_ms = 30000;
  ops.transfer = [](void *, unsigned, uint32_t, uint32_t, void *, uint64_t) -> uint64_t { std::abort(); };
  ops.cache_ready = [](void *) -> int { return 1; };
  ops.cmd6 = [](void *, uint32_t, uint64_t) -> int { std::abort(); };
  ops.wait_dat = [](void *, uint64_t) -> int { std::abort(); };
  ops.cmd13 = [](void *, uint64_t) -> uint32_t { std::abort(); };
  sdcc::CacheSubdevice dev;
  return dev.mount(record(), line.c_str(), line.size() + 1, trialFlag, ops, verifyFn) ? 1 : 0;
}

struct Case {
  const char *label;
  std::string line;
  bool trialFlag;
  int baselineAccept;  // 1 = baseline mounts, 0 = baseline refuses
  int patchedAccept;   // 1 = patched mounts, 0 = patched refuses
};

int main(int argc, char **argv) {
  const std::string mode = argc > 1 ? argv[1] : "patched";
  const bool patched = mode == "patched";
  const std::string base = "serial=3 cpus=4 rd=disk0s33 y35a_m7=0xff0f "
                           "y35a_logical_canvas=2 vm_compressor=2 y35a_cache_rw=1";
  const Case cases[] = {
    {"clean-rw", base, false, 1, 1},
    {"trial-flag", base, true, 0, 0},
    {"mixed-sdccw", base + " sdccw=1", false, 1, 0},
    {"mixed-trial", base + " y35a_cache_trial=1", false, 1, 0},
    {"mixed-mode", base + " y35a_cache_mode=write", false, 1, 0},
    {"mixed-restore", base + " y35a_cache_restore=1", false, 1, 0},
    {"mixed-full", base + " sdccw=1 y35a_cache_trial=1 y35a_cache_mode=write", false, 1, 0},
    {"mixed-upper", base + " SDCCW=1 Y35A_CACHE_TRIAL=1", false, 1, 0},
    {"mixed-buried", base + " other=y35a_cache_trial=1", false, 1, 0},
    {"no-rw-token", std::string("serial=3 cpus=4 rd=disk0s33 sdccw=1"), false, 0, 0},
  };
  unsigned failures = 0, checks = 0;
  for (const Case &c : cases) {
    const int got = mountOne(c.line, c.trialFlag);
    const int want = patched ? c.patchedAccept : c.baselineAccept;
    ++checks;
    if (got != want) {
      ++failures;
      fprintf(stderr, "FAIL %-14s got=%d want=%d\n", c.label, got, want);
    }
  }
  printf("%s: %u checks, %u failures\n", mode.c_str(), checks, failures);
  return failures ? 1 : 0;
}
