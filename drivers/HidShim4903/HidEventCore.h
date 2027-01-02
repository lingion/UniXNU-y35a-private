// SPDX-License-Identifier: BSD-2-Clause-Patent
// Phase-B digitizer event core for xnu-4903 (IOHID-PHASEB-DESIGN.md sec. 3/4).
//
// Pure header, shared by the kernel (HidShimEventService) and the host suite
// (Test/hid_phaseb_host.cpp). C++11 floor like RmiCore.h: no if-init, no
// aggregate init of classes with member initializers, only stdint/string.
//
//   ContactTracker  RMI slot set -> one parent digitizer frame per controller
//                   frame, one child per active or just-released contact, in
//                   controller order; synthesized lift-off for silently
//                   dropped slots; stable identity per touch; 16.16 fixed
//                   normalized x/y with out-of-range clamping.
//   HidEventRing    single-writer (kernel) / single-reader (user) ring laid
//                   out in one shared memory block (clientMemoryForType).
//                   Word-wise atomics + per-slot sequence (seqlock), lift-off
//                   reserve, drop-oldest-non-lift on overflow, and coalesced
//                   empty->non-empty notification (one Mach message per
//                   reader wake-up, not per frame).
#ifndef UNIXNU_HIDSHIM4903_HIDEVENTCORE_H
#define UNIXNU_HIDSHIM4903_HIDEVENTCORE_H

#include <stdint.h>
#include <string.h>

namespace hidphaseb {

static constexpr uint32_t kMaxContacts = 10;  // RMI F11 slots 0..9
// IOHIDFamily kIOHIDDigitizerEvent* bit values.
static constexpr uint32_t kDigitizerEventRange = 1u << 0;
static constexpr uint32_t kDigitizerEventTouch = 1u << 1;
static constexpr uint32_t kDigitizerEventPosition = 1u << 2;
static constexpr uint32_t kDigitizerEventIdentity = 1u << 5;
// IOHIDFamily kIOHIDDigitizerTransducerType* values.
static constexpr uint32_t kTransducerFinger = 2;
static constexpr uint32_t kTransducerHand = 3;
static constexpr uint32_t kFixedOne = 0x10000u;
static constexpr uint32_t kDefaultWidth = 720;    // MT1 logical 0..719
static constexpr uint32_t kDefaultHeight = 1280;  // MT1 logical 0..1279

// One controller contact, already mapped to lcd logical coordinates.
struct RawContact {
  uint32_t slot;
  uint32_t x;
  uint32_t y;
  uint32_t z;
};

// IOHIDEvent::digitizerEvent child payload (finger transducer).
struct ChildEvent {
  uint32_t index;        // RMI finger slot
  uint32_t identity;     // stable for one touch, never 0
  uint32_t eventMask;    // kDigitizerEvent* changed since previous frame
  uint32_t x;            // 16.16 fixed, 0..1
  uint32_t y;            // 16.16 fixed, 0..1
  uint32_t tipPressure;  // raw z, 0..255
  uint32_t range;        // 1 while down, 0 on the final lift child
  uint32_t touch;        // 1 while down, 0 on the final lift child
};

// Parent digitizer event (transducer hand) + children. Word-only layout so
// the ring can move it with 32-bit atomics.
struct DigitizerFrame {
  uint32_t seq;
  uint32_t timestampLo;  // mach_absolute_time() at I2C read completion
  uint32_t timestampHi;
  uint32_t transducer;
  uint32_t eventMask;    // union of child masks
  uint32_t isBuiltIn;
  uint32_t count;
  uint32_t checksum;     // FNV-1a over every other word
  ChildEvent child[kMaxContacts];
};

static constexpr uint32_t kFrameWords = sizeof(DigitizerFrame) / sizeof(uint32_t);
static constexpr uint32_t kChecksumWord = 7;
static_assert(sizeof(DigitizerFrame) % sizeof(uint32_t) == 0, "word-copyable frame");
static_assert(__builtin_offsetof(DigitizerFrame, checksum) == kChecksumWord * 4,
              "checksum word index");

inline uint32_t normalize(uint32_t v, uint32_t extent) {
  if (extent <= 1) return 0;
  if (v > extent - 1) v = extent - 1;  // out-of-range clamp
  return uint32_t(uint64_t(v) * kFixedOne / (extent - 1));
}

// Transducer type every child event carries (IOHIDEvent::digitizerEvent).
inline uint32_t childTransducer() { return kTransducerFinger; }

inline uint32_t frameChecksum(const DigitizerFrame &f) {
  const uint32_t *w = reinterpret_cast<const uint32_t *>(&f);
  uint32_t h = 2166136261u;
  for (uint32_t i = 0; i < kFrameWords; ++i) {
    if (i == kChecksumWord) continue;
    h = (h ^ w[i]) * 16777619u;
  }
  return h;
}

inline bool frameHasLift(const DigitizerFrame &f) {
  for (uint32_t i = 0; i < f.count && i < kMaxContacts; ++i)
    if (!f.child[i].touch) return true;
  return false;
}

class ContactTracker {
 public:
  ContactTracker() : width_(kDefaultWidth), height_(kDefaultHeight), nextIdentity_(1), seq_(0) {
    reset();
  }

  void setExtent(uint32_t w, uint32_t h) {
    width_ = w;
    height_ = h;
  }

  void reset() {
    for (uint32_t i = 0; i < kMaxContacts; ++i) {
      active_[i] = false;
      identity_[i] = 0;
      lx_[i] = 0;
      ly_[i] = 0;
    }
  }

  // Returns true when the frame carries at least one child (dispatch it).
  bool build(const RawContact *in, uint32_t n, uint64_t timestamp, DigitizerFrame &out) {
    memset(&out, 0, sizeof out);
    bool seen[kMaxContacts];
    for (uint32_t i = 0; i < kMaxContacts; ++i) seen[i] = false;
    uint32_t count = 0;
    for (uint32_t i = 0; in && i < n; ++i) {
      const uint32_t s = in[i].slot;
      if (s >= kMaxContacts || seen[s]) continue;  // no slot reuse within a frame
      seen[s] = true;
      const uint32_t x = normalize(in[i].x, width_);
      const uint32_t y = normalize(in[i].y, height_);
      uint32_t mask = 0;
      if (!active_[s]) {
        identity_[s] = nextIdentity_++;
        if (!nextIdentity_) nextIdentity_ = 1;
        mask = kDigitizerEventRange | kDigitizerEventTouch | kDigitizerEventPosition |
               kDigitizerEventIdentity;
      } else if (x != lx_[s] || y != ly_[s]) {
        mask = kDigitizerEventPosition;
      }
      active_[s] = true;
      lx_[s] = x;
      ly_[s] = y;
      ChildEvent &c = out.child[count++];
      c.index = s;
      c.identity = identity_[s];
      c.eventMask = mask;
      c.x = x;
      c.y = y;
      c.tipPressure = in[i].z > 0xff ? 0xff : in[i].z;
      c.range = 1;
      c.touch = 1;
    }
    // Forced lift-off for every slot that vanished, even silently.
    for (uint32_t s = 0; s < kMaxContacts; ++s) {
      if (!active_[s] || seen[s]) continue;
      ChildEvent &c = out.child[count++];
      c.index = s;
      c.identity = identity_[s];
      c.eventMask = kDigitizerEventRange | kDigitizerEventTouch;
      c.x = lx_[s];
      c.y = ly_[s];
      c.tipPressure = 0;
      c.range = 0;
      c.touch = 0;
      active_[s] = false;
    }
    if (!count) return false;
    uint32_t parent = 0;
    for (uint32_t i = 0; i < count; ++i) parent |= out.child[i].eventMask;
    out.seq = ++seq_;
    out.timestampLo = uint32_t(timestamp);
    out.timestampHi = uint32_t(timestamp >> 32);
    out.transducer = kTransducerHand;
    out.eventMask = parent;
    out.isBuiltIn = 1;
    out.count = count;
    out.checksum = frameChecksum(out);
    return true;
  }

  bool active(uint32_t slot) const { return slot < kMaxContacts && active_[slot]; }

 private:
  uint32_t width_, height_;
  uint32_t nextIdentity_;
  uint32_t seq_;
  bool active_[kMaxContacts];
  uint32_t identity_[kMaxContacts];
  uint32_t lx_[kMaxContacts], ly_[kMaxContacts];
};

// ---- shared-memory ring ----
static constexpr uint32_t kRingMagic = 0x48455652u;  // 'HEVR'
static constexpr uint32_t kRingVersion = 1;
static constexpr uint32_t kSlotLift = 1u;

struct RingHeader {
  uint32_t magic, version, capacity, slotBytes, reserve;
  uint32_t head;       // writer-owned publish index
  uint32_t tail;       // reader consume index (writer CASes it to drop oldest)
  uint32_t pending;    // notification armed-and-sent flag (coalescing)
  uint32_t dropped;    // frames lost to overflow
  uint32_t liftDrops;  // lift frames lost (only when the reserve is exhausted)
  uint32_t notifies;   // notifications requested
  uint32_t reserved0;
};

struct RingSlot {
  uint32_t seq;    // index+1 once published, 0 while being written
  uint32_t flags;  // kSlotLift
  uint32_t words[kFrameWords];
};

class HidEventRing {
 public:
  HidEventRing() : hdr_(nullptr), slots_(nullptr) {}

  static uint32_t bytesFor(uint32_t capacity) {
    if (!fits(capacity)) return 0;
    return uint32_t(sizeof(RingHeader) + uint64_t(capacity) * sizeof(RingSlot));
  }

  static bool fits(uint32_t capacity) {
    return uint64_t(capacity) <= (uint64_t(UINT32_MAX) - sizeof(RingHeader)) / sizeof(RingSlot);
  }

  bool attach(void *mem, uint32_t bytes, bool format, uint32_t capacity, uint32_t reserve) {
    hdr_ = nullptr;
    slots_ = nullptr;
    if (!mem) return false;
    RingHeader *h = static_cast<RingHeader *>(mem);
    if (format) {
      if (!fits(capacity) || capacity < 2 || (capacity & (capacity - 1)) || reserve >= capacity)
        return false;
      if (bytesFor(capacity) > bytes) return false;
      memset(mem, 0, bytesFor(capacity));
      h->magic = kRingMagic;
      h->version = kRingVersion;
      h->capacity = capacity;
      h->slotBytes = sizeof(RingSlot);
      h->reserve = reserve;
    } else {
      if (bytes < sizeof(RingHeader)) return false;
      if (h->magic != kRingMagic || h->version != kRingVersion ||
          h->slotBytes != sizeof(RingSlot))
        return false;
      if (!fits(h->capacity) || h->capacity < 2 || (h->capacity & (h->capacity - 1)) ||
          h->reserve >= h->capacity || bytesFor(h->capacity) > bytes)
        return false;
    }
    hdr_ = h;
    slots_ = reinterpret_cast<RingSlot *>(h + 1);
    return true;
  }

  // Writer. *shouldNotify is set when the reader must be woken (coalesced).
  bool push(const DigitizerFrame &f, bool isLift, bool *shouldNotify) {
    if (shouldNotify) *shouldNotify = false;
    if (!hdr_) return false;
    const uint32_t cap = hdr_->capacity;
    const uint32_t limit = isLift ? cap : cap - hdr_->reserve;
    const uint32_t h = __atomic_load_n(&hdr_->head, __ATOMIC_RELAXED);
    for (;;) {
      uint32_t t = __atomic_load_n(&hdr_->tail, __ATOMIC_ACQUIRE);
      if (h - t < limit) break;
      const uint32_t oldFlags = __atomic_load_n(&slots_[t & (cap - 1)].flags, __ATOMIC_RELAXED);
      if (!isLift && (oldFlags & kSlotLift)) {
        // Never evict a queued lift-off for a move frame: drop the newcomer.
        __atomic_fetch_add(&hdr_->dropped, 1u, __ATOMIC_RELAXED);
        return false;
      }
      if (__atomic_compare_exchange_n(&hdr_->tail, &t, t + 1, false, __ATOMIC_ACQ_REL,
                                      __ATOMIC_ACQUIRE)) {
        __atomic_fetch_add(&hdr_->dropped, 1u, __ATOMIC_RELAXED);
        if (oldFlags & kSlotLift) __atomic_fetch_add(&hdr_->liftDrops, 1u, __ATOMIC_RELAXED);
      }
    }
    RingSlot &s = slots_[h & (cap - 1)];
    __atomic_store_n(&s.seq, 0u, __ATOMIC_RELAXED);
    __atomic_thread_fence(__ATOMIC_RELEASE);
    __atomic_store_n(&s.flags, isLift ? kSlotLift : 0u, __ATOMIC_RELAXED);
    const uint32_t *w = reinterpret_cast<const uint32_t *>(&f);
    for (uint32_t i = 0; i < kFrameWords; ++i) __atomic_store_n(&s.words[i], w[i], __ATOMIC_RELAXED);
    __atomic_store_n(&s.seq, h + 1, __ATOMIC_RELEASE);
    __atomic_store_n(&hdr_->head, h + 1, __ATOMIC_SEQ_CST);
    const uint32_t prev = __atomic_exchange_n(&hdr_->pending, 1u, __ATOMIC_SEQ_CST);
    if (!prev) {
      __atomic_fetch_add(&hdr_->notifies, 1u, __ATOMIC_RELAXED);
      if (shouldNotify) *shouldNotify = true;
    }
    return true;
  }

  // Reader. Returns false when drained; draining re-arms the notification.
  bool pop(DigitizerFrame &out) {
    if (!hdr_) return false;
    const uint32_t cap = hdr_->capacity;
    for (;;) {
      uint32_t t = __atomic_load_n(&hdr_->tail, __ATOMIC_ACQUIRE);
      uint32_t h = __atomic_load_n(&hdr_->head, __ATOMIC_SEQ_CST);
      if (t == h) {
        __atomic_store_n(&hdr_->pending, 0u, __ATOMIC_SEQ_CST);
        h = __atomic_load_n(&hdr_->head, __ATOMIC_SEQ_CST);
        if (t == h) return false;
        continue;
      }
      RingSlot &s = slots_[t & (cap - 1)];
      const uint32_t s1 = __atomic_load_n(&s.seq, __ATOMIC_ACQUIRE);
      if (s1 != t + 1) continue;  // evicted or being rewritten; reload tail
      uint32_t *w = reinterpret_cast<uint32_t *>(&out);
      for (uint32_t i = 0; i < kFrameWords; ++i) w[i] = __atomic_load_n(&s.words[i], __ATOMIC_RELAXED);
      __atomic_thread_fence(__ATOMIC_ACQUIRE);
      if (__atomic_load_n(&s.seq, __ATOMIC_RELAXED) != s1) continue;
      if (__atomic_compare_exchange_n(&hdr_->tail, &t, t + 1, false, __ATOMIC_ACQ_REL,
                                      __ATOMIC_ACQUIRE))
        return true;
    }
  }

  bool attached() const { return hdr_ != nullptr; }
  uint32_t size() const {
    if (!hdr_) return 0;
    return __atomic_load_n(&hdr_->head, __ATOMIC_ACQUIRE) -
           __atomic_load_n(&hdr_->tail, __ATOMIC_ACQUIRE);
  }
  uint32_t dropped() const { return hdr_ ? __atomic_load_n(&hdr_->dropped, __ATOMIC_RELAXED) : 0; }
  uint32_t liftDrops() const {
    return hdr_ ? __atomic_load_n(&hdr_->liftDrops, __ATOMIC_RELAXED) : 0;
  }
  uint32_t notifies() const {
    return hdr_ ? __atomic_load_n(&hdr_->notifies, __ATOMIC_RELAXED) : 0;
  }

 private:
  RingHeader *hdr_;
  RingSlot *slots_;
};

}  // namespace hidphaseb

#endif  // UNIXNU_HIDSHIM4903_HIDEVENTCORE_H
