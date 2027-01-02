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
  SelWrapKey = 0x0a,
  SelUnwrapKey = 0x0b,
  SelGetSystem = 0x0e,
  SelGetLockState = 7,
  SelGetDeviceState = 0x11,
  SelAssertHold = 0x1a,
  SelAssertDrop = 0x1b,
  SelStashLoad = 0x22,
  SelGetExtendedDeviceState = 0x23,
  SelAssertConsume = 0x61,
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

// Software wrap blob (selectors 0x0a / 0x0b): "Y35AAKS1" magic, class and
// ref scalars (8 bytes each, little-endian) = 40-byte header, then the
// 32-byte key XOR'd with a fixed device constant. Total 72 bytes.
static const uint32_t kWrapKeyBytes = 32;
static const uint32_t kWrapHeaderBytes = 40;
static const uint32_t kWrapBlobBytes = 72;
static const uint8_t kWrapMagic[8] = {'Y', '3', '5', 'A', 'A', 'K', 'S', '1'};
static const uint8_t kWrapDeviceConst[32] = {
  0x59, 0x33, 0x35, 0x41, 0x2d, 0x41, 0x4b, 0x53,
  0xa5, 0x5a, 0xc3, 0x3c, 0x96, 0x69, 0xf0, 0x0f,
  0x13, 0x37, 0xc0, 0xde, 0xba, 0xad, 0xf0, 0x0d,
  0x01, 0x23, 0x45, 0x67, 0x89, 0xab, 0xcd, 0xef,
};

// Static XOR with a compiled-in constant is not key protection: the wrap and
// unwrap selectors fail closed unless a host prototype build opts in explicitly.
#ifndef QCOM_KEYSTORE_ALLOW_STATIC_XOR_PROTOTYPE
#define QCOM_KEYSTORE_ALLOW_STATIC_XOR_PROTOTYPE 0
#endif

// Several selectors carry more than one shape; findShape picks by
// (sel, nIn, outCap):
//   SelGetSystem  nIn=0 / nIn=1
//   SelAssertDrop nIn=1 / nIn=2   (securityd _aks_assert_drop passes nIn=2,
//                                  live telemetry: rej sel=0x1b nIn=2 rc=2)
//   SelUnwrapKey  nIn=2 with scalarOut 1 or 0 (securityd _aks_unwrap_key
//                                  passes no scalarOut buffer: x6=x7=0, live
//                                  telemetry: rej sel=0xb nIn=2 st=72 so=72)
// SelWrapKey (0xa) always supplies &scalarOut/&nScalarOut, so it keeps one
// entry with scalarOutMin=1.
static const MethodShape kMethods[] = {
  {SelProbe, 0, 0, 0, 0},
  {SelWrapKey, 2, 1, 32, 72},
  {SelUnwrapKey, 2, 1, 72, 32},
  {SelUnwrapKey, 2, 0, 72, 32},
  {SelGetSystem, 0, 1, 0, 0},
  {SelGetSystem, 1, 1, 0, 0},
  {SelGetLockState, 1, 1, 0, 0},
  {SelGetDeviceState, 1, 0, 0, 1},
  {SelAssertHold, 3, 0, 0, 0},
  {SelAssertDrop, 1, 0, 0, 0},
  {SelAssertDrop, 2, 0, 0, 0},
  {SelStashLoad, 2, 1, 0, 0},
  {SelGetExtendedDeviceState, 1, 0, 0, 1},
  {SelAssertConsume, 1, 0, 0, 0},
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

// A selector may carry several shapes (SelGetSystem/SelAssertDrop: nIn
// variants; SelUnwrapKey: scalarOut 1 or 0). Prefer the entry whose scalarIn
// matches nIn AND whose scalarOutMin fits the caller's out capacity (entries
// are ordered most-demanding first); else the first entry whose scalarIn
// matches; else the first entry for the selector, so checkShape fails closed
// with ErrShape (not ErrSelector).
inline const MethodShape *findShape(uint32_t sel, uint32_t nIn, uint32_t outCap) {
  const MethodShape *first = 0;
  const MethodShape *inMatch = 0;
  for (size_t i = 0; i < sizeof(kMethods) / sizeof(kMethods[0]); ++i) {
    if (kMethods[i].sel != sel) continue;
    if (kMethods[i].scalarIn == nIn) {
      if (outCap >= kMethods[i].scalarOutMin) return &kMethods[i];
      if (!inMatch) inMatch = &kMethods[i];
    }
    if (!first) first = &kMethods[i];
  }
  return inMatch ? inMatch : first;
}

inline uint32_t checkShape(const MethodShape &m, const Call &c) {
  if (c.nIn != m.scalarIn) return ErrShape;
  if (m.scalarIn && !c.in) return ErrArg;
  const uint32_t outCap = c.nOut ? *c.nOut : 0;
  if (outCap < m.scalarOutMin) return ErrShape;
  if (m.scalarOutMin && !c.out) return ErrArg;
  if (c.stBytes != m.structIn) return ErrShape;
  if (m.structIn && !c.st) return ErrArg;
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
    case SelGetSystem:
    case SelStashLoad:
      c.out[0] = 0;
      *c.nOut = 1;
      return Ok;
    case SelAssertHold:
    case SelAssertDrop:
    case SelAssertConsume:
      return Ok;
    case SelWrapKey: {
#if !QCOM_KEYSTORE_ALLOW_STATIC_XOR_PROTOTYPE
      return ErrSelector;
#endif
      if (*c.soBytes < kWrapBlobBytes) return ErrBounds;
      const uint8_t *key = static_cast<const uint8_t *>(c.st);
      uint8_t *dst = static_cast<uint8_t *>(c.so);
      for (uint32_t i = 0; i < 8; ++i) dst[i] = kWrapMagic[i];
      for (uint32_t b = 0; b < 8; ++b) {
        dst[8 + b] = static_cast<uint8_t>((c.in[0] >> (8 * b)) & 0xff);
        dst[16 + b] = static_cast<uint8_t>((c.in[1] >> (8 * b)) & 0xff);
        dst[24 + b] = 0;
        dst[32 + b] = 0;
      }
      for (uint32_t i = 0; i < kWrapKeyBytes; ++i)
        dst[kWrapHeaderBytes + i] = static_cast<uint8_t>(key[i] ^ kWrapDeviceConst[i]);
      *c.soBytes = kWrapBlobBytes;
      c.out[0] = kWrapBlobBytes;
      *c.nOut = 1;
      return Ok;
    }
    case SelUnwrapKey: {
#if !QCOM_KEYSTORE_ALLOW_STATIC_XOR_PROTOTYPE
      return ErrSelector;
#endif
      if (*c.soBytes < kWrapKeyBytes) return ErrBounds;
      const uint8_t *blob = static_cast<const uint8_t *>(c.st);
      for (uint32_t i = 0; i < 8; ++i)
        if (blob[i] != kWrapMagic[i]) return ErrArg;
      uint8_t *dst = static_cast<uint8_t *>(c.so);
      for (uint32_t i = 0; i < kWrapKeyBytes; ++i)
        dst[i] = static_cast<uint8_t>(blob[kWrapHeaderBytes + i] ^ kWrapDeviceConst[i]);
      *c.soBytes = kWrapKeyBytes;
      // securityd passes no scalarOut for unwrap (x6=x7=0): only publish the
      // length when the caller gave capacity for it.
      if (c.nOut && *c.nOut >= 1 && c.out) {
        c.out[0] = kWrapKeyBytes;
        *c.nOut = 1;
      }
      return Ok;
    }
    default:
      return ErrSelector;
  }
}

inline uint32_t dispatch(Stats &s, const Call &c) {
  ++s.calls;
  const MethodShape *m = findShape(c.sel, c.nIn, c.nOut ? *c.nOut : 0);
  uint32_t rc = m ? checkShape(*m, c) : static_cast<uint32_t>(ErrSelector);
  if (rc == Ok) rc = produce(c, s);
  if (rc != Ok) ++s.rejected;
  return rc;
}

}  // namespace keystorecore

#endif  // QCOM_KEYSTORE_CORE_H
