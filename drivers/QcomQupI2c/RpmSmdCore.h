// SPDX-License-Identifier: BSD-2-Clause-Patent
// RpmSmdCore.h - MSM8916 RPM-over-SMD transport core (header-only, C++11, no
// IOKit). Layouts verified against the mainline msm8916 tree:
//   qcom_smd.c : smem_items[] = {13,14,338} and {266,138,202}; info item =
//                info_base + cid, fifo item = fifo_base + cid; the fifo item
//                holds tx|rx halves (fifo_size /= 2); info item size 2*40 B
//                is word-aligned, 2*20 B is byte-aligned, else unsupported.
//   smem.c     : v11 global heap (smem_header: proc_comm[4]x16, version[32],
//                initialized, free_offset, available, reserved, toc[512]x16);
//                v12 "$TOC" ptable at SMEM_SIZE - 0x1000, 28 B header
//                (magic, version, num_entries, reserved[5]) + 44 B entries
//                {offset,size,flags,host0:16,host1:16,cacheline,reserved[7]};
//                partition header 32 B (magic "$PRT", host0, host1, size,
//                free_uncached, free_cached, reserved[3]); private entries
//                {canary:16,item:16,size,pad_data:16,pad_hdr:16,reserved} (16 B)
//                next = e + 16 + pad_hdr + size.
//   smd-rpm.c  : header {service_type,length}, request {msg_id,flags,type,id,
//                data_len}, message {msg_type,length,msg_id|text} stacked.
//
// Safety contract: level-1 inspection is templated over a read-only accessor
// (read32 only). The RW state machine static_asserts write32 + writeDoorbell,
// so a read-only accessor cannot be handed to it (host suite pins the traits).
#ifndef Y35A_RPM_SMD_CORE_H
#define Y35A_RPM_SMD_CORE_H

#include <stddef.h>
#include <stdint.h>

namespace rpmsmd {

constexpr uint32_t SMEM_BASE = 0x86300000u;
constexpr uint32_t SMEM_SIZE = 0x100000u;
// Region 1 = "aux-mem1" = RPM Message RAM (dtb10.dts:5593 reg = <... 0x60000
// 0x8000 ...>, reg-names "aux-mem1"; mainline smem.c:566-581 matches a toc
// entry's aux_base against each region). On MSM8916 the SMD info/FIFO items of
// the RPM edge live here, and this RAM only tolerates aligned 32-bit accesses.
constexpr uint32_t AUX_MEM1_BASE = 0x00060000u;
constexpr uint32_t AUX_MEM1_SIZE = 0x8000u;
constexpr uint8_t REGION_SMEM = 0;  // SMEM_BASE (global heap / partitions)
constexpr uint8_t REGION_AUX1 = 1;  // AUX_MEM1_BASE (RPM Message RAM)
constexpr uint32_t APCS_IPC = 0x0b011008u;
constexpr uint32_t RPM_EDGE = 15u;
constexpr uint32_t SMD_HDR_BYTES = 20u;

constexpr uint32_t RPM_SERVICE_REQ = 0x00716572u;  // "req\0"
constexpr uint32_t TYPE_LDOA = 0x616f646cu;        // "ldoa"
constexpr uint32_t LDO_ID = 16u;
constexpr uint32_t LDO_L3_ID = 3u;
constexpr uint32_t KEY_SWEN = 0x6e657773u;    // "swen"
constexpr uint32_t KEY_UV = 0x00007675u;      // "uv" (lowercase)
constexpr uint32_t KEY_CORNER = 0x6e726f63u;  // "corn" (RPM voltage corner)
constexpr uint32_t TARGET_UV = 2850000u;      // 2.85 V == 0x002B7CD0 (LE d0 7c 2b 00)
constexpr uint32_t L3_TARGET_UV = 1287500u;   // 1.2875 V == 0x0013A54C (dtb10 ldoa3 max)
constexpr uint32_t MSG_ID = 0x2367736du;      // "msg#"
constexpr uint32_t MSG_ERR = 0x00727265u;     // "err\0"

// 8 (rpm header) + 20 (request) + 24 (two key/len/value triples) = 52.
constexpr uint32_t REQ_PAYLOAD_BYTES = 52u;
constexpr uint32_t REQ_FIFO_BYTES = SMD_HDR_BYTES + REQ_PAYLOAD_BYTES;  // 72
// 8 (rpm header) + 20 (request) + 12 (one key/len/value triple) = 40.
constexpr uint32_t REQ_CORNER_PAYLOAD_BYTES = 40u;

inline const char *channelName() { return "rpm_requests"; }

// SMEM v11 / v12 geometry.
constexpr uint32_t kVersionOff = 64u;  // after proc_comm[4] x 16 B
constexpr uint32_t kVersionSbl = 7u;   // SMEM_MASTER_SBL_VERSION_INDEX
constexpr uint32_t kInitializedOff = kVersionOff + 32u * 4u;  // 192
constexpr uint32_t kTocOff = kInitializedOff + 16u;           // 208
constexpr uint32_t kTocEntries = 512u;
constexpr uint32_t kTocEntryBytes = 16u;
constexpr uint32_t kAuxBaseMask = 0xfffffffcu;
constexpr uint32_t kPtableBytes = 0x1000u;
constexpr uint32_t kPtableHdrBytes = 28u;
constexpr uint32_t kPtableEntryBytes = 44u;
constexpr uint32_t kPtableMagic = 0x434f5424u;  // "$TOC"
constexpr uint32_t kPartMagic = 0x54525024u;    // "$PRT"
constexpr uint32_t kPartHdrBytes = 32u;
constexpr uint32_t kEntryHdrBytes = 16u;
constexpr uint32_t kEntryCanary = 0xa5a5u;
constexpr uint32_t kHostGlobal = 0xfffeu;
constexpr uint32_t kHostApps = 0u;
constexpr uint32_t kHostCount = 25u;  // mainline SMEM_HOST_COUNT
// QCOM_SMEM_HOST_ANY (-1): mainline's RPM edge has no qcom,remote-pid, so it
// skips the private partition and uses the global one / legacy toc.
constexpr uint32_t kHostAny = 0xffffffffu;

// SMD allocation table (struct qcom_smd_alloc_entry, packed, 32 B).
constexpr uint32_t kAllocEntryBytes = 32u;
constexpr uint32_t kAllocTblEntries = 64u;
constexpr uint32_t kFlagsEdgeMask = 0xffu;
constexpr uint32_t kFlagStream = 1u << 8;
constexpr uint32_t kFlagPacket = 1u << 9;  // SMD_CHANNEL_FLAGS_PACKET
constexpr uint32_t kInfoByteBytes = 20u;  // sizeof(smd_channel_info)
constexpr uint32_t kInfoWordBytes = 44u;  // sizeof(smd_channel_info_word): 11 x u32

struct EdgeTable {
  uint32_t alloc, info, fifo;
};
inline EdgeTable edgeTable(unsigned t) {
  return t == 0 ? EdgeTable{13u, 14u, 338u} : EdgeTable{266u, 138u, 202u};
}

enum State : uint32_t {
  ST_CLOSED = 0, ST_OPENING = 1, ST_OPENED = 2, ST_FLUSHING = 3,
  ST_CLOSING = 4, ST_RESET = 5, ST_RESET_OPENING = 6
};

enum Err : unsigned {
  OK = 0, E_BOUNDS = 1, E_VERSION = 2, E_LAYOUT = 3, E_NOT_FOUND = 4,
  E_INFO_SIZE = 5, E_FIFO_SMALL = 6, E_STATE = 7, E_TIMEOUT = 8,
  E_REMOTE_ERR = 9, E_ARG = 10, E_NO_SPACE = 11, E_PROTO = 12
};

enum Layout : unsigned { LAYOUT_NONE = 0, LAYOUT_V11 = 11, LAYOUT_V12 = 12 };

// ---- little-endian helpers ---------------------------------------------------
inline uint32_t ld32(const uint8_t *p) {
  return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) |
         (uint32_t(p[3]) << 24);
}
inline void st32(uint8_t *p, uint32_t v) {
  p[0] = uint8_t(v);
  p[1] = uint8_t(v >> 8);
  p[2] = uint8_t(v >> 16);
  p[3] = uint8_t(v >> 24);
}

// ---- accessor traits ---------------------------------------------------------
// A writable accessor provides write32(off, v) (single window, region 0) and/or
// write32(region, off, v) (multi-region). A read-only accessor provides neither.
template <class T> struct CanWrite {
  template <class U>
  static auto test(int)
      -> decltype(static_cast<void>(static_cast<U *>(nullptr)->write32(0u, 0u)), char());
  template <class U> static long test(...);
  template <class U>
  static auto test2(int)
      -> decltype(static_cast<void>(static_cast<U *>(nullptr)->write32(uint8_t(0), 0u, 0u)), char());
  template <class U> static long test2(...);
  static constexpr bool value =
      sizeof(test<T>(0)) == sizeof(char) || sizeof(test2<T>(0)) == sizeof(char);
};
template <class T> struct CanRing {
  template <class U>
  static auto test(int)
      -> decltype(static_cast<void>(static_cast<U *>(nullptr)->writeDoorbell(0u)), char());
  template <class U> static long test(...);
  static constexpr bool value = sizeof(test<T>(0)) == sizeof(char);
};

// Region 0 only (SMEM_BASE window). Deliberately NOT used for region 1.
inline bool inSmem(uint32_t off, uint32_t len) {
  return len <= SMEM_SIZE && off <= SMEM_SIZE - len;
}
// Region 1 only (aux-mem1 / RPM Message RAM window).
inline bool inAux1(uint32_t off, uint32_t len) {
  return len <= AUX_MEM1_SIZE && off <= AUX_MEM1_SIZE - len;
}
inline bool inRegion(unsigned region, uint32_t off, uint32_t len) {
  return region == REGION_SMEM ? inSmem(off, len)
                               : (region == REGION_AUX1 && inAux1(off, len));
}

// ---- region-aware accessor dispatch --------------------------------------------
// A multi-region accessor provides read32(region, off) [+ write32(region, off, v)].
// A legacy single-window accessor provides read32(off) [+ write32(off, v)] and
// can only address region 0. Every access to a region-1 offset is a single
// aligned 32-bit load/store through these helpers: there is no byte, halfword or
// memcpy path to RPM Message RAM anywhere in this header.
template <class T> struct HasRegionRead {
  template <class U>
  static auto test(int) -> decltype(static_cast<void>(static_cast<const U *>(nullptr)->read32(uint8_t(0), 0u)), char());
  template <class U> static long test(...);
  static constexpr bool value = sizeof(test<T>(0)) == sizeof(char);
};
template <class T> struct HasRegionWrite {
  template <class U>
  static auto test(int) -> decltype(static_cast<void>(static_cast<const U *>(nullptr)->write32(uint8_t(0), 0u, 0u)), char());
  template <class U> static long test(...);
  static constexpr bool value = sizeof(test<T>(0)) == sizeof(char);
};
// Counting accessors (the test fakes) have non-const members, so the traits
// above are evaluated on the *non-const* pointer form as well.
template <class T> struct HasRegionReadNC {
  template <class U>
  static auto test(int) -> decltype(static_cast<void>(static_cast<U *>(nullptr)->read32(uint8_t(0), 0u)), char());
  template <class U> static long test(...);
  static constexpr bool value = sizeof(test<T>(0)) == sizeof(char);
};
template <class T> struct HasRegionWriteNC {
  template <class U>
  static auto test(int) -> decltype(static_cast<void>(static_cast<U *>(nullptr)->write32(uint8_t(0), 0u, 0u)), char());
  template <class U> static long test(...);
  static constexpr bool value = sizeof(test<T>(0)) == sizeof(char);
};
template <class T> struct IsRegionAware {
  static constexpr bool value = HasRegionRead<T>::value || HasRegionReadNC<T>::value;
};
template <class T> struct IsRegionWritable {
  static constexpr bool value = HasRegionWrite<T>::value || HasRegionWriteNC<T>::value;
};

template <class M, bool Aware> struct RdDispatch {
  // Legacy single-window accessor: only region 0 exists. A region-1 request can
  // never reach here (callers bound-check with inRegion first and a legacy
  // accessor never produces a region-1 item), but fail closed anyway.
  static uint32_t go(M &m, uint8_t region, uint32_t off) {
    return region == REGION_SMEM ? m.read32(off) : 0u;
  }
};
template <class M> struct RdDispatch<M, true> {
  static uint32_t go(M &m, uint8_t region, uint32_t off) { return m.read32(region, off); }
};
template <class M, bool Aware> struct WrDispatch {
  static void go(M &m, uint8_t region, uint32_t off, uint32_t v) {
    if (region == REGION_SMEM) m.write32(off, v);
  }
};
template <class M> struct WrDispatch<M, true> {
  static void go(M &m, uint8_t region, uint32_t off, uint32_t v) { m.write32(region, off, v); }
};

// Unchecked word load/store at (region, off); callers bound-check first.
template <class M> inline uint32_t mrd(M &m, uint8_t region, uint32_t off) {
  return RdDispatch<M, IsRegionAware<M>::value>::go(m, region, off);
}
template <class M> inline void mwr(M &m, uint8_t region, uint32_t off, uint32_t v) {
  WrDispatch<M, IsRegionWritable<M>::value>::go(m, region, off, v);
}

// Bounds-checked LE word read at a 4-byte aligned region-relative offset. M is
// deduced so both a const read-only view and a mutable RW accessor (whose
// read32 may count or order accesses) are accepted; only read32 is ever used.
template <class M> inline bool rd32r(M &m, uint8_t region, uint32_t off, uint32_t *out) {
  if ((off & 3u) != 0u || !inRegion(region, off, 4u)) return false;
  *out = mrd(m, region, off);
  return true;
}
// Region-0 (SMEM) convenience form used by all the SMEM-table walkers.
template <class M> inline bool rd32(M &m, uint32_t off, uint32_t *out) {
  return rd32r(m, REGION_SMEM, off, out);
}

struct Item {
  uint32_t off = 0;
  uint32_t size = 0;
  uint8_t region = 0;  // 0 = SMEM_BASE, 1 = AUX_MEM1_BASE
};

struct ChannelView {
  unsigned err = E_NOT_FOUND;
  unsigned layout = LAYOUT_NONE;
  unsigned table = 0;
  uint32_t sblVersion = 0;
  uint32_t cid = 0;
  uint32_t flags = 0;
  bool wordAligned = false;
  uint32_t infoOff = 0, infoSize = 0;
  uint32_t fifoOff = 0, fifoSize = 0;  // fifoSize = size of ONE half
  uint8_t infoRegion = 0, fifoRegion = 0;  // 0 = SMEM_BASE, 1 = AUX_MEM1_BASE
  uint32_t txOff = 0, rxOff = 0;
  uint32_t stride = 0;  // sizeof one smd_channel_info{,_word}
  uint32_t txInfoOff = 0, rxInfoOff = 0;
  uint32_t txState = 0, txHead = 0, txTail = 0;
  uint32_t rxState = 0, rxHead = 0, rxTail = 0;
};

// ---- SMEM item lookup (read-only) --------------------------------------------
template <class M> unsigned lookupV11(const M &m, uint32_t item, Item *out) {
  if (item >= kTocEntries) return E_ARG;
  const uint32_t e = kTocOff + item * kTocEntryBytes;
  uint32_t alloc = 0, off = 0, size = 0, aux = 0;
  if (!rd32(m, e, &alloc) || !rd32(m, e + 4u, &off) || !rd32(m, e + 8u, &size) ||
      !rd32(m, e + 12u, &aux))
    return E_BOUNDS;
  if (alloc == 0u) return E_NOT_FOUND;
  const uint32_t base = aux & kAuxBaseMask;
  // smem.c:566-581: a toc entry belongs to the region whose aux_base matches
  // (or to region 0 when aux_base is 0). Region 0 = SMEM_BASE window, region 1 =
  // AUX_MEM1_BASE window (RPM Message RAM). Anything else is not mapped.
  uint8_t region = REGION_SMEM;
  if (base == 0u || base == SMEM_BASE) region = REGION_SMEM;
  else if (base == AUX_MEM1_BASE) region = REGION_AUX1;
  else return E_BOUNDS;
  if (size == 0u) return E_BOUNDS;
  if (region == REGION_SMEM ? !inSmem(off, size) : !inAux1(off, size)) return E_BOUNDS;
  out->off = off;
  out->size = size;
  out->region = region;
  return OK;
}

// Partition a lookup runs in. `cacheline` is the $TOC entry field at +16.
struct Part {
  uint32_t off = 0;
  uint32_t size = 0;
  uint32_t cacheline = 0;
};

inline uint32_t alignUp(uint32_t v, uint32_t a) {
  return a == 0u ? v : (v + a - 1u) / a * a;  // callers bound v and a (<= 0x1000)
}

// Locate the partition qcom_smem_get() would use. A real remoteHost selects the
// private APPS<->remote partition first; kHostAny (or no private partition)
// falls back to the global 0xfffe/0xfffe one (mainline smem.c:689-711).
template <class M>
unsigned findPartition(const M &m, uint32_t remoteHost, Part *out) {
  const uint32_t pt = SMEM_SIZE - kPtableBytes;
  uint32_t magic = 0, ver = 0, num = 0;
  if (!rd32(m, pt, &magic) || !rd32(m, pt + 4u, &ver) || !rd32(m, pt + 8u, &num))
    return E_BOUNDS;
  if (magic != kPtableMagic) return E_LAYOUT;
  if (ver != 1u) return E_VERSION;
  if (num > (kPtableBytes - kPtableHdrBytes) / kPtableEntryBytes) return E_BOUNDS;
  const bool wantPriv = remoteHost != kHostAny && remoteHost < kHostCount;
  bool havePriv = false, haveGlobal = false;
  Part priv, glob;
  for (uint32_t i = 0; i < num; ++i) {
    const uint32_t e = pt + kPtableHdrBytes + i * kPtableEntryBytes;
    uint32_t eoff = 0, esize = 0, hosts = 0, cl = 0;
    if (!rd32(m, e, &eoff) || !rd32(m, e + 4u, &esize) || !rd32(m, e + 12u, &hosts) ||
        !rd32(m, e + 16u, &cl))
      return E_BOUNDS;
    if (eoff == 0u || esize == 0u) continue;
    const uint32_t h0 = hosts & 0xffffu, h1 = hosts >> 16;
    const bool isPriv = wantPriv && ((h0 == kHostApps && h1 == remoteHost) ||
                                     (h1 == kHostApps && h0 == remoteHost));
    const bool isGlob = h0 == kHostGlobal && h1 == kHostGlobal;
    if (!isPriv && !isGlob) continue;
    if (!inSmem(eoff, esize) || esize < kPartHdrBytes) return E_BOUNDS;
    if (cl > kPtableBytes) return E_BOUNDS;
    if (isPriv && !havePriv) { priv.off = eoff; priv.size = esize; priv.cacheline = cl; havePriv = true; }
    if (isGlob && !haveGlobal) { glob.off = eoff; glob.size = esize; glob.cacheline = cl; haveGlobal = true; }
  }
  if (havePriv) { *out = priv; return OK; }
  if (haveGlobal) { *out = glob; return OK; }
  return E_NOT_FOUND;
}

// Search one partition: forward uncached list first, then the backward cached
// list, exactly as smem.c get_private (lines 598-675).
template <class M>
unsigned lookupV12(const M &m, uint32_t item, uint32_t remoteHost, Item *out) {
  Part p;
  unsigned e = findPartition(m, remoteHost, &p);
  if (e != OK) return e;
  const uint32_t poff = p.off, psize = p.size;
  uint32_t pmagic = 0, freeUncached = 0, freeCached = 0, partSize = 0;
  if (!rd32(m, poff, &pmagic) || !rd32(m, poff + 12u, &partSize) ||
      !rd32(m, poff + 16u, &freeUncached) || !rd32(m, poff + 20u, &freeCached))
    return E_BOUNDS;
  if (pmagic != kPartMagic) return E_LAYOUT;
  if (freeUncached < kPartHdrBytes || freeUncached > psize) return E_BOUNDS;
  uint32_t cur = kPartHdrBytes;
  for (unsigned guard = 0; cur < freeUncached && guard < 4096u; ++guard) {
    if (freeUncached - cur < kEntryHdrBytes) return E_BOUNDS;
    uint32_t w0 = 0, esize = 0, pads = 0;
    if (!rd32(m, poff + cur, &w0) || !rd32(m, poff + cur + 4u, &esize) ||
        !rd32(m, poff + cur + 8u, &pads))
      return E_BOUNDS;
    if ((w0 & 0xffffu) != kEntryCanary) return E_LAYOUT;
    const uint32_t padData = pads & 0xffffu, padHdr = pads >> 16;
    if (esize > psize || padData > esize) return E_BOUNDS;
    if (((w0 >> 16) & 0xffffu) == item) {
      const uint32_t payload = poff + cur + kEntryHdrBytes + padHdr;
      const uint32_t real = esize - padData;
      if (real == 0u || !inSmem(payload, real) || payload + real > poff + psize)
        return E_BOUNDS;
      out->off = payload;
      out->size = real;
      out->region = REGION_SMEM;
      return OK;
    }
    const uint32_t adv = kEntryHdrBytes + padHdr + esize;
    if (adv > freeUncached - cur) return E_BOUNDS;
    cur += adv;
  }
  // Not in the uncached list: walk the cached list backwards from the end of
  // the partition, exactly as smem.c get_private():
  //   e = base + phdr->size - ALIGN(16, cacheline); while (e > base + free_cached)
  //   payload = e - e->size; next = e - e->size - ALIGN(16, cacheline).
  const uint32_t step = alignUp(kEntryHdrBytes, p.cacheline);
  if (partSize == 0u || partSize > psize) return E_BOUNDS;
  if (step < kEntryHdrBytes || step > partSize) return E_BOUNDS;
  if (freeCached > partSize) return E_BOUNDS;
  uint32_t rel = partSize - step;  // entry offset relative to the partition base
  for (unsigned guard = 0; rel > freeCached && guard < 4096u; ++guard) {
    uint32_t w0 = 0, esize = 0, pads = 0;
    if (!inSmem(poff + rel, kEntryHdrBytes)) return E_BOUNDS;
    if (!rd32(m, poff + rel, &w0) || !rd32(m, poff + rel + 4u, &esize) ||
        !rd32(m, poff + rel + 8u, &pads))
      return E_BOUNDS;
    if ((w0 & 0xffffu) != kEntryCanary) return E_LAYOUT;
    const uint32_t padData = pads & 0xffffu;
    if (esize > psize || padData > esize) return E_BOUNDS;
    if (esize > rel) return E_BOUNDS;  // payload would start before the partition
    if (((w0 >> 16) & 0xffffu) == item) {
      const uint32_t real = esize - padData;
      const uint32_t payload = poff + rel - esize;
      if (real == 0u || !inSmem(payload, real)) return E_BOUNDS;
      out->off = payload;
      out->size = real;
      out->region = REGION_SMEM;
      return OK;
    }
    if (esize + step > rel) return E_BOUNDS;
    rel -= esize + step;
  }
  return E_NOT_FOUND;
}

// qcom_smem_get() three-way ladder (smem.c:689-711):
//   1) private APPS<->remoteHost partition  (only for a real host id)
//   2) global 0xfffe/0xfffe partition       (uncached + cached walks)
//   3) legacy smem_header.toc[item]         (also when a $TOC exists: the
//      sbl_ver=0x000B0000 hybrid layout keeps a live legacy heap header)
// Steps 1+2 are one findPartition() call (private wins, global is the fallback).
// Hard errors (E_BOUNDS/E_LAYOUT/E_VERSION) fail immediately.
template <class M>
unsigned lookupItem(const M &m, uint32_t item, uint32_t remoteHost, Item *out,
                    unsigned *layout) {
  uint32_t magic = 0;
  if (!rd32(m, SMEM_SIZE - kPtableBytes, &magic)) return E_BOUNDS;
  if (magic == kPtableMagic) {
    *layout = LAYOUT_V12;
    const unsigned e = lookupV12(m, item, remoteHost, out);
    if (e != E_NOT_FOUND) return e;
    // Step 3: legacy toc, only when it actually has this item allocated.
    uint32_t alloc = 0;
    if (item >= kTocEntries) return E_NOT_FOUND;
    if (!rd32(m, kTocOff + item * kTocEntryBytes, &alloc)) return E_BOUNDS;
    if (alloc == 0u) return E_NOT_FOUND;
    return lookupV11(m, item, out);
  }
  uint32_t init = 0;
  if (!rd32(m, kInitializedOff, &init)) return E_BOUNDS;
  if (init != 1u) { *layout = LAYOUT_NONE; return E_LAYOUT; }
  *layout = LAYOUT_V11;
  return lookupV11(m, item, out);
}

// ---- channel info field offsets ------------------------------------------------
// byte-aligned: state@0, fDSR@4 fCTS@5 fCD@6 fRI@7 fHEAD@8 fTAIL@9 fSTATE@10
//               fBLOCKREADINTR@11, tail@12, head@16 (stride 20)
// word-aligned: state@0, fDSR@4 fCTS@8 fCD@12 fRI@16 fHEAD@20 fTAIL@24
//               fSTATE@28 fBLOCKREADINTR@32, tail@36... head@... computed below
enum Flag : unsigned { F_DSR = 0, F_CTS, F_CD, F_RI, F_HEAD, F_TAIL, F_STATE, F_BLOCKREAD };

inline uint32_t tailOff(uint32_t stride) { return stride - 8u; }
inline uint32_t headOff(uint32_t stride) { return stride - 4u; }

template <class M>
inline bool nameEq(const M &m, uint32_t off, const char *want) {
  for (unsigned i = 0; i < 20u; ++i) {
    uint32_t w = 0;
    if (!rd32(m, off + (i & ~3u), &w)) return false;
    const uint8_t b = uint8_t(w >> (8u * (i & 3u)));
    if (b != uint8_t(want[i])) return false;
    if (want[i] == '\0') return true;
  }
  return want[20] == '\0';
}

// Read-only channel discovery for `name` on `edge`.
template <class M>
ChannelView findChannel(const M &m, const char *name, uint32_t edge, uint32_t remoteHost) {
  ChannelView v;
  uint32_t sv = 0;
  if (rd32(m, kVersionOff + kVersionSbl * 4u, &sv)) v.sblVersion = sv;
  for (unsigned t = 0; t < 2u; ++t) {
    const EdgeTable tb = edgeTable(t);
    Item alloc;
    unsigned layout = LAYOUT_NONE;
    v.table = t;  // table under test (stays on the failing table)
    unsigned e = lookupItem(m, tb.alloc, remoteHost, &alloc, &layout);
    v.layout = layout;
    if (e == E_BOUNDS || e == E_LAYOUT || e == E_VERSION) { v.err = e; return v; }
    if (e != OK) continue;
    // The SMD alloc table is parsed through the region-0 walkers only.
    if (alloc.region != REGION_SMEM) { v.err = E_BOUNDS; return v; }
    const uint32_t n = alloc.size / kAllocEntryBytes;
    for (uint32_t i = 0; i < n && i < kAllocTblEntries; ++i) {
      const uint32_t eo = alloc.off + i * kAllocEntryBytes;
      if (!inSmem(eo, kAllocEntryBytes)) { v.err = E_BOUNDS; return v; }
      uint32_t cid = 0, flags = 0, ref = 0, first = 0;
      if (!rd32(m, eo, &first) || !rd32(m, eo + 20u, &cid) ||
          !rd32(m, eo + 24u, &flags) || !rd32(m, eo + 28u, &ref))
        { v.err = E_BOUNDS; return v; }
      if (ref == 0u || (first & 0xffu) == 0u) continue;
      if ((flags & kFlagsEdgeMask) != edge) continue;
      // qcom_smd.c:1236 requires PACKET; keep tolerating legacy entries with
      // neither bit set (stream bit clear), reject pure stream channels.
      if (!((flags & kFlagPacket) != 0u || (flags & kFlagStream) == 0u)) continue;
      if (!nameEq(m, eo, name)) continue;
      Item info, fifo;
      unsigned l2 = LAYOUT_NONE;
      e = lookupItem(m, tb.info + cid, remoteHost, &info, &l2);
      if (e != OK) { v.err = e; return v; }
      e = lookupItem(m, tb.fifo + cid, remoteHost, &fifo, &l2);
      if (e != OK) { v.err = e; return v; }
      // 88 B pair is the mainline word-aligned layout; 80 B is tolerated as a
      // word-aligned variant (the stride then follows size / 2).
      if (info.size == 2u * kInfoWordBytes || info.size == 80u) v.wordAligned = true;
      else if (info.size == 2u * kInfoByteBytes) v.wordAligned = false;
      else { v.err = E_INFO_SIZE; return v; }
      v.stride = v.wordAligned ? info.size / 2u : kInfoByteBytes;
      v.table = t;
      v.cid = cid;
      v.flags = flags;
      v.infoOff = info.off;
      v.infoSize = info.size;
      v.infoRegion = info.region;
      v.fifoOff = fifo.off;
      v.fifoSize = fifo.size / 2u;
      v.fifoRegion = fifo.region;
      v.txOff = fifo.off;
      v.rxOff = fifo.off + v.fifoSize;
      v.txInfoOff = info.off;
      v.rxInfoOff = info.off + v.stride;
      const uint32_t ta = tailOff(v.stride), ha = headOff(v.stride);
      const uint8_t ir = v.infoRegion;
      if (!rd32r(m, ir, v.txInfoOff, &v.txState) || !rd32r(m, ir, v.txInfoOff + ta, &v.txTail) ||
          !rd32r(m, ir, v.txInfoOff + ha, &v.txHead) || !rd32r(m, ir, v.rxInfoOff, &v.rxState) ||
          !rd32r(m, ir, v.rxInfoOff + ta, &v.rxTail) || !rd32r(m, ir, v.rxInfoOff + ha, &v.rxHead))
        { v.err = E_BOUNDS; return v; }
      v.err = OK;
      return v;
    }
  }
  return v;
}

// ---- wire format -----------------------------------------------------------------
inline size_t buildLdoaRequest(uint8_t *buf, size_t cap, uint32_t msgId, uint32_t id,
                               bool enable, uint32_t uV) {
  if (buf == nullptr || cap < REQ_PAYLOAD_BYTES) return 0;
  st32(buf + 0, RPM_SERVICE_REQ);
  st32(buf + 4, 20u + 24u);  // qcom_rpm_header.length = request + payload
  st32(buf + 8, msgId);
  st32(buf + 12, 0u);  // flags: active set
  st32(buf + 16, TYPE_LDOA);
  st32(buf + 20, id);
  st32(buf + 24, 24u);  // data_len
  st32(buf + 28, KEY_SWEN);
  st32(buf + 32, 4u);
  st32(buf + 36, enable ? 1u : 0u);
  st32(buf + 40, KEY_UV);
  st32(buf + 44, 4u);
  st32(buf + 48, uV);
  return REQ_PAYLOAD_BYTES;
}

inline size_t buildLdoaCornerRequest(uint8_t *buf, size_t cap, uint32_t msgId, uint32_t id,
                                     uint32_t corner) {
  if (buf == nullptr || cap < REQ_CORNER_PAYLOAD_BYTES) return 0;
  st32(buf + 0, RPM_SERVICE_REQ);
  st32(buf + 4, 20u + 12u);  // qcom_rpm_header.length = request + 1 triple
  st32(buf + 8, msgId);
  st32(buf + 12, 0u);  // flags: active set
  st32(buf + 16, TYPE_LDOA);
  st32(buf + 20, id);
  st32(buf + 24, 12u);  // data_len
  st32(buf + 28, KEY_CORNER);
  st32(buf + 32, 4u);
  st32(buf + 36, corner);
  return REQ_CORNER_PAYLOAD_BYTES;
}

struct Ack {
  bool ok = false;
  bool err = false;
  bool malformed = false;
  uint32_t msgId = 0;
};

// Walk stacked qcom_rpm_message records: msg_type, length (payload bytes after
// the 8 B header), payload; next = align4(cur + 8 + length).
inline Ack parseAck(const uint8_t *buf, size_t len) {
  Ack a;
  if (buf == nullptr || len < 16u) { a.malformed = true; return a; }
  if (ld32(buf) != RPM_SERVICE_REQ) { a.malformed = true; return a; }
  const uint32_t hl = ld32(buf + 4);
  if (hl > len - 8u) { a.malformed = true; return a; }
  size_t cur = 8u;
  const size_t end = 8u + size_t(hl);
  bool sawAny = false;
  for (unsigned guard = 0; cur + 8u <= end && guard < 64u; ++guard) {
    const uint32_t type = ld32(buf + cur), ml = ld32(buf + cur + 4);
    if (ml > end - cur - 8u) { a.malformed = true; return a; }
    sawAny = true;
    if (type == MSG_ERR) a.err = true;
    else if (type == MSG_ID && ml >= 4u) a.msgId = ld32(buf + cur + 8);
    cur += 8u + size_t(ml);
    cur = (cur + 3u) & ~size_t(3u);
  }
  if (!sawAny) a.malformed = true;
  a.ok = sawAny && !a.err && !a.malformed;
  return a;
}

// ---- RW state machine ----------------------------------------------------------
struct Handshake {
  unsigned err = OK;
  uint32_t txFinal = 0, rxFinal = 0;
  unsigned doorbells = 0;
  bool alreadyOpen = false;
};

constexpr unsigned kHandshakePolls = 2000u;
constexpr unsigned kAckPolls = 5000u;

// M: read32/write32. D: writeDoorbell(v), barrier() [dsb st], pollDelay().
template <class M, class D> class Session {
  static_assert(CanWrite<M>::value, "Session requires a writable SMEM accessor");
  static_assert(CanRing<D>::value, "Session requires a doorbell with writeDoorbell()");

 public:
  Session(M &mem, D &db, const ChannelView &cv) : m_(mem), d_(db), c_(cv) {}

  unsigned feasible() const {
    if (c_.err != OK) return c_.err;
    // mainline masks with fifo_size - 1 only for power-of-two rings; require it.
    if (c_.fifoSize < REQ_FIFO_BYTES + 8u || (c_.fifoSize & (c_.fifoSize - 1u)) != 0u)
      return E_FIFO_SMALL;
    if (!inRegion(c_.fifoRegion, c_.txOff, c_.fifoSize) ||
        !inRegion(c_.fifoRegion, c_.rxOff, c_.fifoSize))
      return E_BOUNDS;
    // Every info word we will touch must be inside its region (and aligned).
    if (c_.stride < 12u || (c_.stride & 3u) != 0u || (c_.infoOff & 3u) != 0u ||
        (c_.fifoOff & 3u) != 0u)
      return E_BOUNDS;
    if (!inRegion(c_.infoRegion, c_.infoOff, c_.stride * 2u)) return E_BOUNDS;
    uint32_t s = 0;
    if (!rd32r(m_, c_.infoRegion, c_.rxInfoOff, &s)) return E_BOUNDS;
    if (s > ST_RESET_OPENING) return E_STATE;
    return OK;
  }

  // qcom_smd_open(): reset our half, OPENING, wait remote, OPENED, wait remote.
  Handshake open() {
    Handshake h;
    h.err = feasible();
    if (h.err != OK) return h;
    uint32_t rs = ird(c_.rxInfoOff);
    h.alreadyOpen = rs == ST_OPENED;
    reset(h);
    setState(ST_OPENING, h);
    if (!waitRemote(ST_OPENING, true)) { h.err = E_TIMEOUT; h.rxFinal = ird(c_.rxInfoOff); return h; }
    setState(ST_OPENED, h);
    if (!waitRemote(ST_OPENED, false)) h.err = E_TIMEOUT;
    h.rxFinal = ird(c_.rxInfoOff);
    return h;
  }

  // One SMD packet: header(20) + payload. Wraparound-safe, tail-aware.
  unsigned send(const uint8_t *payload, size_t len) {
    if (payload == nullptr || len == 0u || len > 64u || (len & 3u) != 0u) return E_ARG;
    const uint32_t total = SMD_HDR_BYTES + uint32_t(len);
    if (total >= c_.fifoSize) return E_NO_SPACE;
    const uint32_t mask = c_.fifoSize - 1u;
    const uint32_t ha = headOff(c_.stride), ta = tailOff(c_.stride);
    uint32_t head = 0, tail = 0;
    if (!rd32r(m_, c_.infoRegion, c_.txInfoOff + ha, &head) ||
        !rd32r(m_, c_.infoRegion, c_.txInfoOff + ta, &tail))
      return E_BOUNDS;
    head &= mask;
    tail &= mask;
    if (((tail - head - 1u) & mask) < total) return E_NO_SPACE;
    uint8_t pkt[SMD_HDR_BYTES + 64u];
    st32(pkt, uint32_t(len));
    for (unsigned i = 4; i < SMD_HDR_BYTES; ++i) pkt[i] = 0;
    for (size_t i = 0; i < len; ++i) pkt[SMD_HDR_BYTES + i] = payload[i];
    uint32_t pos = head;
    for (uint32_t i = 0; i < total; i += 4u) {
      fwr(c_.txOff + pos, ld32(pkt + i));
      pos = (pos + 4u) & mask;
    }
    d_.barrier();
    iwr(c_.txInfoOff + ha, pos);  // publish head
    setFlag(F_TAIL, 0u);
    setFlag(F_HEAD, 1u);
    d_.barrier();  // dsb st before the doorbell
    d_.writeDoorbell(1u);
    return OK;
  }

  // Wait for one packet on the rx ring and copy its payload out. Bounded.
  unsigned recv(uint8_t *out, size_t cap, size_t *got) {
    *got = 0;
    const uint32_t mask = c_.fifoSize - 1u;
    const uint32_t ha = headOff(c_.stride), ta = tailOff(c_.stride);
    for (unsigned p = 0; p < kAckPolls; ++p) {
      uint32_t head = 0, tail = 0;
      if (!rd32r(m_, c_.infoRegion, c_.rxInfoOff + ha, &head) ||
          !rd32r(m_, c_.infoRegion, c_.rxInfoOff + ta, &tail))
        return E_BOUNDS;
      head &= mask;
      tail &= mask;
      const uint32_t avail = (head - tail) & mask;
      if (avail >= SMD_HDR_BYTES) {
        const uint32_t plen = frd(c_.rxOff + tail);
        if (plen > cap || plen > c_.fifoSize - SMD_HDR_BYTES) return E_PROTO;
        const uint32_t padded = (plen + 3u) & ~3u;
        if (avail >= SMD_HDR_BYTES + padded) {
          uint32_t pos = (tail + SMD_HDR_BYTES) & mask;
          for (uint32_t i = 0; i < plen; i += 4u) {
            uint8_t w[4];
            st32(w, frd(c_.rxOff + pos));
            for (unsigned b = 0; b < 4u && i + b < plen; ++b) out[i + b] = w[b];
            pos = (pos + 4u) & mask;
          }
          iwr(c_.rxInfoOff + ta, (tail + SMD_HDR_BYTES + padded) & mask);
          setFlag(F_TAIL, 1u);
          d_.barrier();
          d_.writeDoorbell(1u);
          *got = plen;
          return OK;
        }
      }
      d_.pollDelay();
    }
    return E_TIMEOUT;
  }

  unsigned requestLdo(uint32_t msgId, uint32_t id, bool enable, uint32_t uV, Ack *ack) {
    uint8_t req[REQ_PAYLOAD_BYTES];
    if (buildLdoaRequest(req, sizeof(req), msgId, id, enable, uV) != REQ_PAYLOAD_BYTES)
      return E_ARG;
    unsigned e = send(req, REQ_PAYLOAD_BYTES);
    if (e != OK) return e;
    uint8_t resp[96];
    size_t got = 0;
    e = recv(resp, sizeof(resp), &got);
    if (e != OK) return e;
    *ack = parseAck(resp, got);
    if (ack->malformed) return E_PROTO;
    return ack->err ? E_REMOTE_ERR : OK;
  }

  unsigned requestLdoCorner(uint32_t msgId, uint32_t id, uint32_t corner, Ack *ack) {
    uint8_t req[REQ_CORNER_PAYLOAD_BYTES];
    if (buildLdoaCornerRequest(req, sizeof(req), msgId, id, corner) != REQ_CORNER_PAYLOAD_BYTES)
      return E_ARG;
    unsigned e = send(req, REQ_CORNER_PAYLOAD_BYTES);
    if (e != OK) return e;
    uint8_t resp[96];
    size_t got = 0;
    e = recv(resp, sizeof(resp), &got);
    if (e != OK) return e;
    *ack = parseAck(resp, got);
    if (ack->malformed) return E_PROTO;
    return ack->err ? E_REMOTE_ERR : OK;
  }

 private:
  // Region-aware word accessors. info words use c_.infoRegion, ring words use
  // c_.fifoRegion; on region 1 (RPM Message RAM) each is ONE aligned 32-bit
  // load/store. Offsets reaching here were bounds-checked by feasible() (rings,
  // info block) so the unchecked mrd/mwr are safe.
  uint32_t ird(uint32_t off) { return mrd(m_, c_.infoRegion, off); }
  void iwr(uint32_t off, uint32_t v) { mwr(m_, c_.infoRegion, off, v); }
  uint32_t frd(uint32_t off) { return mrd(m_, c_.fifoRegion, off); }
  void fwr(uint32_t off, uint32_t v) { mwr(m_, c_.fifoRegion, off, v); }

  // Byte-aligned flags are u8 at +4.., word-aligned flags are u32 at +4+4*i.
  // The byte-aligned form is a 32-bit read-modify-write of the containing word
  // (never a byte store): mandatory on RPM Message RAM.
  void setFlag(unsigned f, uint32_t v) {
    if (c_.wordAligned) {
      iwr(c_.txInfoOff + 4u + 4u * f, v);
    } else {
      const uint32_t off = c_.txInfoOff + 4u + (f & ~3u);
      const uint32_t sh = 8u * (f & 3u);
      iwr(off, (ird(off) & ~(0xffu << sh)) | ((v & 0xffu) << sh));
    }
  }
  void reset(Handshake &h) {  // qcom_smd_channel_reset()
    iwr(c_.txInfoOff, ST_CLOSED);
    for (unsigned f = F_DSR; f <= F_TAIL; ++f) setFlag(f, 0u);
    setFlag(F_STATE, 1u);
    setFlag(F_BLOCKREAD, 1u);
    iwr(c_.txInfoOff + headOff(c_.stride), 0u);
    d_.barrier();
    d_.writeDoorbell(1u);
    ++h.doorbells;
    h.txFinal = ST_CLOSED;
  }
  void setState(uint32_t st, Handshake &h) {  // qcom_smd_channel_set_state()
    const uint32_t open = st == ST_OPENED ? 1u : 0u;
    setFlag(F_DSR, open);
    setFlag(F_CTS, open);
    setFlag(F_CD, open);
    iwr(c_.txInfoOff, st);
    setFlag(F_STATE, 1u);
    d_.barrier();
    d_.writeDoorbell(1u);
    ++h.doorbells;
    h.txFinal = st;
  }
  bool waitRemote(uint32_t want, bool orOpened) {
    for (unsigned p = 0; p < kHandshakePolls; ++p) {
      const uint32_t s = ird(c_.rxInfoOff);
      if (s == want || (orOpened && s == ST_OPENED)) return true;
      d_.pollDelay();
    }
    return false;
  }

  M &m_;
  D &d_;
  ChannelView c_;
};

}  // namespace rpmsmd

#endif  // Y35A_RPM_SMD_CORE_H
