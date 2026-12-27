// SPDX-License-Identifier: BSD-2-Clause-Patent
// NativeIOSurfaceRoot - see NativeIOSurfaceRoot.h. Kernel shell only; every
// bounds/refcount/layout decision is IOSurfaceCore.h (locked by host test).
//
// Diagnostics: TMARK slot 0xED is mirrored as native_iosurface_started
// (service registered). Slot 0xED only; 0xE9..0xEC and 0xEE are owned
// elsewhere. Wiring into Y35A_TMARK is left to the integrator.
#include <IOKit/IOBufferMemoryDescriptor.h>
#include <IOKit/IOLib.h>
#include <IOKit/IOMemoryDescriptor.h>
#include <libkern/c++/OSDictionary.h>
#include <libkern/c++/OSSerialize.h>
#include <libkern/c++/OSString.h>
#include <libkern/c++/OSUnserialize.h>
#include <libkern/copyio.h>
#include <kern/thread.h>
#include <mach/vm_param.h>
#include <mach/port.h>
#if defined(KERNEL)
#include <pexpert/pexpert.h>
#endif
#include <sys/proc.h>

#include "NativeIOSurfaceRoot.h"

#if defined(XNU_Y35A_A53) && !defined(__ARM_16K_PG__)
#define QCOM_IOSURFACE_TMARK_ED 0xEDu
#endif

extern "C" {
volatile uint32_t native_iosurface_started = 0;  // TMARK 0xED mirror
volatile uint32_t native_iosurface_creates = 0;
/*
 * Per-pid create counts. The IOLog ring is a fixed 53232-byte window, so the
 * create lines from SpringBoard's bring-up are overwritten long before a
 * capture happens; these counters survive that and answer the one question
 * the ring cannot: did SpringBoard ever create a surface at all.
 */
volatile uint32_t native_iosurface_creates_sb = 0;
volatile uint32_t native_iosurface_creates_bb = 0;
volatile uint32_t native_iosurface_creates_other = 0;
volatile uint32_t native_iosurface_rejects = 0;
volatile uint32_t native_iosurface_last_selector = 0;
}
// M7 v41: XNU user backtrace of the calling thread (patches/xnu/
// native-y35a-cur-bt-v1.patch). Off unless y35a_exec_trace=1. Declared weak
// like native_display_set_surface_resolver below: an archive-linked XNU build
// always defines it, and a host or partial link leaves a null to test.
extern "C" void y35a_log_cur_bt(const char *tag, uint32_t a, uint32_t b)
    __attribute__((weak_import));

namespace {
using namespace iosurfacecore;

QcomIOSurfaceRoot *gRoot = nullptr;
uint32_t gIosLog = 0;  // first-16 create/lookup log budget
uint32_t gIosRejLog = 0;
bool rejLogDue() { const uint32_t n = gIosRejLog++; return n < 16 || (n & 0xff) == 0; }

// W36B-3 bounded diagnostics. Every counter is bumped under the IOSurface gate
// (or OSIncrementAtomic) and every IOLog happens after the gate is released so
// the console ring never floods and no log call sits inside the lock.
constexpr uint32_t kCreateLogBudget = 16;   // first 16 created surfaces
constexpr uint32_t kLockLogBudget = 24;     // first 24 Lock+Unlock calls total
constexpr uint32_t kResolveLogBudget = 24;  // <= 24 resolve lines total
constexpr uint32_t kResolveIdSlots = 16;    // ids 0..15 get a once-per-id line
// M7 v38 secondary budgets, so SpringBoard (pid 35) and surfaces with a
// high id stay visible after the primary budgets are spent by early boot traffic.
// kSbCreateLogBudget extra create lines for id >= kSbMinId (the ids SpringBoard
// creates through the port path); kSbLockLogBudget extra lock/unlock lines
// for SpringBoard or id >= kSbMinId. The total stays small enough that the
// lines cannot wrap the console ring.
constexpr uint32_t kSbMinId = 20;
constexpr uint32_t kSbCreateLogBudget = 16;
constexpr uint32_t kSbLockLogBudget = 16;
constexpr int kSbPid = 35;  // SpringBoard
// M7 v39 budgets for backboardd (pid 36), separate from the primary and the
// SpringBoard budgets above: kBBCreateLogBudget create lines and
// kBBRejectLogBudget reject lines whatever the surface id, selector or the
// state of the other budgets, kBBLockLogBudget lock/unlock lines and
// kBBBulkLogBudget selector 0x1a lines. They only add log lines.
constexpr int kBBPid = 36;  // backboardd
constexpr uint32_t kBBCreateLogBudget = 12;
constexpr uint32_t kBBRejectLogBudget = 12;
constexpr uint32_t kBBLockLogBudget = 64;
constexpr uint32_t kBBBulkLogBudget = 12;
constexpr uint32_t kBBLockTotalSlots = 16;  // ids with a cumulative lock count
// M7 v40: kBBPxProbeBudget pixel probes of the page surfaces (ids 1, 2 and 3)
// of pid 36, taken at the opt 0 unlock. kBBLockLogBudget above is raised to 64
// so the lock pairs past the first frames, and their thread ids, stay visible.
constexpr uint32_t kBBPxProbeBudget = 12;
// M7 v41: kBBLck0BtBudget / kBBLck1BtBudget user backtraces of the pid 36
// lock (opts 0 and opts 1) of page surfaces 1..3, and kSbPxProbeBudget
// non-zero byte probes of the SpringBoard surfaces with id >= kSbMinId. Each
// line, and each byte probe, is printed after IOLockUnlock.
constexpr uint32_t kBBLck0BtBudget = 3;
constexpr uint32_t kBBLck1BtBudget = 3;
constexpr uint32_t kSbPxProbeBudget = 6;
constexpr uint32_t kSbPxProbeScanMax = 524288;  // bytes scanned per probe at most
uint32_t gBBLck0Bt = 0;                     // opts 0 backtraces so far
uint32_t gBBLck1Bt = 0;                     // opts 1 backtraces so far
uint32_t gSbPxProbeLog = 0;                 // SpringBoard byte probes so far
uint32_t gCreateLog = 0;                    // surfaces logged so far
uint32_t gLockLog = 0;                      // lock+unlock lines so far
uint32_t gResolveLog = 0;                   // resolve lines so far
uint32_t gPortCreateLog = 0;                // Mach port creates logged so far
uint32_t gPortLookupLog = 0;                // Mach port lookups logged so far
uint32_t gSbCreateLog = 0;                   // secondary create lines so far
uint32_t gSbLockLog = 0;                     // secondary lock+unlock lines so far
uint32_t gBBCreateLog = 0;                   // backboardd create lines so far
uint32_t gBBRejectLog = 0;                   // backboardd reject lines so far
uint32_t gBBLockLog = 0;                     // backboardd lock+unlock lines so far
uint32_t gBBBulkLog = 0;                     // backboardd bulk-attachment lines so far
uint32_t gBBPxProbeLog = 0;                  // backboardd pixel probe lines so far
uint32_t gBBLockTotalId[kBBLockTotalSlots] = {};
uint32_t gBBLockTotal[kBBLockTotalSlots] = {};
uint32_t gBBLockTotalNext = 0;
bool gBBLockLine = false;                    // set by lockLogDue, read by the caller
bool gResolveSeen[kResolveIdSlots] = {};    // id already logged once
uint32_t gResolveSeed[kResolveIdSlots] = {};  // last seed logged per id
bool gResolveSeedKnown[kResolveIdSlots] = {};
bool portCreateLogDue() { return gPortCreateLog < kCreateLogBudget && ++gPortCreateLog <= kCreateLogBudget; }
bool portLookupLogDue() { return gPortLookupLog < kCreateLogBudget && ++gPortLookupLog <= kCreateLogBudget; }

// Keep creation facts on the surface until the first successful event of each
// kind. Four lifetime admissions, two one-shot flags each, no extra create line.
constexpr uint32_t k420SurfaceBudget = 4;
uint32_t g420Tracked = 0;
bool g420UV80 = false;

struct Snap420 {
  bool valid, read, hasAddr, uv80;
  uint32_t id, format, width, height, rawPlaneCount, planes, seed, matrix;
  PlaneParams y, uv;
  PlaneSample420 ys, uvs;
  Bands420 bands;
};
Snap420 g420Snap = {};

constexpr uint32_t kBgraBigBudget = 4;
uint32_t gBgraBigLog = 0;
uint32_t gBgraBigSeenId[kBgraBigBudget] = {};
uint8_t gBgraBigSeenRead[kBgraBigBudget] = {};
struct BgraBigSnap {
  bool valid, read;
  uint32_t id, w, h, opts, seed;
  BgraBigSample sample;
};
BgraBigSnap gBgraBigSnap = {};
static char lastBgraBig[144] = "none";
static uint32_t gBgraBigBestNz = 0;
// Default-off WWDC2018 wallpaper fallback (y35a_wp_bgra_fallback=1).
constexpr uint32_t kWpCacheDim = 180u;
constexpr size_t kWpCacheBytes = size_t(kWpCacheDim) * kWpCacheDim * 4u;
bool gWpFallback = false;
uint8_t *gWpCache = nullptr;
bool gWpCacheValid = false;
uint32_t gWpCacheSrcId = 0;

void captureWpCacheLocked(const Surface *s) {
  if (!gWpFallback || !s || s->pixelFormat != 0x42475241u ||
      s->width < 1000u || s->height < 1000u)
    return;
  if (gWpCacheValid && gWpCacheSrcId == s->id) return;
  const BgraBigSample smp = sampleBgraBig(*s);
  if (!isVividBgraBig(smp)) return;
  if (!gWpCache) gWpCache = static_cast<uint8_t *>(IOMalloc(kWpCacheBytes));
  if (!gWpCache) return;
  if (downsampleBgraSquare(*s, gWpCache, kWpCacheDim)) {
    gWpCacheValid = true;
    gWpCacheSrcId = s->id;
  }
}

// Gate held. Capture up to 4 distinct (id, isRead) large BGRA surfaces
// regardless of surface id (e.g. wallpaper staging id < kSbMinId).
void captureBgraBig(const Surface *s, uint32_t opts, bool read) {
  if (!s || gBgraBigLog >= kBgraBigBudget) return;
  const BgraBigSample smp = sampleBgraBig(*s);
  if (!smp.valid) return;
  for (uint32_t i = 0; i < gBgraBigLog; ++i)
    if (gBgraBigSeenId[i] == s->id && gBgraBigSeenRead[i] == uint8_t(read)) return;
  gBgraBigSeenId[gBgraBigLog] = s->id;
  gBgraBigSeenRead[gBgraBigLog] = uint8_t(read);
  ++gBgraBigLog;
  gBgraBigSnap = {true, read, s->id, s->width, s->height, opts, s->seed, smp};
  if (gBgraBigLog == 1 || smp.nz > gBgraBigBestNz) {
    gBgraBigBestNz = smp.nz;
    snprintf(lastBgraBig, sizeof(lastBgraBig),
             "id=%u %s %ux%u o=%x sd=%u nz=%u/%u s=%08x,%08x,%08x,%08x,%08x",
             s->id, read ? "r" : "w", s->width, s->height, opts, s->seed,
             smp.nz, smp.total, smp.s[0], smp.s[1], smp.s[2], smp.s[3], smp.s[4]);
  }
}

void logBgraBigSnap(const BgraBigSnap &b, int pid) {
  IOLog("Y35A-IOSURF: BgraBig pid=%d id=%u %ux%u opt=0x%x seed=%u "
        "s=%08x,%08x,%08x,%08x,%08x nz=%u/%u\n",
        pid, b.id, b.w, b.h, b.opts, b.seed,
        b.sample.s[0], b.sample.s[1], b.sample.s[2], b.sample.s[3], b.sample.s[4],
        b.sample.nz, b.sample.total);
}

// Gate held. Neither the surface nor its backing escapes to the logger.
void capture420(Surface *s, bool read) {
  if (!s || !s->kva) return;
  Trace420 &trace = s->trace420;
  bool &pending = read ? trace.readPending : trace.writePending;
  if (!pending) return;
  pending = false;
  g420Snap = {true, read, trace.hasAddr, trace.uv80,
              s->id, s->pixelFormat, s->width, s->height, trace.rawPlaneCount,
              s->planeCount, s->seed, get32(s->kva + s->infoOffset + info::yCbCrMatrix),
              s->planes[0], s->planes[1], sample420Plane(*s, 0), sample420Plane(*s, 1),
              sample420Bands(*s)};
}

void log420Snap(const Snap420 &c, int pid) {
  IOLog("Y35A-IOSURF: 420 %s pid=%d id=%u fmt=%x %ux%u rawPlaneCount=%u planes=%u "
        "hasAddr=%u uv80=%u seed=%u ycbcrMatrix=%u p0=%u,%u,%u,%u p1=%u,%u,%u,%u "
        "Y=%u/%u,%u/%u,%08x UV=%u/%u,%u/%u,%08x\n",
        c.read ? "read-lock" : "write-unlock", pid, c.id, c.format, c.width, c.height,
        c.rawPlaneCount, c.planes, uint32_t(c.hasAddr), uint32_t(c.uv80), c.seed, c.matrix,
        c.y.offset, c.y.bytesPerRow, c.y.bytesPerElement, c.y.size,
        c.uv.offset, c.uv.bytesPerRow, c.uv.bytesPerElement, c.uv.size,
        c.ys.nonzero, c.ys.bytes, c.ys.spotNonzero, c.ys.spots, c.ys.head,
        c.uvs.nonzero, c.uvs.bytes, c.uvs.spotNonzero, c.uvs.spots, c.uvs.head);
  if (c.bands.valid)
    IOLog("Y35A-IOSURF: 420bands id=%u y=%02x,%02x,%02x,%02x,%02x r=%02x..%02x "
          "uv=%04x,%04x,%04x,%04x,%04x midNz=%u/16\n",
          c.id, c.bands.y[0], c.bands.y[1], c.bands.y[2], c.bands.y[3], c.bands.y[4],
          c.bands.yMin, c.bands.yMax, c.bands.uv[0], c.bands.uv[1], c.bands.uv[2],
          c.bands.uv[3], c.bands.uv[4], c.bands.midNz);
}

// Snapshot of a freshly created surface, copied under the gate, logged after.
// createLocked() fills gCreateSnap while the gate
// is held; the caller drains it with takeCreateSnap() after IOLockUnlock.
struct CreateSnap {
  bool valid;
  uint32_t id, w, h, bpr, bytes, fourcc, planes;
  uint64_t phys;
};
CreateSnap gCreateSnap = {};

// Gate held. Returns true when this create is inside the 16-surface budget.
bool createLogDue() { return gCreateLog++ < kCreateLogBudget; }

// Gate held. backboardd budget: the first kBBCreateLogBudget creates by pid 36,
// whatever the surface id and whether or not the other budgets are spent.
bool bbCreateLogDue() { return proc_selfpid() == kBBPid && gBBCreateLog++ < kBBCreateLogBudget; }

// Gate held. Secondary budget: the first kSbCreateLogBudget creates of a
// surface with id >= kSbMinId, whether or not the primary budget is spent.
bool sbCreateLogDue(uint32_t id) {
  if (id < kSbMinId || gSbCreateLog >= kSbCreateLogBudget) return false;
  ++gSbCreateLog;
  return true;
}

// Gate NOT required to call, but the snapshot is only written under the gate,
// so callers invoke this while still holding it (copy out, then unlock, then log).
bool takeCreateSnap(CreateSnap *out) {
  if (!gCreateSnap.valid) return false;
  *out = gCreateSnap;
  gCreateSnap.valid = false;
  return true;
}

void logCreateSnap(const CreateSnap &c, int pid) {
  IOLog("Y35A-IOSURF: create id=%u w=%u h=%u bpr=%u bytes=%u fourcc=0x%x planes=%u phys=0x%llx pid=%d\n",
        c.id, c.w, c.h, c.bpr, c.bytes, c.fourcc, c.planes,
        static_cast<unsigned long long>(c.phys), pid);
}

// Lock/Unlock snapshot: filled inside dispatchLocked (gate held), drained and
// logged by externalMethod after IOLockUnlock. Budget: first 24 Lock+Unlock
// calls combined; the budget is consumed under the gate.
struct LockSnap {
  bool valid, isUnlock;
  uint32_t id, opts, seed, locks;
  // Only the pid 36 lines carry these (see kBBLockLogBudget).
  bool bb;
  uint32_t total;      // cumulative number of pid 36 locks of this surface id
  uint64_t prot;       // protection word of the shared info block (+0x28)
  uint64_t tid;        // thread_tid(current_thread()) of the locking thread
};
LockSnap gLockSnap = {};

// Gate held. Thread id of the calling thread, taken while the gate is held;
// the line is printed after the unlock. kern/thread.h declares both calls
// against the thread_t type IOLib.h already uses.
uint64_t bbThreadTid() { return thread_tid(current_thread()); }

// Gate held. Cumulative pid 36 lock count of one surface id. Ids grow without
// bound, so the counts live in a small table keyed by id; the entry claimed
// longest ago is reused when the table is full.
uint32_t bbLockTotal(uint32_t id) {
  uint32_t i;
  for (i = 0; i < kBBLockTotalSlots && gBBLockTotalId[i] != id; ++i) {
  }
  if (i == kBBLockTotalSlots) {
    i = gBBLockTotalNext++ % kBBLockTotalSlots;
    gBBLockTotalId[i] = id;
    gBBLockTotal[i] = 0;
  }
  return ++gBBLockTotal[i];
}

// Gate held. Protection word of the shared info block; 0 when the surface is
// gone or has no backing yet.
uint64_t bbSurfaceProt(const Surface *s) {
  return s && s->kva ? get64(s->kva + s->infoOffset + info::protection) : 0ULL;
}

// Gate held. backboardd (pid 36) first, from its own budget and for any id;
// then the primary budget; then the secondary budget for SpringBoard or
// id >= kSbMinId. Every line uses the lock/unlock snapshot format; the pid 36
// lines append the cumulative lock count and the protection word.
bool lockLogDue(uint32_t id) {
  gBBLockLine = false;
  if (proc_selfpid() == kBBPid && gBBLockLog < kBBLockLogBudget) {
    ++gBBLockLog;
    gBBLockLine = true;
    return true;
  }
  if (gLockLog < kLockLogBudget) return gLockLog++ < kLockLogBudget;
  const bool sb = proc_selfpid() == kSbPid || id >= kSbMinId;
  if (!sb || gSbLockLog >= kSbLockLogBudget) return false;
  ++gSbLockLog;
  return true;
}

bool takeLockSnap(LockSnap *out) {
  if (!gLockSnap.valid) return false;
  *out = gLockSnap;
  gLockSnap.valid = false;
  return true;
}

void logLockSnap(const LockSnap &l, int pid) {
  if (l.bb) {
    // pid 36 line: the base format plus the cumulative count, the word and the
    // thread id, so the opt 0 and opt 1 lock pairs can be told apart.
    IOLog("Y35A-IOSURF: %s id=%u opt=0x%x seed=%u locks=%u pid=%d total=%u prot=0x%llx tid=0x%llx\n",
          l.isUnlock ? "unlock" : "lock", l.id, l.opts, l.seed, l.locks, pid, l.total,
          static_cast<unsigned long long>(l.prot), static_cast<unsigned long long>(l.tid));
    return;
  }
  if (l.isUnlock)
    IOLog("Y35A-IOSURF: unlock id=%u opt=0x%x seed=%u locks=%u pid=%d\n", l.id, l.opts, l.seed,
          l.locks, pid);
  else
    IOLog("Y35A-IOSURF: lock id=%u opt=0x%x seed=%u locks=%u pid=%d\n", l.id, l.opts, l.seed,
          l.locks, pid);
}

// Selector 0x1a snapshot for backboardd: the EDR factor pair as requested and
// as stored, copied under the gate. externalMethod logs it after IOLockUnlock.
struct BulkSnap {
  bool valid;
  uint32_t id, in5c, in60, out5c, out60;
  uint64_t mask;
};
BulkSnap gBulkSnap = {};

// Gate held. Says whether this selector 0x1a call earns a pid 36 line.
bool bbBulkLogDue() { return proc_selfpid() == kBBPid && gBBBulkLog < kBBBulkLogBudget; }

// Gate held, after setBulkAttachments: the stored pair is what the call left.
void fillBulkSnap(const uint8_t *in, uint32_t inLen, uint32_t id, const Surface *s) {
  ++gBBBulkLog;
  gBulkSnap.valid = true;
  gBulkSnap.id = id;
  const bool full = in && inLen == kBulkAttachBytes;
  gBulkSnap.mask = full ? get64(in + kBulkAttachMaskOff) : 0;
  gBulkSnap.in5c = full ? get32(in + 0x5c) : 0;
  gBulkSnap.in60 = full ? get32(in + 0x60) : 0;
  gBulkSnap.out5c = s ? get32(s->bulkAttachments + 0x5c) : 0;
  gBulkSnap.out60 = s ? get32(s->bulkAttachments + 0x60) : 0;
}

bool takeBulkSnap(BulkSnap *out) {
  if (!gBulkSnap.valid) return false;
  *out = gBulkSnap;
  gBulkSnap.valid = false;
  return true;
}

void logBulkSnap(const BulkSnap &b, int pid) {
  IOLog("Y35A-IOSURF: bulk id=%u mask=0x%llx in=%u,%u stored=%u,%u pid=%d\n", b.id,
        static_cast<unsigned long long>(b.mask), b.in5c, b.in60, b.out5c, b.out60, pid);
}

// Outside the gate. backboardd reject lines come from their own budget, so
// every reject of pid 36 is logged whatever the selector and the reject budget.
bool bbRejectLogDue() { return proc_selfpid() == kBBPid && gBBRejectLog++ < kBBRejectLogBudget; }

// M7 v40 page-surface pixel probe: whole-surface non-zero count, colour sum,
// first non-zero pixel, and two single samples, copied under the gate and
// printed after IOLockUnlock. externalMethod drains it like the other snapshots.
struct PxSnap {
  bool valid;
  uint32_t id, seed, nz, sum, fx, fy, pxFirst, pxQ1, pxMid;
  uint32_t gW, gH, gBpe, gBpr, gHasKva, gPlaneCount;
  uint64_t gMapBytes;
  uint64_t tid;
};
PxSnap gPxSnap = {};

// Gate held, at the opt 0 unlock of a page surface (ids 1, 2 and 3) of pid 36.
// The geometry is checked before anything is read: 32-bit elements, non-zero
// dimensions, a row at least width * 4 bytes wide, and the whole image inside
// mapBytes (infoOffset + one page, the size of the backing mapping).
void fillPxSnap(uint32_t id, uint32_t seed, const Surface *s) {
  // A surface without a backing is still reported, as fullNz=0 with no first
  // pixel, so "not mapped yet" cannot be mistaken for "rendered blank".
  gPxSnap.valid = true;
  gPxSnap.id = id;
  gPxSnap.seed = seed;
  gPxSnap.nz = gPxSnap.sum = gPxSnap.fx = gPxSnap.fy = gPxSnap.pxFirst = 0;
  gPxSnap.pxQ1 = gPxSnap.pxMid = 0;
  // W99: record the geometry regardless of whether the scan below runs, so a
  // fullNz=0 line can be told apart from "the geometry gate itself rejected
  // this surface" (zero width/height, wrong bytesPerElement, no kva yet, or
  // an undersized mapBytes) versus "the scan ran and genuinely found nothing
  // but zero pixels".
  gPxSnap.gW = s ? s->width : 0;
  gPxSnap.gH = s ? s->height : 0;
  gPxSnap.gBpe = s ? s->bytesPerElement : 0;
  gPxSnap.gBpr = s ? s->bytesPerRow : 0;
  gPxSnap.gHasKva = (s && s->kva) ? 1u : 0u;
  gPxSnap.gPlaneCount = s ? s->planeCount : 0;
  gPxSnap.gMapBytes = s ? s->mapBytes : 0;
  if (s && s->kva && s->bytesPerElement == 4 && s->width > 0 && s->height > 0 &&
      s->bytesPerRow >= uint64_t(s->width) * 4 &&
      uint64_t(s->height) * s->bytesPerRow <= s->mapBytes) {
    const uint32_t stride = s->bytesPerRow >> 2;  // words per row
    const uint32_t *px = reinterpret_cast<const uint32_t *>(s->kva);
    for (uint32_t y = 0; y < s->height; ++y) {
      const uint32_t *row = px + y * stride;
      for (uint32_t x = 0; x < s->width; ++x) {
        const uint32_t v = row[x] & 0xffffffu;
        if (v == 0) continue;
        if (gPxSnap.nz == 0) {
          gPxSnap.pxFirst = v;
          gPxSnap.fx = x;
          gPxSnap.fy = y;
        }
        ++gPxSnap.nz;
        gPxSnap.sum += v;
      }
    }
    gPxSnap.pxQ1 = px[(s->height / 4) * stride + s->width / 2] & 0xffffffu;
    gPxSnap.pxMid = px[(s->height / 2) * stride + s->width / 2] & 0xffffffu;
  }
  ++gBBPxProbeLog;
  gPxSnap.tid = bbThreadTid();
}

bool takePxSnap(PxSnap *out) {
  if (!gPxSnap.valid) return false;
  *out = gPxSnap;
  gPxSnap.valid = false;
  return true;
}

void logPxSnap(const PxSnap &p) {
  IOLog("Y35A-IOSURF: PxProbe id=%u seed=%u fullNz=%u sum=%08x first=%u,%u:%06x pxQ1=%06x "
        "pxMid=%06x tid=0x%llx geom w=%u h=%u bpe=%u bpr=%u hasKva=%u planes=%u mapBytes=%llu\n",
        p.id, p.seed, p.nz, p.sum, p.fx, p.fy, p.pxFirst, p.pxQ1, p.pxMid,
        static_cast<unsigned long long>(p.tid), p.gW, p.gH, p.gBpe, p.gBpr,
        p.gHasKva, p.gPlaneCount, static_cast<unsigned long long>(p.gMapBytes));
}

// M7 v41 SpringBoard byte probe: non-zero bytes of the surface payload, counted
// under the gate and printed after IOLockUnlock. Byte based, so it sees a
// surface whatever its element size or geometry.
struct SbPxSnap {
  bool valid;
  uint32_t id, fourcc, bytes, nzBytes, firstOff, firstVal;
};
SbPxSnap gSbPxSnap = {};

// Gate held, at the opt 0 unlock of a SpringBoard surface with id >= kSbMinId.
// The scan never leaves the mapped backing: no more than allocSize (the
// payload the creator asked for), no more than mapBytes (the mapping), and no
// more than kSbPxProbeScanMax bytes. A surface without backing is still
// reported, as bytes=0.
void fillSbPxSnap(uint32_t id, const Surface *s) {
  const uint8_t *b = (s && s->kva) ? s->kva : nullptr;
  uint32_t cap = b ? s->allocSize : 0;
  if (uint64_t(cap) > s->mapBytes) cap = uint32_t(s->mapBytes);
  if (cap > kSbPxProbeScanMax) cap = kSbPxProbeScanMax;
  gSbPxSnap.valid = true;
  gSbPxSnap.id = id;
  gSbPxSnap.fourcc = s ? s->pixelFormat : 0;
  gSbPxSnap.bytes = cap;
  gSbPxSnap.nzBytes = 0;
  gSbPxSnap.firstOff = 0;
  gSbPxSnap.firstVal = 0;
  for (uint32_t i = 0; i < cap; ++i) {
    const uint8_t v = b[i];
    if (v == 0) continue;
    if (gSbPxSnap.nzBytes == 0) {
      gSbPxSnap.firstOff = i;
      gSbPxSnap.firstVal = v;
    }
    ++gSbPxSnap.nzBytes;
  }
  ++gSbPxProbeLog;
}

bool takeSbPxSnap(SbPxSnap *out) {
  if (!gSbPxSnap.valid) return false;
  *out = gSbPxSnap;
  gSbPxSnap.valid = false;
  return true;
}

void logSbPxSnap(const SbPxSnap &p) {
  IOLog("Y35A-IOSURF: SbPxProbe id=%u fourcc=0x%08x bytes=%u nzBytes=%u first=%u:%02x\n", p.id,
        p.fourcc, p.bytes, p.nzBytes, p.firstOff, unsigned(p.firstVal));
}

// Physical address of segment 0 of the backing descriptor; 0 when unknown.
uint64_t backingPhys(IOBufferMemoryDescriptor *bmd) {
  if (!bmd) return 0;
  return uint64_t(bmd->getPhysicalSegment(0, nullptr));
}

IOReturn toIOReturn(uint32_t e) {
  switch (e) {
    case Ok: return kIOReturnSuccess;
    case ErrBounds: return kIOReturnNoSpace;
    case ErrState: return kIOReturnNotReady;
    case ErrFull: return kIOReturnNoResources;
    case ErrUnknown: return kIOReturnNotFound;
    case ErrSelector: return kIOReturnUnsupported;
    default: return kIOReturnBadArgument;
  }
}

// Imported ranges require lossless geometry. Preserve legacy coercion otherwise.
uint32_t numberProp(OSDictionary *d, const char *k, bool *bad, uint32_t maxValue = 0xffffffffu) {
  OSObject *value = d->getObject(k);
  OSNumber *n = OSDynamicCast(OSNumber, value);
  if (bad && value && (!n || n->unsigned64BitValue() > maxValue)) *bad = true;
  return n ? n->unsigned32BitValue() : 0;
}

// One IOSurfacePlaneInfo entry. Missing keys read as 0 ("derive" in layout()).
Err parsePlane(OSDictionary *pd, PlaneParams *out, bool *bad) {
  if (!pd) return ErrArg;
  clearPlaneParams(*out);
  out->width = numberProp(pd, "IOSurfacePlaneWidth", bad);
  out->height = numberProp(pd, "IOSurfacePlaneHeight", bad);
  out->bytesPerRow = numberProp(pd, "IOSurfacePlaneBytesPerRow", bad);
  out->bytesPerElement = numberProp(pd, "IOSurfacePlaneBytesPerElement", bad);
  out->elementWidth = uint8_t(numberProp(pd, "IOSurfacePlaneElementWidth", bad, 0xff));
  out->elementHeight = uint8_t(numberProp(pd, "IOSurfacePlaneElementHeight", bad, 0xff));
  out->offset = numberProp(pd, "IOSurfacePlaneOffset", bad);
  out->size = numberProp(pd, "IOSurfacePlaneSize", bad);
  return Ok;
}

// Create properties arrive as OSSerializeBinary. Unknown keys are ignored.
Err parseCreate(const uint8_t *buf, uint32_t len, CreateParams *p, uint64_t *address) {
  OSObject *o = OSUnserializeBinary(reinterpret_cast<const char *>(buf), len, nullptr);
  OSDictionary *d = OSDynamicCast(OSDictionary, o);
  if (!d) {
    if (o) o->release();
    return ErrArg;
  }
  OSObject *value = d->getObject("IOSurfaceAddress");
  p->hasAddr = value != nullptr;
  bool malformed = false;
  bool *bad = p->hasAddr ? &malformed : nullptr;
  if (value) {
    OSNumber *n = OSDynamicCast(OSNumber, value);
    if (!n) {
      d->release();
      return ErrArg;
    }
    *address = n->unsigned64BitValue();
  }
  p->width = numberProp(d, "IOSurfaceWidth", bad);
  p->height = numberProp(d, "IOSurfaceHeight", bad);
  p->bytesPerElement = numberProp(d, "IOSurfaceBytesPerElement", bad);
  p->bytesPerRow = numberProp(d, "IOSurfaceBytesPerRow", bad);
  p->pixelFormat = numberProp(d, "IOSurfacePixelFormat", bad);
  p->allocSize = numberProp(d, "IOSurfaceAllocSize", bad);
  p->cacheMode = numberProp(d, "IOSurfaceCacheMode", bad);
  p->planeCount = 0;
  OSObject *planeObj = d->getObject("IOSurfacePlaneInfo");
  if (planeObj) {
    // Present-but-wrong-type is a malformed request, not "no planes".
    OSArray *pi = OSDynamicCast(OSArray, planeObj);
    if (!pi) {
      d->release();
      return ErrArg;
    }
    const unsigned count = pi->getCount();
    if (count > kMaxStoredPlanes) {
      d->release();
      return ErrBounds;
    }
    for (unsigned i = 0; i < count; ++i) {
      OSDictionary *pd = OSDynamicCast(OSDictionary, pi->getObject(i));
      if (parsePlane(pd, &p->planes[i], bad) != Ok) {
        d->release();
        return ErrArg;
      }
    }
    p->planeCount = count;
  }
  d->release();
  return malformed ? ErrArg : Ok;
}
}  // namespace

OSDefineMetaClassAndStructors(QcomIOSurfacePortToken, OSObject)
OSDefineMetaClassAndStructors(IOSurfaceRoot, IOService)
OSDefineMetaClassAndStructors(QcomIOSurfaceRoot, IOSurfaceRoot)
OSDefineMetaClassAndStructors(IOSurfaceRootUserClient, IOUserClient)
OSDefineMetaClassAndStructors(QcomIOSurfaceUserClient, IOSurfaceRootUserClient)

QcomIOSurfacePortToken *QcomIOSurfacePortToken::withSurfaceId(uint32_t id) {
  QcomIOSurfacePortToken *pt = OSTypeAlloc(QcomIOSurfacePortToken);
  if (!pt) return nullptr;
  if (!pt->init()) {
    pt->release();
    return nullptr;
  }
  pt->surfaceId_ = id;
  return pt;
}

// --- QcomDisplay resolver bridge (no #include of QcomDisplay headers) -------
// Mirrors displaycore::Src / SurfaceResolverFn byte-for-byte (DisplayCore.h:139,
// :242). native_display_set_surface_resolver is weak-imported so this file
// links with or without QcomDisplay; when absent the bridge is a no-op.
namespace {
struct DisplaySrcABI {
  const uint8_t *px;
  uint64_t bytes;
  uint32_t w, h, stride;
};
typedef bool (*DisplayResolverFnABI)(void *ctx, uint32_t surfaceId, DisplaySrcABI *out);
constexpr uint32_t kFourccBGRA = 0x42475241u;  // 'BGRA'
}  // namespace
extern "C" IOReturn native_display_set_surface_resolver(DisplayResolverFnABI fn, void *ctx)
    __attribute__((weak_import));

namespace {
// Called by NativeDisplay under its gate. Lock order is display gate ->
// IOSurface gate; IOSurface never calls into QcomDisplay while holding gate_.
bool resolveForDisplay(void *ctx, uint32_t id, DisplaySrcABI *out) {
  QcomIOSurfaceRoot *r = static_cast<QcomIOSurfaceRoot *>(ctx);
  if (!r || r != gRoot || !out || !r->gate()) return false;
  bool ok = false;
  bool logIt = false;
  uint32_t lw = 0, lh = 0, lbpr = 0, lfourcc = 0, lseed = 0, llocks = 0;
  uint64_t lphys = 0;
  IOLockLock(r->gate());
  const iosurfacecore::Surface *s = r->tableLocked().find(id);
  if (s && s->kva && s->pixelFormat == kFourccBGRA && s->bytesPerElement == 4) {
    out->px = s->kva;
    out->bytes = s->allocSize;
    out->w = s->width;
    out->h = s->height;
    out->stride = s->bytesPerRow;
    ok = true;
    // Budgeted diagnostics: once per id (id < 16), or again when the seed
    // changed since the last line for that id; never more than 24 lines total.
    // State is copied here; the IOLog runs after the gate is released.
    if (gResolveLog < kResolveLogBudget && id < kResolveIdSlots) {
      const bool first = !gResolveSeen[id];
      const bool seedMoved = gResolveSeedKnown[id] && gResolveSeed[id] != s->seed;
      if (first || seedMoved) {
        gResolveSeen[id] = true;
        gResolveSeedKnown[id] = true;
        gResolveSeed[id] = s->seed;
        ++gResolveLog;
        logIt = true;
        lw = s->width;
        lh = s->height;
        lbpr = s->bytesPerRow;
        lfourcc = s->pixelFormat;
        lseed = s->seed;
        llocks = s->locks;
        const IOBufferMemoryDescriptor *bmd = r->backingLocked(id);
        lphys = backingPhys(const_cast<IOBufferMemoryDescriptor *>(bmd));
      }
    }
  }
  IOLockUnlock(r->gate());
  if (logIt)
    IOLog("Y35A-IOSURF: resolve id=%u w=%u h=%u bpr=%u fourcc=0x%x seed=%u locks=%u phys=0x%llx\n",
          id, lw, lh, lbpr, lfourcc, lseed, llocks, static_cast<unsigned long long>(lphys));
  return ok;
}

void registerDisplayResolver(QcomIOSurfaceRoot *r) {
  if (&native_display_set_surface_resolver != nullptr)
    (void)native_display_set_surface_resolver(r ? resolveForDisplay : nullptr, r);
}
}  // namespace

// --- root -----------------------------------------------------------------
bool QcomIOSurfaceRoot::start(IOService *provider) {
  if (!IOService::start(provider)) {
    IOLog("Y35A-IOSURF: start failed reason=super\n");
    return false;
  }
  gate_ = IOLockAlloc();
  if (!gate_) {
    IOLog("Y35A-IOSURF: start failed reason=gate-alloc\n");
    return false;
  }
  table_.reset();
#if defined(KERNEL)
  uint32_t uv80 = 0;
  g420UV80 = PE_parse_boot_argn("y35a_420f_uv80", &uv80, sizeof(uv80)) && uv80 == 1;
  uint32_t wpFb = 0;
  gWpFallback = PE_parse_boot_argn("y35a_wp_bgra_fallback", &wpFb, sizeof(wpFb)) && wpFb == 1;
#endif
  setName("IOCoreSurfaceRoot");
  setProperty("IOUserClientClass", "IOSurfaceRootUserClient");
  setProperty("IOSurfaceRoot-Phase", 1u, 32);
  gRoot = this;
  registerService();
#ifdef QCOM_IOSURFACE_TMARK_ED
  native_iosurface_started = QCOM_IOSURFACE_TMARK_ED;
#else
  native_iosurface_started = 1;
#endif
  registerDisplayResolver(this);
  IOLog("Y35A-IOSURF: start ok name=IOCoreSurfaceRoot max=%u\n", uint32_t(kMaxSurfaces));
  return true;
}

void QcomIOSurfaceRoot::stop(IOService *provider) {
  registerDisplayResolver(nullptr);
  if (gRoot == this) gRoot = nullptr;
  IOService::stop(provider);
}

void QcomIOSurfaceRoot::free() {
  for (uint32_t i = 0; i < kMaxSurfaces; ++i) {
    if (backing_[i]) { backing_[i]->release(); backing_[i] = nullptr; }
    if (values_[i]) { values_[i]->release(); values_[i] = nullptr; }
    if (portTokens_[i]) { portTokens_[i]->invalidate(); portTokens_[i]->release(); portTokens_[i] = nullptr; }
  }
  if (!gRoot && gWpCache) {
    IOFree(gWpCache, kWpCacheBytes);
    gWpCache = nullptr;
    gWpCacheValid = false;
    gWpCacheSrcId = 0;
  }
  if (gate_) { IOLockFree(gate_); gate_ = nullptr; }
  IOService::free();
}

IOReturn QcomIOSurfaceRoot::newUserClient(task_t owningTask, void *securityID, UInt32 type,
                                          IOUserClient **handler) {
  (void)securityID;
  (void)type;
  if (!handler) return kIOReturnBadArgument;
  QcomIOSurfaceUserClient *uc = OSTypeAlloc(QcomIOSurfaceUserClient);
  if (!uc) return kIOReturnNoMemory;
  if (!uc->initWithTask(owningTask, securityID, type, nullptr)) {
    uc->release();
    return kIOReturnError;
  }
  uc->setTask(owningTask);
  if (!uc->attach(this)) { uc->release(); return kIOReturnError; }
  if (!uc->start(this)) { uc->detach(this); uc->release(); return kIOReturnError; }
  *handler = uc;
  // Log after unlock: simple current-task pid read (matches NativeDisplay).
  IOLog("Y35A-IOSURF: newUserClient type=%u pid=%d rc=0\n", uint32_t(type),
        owningTask ? proc_selfpid() : -1);
  return kIOReturnSuccess;
}

static IOBufferMemoryDescriptor *newBacking(uint64_t bytes) {
  IOBufferMemoryDescriptor *bmd = IOBufferMemoryDescriptor::inTaskWithOptions(
      kernel_task, kIODirectionInOut | kIOMemoryKernelUserShared, bytes, kPage);
  if (!bmd) return nullptr;
  void *base = bmd->getBytesNoCopy();
  if (!base || bmd->getLength() < bytes) {
    bmd->release();
    return nullptr;
  }
  bzero(base, size_t(bytes));
  return bmd;
}

IOReturn QcomIOSurfaceRoot::createLocked(const CreateParams &p, uint32_t *id,
                                        IOBufferMemoryDescriptor *snapshot) {
  if (p.hasAddr != (snapshot != nullptr)) return kIOReturnBadArgument;
  uint32_t nid = 0;
  Err e = table_.create(p, &nid);
  if (e != Ok) return toIOReturn(e);
  const int slot = table_.slotOf(nid);
  Surface *s = table_.find(nid);
  IOBufferMemoryDescriptor *bmd = snapshot ? snapshot : newBacking(s->mapBytes);
  if (!bmd) {
    table_.release(nid, nullptr);
    return kIOReturnNoMemory;
  }
  if (snapshot) snapshot->retain();  // the caller releases its own reference
  uint8_t *base = static_cast<uint8_t *>(bmd->getBytesNoCopy());
  const bool filledUV = init420UV(*s, base, g420UV80, p.hasAddr);
  e = table_.attachBacking(nid, base, bmd->getLength());
  if (e != Ok) {
    bmd->release();
    table_.release(nid, nullptr);
    return toIOReturn(e);
  }
  if (g420Tracked < k420SurfaceBudget && s->width >= 256 && s->height >= 256 &&
      (s->pixelFormat == kFourcc420f || s->pixelFormat == kFourcc420v)) {
    ++g420Tracked;
    s->trace420 = {p.planeCount, p.hasAddr, filledUV, true, true};
  }
  backing_[slot] = bmd;
  if (portTokens_[slot]) {
    portTokens_[slot]->invalidate();
    portTokens_[slot]->release();
    portTokens_[slot] = nullptr;
  }
  *id = nid;
  ++native_iosurface_creates;
  {
    const int cpid = proc_selfpid();

    if (cpid == kSbPid) {
      ++native_iosurface_creates_sb;
    } else if (cpid == kBBPid) {
      ++native_iosurface_creates_bb;
    } else {
      ++native_iosurface_creates_other;
    }
  }
  // Gate held: copy the facts now, the caller logs after unlocking. bmd is
  // non-null here (checked above); phys stays 0 if the segment is unavailable.
  if (createLogDue() || sbCreateLogDue(nid) || bbCreateLogDue()) {
    gCreateSnap.valid = true;
    gCreateSnap.id = nid;
    gCreateSnap.w = s->width;
    gCreateSnap.h = s->height;
    gCreateSnap.bpr = s->bytesPerRow;
    gCreateSnap.bytes = s->allocSize;
    gCreateSnap.fourcc = s->pixelFormat;
    gCreateSnap.planes = s->planeCount;
    gCreateSnap.phys = backingPhys(bmd);
  }
  return kIOReturnSuccess;
}

IOReturn QcomIOSurfaceRoot::releaseLocked(uint32_t id) {
  const int slot = table_.slotOf(id);
  bool freed = false;
  const Err e = table_.release(id, &freed);
  if (e != Ok) return toIOReturn(e);
  if (freed && slot >= 0) {
    if (backing_[slot]) { backing_[slot]->release(); backing_[slot] = nullptr; }
    if (values_[slot]) { values_[slot]->release(); values_[slot] = nullptr; }
    if (portTokens_[slot]) {
      portTokens_[slot]->invalidate();
      portTokens_[slot]->release();
      portTokens_[slot] = nullptr;
    }
  }
  return kIOReturnSuccess;
}

QcomIOSurfacePortToken *QcomIOSurfaceRoot::portTokenLocked(uint32_t id) {
  const int slot = table_.slotOf(id);
  if (slot < 0) return nullptr;
  if (!portTokens_[slot]) portTokens_[slot] = QcomIOSurfacePortToken::withSurfaceId(id);
  if (!portTokens_[slot]) return nullptr;
  portTokens_[slot]->retain();
  return portTokens_[slot];
}

IOBufferMemoryDescriptor *QcomIOSurfaceRoot::backingLocked(uint32_t id) {
  const int slot = table_.slotOf(id);
  return slot < 0 ? nullptr : backing_[slot];
}

uint32_t QcomIOSurfaceRoot::serializedValuesLenLocked(int slot) {
  if (slot < 0 || !values_[slot] || values_[slot]->getCount() == 0)
    return uint32_t(sizeof(kEmptyDictBinary));
  OSSerialize *s = OSSerialize::binaryWithCapacity(4096);
  if (!s) return uint32_t(sizeof(kEmptyDictBinary));
  uint32_t len = uint32_t(sizeof(kEmptyDictBinary));
  if (values_[slot]->serialize(s) && s->getLength() > 0) len = s->getLength();
  s->release();
  return len;
}

IOReturn QcomIOSurfaceRoot::setValuesLocked(uint32_t id, const uint8_t *buf, uint32_t len,
                                            uint32_t *seedOut) {
  const int slot = table_.slotOf(id);
  if (slot < 0) return kIOReturnNotFound;
  if (seedOut) *seedOut = 0;
  OSObject *o = OSUnserializeBinary(reinterpret_cast<const char *>(buf), len, nullptr);
  if (!o) return kIOReturnBadArgument;
  // 16G102 _IOSurfaceClientSetValue sends an OSArray: [value, key] (set one key) or
  // [dict] (merge). Anything else in an array is ignored cleanly.
  IOReturn r = kIOReturnSuccess;
  OSArray *arr = OSDynamicCast(OSArray, o);
  if (arr) {
    const unsigned count = arr->getCount();
    if (count == 2) {
      OSObject *val = arr->getObject(0);
      OSString *key = OSDynamicCast(OSString, arr->getObject(1));
      if (key && val) {
        if (!values_[slot]) values_[slot] = OSDictionary::withCapacity(4);
        if (!values_[slot] || !values_[slot]->setObject(key, val)) r = kIOReturnNoMemory;
      }
    } else if (count == 1) {
      OSDictionary *md = OSDynamicCast(OSDictionary, arr->getObject(0));
      if (md) {
        if (!values_[slot]) values_[slot] = OSDictionary::withCapacity(4);
        if (!values_[slot] || !values_[slot]->merge(md)) r = kIOReturnNoMemory;
      }
    }
    arr->release();
  } else {
    OSDictionary *d = OSDynamicCast(OSDictionary, o);
    if (!d) {
      o->release();
      return kIOReturnBadArgument;
    }
    if (!values_[slot]) {
      values_[slot] = d;
    } else {
      if (!values_[slot]->merge(d)) r = kIOReturnNoMemory;
      d->release();
    }
  }
  if (r == kIOReturnSuccess)
    table_.updateValuesMeta(id, serializedValuesLenLocked(slot), seedOut);
  return r;
}

IOReturn QcomIOSurfaceRoot::copyValuesLocked(uint32_t id, uint8_t *out, uint64_t cap,
                                             uint32_t *outLen) {
  const int slot = table_.slotOf(id);
  if (slot < 0) return kIOReturnNotFound;
  *outLen = 0;
  if (!out || cap < kValueHdrBytes) return kIOReturnNoSpace;
  uint32_t vseed = 0;
  table_.getValuesSeed(id, &vseed);
  if (!values_[slot] || values_[slot]->getCount() == 0) {
    if (cap < kValueHdrBytes + sizeof(kEmptyDictBinary)) return kIOReturnNoSpace;
    put32(out, 0);
    put32(out + 4, vseed);
    copyBytes(out + kValueHdrBytes, kEmptyDictBinary, sizeof(kEmptyDictBinary));
    *outLen = uint32_t(kValueHdrBytes + sizeof(kEmptyDictBinary));
    return kIOReturnSuccess;
  }
  OSSerialize *s = OSSerialize::binaryWithCapacity(4096);
  if (!s) return kIOReturnNoMemory;
  IOReturn r = kIOReturnNoSpace;
  if (!values_[slot]->serialize(s)) {
    r = kIOReturnNoMemory;
  } else {
    const uint32_t bodyLen = s->getLength();
    if (uint64_t(kValueHdrBytes) + bodyLen <= cap) {
      put32(out, 0);
      put32(out + 4, vseed);
      copyBytes(out + kValueHdrBytes, reinterpret_cast<const uint8_t *>(s->text()), bodyLen);
      *outLen = kValueHdrBytes + bodyLen;
      r = kIOReturnSuccess;
    }
  }
  s->release();
  return r;
}

IOReturn QcomIOSurfaceRoot::removeValueLocked(uint32_t id, const uint8_t *key, uint32_t len,
                                              uint32_t *seedOut) {
  const int slot = table_.slotOf(id);
  if (slot < 0) return kIOReturnNotFound;
  if (seedOut) *seedOut = 0;
  uint32_t trimmed = len;
  while (trimmed > 0 && key && key[trimmed - 1] == '\0') --trimmed;
  if (trimmed == 0) {
    if (values_[slot]) values_[slot]->flushCollection();
    table_.updateValuesMeta(id, serializedValuesLenLocked(slot), seedOut);
    return kIOReturnSuccess;
  }
  if (trimmed > 255) return kIOReturnBadArgument;
  char k[256];
  copyBytes(reinterpret_cast<uint8_t *>(k), key, trimmed);
  k[trimmed] = '\0';
  if (values_[slot]) values_[slot]->removeObject(k);
  table_.updateValuesMeta(id, serializedValuesLenLocked(slot), seedOut);
  return kIOReturnSuccess;
}

// --- QcomDisplay hook ------------------------------------------------------
static char last420[144] = "none";
static bool saw420Import = false;
extern "C" void native_iosurface_copy420(void *ctx, char (&line)[144]) {
  auto *root = static_cast<QcomIOSurfaceRoot *>(ctx);
  if (!root || root != gRoot) return;
  IOLockLock(root->gate());
  __builtin_memcpy(line, last420, sizeof(line));
  IOLockUnlock(root->gate());
}
extern "C" void native_iosurface_copy_bgra(void *ctx, char (&line)[144]) {
  auto *root = static_cast<QcomIOSurfaceRoot *>(ctx);
  if (!root || root != gRoot) return;
  IOLockLock(root->gate());
  __builtin_memcpy(line, lastBgraBig, sizeof(line));
  IOLockUnlock(root->gate());
}
extern "C" uint32_t qcom_iosurface_describe(uint32_t id, struct qcom_iosurface_desc *out) {
  QcomIOSurfaceRoot *r = gRoot;
  if (!r || !out) return ErrState;
  IOLockLock(r->gate());
  const Surface *s = r->tableLocked().find(id);
  uint32_t e = ErrUnknown;
  if (s) {
    out->id = s->id; out->width = s->width; out->height = s->height;
    out->bytesPerElement = s->bytesPerElement; out->bytesPerRow = s->bytesPerRow;
    out->pixelFormat = s->pixelFormat; out->allocSize = s->allocSize; out->seed = s->seed;
    e = Ok;
  }
  IOLockUnlock(r->gate());
  return e;
}

extern "C" uint32_t qcom_iosurface_copy_rect(uint32_t id, uint32_t x, uint32_t y, uint32_t w,
                                             uint32_t h, void *dst, uint64_t dstStride,
                                             uint64_t dstCap) {
  QcomIOSurfaceRoot *r = gRoot;
  if (!r) return ErrState;
  IOLockLock(r->gate());
  const uint32_t e = r->tableLocked().copyRect(id, x, y, w, h, static_cast<uint8_t *>(dst),
                                               dstStride, dstCap);
  IOLockUnlock(r->gate());
  return e;
}

extern "C" uint32_t qcom_iosurface_create_kernel(uint32_t w, uint32_t h, uint32_t fourcc,
                                                 uint32_t *outId) {
  QcomIOSurfaceRoot *r = gRoot;
  if (!outId) return ErrArg;
  *outId = 0;
  if (!r || !r->gate()) return ErrState;
  CreateParams p = {};
  p.width = w;
  p.height = h;
  p.bytesPerElement = 4;
  p.pixelFormat = fourcc;
  uint32_t id = 0, e = Ok;
  CreateSnap snap = {};
  IOLockLock(r->gate());
  const IOReturn rc = r->createLocked(p, &id);
  if (rc != kIOReturnSuccess) {
    e = ErrFull;
  } else {
    e = r->tableLocked().markKernelOwned(id);
    if (e != Ok) { r->releaseLocked(id); id = 0; }
  }
  const bool haveSnap = takeCreateSnap(&snap);
  const uint32_t n = gIosLog++;
  IOLockUnlock(r->gate());
  if (e == Ok) *outId = id;
  if (haveSnap) logCreateSnap(snap, proc_selfpid());
  if (n < kCreateLogBudget)
    IOLog("Y35A-IOSURF: create_kernel w=%u h=%u fourcc=0x%x id=%u rc=0x%x e=%u\n", w, h, fourcc,
          id, uint32_t(rc), e);
  return e;
}

// --- user client -------------------------------------------------------------
bool QcomIOSurfaceUserClient::start(IOService *provider) {
  if (!IOUserClient::start(provider)) return false;
  owner_ = OSDynamicCast(QcomIOSurfaceRoot, provider);
  return owner_ != nullptr && task_ != nullptr;
}

int QcomIOSurfaceUserClient::refIndex(uint32_t id) const {
  for (uint32_t i = 0; i < kMaxSurfaces; ++i)
    if (refs_[i].count && refs_[i].id == id) return int(i);
  return -1;
}

// Track a client reference and make sure the surface is mapped in task_.
IOReturn QcomIOSurfaceUserClient::adopt(uint32_t id, bool alreadyRetained) {
  int i = refIndex(id);
  if (i < 0) {
    for (uint32_t j = 0; j < kMaxSurfaces && i < 0; ++j)
      if (!refs_[j].count) i = int(j);
    if (i < 0) {
      if (alreadyRetained) owner_->releaseLocked(id);
      return kIOReturnNoResources;
    }
    IOBufferMemoryDescriptor *bmd = owner_->backingLocked(id);
    IOMemoryMap *map = bmd ? bmd->createMappingInTask(task_, 0, kIOMapAnywhere) : nullptr;
    if (!map) {
      if (alreadyRetained) owner_->releaseLocked(id);
      return kIOReturnNoMemory;
    }
    if (!alreadyRetained) {
      const IOReturn r = toIOReturn(owner_->tableLocked().retain(id));
      if (r != kIOReturnSuccess) { map->release(); return r; }
    }
    refs_[i].id = id;
    refs_[i].count = 1;
    refs_[i].map = map;
    refs_[i].base = map->getAddress();
    return kIOReturnSuccess;
  }
  if (refs_[i].count == 0xffffu) {
    if (alreadyRetained) owner_->releaseLocked(id);
    return kIOReturnNoResources;
  }
  if (!alreadyRetained) {
    const IOReturn r = toIOReturn(owner_->tableLocked().retain(id));
    if (r != kIOReturnSuccess) return r;
  }
  ++refs_[i].count;
  return kIOReturnSuccess;
}

IOReturn QcomIOSurfaceUserClient::drop(uint32_t id) {
  const int i = refIndex(id);
  if (i < 0) return kIOReturnNotFound;
  if (--refs_[i].count == 0) {
    if (refs_[i].map) refs_[i].map->release();
    refs_[i].map = nullptr;
    refs_[i].base = 0;
  }
  return owner_->releaseLocked(id);
}

void QcomIOSurfaceUserClient::dropAllLocked() {
  for (uint32_t i = 0; i < kMaxSurfaces; ++i)
    while (refs_[i].count) drop(refs_[i].id);
}

IOReturn QcomIOSurfaceUserClient::reply(uint32_t id, uint8_t *out, uint64_t outCap,
                                        uint32_t *outLen) {
  const int i = refIndex(id);
  if (i < 0) return kIOReturnNotFound;
  const Err e = owner_->tableLocked().marshal(id, refs_[i].base, out, outCap);
  if (e != Ok) return toIOReturn(e);
  *outLen = kLockResultBytes;
  return kIOReturnSuccess;
}

// Enter and return with the gate held. No table entry exists across a user fault.
IOReturn QcomIOSurfaceUserClient::importLocked(const CreateParams &p, uint64_t address, uint32_t *id) {
  if (!task_ || task_ == kernel_task || task_ != current_task()) return kIOReturnBadArgument;
  Surface plan = {};
  const Err e = planATX(p, address, MACH_VM_MAX_ADDRESS, plan);
  if (e != Ok) return toIOReturn(e);
  if (!owner_->tableLocked().reserveImport(plan.mapBytes)) return kIOReturnNoResources;
  IOLockUnlock(owner_->gate());
  IOBufferMemoryDescriptor *bmd = newBacking(plan.mapBytes);
  IOReturn result = kIOReturnNoMemory;
  if (bmd && bmd->getLength() == plan.mapBytes) {
    uint8_t *base = static_cast<uint8_t *>(bmd->getBytesNoCopy());
    const Err copied = snapshotATX(plan, address, base, bmd->getLength(),
        [](uint64_t src, uint8_t *dst, size_t len) { return copyin(user_addr_t(src), dst, len) == 0; });
    result = copied == ErrState ? kIOReturnVMError : toIOReturn(copied);
  }
  IOLockLock(owner_->gate());
  owner_->tableLocked().cancelImport(plan.mapBytes);
  uint32_t wpFilledFrom = 0;
  if (result == kIOReturnSuccess && gWpFallback && gWpCache && gWpCacheValid && bmd &&
      bmd->getLength() == plan.mapBytes) {
    uint8_t *base = static_cast<uint8_t *>(bmd->getBytesNoCopy());
    if (isAllWhite420f(plan, base) &&
        fill420fFromBgraBilinear(gWpCache, kWpCacheDim, kWpCacheDim, kWpCacheDim * 4u,
                                 plan, base)) {
      wpFilledFrom = gWpCacheSrcId;
    }
  }
  if (result == kIOReturnSuccess)
    result = closed_ ? kIOReturnNotOpen : owner_->createLocked(p, id, bmd);
  if (bmd) bmd->release();
  if (wpFilledFrom && result == kIOReturnSuccess)
    IOLog("Y35A-IOSURF: wpFallback src=%u dst=%u\n", wpFilledFrom, id ? *id : 0u);
  return result;
}

IOReturn QcomIOSurfaceUserClient::dispatchLocked(uint32_t sel, IOExternalMethodArguments *a,
                                                 const uint8_t *in, uint32_t inLen, uint8_t *out,
                                                 uint64_t outCap, uint32_t *outLen,
                                                 uint32_t machResolvedId,
                                                 QcomIOSurfacePortToken **outCreateToken) {
  *outLen = 0;
  if (outCreateToken) *outCreateToken = nullptr;
  switch (sel) {
    case kSelHandshake: {
      const Err e = handshake(out, outCap);
      if (e == Ok) *outLen = kHandshakeBytes;
      return toIOReturn(e);
    }
    case kSelCreate: {
      CreateParams p = {};
      if (closed_) return kIOReturnNotOpen;
      uint64_t address = 0;
      const Err e = parseCreate(in, inLen, &p, &address);
      uint32_t id = 0;
      IOReturn r = e != Ok ? toIOReturn(e) :
          p.hasAddr ? importLocked(p, address, &id) : owner_->createLocked(p, &id);
      const Surface *created = p.pixelFormat == kFourcc420f && r == kIOReturnSuccess ? owner_->tableLocked().find(id) : nullptr;
      if ((p.hasAddr && p.pixelFormat == kFourcc420f) || (!saw420Import && created && created->trace420.readPending)) {
        saw420Import = p.hasAddr;
        const auto *planes = created ? created->planes : p.planes;
        const Bands420 bd = created ? sample420Bands(*created) : Bands420{};
        snprintf(last420, sizeof(last420),
                 "%s rc=%x a=%u al=%u u=%u p0=%u p1=%u y=%02x,%02x,%02x,%02x,%02x uv=%04x,%04x,%04x,%04x,%04x",
                 created ? "ok" : "err", unsigned(r), unsigned(p.hasAddr),
                 unsigned(address && !(address & (kPage - 1))),
                 unsigned(created && created->trace420.uv80), planes[0].offset, planes[1].offset,
                 bd.y[0], bd.y[1], bd.y[2], bd.y[3], bd.y[4],
                 bd.uv[0], bd.uv[1], bd.uv[2], bd.uv[3], bd.uv[4]);
      }
      if (r != kIOReturnSuccess) return r;
      r = adopt(id, true);
      if (r != kIOReturnSuccess) return r;
      r = reply(id, out, outCap, outLen);
      if (r != kIOReturnSuccess) drop(id);
      return r;
    }
    case kSelRelease:
      return drop(uint32_t(a->scalarInput[0]));
    case kSelLookup:
    case kSelLookupFromMachPort: {
      uint32_t id = uint32_t(a->scalarInput[0]);
      if (sel == kSelLookupFromMachPort) {
        if (machResolvedId != 0) {
          id = machResolvedId;
        } else {
          // Normal client ports must hold a real Mach port token (or legacy
          // test token). Kernel-owned surfaces (qcom_iosurface_create_kernel)
          // never issue one, so backboardd's IOSurfaceLookupFromMachPort(
          // GetLayerDefaultSurface()) hands the raw id: accept it only when a
          // live kernel-owned surface has that id.
          const uint32_t tok = id;
          Err e = owner_->tableLocked().idFromPort(tok, &id);
          if (e != Ok) {
            if (!owner_->tableLocked().isKernelOwned(tok)) return toIOReturn(e);
            id = tok;
          }
        }
      }
      IOReturn r = adopt(id, false);
      if (r != kIOReturnSuccess) return r;
      r = reply(id, out, outCap, outLen);
      if (r != kIOReturnSuccess) drop(id);
      return r;
    }
    case kSelLock:
    case kSelUnlock: {
      const uint32_t id = get32(in), opts = get32(in + 4);
      if (refIndex(id) < 0) return kIOReturnNotFound;
      if (sel == kSelLock) {
        const Err e = owner_->tableLocked().lock(id, opts);
        if (e != Ok) return toIOReturn(e);
        const IOReturn r = reply(id, out, outCap, outLen);
        if (r != kIOReturnSuccess) {
          owner_->tableLocked().unlock(id, kLockReadOnly, nullptr);
          return r;
        }
        if ((opts & kLockReadOnly) && proc_selfpid() == kBBPid)
          capture420(owner_->tableLocked().find(id), true);
        if (opts & kLockReadOnly)
          captureBgraBig(owner_->tableLocked().find(id), opts, true);
        if (lockLogDue(id)) {
          const Surface *ls = owner_->tableLocked().find(id);
          const bool bb = gBBLockLine;
          gLockSnap.valid = ls != nullptr;
          gLockSnap.isUnlock = false;
          gLockSnap.id = id;
          gLockSnap.opts = opts;
          gLockSnap.seed = ls ? ls->seed : 0;
          gLockSnap.locks = ls ? ls->locks : 0;
          gLockSnap.bb = bb;
          gLockSnap.total = bb ? bbLockTotal(id) : 0;
          gLockSnap.prot = bb ? bbSurfaceProt(ls) : 0;
          gLockSnap.tid = bb ? bbThreadTid() : 0;
        }
        return r;
      }
      uint32_t seed = 0;
      const Err e = owner_->tableLocked().unlock(id, opts, &seed);
      if (e != Ok) return toIOReturn(e);
      put32(out, seed);
      *outLen = kSeedBytes;
      if (!(opts & kLockReadOnly) && proc_selfpid() == kSbPid)
        capture420(owner_->tableLocked().find(id), false);
      if (!(opts & kLockReadOnly)) {
        const Surface *ws = owner_->tableLocked().find(id);
        captureBgraBig(ws, opts, false);
        captureWpCacheLocked(ws);
      }
      if (lockLogDue(id)) {
        const Surface *us = owner_->tableLocked().find(id);
        const bool bb = gBBLockLine;
        gLockSnap.valid = us != nullptr;
        gLockSnap.isUnlock = true;
        gLockSnap.id = id;
        gLockSnap.opts = opts;
        gLockSnap.seed = seed;
        gLockSnap.locks = us ? us->locks : 0;
        gLockSnap.bb = bb;
        gLockSnap.total = bb ? bbLockTotal(id) : 0;
        gLockSnap.prot = bb ? bbSurfaceProt(us) : 0;
        gLockSnap.tid = bb ? bbThreadTid() : 0;
      }
      // M7 v40: the page render unlock (opt 0) of backboardd on the page
      // surfaces; sampled under the gate, printed after the unlock below.
      if (proc_selfpid() == kBBPid && (id == 1 || id == 2 || id == 3) && opts == 0 &&
          gBBPxProbeLog < kBBPxProbeBudget)
        fillPxSnap(id, seed, owner_->tableLocked().find(id));
      // M7 v41: the SpringBoard surfaces past kSbMinId, counted byte by byte
      // at the opt 0 unlock; scanned under the gate, printed after the unlock.
      if (proc_selfpid() == kSbPid && id >= kSbMinId && opts == 0 &&
          gSbPxProbeLog < kSbPxProbeBudget)
        fillSbPxSnap(id, owner_->tableLocked().find(id));
      return kIOReturnSuccess;
    }
    case kSelIncrementUseCount:
    case kSelDecrementUseCount: {
      const uint32_t id = uint32_t(a->scalarInput[0]);
      if (refIndex(id) < 0) return kIOReturnNotFound;
      return toIOReturn(sel == kSelIncrementUseCount ? owner_->tableLocked().incUse(id)
                                                     : owner_->tableLocked().decUse(id));
    }
    case kSelSetYCbCrMatrix: {
      const uint32_t id = uint32_t(a->scalarInput[0]);
      if (refIndex(id) < 0) return kIOReturnNotFound;
      return toIOReturn(owner_->tableLocked().setYCbCrMatrix(id, uint32_t(a->scalarInput[1])));
    }
    case kSelIsTiled: {
      const uint32_t id = uint32_t(a->scalarInput[0]);
      if (refIndex(id) < 0) return kIOReturnNotFound;
      a->scalarOutput[0] = 0;  // linear surface
      return kIOReturnSuccess;
    }
    case kSelSetBulkAttachments: {
      const uint32_t id = bulkAttachId(in, inLen);
      if (refIndex(id) < 0) return kIOReturnNotFound;
      const bool bbBulk = bbBulkLogDue();
      const IOReturn r = toIOReturn(owner_->tableLocked().setBulkAttachments(in, inLen));
      if (bbBulk) fillBulkSnap(in, inLen, id, owner_->tableLocked().find(id));
      return r;
    }
    case kSelCreateMachPort: {
      const uint32_t id = uint32_t(a->scalarInput[0]);
      if (refIndex(id) < 0) return kIOReturnNotFound;
      uint32_t tok = 0;
      const Err e = owner_->tableLocked().createPort(id, &tok);
      if (e != Ok) return toIOReturn(e);
      QcomIOSurfacePortToken *pt = owner_->portTokenLocked(id);
      if (!pt) return kIOReturnNoMemory;
      if (outCreateToken) {
        *outCreateToken = pt;
      } else {
        pt->release();
      }
      return kIOReturnSuccess;
    }
    case kSelSetValue:
    case kSelCopyAllValues:
    case kSelRemoveValue: {
      const uint32_t id = get32(in);
      if (refIndex(id) < 0) return kIOReturnNotFound;
      const uint8_t *pay = in + kValueHdrBytes;
      const uint32_t payLen = inLen - kValueHdrBytes;
      if (sel == kSelCopyAllValues) return owner_->copyValuesLocked(id, out, outCap, outLen);
      uint32_t vseed = 0;
      const IOReturn r = sel == kSelSetValue ? owner_->setValuesLocked(id, pay, payLen, &vseed)
                                             : owner_->removeValueLocked(id, pay, payLen, &vseed);
      if (r == kIOReturnSuccess && out && outCap >= kSeedBytes) {
        put32(out, vseed);
        *outLen = kSeedBytes;
      }
      return r;
    }
    default:
      return kIOReturnUnsupported;
  }
}

IOReturn QcomIOSurfaceUserClient::externalMethod(uint32_t selector, IOExternalMethodArguments *a,
                                                 IOExternalMethodDispatch *dispatch,
                                                 OSObject *target, void *reference) {
  (void)dispatch;
  (void)target;
  (void)reference;
  native_iosurface_last_selector = selector;
  if (!a || !owner_) return kIOReturnBadArgument;
  if ((a->structureInputDescriptor && a->structureInputSize) ||
      (a->structureOutputDescriptor && a->structureOutputSize)) {
    ++native_iosurface_rejects;
    if (rejLogDue() || bbRejectLogDue())
      IOLog("Y35A-IOSURF: reject sel=0x%x reason=descriptor-conflict pid=%d\n", selector,
            proc_selfpid());
    return kIOReturnBadArgument;
  }
  if ((a->structureInputDescriptor && selector != kSelCreate && selector != kSelSetValue) ||
      (a->structureOutputDescriptor && selector != kSelCopyAllValues)) {
    ++native_iosurface_rejects;
    if (rejLogDue() || bbRejectLogDue())
      IOLog("Y35A-IOSURF: reject sel=0x%x reason=descriptor pid=%d\n", selector, proc_selfpid());
    return kIOReturnBadArgument;
  }
  const uint64_t inLen64 =
      a->structureInputDescriptor ? a->structureInputDescriptor->getLength() : a->structureInputSize;
  uint64_t outCap =
      a->structureOutputDescriptor ? a->structureOutputDescriptorSize : a->structureOutputSize;
  if (a->structureOutputDescriptor) {
    const uint64_t descLen = a->structureOutputDescriptor->getLength();
    if (outCap > descLen) outCap = descLen;
  }
  const Err shape =
      checkShape(selector, a->scalarInputCount, inLen64, outCap, a->scalarOutputCount);
  if (shape != Ok) {
    ++native_iosurface_rejects;
    if (rejLogDue() || bbRejectLogDue())
      IOLog("Y35A-IOSURF: reject sel=0x%x reason=%s e=%u pid=%d\n", selector,
            shape == ErrSelector ? "selector" : "shape", shape, proc_selfpid());
    return toIOReturn(shape);
  }
  if ((!a->structureInputDescriptor && a->structureInputSize && !a->structureInput) ||
      (!a->structureOutputDescriptor && a->structureOutputSize && !a->structureOutput)) {
    ++native_iosurface_rejects;
    if (bbRejectLogDue())
      IOLog("Y35A-IOSURF: reject sel=0x%x reason=null-buffer e=%u pid=%d\n", selector,
            uint32_t(ErrArg), proc_selfpid());
    return kIOReturnBadArgument;
  }
  const uint32_t inLen = uint32_t(inLen64);
  const uint8_t *inPtr = static_cast<const uint8_t *>(a->structureInput);
  uint8_t *inScratch = nullptr;
  if (a->structureInputDescriptor && inLen > 0) {
    inScratch = static_cast<uint8_t *>(IOMalloc(inLen));
    if (!inScratch) return kIOReturnNoMemory;
    const IOReturn pr = a->structureInputDescriptor->prepare(kIODirectionOut);
    if (pr != kIOReturnSuccess) {
      IOFree(inScratch, inLen);
      return pr;
    }
    const IOByteCount rb = a->structureInputDescriptor->readBytes(0, inScratch, inLen);
    (void)a->structureInputDescriptor->complete(kIODirectionOut);
    if (rb != inLen) {
      IOFree(inScratch, inLen);
      return kIOReturnVMError;
    }
    inPtr = inScratch;
  }
  uint8_t *outPtr = static_cast<uint8_t *>(a->structureOutput);
  uint8_t *outScratch = nullptr;
  uint32_t allocOutCap = 0;
  uint64_t dispatchOutCap = outCap;
  if (a->structureOutputDescriptor) {
    allocOutCap = outCap < kMaxCopyValuesOutBytes ? uint32_t(outCap) : kMaxCopyValuesOutBytes;
    if (allocOutCap == 0) {
      if (inScratch) IOFree(inScratch, inLen);
      return kIOReturnBadArgument;
    }
    outScratch = static_cast<uint8_t *>(IOMalloc(allocOutCap));
    if (!outScratch) {
      if (inScratch) IOFree(inScratch, inLen);
      return kIOReturnNoMemory;
    }
    outPtr = outScratch;
    dispatchOutCap = allocOutCap;
  }
  uint32_t outLen = 0;
  const uint32_t in0 = a->scalarInputCount ? uint32_t(a->scalarInput[0]) : 0;
  uint32_t machResolvedId = 0;
  mach_port_name_t lookupName = MACH_PORT_NULL;
  if (selector == kSelLookupFromMachPort && a->scalarInputCount >= 1) {
    OSObject *obj = nullptr;
    lookupName = static_cast<mach_port_name_t>(a->scalarInput[0]);
    task_t targetTask = task_ ? task_ : current_task();
    if (IOUserClient::copyObjectForPortNameInTask(targetTask, lookupName, &obj) ==
            kIOReturnSuccess &&
        obj) {
      if (QcomIOSurfacePortToken *pt = OSDynamicCast(QcomIOSurfacePortToken, obj))
        machResolvedId = pt->surfaceId();
      obj->release();
    }
  }
  QcomIOSurfacePortToken *createToken = nullptr;
  IOLockLock(owner_->gate());
  IOReturn r =
      dispatchLocked(selector, a, inPtr, inLen, outPtr, dispatchOutCap, &outLen,
                     machResolvedId, &createToken);
  const bool track = selector == kSelCreate || selector == kSelLookup ||
                     selector == kSelLookupFromMachPort;
  const uint32_t n = track ? gIosLog++ : 0xffffffffu;
  CreateSnap csnap = {};
  LockSnap lsnap = {};
  BulkSnap bsnap = {};
  PxSnap psnap = {};
  SbPxSnap ssnp = {};
  const bool haveCreate = takeCreateSnap(&csnap);
  const bool haveLock = takeLockSnap(&lsnap);
  const bool haveBulk = takeBulkSnap(&bsnap);
  const bool havePx = takePxSnap(&psnap);
  const bool haveSbPx = takeSbPxSnap(&ssnp);
  const Snap420 snap420 = g420Snap;
  g420Snap.valid = false;
  const BgraBigSnap bgraSnap = gBgraBigSnap;
  gBgraBigSnap.valid = false;
  IOLockUnlock(owner_->gate());
  mach_port_name_t createdPort = MACH_PORT_NULL;
  if (createToken) {
    if (r == kIOReturnSuccess) {
      task_t targetTask = task_ ? task_ : current_task();
      const IOReturn pr =
          IOUserClient::copyPortNameForObjectInTask(targetTask, createToken, &createdPort);
      if (pr != kIOReturnSuccess || createdPort == MACH_PORT_NULL ||
          createdPort == MACH_PORT_DEAD) {
        r = kIOReturnNoResources;
      } else {
        a->scalarOutput[0] = uint64_t(createdPort);
      }
    }
    createToken->release();
    createToken = nullptr;
  }
  if (inScratch) {
    IOFree(inScratch, inLen);
    inScratch = nullptr;
  }
  if (a->structureOutputDescriptor) {
    if (r == kIOReturnSuccess && outLen > 0) {
      const IOReturn pw = a->structureOutputDescriptor->prepare(kIODirectionIn);
      if (pw != kIOReturnSuccess) {
        r = pw;
        outLen = 0;
      } else {
        const IOByteCount wb = a->structureOutputDescriptor->writeBytes(0, outScratch, outLen);
        (void)a->structureOutputDescriptor->complete(kIODirectionIn);
        if (wb != outLen) {
          r = kIOReturnVMError;
          outLen = 0;
        }
      }
    }
    IOFree(outScratch, allocOutCap);
    outScratch = nullptr;
    a->structureOutputDescriptorSize = r == kIOReturnSuccess ? outLen : 0;
    a->structureOutputSize = 0;
  } else {
    a->structureOutputSize = r == kIOReturnSuccess ? outLen : 0;
  }
  const bool rejDue = r != kIOReturnSuccess && (rejLogDue() || bbRejectLogDue());
  // Log after unlock: simple current-task pid read (matches NativeDisplay).
  const int pid = proc_selfpid();
  if (haveCreate) logCreateSnap(csnap, pid);
  if (haveLock) logLockSnap(lsnap, pid);
  if (haveBulk) logBulkSnap(bsnap, pid);
  if (havePx) logPxSnap(psnap);
  if (haveSbPx) logSbPxSnap(ssnp);
  if (snap420.valid) log420Snap(snap420, pid);
  if (bgraSnap.valid) logBgraBigSnap(bgraSnap, pid);
  // M7 v41: user backtrace of the first kBBLck0BtBudget lock (opts 0) and
  // kBBLck1BtBudget lock (opts 1) calls of backboardd on page surfaces 1..3.
  // Printed after the unlock; the XNU walk copies from user memory. Only a
  // successful lock takes a slot; the selector itself is not traced.
  if (r == kIOReturnSuccess && selector == kSelLock && proc_selfpid() == kBBPid &&
      inLen >= 8) {
    const uint8_t *bin = static_cast<const uint8_t *>(a->structureInput);
    const uint32_t bid = get32(bin), bopts = get32(bin + 4);
    const bool page = bid == 1 || bid == 2 || bid == 3;
    if (page && bopts == 0 && __atomic_fetch_add(&gBBLck0Bt, 1, __ATOMIC_RELAXED) < kBBLck0BtBudget) {
      if (&y35a_log_cur_bt != nullptr) y35a_log_cur_bt("lck0", bid, bopts);
    }
    if (page && bopts == 1 && __atomic_fetch_add(&gBBLck1Bt, 1, __ATOMIC_RELAXED) < kBBLck1BtBudget) {
      if (&y35a_log_cur_bt != nullptr) y35a_log_cur_bt("lck1", bid, bopts);
    }
  }
  if (selector == kSelCreateMachPort && r == kIOReturnSuccess && portCreateLogDue())
    IOLog("Y35A-IOSURF: port create id=%u name=0x%x pid=%d\n", in0, uint32_t(createdPort), pid);
  else if (selector == kSelLookupFromMachPort && machResolvedId != 0 && r == kIOReturnSuccess &&
           portLookupLogDue())
    IOLog("Y35A-IOSURF: port lookup name=0x%x -> id=%u pid=%d\n", uint32_t(lookupName),
          machResolvedId, pid);
  if (r != kIOReturnSuccess) ++native_iosurface_rejects;
  if (n < kCreateLogBudget)
    IOLog("Y35A-IOSURF: sel=0x%x in0=%u rc=0x%x out=%u pid=%d\n", selector, in0, uint32_t(r), outLen,
          pid);
  else if (rejDue)
    IOLog("Y35A-IOSURF: reject sel=0x%x in0=%u rc=0x%x n=%u pid=%d\n", selector, in0, uint32_t(r),
          native_iosurface_rejects, pid);
  return r;
}

// type = surface id; only surfaces this client holds may be mapped.
IOReturn QcomIOSurfaceUserClient::clientMemoryForType(UInt32 type, IOOptionBits *options,
                                                      IOMemoryDescriptor **memory) {
  if (!owner_ || !options || !memory) return kIOReturnBadArgument;
  IOLockLock(owner_->gate());
  IOBufferMemoryDescriptor *bmd = refIndex(type) >= 0 ? owner_->backingLocked(type) : nullptr;
  if (bmd) bmd->retain();
  IOLockUnlock(owner_->gate());
  if (!bmd) return kIOReturnNotFound;
  *options = 0;
  *memory = bmd;  // caller consumes the retain
  return kIOReturnSuccess;
}

IOReturn QcomIOSurfaceUserClient::clientClose() {
  if (owner_) {
    IOLockLock(owner_->gate());
    closed_ = true;
    dropAllLocked();
    IOLockUnlock(owner_->gate());
  }
  terminate();
  return kIOReturnSuccess;
}

void QcomIOSurfaceUserClient::free() {
  if (owner_) {
    IOLockLock(owner_->gate());
    dropAllLocked();
    IOLockUnlock(owner_->gate());
  }
  IOUserClient::free();
}
