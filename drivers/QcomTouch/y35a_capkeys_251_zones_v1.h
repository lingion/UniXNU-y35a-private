// SPDX-License-Identifier: BSD-2-Clause-Patent
// y35a_capkeys_251_zones_v1.h — READ-ONLY MODEL of the five capacitive-key
// zones the PD1502 vendor DTB declares in its ts-virt-key string
// (dtb10.dts:6879, byte-identical to the binary FDT per the XINGCHI-P DTB10
// audit). Nothing in production includes this header: it exists so the
// geometry and the unknown-meaning flag are locked by a host contract test
// instead of being guessed into a key mapping.
//
// Order invariant (the string is positional):
//   [0] 139  MENU   cx=117 cy=1345 w=130 h=100   existing OS: Recents
//   [1] 251  ???    cx=228 cy=1345 w= 90 h=100   physical function UNKNOWN
//   [2] 172  HOME   cx=360 cy=1345 w=140 h=100
//   [3] 251  ???    cx=491 cy=1345 w= 90 h=100   physical function UNKNOWN
//   [4] 158  BACK   cx=603 cy=1345 w=130 h=100
//
// Linux input-event-codes.h defines no KEY_* name at code 251 (249..255 are
// reserved/unused), so the two 251 zones cannot be named from the code
// alone. They are recorded with dtbConfirmed=1 and verified=0: the vendor
// DTB declares them, their physical meaning on this board is not confirmed.
//
// Coordinates are the UNCLAMPED LCD-scaled space of
// y35a_vkey_home_hit_v2.h (scaleUnclamped), not raw ts space.
#ifndef Y35A_CAPKEYS_251_ZONES_V1_H
#define Y35A_CAPKEYS_251_ZONES_V1_H

#include <stdint.h>

#include "y35a_vkey_home_hit_v2.h"

namespace y35a_capkeys251 {

using y35a_vkey_v2::Rect;

constexpr unsigned kZoneCount = 5;
constexpr unsigned kNoZone = 0xffffffffu;

// dtbConfirmed: the vendor DTB declares this zone.
// verified: the physical function on this board has been confirmed by
// evidence (0 for every zone today; no hardware measurement exists).
struct Zone {
  uint32_t linuxCode;
  Rect rect;
  unsigned dtbConfirmed;
  unsigned verified;
};

constexpr Zone kZones[kZoneCount] = {
    {139u, {117, 1345, 65, 50}, 1u, 0u},
    {251u, {228, 1345, 45, 50}, 1u, 0u},
    {172u, {360, 1345, 70, 50}, 1u, 0u},
    {251u, {491, 1345, 45, 50}, 1u, 0u},
    {158u, {603, 1345, 65, 50}, 1u, 0u},
};

constexpr bool zoneContains(const Zone &z, unsigned x, unsigned y) {
  return y35a_vkey_v2::pointInRect(x, y, z.rect);
}

// Index of the zone containing (x, y) in unclamped LCD space, or kNoZone.
// Pure table lookup; assigns no key meaning.
constexpr unsigned zoneAt(unsigned x, unsigned y) {
  for (unsigned i = 0; i < kZoneCount; ++i) {
    if (zoneContains(kZones[i], x, y)) return i;
  }
  return kNoZone;
}

// A zone whose DTB declaration is real but whose physical meaning is not.
constexpr bool isUnknownMeaning(const Zone &z) {
  return z.dtbConfirmed == 1u && z.verified == 0u && z.linuxCode == 251u;
}

}  // namespace y35a_capkeys251

#endif  // Y35A_CAPKEYS_251_ZONES_V1_H
