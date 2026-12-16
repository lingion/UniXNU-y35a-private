// SPDX-License-Identifier: BSD-2-Clause-Patent
// KeyStoreCore — pure, host-testable decision core for the AppleKeyStore
// P1 stand-in (W9-3). No kernel headers, no std library, no exceptions/RTTI.
// Dialect rule: must compile as host C++11/14/17 and kernel gnu++14/gnu++17.
//
// ABI provenance (16G102 MobileKeyBag.framework, otool -tvV of the DSC
// extract; addresses are DSC VAs):
//   connection : IOServiceMatching("AppleKeyStore") under
//                IOService:/IOResources/AppleKeyStore, IOServiceOpen type 0,
//                cached via dispatch_once (_get_aks_client_connection).
//                When the service is absent the matching wait uses a 30 s
//                dispatch timeout; publishing the service removes that stall.
//   sel 0      : probe, IOConnectCallMethod(conn,0,NULL,0,...) — no args.
//   sel 7      : _aks_get_lock_state @0x1837e89b0: scalarIn=[sxtw handle]
//                (count 1), scalarOut count 1, no structs. Caller
//                MKBDeviceUnlockedSinceBoot reads bit 2 (ubfx #2,#1).
//   sel 0x11   : _aks_get_device_state -> __get_device_state(h, 0x11, out).
//   sel 0x23   : _aks_get_extended_device_state -> same helper.
//                Both: scalarIn=[sxtw handle] (count 1), scalarOut 0,
//                structIn 0, structOut buffer 0x1000 with in/out size.
//                Reply is a DER SET of SEQUENCE{UTF8String key, INTEGER}
//                decoded by _decode_extended_state into a 0x2a-byte struct
//                that is zero-filled first (memset_s). word[1] of that
//                struct is what MKBGetDeviceLockState returns.
//   MKBDeviceFormattedForContentProtection does not talk to the kext; it
//                is statfs("/var") f_flags bit 7, outside this driver.
// Every other selector fails closed (ErrSelector -> kIOReturnUnsupported),
// which MobileKeyBag reports immediately instead of waiting.
#ifndef QCOM_KEYSTORE_CORE_H
#define QCOM_KEYSTORE_CORE_H

#include <stddef.h>
#include <stdint.h>

namespace keystorecore {

enum Err : uint32_t {
  Ok = 0,
  ErrSelector = 1,
  ErrShape = 2,
  ErrArg = 3,
  ErrBounds = 4,
  ErrState = 5,
};

enum Selector : uint32_t {
  SelProbe = 0,
  SelGetLockState = 7,
  SelGetDeviceState = 0x11,
  SelGetExtendedDeviceState = 0x23,
};

// Lock-state word answered on selector 7.
// bit 2 = unlocked since boot (MKBDeviceUnlockedSinceBoot). All other
// bits zero = unlocked now, no passcode, no grace/backoff timeout.
static const uint64_t kLockStateUnlockedSinceBoot = 1ull << 2;

static const uint32_t kMaxStructOut = 0x1000;

struct MethodShape {
  uint32_t sel;
  uint32_t scalarIn;      // exact
  uint32_t scalarOutMin;  // minimum caller capacity
  uint32_t structIn;      // exact bytes
  uint32_t structOutMin;  // minimum caller capacity (0 = none expected)
};

static const MethodShape kMethods[] = {
  {SelProbe, 0, 0, 0, 0},
  {SelGetLockState, 1, 1, 0, 0},
  {SelGetDeviceState, 1, 0, 0, 1},
  {SelGetExtendedDeviceState, 1, 0, 0, 1},
};

struct Call {
  uint32_t sel;
  const uint64_t *in;
  uint32_t nIn;
  uint64_t *out;
  uint32_t *nOut;        // in: capacity, out: produced
  const void *st;
  uint32_t stBytes;
  void *so;              // structure output buffer (inline)
  uint32_t *soBytes;     // in: capacity, out: produced
};

// DER reply: SET { SEQUENCE { UTF8String "sls", INTEGER 0 },
//                  SEQUENCE { UTF8String "ss",  INTEGER 0 } }
// Zero values match the decoder's zero-fill default, so the answer is
// "unlocked, no passcode, no timeout" whichever struct slot a key maps to.
static const uint8_t kDeviceStateDer[] = {
  0x31, 0x13,
  0x30, 0x08, 0x0c, 0x03, 's', 'l', 's', 0x02, 0x01, 0x00,
  0x30, 0x07, 0x0c, 0x02, 's', 's', 0x02, 0x01, 0x00,
};

struct Stats {
  uint32_t calls;
  uint32_t rejected;
  uint32_t lockQueries;
  uint32_t stateQueries;
};

inline const MethodShape *findShape(uint32_t sel) {
  for (size_t i = 0; i < sizeof(kMethods) / sizeof(kMethods[0]); ++i)
    if (kMethods[i].sel == sel) return &kMethods[i];
  return 0;
}

inline uint32_t checkShape(const MethodShape &m, const Call &c) {
  if (c.nIn != m.scalarIn) return ErrShape;
  if (m.scalarIn && !c.in) return ErrArg;
  const uint32_t outCap = c.nOut ? *c.nOut : 0;
  if (outCap < m.scalarOutMin) return ErrShape;
  if (m.scalarOutMin && !c.out) return ErrArg;
  if (c.stBytes != m.structIn) return ErrShape;
  if (m.structOutMin) {
    if (!c.so || !c.soBytes) return ErrArg;
    if (*c.soBytes > kMaxStructOut) return ErrBounds;
  }
  return Ok;
}

inline uint32_t produce(const Call &c, Stats &s) {
  switch (c.sel) {
    case SelProbe:
      if (c.nOut) *c.nOut = 0;
      return Ok;
    case SelGetLockState:
      c.out[0] = kLockStateUnlockedSinceBoot;
      *c.nOut = 1;
      ++s.lockQueries;
      return Ok;
    case SelGetDeviceState:
    case SelGetExtendedDeviceState: {
      const uint32_t need = static_cast<uint32_t>(sizeof(kDeviceStateDer));
      if (*c.soBytes < need) return ErrBounds;
      uint8_t *dst = static_cast<uint8_t *>(c.so);
      for (uint32_t i = 0; i < need; ++i) dst[i] = kDeviceStateDer[i];
      *c.soBytes = need;
      if (c.nOut) *c.nOut = 0;
      ++s.stateQueries;
      return Ok;
    }
    default:
      return ErrSelector;
  }
}

inline uint32_t dispatch(Stats &s, const Call &c) {
  ++s.calls;
  const MethodShape *m = findShape(c.sel);
  uint32_t rc = m ? checkShape(*m, c) : static_cast<uint32_t>(ErrSelector);
  if (rc == Ok) rc = produce(c, s);
  if (rc != Ok) ++s.rejected;
  return rc;
}

}  // namespace keystorecore

#endif  // QCOM_KEYSTORE_CORE_H
