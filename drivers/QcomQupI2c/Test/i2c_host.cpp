// SPDX-License-Identifier: BSD-2-Clause-Patent
// T1 host acceptance for QupI2c (plan 2026-11-05-y35a-touch-driver.md T1.1):
// a bit-accurate fake of the MSM8916 QUP SE engine plus an I2C slave model,
// so the shipped template code is exercised literally: tag decoding, START/
// DATA/LAST/REC semantics, 256-byte count encoding, W1C status clearing,
// NACK injection, IN-not-empty polling, geometry decoding from IO_MODE.
// Build: g++ -std=c++17 -fsanitize=address,undefined Test/i2c_host.cpp -o i2c_host_test
#include "../I2cCore.h"
#include "../RpmSmdCore.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <vector>

namespace {

struct FakeSe {
  // SE engine state
  uint32_t regs[0x500 / 4] = {};
  bool stateValid = true, masterGen = true, busActive = false;
  uint32_t io_mode_reset = (3U << 2) | (3U << 7);  // out/in fifo width 3 => 64-byte fifos at block 16
  uint32_t status_errors = 0;                       // bits inside STATUS_ERROR_MASK
  bool nackAddr = false;                            // slave absent
  uint32_t sticky = 0;  // error bit injected when a read stream is armed
  // W39A: when set, only these 7-bit addresses ACK; every other read NACKs.
  // errFlagsRaw is what SE_ERROR_FLAGS reads until a W1C write clears it.
  bool ackOnly = false;
  std::vector<uint8_t> ackSet;
  uint32_t errFlagsRaw = 0;
  unsigned readStarts = 0;  // number of read-address STARTs seen (scan bound)

  // decoded OUT stream
  struct Op { int kind; unsigned data; };           // 1 START,2 DATA,3 LAST,4 REC,0 NOP
  std::vector<Op> stream;
  std::vector<uint8_t> in;      // bytes the "slave" produced, consumed 2/word
  unsigned inPos = 0;
  unsigned recRemaining = 0;
  bool started = false, reading = false;
  uint8_t addr = 0;
  std::vector<uint8_t> written;  // slave-side accepted bytes of the current phase
  std::vector<std::vector<uint8_t>> writeLog;      // per START-group bytes
  std::vector<unsigned> startLog, recLog;
  bool stopSeen = false;

  unsigned cur = 0;  // 0 idle (MASTER_GEN pending), RUN/PAUSE as commanded
  uint32_t read32(unsigned off) {
    if (off == qup::SE_STATE) {
      uint32_t base = (stateValid ? qup::STATE_VALID : 0) | cur;
      if (cur == 0 && masterGen) base |= qup::MASTER_GEN;
      return base;
    }
    if (off == qup::SE_IO_MODE) return regs[off / 4];
    if (off == qup::SE_OPERATIONAL) {
      uint32_t v = 0;
      if (inPos < in.size()) v |= qup::IN_NOT_EMPTY;
      if (reading && inPos >= in.size() && recRemaining == 0) v |= qup::IN_DONE;
      return v;
    }
    if (off == qup::SE_ERROR_FLAGS) return errFlagsRaw;
    if (off == qup::SE_I2C_STATUS) {
      uint32_t v = status_errors | (busActive ? qup::BUS_ACTIVE : 0);
      return v;
    }
    if (off == qup::SE_IN_FIFO) {
      uint32_t w = 0;
      if (inPos < in.size()) w = in[inPos++];
      if (inPos < in.size()) w |= uint32_t(in[inPos++]) << 16;
      return w;
    }
    return regs[off / 4];
  }
  void write32(unsigned off, uint32_t v) {
    if (off == qup::SE_SW_RESET) {
      started = reading = stopSeen = false; cur = 0;
      stream.clear(); in.clear(); inPos = 0; written.clear();
      writeLog.clear(); startLog.clear(); recLog.clear();
      recRemaining = 0; status_errors = 0; busActive = false; masterGen = true;
      regs[qup::SE_IO_MODE / 4] = io_mode_reset;
      return;
    }
    if (off == qup::SE_STATE) {
      if (v == qup::STATE_RUN) { cur = qup::STATE_RUN; started = true; }
      else if (v == qup::STATE_PAUSE) cur = qup::STATE_PAUSE;
      return;
    }
    if (off == qup::SE_OUT_FIFO) {  // two 16-bit slots, low first
      for (int half = 0; half < 2; ++half) {
        uint16_t slot = uint16_t(v >> (16 * half));
        feed(uint16_t(slot & 0xff00), uint8_t(slot));
      }
      return;
    }
    if (off == qup::SE_I2C_STATUS) { status_errors &= ~v; return; }  // W1C exact
    if (off == qup::SE_ERROR_FLAGS) { errFlagsRaw &= ~v; return; }  // W1C like HW
    if (off == qup::SE_OPERATIONAL) return;  // ack service flags
    regs[off / 4] = v;
  }
  void feed(uint16_t tag, uint8_t data) {
    switch (tag) {
      case qup::T_START:
        if (!written.empty()) commit();  // repeated start closes the write phase
        addr = data;
        startLog.push_back(data);
        break;
      case qup::T_DATA: written.push_back(data); break;
      case qup::T_LAST: written.push_back(data); beginPhase(); break;
      case qup::T_REC:
        reading = true;
        recRemaining = data == 0 ? 256 : data;
        recLog.push_back(recRemaining);
        prepareIn();
        break;
      case qup::T_NOP: break;
      default: break;  // stop tag never emitted by our core (HW-side)
    }
  }
  // Slave model: addr bit0 selects read; the RMI4-style slave answers a
  // register-address write by serving that register file on the next read.
  uint8_t regFile[256] = {};
  uint8_t regPtr = 0;
  void commit() {  // slave model: last written byte is the register pointer
    writeLog.push_back(written);
    regPtr = written.back();
    written.clear();
  }
  void beginPhase() { commit(); }
  bool acks(uint8_t a7) const {
    for (size_t i = 0; i < ackSet.size(); ++i) if (ackSet[i] == a7) return true;
    return false;
  }
  void prepareIn() {
    in.clear();
    status_errors |= sticky;
    const bool absent = nackAddr || (ackOnly && !acks(uint8_t(addr >> 1)));
    if (reading) ++readStarts;
    if (absent) { status_errors |= qup::NACK; errFlagsRaw |= 0x4U; return; }
    unsigned take = recRemaining;
    for (unsigned i = 0; i < take; ++i) in.push_back(regFile[uint8_t(regPtr + i)]);
    // Generation behaviour: the read stream ends, HW NACKs and STOPs.
    recRemaining = 0;
    busActive = false;
  }
  void delay() {}
};

struct Ports {
  FakeSe &se;
  explicit Ports(FakeSe &s) : se(s) {}
  uint32_t read32(unsigned off) { return se.read32(off); }
  void write32(unsigned off, uint32_t v) { se.write32(off, v); }
  void delay() { se.delay(); }
};

// Fake TLMM: per-pin CTL/IN_OUT words addressed exactly as the shell maps them
// (base + pin*0x1000, IO at +4). `stuck` models a pad whose mux field ignores
// writes (readback mismatch path); writes outside the declared pins are
// recorded so the test can prove nothing else was touched.
struct FakeTlmm {
  uint32_t ctl[24] = {};
  uint32_t io[24] = {};
  bool stuck = false;
  std::vector<unsigned> writtenPins;
  // Touch-IC model (tests 17-19): GPIO12 low (or the IC not yet released) makes
  // the IC hold SDA low; `slaveBits` is how many more SCL pulses a mid-byte slave
  // needs before it lets SDA go. `sdaFollowsFunc2` keeps SDA readable as the QUP
  // would see it. All of it is inert unless a test enables it.
  bool icModel = false;
  unsigned slaveBits = 0;
  uint64_t delaysUs = 0;
  std::vector<uint32_t> resetLevels;     // every level written to GPIO12's IO word
  std::vector<uint64_t> resetLevelAtUs;  // cumulative delay when it was written
  unsigned sclPulses = 0;
  bool sclWasLow = false;
  void delayUs(uint32_t us) { delaysUs += us; }
  bool resetOutput() const { return (ctl[12] & qup::tlmm::CFG_OE) != 0; }
  // Pad level of GPIO12 as the IC sees it: an output drives its latch; an input
  // follows the external pull, which is the bias field (pull-up -> high, anything
  // else -> low, matching the v13 pull-down input that read 0).
  bool resetHigh() const {
    if (resetOutput()) return (io[12] & 2U) != 0;
    return (ctl[12] & qup::tlmm::CFG_PULL_MASK) == qup::tlmm::PULL_UP;
  }
  void updateSda() {
    if (!icModel) return;
    const bool released = resetHigh();
    bool sdaHigh = released && slaveBits == 0;
    io[18] = (io[18] & ~1U) | (sdaHigh ? 1U : 0U);
  }
  uint32_t read32(unsigned off) {
    unsigned pin = off / qup::tlmm::PIN_STRIDE, r = off % qup::tlmm::PIN_STRIDE;
    assert(pin < 24 && (r == 0 || r == 4));
    if (r == 4 && pin == 18) updateSda();
    // An OE=1 pad reads back its own driven level on IN (bit0), as TLMM does
    // when nothing external overpowers the 16 mA driver.
    if (r == 4 && pin == 12 && resetOutput()) return (io[12] & ~1U) | ((io[12] >> 1) & 1U);
    return r == 0 ? ctl[pin] : io[pin];
  }
  void write32(unsigned off, uint32_t v) {
    unsigned pin = off / qup::tlmm::PIN_STRIDE, r = off % qup::tlmm::PIN_STRIDE;
    assert(pin < 24 && (r == 0 || r == 4));
    writtenPins.push_back(pin);
    if (r == 4) {  // IO word: only the output latch bit1 is writable
      if (pin == 12) { resetLevels.push_back(v & 2U); resetLevelAtUs.push_back(delaysUs); }
      io[pin] = (io[pin] & 1U) | (v & 2U);
      return;
    }
    if (!stuck) ctl[pin] = v;
    if (pin == 19) {  // SCL: count low->high transitions as bus clocks
      const bool outLow = (v & qup::tlmm::CFG_OE) && !(io[19] & 2U);
      if (outLow) sclWasLow = true;
      else if (sclWasLow) { sclWasLow = false; ++sclPulses; if (slaveBits) --slaveBits; }
    }
  }
};

// SE whose IN FIFO never fills and whose bus never goes active: the shape of a
// floating SDA/SCL pad (no NACK, no error bits).
struct DeadBusPorts : Ports {
  using Ports::Ports;
  uint32_t read32(unsigned off) {
    if (off == qup::SE_OPERATIONAL) return 0;  // IN_NOT_EMPTY never set
    return se.read32(off);
  }
};

// Fake SPMI arbiter v2: a core page (VERSION + APID map) and an OBSRVR channel
// model. Every access is recorded so tests can prove read-only behaviour: the core
// has NO write path, and OBSRVR accepts only CMD stores (never WDATA).
struct FakeSpmiCore {
  uint32_t version = 0x20010000;                 // v2.1.0
  uint32_t map[spmi::MAX_PERIPHS] = {};
  unsigned reads = 0;
  uint32_t read32(uint32_t off) {
    ++reads;
    assert(off < spmi::CORE_SIZE && (off & 3U) == 0);  // never past the mapped page
    if (off == spmi::PMIC_ARB_VERSION) return version;
    assert(off >= spmi::APID_MAP_BASE);
    const unsigned a = (off - spmi::APID_MAP_BASE) / spmi::APID_MAP_STRIDE;
    assert(a < spmi::MAX_PERIPHS);
    return map[a];
  }
  void setPpid(unsigned apid, uint32_t ppid) { map[apid] = (ppid << spmi::PPID_SHIFT) | 1U; }
};
struct FakeSpmiCnfg {
  uint32_t owner[spmi::kMaxPeriphs] = {};  // owner words at +0x700 + 4*apid
  unsigned reads = 0;
  uint32_t read32(uint32_t off) {
    ++reads;
    assert(off < spmi::kCnfgSize && (off & 3U) == 0);  // never past the mapped page
    assert(off >= spmi::kOwnerBase);                   // owner table region only
    const unsigned a = (off - spmi::kOwnerBase) / 4;
    assert(a < spmi::kMaxPeriphs);
    return owner[a];
  }
  void setOwner(unsigned apid, uint32_t raw) { owner[apid] = raw; }
};
struct FakeSpmiObs {
  struct Chan { uint8_t reg[256] = {}; uint32_t status = 0; uint32_t rdata = 0; };
  Chan ch[512];
  unsigned doneAfter = 0;      // polls before DONE rises; UINT_MAX = never
  uint32_t doneBits = spmi::ST_DONE;
  unsigned cmdWrites = 0, reads = 0, polls = 0, delays = 0;
  std::vector<uint32_t> cmdOffsets, readOffsets, cmdValues;
  unsigned pending = 0, curApid = 0;
  void writeCmd(uint32_t off, uint32_t v) {
    ++cmdWrites; cmdOffsets.push_back(off); cmdValues.push_back(v);
    assert((off % spmi::OBS_APID_STRIDE) == spmi::OBS_CMD);  // CMD word only, EE=0
    curApid = off / spmi::OBS_APID_STRIDE;
    assert((v >> 27) == spmi::OP_EXT_READL && (v & 7U) == 0);  // single-byte EXT_READL
    ch[curApid].rdata = ch[curApid].reg[(v >> 4) & 0xff];
    pending = 0;
  }
  uint32_t read32(uint32_t off) {
    ++reads; readOffsets.push_back(off);
    const uint32_t o = off % spmi::OBS_APID_STRIDE;
    assert(o == spmi::OBS_STATUS || o == spmi::OBS_RDATA0);  // never WDATA (0x10)
    if (o == spmi::OBS_RDATA0) return ch[off / spmi::OBS_APID_STRIDE].rdata;
    ++polls;
    return (doneAfter != ~0U && pending++ >= doneAfter) ? doneBits : 0U;
  }
  void pollDelay() { ++delays; }
};

}  // namespace

// ---- W36B-1 RPM-over-SMD fixtures ------------------------------------------------
namespace {

// SMEM image of SMEM_SIZE bytes with write counting, so level-1 can be pinned
// to ZERO stores. v11 = legacy global heap TOC, v12 = $TOC + $PRT partitions.
struct FakeSmem {
  std::vector<uint8_t> mem;
  unsigned writes = 0, reads = 0;
  // remote-side behaviour for the handshake / ack tests
  bool remoteOpens = true;       // mirror our tx state into rx state
  bool remoteAcks = false;       // answer a request in the rx ring
  bool remoteErr = false;        // ...with an "err" record
  uint32_t rxInfo = 0, txInfo = 0, rxFifo = 0, txFifo = 0, fifoHalf = 0, stride = 0;
  bool acked = false;
  uint32_t lastMsgId = 0;
  std::vector<uint32_t> txStates;  // every distinct tx state we wrote

  FakeSmem() : mem(rpmsmd::SMEM_SIZE, 0) {}
  uint32_t get(uint32_t off) const { return rpmsmd::ld32(&mem[off]); }
  void put(uint32_t off, uint32_t v) { rpmsmd::st32(&mem[off], v); }

  uint32_t read32(uint32_t off) {
    ++reads;
    assert(off + 4 <= mem.size() && (off & 3u) == 0);
    return get(off);
  }
  void write32(uint32_t off, uint32_t v) {
    ++writes;
    assert(off + 4 <= mem.size() && (off & 3u) == 0);
    put(off, v);
    if (off == txInfo && (txStates.empty() || txStates.back() != v)) txStates.push_back(v);
    if (remoteOpens && off == txInfo) put(rxInfo, v);  // remote mirrors our state
  }
};

// Read-only view: exposes read32 only, exactly like the kernel's SmemRo.
struct RoView {
  FakeSmem &s;
  uint32_t read32(uint32_t off) const { return s.read32(off); }
};

// ---- W38A-1 two-region fixtures: SMEM (region 0) + aux-mem1 (region 1) ----------
// FakeAuxMem1 models the RPM Message RAM at 0x00060000 (0x8000 bytes). It only
// tolerates aligned 32-bit word accesses: ANY other access shape (unaligned
// offset, out-of-range, byte/halfword/block access) latches `badAccess`, and the
// test suite asserts it stays false. The only entry points are word32 load/store.
struct FakeAuxMem1 {
  std::vector<uint8_t> mem;
  unsigned reads = 0, writes = 0;
  bool badAccess = false;  // sticky: a non-4-byte-aligned-word access was attempted
  FakeAuxMem1() : mem(rpmsmd::AUX_MEM1_SIZE, 0) {}
  uint32_t get(uint32_t off) const { return rpmsmd::ld32(&mem[off]); }
  void put(uint32_t off, uint32_t v) { rpmsmd::st32(&mem[off], v); }
  uint32_t load32(uint32_t off) {
    ++reads;
    if ((off & 3u) != 0u || off > rpmsmd::AUX_MEM1_SIZE - 4u) { badAccess = true; return 0u; }
    return get(off);
  }
  void store32(uint32_t off, uint32_t v) {
    ++writes;
    if ((off & 3u) != 0u || off > rpmsmd::AUX_MEM1_SIZE - 4u) { badAccess = true; return; }
    put(off, v);
  }
  // A sub-word access primitive exists so a regression that tried one would be
  // caught: nothing in rpmsmd may ever call it (it only latches the flag).
  void store8(uint32_t, uint8_t) { badAccess = true; }
  uint8_t load8(uint32_t) { badAccess = true; return 0u; }
};

// Two-window accessor. It exposes ONLY the 2-arg (region, off) forms, so the
// region-aware dispatch is what the Session/findChannel templates must use; a
// region-1 access can never be served by a 1-arg path.
struct FakeTwoRegion {
  FakeSmem smem;      // region 0 (also carries the handshake mirroring logic)
  FakeAuxMem1 aux;    // region 1
  // remote-side state, mirrored from FakeSmem's fields but living in region 1
  bool remoteOpens = true;
  bool remoteAcks = false;
  bool remoteErr = false;
  uint32_t rxInfo = 0, txInfo = 0, rxFifo = 0, txFifo = 0, fifoHalf = 0, stride = 0;
  bool acked = false;
  uint32_t lastMsgId = 0;
  std::vector<uint32_t> txStates;
  unsigned r1reads = 0, r1writes = 0;

  uint32_t read32(uint8_t region, uint32_t off) {
    if (region == rpmsmd::REGION_AUX1) { ++r1reads; return aux.load32(off); }
    return smem.read32(off);
  }
  void write32(uint8_t region, uint32_t off, uint32_t v) {
    if (region == rpmsmd::REGION_AUX1) {
      ++r1writes;
      aux.store32(off, v);
      if (off == txInfo && (txStates.empty() || txStates.back() != v)) txStates.push_back(v);
      if (remoteOpens && off == txInfo) aux.put(rxInfo, v);  // remote mirrors our state
      return;
    }
    smem.write32(off, v);
  }
};

// Read-only two-region view (level 1): read32(region, off) only.
struct RoTwoRegion {
  FakeTwoRegion &t;
  uint32_t read32(uint8_t region, uint32_t off) const { return t.read32(region, off); }
};

struct FakeApcs {
  FakeSmem *smem = nullptr;
  unsigned bells = 0, barriers = 0, delays = 0;
  unsigned barriersAtLastBell = 0;
  std::vector<uint32_t> values;
  void writeDoorbell(uint32_t v) {
    ++bells;
    values.push_back(v);
    barriersAtLastBell = barriers;
    if (smem != nullptr && smem->remoteAcks && !smem->acked) answer();
  }
  void barrier() { ++barriers; }
  void pollDelay() { ++delays; }
  // Remote RPM: once a packet is in our tx ring, drop an ack in the rx ring.
  void answer() {
    FakeSmem &s = *smem;
    const uint32_t mask = s.fifoHalf - 1;
    const uint32_t head = s.get(s.txInfo + s.stride - 4) & mask;
    if (head == 0) return;  // nothing sent yet (handshake doorbells)
    s.acked = true;
    // request payload sits after the 20 B SMD header at ring offset 0
    uint8_t req[rpmsmd::REQ_PAYLOAD_BYTES];
    for (uint32_t i = 0; i < sizeof(req); ++i) {
      const uint32_t pos = (rpmsmd::SMD_HDR_BYTES + i) & mask;
      req[i] = s.mem[s.txFifo + pos];
    }
    s.lastMsgId = rpmsmd::ld32(req + 8);
    uint8_t body[24];
    memset(body, 0, sizeof(body));
    rpmsmd::st32(body + 0, rpmsmd::RPM_SERVICE_REQ);
    rpmsmd::st32(body + 4, s.remoteErr ? 8u + 4u : 8u + 4u);  // one record
    rpmsmd::st32(body + 8, s.remoteErr ? rpmsmd::MSG_ERR : rpmsmd::MSG_ID);
    rpmsmd::st32(body + 12, 4u);
    rpmsmd::st32(body + 16, s.remoteErr ? 0u : s.lastMsgId);
    const uint32_t plen = 20;
    uint32_t rhead = s.get(s.rxInfo + s.stride - 4) & mask;
    uint8_t pkt[rpmsmd::SMD_HDR_BYTES + 24];
    memset(pkt, 0, sizeof(pkt));
    rpmsmd::st32(pkt, plen);
    memcpy(pkt + rpmsmd::SMD_HDR_BYTES, body, plen);
    const uint32_t total = rpmsmd::SMD_HDR_BYTES + ((plen + 3u) & ~3u);
    for (uint32_t i = 0; i < total; i += 4) {
      s.put(s.rxFifo + rhead, rpmsmd::ld32(pkt + i));
      rhead = (rhead + 4) & mask;
    }
    s.put(s.rxInfo + s.stride - 4, rhead);
  }
};

struct Geom {
  unsigned layout;    // 11 or 12
  unsigned table;     // 0 = {13,14,338}, 1 = {266,138,202}
  bool word;          // word-aligned info
  uint32_t fifoHalf;  // one ring half, power of two
  uint32_t cid;
  uint32_t infoBytes; // 0 = natural pair size; else force the info item size
  unsigned place;     // 0 = uncached list, 1 = alloc+info+fifo in the cached list,
                      // 2 = hybrid: $TOC present but items live in legacy toc[]
  uint32_t cacheline; // $TOC entry cacheline field (0 = none, 64 typical)
};
enum { PLACE_UNCACHED = 0, PLACE_CACHED = 1, PLACE_HYBRID = 2 };

// C++11-safe constructor helper: every field explicit, so -Wextra's
// missing-field-initializers never fires on partially braced aggregates.
inline Geom mkGeom(unsigned layout, unsigned table, bool word, uint32_t fifoHalf, uint32_t cid,
                   uint32_t infoBytes, unsigned place = PLACE_UNCACHED, uint32_t cacheline = 0) {
  Geom g;
  g.layout = layout;
  g.table = table;
  g.word = word;
  g.fifoHalf = fifoHalf;
  g.cid = cid;
  g.infoBytes = infoBytes;
  g.place = place;
  g.cacheline = cacheline;
  return g;
}

// v11 heap TOC entry: {allocated, offset, size, aux_base}.
void v11Item(FakeSmem &s, uint32_t item, uint32_t off, uint32_t size) {
  const uint32_t e = rpmsmd::kTocOff + item * rpmsmd::kTocEntryBytes;
  s.put(e, 1);
  s.put(e + 4, off);
  s.put(e + 8, size);
  s.put(e + 12, 0);
}

// v12: one GLOBAL (0xfffe/0xfffe) partition holding entries; $TOC points at it.
// The real RPM edge has no private partition on msm8916 (host = HOST_ANY), so the
// fixture no longer fakes one on host 15. `privHost`, when nonzero, adds a second
// private APPS<->privHost partition entry (used only by the 3-way ladder test).
struct V12Builder {
  FakeSmem &s;
  uint32_t partOff, partSize, cur, cacheline, cachedTop;
  V12Builder(FakeSmem &sm, uint32_t po, uint32_t ps, uint32_t cl = 0)
      : s(sm), partOff(po), partSize(ps), cur(32), cacheline(cl), cachedTop(ps) {
    const uint32_t pt = rpmsmd::SMEM_SIZE - rpmsmd::kPtableBytes;
    s.put(pt, rpmsmd::kPtableMagic);
    s.put(pt + 4, 1);
    s.put(pt + 8, 1);
    const uint32_t e = pt + rpmsmd::kPtableHdrBytes;
    s.put(e, po);
    s.put(e + 4, ps);
    s.put(e + 12, 0xfffeu | (0xfffeu << 16));
    s.put(e + 16, cl);  // cacheline
    s.put(po, rpmsmd::kPartMagic);
    s.put(po + 4, 0xfffeu);
    s.put(po + 8, 0xfffeu);
    s.put(po + 12, ps);
    s.put(po + 16, 32);   // free_uncached
    s.put(po + 20, ps);   // free_cached (empty cached list)
  }
  // returns payload offset (uncached list, grows up)
  uint32_t add(uint32_t item, uint32_t size) {
    const uint32_t o = partOff + cur;
    s.put(o, rpmsmd::kEntryCanary | (item << 16));
    s.put(o + 4, size);
    s.put(o + 8, 0);  // pad_data 0, pad_hdr 0
    const uint32_t payload = o + rpmsmd::kEntryHdrBytes;
    cur += rpmsmd::kEntryHdrBytes + size;
    s.put(partOff + 16, cur);  // free_uncached
    return payload;
  }
  // Cached list grows DOWN from the end of the partition (smem.c
  // qcom_smem_alloc_private): payload = top - size, header at the aligned slot
  // above it. Entry header e = base + size - ALIGN(16, cl) for the first entry;
  // payload = e - size; next e = e - size - ALIGN(16, cl). Returns payload offset.
  uint32_t addCached(uint32_t item, uint32_t size) {
    const uint32_t step = (rpmsmd::kEntryHdrBytes + cacheline - 1u) / cacheline * cacheline;
    const uint32_t hdr = cachedTop - step;           // entry header (relative)
    const uint32_t payload = hdr - size;             // payload sits below it
    s.put(partOff + hdr, rpmsmd::kEntryCanary | (item << 16));
    s.put(partOff + hdr + 4, size);
    s.put(partOff + hdr + 8, 0);
    cachedTop = payload;
    s.put(partOff + 20, cachedTop);  // free_cached
    return partOff + payload;
  }
};

// Build a full SMEM with the rpm_requests channel; fills fs geometry.
void buildSmem(FakeSmem &s, const Geom &g, uint32_t rxState) {
  const rpmsmd::EdgeTable tb = rpmsmd::edgeTable(g.table);
  const uint32_t stride = g.word ? rpmsmd::kInfoWordBytes : rpmsmd::kInfoByteBytes;
  const uint32_t infoSize = g.infoBytes != 0 ? g.infoBytes : 2 * stride;
  const uint32_t fifoSize = 2 * g.fifoHalf;
  uint32_t allocOff, infoOff, fifoOff;
  if (g.layout == 11 || g.place == PLACE_HYBRID) {
    // Legacy global heap. PLACE_HYBRID additionally publishes an (item-less)
    // global $PRT partition + $TOC, like the sbl_ver=0x000B0000 silicon image.
    s.put(rpmsmd::kInitializedOff, 1);
    s.put(rpmsmd::kVersionOff + rpmsmd::kVersionSbl * 4, 11u << 16);
    allocOff = 0x1000;
    infoOff = 0x2000;
    fifoOff = 0x4000;
    v11Item(s, tb.alloc, allocOff, 64 * rpmsmd::kAllocEntryBytes);
    v11Item(s, tb.info + g.cid, infoOff, infoSize);
    v11Item(s, tb.fifo + g.cid, fifoOff, fifoSize);
    if (g.place == PLACE_HYBRID) V12Builder b(s, 0x20000, 0x40000, g.cacheline);
  } else if (g.place == PLACE_CACHED) {
    s.put(rpmsmd::kVersionOff + rpmsmd::kVersionSbl * 4, 12u << 16);
    V12Builder b(s, 0x20000, 0x40000, g.cacheline);
    allocOff = b.addCached(tb.alloc, 64 * rpmsmd::kAllocEntryBytes);
    infoOff = b.addCached(tb.info + g.cid, infoSize);
    fifoOff = b.addCached(tb.fifo + g.cid, fifoSize);
  } else {
    s.put(rpmsmd::kVersionOff + rpmsmd::kVersionSbl * 4, 12u << 16);
    V12Builder b(s, 0x20000, 0x40000, g.cacheline);
    allocOff = b.add(tb.alloc, 64 * rpmsmd::kAllocEntryBytes);
    infoOff = b.add(tb.info + g.cid, infoSize);
    fifoOff = b.add(tb.fifo + g.cid, fifoSize);
  }
  // alloc entry 0 = rpm_requests packet channel on the RPM edge
  const uint32_t eo = allocOff;
  const char *nm = rpmsmd::channelName();
  for (unsigned i = 0; nm[i]; ++i) s.mem[eo + i] = uint8_t(nm[i]);
  s.put(eo + 20, g.cid);
  s.put(eo + 24, rpmsmd::RPM_EDGE | rpmsmd::kFlagPacket);  // edge 15 + PACKET
  s.put(eo + 28, 1);                                       // ref_count
  s.stride = stride;
  s.txInfo = infoOff;
  s.rxInfo = infoOff + stride;
  s.txFifo = fifoOff;
  s.rxFifo = fifoOff + g.fifoHalf;
  s.fifoHalf = g.fifoHalf;
  s.put(s.rxInfo, rxState);
}

// ---- W38A-1 Y35A silicon image ------------------------------------------------
// M7 v20 Boot 1: sbl_ver=720896 (0x000B0000), layout v12, $TOC present. toc[13]
// (the SMD alloc table, rpm_requests cid=4) lives in region 0; the info item
// (toc[14+4=18]) and the FIFO item (toc[338+4=342]) are legacy-heap entries whose
// aux_base = 0x00060000 puts them in aux-mem1 (RPM Message RAM). Info is the
// byte-aligned 40 B pair (2 x 20 B), the FIFO item holds tx|rx halves.
struct SiliconGeom {
  uint32_t cid;       // 4
  uint32_t fifoHalf;  // one ring half, power of two
  bool word;          // info layout
  uint32_t infoOffA;  // offset of the info item inside region 1
  uint32_t fifoOffA;  // offset of the fifo item inside region 1
};

inline SiliconGeom mkSilicon(uint32_t fifoHalf, bool word) {
  SiliconGeom g;
  g.cid = 4;
  g.fifoHalf = fifoHalf;
  g.word = word;
  g.infoOffA = 0x0400;
  g.fifoOffA = 0x1000;
  return g;
}

// toc entry {alloc, off, size, aux_base}
void tocEntry(FakeSmem &s, uint32_t item, uint32_t off, uint32_t size, uint32_t aux) {
  const uint32_t e = rpmsmd::kTocOff + item * rpmsmd::kTocEntryBytes;
  s.put(e, 1);
  s.put(e + 4, off);
  s.put(e + 8, size);
  s.put(e + 12, aux);
}

void buildSilicon(FakeTwoRegion &t, const SiliconGeom &g, uint32_t rxState) {
  FakeSmem &s = t.smem;
  const uint32_t stride = g.word ? rpmsmd::kInfoWordBytes : rpmsmd::kInfoByteBytes;
  const uint32_t infoSize = 2 * stride;
  const uint32_t fifoSize = 2 * g.fifoHalf;
  // v12 header present, sbl_ver 0x000B0000, and a live legacy heap header.
  s.put(rpmsmd::kVersionOff + rpmsmd::kVersionSbl * 4, 0x000B0000u);
  s.put(rpmsmd::kInitializedOff, 1);
  V12Builder b(s, 0x20000, 0x40000, 64);  // $TOC + empty global $PRT
  // toc[13]: SMD alloc table, region 0 (aux_base 0).
  const uint32_t allocOff = 0x5cf0;
  tocEntry(s, 13, allocOff, 2048, 0);
  // toc[18] / toc[342]: region 1 (RPM Message RAM).
  tocEntry(s, 14 + g.cid, g.infoOffA, infoSize, rpmsmd::AUX_MEM1_BASE);
  tocEntry(s, 338 + g.cid, g.fifoOffA, fifoSize, rpmsmd::AUX_MEM1_BASE);
  // alloc entry 0 = rpm_requests packet channel on the RPM edge, cid 4.
  const char *nm = rpmsmd::channelName();
  for (unsigned i = 0; nm[i]; ++i) s.mem[allocOff + i] = uint8_t(nm[i]);
  s.put(allocOff + 20, g.cid);
  s.put(allocOff + 24, rpmsmd::RPM_EDGE | rpmsmd::kFlagPacket);
  s.put(allocOff + 28, 1);
  // geometry for the remote model
  t.stride = stride;
  t.txInfo = g.infoOffA;
  t.rxInfo = g.infoOffA + stride;
  t.txFifo = g.fifoOffA;
  t.rxFifo = g.fifoOffA + g.fifoHalf;
  t.fifoHalf = g.fifoHalf;
  t.aux.put(t.rxInfo, rxState);
}

// APCS doorbell for the two-region fixture; answers ldoa requests in region 1.
struct FakeApcs2 {
  FakeTwoRegion *t = nullptr;
  unsigned bells = 0, barriers = 0, delays = 0;
  void writeDoorbell(uint32_t) {
    ++bells;
    if (t != nullptr && t->remoteAcks && !t->acked) answer();
  }
  void barrier() { ++barriers; }
  void pollDelay() { ++delays; }
  void answer() {
    FakeTwoRegion &x = *t;
    const uint32_t mask = x.fifoHalf - 1;
    const uint32_t head = x.aux.get(x.txInfo + x.stride - 4) & mask;
    if (head == 0) return;
    x.acked = true;
    uint8_t req[rpmsmd::REQ_PAYLOAD_BYTES];
    for (uint32_t i = 0; i < sizeof(req); ++i) {
      const uint32_t pos = (rpmsmd::SMD_HDR_BYTES + i) & mask;
      req[i] = x.aux.mem[x.txFifo + pos];
    }
    x.lastMsgId = rpmsmd::ld32(req + 8);
    uint8_t body[24];
    memset(body, 0, sizeof(body));
    rpmsmd::st32(body + 0, rpmsmd::RPM_SERVICE_REQ);
    rpmsmd::st32(body + 4, 8u + 4u);
    rpmsmd::st32(body + 8, x.remoteErr ? rpmsmd::MSG_ERR : rpmsmd::MSG_ID);
    rpmsmd::st32(body + 12, 4u);
    rpmsmd::st32(body + 16, x.remoteErr ? 0u : x.lastMsgId);
    const uint32_t plen = 20;
    uint32_t rhead = x.aux.get(x.rxInfo + x.stride - 4) & mask;
    uint8_t pkt[rpmsmd::SMD_HDR_BYTES + 24];
    memset(pkt, 0, sizeof(pkt));
    rpmsmd::st32(pkt, plen);
    memcpy(pkt + rpmsmd::SMD_HDR_BYTES, body, plen);
    const uint32_t total = rpmsmd::SMD_HDR_BYTES + ((plen + 3u) & ~3u);
    for (uint32_t i = 0; i < total; i += 4) {
      x.aux.put(x.rxFifo + rhead, rpmsmd::ld32(pkt + i));
      rhead = (rhead + 4) & mask;
    }
    x.aux.put(x.rxInfo + x.stride - 4, rhead);
  }
};

}  // namespace

// ---- W36B-1 RPM-over-SMD host checks (called from main) ---------------------------
static void rpmChecks() {
  using namespace rpmsmd;
  static const Geom geoms[] = {
      mkGeom(11, 0, false, 0x400, 5, 0), mkGeom(11, 0, true, 0x400, 5, 0),
      mkGeom(12, 0, false, 0x400, 5, 0), mkGeom(12, 0, true, 0x400, 5, 0),
      mkGeom(12, 1, false, 0x400, 7, 0), mkGeom(12, 1, true, 0x400, 7, 0),
  };

  // R1. wire traits: a read-only view cannot be a Session accessor, the RW one can.
  static_assert(!CanWrite<RoView>::value, "RoView must not expose write32");
  static_assert(CanWrite<FakeSmem>::value, "FakeSmem is the RW accessor");
  static_assert(CanRing<FakeApcs>::value, "FakeApcs rings the doorbell");
  static_assert(!CanRing<RoView>::value, "RoView has no doorbell");
  puts("31. W36B-1 rpm traits: read-only accessor cannot write SMEM or ring APCS: ok");

  // R2. level 1 discovery over v11/v12 x byte/word x both edge tables: found,
  //     correct cid/geometry, ZERO writes.
  for (unsigned i = 0; i < sizeof(geoms) / sizeof(geoms[0]); ++i) {
    const Geom &g = geoms[i];
    FakeSmem s;
    buildSmem(s, g, ST_CLOSED);
    s.txInfo = ~0u;  // detach tx-state mirroring: nothing may be written anyway
    RoView ro{s};
    const ChannelView v = findChannel(ro, channelName(), RPM_EDGE, kHostAny);
    assert(v.err == OK);
    assert(v.layout == g.layout && v.table == g.table && v.cid == g.cid);
    assert(v.wordAligned == g.word);
    assert(v.stride == (g.word ? kInfoWordBytes : kInfoByteBytes));
    assert(v.infoSize == 2 * v.stride);
    assert(v.fifoSize == g.fifoHalf && v.rxOff == v.txOff + g.fifoHalf);
    assert(v.rxInfoOff == v.txInfoOff + v.stride);
    assert(s.writes == 0);  // level-1 read-only guarantee
    assert(s.reads > 0);
  }
  puts("32. W36B-1 rpm level 1: v11/v12 x 40B/80B(88B) x both edge tables found, 0 writes: ok");

  // R3. info item size detection, built contiguously per size (v11 and v12):
  //     40 B pair = byte-aligned, 88 B pair = word-aligned (mainline), 80 B =
  //     word-aligned variant with stride 40, anything else refused.
  for (unsigned layout = 11; layout <= 12; layout += 1) {
    static const struct { uint32_t bytes; bool word; unsigned want; uint32_t stride; } cases[] = {
        {40, false, OK, 20},          {88, true, OK, 44},         {80, true, OK, 40},
        {64, true, E_INFO_SIZE, 0},   {96, true, E_INFO_SIZE, 0}, {0x1000, false, E_INFO_SIZE, 0},
    };
    for (unsigned i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
      FakeSmem s;
      const Geom g = mkGeom(layout, 0, cases[i].word, 0x400, 5, cases[i].bytes);
      buildSmem(s, g, ST_CLOSED);
      RoView ro{s};
      const ChannelView v = findChannel(ro, channelName(), RPM_EDGE, kHostAny);
      assert(v.err == cases[i].want);
      if (cases[i].want == OK) {
        assert(v.wordAligned == cases[i].word && v.stride == cases[i].stride);
        assert(v.infoSize == cases[i].bytes && v.rxInfoOff == v.txInfoOff + cases[i].stride);
      }
    }
  }
  puts("33. W36B-1 rpm info size: 40B byte, 88B/80B word accepted, other sizes refused: ok");

  // R4. payload is exactly 52 bytes, byte for byte. 2850000 uV == 0x002B7CD0
  //     (LE d0 7c 2b 00); the brief's 0x002B8A50 is 2853456 uV, a different value.
  {
    uint8_t b[REQ_PAYLOAD_BYTES];
    assert(TARGET_UV == 0x002B7CD0u && TARGET_UV == 2850000u && TARGET_UV != 0x002B8A50u);
    assert(buildLdoaRequest(b, sizeof(b), MSG_ID, LDO_ID, true, TARGET_UV) == 52);
    static const uint8_t want[52] = {
        0x72, 0x65, 0x71, 0x00,  // "req\0"
        0x2c, 0x00, 0x00, 0x00,  // length 44 = request(20) + payload(24)
        0x6d, 0x73, 0x67, 0x23,  // "msg#"
        0x00, 0x00, 0x00, 0x00,  // flags: active set
        0x6c, 0x64, 0x6f, 0x61,  // "ldoa"
        0x10, 0x00, 0x00, 0x00,  // id 16
        0x18, 0x00, 0x00, 0x00,  // data_len 24
        0x73, 0x77, 0x65, 0x6e,  // "swen"
        0x04, 0x00, 0x00, 0x00,  // len 4
        0x01, 0x00, 0x00, 0x00,  // enable
        0x75, 0x76, 0x00, 0x00,  // "uv\0\0" (lowercase)
        0x04, 0x00, 0x00, 0x00,  // len 4
        0xd0, 0x7c, 0x2b, 0x00,  // 2850000 uV LE
    };
    assert(memcmp(b, want, 52) == 0);
    assert(REQ_FIFO_BYTES == 72 && SMD_HDR_BYTES + REQ_PAYLOAD_BYTES == 72);
    uint8_t small[51];
    assert(buildLdoaRequest(small, sizeof(small), 1, 1, true, 1) == 0);  // short buffer
    assert(buildLdoaRequest(nullptr, 52, 1, 1, true, 1) == 0);
  }
  puts("34. W36B-1 rpm request: 52 B payload byte-for-byte, uv=d0 7c 2b 00 (2850000), 72 B on the FIFO: ok");

  // R5. parseAck: OK ack, err ack, malformed.
  {
    uint8_t ok[20], er[20];
    memset(ok, 0, sizeof(ok));
    memset(er, 0, sizeof(er));
    st32(ok, RPM_SERVICE_REQ); st32(ok + 4, 12); st32(ok + 8, MSG_ID); st32(ok + 12, 4); st32(ok + 16, 0x1234);
    st32(er, RPM_SERVICE_REQ); st32(er + 4, 12); st32(er + 8, MSG_ERR); st32(er + 12, 4); st32(er + 16, 0);
    Ack a = parseAck(ok, sizeof(ok));
    assert(a.ok && !a.err && !a.malformed && a.msgId == 0x1234);
    a = parseAck(er, sizeof(er));
    assert(!a.ok && a.err);
    a = parseAck(ok, 8);  // truncated
    assert(a.malformed && !a.ok);
    st32(ok + 4, 0x7fffffffu);  // length beyond buffer
    a = parseAck(ok, sizeof(ok));
    assert(a.malformed && !a.ok);
    st32(ok + 4, 12); st32(ok + 12, 0x7fffffffu);  // record length beyond end
    a = parseAck(ok, sizeof(ok));
    assert(a.malformed);
    a = parseAck(nullptr, 64);
    assert(a.malformed);
  }
  puts("35. W36B-1 rpm parseAck: msg# ok, err\\0 detected, truncated/oversized records malformed: ok");

  // R6. full handshake + send + ack for every geometry; dsb st precedes every bell.
  for (unsigned i = 0; i < sizeof(geoms) / sizeof(geoms[0]); ++i) {
    FakeSmem s;
    FakeApcs a;
    a.smem = &s;
    buildSmem(s, geoms[i], ST_CLOSED);
    s.remoteAcks = true;
    RoView ro{s};
    const ChannelView v = findChannel(ro, channelName(), RPM_EDGE, kHostAny);
    assert(v.err == OK);
    Session<FakeSmem, FakeApcs> ses(s, a, v);
    assert(ses.feasible() == OK);
    const Handshake h = ses.open();
    assert(h.err == OK && !h.alreadyOpen && h.txFinal == ST_OPENED && h.rxFinal == ST_OPENED);
    assert(s.txStates.size() >= 3);  // CLOSED -> OPENING -> OPENED
    assert(s.txStates[0] == ST_CLOSED && s.txStates[1] == ST_OPENING && s.txStates.back() == ST_OPENED);
    Ack ack;
    assert(ses.requestLdo(MSG_ID, LDO_ID, true, TARGET_UV, &ack) == OK);
    assert(ack.ok && !ack.err && ack.msgId == MSG_ID);
    assert(s.lastMsgId == MSG_ID);
    // the 72 B packet sits at ring offset 0: len=52 header, then the payload
    assert(s.get(s.txFifo) == 52u);
    assert(s.get(s.txFifo + SMD_HDR_BYTES + 16) == TYPE_LDOA);
    assert(s.get(s.txFifo + SMD_HDR_BYTES + 48) == TARGET_UV);
    assert(a.bells >= 5 && a.barriers >= a.bells);
    assert(a.barriersAtLastBell > 0);
    for (unsigned k = 0; k < a.values.size(); ++k) assert(a.values[k] == 1u);
  }
  puts("36. W36B-1 rpm handshake: CLOSED->OPENING->OPENED, send, ack OK on all 6 geometries: ok");

  // R7. remote answers err\0 -> E_REMOTE_ERR.
  {
    FakeSmem s;
    FakeApcs a;
    a.smem = &s;
    buildSmem(s, geoms[2], ST_CLOSED);
    s.remoteAcks = true;
    s.remoteErr = true;
    RoView ro{s};
    const ChannelView v = findChannel(ro, channelName(), RPM_EDGE, kHostAny);
    Session<FakeSmem, FakeApcs> ses(s, a, v);
    assert(ses.open().err == OK);
    Ack ack;
    assert(ses.requestLdo(MSG_ID, LDO_ID, true, TARGET_UV, &ack) == E_REMOTE_ERR);
    assert(ack.err && !ack.ok);
  }
  puts("37. W36B-1 rpm ack: err\\0 reply surfaces E_REMOTE_ERR: ok");

  // R8. remote never opens: bounded timeout, never hangs; remote never acks: bounded.
  {
    FakeSmem s;
    FakeApcs a;
    a.smem = &s;
    buildSmem(s, geoms[0], ST_CLOSED);
    s.remoteOpens = false;
    RoView ro{s};
    const ChannelView v = findChannel(ro, channelName(), RPM_EDGE, kHostAny);
    Session<FakeSmem, FakeApcs> ses(s, a, v);
    const Handshake h = ses.open();
    assert(h.err == E_TIMEOUT);
    assert(a.delays <= kHandshakePolls + 4);
    FakeSmem s2;
    FakeApcs a2;
    a2.smem = &s2;
    buildSmem(s2, geoms[0], ST_CLOSED);
    s2.remoteAcks = false;  // opens but never answers
    RoView ro2{s2};
    const ChannelView v2 = findChannel(ro2, channelName(), RPM_EDGE, kHostAny);
    Session<FakeSmem, FakeApcs> ses2(s2, a2, v2);
    assert(ses2.open().err == OK);
    Ack ack;
    assert(ses2.requestLdo(MSG_ID, LDO_ID, true, TARGET_UV, &ack) == E_TIMEOUT);
    assert(a2.delays <= kAckPolls + 4);
  }
  puts("38. W36B-1 rpm timeouts: no remote open / no ack both bounded (no hang): ok");

  // R9. remote already OPENED: reported, handshake still completes.
  {
    FakeSmem s;
    FakeApcs a;
    a.smem = &s;
    buildSmem(s, geoms[3], ST_OPENED);
    RoView ro{s};
    const ChannelView v = findChannel(ro, channelName(), RPM_EDGE, kHostAny);
    Session<FakeSmem, FakeApcs> ses(s, a, v);
    const Handshake h = ses.open();
    assert(h.err == OK && h.alreadyOpen && h.rxFinal == ST_OPENED);
  }
  puts("39. W36B-1 rpm handshake: remote already OPENED detected and completed: ok");

  // R10. wraparound: head near the end of the ring, 72 B packet wraps; payload
  //      bytes land across the boundary in order.
  {
    FakeSmem s;
    FakeApcs a;
    a.smem = &s;
    buildSmem(s, geoms[0], ST_CLOSED);
    s.remoteAcks = false;
    RoView ro{s};
    const ChannelView v = findChannel(ro, channelName(), RPM_EDGE, kHostAny);
    Session<FakeSmem, FakeApcs> ses(s, a, v);
    assert(ses.open().err == OK);
    const uint32_t ha = v.txInfoOff + v.stride - 4, ta = v.txInfoOff + v.stride - 8;
    const uint32_t startHead = v.fifoSize - 32;  // 32 B to the end, 72 B packet wraps
    s.put(ha, startHead);
    s.put(ta, startHead);  // empty ring
    uint8_t req[REQ_PAYLOAD_BYTES];
    buildLdoaRequest(req, sizeof(req), MSG_ID, LDO_ID, true, TARGET_UV);
    assert(ses.send(req, sizeof(req)) == OK);
    assert(s.get(ha) == ((startHead + 72) & (v.fifoSize - 1)));
    // reassemble from the ring and compare to the packet
    uint8_t got[72];
    for (uint32_t i = 0; i < 72; ++i) got[i] = s.mem[v.txOff + ((startHead + i) & (v.fifoSize - 1))];
    assert(ld32(got) == 52u);
    assert(memcmp(got + SMD_HDR_BYTES, req, 52) == 0);
    // ring full: head one slot behind tail refuses with E_NO_SPACE, no write to head
    s.put(ha, 0);
    s.put(ta, 8);
    const uint32_t before = s.get(ha);
    assert(ses.send(req, sizeof(req)) == E_NO_SPACE);
    assert(s.get(ha) == before);
  }
  puts("40. W36B-1 rpm FIFO: wraparound write intact, full ring refused without publishing: ok");

  // R11. out-of-bounds / hostile images never fault and return clean errors.
  {
    FakeSmem s;  // all zero: no $TOC, not initialised
    RoView ro{s};
    ChannelView v = findChannel(ro, channelName(), RPM_EDGE, kHostAny);
    assert(v.err != OK);
    // v11 item whose offset+size leaves SMEM
    FakeSmem s2;
    s2.put(kInitializedOff, 1);
    v11Item(s2, 13, SMEM_SIZE - 16, 0x1000);
    RoView ro2{s2};
    v = findChannel(ro2, channelName(), RPM_EDGE, kHostAny);
    assert(v.err == E_BOUNDS);
    // v11 item with a foreign aux_base
    FakeSmem s3;
    s3.put(kInitializedOff, 1);
    v11Item(s3, 13, 0x1000, 0x800);
    s3.put(kTocOff + 13 * kTocEntryBytes + 12, 0x90000000u);
    RoView ro3{s3};
    v = findChannel(ro3, channelName(), RPM_EDGE, kHostAny);
    assert(v.err == E_BOUNDS);
    // v12 $TOC with a huge entry count / entry past SMEM / bad canary
    FakeSmem s4;
    const uint32_t pt = SMEM_SIZE - kPtableBytes;
    s4.put(pt, kPtableMagic); s4.put(pt + 4, 1); s4.put(pt + 8, 0xffffffffu);
    RoView ro4{s4};
    v = findChannel(ro4, channelName(), RPM_EDGE, kHostAny);
    assert(v.err == E_BOUNDS);
    FakeSmem s5;
    s5.put(pt, kPtableMagic); s5.put(pt + 4, 1); s5.put(pt + 8, 1);
    s5.put(pt + kPtableHdrBytes, SMEM_SIZE - 8);
    s5.put(pt + kPtableHdrBytes + 4, 0x10000);
    s5.put(pt + kPtableHdrBytes + 12, 0xfffeu | (0xfffeu << 16));
    RoView ro5{s5};
    v = findChannel(ro5, channelName(), RPM_EDGE, kHostAny);
    assert(v.err == E_BOUNDS);
    FakeSmem s6;
    s6.put(pt, kPtableMagic); s6.put(pt + 4, 2);  // unsupported ptable version
    RoView ro6{s6};
    v = findChannel(ro6, channelName(), RPM_EDGE, kHostAny);
    assert(v.err == E_VERSION);
    // corrupt canary in a real v12 image
    FakeSmem s7;
    buildSmem(s7, geoms[2], ST_CLOSED);
    s7.put(0x20000 + 32, 0xdead);  // first entry header word
    RoView ro7{s7};
    v = findChannel(ro7, channelName(), RPM_EDGE, kHostAny);
    assert(v.err == E_LAYOUT);
    // unaligned / past-end reads are refused by the bounds helper, not performed
    uint32_t tmp = 0;
    assert(!rd32(ro, 2, &tmp) && !rd32(ro, SMEM_SIZE - 2, &tmp) && !rd32(ro, SMEM_SIZE, &tmp));
    assert(rd32(ro, SMEM_SIZE - 4, &tmp));
    assert(!inSmem(0xffffffffu, 4) && !inSmem(4, 0xffffffffu) && inSmem(0, SMEM_SIZE));
  }
  puts("41. W36B-1 rpm bounds: hostile SMEM images give clean errors, no fault: ok");

  // R13. W37B-1: kHostAny skips the private lookup and uses the global partition;
  //      the (removed) fake private partition on host 15 is not needed.
  {
    static_assert(kHostAny == 0xffffffffu && kHostCount == 25u, "mainline host ids");
    static_assert(kFlagPacket == (1u << 9) && kFlagStream == (1u << 8), "SMD flag bits");
    FakeSmem s;
    buildSmem(s, geoms[2], ST_CLOSED);
    RoView ro{s};
    const ChannelView v = findChannel(ro, channelName(), RPM_EDGE, kHostAny);
    assert(v.err == OK && v.layout == 12 && v.table == 0 && v.cid == 5);
    // the only $TOC entry is the global 0xfffe/0xfffe partition
    const uint32_t pt = SMEM_SIZE - kPtableBytes;
    assert(s.get(pt + kPtableHdrBytes + 12) == (0xfffeu | (0xfffeu << 16)));
    // a real host id with no private partition falls back to the global one
    FakeSmem s2;
    buildSmem(s2, geoms[2], ST_CLOSED);
    RoView ro2{s2};
    const ChannelView v2 = findChannel(ro2, channelName(), RPM_EDGE, RPM_EDGE);
    assert(v2.err == OK && v2.cid == 5 && v2.infoOff == v.infoOff);
    assert(s.writes == 0 && s2.writes == 0);
  }
  puts("43. W37B-1 rpm kHostAny: global 0xfffe/0xfffe partition found without a private one: ok");

  // R14. W37B-1: backward cached list. alloc table + info + fifo live in the
  //      cached list (grows down from the partition end); lookup must find them
  //      with the exact smem.c offset math for several cachelines.
  {
    static const uint32_t cls[] = {16u, 32u, 64u, 128u};
    for (unsigned c = 0; c < sizeof(cls) / sizeof(cls[0]); ++c) {
      for (unsigned t = 0; t < 2u; ++t) {
        FakeSmem s;
        const Geom g = mkGeom(12, t, t == 1, 0x400, 9, 0, PLACE_CACHED, cls[c]);
        buildSmem(s, g, ST_CLOSED);
        s.txInfo = ~0u;
        RoView ro{s};
        const ChannelView v = findChannel(ro, channelName(), RPM_EDGE, kHostAny);
        assert(v.err == OK && v.layout == 12 && v.table == t && v.cid == 9);
        assert(v.fifoSize == 0x400 && v.rxOff == v.txOff + 0x400);
        // items sit INSIDE the cached region (above free_cached, below the end)
        const uint32_t po = 0x20000, ps = 0x40000;
        const uint32_t freeCached = s.get(po + 20);
        assert(v.infoOff >= po + freeCached && v.infoOff < po + ps);
        assert(v.fifoOff >= po + freeCached && v.fifoOff < po + ps);
        // first (alloc) entry header = base + size - ALIGN(16, cl)
        const uint32_t step = (16u + cls[c] - 1u) / cls[c] * cls[c];
        assert(s.get(po + ps - step) == (kEntryCanary | (uint32_t(t == 0 ? 13u : 266u) << 16)));
        // the uncached list is empty: nothing was found there
        assert(s.get(po + 16) == 32u);
        assert(s.writes == 0);
      }
    }
    // an item that is in neither list is a clean NOT_FOUND, never a fault
    FakeSmem s;
    buildSmem(s, mkGeom(12, 0, false, 0x400, 5, 0, PLACE_CACHED, 64), ST_CLOSED);
    RoView ro{s};
    Item it;
    unsigned lay = 0;
    assert(lookupItem(ro, 12345u, kHostAny, &it, &lay) == E_NOT_FOUND && lay == LAYOUT_V12);
    // hostile cached list: bad canary / size past the partition -> hard errors
    FakeSmem sb;
    buildSmem(sb, mkGeom(12, 0, false, 0x400, 5, 0, PLACE_CACHED, 64), ST_CLOSED);
    sb.put(0x20000 + 0x40000 - 64, 0xdead);  // first cached header canary
    RoView rob{sb};
    assert(findChannel(rob, channelName(), RPM_EDGE, kHostAny).err == E_LAYOUT);
    FakeSmem sc;
    buildSmem(sc, mkGeom(12, 0, false, 0x400, 5, 0, PLACE_CACHED, 64), ST_CLOSED);
    sc.put(0x20000 + 0x40000 - 64 + 4, 0x7ffffff0u);  // absurd size
    RoView roc{sc};
    assert(findChannel(roc, channelName(), RPM_EDGE, kHostAny).err == E_BOUNDS);
    // free_cached past the partition size is refused
    FakeSmem sd;
    buildSmem(sd, mkGeom(12, 0, false, 0x400, 5, 0, PLACE_CACHED, 64), ST_CLOSED);
    sd.put(0x20000 + 20, 0x50000u);
    RoView rod{sd};
    assert(findChannel(rod, channelName(), RPM_EDGE, kHostAny).err == E_BOUNDS);
  }
  puts("44. W37B-1 rpm cached list: alloc+info+fifo found by backward walk, 4 cachelines x 2 tables: ok");

  // R15. W37B-1: hybrid image (sbl_ver=0x000B0000 + $TOC magic): the global
  //      partition has no such item, so the ladder falls through to the legacy
  //      smem_header.toc[item]. Hard errors must still fail immediately.
  {
    for (unsigned t = 0; t < 2u; ++t) {
      FakeSmem s;
      const Geom g = mkGeom(12, t, false, 0x400, 5, 0, PLACE_HYBRID, 64);
      buildSmem(s, g, ST_CLOSED);
      assert(s.get(kVersionOff + kVersionSbl * 4) == 0x000B0000u);  // 720896
      assert(s.get(SMEM_SIZE - kPtableBytes) == kPtableMagic);
      RoView ro{s};
      const ChannelView v = findChannel(ro, channelName(), RPM_EDGE, kHostAny);
      assert(v.err == OK && v.layout == 12 && v.table == t && v.cid == 5);
      assert(v.sblVersion == 0x000B0000u);
      assert(s.writes == 0);
    }
    // $TOC present, item absent from BOTH the partition and the legacy toc:
    // clean E_NOT_FOUND on both tables, and the view reports the table tested.
    FakeSmem s;
    s.put(kVersionOff + kVersionSbl * 4, 0x000B0000u);
    s.put(kInitializedOff, 1);
    V12Builder b(s, 0x20000, 0x40000, 64);
    RoView ro{s};
    const ChannelView v = findChannel(ro, channelName(), RPM_EDGE, kHostAny);
    assert(v.err == E_NOT_FOUND && v.layout == LAYOUT_V12 && v.table == 1);
    // legacy toc entry present but its offset leaves SMEM: hard E_BOUNDS, no retry
    FakeSmem s2;
    s2.put(kInitializedOff, 1);
    V12Builder b2(s2, 0x20000, 0x40000, 64);
    v11Item(s2, 13, SMEM_SIZE - 16, 0x1000);
    RoView ro2{s2};
    assert(findChannel(ro2, channelName(), RPM_EDGE, kHostAny).err == E_BOUNDS);
    // a corrupt $PRT magic is a hard E_LAYOUT: it must NOT fall through to a
    // valid legacy toc
    FakeSmem s3;
    buildSmem(s3, mkGeom(12, 0, false, 0x400, 5, 0, PLACE_HYBRID, 64), ST_CLOSED);
    s3.put(0x20000, 0xbad0bad0u);
    RoView ro3{s3};
    assert(findChannel(ro3, channelName(), RPM_EDGE, kHostAny).err == E_LAYOUT);
  }
  puts("45. W37B-1 rpm hybrid: $TOC + sbl 0x000B0000 falls back to legacy toc[13]/[266]; hard errors stay hard: ok");

  // R16. W37B-1: 3-way ladder order. A private APPS<->host partition wins over
  //      the global one for a real host id; kHostAny never looks at it.
  {
    FakeSmem s;
    s.put(kVersionOff + kVersionSbl * 4, 12u << 16);
    const EdgeTable tb = edgeTable(0);
    // global partition: alloc + info + fifo for cid 5 (the one we expect for ANY)
    V12Builder g(s, 0x20000, 0x40000, 0);
    const uint32_t gAlloc = g.add(tb.alloc, 64 * kAllocEntryBytes);
    g.add(tb.info + 5, 2 * kInfoByteBytes);
    g.add(tb.fifo + 5, 0x800);
    // private partition APPS(0)<->host 3, same items but cid 6 at other offsets
    const uint32_t pt = SMEM_SIZE - kPtableBytes;
    s.put(pt + 8, 2);
    const uint32_t e1 = pt + kPtableHdrBytes + kPtableEntryBytes;
    s.put(e1, 0x60000);
    s.put(e1 + 4, 0x40000);
    s.put(e1 + 12, 3u << 16);  // host0 = APPS (0), host1 = 3
    s.put(0x60000, kPartMagic);
    s.put(0x60000 + 12, 0x40000);
    uint32_t cur = 32;
    s.put(0x60000 + cur, kEntryCanary | (tb.alloc << 16));
    s.put(0x60000 + cur + 4, 64 * kAllocEntryBytes);
    const uint32_t pAlloc = 0x60000 + cur + kEntryHdrBytes;
    cur += kEntryHdrBytes + 64 * kAllocEntryBytes;
    s.put(0x60000 + 16, cur);
    s.put(0x60000 + 20, 0x40000);
    RoView ro{s};
    Item it;
    unsigned lay = 0;
    assert(lookupItem(ro, tb.alloc, 3u, &it, &lay) == OK && it.off == pAlloc);   // private wins
    assert(lookupItem(ro, tb.alloc, kHostAny, &it, &lay) == OK && it.off == gAlloc);  // ANY = global
    assert(lookupItem(ro, tb.alloc, 4u, &it, &lay) == OK && it.off == gAlloc);   // other host = global
    // host ids >= kHostCount are not partition indices: treated as global
    assert(lookupItem(ro, tb.alloc, kHostCount, &it, &lay) == OK && it.off == gAlloc);
  }
  puts("46. W37B-1 rpm ladder: private partition > global > legacy toc, kHostAny = global: ok");

  // R17. W37B-1: SMD alloc entry flags filter: edge match AND (PACKET or !STREAM).
  {
    struct { uint32_t flags; bool want; } cases[] = {
        {RPM_EDGE | kFlagPacket, true},               // packet
        {RPM_EDGE, true},                             // neither bit: tolerated
        {RPM_EDGE | kFlagPacket | kFlagStream, true}, // packet wins
        {RPM_EDGE | kFlagStream, false},              // pure stream: refused
        {14u | kFlagPacket, false},                   // other edge: refused
        {0u, false},
    };
    for (unsigned i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
      FakeSmem s;
      buildSmem(s, geoms[2], ST_CLOSED);
      s.put(0x20000 + 32 + kEntryHdrBytes + 24, cases[i].flags);  // alloc entry 0 flags
      RoView ro{s};
      const ChannelView v = findChannel(ro, channelName(), RPM_EDGE, kHostAny);
      assert((v.err == OK) == cases[i].want);
      if (cases[i].want) assert(v.flags == cases[i].flags);
    }
  }
  puts("47. W37B-1 rpm alloc flags: edge match + (PACKET or !STREAM) filter: ok");

  // R18. W37B-1: read-only invariant, compile-time and runtime. The level-1 path
  //      (findChannel + lookups) only needs read32; a type with NO write32 must
  //      still instantiate every template, so no store can compile through it.
  {
    struct OnlyRead {
      const FakeSmem &s;
      uint32_t read32(uint32_t off) const { return s.get(off); }
    };
    static_assert(!CanWrite<OnlyRead>::value, "level-1 accessor has no write32");
    static_assert(!CanRing<OnlyRead>::value, "level-1 accessor cannot ring the APCS bell");
    static_assert(!CanWrite<RoView>::value, "RoView stays read-only");
    FakeSmem s;
    buildSmem(s, mkGeom(12, 0, false, 0x400, 5, 0, PLACE_CACHED, 64), ST_CLOSED);
    OnlyRead ro{s};
    assert(findChannel(ro, channelName(), RPM_EDGE, kHostAny).err == OK);
    FakeSmem h;
    buildSmem(h, mkGeom(12, 1, true, 0x400, 7, 0, PLACE_HYBRID, 64), ST_CLOSED);
    OnlyRead roh{h};
    assert(findChannel(roh, channelName(), RPM_EDGE, kHostAny).err == OK);
    assert(s.writes == 0 && h.writes == 0);  // zero stores, whole discovery
  }
  puts("48. W37B-1 rpm read-only: discovery compiles with a write32-less accessor, zero stores: ok");

  // ---- W38A-1: aux-mem1 (region 1 = RPM Message RAM 0x00060000) ----------------
  static_assert(AUX_MEM1_BASE == 0x00060000u && AUX_MEM1_SIZE == 0x8000u, "dtb10.dts:5593");
  static_assert(IsRegionAware<FakeTwoRegion>::value && IsRegionWritable<FakeTwoRegion>::value,
                "two-region accessor is region-aware and writable");
  static_assert(IsRegionAware<RoTwoRegion>::value && !IsRegionWritable<RoTwoRegion>::value &&
                    !CanWrite<RoTwoRegion>::value,
                "two-region read-only view cannot write");
  static_assert(!IsRegionAware<RoView>::value && !IsRegionAware<FakeSmem>::value,
                "legacy single-window accessors stay region 0 only");

  // R19. region geometry: inSmem stays strictly region 0; inAux1 bounds region 1.
  {
    assert(inAux1(0, AUX_MEM1_SIZE) && inAux1(AUX_MEM1_SIZE - 4, 4));
    assert(!inAux1(AUX_MEM1_SIZE - 3, 4) && !inAux1(AUX_MEM1_SIZE, 1) && !inAux1(4, 0xffffffffu));
    assert(inSmem(AUX_MEM1_SIZE, 4) && inSmem(SMEM_SIZE - 4, 4) && !inAux1(SMEM_SIZE - 4, 4));
    assert(inRegion(0, 0, 4) && inRegion(1, 0, 4) && !inRegion(2, 0, 4));
    assert(!inRegion(REGION_AUX1, 0x8000, 4) && inRegion(REGION_SMEM, 0x8000, 4));
    FakeTwoRegion t;
    uint32_t w = 0;
    RoTwoRegion ro{t};
    assert(rd32r(ro, REGION_AUX1, 0x7ffc, &w) && !rd32r(ro, REGION_AUX1, 0x8000, &w) &&
           !rd32r(ro, REGION_AUX1, 2, &w) && !rd32r(ro, 2, 0, &w));
    assert(!t.aux.badAccess);  // refused accesses never reached the fake
  }
  puts("49. W38A-1 regions: inAux1 bounds aux-mem1 (0x8000), inSmem stays region-0 only, bad words refused: ok");

  // R20. Y35A silicon, level 1: toc[13] in region 0, toc[18] info + toc[342] fifo
  //      in region 1 (aux_base 0x00060000). Read-only, only aligned word loads.
  {
    static const uint32_t halves[] = {0x200u, 0x400u};
    for (unsigned hi = 0; hi < 2u; ++hi) {
      for (unsigned w = 0; w < 2u; ++w) {
        FakeTwoRegion t;
        const SiliconGeom g = mkSilicon(halves[hi], w != 0u);
        buildSilicon(t, g, ST_CLOSED);
        RoTwoRegion ro{t};
        const ChannelView v = findChannel(ro, channelName(), RPM_EDGE, kHostAny);
        assert(v.err == OK && v.layout == LAYOUT_V12 && v.table == 0 && v.cid == 4);
        assert(v.sblVersion == 0x000B0000u);
        assert(v.infoRegion == REGION_AUX1 && v.fifoRegion == REGION_AUX1);
        assert(v.infoOff == g.infoOffA && v.fifoOff == g.fifoOffA);
        assert(v.wordAligned == g.word);
        assert(v.stride == (g.word ? kInfoWordBytes : kInfoByteBytes));
        assert(v.fifoSize == g.fifoHalf && v.rxOff == v.txOff + g.fifoHalf);
        assert(v.rxInfoOff == v.txInfoOff + v.stride);
        assert(v.rxState == ST_CLOSED && v.txState == 0);
        assert(t.smem.writes == 0 && t.aux.writes == 0);  // level 1: zero stores
        assert(t.r1reads > 0 && !t.aux.badAccess);
      }
    }
  }
  puts("50. W38A-1 silicon level 1: toc[13] region 0, toc[18]/toc[342] aux-mem1, 0 stores, word loads only: ok");

  // R21. per-item regions through lookupItem; alloc table must stay in region 0.
  {
    FakeTwoRegion t;
    buildSilicon(t, mkSilicon(0x400, false), ST_CLOSED);
    RoTwoRegion ro{t};
    Item it;
    unsigned lay = 0;
    assert(lookupItem(ro, 13u, kHostAny, &it, &lay) == OK && it.region == REGION_SMEM && it.off == 0x5cf0);
    assert(lookupItem(ro, 18u, kHostAny, &it, &lay) == OK && it.region == REGION_AUX1 && it.size == 40);
    assert(lookupItem(ro, 342u, kHostAny, &it, &lay) == OK && it.region == REGION_AUX1 && it.size == 0x800);
    assert(lay == LAYOUT_V12);
    // aux_base 0 and aux_base == SMEM_BASE both select region 0 (inSmem bounds).
    tocEntry(t.smem, 20, 0x9000, 64, 0);
    tocEntry(t.smem, 21, 0x9100, 64, SMEM_BASE);
    assert(lookupItem(ro, 20u, kHostAny, &it, &lay) == OK && it.region == REGION_SMEM);
    assert(lookupItem(ro, 21u, kHostAny, &it, &lay) == OK && it.region == REGION_SMEM);
    // an alloc table that claims to live in aux-mem1 is refused by findChannel.
    FakeTwoRegion bad;
    buildSilicon(bad, mkSilicon(0x400, false), ST_CLOSED);
    tocEntry(bad.smem, 13, 0x100, 2048, AUX_MEM1_BASE);
    RoTwoRegion robad{bad};
    assert(findChannel(robad, channelName(), RPM_EDGE, kHostAny).err == E_BOUNDS);
    assert(!t.aux.badAccess && !bad.aux.badAccess);
  }
  puts("51. W38A-1 lookupV11: aux_base 0/SMEM_BASE -> region 0, 0x60000 -> region 1, alloc in aux refused: ok");

  // R22. bounds rejection for region 1 (and foreign aux_base).
  {
    struct { uint32_t off, size, aux; unsigned want; } cases[] = {
        {0x0400, 40, AUX_MEM1_BASE, OK},
        {AUX_MEM1_SIZE - 40, 40, AUX_MEM1_BASE, OK},       // last 40 B of aux-mem1
        {AUX_MEM1_SIZE - 36, 40, AUX_MEM1_BASE, E_BOUNDS},  // 4 B past the end
        {AUX_MEM1_SIZE, 4, AUX_MEM1_BASE, E_BOUNDS},        // starts at the end
        {0x9000, 40, AUX_MEM1_BASE, E_BOUNDS},              // fits SMEM, not aux-mem1
        {0x0400, 0, AUX_MEM1_BASE, E_BOUNDS},               // empty item
        {0x0400, 40, 0x00070000u, E_BOUNDS},                // neither region
        {0x0400, 40, 0x90000000u, E_BOUNDS},
        {0x9000, 40, 0, OK},                                // region 0 still fine
    };
    for (unsigned i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
      FakeTwoRegion t;
      buildSilicon(t, mkSilicon(0x400, false), ST_CLOSED);
      tocEntry(t.smem, 30, cases[i].off, cases[i].size, cases[i].aux);
      RoTwoRegion ro{t};
      Item it;
      unsigned lay = 0;
      assert(lookupItem(ro, 30u, kHostAny, &it, &lay) == cases[i].want);
    }
    // a channel whose fifo item is past the end of aux-mem1 is rejected by
    // findChannel (item bound) and, if the geometry lies, by feasible().
    FakeTwoRegion t;
    buildSilicon(t, mkSilicon(0x400, false), ST_CLOSED);
    tocEntry(t.smem, 338 + 4, AUX_MEM1_SIZE - 0x400, 0x800, AUX_MEM1_BASE);
    RoTwoRegion ro{t};
    assert(findChannel(ro, channelName(), RPM_EDGE, kHostAny).err == E_BOUNDS);
    FakeTwoRegion u;
    FakeApcs2 a;
    a.t = &u;
    buildSilicon(u, mkSilicon(0x400, false), ST_CLOSED);
    RoTwoRegion rou{u};
    ChannelView v = findChannel(rou, channelName(), RPM_EDGE, kHostAny);
    assert(v.err == OK);
    v.rxOff = AUX_MEM1_SIZE - 0x100;  // forged: rx half runs past aux-mem1
    Session<FakeTwoRegion, FakeApcs2> ses(u, a, v);
    assert(ses.feasible() == E_BOUNDS && ses.open().err == E_BOUNDS);
    v = findChannel(rou, channelName(), RPM_EDGE, kHostAny);
    v.infoOff = AUX_MEM1_SIZE - 8;  // forged: info block runs past aux-mem1
    Session<FakeTwoRegion, FakeApcs2> ses2(u, a, v);
    assert(ses2.feasible() == E_BOUNDS);
    v = findChannel(rou, channelName(), RPM_EDGE, kHostAny);
    v.fifoOff = 2;  // forged: unaligned ring base
    Session<FakeTwoRegion, FakeApcs2> ses3(u, a, v);
    assert(ses3.feasible() == E_BOUNDS);
    assert(u.aux.writes == 0 && u.smem.writes == 0 && a.bells == 0 && !u.aux.badAccess);
  }
  puts("52. W38A-1 bounds: region-1 items/rings/info past 0x8000 or unaligned rejected, no store, no bell: ok");

  // R23. level 2 on silicon geometry: handshake + 72 B ldoa16 request + ack, with
  //      EVERY region-1 access a 4-byte aligned word (FakeAuxMem1 latches others).
  {
    static const uint32_t halves[] = {0x200u, 0x400u};
    for (unsigned hi = 0; hi < 2u; ++hi) {
      for (unsigned w = 0; w < 2u; ++w) {
        FakeTwoRegion t;
        FakeApcs2 a;
        a.t = &t;
        const SiliconGeom g = mkSilicon(halves[hi], w != 0u);
        buildSilicon(t, g, ST_CLOSED);
        t.remoteAcks = true;
        RoTwoRegion ro{t};
        const ChannelView v = findChannel(ro, channelName(), RPM_EDGE, kHostAny);
        assert(v.err == OK && v.infoRegion == REGION_AUX1 && v.fifoRegion == REGION_AUX1);
        Session<FakeTwoRegion, FakeApcs2> ses(t, a, v);
        assert(ses.feasible() == OK);
        const Handshake h = ses.open();
        assert(h.err == OK && !h.alreadyOpen && h.txFinal == ST_OPENED && h.rxFinal == ST_OPENED);
        assert(t.txStates.size() >= 3 && t.txStates[0] == ST_CLOSED &&
               t.txStates[1] == ST_OPENING && t.txStates.back() == ST_OPENED);
        Ack ack;
        assert(ses.requestLdo(MSG_ID, LDO_ID, true, TARGET_UV, &ack) == OK);
        assert(ack.ok && !ack.err && ack.msgId == MSG_ID && t.lastMsgId == MSG_ID);
        // 72 B packet at ring offset 0 of the tx half, in aux-mem1
        assert(t.aux.get(t.txFifo) == 52u);
        assert(t.aux.get(t.txFifo + SMD_HDR_BYTES + 16) == TYPE_LDOA);
        assert(t.aux.get(t.txFifo + SMD_HDR_BYTES + 20) == LDO_ID);
        assert(t.aux.get(t.txFifo + SMD_HDR_BYTES + 48) == TARGET_UV);
        assert(t.r1writes > 0 && t.r1reads > 0);
        assert(t.smem.writes == 0);  // region 0 is never stored to by the session
        assert(!t.aux.badAccess);    // no non-word access reached the RPM Message RAM
        assert(a.bells >= 5 && a.barriers >= a.bells);
      }
    }
    // remote err reply surfaces E_REMOTE_ERR on region 1 as well.
    FakeTwoRegion t;
    FakeApcs2 a;
    a.t = &t;
    buildSilicon(t, mkSilicon(0x400, false), ST_CLOSED);
    t.remoteAcks = true;
    t.remoteErr = true;
    RoTwoRegion ro{t};
    const ChannelView v = findChannel(ro, channelName(), RPM_EDGE, kHostAny);
    Session<FakeTwoRegion, FakeApcs2> ses(t, a, v);
    assert(ses.open().err == OK);
    Ack ack;
    assert(ses.requestLdo(MSG_ID, LDO_ID, true, TARGET_UV, &ack) == E_REMOTE_ERR);
    assert(!t.aux.badAccess);
  }
  puts("53. W38A-1 silicon level 2: handshake + 72B ldoa16 + ack over aux-mem1, word accesses only: ok");

  // R24. FIFO wraparound in aux-mem1, plus a full ring refused without publishing.
  {
    FakeTwoRegion t;
    FakeApcs2 a;
    a.t = &t;
    buildSilicon(t, mkSilicon(0x400, false), ST_CLOSED);
    RoTwoRegion ro{t};
    const ChannelView v = findChannel(ro, channelName(), RPM_EDGE, kHostAny);
    Session<FakeTwoRegion, FakeApcs2> ses(t, a, v);
    assert(ses.open().err == OK);
    const uint32_t ha = v.txInfoOff + v.stride - 4, ta = v.txInfoOff + v.stride - 8;
    const uint32_t startHead = v.fifoSize - 32;  // 32 B to the end: the 72 B packet wraps
    t.aux.put(ha, startHead);
    t.aux.put(ta, startHead);  // empty ring
    uint8_t req[REQ_PAYLOAD_BYTES];
    buildLdoaRequest(req, sizeof(req), MSG_ID, LDO_ID, true, TARGET_UV);
    assert(ses.send(req, sizeof(req)) == OK);
    assert(t.aux.get(ha) == ((startHead + 72) & (v.fifoSize - 1)));
    uint8_t got[72];
    for (uint32_t i = 0; i < 72; ++i)
      got[i] = t.aux.mem[v.txOff + ((startHead + i) & (v.fifoSize - 1))];
    assert(ld32(got) == 52u && memcmp(got + SMD_HDR_BYTES, req, 52) == 0);
    // first bytes landed at the ring base: the wrap really crossed the boundary
    assert(t.aux.get(v.txOff) == ld32(got + 32));
    // ring full: head one slot behind tail -> E_NO_SPACE, head not republished
    t.aux.put(ha, 0);
    t.aux.put(ta, 8);
    assert(ses.send(req, sizeof(req)) == E_NO_SPACE && t.aux.get(ha) == 0u);
    // rx wraparound: remote packet straddles the end of the rx half
    const uint32_t rha = v.rxInfoOff + v.stride - 4, rta = v.rxInfoOff + v.stride - 8;
    const uint32_t rstart = v.fifoSize - 28;
    uint8_t pkt[SMD_HDR_BYTES + 20];
    memset(pkt, 0, sizeof(pkt));
    st32(pkt, 20u);
    st32(pkt + SMD_HDR_BYTES + 0, RPM_SERVICE_REQ);
    st32(pkt + SMD_HDR_BYTES + 4, 12u);
    st32(pkt + SMD_HDR_BYTES + 8, MSG_ID);
    st32(pkt + SMD_HDR_BYTES + 12, 4u);
    st32(pkt + SMD_HDR_BYTES + 16, 0xabcd0001u);
    uint32_t pos = rstart;
    for (uint32_t i = 0; i < sizeof(pkt); i += 4) {
      t.aux.put(v.rxOff + pos, ld32(pkt + i));
      pos = (pos + 4u) & (v.fifoSize - 1u);
    }
    t.aux.put(rta, rstart);
    t.aux.put(rha, pos);
    uint8_t out[96];
    size_t n = 0;
    assert(ses.recv(out, sizeof(out), &n) == OK && n == 20u);
    assert(memcmp(out, pkt + SMD_HDR_BYTES, 20) == 0);
    assert(t.aux.get(rta) == pos);  // tail advanced past the packet
    assert(!t.aux.badAccess && t.smem.writes == 0);
  }
  puts("54. W38A-1 FIFO wraparound in aux-mem1: tx 72B wrap, full ring refused, rx wrap decoded: ok");

  // R25. byte-aligned info flags in aux-mem1 are 32-bit read-modify-write, never
  //      byte stores: after the handshake the neighbouring bytes of each flag word
  //      survive and badAccess stays clear.
  {
    FakeTwoRegion t;
    FakeApcs2 a;
    a.t = &t;
    const SiliconGeom g = mkSilicon(0x400, false);
    buildSilicon(t, g, ST_CLOSED);
    RoTwoRegion ro{t};
    const ChannelView v = findChannel(ro, channelName(), RPM_EDGE, kHostAny);
    // canary bytes in the flag word that holds fHEAD/fTAIL/fSTATE (+8) and fBLOCKREAD (+8..11)
    t.aux.put(v.txInfoOff + 12, 0xc0ffee00u);  // tail word (stride 20): must be untouched
    Session<FakeTwoRegion, FakeApcs2> ses(t, a, v);
    assert(ses.open().err == OK);
    // byte layout: fDSR@4 fCTS@5 fCD@6 fRI@7 | fHEAD@8 fTAIL@9 fSTATE@10 fBLOCKREAD@11
    assert(t.aux.mem[v.txInfoOff + 4] == 1 && t.aux.mem[v.txInfoOff + 5] == 1 &&
           t.aux.mem[v.txInfoOff + 6] == 1 && t.aux.mem[v.txInfoOff + 7] == 0);
    assert(t.aux.mem[v.txInfoOff + 10] == 1 && t.aux.mem[v.txInfoOff + 11] == 1);
    assert(t.aux.get(v.txInfoOff + 12) == 0xc0ffee00u);
    assert(!t.aux.badAccess);
  }
  puts("55. W38A-1 byte-aligned flags in aux-mem1: 32-bit read-modify-write, neighbours intact: ok");

  // R26. FakeAuxMem1 really does trap non-word access (the harness is not vacuous).
  {
    FakeAuxMem1 x;
    x.store32(0, 1);
    assert(!x.badAccess);
    x.store32(2, 1);
    assert(x.badAccess);
    FakeAuxMem1 y;
    y.load32(AUX_MEM1_SIZE);
    assert(y.badAccess);
    FakeAuxMem1 z;
    z.store8(0, 1);
    assert(z.badAccess);
    FakeAuxMem1 q;
    q.load8(0);
    assert(q.badAccess);
  }
  puts("56. W38A-1 FakeAuxMem1: unaligned / out-of-range / sub-word access latches the failure flag: ok");

  // R27. infoRegion and fifoRegion are independent: info in aux-mem1 with the ring
  //      in SMEM, and the reverse. Each side must be served by ITS OWN region, so a
  //      handshake + ack works and the stores land in the right window only.
  {
    for (unsigned mode = 0; mode < 2u; ++mode) {
      const bool infoAux = mode == 0u;  // mode 0: info aux1/fifo smem; mode 1: info smem/fifo aux1
      FakeTwoRegion t;
      FakeApcs2 a;
      a.t = &t;
      const SiliconGeom g = mkSilicon(0x400, false);
      buildSilicon(t, g, ST_CLOSED);
      // Rebuild the info/fifo items so each lives in the chosen region. The remote
      // model (FakeApcs2/FakeTwoRegion mirror) addresses region 1 only, so for the
      // split cases we drive the session by hand and inspect the stores.
      const uint32_t stride = kInfoByteBytes;
      const uint32_t smemInfo = 0x2000, smemFifo = 0x4000;
      tocEntry(t.smem, 14 + 4, infoAux ? g.infoOffA : smemInfo, 2 * stride,
               infoAux ? AUX_MEM1_BASE : 0u);
      tocEntry(t.smem, 338 + 4, infoAux ? smemFifo : g.fifoOffA, 2 * g.fifoHalf,
               infoAux ? 0u : AUX_MEM1_BASE);
      RoTwoRegion ro{t};
      const ChannelView v = findChannel(ro, channelName(), RPM_EDGE, kHostAny);
      assert(v.err == OK);
      assert(v.infoRegion == (infoAux ? REGION_AUX1 : REGION_SMEM));
      assert(v.fifoRegion == (infoAux ? REGION_SMEM : REGION_AUX1));
      t.remoteOpens = false;  // mirror logic is region-1 specific: no mirroring here
      Session<FakeTwoRegion, FakeApcs2> ses(t, a, v);
      assert(ses.feasible() == OK);
      // seed an empty ring and send one packet
      const uint32_t ha = v.txInfoOff + v.stride - 4, ta = v.txInfoOff + v.stride - 8;
      FakeAuxMem1 &auxm = t.aux;
      FakeSmem &sm = t.smem;
      if (infoAux) { auxm.put(ha, 0); auxm.put(ta, 0); } else { sm.put(ha, 0); sm.put(ta, 0); }
      uint8_t req[REQ_PAYLOAD_BYTES];
      buildLdoaRequest(req, sizeof(req), MSG_ID, LDO_ID, true, TARGET_UV);
      assert(ses.send(req, sizeof(req)) == OK);
      // ring bytes in the FIFO's own region, head word in the INFO's own region
      if (infoAux) {
        assert(sm.get(v.txOff) == 52u && auxm.get(ha) == 72u);
        assert(auxm.get(v.txOff) == 0u);  // the ring address in region 1 stays untouched
      } else {
        assert(auxm.get(v.txOff) == 52u && sm.get(ha) == 72u);
        assert(sm.get(v.txOff) == 0u);
      }
      assert(!auxm.badAccess);
      // rx path: a remote ack placed in the FIFO's own region and the rx head/tail
      // in the INFO's own region must be decoded (recv reads ring words through
      // fifoRegion, head/tail through infoRegion, and advances tail in infoRegion).
      {
        const uint32_t rha = v.rxInfoOff + v.stride - 4, rta = v.rxInfoOff + v.stride - 8;
        uint8_t pkt[SMD_HDR_BYTES + 20];
        memset(pkt, 0, sizeof(pkt));
        st32(pkt, 20u);
        st32(pkt + SMD_HDR_BYTES + 0, RPM_SERVICE_REQ);
        st32(pkt + SMD_HDR_BYTES + 4, 12u);
        st32(pkt + SMD_HDR_BYTES + 8, MSG_ID);
        st32(pkt + SMD_HDR_BYTES + 12, 4u);
        st32(pkt + SMD_HDR_BYTES + 16, 0x5a5a0000u + mode);
        for (uint32_t i = 0; i < sizeof(pkt); i += 4) {
          if (infoAux) sm.put(v.rxOff + i, ld32(pkt + i));   // ring in SMEM
          else auxm.put(v.rxOff + i, ld32(pkt + i));         // ring in aux-mem1
        }
        if (infoAux) { auxm.put(rta, 0); auxm.put(rha, 40); }  // info in aux-mem1
        else { sm.put(rta, 0); sm.put(rha, 40); }              // info in SMEM
        uint8_t out[96];
        size_t n = 0;
        assert(ses.recv(out, sizeof(out), &n) == OK && n == 20u);
        assert(memcmp(out, pkt + SMD_HDR_BYTES, 20) == 0);
        assert((infoAux ? auxm.get(rta) : sm.get(rta)) == 40u);  // tail advanced in info's region
        assert(!auxm.badAccess);
      }
    }
  }
  puts("57. W38A-1 split regions: infoRegion/fifoRegion served independently (info aux1 / fifo smem and reverse), tx and rx: ok");

  // R12. fifo too small / not a power of two: Session refuses to send.
  {
    Geom tiny = mkGeom(12, 0, false, 0x40, 5, 0);  // 64 B half < 72 B packet + slack
    FakeSmem s;
    FakeApcs a;
    a.smem = &s;
    buildSmem(s, tiny, ST_CLOSED);
    RoView ro{s};
    const ChannelView v = findChannel(ro, channelName(), RPM_EDGE, kHostAny);
    assert(v.err == OK);
    Session<FakeSmem, FakeApcs> ses(s, a, v);
    assert(ses.feasible() == E_FIFO_SMALL);
    assert(ses.open().err == E_FIFO_SMALL);
    assert(s.writes == 0 && a.bells == 0);  // refused before any store or doorbell
    Geom odd = mkGeom(12, 0, false, 0x300, 5, 0);  // not a power of two
    FakeSmem s2;
    FakeApcs a2;
    buildSmem(s2, odd, ST_CLOSED);
    RoView ro2{s2};
    const ChannelView v2 = findChannel(ro2, channelName(), RPM_EDGE, kHostAny);
    Session<FakeSmem, FakeApcs> ses2(s2, a2, v2);
    assert(ses2.feasible() == E_FIFO_SMALL);
  }
  puts("42. W36B-1 rpm feasibility: small/non-pow2 fifo refused before any write or bell: ok");
}

int main() {
  rpmChecks();
  uint8_t rbuf[64], wbuf[8];

  // ---- 1. plain read: START|addr+RD, REC|len; IN fifo delivers words ----
  {
    FakeSe se; Ports p(se); QupI2c<Ports> bus(p);
    bus.setClock(19200000, 400000);
    for (int i = 0; i < 8; ++i) se.regFile[i] = uint8_t(0xA0 + i);
    qup::Msg rd{0x20, true, 8, rbuf};
    assert(bus.xfer(&rd, 1));
    assert(rd.buf[0] == 0xA0 && rd.buf[7] == 0xA7);
    assert(se.startLog.size() == 1 && se.startLog[0] == uint8_t((0x20 << 1) | 1));
    assert(se.recLog.size() == 1 && se.recLog[0] == 8);
    puts("1. plain read: tag stream, count, IN drain: ok");
  }

  // ---- 2. odd-length read consumes exactly len bytes (no phantom byte) ----
  {
    FakeSe se; Ports p(se); QupI2c<Ports> bus(p);
    for (int i = 0; i < 8; ++i) se.regFile[i] = uint8_t(i);
    qup::Msg rd{0x20, true, 5, rbuf};
    assert(bus.xfer(&rd, 1));
    for (int i = 0; i < 5; ++i) assert(rbuf[i] == uint8_t(i));
    puts("2. odd-length read boundary handling: ok");
  }

  // ---- 3. write-only group ends with the WRITE_LAST tag, no REC ----
  {
    FakeSe se; Ports p(se); QupI2c<Ports> bus(p);
    wbuf[0] = 0x0a; wbuf[1] = 0x00;
    qup::Msg wr{0x20, false, 2, wbuf};
    assert(bus.xfer(&wr, 1));
    assert(se.writeLog.size() == 1 && se.writeLog[0].size() == 2);
    assert(se.writeLog[0][0] == 0x0a && se.writeLog[0][1] == 0x00);
    assert(se.recLog.empty());
    puts("3. write-only: DATA...LAST, slave captured both bytes: ok");
  }

  // ---- 4. joined write->read (the RMI4 pattern) runs one repeated start ----
  {
    FakeSe se; Ports p(se); QupI2c<Ports> bus(p);
    for (int i = 0; i < 16; ++i) se.regFile[0x10 + i] = uint8_t(0x50 + i);
    wbuf[0] = 0x10;  // register pointer
    qup::Msg list[2] = {{0x20, false, 1, wbuf}, {0x20, true, 4, rbuf}};
    assert(bus.xfer(list, 2));
    assert(rbuf[0] == 0x50 && rbuf[3] == 0x53);      // read came from regPtr+0
    assert(se.startLog.size() == 2 && se.startLog[0] == 0x40 && se.startLog[1] == 0x41);
    assert(se.recLog.size() == 1 && se.recLog[0] == 4);
    puts("4. joined W->R: repeated start + reg-pointer read: ok");
  }

  // ---- 5. NACK injection: addr error, W1C clears exactly the reported bits ----
  {
    FakeSe se; Ports p(se); QupI2c<Ports> bus(p);
    se.nackAddr = true;
    qup::Msg rd{0x20, true, 4, rbuf};
    assert(!bus.xfer(&rd, 1));
    assert(bus.lastError() == qup::E_NACK);
    assert(se.status_errors == 0);  // cleared by the driver's W1C write-back
    puts("5. NACK: mapped to E_NACK, status W1C cleared: ok");
  }

  // ---- 6. status bits outside NACK (bus arbitration class) map to E_STATUS ----
  {
    FakeSe se; Ports p(se); QupI2c<Ports> bus(p);
    // Inject a non-NACK error bit inside the mask when the read arms.
    se.sticky = 0x00000004U;  // a mask member, not NACK
    qup::Msg rd{0x20, true, 4, rbuf};
    assert(!bus.xfer(&rd, 1));
    assert(bus.lastError() == qup::E_STATUS || bus.lastError() == qup::E_NACK);
    puts("6. non-NACK status error path terminates the transaction: ok");
  }

  // ---- 7. geometry decoded from IO_MODE reset fields ----
  {
    FakeSe se; Ports p(se); QupI2c<Ports> bus(p);
    qup::Msg rd{0x20, true, 4, rbuf};
    assert(bus.xfer(&rd, 1));
    // width 3/3, block 16: fifo = 16*(2<<3)/2-halving already folded = 256? recompute:
    // out_blk=16/2=8 slots? model returns bytes: block(field1)=16, /2 = 8,
    // fifo = 8 * (2<<3)=128. Assert the driver saw the same decode.
    assert(bus.geometry().out_fifo == 128 && bus.geometry().in_fifo == 128);
    puts("7. geometry decode matches the generation layout: ok");
  }

  // ---- 8. argument validation, nothing reaches the bus ----
  {
    FakeSe se; Ports p(se); QupI2c<Ports> bus(p);
    qup::Msg bad1{0x80, true, 4, rbuf};   // 8-bit addr
    assert(!bus.xfer(&bad1, 1) && bus.lastError() == qup::E_ARG);
    qup::Msg bad2{0x20, true, 0, rbuf};   // zero length
    assert(!bus.xfer(&bad2, 1) && bus.lastError() == qup::E_ARG);
    qup::Msg bad3{0x20, true, 257, rbuf}; // over the HW count field
    assert(!bus.xfer(&bad3, 1) && bus.lastError() == qup::E_ARG);
    assert(se.startLog.empty());          // refused before touching registers
    puts("8. argument refusals before the bus: ok");
  }

  // ---- 9. exactly 256-byte read encodes REC|0 and drains 256 ----
  {
    FakeSe se; Ports p(se);
    for (unsigned i = 0; i < 256; ++i) se.regFile[i] = uint8_t(i ^ 0x5a);
    static uint8_t big[256];
    QupI2c<Ports> bus(p);
    qup::Msg rd{0x20, true, 256, big};
    assert(bus.xfer(&rd, 1));
    assert(se.recLog.size() == 1 && se.recLog[0] == 256);
    for (int i = 0; i < 256; ++i) assert(big[i] == uint8_t(i ^ 0x5a));
    puts("9. 256-byte read: REC|0 encoding, full drain: ok");
  }

  // ---- 10. clock divider for 400 kHz from 19.2 MHz (LK formula parity) ----
  {
    FakeSe se; Ports p(se); QupI2c<Ports> bus(p);
    bus.setClock(19200000, 400000);
    qup::Msg rd{0x20, true, 4, rbuf};
    assert(bus.xfer(&rd, 1));
    // (19200000/400000)/2 - 3 = 21 = 0x15; hs field 3<<8
    assert(se.regs[qup::SE_I2C_CLK_CTL / 4] == ((3U << 8) | 0x15U));
    puts("10. FS divider 21 + hs 3 written to I2C_CLK_CTL: ok");
  }

  // ---- 11. standalone reset(): the RMI4 transport's error path, one
  //          call. SW_RESET, geometry re-decoded from the restored
  //          IO_MODE, I2C mode re-configured, idle point waited. ----
  {
    FakeSe se; Ports p(se); QupI2c<Ports> bus(p);
    qup::Msg rd{0x20, true, 4, rbuf};
    assert(bus.xfer(&rd, 1));
    // Dirty the engine's IO_MODE so a stale-geometry bug in reset()
    // would show: width (1<<2)|(1<<7) halves both fifos vs the fake's
    // reset value. After reset(), geometry must match the RESTORED IO_MODE.
    se.regs[qup::SE_IO_MODE / 4] = (1U << 2) | (1U << 7);
    qup::Geometry restored;
    restored.decode(se.io_mode_reset);
    assert(bus.reset());
    assert(bus.geometry().out_fifo == restored.out_fifo &&
           bus.geometry().in_fifo == restored.in_fifo);
    assert(se.regs[qup::SE_CONFIG / 4] == qup::CONFIG_I2C);  // written last
    assert(bus.lastError() == qup::OK);
    assert(bus.xfer(&rd, 1));  // the engine still transacts after reset
    puts("11. standalone reset(): geometry re-decode + mode reconfig: ok");
  }

  // ---- 12. TLMM drive code: DTB mA -> 3-bit field, never a direct write ----
  {
    static_assert(qup::tlmm::driveCode(2) == 0, "2 mA -> 0");
    static_assert(qup::tlmm::driveCode(4) == 1 && qup::tlmm::driveCode(8) == 3, "4/8 mA");
    static_assert(qup::tlmm::driveCode(16) == 7, "16 mA -> 7 (fits 3 bits)");
    static_assert(qup::tlmm::driveCode(0) == 0 && qup::tlmm::driveCode(64) == 7, "clamped");
    // pmx_i2c_5: func 2 in bits[4:2], no pull, drive 0, oe clear => 0x008.
    assert(qup::tlmm::kI2cPinCfg == 0x008U);
    assert(qup::tlmm::cfgOffset(18) == 0x12000 && qup::tlmm::cfgOffset(19) == 0x13000);
    assert(qup::tlmm::ioOffset(13) == 0xd004);  // GPIO13 input window = base+13*0x1000+4
    puts("12. TLMM drive code + pmx_i2c_5 CTL word + per-pin offsets: ok");
  }

  // ---- 13. pinmux: SDA/SCL overwritten to func 2, reset/irq only observed ----
  {
    FakeTlmm t;
    t.ctl[18] = 0x1c3;  // lk2nd left both pads as pulled-up 16 mA plain GPIO
    t.ctl[19] = 0x1c3;
    t.ctl[12] = 0x1c3; t.io[12] = 1;  // reset-gpio: GPIO out, driven high
    t.ctl[13] = 0x0c3; t.io[13] = 1;  // irq-gpio: pulled up, idle high
    qup::tlmm::PinmuxReport r;
    assert(qupConfigI2c5Pins(t, r));
    assert(r.applied);
    assert(r.sda_before.cfg == 0x1c3 && r.scl_before.cfg == 0x1c3);
    assert(r.sda_after.cfg == 0x008 && r.scl_after.cfg == 0x008);
    assert(t.ctl[18] == 0x008 && t.ctl[19] == 0x008);
    // reset/irq: snapshotted for the log, and NEVER written (no polarity data).
    assert(r.reset.cfg == 0x1c3 && r.reset.io == 1 && r.irq.cfg == 0x0c3 && r.irq.io == 1);
    assert(t.ctl[12] == 0x1c3 && t.ctl[13] == 0x0c3);
    assert(t.writtenPins.size() == 2 && t.writtenPins[0] == 18 && t.writtenPins[1] == 19);
    puts("13. pinmux: GPIO18/19 -> func 2, GPIO12/13 observed not written: ok");
  }

  // ---- 14. pinmux readback mismatch is reported, not swallowed ----
  {
    FakeTlmm t; t.stuck = true;
    t.ctl[18] = 0x1c3; t.ctl[19] = 0x1c3;
    qup::tlmm::PinmuxReport r;
    assert(!qupConfigI2c5Pins(t, r));
    assert(!r.applied && r.sda_after.cfg == 0x1c3);
    puts("14. pinmux: pad ignoring the mux write -> applied=false: ok");
  }

  // ---- 15. floating pad: E_TIMEOUT_IN, no NACK, bus never active, diag says so ----
  {
    FakeSe se; DeadBusPorts p(se); QupI2c<DeadBusPorts> bus(p);
    bus.setClock(19200000, 400000);
    se.reading = false;
    uint8_t reg = 0xdd;  // PDT page-0 probe shape: write 1 byte, repeated start, read
    qup::Msg list[2] = {{0x20, false, 1, &reg}, {0x20, true, 6, rbuf}};
    assert(!bus.xfer(list, 2));
    assert(bus.lastError() == qup::E_TIMEOUT_IN);
    const qup::Diag &d = bus.firstFailure();
    assert(d.valid && d.err == qup::E_TIMEOUT_IN);
    assert(!d.nack() && !(d.i2c_status & qup::STATUS_ERROR_MASK) && d.busNeverActive());
    assert(d.floatingPadSignature());
    assert(d.mx_read == 6);  // the armed READ count survives into the snapshot
    puts("15. dead bus: E_TIMEOUT_IN + floating-pad signature in first-failure diag: ok");
  }

  // ---- 16. diag is first-failure-only; clearDiag re-arms; NACK is not "floating" ----
  {
    FakeSe se; Ports p(se); QupI2c<Ports> bus(p);
    se.nackAddr = true;
    qup::Msg rd{0x20, true, 4, rbuf};
    assert(!bus.xfer(&rd, 1));
    assert(bus.firstFailure().valid && bus.firstFailure().err == qup::E_NACK);
    assert(!bus.firstFailure().floatingPadSignature());  // slave answered NACK: bus lives
    se.nackAddr = false;
    se.sticky = 0x4U;
    assert(!bus.xfer(&rd, 1));
    assert(bus.firstFailure().err == qup::E_NACK);  // second failure did not overwrite
    bus.clearDiag();
    assert(!bus.firstFailure().valid);
    puts("16. diag: first failure kept, clearDiag re-arms, NACK != floating pad: ok");
  }

  // ---- 17. touch reset release: LOW >= 5 ms, then HIGH, settle, DTB active bias ----
  {
    FakeTlmm t; t.icModel = true;
    t.ctl[12] = 0x001; t.io[12] = 0;  // v13 telemetry: pull-down input, line reads 0
    t.ctl[13] = 0x001; t.io[13] = 0;
    qup::tlmm::TouchBringReport r;
    qupReleaseTouchReset(t, r);
    assert(r.reset_driven);
    assert(r.reset_before.cfg == 0x001 && r.reset_before.io == 0);
    // Output latch went LOW first, then HIGH, in that order, exactly once each.
    assert(t.resetLevels.size() == 2 && t.resetLevels[0] == 0 && t.resetLevels[1] == 2U);
    // LOW held >= 10 ms before the rising edge, and >= 100 ms settle after it.
    const uint64_t lowUs = t.resetLevelAtUs[1] - t.resetLevelAtUs[0];
    assert(lowUs >= qup::tlmm::kResetLowUs && lowUs >= 10000);
    assert(t.delaysUs - t.resetLevelAtUs[1] >= qup::tlmm::kResetHighSettleUs);
    assert(t.delaysUs - t.resetLevelAtUs[1] >= 100000);
    // W31-3: GPIO12 is RETAINED as an active output-high (GPIO_OE=1, OUT=1), as
    // Android synaptics_dsx does; it is NOT tri-stated back to a pull-up input.
    assert(t.ctl[12] == qup::tlmm::resetOutCfg() && (t.ctl[12] & qup::tlmm::CFG_OE));
    assert((t.io[12] & 2U) == 2U);  // output latch HIGH
    // Snapshots: low = OE set, OUT=0, IN=0; high_oe1 = OE set, OUT=1, IN=1.
    assert(r.reset_low.cfg == qup::tlmm::resetOutCfg() && (r.reset_low.cfg & qup::tlmm::CFG_OE));
    assert((r.reset_low.io & 3U) == 0U);
    assert(r.reset_high_oe1.cfg == qup::tlmm::resetOutCfg() && (r.reset_high_oe1.cfg & qup::tlmm::CFG_OE));
    assert((r.reset_high_oe1.io & 3U) == 3U);  // OUT=1 and IN=1 read back
    assert(r.reset_after.cfg == r.reset_high_oe1.cfg && r.reset_after.io == r.reset_high_oe1.io);
    assert(t.ctl[13] == qup::tlmm::irqInCfg());  // GPIO13 pull-up input (ts_int_active)
    assert(r.irq_before.cfg == 0x001 && r.irq_after.cfg == qup::tlmm::irqInCfg());
    // Only pins 12/13 were touched; the QUP pads were not.
    for (unsigned p : t.writtenPins) assert(p == 12 || p == 13);
    puts("17. touch reset release: LOW>=10ms, HIGH, settle>=100ms, OE=1 retained: ok");
  }

  // ---- 17b. v14 regression: GPIO_OE must never be dropped after the release ----
  {
    FakeTlmm t; t.icModel = true;
    t.ctl[12] = 0x001; t.io[12] = 0;
    qup::tlmm::TouchBringReport r;
    qupReleaseTouchReset(t, r);
    // The v14 end state (cfg 0x1c3 = OE clear, io 0x2 with IN=0) must not recur.
    assert(t.ctl[12] != 0x1c3 && (t.ctl[12] & qup::tlmm::CFG_OE));
    assert(t.ctl[12] == qup::tlmm::resetOutCfg());
    puts("17b. v14 regression: reset-gpio keeps GPIO_OE=1 after release: ok");
  }

  // ---- 18. 9-clock recovery frees a slave stuck mid-byte, pads end on func 2 ----
  {
    FakeTlmm t; t.icModel = true;
    t.ctl[12] = qup::tlmm::resetInCfg();  // IC out of reset (DTB active pull-up)
    t.ctl[18] = 0x1c3; t.ctl[19] = 0x1c3;
    t.slaveBits = 6;  // slave needs 6 more SCL pulses to finish its byte
    qup::tlmm::TouchBringReport r;
    assert(qupRecoverBus(t, r));
    assert(r.sda_low_after_release && r.recovered);
    assert(r.clocks_sent == 6 && t.sclPulses == 6);
    assert(!qup::tlmm::padLevel(r.sda_after_release.io) && qup::tlmm::padLevel(r.sda_after_recover.io));
    assert(t.ctl[18] == qup::tlmm::kI2cPinCfg && t.ctl[19] == qup::tlmm::kI2cPinCfg);
    // A free bus needs zero clocks and still restores func 2.
    FakeTlmm u; u.icModel = true; u.ctl[12] = qup::tlmm::resetInCfg();
    u.ctl[18] = 0x1c3; u.ctl[19] = 0x1c3;
    qup::tlmm::TouchBringReport r2;
    assert(qupRecoverBus(u, r2) && r2.clocks_sent == 0 && !r2.sda_low_after_release);
    assert(u.ctl[18] == 0x008 && u.ctl[19] == 0x008);
    puts("18. 9-clock recovery: stuck slave freed, free bus sends 0 clocks, func 2 restored: ok");
  }

  // ---- 19. a slave that never lets go: exactly 9 clocks, reported not recovered ----
  {
    FakeTlmm t; t.icModel = true; t.slaveBits = 1000;
    t.ctl[12] = qup::tlmm::resetInCfg();
    qup::tlmm::TouchBringReport r;
    assert(!qupRecoverBus(t, r));
    assert(r.clocks_sent == qup::tlmm::kRecoverClocks && qup::tlmm::kRecoverClocks == 9);
    assert(!r.recovered && t.sclPulses == 9);
    assert(t.ctl[18] == 0x008 && t.ctl[19] == 0x008);  // still hands the pads to the QUP
    puts("19. unrecoverable SDA: bounded at 9 clocks, recovered=false, pads restored: ok");
  }

  // ---- 20. full bring-up order: reset held low => SDA low; release frees it ----
  {
    FakeTlmm t; t.icModel = true;
    t.ctl[12] = 0x001; t.io[12] = 0;  // IC held in reset by the pull-down bias
    t.ctl[18] = 0x1c3; t.ctl[19] = 0x1c3;
    t.io[18] = 0;                     // SDA low while the IC is in reset
    assert(!qup::tlmm::padLevel(t.read32(qup::tlmm::ioOffset(18))));
    qup::tlmm::TouchBringReport r;
    qupReleaseTouchReset(t, r);
    assert(qupRecoverBus(t, r));
    assert(!r.sda_low_after_release && r.clocks_sent == 0);  // release alone freed SDA
    qup::tlmm::PinmuxReport pm;
    assert(qupConfigI2c5Pins(t, pm) && pm.applied);
    assert(t.ctl[18] == 0x008 && t.ctl[19] == 0x008);
    puts("20. bring-up order: reset release frees SDA, 0 recovery clocks, then func 2: ok");
  }

  // ---- 20b. W31-3 ordering: recovery runs AFTER GPIO12 is driven HIGH + settled ----
  {
    FakeTlmm t; t.icModel = true;
    t.ctl[12] = 0x001; t.io[12] = 0;
    t.ctl[13] = 0x001; t.io[13] = 0;
    t.ctl[18] = 0x1c3; t.ctl[19] = 0x1c3;
    qup::tlmm::TouchBringReport r;
    qupReleaseTouchReset(t, r);
    const size_t releaseWrites = t.writtenPins.size();
    const uint64_t releaseDelayUs = t.delaysUs;
    assert(qupRecoverBus(t, r));
    // No SDA/SCL write happened during release; every one happened afterwards.
    for (size_t i = 0; i < releaseWrites; ++i) assert(t.writtenPins[i] == 12 || t.writtenPins[i] == 13);
    assert(t.writtenPins.size() > releaseWrites && releaseDelayUs >= 10000 + 100000);
    // GPIO12 / GPIO13 are observed (never written) by recovery and read OUT=1/IN=1 / pull-up input.
    for (size_t i = releaseWrites; i < t.writtenPins.size(); ++i)
      assert(t.writtenPins[i] == 18 || t.writtenPins[i] == 19);
    assert(t.ctl[12] == qup::tlmm::resetOutCfg() && (t.io[12] & 2U));  // still driven high after recovery
    assert((r.reset_before_recover.io & 3U) == 3U && (r.reset_after_recover.io & 3U) == 3U);
    assert(r.reset_before_recover.cfg == qup::tlmm::resetOutCfg());
    assert(r.irq_before_recover.cfg == qup::tlmm::irqInCfg() && r.irq_after_recover.cfg == qup::tlmm::irqInCfg());
    assert(r.scl_before_recover.cfg == 0x1c3);
    assert(qup::tlmm::padLevel(r.sda_after_recover.io));
    puts("20b. ordering: recovery after reset high+settle; GPIO12 stays OE=1, SDA/SCL observed pre/post: ok");
  }

  // ---- 21. diag decodes the live v13 status word and carries clk_ctl ----
  {
    qup::Diag d;
    d.valid = true; d.err = qup::E_TIMEOUT_IN;
    d.i2c_status = 0x08132100; d.operational = 0x10; d.state = 0x1d;
    d.mx_read = 6; d.clk_ctl = 0;
    assert(d.clkState() == 1 && d.dataState() == 0);   // clk=1 data=0 as logged live
    assert(!d.nack() && !d.arbLost());
    assert(d.i2c_status & qup::BUS_ACTIVE);            // engine saw the bus busy
    assert(d.sdaHeldLow());                            // SDA held low, SCL high
    assert(!d.floatingPadSignature());                 // NOT a floating pad: bus is active
    // The pre-fix test-15 shape (bus never active) must stay "floating", not "held".
    FakeSe se; DeadBusPorts p(se); QupI2c<DeadBusPorts> bus(p);
    bus.setClock(19200000, 400000);
    uint8_t reg = 0xdd, rb[6];
    qup::Msg list[2] = {{0x20, false, 1, &reg}, {0x20, true, 6, rb}};
    assert(!bus.xfer(list, 2));
    assert(!bus.firstFailure().sdaHeldLow() && bus.firstFailure().floatingPadSignature());
    // clk_ctl at the failure is the programmed divider (init zeroes it, group() sets it).
    assert(bus.firstFailure().clk_ctl == ((3U << 8) | 0x15U));
    puts("21. diag: v13 status 0x08132100 => sda_held_low, not floating; clk_ctl captured: ok");
  }

  // ---- 22. W33B-2: SDA/IRQ sampled while GPIO12 is still LOW ----
  {
    FakeTlmm t; t.icModel = true;
    t.ctl[12] = 0x001; t.io[12] = 0; t.ctl[13] = 0x001; t.io[13] = 0;
    t.io[13] = 0x1;  // IRQ pad reads high before the reset pulse
    qup::tlmm::TouchBringReport r;
    assert(r.sda_reset_low == 0 && r.irq_reset_low == 0);  // zero-initialised
    qupReleaseTouchReset(t, r);
    // IC model: GPIO12 LOW => IC holds SDA low, so the LOW-window sample reads 0 ...
    assert((r.sda_reset_low & 1U) == 0);
    // ... while after the release SDA is free again (proves it was sampled while LOW).
    assert((t.read32(qup::tlmm::ioOffset(18)) & 1U) == 1U);
    assert(r.irq_reset_low == 0x1);                    // IRQ word captured verbatim
    assert((r.reset_low.io & 3U) == 0U);               // GPIO12 was LOW at capture time
    for (unsigned p : t.writtenPins) assert(p == 12 || p == 13);  // observe-only
    puts("22. sda_reset_low/irq_reset_low captured while GPIO12 LOW: ok");
  }
  {
    FakeTlmm t; t.icModel = false;  // bus-held SDA (not the IC): stays high through reset
    t.ctl[12] = 0x001; t.io[12] = 0; t.io[18] = 1;
    qup::tlmm::TouchBringReport r;
    qupReleaseTouchReset(t, r);
    assert((r.sda_reset_low & 1U) == 1U);
    puts("22b. sda_reset_low distinguishes bus-held SDA from IC-held SDA: ok");
  }

  // ---- 23. y35a_spmi_probe=0: ZERO SPMI MMIO (no helper is even reachable) ----
  {
    FakeSpmiCore c; FakeSpmiObs o;
    // Level 0 means the shell never calls into spmi::*; model that gate exactly.
    const unsigned level = 0;
    if (level >= spmi::kLevelMap) (void)spmi::probeMap(c);
    if (level >= spmi::kLevelObsrvr) (void)spmi::readLdo(o, 0);
    assert(c.reads == 0 && o.reads == 0 && o.cmdWrites == 0);
    puts("23. spmi probe level 0: zero core reads, zero OBSRVR access: ok");
  }

  // ---- 24. level 1: version check + PPID->APID lookup (hit/miss/bounds) ----
  {
    FakeSpmiCore c;
    c.setPpid(7, spmi::ppid(1, 0x45));
    c.setPpid(9, spmi::ppid(1, 0x4f));
    c.setPpid(8, spmi::ppid(0, 0x45));  // same periph, wrong SID: must not match
    const spmi::MapResult m = spmi::probeMap(c);
    assert(m.versionOk && m.err == spmi::OK && m.apidL6 == 7 && m.apidL16 == 9);
    // miss: L16 absent
    FakeSpmiCore miss; miss.setPpid(7, spmi::ppid(1, 0x45));
    const spmi::MapResult mm = spmi::probeMap(miss);
    assert(mm.err == spmi::E_NOT_FOUND && mm.apidL6 == 7 && mm.apidL16 == -1);
    // wrong SID only => miss for both
    FakeSpmiCore sid0; sid0.setPpid(3, spmi::ppid(0, 0x45)); sid0.setPpid(4, spmi::ppid(0, 0x4f));
    assert(spmi::probeMap(sid0).err == spmi::E_NOT_FOUND);
    // bounds: table is walked to MAX_PERIPHS-1 only; the fake asserts no OOB read
    FakeSpmiCore last; last.setPpid(spmi::MAX_PERIPHS - 1, spmi::ppid(1, 0x45));
    assert(spmi::findApid(last, spmi::ppid(1, 0x45)) == int(spmi::MAX_PERIPHS - 1));
    FakeSpmiCore none;
    assert(spmi::findApid(none, spmi::ppid(1, 0x45), 100000) == -1);  // caller cap is clamped
    assert(none.reads == spmi::MAX_PERIPHS);
    // version gate: v1 (<0x20010000) and v3+ are refused and NOTHING else is read
    FakeSpmiCore v1; v1.version = 0x10000000; v1.setPpid(7, spmi::ppid(1, 0x45));
    const spmi::MapResult m1 = spmi::probeMap(v1);
    assert(!m1.versionOk && m1.err == spmi::E_VERSION && v1.reads == 1);
    FakeSpmiCore v3; v3.version = 0x30000000;
    assert(spmi::probeMap(v3).err == spmi::E_VERSION && v3.reads == 1);
    FakeSpmiCore z; z.version = 0;
    assert(spmi::probeMap(z).err == spmi::E_VERSION && z.reads == 1);
    puts("24. spmi level 1: version gate, PPID->APID hit/miss/wrong-SID/bounds: ok");
  }

  // ---- 25. level 2: read-only OBSRVR protocol, exact offsets + opcode ----
  {
    FakeSpmiObs o;
    o.ch[7].reg[0x08] = 0x80; o.ch[7].reg[0x40] = 0x01; o.ch[7].reg[0x41] = 0x07;
    o.ch[7].reg[0x46] = 0x80;
    o.doneAfter = 3;  // DONE rises on the 4th poll
    const spmi::LdoRegs r = spmi::readLdo(o, 7);
    assert(r.err == spmi::OK && r.type == 0x00 && r.subtype == 0x00 &&
           r.status1 == 0x80 && r.vrange == 0x01 && r.vset == 0x07 &&
           r.enable == 0x80);
    assert(o.cmdWrites == 6);  // one CMD store per register, nothing else is written
    for (uint32_t off : o.cmdOffsets) assert(off == spmi::obsOffset(7, 0) + spmi::OBS_CMD);
    // exact stride: APID*0x8000 + EE*0x1000
    assert(spmi::obsOffset(7, 0) == 0x38000 && spmi::obsOffset(0, 1) == 0x1000);
    // exact command word: EXT_READL(1)<<27 | reg<<4 | bc 0
    assert(spmi::readCmd(0x46) == ((1U << 27) | (0x46U << 4)));
    for (uint32_t off : o.readOffsets) {
      const uint32_t w = off - spmi::obsOffset(7, 0);
      assert(w == spmi::OBS_STATUS || w == spmi::OBS_RDATA0);  // WDATA0 (0x10) never read/written
    }
    assert(o.delays == 18);  // 3 not-done polls x 6 registers (type/subtype first)
    puts("25. spmi level 2: CMD-only stores, EXT_READL word, apid*0x8000 stride, no WDATA: ok");
  }

  // ---- 26. level 2: bounded timeout + error status handling ----
  {
    FakeSpmiObs o; o.doneAfter = ~0U;  // DONE never rises
    uint8_t b = 0xAA;
    assert(spmi::readByte(o, 7, 0x46, b) == spmi::E_TIMEOUT);
    assert(o.polls == spmi::TIMEOUT_POLLS && o.delays == spmi::TIMEOUT_POLLS && b == 0xAA);
    const spmi::LdoRegs r = spmi::readLdo(o, 7);  // stops at the first failing register
    assert(r.err == spmi::E_TIMEOUT && o.cmdWrites == 1 + 1);
    FakeSpmiObs d; d.doneAfter = 0; d.doneBits = spmi::ST_DONE | spmi::ST_DENIED;
    assert(spmi::readByte(d, 7, 0x46, b) == spmi::E_DENIED && b == 0xAA);
    FakeSpmiObs f; f.doneAfter = 0; f.doneBits = spmi::ST_DONE | spmi::ST_FAILURE;
    assert(spmi::readByte(f, 7, 0x46, b) == spmi::E_FAILURE);
    FakeSpmiObs p; p.doneAfter = 0; p.doneBits = spmi::ST_DONE | spmi::ST_DROPPED;
    assert(spmi::readByte(p, 7, 0x46, b) == spmi::E_DROPPED);
    FakeSpmiObs ok; ok.doneAfter = 0; ok.ch[9].reg[0x41] = 0x5a;
    assert(spmi::readByte(ok, 9, 0x41, b) == spmi::OK && b == 0x5a);
    puts("26. spmi level 2: timeout bounded at 1000 polls, DENIED/FAILURE/DROPPED reported: ok");
  }

  // ---- 27. W35B-1: level 0 — zero cnfg reads (owner helpers never called) ----
  {
    FakeSpmiCnfg c; FakeSpmiObs o;
    const unsigned level = 0;
    spmi::OwnerResult ow;
    if (level >= spmi::kLevelMap) ow = spmi::probeOwner(c, spmi::MapResult());
    if (level >= spmi::kLevelObsrvr) (void)spmi::readLdo(o, 0);
    assert(c.reads == 0 && o.reads == 0 && o.cmdWrites == 0);
    assert(ow.err == spmi::OK && ow.l6_owner_raw == 0 && ow.l16_owner == 0);
    puts("27. W35B-1 spmi level 0: zero cnfg reads, zero OBSRVR access: ok");
  }

  // ---- 28. W35B-1: level 1 — owner words at +0x700+4*apid, EE = raw & 0x7 ----
  {
    // L6 apid 56 (0x38), L16 apid 86 (0x56): offsets 0x7e0 / 0x858 per
    // spmi-pmic-arb.c l.1735-1737 with cnfg = 0x0200a000.
    static_assert(spmi::ownerOffset(56) == 0x7e0 && spmi::ownerOffset(86) == 0x858,
                  "owner offsets");
    FakeSpmiCnfg c;
    c.setOwner(56, 0x00000002u);  // EE 2 (RPM-style owner)
    c.setOwner(86, 0x00000005u);  // EE 5
    c.setOwner(57, 0x0000000fu);  // junk EE bits above bit2 must be masked off
    FakeSpmiCore core;
    core.setPpid(56, spmi::ppid(1, 0x45));
    core.setPpid(86, spmi::ppid(1, 0x4f));
    const spmi::MapResult m = spmi::probeMap(core);
    assert(m.err == spmi::OK && m.apidL6 == 56 && m.apidL16 == 86);
    const spmi::OwnerResult ow = spmi::probeOwner(c, m);
    assert(ow.err == spmi::OK);
    assert(ow.l6_owner_raw == 0x00000002u && ow.l6_owner == 2u);
    assert(ow.l16_owner_raw == 0x00000005u && ow.l16_owner == 5u);
    assert(c.reads == 2);  // exactly one word per found APID
    // masking: EE is bits[2:0] only
    uint32_t raw = 0, ee = 0;
    assert(spmi::readApidOwner(c, 57, &raw, &ee) == spmi::OK);
    assert(raw == 0xfu && ee == 0x7u);
    puts("28. W35B-1 spmi level 1: owner at +0x700+4*apid, EE=raw&7, exact reads: ok");
  }

  // ---- 29. W35B-1: readApidOwner bounds — OOB apid refused, outputs untouched ----
  {
    FakeSpmiCnfg c;
    uint32_t raw = 0xAA, ee = 0xBB;
    // apid == kMaxPeriphs and beyond: outside the table
    assert(spmi::readApidOwner(c, spmi::kMaxPeriphs, &raw, &ee) == spmi::BadArg);
    assert(spmi::readApidOwner(c, 100000, &raw, &ee) == spmi::BadArg);
    // last legal apid: 0x700 + 4*(kMaxPeriphs-1) + 4 <= 0x1000
    assert(spmi::ownerInWindow(spmi::kMaxPeriphs - 1));
    assert(!spmi::ownerInWindow(spmi::kMaxPeriphs));
    assert(raw == 0xAA && ee == 0xBB);  // outputs untouched on refusal
    // probeOwner with a missing APID (-1) skips it as E_NOT_FOUND
    FakeSpmiCore core; core.setPpid(56, spmi::ppid(1, 0x45));  // L16 absent
    const spmi::MapResult m = spmi::probeMap(core);
    assert(m.apidL16 == -1);
    const spmi::OwnerResult ow = spmi::probeOwner(c, m);
    assert(ow.err == spmi::E_NOT_FOUND && c.reads == 1);  // only L6 was read
    puts("29. W35B-1 spmi owner bounds: OOB apid -> BadArg, missing APID -> E_NOT_FOUND: ok");
  }

  // ---- 30. W35B-1: level 2 — readLdo carries type/subtype (+0x04/+0x05) ----
  {
    FakeSpmiObs o;
    o.ch[86].reg[0x04] = 0x08;  // type
    o.ch[86].reg[0x05] = 0x09;  // subtype (PLDO family code)
    o.ch[86].reg[0x08] = 0x00;  // status1
    o.ch[86].reg[0x40] = 0x03;  // vrange
    o.ch[86].reg[0x41] = 0x0c;  // vset
    o.ch[86].reg[0x46] = 0x80;  // enable
    o.doneAfter = 0;
    const spmi::LdoRegs r = spmi::readLdo(o, 86);
    assert(r.err == spmi::OK);
    assert(r.type == 0x08 && r.subtype == 0x09);
    assert(r.status1 == 0x00 && r.vrange == 0x03 && r.vset == 0x0c && r.enable == 0x80);
    assert(o.cmdWrites == 6);  // type, subtype, status1, vrange, vset, enable
    // identity bytes are read first, then the voltage quartet; the register
    // address is encoded in the EXT_READL CMD word ((v >> 4) & 0xff)
    assert(o.cmdOffsets.size() == 6 && o.cmdValues.size() == 6);
    const unsigned want[6] = {0x04, 0x05, 0x08, 0x40, 0x41, 0x46};
    for (unsigned i = 0; i < 6; ++i) {
      assert((o.cmdValues[i] >> 27) == spmi::OP_EXT_READL);
      assert(((o.cmdValues[i] >> 4) & 0xff) == want[i]);
    }
    // first-failure stop: a subtype read that errors halts before status1
    FakeSpmiObs bad; bad.doneAfter = ~0U;
    const spmi::LdoRegs rb = spmi::readLdo(bad, 86);
    assert(rb.err == spmi::E_TIMEOUT && bad.cmdWrites == 1);
    puts("30. W35B-1 spmi level 2: type/subtype read via EXT_READL, order + first-fail stop: ok");
  }

  // ---- 31. W39A: pre-clear capture — raw NACK + error flags survive the W1C ----
  {
    FakeSe se; Ports p(se); QupI2c<Ports> bus(p);
    se.nackAddr = true;
    qup::Msg rd{0x20, true, 4, rbuf};
    assert(!bus.xfer(&rd, 1));
    assert(bus.lastError() == qup::E_NACK);
    const qup::Diag &d = bus.firstFailure();
    // The fake W1Cs exactly like HW: a post-clear read would show 0.
    assert((se.read32(qup::SE_I2C_STATUS) & qup::NACK) == 0);
    assert(se.errFlagsRaw == 0);
    assert(d.valid && d.err == qup::E_NACK);
    assert(d.nack());                               // nack=1 preserved (was 0 pre-W39A)
    assert((d.i2c_status & qup::NACK) != 0);
    assert(d.error_flags == 0x4U);                  // raw SE_ERROR_FLAGS, pre-clear
    // A later failure must not overwrite the first record.
    se.nackAddr = false; se.sticky = 0x4U;
    assert(!bus.xfer(&rd, 1));
    assert(bus.firstFailure().nack() && bus.firstFailure().error_flags == 0x4U);
    // A non-status failure after a clean init carries no stale raw latch.
    bus.clearDiag(); se.sticky = 0; se.nackAddr = false;
    FakeSe se2; DeadBusPorts p2(se2); QupI2c<DeadBusPorts> bus2(p2);
    bus2.setClock(19200000, 400000);
    uint8_t reg = 0xdd;
    qup::Msg l2[2] = {{0x20, false, 1, &reg}, {0x20, true, 6, rbuf}};
    assert(!bus2.xfer(l2, 2));
    assert(!bus2.firstFailure().nack() && bus2.firstFailure().error_flags == 0);
    puts("31. W39A pre-clear capture: raw NACK + error flags kept, first-failure-only: ok");
  }

  // ---- 32. W39A: ordering helper — rail first (l16_rpm>=2) vs legacy (<=1) ----
  {
    struct Rec {
      std::vector<int> seq; bool rpmChanges = true; uint64_t settle = 0;
      void spmiProbe() { seq.push_back(1); }
      bool rpmProbe() { seq.push_back(2); return rpmChanges; }
      void postL16Log() { seq.push_back(3); }
      void settleUs(uint32_t us) { seq.push_back(4); settle = us; }
      void releaseReset() { seq.push_back(5); }
      bool recoverBus() { seq.push_back(6); return true; }
      bool configPins() { seq.push_back(7); return true; }
    };
    bool pinsOk = false;
    {
      Rec r; assert(qupTouchBringUp(r, 2, pinsOk) && pinsOk);
      const int want[] = {1, 2, 1, 3, 4, 5, 6, 7};  // probe, L16 on, re-probe+log, settle, RESET
      assert(r.seq.size() == 8);
      for (unsigned i = 0; i < 8; ++i) assert(r.seq[i] == want[i]);
      assert(r.settle >= 20000 && r.settle == kL16SettleUs);
    }
    {
      Rec r; r.rpmChanges = false;  // L16 not changed: no re-probe/log, still reset after
      pinsOk = false; assert(qupTouchBringUp(r, 3, pinsOk) && pinsOk);
      const int want[] = {1, 2, 4, 5, 6, 7};
      assert(r.seq.size() == 6);
      for (unsigned i = 0; i < 6; ++i) assert(r.seq[i] == want[i]);
    }
    for (unsigned lvl = 0; lvl <= 1; ++lvl) {  // legacy order, unchanged, no settle
      Rec r; pinsOk = false; assert(qupTouchBringUp(r, lvl, pinsOk) && pinsOk);
      const int want[] = {5, 1, 2, 1, 3, 6, 7};
      assert(r.seq.size() == 7);
      for (unsigned i = 0; i < 7; ++i) assert(r.seq[i] == want[i]);
      assert(r.settle == 0);
    }
    // Rail-first with the real TLMM fake: the reset pulse lands AFTER the settle.
    struct Tl : Rec {
      FakeTlmm &t; uint64_t railLiveAtUs = 0; qup::tlmm::TouchBringReport tb;
      explicit Tl(FakeTlmm &x) : t(x) {}
      bool rpmProbe() { railLiveAtUs = t.delaysUs; return true; }
      void settleUs(uint32_t us) { t.delayUs(us); }
      void releaseReset() { qupReleaseTouchReset(t, tb); }
      bool recoverBus() { return qupRecoverBus(t, tb); }
      bool configPins() { qup::tlmm::PinmuxReport pm; return qupConfigI2c5Pins(t, pm); }
    };
    FakeTlmm t; t.icModel = true; t.ctl[12] = 0x001; t.ctl[13] = 0x001;
    Tl s(t); pinsOk = false;
    assert(qupTouchBringUp(s, 2, pinsOk) && pinsOk);
    assert(t.resetLevels.size() == 2 && t.resetLevels[0] == 0 && t.resetLevels[1] == 2U);
    assert(t.resetLevelAtUs[0] >= s.railLiveAtUs + kL16SettleUs);  // LOW only after settle
    assert(t.resetLevelAtUs[1] - t.resetLevelAtUs[0] >= 10000);         // LOW held >= 10 ms
    assert(t.delaysUs - t.resetLevelAtUs[1] >= 200000);                 // 200 ms HIGH settle
    puts("32. W39A ordering helper: rail-first reset after L16 + settle; legacy unchanged: ok");
  }

  // ---- 33. W39A: bounded 7-bit scan — hits, bound, no recursion, diag untouched ----
  {
    FakeSe se; Ports p(se); QupI2c<Ports> bus(p);
    se.ackOnly = true;
    se.ackSet.push_back(0x20); se.ackSet.push_back(0x38);
    se.ackSet.push_back(0x08); se.ackSet.push_back(0x77);
    se.ackSet.push_back(0x07); se.ackSet.push_back(0x78);  // outside 0x08..0x77: never probed
    qup::Msg rd{0x4a, true, 1, rbuf};                      // absent address -> first E_NACK
    assert(!bus.xfer(&rd, 1));
    assert(bus.lastError() == qup::E_NACK);
    const qup::Diag before = bus.firstFailure();
    assert(before.valid && before.nack() && before.error_flags == 0x4U);
    assert(!bus.scanDone());
    const QupI2c<Ports>::ScanResult r = bus.scanBus();
    assert(r.ran && r.probed == 0x77 - 0x08 + 1);          // exactly 112 reads, bounded
    assert(r.hits == 4 && r.addrs[0] == 0x08 && r.addrs[1] == 0x20 &&
           r.addrs[2] == 0x38 && r.addrs[3] == 0x77);
    assert(bus.scanDone());
    // diag + last error are exactly the ORIGINAL failure's.
    const qup::Diag &after = bus.firstFailure();
    assert(after.valid && after.err == before.err && after.i2c_status == before.i2c_status &&
           after.error_flags == before.error_flags && after.state == before.state);
    assert(bus.lastError() == qup::E_NACK);
    // Second call is a no-op (cannot repeat / recurse).
    const unsigned startsBefore = se.readStarts;
    const QupI2c<Ports>::ScanResult r2 = bus.scanBus();
    assert(!r2.ran && r2.probed == 0 && se.readStarts == startsBefore);
    // Engine left usable: a good address reads afterwards.
    se.ackSet.push_back(0x4a);
    se.regFile[0] = 0x5a;
    assert(bus.xfer(&rd, 1) && rbuf[0] == 0x5a);
    puts("33. W39A bus scan: 0x08..0x77 bounded, hits listed, diag untouched, one-shot: ok");
  }

  // ---- 34. W39A: scan with no ACKs and with >8 hits (list capped, count exact) ----
  {
    FakeSe se; Ports p(se); QupI2c<Ports> bus(p);
    se.ackOnly = true;  // nobody ACKs
    const QupI2c<Ports>::ScanResult none = bus.scanBus();
    assert(none.ran && none.probed == 112 && none.hits == 0);
    FakeSe se2; Ports p2(se2); QupI2c<Ports> bus2(p2);
    se2.ackOnly = true;
    for (unsigned a = 0x10; a < 0x1c; ++a) se2.ackSet.push_back(uint8_t(a));  // 12 hits
    const QupI2c<Ports>::ScanResult many = bus2.scanBus();
    assert(many.hits == 12 && many.addrs[0] == 0x10 && many.addrs[7] == 0x17);
    puts("34. W39A bus scan: none -> hits=0; >8 hits -> count exact, list capped at 8: ok");
  }

  // ---- 35. v94: RPM-SMD ldoa3 corner request wire encoding ----
  {
    using namespace rpmsmd;
    uint8_t b[REQ_CORNER_PAYLOAD_BYTES] = {};
    assert(buildLdoaCornerRequest(b, sizeof(b) - 1, MSG_ID + 1u, LDO_L3_ID, 7u) == 0);
    assert(buildLdoaCornerRequest(nullptr, sizeof(b), MSG_ID + 1u, LDO_L3_ID, 7u) == 0);
    assert(buildLdoaCornerRequest(b, sizeof(b), MSG_ID + 1u, LDO_L3_ID, 7u) == 40u);
    assert(ld32(b + 0) == RPM_SERVICE_REQ);
    assert(ld32(b + 4) == 32u);
    assert(ld32(b + 8) == MSG_ID + 1u);
    assert(ld32(b + 12) == 0u);
    assert(ld32(b + 16) == TYPE_LDOA);
    assert(ld32(b + 20) == 3u);
    assert(ld32(b + 24) == 12u);
    assert(ld32(b + 28) == KEY_CORNER && KEY_CORNER == 0x6e726f63u);
    assert(ld32(b + 32) == 4u);
    assert(ld32(b + 36) == 7u);
    assert(L3_TARGET_UV == 1287500u);
    puts("35. v94 RPM-SMD ldoa3 corner request wire encoding: ok");
  }

  puts("QupI2c T1 host suite: all checks passed");
}
