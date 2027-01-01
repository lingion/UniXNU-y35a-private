// SPDX-License-Identifier: BSD-2-Clause-Patent
// NativeQupI2c — kernel shell for the QUP SE I2C engine (see NativeQupI2c.h).
// The transport code is I2cCore.h's QupI2c<QupPorts>, the identical template
// the T1 host suite exercises over the fake SE (Test/i2c_host.cpp) and that
// touch_host case 17 runs under DigitizerBoot. The MMIO window discipline is
// NativeSdcc's: mapDeviceMemoryWithIndex with kIOMapAnywhere|kIOMapInhibitCache
// and a dsb oshst after every posted write.
//
// One qup_i2c5 per board: the engine state lives in the driver's members
// (ports/core/seMapping/gate/slaveAddr, declaration order binding core to
// ports like NativeSdcc's card{ports}). Resources owned per-instance mean
// free() releases exactly this instance's, no global bookkeeping.
#include <IOKit/IODeviceMemory.h>
#include <IOKit/IODeviceTreeSupport.h>
#include <IOKit/IOLib.h>
#include <IOKit/IOLocks.h>
#include <IOKit/IORegistryEntry.h>
#include <libkern/c++/OSData.h>
#include <libkern/c++/OSNumber.h>
#include <kern/clock.h>
#include <mach/mach_time.h>
#include <pexpert/pexpert.h>

// This translation unit exposes the opt-in metadata collector.
// Runtime access still requires y35a_spmi_apid_ro=1.
#ifndef JAP_ENABLE
#define JAP_ENABLE 1
#endif
#include "I2cCore.h"
#include "NativeQupI2c.h"
#include "RpmSmdCore.h"
#include "y35a_qup6_ro_snapshot.h"
#include "y35a_cmdline_bitmap_v1.h"

// Boot-time checkpoints (extern "C" volatiles, NativeSdcc discipline: each
// records one acceptance item without perturbing control flow; read back via
// the proven fastboot staging / GDB observer path).
extern "C" {
volatile uint32_t native_qup_i2c_attached = 0;   // compatible matched the qup_i2c5 nub
volatile uint32_t native_qup_i2c_started = 0;    // start() reached registration
volatile uint32_t native_qup_i2c_dt_child = 0;   // rmi4 grandchild resolved
volatile uint32_t native_qup_i2c_error = 0;      // qup::Err or DtFail code below
volatile uint32_t native_qup_i2c_transfers = 0;  // successful bus transactions
volatile uint32_t native_qup_i2c_failures = 0;   // failed bus transactions
volatile uint32_t native_qup_poll_waits = 0;
volatile uint32_t native_qup_poll_fallbacks = 0;
volatile uint32_t native_qup_i2c_gated = 0;      // Touch and both RPM requests disabled
}

namespace {
constexpr unsigned kSeWindowBytes = 0x600;  // ADT reg[0] length (dtb10 parity)
// clk-freq-in from the stock DTB (19.2 MHz board clock); the 400 kHz output
// is the DT clock-frequency value the T1 divider contract consumes.
constexpr uint32_t kClockSrcHz = 19200000;
constexpr uint32_t kClockBusHz = 400000;

// DT-walk failure codes, extending the qup::Err space in native_qup_i2c_error.
enum : unsigned {
  DtFailMapping = 0x100,  // SE window missing or short
  DtFailRmiNode = 0x101,  // rmi4 child node missing on the DT plane
  DtFailFacts = 0x102,    // reg/dims present but not usable, or publish failed
};

// MSM8916 GCC (QUP5-UPSTREAM-MAP-20261109.md, mainline gcc-msm8916.c).
constexpr uint64_t kGccBase = 0x01800000;
constexpr unsigned kGccMapBytes = 0x46000;     // covers 0x45004 vote register
constexpr unsigned kGccBlsp1AhbVote = 0x45004;  // bit 10 gcc_blsp1_ahb_clk
constexpr unsigned kGccQup5Rcg = 0x06000;       // cmd_rcgr (diagnostic only)
constexpr unsigned kGccQup5Bcr = 0x06018;       // GCC_BLSP1_QUP5_BCR (diagnostic only)
constexpr unsigned kGccQup5Cbcr = 0x06020;      // bit 0 enable, bit 31 CLK_OFF
constexpr uint32_t kBlsp1AhbBit = 1u << 10;
constexpr uint32_t kCbcrEnable = 1u << 0;
constexpr uint32_t kCbcrClkOff = 1u << 31;
constexpr unsigned kClockPollIters = 200;       // x IODelay(10) <= 2 ms

// MSM8916 TLMM (pinctrl@1000000, 122 pins; per-pin window at +pin*0x1000).
constexpr uint64_t kTlmmBase = qup::tlmm::BASE;

// DT cell readers. The ADT emitter writes every cell little-endian
// (make_adt.py struct '<I'/'<Q' throughout) and the other in-tree consumers
// (ArmDTPlatform::hasNVRAMProxy; NativeSdcc resolving sdhc1 through the same
// ADT) read LE, so the shell does the same.
bool cellU32(OSObject *value, unsigned &out) {
  if (OSData *data = OSDynamicCast(OSData, value)) {
    if (data->getLength() != 4) return false;
    const uint8_t *b = static_cast<const uint8_t *>(data->getBytesNoCopy());
    out = unsigned(b[0]) | (unsigned(b[1]) << 8) | (unsigned(b[2]) << 16) |
          (unsigned(b[3]) << 24);
    return true;
  }
  if (OSNumber *num = OSDynamicCast(OSNumber, value)) {
    if (num->numberOfBits() > 32) return false;
    out = static_cast<unsigned>(num->unsigned32BitValue());
    return true;
  }
  return false;
}
}  // namespace

namespace {
bool isQup6Provider(IOService *provider) {
  if (!provider || !gIODTPlane) return false;
  IORegistryEntry *target = IORegistryEntry::fromPath("/arm-io/qup_i2c6", gIODTPlane);
  if (!target) return false;
  const bool match = target == provider;
  target->release();
  return match;
}

// BEGIN Y35A_SPMI_APID_RO_WIRE
// PD1502 DTB10: core 0200f000/1000, cnfg 0200a000/2100,
// observer 02c00000/400000, EE0. Keep the cnfg software cap at 1000.
// Register layout follows the pinned v140 implementation. This opt-in is
// metadata only; owner==EE0 and STATUS==0 never authorize a PMIC transaction.
// No bus command, data, clock, reset, or status-clear write exists here.
static uint32_t spmiApidRoAttempted = 0;
static jap_state spmiApidRoState = {};

struct SpmiApidRoContext {
  IOMemoryMap *mapping[3];
  uintptr_t base[3];
  uint32_t length[3];
  jap_snapshot *snapshot;
  uint64_t generation;
  bool active;
  bool locked;
};

bool spmiApidRoRequested() {
  uint32_t value = 0;
  if (JAP_ENABLE != 1) return false;
  const int present = PE_parse_boot_argn("y35a_spmi_apid_ro", &value, sizeof(value));
  struct y35a_gate_state state;
  if (y35a_gate_parse(PE_boot_args(), Y35A_CMDLINE_FIELD_SIZE, &state) != 0)
    return false;
  if (present != 0) return value == 1u;
  return y35a_gate_enabled(&state, Y35A_GATE_SPMI_APID_RO) != 0;
}

int spmiApidRoAuthority(void *opaque, unsigned *allowed, uint64_t *generation) {
  const auto *ctx = static_cast<const SpmiApidRoContext *>(opaque);
  *allowed = ctx->active ? 1u : 0u;
  *generation = ctx->generation;
  return 0;
}

int spmiApidRoLock(void *opaque) {
  auto *ctx = static_cast<SpmiApidRoContext *>(opaque);
  if (ctx->locked) return 0;
  ctx->locked = true;
  return 1;
}

void spmiApidRoUnlock(void *opaque) {
  static_cast<SpmiApidRoContext *>(opaque)->locked = false;
}

int spmiApidRoTick(void *, uint64_t *tick) {
  uint64_t ns = 0;
  absolutetime_to_nanoseconds(mach_absolute_time(), &ns);
  *tick = ns / 1000u;
  return 0;
}

// Independent address filter at the actual volatile-load boundary. APID_MAP
// and OWNER are arbiter metadata, not PMIC byte reads. STATUS is restricted
// to a unique member of the fixed eight-PPID set and an EE0 owner.
bool spmiApidRoOffsetAllowed(const SpmiApidRoContext *ctx,
                             enum jap_window window, uint32_t offset) {
  const unsigned w = static_cast<unsigned>(window);
  if (!ctx || !ctx->snapshot || !ctx->active || !ctx->locked || w >= 3u ||
      !ctx->base[w] || (offset & 3u) ||
      uint64_t(offset) + 4u > ctx->length[w]) return false;
  if (window == JAP_CORE)
    return offset == 0u || (offset >= 0x800u && offset <= 0xffcu);
  if (window == JAP_CNFG) {
    if (offset < 0x700u || offset > 0xefcu) return false;
    const unsigned apid = (offset - 0x700u) / 4u;
    return ctx->snapshot->map[apid] != 0u &&
           ctx->snapshot->map[apid] != UINT32_MAX;
  }
  if (offset % 0x8000u != 8u) return false;
  const unsigned apid = offset / 0x8000u;
  if (apid >= 128u) return false;
  for (unsigned i = 0; i < JAP_TARGETS; ++i) {
    const jap_row &row = ctx->snapshot->target[i];
    if (row.ppid == jap_target_at(i)->ppid && row.matches == 1u &&
        row.apid == apid && row.owner_valid == 1u &&
        (row.owner_raw & 7u) == 0u && ctx->snapshot->owner_valid[apid] == 1u &&
        ctx->snapshot->owner[apid] == row.owner_raw &&
        ((ctx->snapshot->map[apid] >> 8) & 0xfffu) == row.ppid) return true;
  }
  return false;
}

int spmiApidRoRead32(void *opaque, enum jap_window window,
                    uint32_t offset, uint32_t *raw) {
  const auto *ctx = static_cast<const SpmiApidRoContext *>(opaque);
  if (!raw || !spmiApidRoOffsetAllowed(ctx, window, offset)) return -1;
  const auto *word = reinterpret_cast<const volatile uint32_t *>(
      ctx->base[static_cast<unsigned>(window)] + offset);
#if defined(__arm64__) || defined(__aarch64__)
  __asm__ volatile("dmb oshld" ::: "memory");
#endif
  *raw = *word;
#if defined(__arm64__) || defined(__aarch64__)
  __asm__ volatile("dmb oshld" ::: "memory");
#endif
  return 0;
}

int spmiApidRoLine(void *, const char *line) {
  IOLog("%s\n", line);
  return 0;
}

void y35aSpmiApidRoMaybeProbe(IOService *provider) {
  // Invariant: the boot gate precedes DT lookup, CAS, allocation, mapping,
  // clock sampling, and every MMIO load. The default path cannot reach them.
  if (!spmiApidRoRequested() || !provider || !gIODTPlane) return;
  IORegistryEntry *target = IORegistryEntry::fromPath("/arm-io/qup_i2c5", gIODTPlane);
  if (!target) return;
  const bool match = target == provider;
  target->release();
  if (!match) return;
  uint32_t idle = 0;
  if (!__atomic_compare_exchange_n(&spmiApidRoAttempted, &idle, 1u, false,
                                   __ATOMIC_ACQ_REL, __ATOMIC_RELAXED)) return;

  auto *snapshot = static_cast<jap_snapshot *>(IOMalloc(sizeof(jap_snapshot)));
  if (!snapshot) {
    IOLog("Y35A-SPMI-APID: allocation failed; writes=0 cmd_authorized=0\n");
    return;
  }
  SpmiApidRoContext ctx = {};
  ctx.snapshot = snapshot;
  ctx.generation = mach_absolute_time();
  if (!ctx.generation) ctx.generation = 1u;
  const uint64_t physical[3] = {0x0200f000u, 0x0200a000u, 0x02c00000u};
  const uint32_t lengths[3] = {0x1000u, 0x1000u, 0x400000u};
  bool mapped = true;
  for (unsigned w = 0; w < 3u; ++w) {
    IODeviceMemory *memory = IODeviceMemory::withRange(physical[w], lengths[w]);
    ctx.mapping[w] = memory ? memory->map(kIOMapReadOnly | kIOMapInhibitCache) : nullptr;
    if (memory) memory->release();
    if (!ctx.mapping[w] || ctx.mapping[w]->getLength() != lengths[w]) {
      mapped = false;
      break;
    }
    ctx.base[w] = static_cast<uintptr_t>(ctx.mapping[w]->getVirtualAddress());
    ctx.length[w] = lengths[w];
    if (!ctx.base[w] || (ctx.base[w] & 3u) ||
        ctx.base[w] > UINTPTR_MAX - (lengths[w] - 1u)) {
      mapped = false;
      break;
    }
  }
  if (mapped) {
    ctx.active = true;
    jap_bus bus = {};
    bus.ctx = &ctx; bus.backend = JAP_KERNEL_RO; bus.ee = 0u;
    // Software resource/layout contract from DTB10 and pinned I2cCore.h.
    // This does not certify a powered, fault-free bus or cross-EE exclusion.
    bus.resource_contract = 1u; bus.layout_read_contract = 1u;
    bus.core_length = lengths[0]; bus.cnfg_length = lengths[1];
    bus.observer_length = lengths[2];
    bus.run_id = ctx.generation; bus.tick_budget = 100000u;
    bus.authority = spmiApidRoAuthority; bus.try_lock = spmiApidRoLock;
    bus.unlock = spmiApidRoUnlock; bus.clock_tick = spmiApidRoTick;
    bus.read32 = spmiApidRoRead32;
    (void)jap_collect(&spmiApidRoState, &bus, 1u, snapshot);
    ctx.active = false;
  }
  // Unmap before logging. All logs consume a RAM snapshot, never hardware.
  for (unsigned w = 0; w < 3u; ++w)
    if (ctx.mapping[w]) ctx.mapping[w]->release();
  if (mapped) (void)jap_emit(snapshot, spmiApidRoLine, nullptr);
  else IOLog("Y35A-SPMI-APID: RO mapping failed; writes=0 cmd_authorized=0\n");
  IOFree(snapshot, sizeof(jap_snapshot));
}
// END Y35A_SPMI_APID_RO_WIRE

#if Y35A_QUP6_M0_ENABLED
const Y35aQup6Snapshot *qup6Snapshot = nullptr;

// Match the M0 wrapper's bounded, space-delimited syntax in this separate bundle.
// PE_parse_boot_argn alone also accepts alternate spellings of the integer 1.
bool qup6M0Requested(const char *line, size_t capacity) {
  static const char key[] = "y35a_m0_ro";
  const size_t keyLength = sizeof(key) - 1;
  const size_t limit = capacity < 256 ? capacity : 256;
  if (!line) return false;
  bool found = false;
  size_t pos = 0;
  while (pos < limit) {
    if (!line[pos]) return found;
    if (line[pos] == ' ') {
      ++pos;
      continue;
    }
    const size_t start = pos;
    while (pos < limit && line[pos] && line[pos] != ' ') {
      const unsigned char ch = static_cast<unsigned char>(line[pos++]);
      if (ch < 0x21 || ch > 0x7e) return false;
    }
    const char *token = line + start;
    const size_t length = pos - start;
    if (length < keyLength || memcmp(token, key, keyLength) != 0) continue;
    if (length > keyLength && token[keyLength] != '=') continue;
    if (found || length != keyLength + 2 || token[keyLength + 1] != '1') return false;
    found = true;
  }
  return false;  // Missing terminator in the readable field.
}

enum Qup6DtResult : uint32_t {
  Qup6Checking = 1,
  Qup6WrongBus = 4,
  Qup6NoAmp = 5,
  Qup6WrongAmp = 6,
  Qup6MetadataMatch = 7,
  Qup6ParentUnverified = 8,
};

const uint8_t *qup6Bytes(IORegistryEntry *node, const char *key, unsigned &length) {
  OSData *data = OSDynamicCast(OSData, node->getProperty(key));
  length = data ? data->getLength() : 0;
  if (!length || length > 4096) return nullptr;
  return static_cast<const uint8_t *>(data->getBytesNoCopy());
}

// Validate the entire NUL-delimited property, including any trailing tokens.
template <size_t N>
bool qup6String(IORegistryEntry *node, const char *key, const char (&value)[N],
                bool list = false) {
  unsigned length = 0;
  const uint8_t *bytes = qup6Bytes(node, key, length);
  if (!bytes || (!list && length != N)) return false;
  bool found = false;
  unsigned start = 0;
  for (unsigned i = 0; i < length; ++i) {
    if (bytes[i] != 0) continue;
    if (i == start) return false;
    if (i + 1 - start == N && memcmp(bytes + start, value, N) == 0) found = true;
    start = i + 1;
  }
  return found && start == length;
}

// ADT scalars are little-endian. Do not cast unaligned property storage.
uint64_t qup6LE(const uint8_t *p, unsigned width) {
  uint64_t value = 0;
  for (unsigned i = 0; i < width; ++i) value |= uint64_t(p[i]) << (8 * i);
  return value;
}

unsigned qup6Width(IORegistryEntry *node, const char *key) {
  unsigned length = 0;
  const uint8_t *p = qup6Bytes(node, key, length);
  if (!p || length != 4) return 0;
  const uint64_t cells = qup6LE(p, 4);
  return cells == 1 || cells == 2 ? unsigned(cells) * 4 : 0;
}

// Require exactly one arm-io range covering the entire SE aperture. Reject
// straddling, ambiguous and wrapping translations, even on 32-bit cells.
bool qup6Translated(IORegistryEntry *parent, unsigned childWidth, unsigned rootWidth,
                    unsigned sizeWidth, uint64_t offset, uint64_t span) {
  unsigned length = 0;
  const uint8_t *ranges = qup6Bytes(parent, "ranges", length);
  const unsigned stride = childWidth + rootWidth + sizeWidth;
  if (!ranges || length % stride != 0) return false;
  const uint64_t childMax = childWidth == 4 ? UINT32_MAX : UINT64_MAX;
  const uint64_t rootMax = rootWidth == 4 ? UINT32_MAX : UINT64_MAX;
  bool found = false;
  for (unsigned i = 0; i < length; i += stride) {
    const uint8_t *p = ranges + i;
    const uint64_t child = qup6LE(p, childWidth);
    const uint64_t physical = qup6LE(p + childWidth, rootWidth);
    const uint64_t size = qup6LE(p + childWidth + rootWidth, sizeWidth);
    if (!size || size - 1 > childMax - child || size - 1 > rootMax - physical)
      return false;
    const uint64_t last = child + (size - 1);
    if (last < offset || child > offset + span - 1) continue;
    if (found || child > offset || last < offset + span - 1 ||
        physical + (offset - child) != Y35A_TFA_QUP6_BASE) return false;
    found = true;
  }
  return found;
}

Qup6DtResult qup6Bus(IORegistryEntry *bus, IORegistryEntry *parent, IORegistryEntry *root) {
  if (!parent || !root || bus->getParentEntry(gIODTPlane) != parent ||
      parent->getParentEntry(gIODTPlane) != root) return Qup6ParentUnverified;
  const unsigned addr = qup6Width(parent, "#address-cells");
  const unsigned size = qup6Width(parent, "#size-cells");
  const unsigned phys = qup6Width(root, "#address-cells");
  if (!addr || !size || !phys) return Qup6ParentUnverified;

  unsigned length = 0;
  const uint8_t *reg = qup6Bytes(bus, "reg", length);
  const unsigned pair = addr + size;
  if (!qup6String(bus, "compatible", "qcom,i2c-msm-v2", true) ||
      !reg || length != 2 * pair) return Qup6WrongBus;
  const uint64_t offset = qup6LE(reg, addr);
  const uint64_t span = qup6LE(reg + addr, size);
  if (offset != 0x000ba000 || span != 0x1000 || qup6LE(reg + pair, addr) != 0x00084000 ||
      qup6LE(reg + pair + addr, size) != 0x23000) return Qup6WrongBus;
  return qup6Translated(parent, addr, phys, size, offset, span)
             ? Qup6MetadataMatch : Qup6ParentUnverified;
}

bool qup6Amplifier(IORegistryEntry *bus, IORegistryEntry *amp) {
  if (amp->getParentEntry(gIODTPlane) != bus) return false;
  unsigned length = 0;
  if (bus->getProperty("#size-cells")) {
    const uint8_t *size = qup6Bytes(bus, "#size-cells", length);
    if (!size || length != 4 || qup6LE(size, 4) != 0) return false;
  }
  const uint8_t *reg = qup6Bytes(amp, "reg", length);
  const unsigned width = bus->getProperty("#address-cells")
                             ? qup6Width(bus, "#address-cells") : 4;
  if (!reg || !width || length != width || qup6LE(reg, width) != Y35A_TFA_ADDR7)
    return false;
  const bool specific = qup6String(amp, "compatible", "nxp,tfa9897", true);
  if (!specific && !qup6String(amp, "compatible", "nxp,tfa98xx", true)) return false;
  const char *version = "vivo,tfa98xx-version";
  return amp->getProperty(version) ? qup6String(amp, version, "tfa9897") : specific;
}

Qup6DtResult inspectQup6Dt(IORegistryEntry *bus) {
  IORegistryEntry *parent = IORegistryEntry::fromPath("/arm-io", gIODTPlane);
  IORegistryEntry *root = IORegistryEntry::fromPath("/", gIODTPlane);
  const Qup6DtResult result = qup6Bus(bus, parent, root);
  if (root) root->release();
  if (parent) parent->release();
  if (result != Qup6MetadataMatch) return result;

  IORegistryEntry *amp = bus->childFromPath("spkamp", gIODTPlane);
  if (!amp) amp = bus->childFromPath("spkamp@34", gIODTPlane);
  if (!amp) return Qup6NoAmp;
  const bool matched = qup6Amplifier(bus, amp);
  amp->release();
  return matched ? Qup6MetadataMatch : Qup6WrongAmp;
}

// Never enter the normal QUP transfer path. Both callbacks consume only RAM.
struct Qup6Reader {
  const Y35aQup6Snapshot *snapshot;
  const Y35aQup6Sample *current;
};

int qup6GccWord(const Y35aQup6GccWord &word, uint32_t expectedPa, uint32_t *raw) {
  if (word.verifiedPa != expectedPa) return Y35A_TFA_UNKNOWN;
  *raw = word.raw;
  return 0;
}

int qup6GateWord(void *ctx, y35a_tfa_stage source, uint32_t limit, uint32_t *raw) {
  const auto *sample = static_cast<Qup6Reader *>(ctx)->current;
  if (!sample || !sample->gatesStable || !limit) return Y35A_TFA_UNKNOWN;
  switch (source) {
    case Y35A_TFA_GCC_AHB_VOTE:
      return qup6GccWord(sample->apcsClockBranchEnaVote, Y35A_GCC_APCS_CLOCK_BRANCH_ENA_VOTE, raw);
    case Y35A_TFA_GCC_AHB_CBCR:
      return qup6GccWord(sample->blsp1AhbCbcr, Y35A_GCC_BLSP1_AHB_CBCR, raw);
    case Y35A_TFA_GCC_QUP6_CBCR:
      return qup6GccWord(sample->blsp1Qup6I2cAppsCbcr, Y35A_GCC_BLSP1_QUP6_I2C_APPS_CBCR, raw);
    case Y35A_TFA_POWER:
      *raw = sample->powerGood;
      return 0;
    default:
      return Y35A_TFA_UNKNOWN;
  }
}

int qup6WireBytes(void *ctx, uint32_t base, uint8_t addr7, uint8_t reg,
                  uint32_t limit, uint8_t wire[2]) {
  auto *reader = static_cast<Qup6Reader *>(ctx);
  const auto *sample = reader->current;
  if (!sample || !sample->authorized || reader->snapshot->base != base ||
      reader->snapshot->addr7 != addr7 || sample->reg != reg || !limit)
    return Y35A_TFA_UNKNOWN;
  if (sample->count != 2) return sample->count;
  wire[0] = sample->wire[0];
  wire[1] = sample->wire[1];
  reader->current = &reader->snapshot->status;
  return 2;
}

y35a_tfa_result qup6ReadSnapshot(const Y35aQup6Snapshot *snapshot) {
  const bool verified = snapshot->rulesVerified && snapshot->base == Y35A_TFA_QUP6_BASE &&
                        snapshot->addr7 == Y35A_TFA_ADDR7;
  const y35a_tfa_rule *power = verified ? &snapshot->powerRule : nullptr;
  Qup6Reader reader = {snapshot, &snapshot->revision};
  const y35a_tfa_ro_ops ops = {qup6GateWord, qup6WireBytes};
  const int mode = snapshot->includeStatus ? Y35A_TFA_REV_AND_STATUS : Y35A_TFA_REV_ONLY;
  return y35a_tfa9897_ro_probe(&ops, &reader, power, mode);
}
#endif
}  // namespace

#if Y35A_QUP6_M0_ENABLED
extern "C" {
// One terminal DT verdict per boot. A metadata match is not a chip ID result.
volatile uint32_t native_qup6_dt_result = 0;
}

bool native_qup6_ro_offer(const Y35aQup6Snapshot *snapshot) {
  const Y35aQup6Snapshot *empty = nullptr;
  return snapshot && snapshot->provider &&
         __atomic_compare_exchange_n(&qup6Snapshot, &empty, snapshot, false,
                                     __ATOMIC_RELEASE, __ATOMIC_RELAXED);
}

extern "C" size_t native_qup6_ro_consume(const char *line, size_t capacity,
                                        char *detail, size_t detailCapacity) {
  uint32_t requested = 0;
  if (!detail || detailCapacity < 64 || !qup6M0Requested(line, capacity) ||
      !PE_parse_boot_argn("y35a_m0_ro", &requested, sizeof(requested)) || requested != 1u)
    return 0;

  const auto *snapshot = __atomic_load_n(&qup6Snapshot, __ATOMIC_ACQUIRE);
  if (!snapshot || !isQup6Provider(snapshot->provider)) return 0;
  uint32_t idle = 0;
  if (!__atomic_compare_exchange_n(&native_qup6_dt_result, &idle, Qup6Checking, false,
                                   __ATOMIC_ACQ_REL, __ATOMIC_RELAXED)) return 0;
  const Qup6DtResult dt = inspectQup6Dt(snapshot->provider);
  size_t used = 0;
  if (dt == Qup6MetadataMatch)
    used = y35a_tfa9897_ro_format(detail, detailCapacity, qup6ReadSnapshot(snapshot));
  __atomic_store_n(&native_qup6_dt_result, dt, __ATOMIC_RELEASE);
  return used < detailCapacity ? used : 0;
}
#endif

// MMIO accessors for the SPMI helpers in I2cCore.h (volatile 32-bit, uncached map).
namespace {
struct SpmiCore {
  uintptr_t base = 0;
  uint32_t read32(uint32_t off) const {
    return *reinterpret_cast<volatile uint32_t *>(base + off);
  }
};
// SPMI arbiter cnfg window (0x0200a000, 0x1000): APID ownership table.
// READ-ONLY by construction: there is no write32, so no store can compile.
struct SpmiCnfg {
  uintptr_t base = 0;
  uint32_t read32(uint32_t off) const {
    return *reinterpret_cast<volatile uint32_t *>(base + off);
  }
};
struct SpmiObs {
  uintptr_t base = 0;  // mapped window start == OBSRVR_BASE + winOff
  uint32_t winOff = 0;
  uint32_t read32(uint32_t off) const {
    return *reinterpret_cast<volatile uint32_t *>(base + (off - winOff));
  }
  void writeCmd(uint32_t off, uint32_t v) const {  // the ONLY store: OBSRVR CMD
    *reinterpret_cast<volatile uint32_t *>(base + (off - winOff)) = v;
    __asm__ volatile("dsb oshst" ::: "memory");
  }
  void pollDelay() const { IODelay(1); }
};
constexpr uint32_t kObsPage = 0x1000;

// y35a_spmi_probe: 0 (default) = nothing mapped, nothing read. 1 = core map +
// APID lookup. 2 = additionally OBSRVR reads of L6/L16 (never WDATA, bounded).
void spmiProbe() {
  uint32_t level = 0;
  if (!PE_parse_boot_argn("y35a_spmi_probe", &level, sizeof(level)) || level == 0) return;
  IOLog("Y35A-QUP: spmi probe level %u\n", level);
  IODeviceMemory *cmem = IODeviceMemory::withRange(spmi::CORE_BASE, spmi::CORE_SIZE);
  IOMemoryMap *cm = cmem ? cmem->map(kIOMapInhibitCache) : nullptr;
  if (cmem) cmem->release();
  if (!cm || cm->getLength() < spmi::CORE_SIZE) {
    if (cm) cm->release();
    IOLog("Y35A-QUP: spmi core map failed\n");
    return;
  }
  SpmiCore core;
  core.base = static_cast<uintptr_t>(cm->getVirtualAddress());
  const spmi::MapResult m = spmi::probeMap(core);
  cm->release();  // core is never needed again; zero writes were issued to it
  IOLog("Y35A-QUP: spmi version 0x%08x v2=%d apid L6(0x145)=%d L16(0x14f)=%d err=%u\n",
        m.version, m.versionOk ? 1 : 0, m.apidL6, m.apidL16, m.err);
  // Level >= 1: APID ownership words from the cnfg window (read-only map,
  // released immediately after the two words). Never writes, never WDATA.
  spmi::OwnerResult ow;
  if (level >= spmi::kLevelMap) {
    IODeviceMemory *cnfgMem =
        IODeviceMemory::withRange(spmi::kCnfgBase, spmi::kCnfgSize);
    IOMemoryMap *cnfg = cnfgMem ? cnfgMem->map(kIOMapInhibitCache) : nullptr;
    if (cnfgMem) cnfgMem->release();
    if (!cnfg || cnfg->getLength() < spmi::kCnfgSize) {
      if (cnfg) cnfg->release();
      IOLog("Y35A-QUP: spmi cnfg map failed\n");
      ow.err = spmi::BadArg;
    } else {
      SpmiCnfg cnfgPort;
      cnfgPort.base = static_cast<uintptr_t>(cnfg->getVirtualAddress());
      ow = spmi::probeOwner(cnfgPort, m);
      cnfg->release();  // owner words are the only access; the window is freed
    }
  }
  IOLog("Y35A-QUP: spmi owner L6(apid=%d)=0x%08x ee=%u L16(apid=%d)=0x%08x ee=%u err=%u\n",
        m.apidL6, ow.l6_owner_raw, ow.l6_owner, m.apidL16, ow.l16_owner_raw,
        ow.l16_owner, ow.err);
  if (level < spmi::kLevelObsrvr || m.err != spmi::OK) return;

  const int apids[2] = {m.apidL6, m.apidL16};
  const char *const names[2] = {"L6", "L16"};
  for (unsigned i = 0; i < 2; ++i) {
    // One 4 KB page covers CMD/STATUS/RDATA0 (+0x00/+0x08/+0x18) of this APID.
    const uint32_t off = spmi::obsOffset(unsigned(apids[i]), spmi::EE);
    IODeviceMemory *omem = IODeviceMemory::withRange(spmi::OBSRVR_BASE + off, kObsPage);
    IOMemoryMap *om = omem ? omem->map(kIOMapInhibitCache) : nullptr;
    if (omem) omem->release();
    if (!om || om->getLength() < kObsPage) {
      if (om) om->release();
      IOLog("Y35A-QUP: spmi obsrvr map failed %s apid %d\n", names[i], apids[i]);
      continue;
    }
    SpmiObs obs;
    obs.base = static_cast<uintptr_t>(om->getVirtualAddress());
    obs.winOff = off;
    const spmi::LdoRegs r = spmi::readLdo(obs, unsigned(apids[i]));
    om->release();
    IOLog("Y35A-QUP: spmi %s apid %d type=0x%02x sub=0x%02x status1=0x%02x "
          "vrange=0x%02x vset=0x%02x en=0x%02x err=%u\n",
          names[i], apids[i], r.type, r.subtype, r.status1, r.vrange, r.vset,
          r.enable, r.err);
  }
}

// ---- RPM-over-SMD (y35a_l16_rpm) ------------------------------------------------
// Level-1 SMEM accessor: read32 only, so no store to SMEM can compile through it.
// Two windows: region 0 = SMEM_BASE (0x86300000, 1 MiB), region 1 = aux-mem1 =
// RPM Message RAM (0x00060000, 32 KiB). RPM Message RAM only tolerates aligned
// 32-bit accesses: every access below is ONE volatile uint32_t load or store
// (no byte/halfword access, no memcpy), and region offsets are bounds-checked by
// rpmsmd::rd32r()/Session::feasible() before they reach these accessors.
struct SmemRo {
  uintptr_t base = 0;   // region 0 (SMEM_BASE) virtual address
  uintptr_t base1 = 0;  // region 1 (AUX_MEM1_BASE) virtual address
  uintptr_t window(uint8_t region) const { return region == rpmsmd::REGION_AUX1 ? base1 : base; }
  uint32_t read32(uint8_t region, uint32_t off) const {
    return *reinterpret_cast<volatile uint32_t *>(window(region) + off);
  }
  uint32_t read32(uint32_t off) const { return read32(rpmsmd::REGION_SMEM, off); }
};
// Level-2 accessor: the same windows plus the only stores the handshake needs.
struct SmemRw : SmemRo {
  void write32(uint8_t region, uint32_t off, uint32_t v) const {
    *reinterpret_cast<volatile uint32_t *>(window(region) + off) = v;
  }
  void write32(uint32_t off, uint32_t v) const { write32(rpmsmd::REGION_SMEM, off, v); }
};
// APCS IPC doorbell: one 32-bit register, written only after dsb st.
struct ApcsDoorbell {
  uintptr_t reg = 0;  // virtual address of APCS_IPC itself
  void writeDoorbell(uint32_t v) const {
    *reinterpret_cast<volatile uint32_t *>(reg) = v;
    __asm__ volatile("dsb oshst" ::: "memory");
  }
  void barrier() const { __asm__ volatile("dsb st" ::: "memory"); }
  void pollDelay() const { IODelay(10); }
};

// Bounded failure dump (<= 28 lines). Reads only: SmemRo has no write32 and the
// APCS page is never mapped on this path. Every offset goes through rd32().
void rpmDump(const SmemRo &ro) {
  using namespace rpmsmd;
  uint32_t w[4] = {0, 0, 0, 0};
  unsigned lines = 0;
  if (rd32(ro, kInitializedOff, &w[0]) && rd32(ro, kInitializedOff + 4u, &w[1]) &&
      rd32(ro, kInitializedOff + 8u, &w[2])) {
    IOLog("Y35A-QUP: rpm dump hdr init=%u free_off=0x%x avail=0x%x\n", w[0], w[1], w[2]);
    ++lines;
  }
  static const uint32_t items[2] = {13u, 266u};
  for (unsigned k = 0; k < 2u; ++k) {
    const uint32_t e = kTocOff + items[k] * kTocEntryBytes;
    if (rd32(ro, e, &w[0]) && rd32(ro, e + 4u, &w[1]) && rd32(ro, e + 8u, &w[2]) &&
        rd32(ro, e + 12u, &w[3])) {
      IOLog("Y35A-QUP: rpm dump toc%u a=%u o=0x%x s=%u x=0x%x\n", items[k], w[0], w[1], w[2], w[3]);
      ++lines;
    }
  }
  const uint32_t pt = SMEM_SIZE - kPtableBytes;
  uint32_t magic = 0, ver = 0, num = 0;
  if (!rd32(ro, pt, &magic) || !rd32(ro, pt + 4u, &ver) || !rd32(ro, pt + 8u, &num)) return;
  IOLog("Y35A-QUP: rpm dump $TOC magic=0x%08x ver=%u n=%u\n", magic, ver, num);
  ++lines;
  if (magic == kPtableMagic && ver == 1u &&
      num <= (kPtableBytes - kPtableHdrBytes) / kPtableEntryBytes) {
    unsigned shown = 0;
    uint32_t prtOff[4], prtSize[4];
    unsigned nprt = 0;
    for (uint32_t i = 0; i < num && shown < 12u; ++i) {
      const uint32_t e = pt + kPtableHdrBytes + i * kPtableEntryBytes;
      uint32_t off = 0, sz = 0, fl = 0, hosts = 0, cl = 0;
      if (!rd32(ro, e, &off) || !rd32(ro, e + 4u, &sz) || !rd32(ro, e + 8u, &fl) ||
          !rd32(ro, e + 12u, &hosts) || !rd32(ro, e + 16u, &cl))
        break;
      if (off == 0u || sz == 0u) continue;
      IOLog("Y35A-QUP: rpm dump pt%u h=%u/%u o=0x%x s=0x%x f=0x%x cl=%u\n", i, hosts & 0xffffu,
            hosts >> 16, off, sz, fl, cl);
      ++shown;
      ++lines;
      if (nprt < 4u && inSmem(off, sz) && sz >= kPartHdrBytes) {
        prtOff[nprt] = off;
        prtSize[nprt] = sz;
        ++nprt;
      }
    }
    for (unsigned k = 0; k < nprt && k < 2u; ++k) {
      uint32_t pm = 0, h0 = 0, h1 = 0, sz = 0, fu = 0, fc = 0;
      const uint32_t o = prtOff[k];
      if (!rd32(ro, o, &pm) || !rd32(ro, o + 4u, &h0) || !rd32(ro, o + 8u, &h1) ||
          !rd32(ro, o + 12u, &sz) || !rd32(ro, o + 16u, &fu) || !rd32(ro, o + 20u, &fc))
        continue;
      IOLog("Y35A-QUP: rpm dump prt magic=0x%08x h=%u/%u sz=0x%x fu=0x%x fc=0x%x\n", pm,
            h0 & 0xffffu, h1 & 0xffffu, sz, fu, fc);
      ++lines;
    }
  }
  // Non-empty SMD alloc entries (<= 8 per table) found by the same ladder.
  for (unsigned t = 0; t < 2u; ++t) {
    Item alloc;
    unsigned layout = LAYOUT_NONE;
    const unsigned e = lookupItem(ro, edgeTable(t).alloc, kHostAny, &alloc, &layout);
    if (e != OK) {
      IOLog("Y35A-QUP: rpm dump alloc%u err=%u\n", t, e);
      ++lines;
      continue;
    }
    unsigned shown = 0;
    const uint32_t n = alloc.size / kAllocEntryBytes;
    for (uint32_t i = 0; i < n && i < kAllocTblEntries && shown < 8u; ++i) {
      const uint32_t eo = alloc.off + i * kAllocEntryBytes;
      uint32_t nm[5] = {0, 0, 0, 0, 0}, cid = 0, fl = 0, ref = 0;
      if (!inSmem(eo, kAllocEntryBytes)) break;
      bool ok = rd32(ro, eo + 20u, &cid) && rd32(ro, eo + 24u, &fl) && rd32(ro, eo + 28u, &ref);
      for (unsigned k = 0; ok && k < 5u; ++k) ok = rd32(ro, eo + 4u * k, &nm[k]);
      if (!ok || (ref == 0u && (nm[0] & 0xffu) == 0u)) continue;
      char name[21];
      for (unsigned k = 0; k < 20u; ++k) {
        const char c = char(nm[k >> 2] >> (8u * (k & 3u)));
        name[k] = (c >= 0x20 && c < 0x7f) ? c : (c == 0 ? 0 : '?');
      }
      name[20] = 0;
      IOLog("Y35A-QUP: rpm dump t%u[%u] %s cid=%u f=0x%x ref=%u\n", t, i, name, cid, fl, ref);
      ++shown;
      // A matched rpm_requests entry: also dump the raw legacy toc words of its
      // info (14+cid / 266.. table) and fifo (338+cid) items, so a failing
      // lookup can be decoded offline (alloc, off, sz, aux; aux 0x60000 =
      // aux-mem1 = RPM Message RAM).
      if (ref != 0u && (fl & kFlagsEdgeMask) == RPM_EDGE && nameEq(ro, eo, channelName())) {
        const EdgeTable tb = edgeTable(t);
        const uint32_t ids[2] = {tb.info + cid, tb.fifo + cid};
        for (unsigned q = 0; q < 2u && ids[q] < kTocEntries; ++q) {
          uint32_t r[4] = {0, 0, 0, 0};
          const uint32_t te = kTocOff + ids[q] * kTocEntryBytes;
          if (rd32(ro, te, &r[0]) && rd32(ro, te + 4u, &r[1]) && rd32(ro, te + 8u, &r[2]) &&
              rd32(ro, te + 12u, &r[3])) {
            IOLog("Y35A-QUP: rpm dump toc%u a=%u o=0x%x s=%u x=0x%x\n", ids[q], r[0], r[1], r[2], r[3]);
            ++lines;
          }
        }
      }
      if (++lines >= 28u) return;
    }
  }
}

void rpmLogView(const rpmsmd::ChannelView &v) {
  IOLog("Y35A-QUP: rpm smem sbl_ver=%u layout=v%u table=%u err=%u\n", v.sblVersion,
        v.layout, v.table, v.err);
  if (v.err != rpmsmd::OK) return;
  IOLog("Y35A-QUP: rpm channel %s cid=%u flags=0x%08x info=%s/%uB fifo_half=%u ir=%u fr=%u\n",
        rpmsmd::channelName(), v.cid, v.flags, v.wordAligned ? "word" : "byte",
        v.infoSize, v.fifoSize, unsigned(v.infoRegion), unsigned(v.fifoRegion));
  IOLog("Y35A-QUP: rpm tx state=%u head=0x%x tail=0x%x rx state=%u head=0x%x tail=0x%x\n",
        v.txState, v.txHead, v.txTail, v.rxState, v.rxHead, v.rxTail);
}

uint32_t y35aProfileArg(const char *key, uint32_t profileValue) {
  uint32_t value = 0;
  if (PE_parse_boot_argn(key, &value, sizeof(value))) return value;
  uint32_t profile = 0;
  // Standalone R208 bundles target T7001 without defining XNU_Y35A_A53.
#if !defined(__ARM_16K_PG__) && \
    (defined(XNU_Y35A_A53) ? XNU_Y35A_A53 : defined(ARM64_BOARD_CONFIG_T7001))
  (void)PE_parse_boot_argn("y35a_p", &profile, sizeof(profile));
#endif
  return profile == 1 ? profileValue : 0u;
}

bool touchEnabled() {
  return y35aProfileArg("y35a_touch", 1) != 0;
}

// Use the same L16 level for probe, the RPM vote and reset ordering.
uint32_t l16RpmLevel() {
  return y35aProfileArg("y35a_l16_rpm", 2);
}

uint32_t l3RpmMode() {
  return y35aProfileArg("y35a_l3_rpm", 2);
}

// y35a_l16_rpm: 0 (default) = nothing at all. 1 = map SMEM (region 0) and
// aux-mem1 / RPM Message RAM (region 1) and log the rpm_requests channel through
// SmemRo (zero stores, APCS never mapped). 2 = level 1, then (only if the
// channel validates) map APCS_IPC, finish the SMD handshake, send one active
// ldoa id=16 swen=1 uv=2850000, parse the ack. Both maps are released on every
// exit path. Returns true when level 2 changed L16 and the caller should
// re-probe SPMI.
bool rpmProbe() {
  const uint32_t level = l16RpmLevel();
  const uint32_t l3Mode = l3RpmMode();
  if (level == 0 && l3Mode == 0) return false;
  IOLog("Y35A-QUP: rpm probe level %u l3=%u\n", level, l3Mode);
  IODeviceMemory *smem = IODeviceMemory::withRange(rpmsmd::SMEM_BASE, rpmsmd::SMEM_SIZE);
  IOMemoryMap *sm = smem ? smem->map(kIOMapInhibitCache) : nullptr;
  if (smem) smem->release();
  if (!sm || sm->getLength() < rpmsmd::SMEM_SIZE) {
    if (sm) sm->release();
    IOLog("Y35A-QUP: rpm smem map failed\n");
    return false;
  }
  // Region 1: aux-mem1 = RPM Message RAM (info/FIFO items of the RPM edge).
  IODeviceMemory *amem1 = IODeviceMemory::withRange(rpmsmd::AUX_MEM1_BASE, rpmsmd::AUX_MEM1_SIZE);
  IOMemoryMap *xm = amem1 ? amem1->map(kIOMapInhibitCache) : nullptr;
  if (amem1) amem1->release();
  if (!xm || xm->getLength() < rpmsmd::AUX_MEM1_SIZE) {
    if (xm) xm->release();
    xm = nullptr;
    IOLog("Y35A-QUP: rpm aux-mem1 map failed\n");
    sm->release();
    return false;
  }
  SmemRw mem;
  mem.base = static_cast<uintptr_t>(sm->getVirtualAddress());
  mem.base1 = static_cast<uintptr_t>(xm->getVirtualAddress());
  // Discovery goes through the const SmemRo view: it has no write32.
  const SmemRo &ro = mem;
  // The RPM edge has no qcom,remote-pid in mainline: remote host = HOST_ANY, so
  // lookups use the global partition / legacy toc. edge stays 15 for the
  // alloc-entry flags match.
  const rpmsmd::ChannelView v = rpmsmd::findChannel(ro, rpmsmd::channelName(),
                                                    rpmsmd::RPM_EDGE, rpmsmd::kHostAny);
  rpmLogView(v);
  if (v.err != rpmsmd::OK && level >= 1) rpmDump(ro);
  bool touched = false;
  if (level >= 2 || l3Mode != 0) {
    if (v.err != rpmsmd::OK) {
      IOLog("Y35A-QUP: rpm level 2 abort: channel invalid err=%u\n", v.err);
    } else {
      // APCS_IPC is not page aligned: map its page, address the register inside.
      const uint32_t page = rpmsmd::APCS_IPC & ~0xfffu;
      IODeviceMemory *amem = IODeviceMemory::withRange(page, 0x1000);
      IOMemoryMap *am = amem ? amem->map(kIOMapInhibitCache) : nullptr;
      if (amem) amem->release();
      if (!am || am->getLength() < 0x1000) {
        if (am) am->release();
        IOLog("Y35A-QUP: rpm apcs map failed\n");
      } else {
        ApcsDoorbell db;
        db.reg = static_cast<uintptr_t>(am->getVirtualAddress()) + (rpmsmd::APCS_IPC & 0xfffu);
        rpmsmd::Session<SmemRw, ApcsDoorbell> ses(mem, db, v);
        const unsigned feas = ses.feasible();
        if (feas != rpmsmd::OK) {
          IOLog("Y35A-QUP: rpm level 2 abort: not feasible err=%u\n", feas);
        } else {
          const rpmsmd::Handshake h = ses.open();
          IOLog("Y35A-QUP: rpm handshake err=%u already_open=%d tx=%u rx=%u doorbells=%u\n",
                h.err, h.alreadyOpen ? 1 : 0, h.txFinal, h.rxFinal, h.doorbells);
          if (h.err == rpmsmd::OK) {
            if (level >= 2) {
              rpmsmd::Ack ack;
              const unsigned e = ses.requestLdo(rpmsmd::MSG_ID, rpmsmd::LDO_ID, true,
                                                rpmsmd::TARGET_UV, &ack);
              touched = true;
              IOLog("Y35A-QUP: rpm ldoa id=%u swen=1 uv=%u -> err=%u ack_ok=%d ack_err=%d msg=0x%08x\n",
                    rpmsmd::LDO_ID, rpmsmd::TARGET_UV, e, ack.ok ? 1 : 0, ack.err ? 1 : 0,
                    ack.msgId);
            }
            // Default-off VDD_MX (8916_l3 / ldoa3) RPM boost (y35a_l3_rpm):
            // 1 = corner 7 (dtb10 TURBO), 2 = uv 1287500, 3 = corner 6.
            if (l3Mode == 1u || l3Mode == 3u) {
              const uint32_t corner = (l3Mode == 1u) ? 7u : 6u;
              rpmsmd::Ack l3Ack;
              const unsigned e3 = ses.requestLdoCorner(rpmsmd::MSG_ID + 1u, rpmsmd::LDO_L3_ID,
                                                       corner, &l3Ack);
              IOLog("Y35A-QUP: rpm ldoa3 corner=%u -> err=%u ack_ok=%d ack_err=%d msg=0x%08x\n",
                    corner, e3, l3Ack.ok ? 1 : 0, l3Ack.err ? 1 : 0, l3Ack.msgId);
              if (e3 == rpmsmd::OK) IOSleep(5);
            } else if (l3Mode == 2u) {
              rpmsmd::Ack l3Ack;
              const unsigned e3 = ses.requestLdo(rpmsmd::MSG_ID + 1u, rpmsmd::LDO_L3_ID, true,
                                                 rpmsmd::L3_TARGET_UV, &l3Ack);
              IOLog("Y35A-QUP: rpm ldoa3 swen=1 uv=%u -> err=%u ack_ok=%d ack_err=%d msg=0x%08x\n",
                    rpmsmd::L3_TARGET_UV, e3, l3Ack.ok ? 1 : 0, l3Ack.err ? 1 : 0, l3Ack.msgId);
              if (e3 == rpmsmd::OK) IOSleep(5);
            }
          }
        }
        am->release();
      }
    }
  }
  xm->release();
  sm->release();
  return touched;
}
}  // namespace

// At 400 kHz an 82-byte F11 read takes about 1.9 ms on the wire.
// Budget 256 nominal 10 us waits per transaction. Keep the old stall path.
static constexpr unsigned kPollSpins = 256;

void NativeQupI2c::setFramePolling(bool enabled) {
  if (!gate) return;
  IOLockLock(gate);
  ports.pollTicks = 0;
  if (enabled) nanoseconds_to_absolutetime(10000, &ports.pollTicks);
  ports.spinsLeft = 0;
  IOLockUnlock(gate);
}

void QupPorts::delay() {
  if (pollTicks) {
    __atomic_fetch_add(&native_qup_poll_waits, 1, __ATOMIC_RELAXED);
    if (spinsLeft) {
      --spinsLeft;
      const uint64_t start = mach_absolute_time();
      // Keep IRQs and preemption enabled. Bound the counter reads.
      for (unsigned i = 0; i < 4096; ++i) {
        if (mach_absolute_time() - start >= pollTicks) return;
      }
      spinsLeft = 0;
    }
    __atomic_fetch_add(&native_qup_poll_fallbacks, 1, __ATOMIC_RELAXED);
  }
  IODelay(10);
}

// <= 1000 us spins (IODelay is a bounded busy-wait); anything longer sleeps in
// whole milliseconds (IOSleep rounds up so a 5 ms reset-low is never shortened).
void TlmmPorts::delayUs(uint32_t us) {
  if (us <= 1000) IODelay(us);
  else IOSleep((us + 999) / 1000);
}

const char *const NativeQupI2c::kRmiAddressKey = "rmi-address";
const char *const NativeQupI2c::kRmiCompatibleKey = "rmi-compatible";
const char *const NativeQupI2c::kAttnPolarityKey = "attn-polarity";
const char *const NativeQupI2c::kResetGpioKey = "reset-gpio";
const char *const NativeQupI2c::kIrqGpioKey = "irq-gpio";
const char *const NativeQupI2c::kTsDimensionKey = "ts-dimension";
const char *const NativeQupI2c::kLcdDimensionKey = "lcd-dimension";

OSDefineMetaClassAndStructors(NativeQupI2c, IOService)

// republish the rmi4 grandchild's facts as properties on the driver itself
// (member so setProperty targets `this`; the digitizer reads these keys from
// its provider once the personality engine attaches it).
bool NativeQupI2c::publishRmiFacts(IORegistryEntry *rmi) {
  // reg: one #address-cells=1 child unit address — the 7-bit slave.
  unsigned addr = 0;
  if (!cellU32(rmi->getProperty("reg"), addr) || addr > 0x7f) return false;
  slaveAddr = uint8_t(addr);

  bool ok = setProperty(kRmiAddressKey, static_cast<unsigned long long>(addr), 32);

  if (OSData *comp = OSDynamicCast(OSData, rmi->getProperty("compatible")))
    ok = setProperty(kRmiCompatibleKey, const_cast<void *>(comp->getBytesNoCopy()),
                     comp->getLength()) && ok;
  else
    ok = false;

  unsigned v = 0;
  ok = cellU32(rmi->getProperty("attn_polarity"), v) &&
       setProperty(kAttnPolarityKey, static_cast<unsigned long long>(v), 32) && ok;
  ok = cellU32(rmi->getProperty("reset-gpio"), v) &&
       setProperty(kResetGpioKey, static_cast<unsigned long long>(v), 32) && ok;
  ok = cellU32(rmi->getProperty("irq-gpio"), v) &&
       setProperty(kIrqGpioKey, static_cast<unsigned long long>(v), 32) && ok;

  // Panel geometry publishes verbatim as the ADT's 8-byte cells (two u32 LE),
  // the same bytes RmiCore's TS_DIM/LCD_DIM defaults were locked against.
  OSData *ts = OSDynamicCast(OSData, rmi->getProperty("ts-dimension"));
  OSData *lcd = OSDynamicCast(OSData, rmi->getProperty("lcd-dimension"));
  if (ts && ts->getLength() == 8)
    ok = setProperty(kTsDimensionKey, const_cast<void *>(ts->getBytesNoCopy()), 8) && ok;
  else
    ok = false;
  if (lcd && lcd->getLength() == 8)
    ok = setProperty(kLcdDimensionKey, const_cast<void *>(lcd->getBytesNoCopy()), 8) && ok;
  else
    ok = false;
  return ok;
}

IOService *NativeQupI2c::probe(IOService *provider, SInt32 *score) {
  // QUP6 shares QUP5's compatible. Isolate it even when M0 is compiled out.
  // The only snapshot consumer runs at the BSD init checkpoint.
  if (isQup6Provider(provider)) return nullptr;

  // Independent default-off diagnostic, including touch-disabled boots.
  // It never invokes spmiProbe/readByte/SpmiObs or RPM/QUP bring-up.
  y35aSpmiApidRoMaybeProbe(provider);

  if (!touchEnabled() && l16RpmLevel() == 0 && l3RpmMode() == 0) {
    native_qup_i2c_gated = 1;
    return nullptr;
  }
  // The ADT writes compatible = "qcom,i2c-msm-v2\0" (16 bytes) for the
  // qup_i2c5 nub; the length + memcmp idiom is NativeSdcc::probe's (15 for
  // "qcom,sdhci-msm").
  OSData *compatible = OSDynamicCast(OSData, provider->getProperty("compatible"));
  if (!compatible || compatible->getLength() != 16 ||
      memcmp(compatible->getBytesNoCopy(), "qcom,i2c-msm-v2", 16))
    return nullptr;
  native_qup_i2c_attached = 1;
  return IOService::probe(provider, score);
}

bool NativeQupI2c::start(IOService *provider) {
  if (!IOService::start(provider)) return false;
  if (!touchEnabled()) {
    // Standalone RPM L3/L16 boost without bringing up QUP5/TLMM/touch.
    (void)::rpmProbe();
    return true;
  }
  gate = IOLockAlloc();
  if (!gate) return false;

  if (provider->getResources() != kIOReturnSuccess) return false;
  // reg index 0 is the SE window (reg-names "qup_mem\0bam_mem\0" — the ADT
  // order NativeSdcc depends on for sdhc1, same convention here). T1/T3 run
  // SE PIO only; the BAM window is deliberately NOT mapped (plan
  // Architecture Decision 1: no DMA for touch frames).
  seMapping =
      provider->mapDeviceMemoryWithIndex(0, kIOMapAnywhere | kIOMapInhibitCache);
  if (!seMapping || seMapping->getLength() < kSeWindowBytes) {
    native_qup_i2c_error = DtFailMapping;
    return false;
  }
  ports.se = static_cast<uintptr_t>(seMapping->getVirtualAddress());
  core.setClock(kClockSrcHz, kClockBusHz);

  // GCC clocks before the first SE MMIO read: vote BLSP1 AHB, enable the QUP5
  // I2C apps branch, bounded-poll CLK_OFF. The GCC window is released right
  // away; clocks are never disabled in stop() (shared AHB vote).
  {
    IODeviceMemory *gmem = IODeviceMemory::withRange(kGccBase, kGccMapBytes);
    IOMemoryMap *gm = gmem ? gmem->map(kIOMapInhibitCache) : nullptr;
    if (gmem) gmem->release();
    if (!gm || gm->getLength() < kGccMapBytes) {
      if (gm) gm->release();
      native_qup_i2c_error = qup::DtFailGcc;
      IOLog("Y35A-QUP: GCC map failed\n");
      return false;
    }
    volatile uint32_t *gcc =
        reinterpret_cast<volatile uint32_t *>(gm->getVirtualAddress());
    gcc[kGccBlsp1AhbVote / 4] |= kBlsp1AhbBit;
    gcc[kGccQup5Cbcr / 4] |= kCbcrEnable;
    bool on = false;
    for (unsigned i = 0; i < kClockPollIters; ++i) {
      if (!(gcc[kGccQup5Cbcr / 4] & kCbcrClkOff)) { on = true; break; }
      IODelay(10);
    }
    const uint32_t cbcr = gcc[kGccQup5Cbcr / 4];
    uint32_t rcg = 0, bcr = 0;
    if (!on) { rcg = gcc[kGccQup5Rcg / 4]; bcr = gcc[kGccQup5Bcr / 4]; }
    gm->release();
    if (!on) {
      native_qup_i2c_error = qup::DtFailClock;
      IOLog("Y35A-QUP: QUP5 clock timeout cbcr=0x%08x rcg=0x%08x bcr=0x%08x\n", cbcr, rcg, bcr);
      return false;
    }
    IOLog("Y35A-QUP: QUP5 clock on cbcr=0x%08x\n", cbcr);
  }

  // TLMM pinmux: GPIO18 (SDA) / GPIO19 (SCL) -> blsp_i2c5 (func 2, 2 mA, no
  // bias; DTB pmx_i2c_5 qcom,pin-func=<2>, upstream pinctrl-msm8916.c). Without
  // this lk2nd's plain-GPIO pads leave the QUP unable to toggle the bus, which
  // surfaces as E_TIMEOUT_IN (buserr=5) with no NACK. Only pins 12..19 are
  // mapped: 12/13 are the touch reset/irq (released below), 18/19 the bus.
  {
    const unsigned firstPin = qup::tlmm::PIN_RESET;
    const unsigned pinSpan = qup::tlmm::PIN_SCL - firstPin + 1;
    IODeviceMemory *tmem = IODeviceMemory::withRange(
        kTlmmBase + uint64_t(firstPin) * qup::tlmm::PIN_STRIDE,
        pinSpan * qup::tlmm::PIN_STRIDE);
    IOMemoryMap *tm = tmem ? tmem->map(kIOMapInhibitCache) : nullptr;
    if (tmem) tmem->release();
    if (!tm || tm->getLength() < pinSpan * qup::tlmm::PIN_STRIDE) {
      if (tm) tm->release();
      native_qup_i2c_error = qup::DtFailPinmux;
      IOLog("Y35A-QUP: TLMM map failed\n");
      return false;
    }
    TlmmPorts tlmm;
    tlmm.base = static_cast<uintptr_t>(tm->getVirtualAddress());
    tlmm.firstPin = firstPin;
    // Touch IC bring-up BEFORE the QUP mux: release GPIO12 from reset (active-low
    // inferred from the DTB's pull-up active bias; v13 telemetry showed it parked
    // low with SDA held low), then, if SDA is still low, run the 9-clock bus
    // recovery in GPIO mode. Both leave GPIO18/19 on func 2 for the QUP.
    qup::tlmm::TouchBringReport tb;
    // W39A: ordering is owned by qupTouchBringUp() (I2cCore.h, host-tested).
    // y35a_l16_rpm >= 2: spmiProbe -> rpmProbe (L16 ON) -> post-L16 spmiProbe +
    // GPIO log -> 20 ms rail settle -> THEN the GPIO12 10 ms LOW / 200 ms HIGH
    // reset pulse (IC sees the pulse with 2.85 V live) -> bus recovery -> pinmux.
    // y35a_l16_rpm <= 1: unchanged legacy order (reset first, then probes).
    // SPMI/RPM access stays boot-arg gated (default off): y35a_spmi_probe reads
    // only; y35a_l16_rpm=2 is the one RPM write path.
    struct BringSteps {
      TlmmPorts &tlmm;
      qup::tlmm::TouchBringReport &tb;
      qup::tlmm::PinmuxReport &pm;
      void spmiProbe() { ::spmiProbe(); }  // read-only, y35a_spmi_probe-gated
      bool rpmProbe() { return ::rpmProbe(); }
      void postL16Log() {
        IOLog("Y35A-QUP: rpm post-L16 gpio12 io 0x%x sda(gpio18) io 0x%x irq(gpio13) io 0x%x\n",
              tlmm.read32(qup::tlmm::ioOffset(qup::tlmm::PIN_RESET)),
              tlmm.read32(qup::tlmm::ioOffset(qup::tlmm::PIN_SDA)),
              tlmm.read32(qup::tlmm::ioOffset(qup::tlmm::PIN_IRQ)));
      }
      void settleUs(uint32_t us) { tlmm.delayUs(us); }
      void releaseReset() {
        qupReleaseTouchReset(tlmm, tb);
        IOLog("Y35A-QUP: touch reset pre cfg 0x%03x io 0x%x low cfg 0x%03x io 0x%x high_oe1 cfg 0x%03x io 0x%x\n",
              tb.reset_before.cfg, tb.reset_before.io, tb.reset_low.cfg, tb.reset_low.io,
              tb.reset_high_oe1.cfg, tb.reset_high_oe1.io);
        IOLog("Y35A-QUP: touch irq-gpio pre cfg 0x%03x io 0x%x post cfg 0x%03x io 0x%x\n",
              tb.irq_before.cfg, tb.irq_before.io, tb.irq_after.cfg, tb.irq_after.io);
        IOLog("Y35A-QUP: reset_low sda io 0x%x irq io 0x%x (GPIO12 held LOW)\n",
              tb.sda_reset_low, tb.irq_reset_low);
      }
      bool recoverBus() {
        const bool freed = qupRecoverBus(tlmm, tb);
        IOLog("Y35A-QUP: bus recovery sda io %x->%x clocks=%u freed=%d scl io %x->%x rst io %x->%x irq io %x->%x\n",
              tb.sda_after_release.io, tb.sda_after_recover.io, tb.clocks_sent, freed ? 1 : 0,
              tb.scl_before_recover.io, tb.scl_after_release.io,
              tb.reset_before_recover.io, tb.reset_after_recover.io,
              tb.irq_before_recover.io, tb.irq_after_recover.io);
        return freed;
      }
      bool configPins() { return qupConfigI2c5Pins(tlmm, pm); }
    };
    qup::tlmm::PinmuxReport pm;
    const uint32_t l16Level = l16RpmLevel();
    {  // initial touch GPIO pre-state, before any reset/probe touches the pads
      IOLog("Y35A-QUP: touch pre-state l16_rpm=%u gpio12 io 0x%x gpio13 io 0x%x sda(gpio18) io 0x%x\n",
            l16Level, tlmm.read32(qup::tlmm::ioOffset(qup::tlmm::PIN_RESET)),
            tlmm.read32(qup::tlmm::ioOffset(qup::tlmm::PIN_IRQ)),
            tlmm.read32(qup::tlmm::ioOffset(qup::tlmm::PIN_SDA)));
    }
    BringSteps steps{tlmm, tb, pm};
    bool pinsOk = false;
    qupTouchBringUp(steps, l16Level, pinsOk);
    tm->release();
    IOLog("Y35A-QUP: TLMM sda cfg 0x%03x->0x%03x scl cfg 0x%03x->0x%03x io %x/%x\n",
          pm.sda_before.cfg, pm.sda_after.cfg, pm.scl_before.cfg, pm.scl_after.cfg,
          pm.sda_after.io, pm.scl_after.io);
    IOLog("Y35A-QUP: TLMM reset-gpio cfg 0x%03x io 0x%x irq-gpio cfg 0x%03x io 0x%x\n",
          pm.reset.cfg, pm.reset.io, pm.irq.cfg, pm.irq.io);
    if (!pinsOk) {
      native_qup_i2c_error = qup::DtFailPinmux;
      IOLog("Y35A-QUP: TLMM pinmux readback mismatch\n");
      return false;
    }
  }

  // Engine identity/state before the first transaction (bounded: one line).
  IOLog("Y35A-QUP: hw_ver 0x%08x qup_state 0x%x clk_ctl 0x%08x\n",
        core.hwVersion(), core.stateRaw(), core.clkCtl());

  // Attach assert (skeleton decision): the engine must be idle when the
  // session opens — lk2nd hands the bus over between transactions. If the
  // status word reports an active line or carries error bits, one SW_RESET
  // teardown (QupI2c::reset, the T1.4 API) retries; a still-busy engine
  // refuses start() rather than driving into it.
  IOLockLock(gate);
  bool idle = (ports.read32(qup::SE_I2C_STATUS) &
               (qup::BUS_ACTIVE | qup::STATUS_ERROR_MASK)) == 0;
  if (!idle && core.reset())
    idle = (ports.read32(qup::SE_I2C_STATUS) &
            (qup::BUS_ACTIVE | qup::STATUS_ERROR_MASK)) == 0;
  IOLockUnlock(gate);
  if (!idle) {
    native_qup_i2c_error = core.lastError();
    return false;
  }

  // DT grandchild resolution: the IOPlatformDevice nub is registered in
  // gIODTPlane at its real DT position (IODTPlatformExpert::createNub ->
  // IOPlatformDevice::init(from, gIODTPlane)), so childFromPath("rmi4") on
  // the provider walks the ADT's nested slave node (rmi4 under qup_i2c5).
  IORegistryEntry *rmi = provider->childFromPath("rmi4", gIODTPlane);
  if (!rmi) {
    native_qup_i2c_error = DtFailRmiNode;
    return false;
  }
  native_qup_i2c_dt_child = 1;
  bool published = publishRmiFacts(rmi);
  rmi->release();  // childFromPath returns a retained entry
  if (!published) {
    native_qup_i2c_error = DtFailFacts;
    return false;
  }

  native_qup_i2c_started = 1;
  IOLog("Y35A-QUP: start ok slave=0x%02x\n", unsigned(slaveAddr));
  registerService();  // the personality engine can now attach NativeHidDigitizer
  return true;
}

// W39A: one bounded 7-bit bus scan on the FIRST E_NACK, logged as one line.
// Free function (not a member: NativeQupI2c.h is outside this worker's scope).
// QupI2c::scanBus() is internally guarded (scanDone_/scanning_), never touches
// firstFailure()/lastError(), and runs from the top-level write()/readAt() only,
// under the gate the caller already holds. Returns the scan result for tests.
template <class Core> void scanOnFirstNack(Core &core) {
  if (core.lastError() != qup::E_NACK || core.scanDone()) return;
  const typename Core::ScanResult r = core.scanBus();
  if (!r.ran) return;
  char list[8 * 6 + 1];
  unsigned n = 0;
  list[0] = 0;
  const unsigned shown = r.hits < 8 ? r.hits : 8;
  static const char hex[] = "0123456789abcdef";
  for (unsigned i = 0; i < shown && n + 6 < sizeof(list); ++i) {
    if (i) list[n++] = ',';
    list[n++] = '0'; list[n++] = 'x';
    list[n++] = hex[(r.addrs[i] >> 4) & 0xf];
    list[n++] = hex[r.addrs[i] & 0xf];
    list[n] = 0;
  }
  IOLog("Y35A-QUP: i2c scan hits=%u addrs=%s\n", r.hits, shown ? list : "none");
}

bool NativeQupI2c::write(const uint8_t *b, unsigned len) {
  if (!gate || !b || !len) return false;
  qup::Msg m{slaveAddr, false, uint16_t(len), const_cast<uint8_t *>(b)};
  IOLockLock(gate);
  ports.spinsLeft = kPollSpins;
  bool ok = core.xfer(&m, 1);
  if (!ok) { logFirstFailure(); scanOnFirstNack(core); }
  IOLockUnlock(gate);
  if (ok) __atomic_fetch_add(&native_qup_i2c_transfers, 1, __ATOMIC_RELAXED);
  else __atomic_fetch_add(&native_qup_i2c_failures, 1, __ATOMIC_RELAXED);
  return ok;
}

bool NativeQupI2c::readAt(uint8_t reg, uint8_t *buf, unsigned len) {
  if (!gate || !buf || !len || len > 256) return false;
  qup::Msg list[2] = {{slaveAddr, false, 1, &reg},
                      {slaveAddr, true, uint16_t(len), buf}};
  IOLockLock(gate);
  ports.spinsLeft = kPollSpins;
  bool ok = core.xfer(list, 2);  // I2cCore joins into one repeated-start txn
  if (!ok) { logFirstFailure(); scanOnFirstNack(core); }
  IOLockUnlock(gate);
  if (ok) __atomic_fetch_add(&native_qup_i2c_transfers, 1, __ATOMIC_RELAXED);
  else __atomic_fetch_add(&native_qup_i2c_failures, 1, __ATOMIC_RELAXED);
  return ok;
}

// Caller holds the gate. One line, once per boot: the engine snapshot the core
// captured at the moment of the first failure (err, state, operational,
// error flags, I2C status decoded, MX counts) plus the floating-pad verdict.
void NativeQupI2c::logFirstFailure() {
  if (failureLogged) return;
  const qup::Diag &d = core.firstFailure();
  if (!d.valid) return;
  failureLogged = true;
  IOLog("Y35A-QUP: first xfer fail err=%u state=0x%x oper=0x%08x errflags=0x%x "
        "i2c_status=0x%08x nack=%d arb=%d clk=%u data=%u mx_in=%u mx_rd=%u floating=%d "
        "clk_ctl=0x%08x sda_held_low=%d\n",
        d.err, d.state, d.operational, d.error_flags, d.i2c_status, d.nack() ? 1 : 0,
        d.arbLost() ? 1 : 0, d.clkState(), d.dataState(), d.mx_input, d.mx_read,
        d.floatingPadSignature() ? 1 : 0, d.clk_ctl, d.sdaHeldLow() ? 1 : 0);
}

bool NativeQupI2c::resetBus() {
  if (!gate) return false;
  IOLockLock(gate);
  bool ok = core.reset();
  IOLockUnlock(gate);
  return ok;
}

unsigned NativeQupI2c::lastError() const { return core.lastError(); }

void NativeQupI2c::stop(IOService *provider) {
  // Every transfer completes synchronously under the gate (polled PIO), so no
  // engine operation outlives the driver; quiescing is closing state.
  native_qup_i2c_started = 0;
  IOService::stop(provider);
}

void NativeQupI2c::free() {
  if (seMapping) { seMapping->release(); seMapping = nullptr; }
  if (gate) { IOLockFree(gate); gate = nullptr; }
  ports.se = 0;
  IOService::free();
}
