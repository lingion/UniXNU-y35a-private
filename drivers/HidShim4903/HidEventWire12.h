// SPDX-License-Identifier: BSD-2-Clause-Patent
// Phase-C 16G102 (iOS 12.4.1, IOHIDFamily-1090.270.6) wire format bridge.
// See drafts/docs/IOHID-PHASEC-BRIDGE.md for the disassembly evidence.
//
// Pure C++11 header shared by the kernel (HidShimEventService) and the host
// suite (Test/hid_wire12_host.cpp). Two pieces:
//   serializeFrame()     hidphaseb::DigitizerFrame -> IOHIDEvent byte stream
//                        exactly as IOHIDEventCreateWithBytes() parses it.
//   DataQueueProducer    IODataQueueMemory producer (xnu IOSharedDataQueue
//                        enqueue semantics) that IOHIDLib's
//                        IOHIDEventServiceClass drains with IODataQueuePeek /
//                        IODataQueueDequeue.
//   DataQueueConsumer    byte-exact model of the 16G102 IOKit.framework
//                        IODataQueuePeek/Dequeue, used by the host suite.
// All multi-byte fields are little-endian (arm64 host order); the encoders
// write bytes explicitly so the layout does not depend on struct packing.
#ifndef UNIXNU_HIDSHIM4903_HIDEVENTWIRE12_H
#define UNIXNU_HIDSHIM4903_HIDEVENTWIRE12_H

#include <stdint.h>
#include <string.h>

#include "HidEventCore.h"

namespace hidwire12 {

// ---- IOHIDEventServiceClass (IOHIDLib.plugin) user client contract ----
static constexpr uint32_t kUserClientType = 0x48494444u;  // 'HIDD' IOServiceOpen type
static constexpr uint32_t kSelectorOpen = 0;              // 1 scalar in (options), 1 out
static constexpr uint32_t kSelectorClose = 1;             // 1 scalar in (options)
static constexpr uint32_t kMemoryType = 0;                // IOConnectMapMemory type
static constexpr uint32_t kNotifyType = 0;                // IOConnectSetNotificationPort type
static constexpr uint32_t kTmarkSlot = 0xEA;              // Phase-C TMARK slot (0xEA..0xEF free)

// ---- IOCFPlugInTypes (16G102 IOHIDLib.plugin/Info.plist, verified W42B-2) ----
// CFPlugInTypes lists 0B842ADD/0516B563/FA12FA38/40A57A4E/7DDEECA8 -> factory
// 13AA9C44 (IOHIDLibFactory). 0516B563 is the HID *service* plugin type that
// 16G102 service kexts (MultitouchHID, AppleHDQGasGaugeHID) publish next to
// HIDServiceSupport; 7DDEECA8 is the IOHIDDevice type. Value is kext-relative,
// resolved by IOKit against /System/Library/Extensions.
static constexpr const char *kCFPlugInTypesKey = "IOCFPlugInTypes";
static constexpr const char *kServicePlugInTypeUUID = "0516B563-B15B-11DA-96EB-0014519758EF";
static constexpr const char *kIOHIDLibPluginPath = "IOHIDFamily.kext/PlugIns/IOHIDLib.plugin";
static constexpr const char *kHIDServiceSupportKey = "HIDServiceSupport";

// Bounded diagnostic budget: allow() is true for the first `limit` calls only,
// so silicon serial shows the userland handshake without flooding.
struct LogBudget {
  uint32_t used;
  bool allow(uint32_t limit) {
    if (used >= limit) return false;
    ++used;
    return true;
  }
};
static constexpr uint32_t kUserClientLogLimit = 16;

// ---- IODataQueueMemory ----
static constexpr uint32_t kQueueHeaderBytes = 12;  // u32 queueSize, u32 head, u32 tail
static constexpr uint32_t kEntryHeaderBytes = 4;   // u32 size, then payload
static constexpr uint32_t kQueueOffSize = 0x0;
static constexpr uint32_t kQueueOffHead = 0x4;
static constexpr uint32_t kQueueOffTail = 0x8;

// ---- IOHIDEvent serialized stream ----
static constexpr uint32_t kStreamHeaderBytes = 0x1c;
static constexpr uint32_t kStreamOffTimestamp = 0x00;  // u64
static constexpr uint32_t kStreamOffSender = 0x08;     // u64
static constexpr uint32_t kStreamOffOptions = 0x10;    // u32 (root record options)
static constexpr uint32_t kStreamOffAttrLen = 0x14;    // u32
static constexpr uint32_t kStreamOffCount = 0x18;      // u32 number of records

static constexpr uint32_t kRecordHeaderBytes = 0x10;
static constexpr uint32_t kRecOffSize = 0x00;
static constexpr uint32_t kRecOffType = 0x04;
static constexpr uint32_t kRecOffOptions = 0x08;
static constexpr uint32_t kRecOffDepth = 0x0c;  // u8, tree depth (parent < child)

static constexpr uint32_t kEventTypeDigitizer = 0x0b;
static constexpr uint32_t kDigitizerRecordBytes = 0x68;
// 16G102 IOHIDKeyboardEventData (IOHIDEventStructDefs.h): 0x10-byte record
// header, then usagePage/usage (u16 each), down (u32), a bitfield word and
// pressCount (u8); the struct is 0x20 bytes. keyboardEvent() builds the root
// event with kIOHIDEventOptionIsAbsolute (1).
static constexpr uint32_t kEventTypeKeyboard = 0x03;
static constexpr uint32_t kKeyboardRecordBytes = 0x20;
static constexpr uint32_t kKbOffUsagePage = 0x10;  // u16
static constexpr uint32_t kKbOffUsage = 0x12;      // u16
static constexpr uint32_t kKbOffDown = 0x14;       // u32
static constexpr uint32_t kKbOffPressCount = 0x1c; // u8
static constexpr uint32_t kDigOffX = 0x10;          // Q16.16
static constexpr uint32_t kDigOffY = 0x14;          // Q16.16
static constexpr uint32_t kDigOffZ = 0x18;          // Q16.16
static constexpr uint32_t kDigOffIndex = 0x1c;
static constexpr uint32_t kDigOffTransducer = 0x20;
static constexpr uint32_t kDigOffIdentity = 0x24;
static constexpr uint32_t kDigOffEventMask = 0x28;
static constexpr uint32_t kDigOffChildMask = 0x2c;
static constexpr uint32_t kDigOffButtonMask = 0x30;
static constexpr uint32_t kDigOffTipPressure = 0x34;  // Q16.16
static constexpr uint32_t kDigOffTwist = 0x38;        // Q16.16
static constexpr uint32_t kDigOffBarrel = 0x3c;       // Q16.16
static constexpr uint32_t kDigOffOrientType = 0x40;
static constexpr uint32_t kDigOffQuality = 0x44;       // Q16.16
static constexpr uint32_t kDigOffDensity = 0x48;       // Q16.16
static constexpr uint32_t kDigOffIrregularity = 0x4c;  // Q16.16
static constexpr uint32_t kDigOffMajorRadius = 0x50;   // Q16.16
static constexpr uint32_t kDigOffMinorRadius = 0x54;   // Q16.16
static constexpr uint32_t kDigOffAccuracy = 0x58;      // Q16.16

// Record option bits (IOHIDEventCreateDigitizerEvent csinc/orr sequence).
static constexpr uint32_t kOptAbsolute = 0x00000001u;
static constexpr uint32_t kOptRange = 0x00010000u;
static constexpr uint32_t kOptTouch = 0x00020000u;
static constexpr uint32_t kOrientationQuality = 2;

static constexpr uint32_t kMaxRecords = 1 + hidphaseb::kMaxContacts;
static constexpr uint32_t kMaxStreamBytes =
    kStreamHeaderBytes + kMaxRecords * kDigitizerRecordBytes;  // 1172
static constexpr uint32_t kKeyboardStreamBytes =
    kStreamHeaderBytes + kKeyboardRecordBytes;  // 0x3c

// Consumer-page Home self-test policy (ios-sweet sweethidtest, but default
// off and clamped). Kept here, not in the kernel class, so the host suite
// locks the exact bounds.
static constexpr uint16_t kConsumerPage = 0x0C;
static constexpr uint16_t kUsageHome = 0x40;  // kHIDUsage_Csmr_Menu
// y35a_ctl_inject v1 (default-off, see y35a_ctl_inject_selectors_v1.h):
// standard USB HID Consumer-page usages dispatchKey() does not have a
// constant for yet. Values are the official USB HID Usage Tables (v1.12)
// Consumer page codes, not invented here.
static constexpr uint16_t kUsageVolUp = 0xE9;    // Volume Increment
static constexpr uint16_t kUsageVolDown = 0xEA;  // Volume Decrement
static constexpr uint16_t kUsagePower = 0x30;    // Power
static constexpr uint32_t kHomeTestMinPeriodSec = 5;
static constexpr uint32_t kHomeTestMaxPeriodSec = 120;
static constexpr uint32_t kHomeTestMinDelayMs = 45000;  // AppleLogo first
static constexpr uint32_t kHomeTestHoldMs = 100;        // down -> up
static constexpr uint32_t kHomeTestMaxPresses = 6;
static constexpr uint32_t kHomeTestNoDelayMs = 0xFFFFFFFFu;

inline uint32_t homeTestPeriodSec(uint32_t raw) {
  if (raw == 0) return 0;
  if (raw < kHomeTestMinPeriodSec) return kHomeTestMinPeriodSec;
  if (raw > kHomeTestMaxPeriodSec) return kHomeTestMaxPeriodSec;
  return raw;
}

// First tick waits for AppleLogo to finish, even if the period is shorter.
inline uint32_t homeTestFirstDelayMs(uint32_t periodSec) {
  return periodSec ? kHomeTestMinDelayMs : 0;
}

// Small deterministic state machine mirroring SweetHIDButtons::testFired:
// even ticks press, odd ticks release 100 ms later. tick() returns the
// delay to the next tick, or kHomeTestNoDelayMs once the press budget is
// spent. The caller owns the clock; the machine only counts.
struct HomeTestState {
  uint32_t periodSec;
  uint32_t presses;
  bool down;
  bool finished;

  void reset(uint32_t period) {
    periodSec = homeTestPeriodSec(period);
    presses = 0;
    down = false;
    finished = false;
  }

  bool enabled() const { return periodSec != 0 && !finished; }

  // Performs one tick: *isDown is the key state to send now and *nextDelayMs
  // the delay before the next tick. Returns true when another tick is wanted.
  // The final press is always followed by its release, so Home is never left
  // held down; that release returns false (no further tick).
  bool tick(bool *isDown, uint32_t *nextDelayMs) {
    if (isDown) *isDown = false;
    if (nextDelayMs) *nextDelayMs = 0;
    if (!enabled()) return false;
    if (!down) {
      if (presses >= kHomeTestMaxPresses) {
        finished = true;
        return false;
      }
      down = true;
      ++presses;
      if (isDown) *isDown = true;
      if (nextDelayMs) *nextDelayMs = kHomeTestHoldMs;
      return true;
    }
    down = false;
    if (presses >= kHomeTestMaxPresses) {
      finished = true;
      return false;
    }
    if (nextDelayMs) *nextDelayMs = periodSec * 1000u;
    return true;
  }
};

// Default-off synthetic right-to-left HomeScreen swipe self-test policy
// (y35a_hid_swipe_test=<N>). Kept here alongside HomeTestState so the host
// suite locks bounds, cadence, geometry, and step termination.
static constexpr uint32_t kSwipeTestMinPeriodSec = 5;
static constexpr uint32_t kSwipeTestMaxPeriodSec = 120;
static constexpr uint32_t kSwipeTestFirstDelayMs = 45000;
static constexpr uint32_t kSwipeStepMs = 8;  // matches kPollMs (125 Hz)
static constexpr uint32_t kSwipeDragSteps = 20;
static constexpr uint32_t kSwipeLiftStep = kSwipeDragSteps + 1;  // 21
static constexpr uint32_t kSwipeTestMaxSwipes = 6;
static constexpr uint32_t kSwipeTipPressure = 0x80;
static constexpr uint32_t kSwipeSyntheticSlot = hidphaseb::kMaxContacts - 1;  // 9
static constexpr uint32_t kSwipeTestNoDelayMs = 0xFFFFFFFFu;

inline uint32_t swipeTestPeriodSec(uint32_t raw) {
  if (raw == 0) return 0;
  if (raw < kSwipeTestMinPeriodSec) return kSwipeTestMinPeriodSec;
  if (raw > kSwipeTestMaxPeriodSec) return kSwipeTestMaxPeriodSec;
  return raw;
}

inline uint32_t swipeTestFirstDelayMs(uint32_t periodSec) {
  return periodSec ? kSwipeTestFirstDelayMs : 0;
}

struct SwipeTestState {
  uint32_t periodSec;
  uint32_t swipes;
  uint32_t step;  // 0=down, 1..20=drag, 21=lift
  bool finished;

  void reset(uint32_t period) {
    periodSec = swipeTestPeriodSec(period);
    swipes = 0;
    step = 0;
    finished = false;
  }

  bool enabled() const { return periodSec != 0 && !finished; }

  // Advances one tick of the synthetic horizontal right-to-left page swipe.
  // *isLift is true on step 21 (caller emits dispatchDigitizerEvent(nullptr, 0, t)).
  // Returns true while another tick should follow; *nextDelayMs is
  // kSwipeTestNoDelayMs once kSwipeTestMaxSwipes lifts have completed.
  bool tick(uint32_t extentW, uint32_t extentH, bool *isLift, uint32_t *x,
            uint32_t *y, uint32_t *nextDelayMs) {
    if (isLift) *isLift = false;
    if (x) *x = 0;
    if (y) *y = 0;
    if (nextDelayMs) *nextDelayMs = kSwipeTestNoDelayMs;
    if (!enabled() || extentW == 0 || extentH == 0) return false;
    if (swipes >= kSwipeTestMaxSwipes) {
      finished = true;
      return false;
    }
    if (step >= kSwipeLiftStep) {
      if (isLift) *isLift = true;
      ++swipes;
      step = 0;
      if (swipes >= kSwipeTestMaxSwipes) {
        finished = true;
        return false;
      }
      if (nextDelayMs) *nextDelayMs = periodSec * 1000u;
      return true;
    }
    const uint32_t x0 = uint32_t(uint64_t(extentW) * 85u / 100u);
    const uint32_t x1 = uint32_t(uint64_t(extentW) * 15u / 100u);
    const uint32_t yy = uint32_t(uint64_t(extentH) * 50u / 100u);
    uint32_t xx = x0 - uint32_t(uint64_t(x0 - x1) * step / kSwipeDragSteps);
    if (xx >= extentW) xx = extentW - 1;
    if (x) *x = xx;
    if (y) *y = (yy >= extentH) ? (extentH - 1) : yy;
    ++step;
    if (nextDelayMs) *nextDelayMs = kSwipeStepMs;
    return true;
  }
};

// Keeps the active synthetic swipe contact alive across real 8 ms controller
// polls (including empty 0-finger frames) so ContactTracker::build() never
// auto-lifts slot kSwipeSyntheticSlot mid-drag.
inline uint32_t mergeSyntheticContact(const hidphaseb::RawContact *in, uint32_t count,
                                      bool held, const hidphaseb::RawContact &synth,
                                      hidphaseb::RawContact *out, uint32_t cap) {
  if (!out || cap == 0) return 0;
  uint32_t n = 0;
  bool seenSynth = false;
  for (uint32_t i = 0; in && i < count && n < cap; ++i) {
    out[n++] = in[i];
    if (in[i].slot == synth.slot) seenSynth = true;
  }
  if (held && !seenSynth && n < cap) out[n++] = synth;
  return n;
}

inline void put32(uint8_t *p, uint32_t v) {
  p[0] = uint8_t(v);
  p[1] = uint8_t(v >> 8);
  p[2] = uint8_t(v >> 16);
  p[3] = uint8_t(v >> 24);
}
inline void put64(uint8_t *p, uint64_t v) {
  put32(p, uint32_t(v));
  put32(p + 4, uint32_t(v >> 32));
}
inline uint32_t get32(const uint8_t *p) {
  return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24;
}
inline uint64_t get64(const uint8_t *p) { return uint64_t(get32(p)) | uint64_t(get32(p + 4)) << 32; }

inline uint32_t recordOptions(uint32_t range, uint32_t touch, bool displayIntegrated) {
  uint32_t o = kOptAbsolute;
  if (range) o |= kOptRange;
  if (touch) o |= kOptTouch;
  // No display-integrated record bit exists in 16G102 IOHIDEventCreateDigitizer*;
  // display integration is carried only by the DisplayIntegrated registry property.
  (void)displayIntegrated;
  return o;
}

struct DigitizerFields {
  uint8_t depth;
  uint32_t transducer, index, identity, eventMask, x, y, tip, range, touch;
  bool finger;
};

inline void writeDigitizerRecord(uint8_t *r, const DigitizerFields &d, bool displayIntegrated) {
  memset(r, 0, kDigitizerRecordBytes);
  put32(r + kRecOffSize, kDigitizerRecordBytes);
  put32(r + kRecOffType, kEventTypeDigitizer);
  put32(r + kRecOffOptions, recordOptions(d.range, d.touch, displayIntegrated));
  r[kRecOffDepth] = d.depth;
  put32(r + kDigOffX, d.x);
  put32(r + kDigOffY, d.y);
  put32(r + kDigOffIndex, d.index);
  put32(r + kDigOffTransducer, d.transducer);
  put32(r + kDigOffIdentity, d.identity);
  put32(r + kDigOffEventMask, d.eventMask);
  put32(r + kDigOffTipPressure, d.tip > 0xff ? hidphaseb::kFixedOne
                                             : uint32_t(uint64_t(d.tip) * hidphaseb::kFixedOne / 0xff));
  if (d.finger) put32(r + kDigOffOrientType, kOrientationQuality);
}

// Returns the stream length, or 0 when the frame is empty/invalid or cap is
// too small. Record 0 = transducer-hand parent (depth 0), then one finger
// child per contact (depth 1) in controller order.
inline uint32_t serializeFrame(const hidphaseb::DigitizerFrame &f, uint64_t senderID,
                               bool displayIntegrated, uint8_t *out, uint32_t cap) {
  if (!out || f.count == 0 || f.count > hidphaseb::kMaxContacts) return 0;
  const uint32_t n = 1 + f.count;
  const uint32_t len = kStreamHeaderBytes + n * kDigitizerRecordBytes;
  if (cap < len) return 0;
  uint32_t anyRange = 0, anyTouch = 0, childMask = 0;
  for (uint32_t i = 0; i < f.count; ++i) {
    anyRange |= f.child[i].range;
    anyTouch |= f.child[i].touch;
    childMask |= f.child[i].eventMask;
  }
  DigitizerFields p;
  p.depth = 0;
  p.transducer = f.transducer;
  p.index = 0;
  p.identity = 0;
  p.eventMask = f.eventMask;
  p.x = f.child[0].x;
  p.y = f.child[0].y;
  p.tip = 0;
  p.range = anyRange ? 1 : 0;
  p.touch = anyTouch ? 1 : 0;
  p.finger = false;
  const uint64_t ts = uint64_t(f.timestampLo) | uint64_t(f.timestampHi) << 32;
  put64(out + kStreamOffTimestamp, ts);
  put64(out + kStreamOffSender, senderID);
  put32(out + kStreamOffOptions, recordOptions(p.range, p.touch, displayIntegrated));
  put32(out + kStreamOffAttrLen, 0);
  put32(out + kStreamOffCount, n);
  uint8_t *r = out + kStreamHeaderBytes;
  writeDigitizerRecord(r, p, displayIntegrated);
  put32(r + kDigOffChildMask, childMask);
  for (uint32_t i = 0; i < f.count; ++i) {
    const hidphaseb::ChildEvent &c = f.child[i];
    DigitizerFields d;
    d.depth = 1;
    d.transducer = hidphaseb::kTransducerFinger;
    d.index = c.index;
    d.identity = c.identity;
    d.eventMask = c.eventMask;
    d.x = c.x;
    d.y = c.y;
    d.tip = c.tipPressure;
    d.range = c.range;
    d.touch = c.touch;
    d.finger = true;
    writeDigitizerRecord(r + (1 + i) * kDigitizerRecordBytes, d, displayIntegrated);
  }
  return len;
}

// ---- Default-off digitizer edge-mask annotation (y35a_hid_edgemask) ----
// 16G102 UIKitCore reads IOHIDEventGetIntegerValue(subEvent, 0x0b0007), the
// digitizer record eventMask (kDigOffEventMask, +0x28):
//   __UIEventHIDTouchEdgeTypeForHIDEvent  bits 11/12/13/18 -> edgeType 1..4
//   __UIEventHIDTouchEdgeAimForHIDEvent   bits 24..27      -> edgeAim
// ContactTracker only produces 0x27 (down), 4 (move), 3 (lift), 0 (held)
// there. These helpers OR a boot-arg configured mask into the wire record's
// eventMask and never assign over the existing bits. They run only on the
// serialized bytes: the DigitizerFrame handed to logDigitizerStats() and the
// held/pendingRepeat logic keeps its original eventMask values. With the
// mask 0 (default, boot-arg absent or 0) serializeFrameEx() is byte-identical
// to serializeFrame().
static constexpr uint32_t kDigEdgeBit11 = 1u << 11;   // edgeType 1
static constexpr uint32_t kDigEdgeBit12 = 1u << 12;   // edgeType 2
static constexpr uint32_t kDigEdgeBit13 = 1u << 13;   // edgeType 3
static constexpr uint32_t kDigEdgeBit18 = 1u << 18;   // edgeType 4
static constexpr uint32_t kDigEdgeTypeBits = kDigEdgeBit11 | kDigEdgeBit12 | kDigEdgeBit13 | kDigEdgeBit18;
static constexpr uint32_t kDigEdgeAimMask = 0x0F000000u;  // bits 24..27
// The only bits this feature may ever set. bits 14/15 (_edgeForcePending /
// _edgeForceActive) and every other bit are rejected, not merely ignored.
static constexpr uint32_t kDigEdgeAllowedBits = kDigEdgeTypeBits | kDigEdgeAimMask;

// Boot-arg value -> record mask. Anything outside kDigEdgeAllowedBits fails
// closed to 0 (the unannotated path), so a typo cannot flip force bits.
inline uint32_t edgeMaskFromRaw(uint32_t raw) {
  if (raw & ~kDigEdgeAllowedBits) return 0;
  return raw & kDigEdgeAllowedBits;
}

// Same stream as serializeFrame(), plus: for every child record whose
// DigitizerFrame child.eventMask is non-zero (down 0x27, move 4, lift 3),
// OR edgeBits into its record eventMask; a held child (eventMask 0) is left
// untouched, so a held frame stays 0 on the wire. The parent (hand) record
// eventMask becomes the union of the annotated child record masks, matching
// ContactTracker's parent = OR(children) and keeping the parent/child
// edgeType equal. kDigOffChildMask is left as serializeFrame() wrote it.
inline uint32_t serializeFrameEx(const hidphaseb::DigitizerFrame &f, uint64_t senderID,
                                 bool displayIntegrated, uint32_t edgeBits, uint8_t *out,
                                 uint32_t cap) {
  const uint32_t len = serializeFrame(f, senderID, displayIntegrated, out, cap);
  const uint32_t bits = edgeMaskFromRaw(edgeBits);
  if (!len || !bits) return len;
  uint8_t *r = out + kStreamHeaderBytes;
  uint32_t unionMask = 0;
  for (uint32_t i = 0; i < f.count; ++i) {
    uint8_t *c = r + (1 + i) * kDigitizerRecordBytes;
    if (f.child[i].eventMask) put32(c + kDigOffEventMask, get32(c + kDigOffEventMask) | bits);
    unionMask |= get32(c + kDigOffEventMask);
  }
  put32(r + kDigOffEventMask, unionMask);
  return len;
}

// ---- Coordinate-aware default-on edge classification (v142) ----
// HidShimEventService::dispatchDigitizerEvent() is the single call site for
// both real RMI touches and injected taps/swipes, so this table never needs
// to know which path produced a contact: it only sees post-build
// hidphaseb::ChildEvent identity/eventMask/y, already 16.16-normalized and
// clamped to 0..0xFFFF by the caller. Band = outer 5% of the 0..kFixedOne
// range (ContactTracker::normalize() already scales every real pixel and
// every injected x/y into that space before dispatch), comfortably inside
// the >=20pt edge strip UIKit's system edge-pan recognizers arm on for a
// ~812pt-tall display, with margin for touch-begin jitter.
static constexpr uint32_t kEdgeBandFixed = hidphaseb::kFixedOne / 20;  // 5%
static constexpr uint32_t kEdgeTypeTop = kDigEdgeBit13;     // edgeType 3: notification center
static constexpr uint32_t kEdgeTypeBottom = kDigEdgeBit18;  // edgeType 4: control center

// y in the top or bottom band -> that band's edgeType bit; otherwise 0
// (screen-middle touch, unannotated). Boundary values are inclusive to the
// band so a touch exactly kEdgeBandFixed in from an edge still counts.
inline uint32_t edgeBandBitsForY(uint32_t y) {
  if (y <= kEdgeBandFixed) return kEdgeTypeTop;
  if (y >= hidphaseb::kFixedOne - kEdgeBandFixed) return kEdgeTypeBottom;
  return 0;
}

// Per-touch latch: a touch keeps the edge classification (or lack of one)
// it started with for its whole lifetime, so a gesture that drags from the
// edge toward mid-screen still reads as an edge swipe, exactly like a real
// system edge-pan gesture. identity 0 never occurs on a real touch
// (hidphaseb::ChildEvent::identity "never 0"), so it is the empty-slot
// sentinel; at most hidphaseb::kMaxContacts touches are ever concurrently
// down, so a linear scan over that many slots is sufficient and bounded.
class EdgeLatch {
 public:
  EdgeLatch() { clear(); }
  void clear() {
    for (uint32_t i = 0; i < hidphaseb::kMaxContacts; ++i) id_[i] = 0;
  }
  // eventMask 0x27 (down, identity bit set): classify fresh from y and
  // always latch the result, 0 included, so a reused identity never
  // inherits a stale slot. eventMask 4 (move) / 3 (lift): reuse the
  // latch for this identity if one exists, 0 otherwise; lift then frees
  // the slot. eventMask 0 (held): never annotated, never touches the
  // latch (matches serializeFrameEx's own held-child rule).
  uint32_t bitsFor(uint32_t identity, uint32_t eventMask, uint32_t y) {
    if (eventMask == 0 || identity == 0) return 0;
    if (eventMask & hidphaseb::kDigitizerEventIdentity) {
      const uint32_t bits = edgeBandBitsForY(y);
      const int slot = findOrAlloc(identity);
      if (slot >= 0) { id_[slot] = identity; bits_[slot] = bits; }
      return bits;
    }
    const int slot = find(identity);
    if (slot < 0) return 0;
    const uint32_t bits = bits_[slot];
    if (eventMask == (hidphaseb::kDigitizerEventRange | hidphaseb::kDigitizerEventTouch)) {
      id_[slot] = 0;  // lift: free the slot
    }
    return bits;
  }

 private:
  int find(uint32_t identity) const {
    for (uint32_t i = 0; i < hidphaseb::kMaxContacts; ++i)
      if (id_[i] == identity) return int(i);
    return -1;
  }
  int findOrAlloc(uint32_t identity) {
    const int existing = find(identity);
    if (existing >= 0) return existing;
    for (uint32_t i = 0; i < hidphaseb::kMaxContacts; ++i)
      if (id_[i] == 0) return int(i);
    return -1;  // more than kMaxContacts concurrent touches: cannot happen
  }
  uint32_t id_[hidphaseb::kMaxContacts];
  uint32_t bits_[hidphaseb::kMaxContacts];
};

// Consumer-page keyboard event as IOHIDEvent::keyboardEvent(timeStamp,
// usagePage, usage, down) serializes it: one depth-0 record, no children.
// Returns the stream length (0x3c), or 0 when cap is too small.
inline uint32_t serializeKeyboard(uint64_t timestamp, uint64_t senderID,
                                  uint16_t usagePage, uint16_t usage, bool down,
                                  uint8_t *out, uint32_t cap) {
  if (!out || cap < kKeyboardStreamBytes) return 0;
  memset(out, 0, kKeyboardStreamBytes);
  put64(out + kStreamOffTimestamp, timestamp);
  put64(out + kStreamOffSender, senderID);
  put32(out + kStreamOffOptions, kOptAbsolute);
  put32(out + kStreamOffAttrLen, 0);
  put32(out + kStreamOffCount, 1);
  uint8_t *r = out + kStreamHeaderBytes;
  put32(r + kRecOffSize, kKeyboardRecordBytes);
  put32(r + kRecOffType, kEventTypeKeyboard);
  put32(r + kRecOffOptions, 0);
  r[kRecOffDepth] = 0;
  r[kKbOffUsagePage] = uint8_t(usagePage);
  r[kKbOffUsagePage + 1] = uint8_t(usagePage >> 8);
  r[kKbOffUsage] = uint8_t(usage);
  r[kKbOffUsage + 1] = uint8_t(usage >> 8);
  put32(r + kKbOffDown, down ? 1u : 0u);
  r[kKbOffPressCount] = 1;
  return kKeyboardStreamBytes;
}

// ---- IODataQueueMemory producer (kernel side) ----
class DataQueueProducer {
 public:
  DataQueueProducer() : mem_(nullptr), queueSize_(0), dropped_(0), liftDrops_(0) {}

  static uint32_t bytesFor(uint32_t queueSize) { return kQueueHeaderBytes + queueSize; }

  bool attach(void *mem, uint32_t bytes, uint32_t queueSize) {
    mem_ = nullptr;
    if (!mem || queueSize < kEntryHeaderBytes + kStreamHeaderBytes ||
        bytes < bytesFor(queueSize) || (queueSize & 3u))
      return false;
    memset(mem, 0, bytesFor(queueSize));
    mem_ = static_cast<uint8_t *>(mem);
    queueSize_ = queueSize;
    put32(mem_ + kQueueOffSize, queueSize);
    return true;
  }

  // xnu-4903 IOSharedDataQueue::enqueue semantics. *notify set when the
  // reader must get a data-available message (queue was empty).
  bool enqueueStream(const uint8_t *data, uint32_t dataSize, bool isLift, bool *notify) {
    if (notify) *notify = false;
    if (!mem_ || !data) return false;
    uint32_t *headp = reinterpret_cast<uint32_t *>(mem_ + kQueueOffHead);
    uint32_t *tailp = reinterpret_cast<uint32_t *>(mem_ + kQueueOffTail);
    const uint32_t head = __atomic_load_n(headp, __ATOMIC_ACQUIRE);
    const uint32_t tail = __atomic_load_n(tailp, __ATOMIC_RELAXED);
    if (queueSize_ == 0 || head > queueSize_ || tail > queueSize_) return fail(isLift);
    if (dataSize > UINT32_MAX - kEntryHeaderBytes) return fail(isLift);
    const uint32_t entrySize = dataSize + kEntryHeaderBytes;
    uint8_t *q = mem_ + kQueueHeaderBytes;
    uint32_t newTail;
    if (tail >= head) {
      if (entrySize <= UINT32_MAX - tail && tail + entrySize <= queueSize_) {
        writeEntry(q + tail, data, dataSize);
        newTail = tail + entrySize;
      } else if (head > entrySize) {
        writeEntry(q, data, dataSize);
        // Wrap marker: the reader finds the size word at the old tail and
        // sees it does not fit, then reads the entry from offset 0.
        if (queueSize_ - tail >= kEntryHeaderBytes) put32(q + tail, dataSize);
        newTail = entrySize;
      } else {
        return fail(isLift);
      }
    } else {
      if (entrySize < head - tail) {
        writeEntry(q + tail, data, dataSize);
        newTail = tail + entrySize;
      } else {
        return fail(isLift);
      }
    }
    __atomic_store_n(tailp, newTail, __ATOMIC_RELEASE);
    if (notify) {
      // Same test as IOSharedDataQueue: empty before, or reader caught up.
      const uint32_t h2 = __atomic_load_n(headp, __ATOMIC_ACQUIRE);
      *notify = (head == tail) || (h2 == tail);
    }
    return true;
  }

  bool attached() const { return mem_ != nullptr; }
  bool pending() const {
    if (!mem_) return false;
    const uint32_t *head = reinterpret_cast<const uint32_t *>(mem_ + kQueueOffHead);
    const uint32_t *tail = reinterpret_cast<const uint32_t *>(mem_ + kQueueOffTail);
    return __atomic_load_n(head, __ATOMIC_ACQUIRE) != __atomic_load_n(tail, __ATOMIC_RELAXED);
  }
  uint32_t queueSize() const { return queueSize_; }
  uint32_t dropped() const { return dropped_; }
  uint32_t liftDrops() const { return liftDrops_; }

 private:
  static void writeEntry(uint8_t *e, const uint8_t *data, uint32_t n) {
    memcpy(e + kEntryHeaderBytes, data, n);
    put32(e, n);
  }
  bool fail(bool isLift) {
    ++dropped_;
    if (isLift) ++liftDrops_;
    return false;
  }
  uint8_t *mem_;
  uint32_t queueSize_;
  uint32_t dropped_;
  uint32_t liftDrops_;
};

// ---- byte-exact model of 16G102 IOKit IODataQueuePeek/Dequeue ----
class DataQueueConsumer {
 public:
  explicit DataQueueConsumer(uint8_t *mem) : mem_(mem) {}

  // Returns payload pointer (entry + 4) and its size, or nullptr if empty.
  const uint8_t *peek(uint32_t *size) const {
    const uint32_t qs = get32(mem_ + kQueueOffSize);
    const uint32_t head = __atomic_load_n(headp(), __ATOMIC_RELAXED);
    const uint32_t tail = __atomic_load_n(tailp(), __ATOMIC_ACQUIRE);
    if (head == tail) return nullptr;
    const uint8_t *q = mem_ + kQueueHeaderBytes;
    const uint8_t *e = q + head;
    if (head + kEntryHeaderBytes > qs || get32(e) + head + kEntryHeaderBytes > qs) e = q;
    if (size) *size = get32(e);
    return e + kEntryHeaderBytes;
  }

  bool dequeueStream() {
    const uint32_t qs = get32(mem_ + kQueueOffSize);
    const uint32_t head = __atomic_load_n(headp(), __ATOMIC_RELAXED);
    const uint32_t tail = __atomic_load_n(tailp(), __ATOMIC_ACQUIRE);
    if (head == tail) return false;
    const uint8_t *q = mem_ + kQueueHeaderBytes;
    uint32_t newHead;
    if (head + kEntryHeaderBytes > qs || get32(q + head) + head + kEntryHeaderBytes > qs)
      newHead = get32(q) + kEntryHeaderBytes;
    else
      newHead = head + get32(q + head) + kEntryHeaderBytes;
    __atomic_store_n(headp(), newHead, __ATOMIC_RELEASE);
    return true;
  }

 private:
  uint32_t *headp() const { return reinterpret_cast<uint32_t *>(mem_ + kQueueOffHead); }
  uint32_t *tailp() const { return reinterpret_cast<uint32_t *>(mem_ + kQueueOffTail); }
  uint8_t *mem_;
};

}  // namespace hidwire12

#endif  // UNIXNU_HIDSHIM4903_HIDEVENTWIRE12_H
