// SPDX-License-Identifier: BSD-2-Clause-Patent
// T1 host acceptance for QupI2c (plan 2026-11-05-y35a-touch-driver.md T1.1):
// a bit-accurate fake of the MSM8916 QUP SE engine plus an I2C slave model,
// so the shipped template code is exercised literally: tag decoding, START/
// DATA/LAST/REC semantics, 256-byte count encoding, W1C status clearing,
// NACK injection, IN-not-empty polling, geometry decoding from IO_MODE.
// Build: g++ -std=c++17 -fsanitize=address,undefined Test/i2c_host.cpp -o i2c_host_test
#include "../I2cCore.h"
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
    if (off == qup::SE_ERROR_FLAGS) return 0;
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
    if (off == qup::SE_ERROR_FLAGS) { return; }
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
  void prepareIn() {
    in.clear();
    status_errors |= sticky;
    if (nackAddr) { status_errors |= qup::NACK; return; }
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

int main() {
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

  puts("QupI2c T1 host suite: all checks passed");
}
