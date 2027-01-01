// SPDX-License-Identifier: BSD-2-Clause-Patent
// QUP SE-mode I2C transaction core for the MSM8916 BLSP1 QUP5 (i2c@78b9000,
// vivo Y35A touch bus). The register map, tag semantics and the
// RUN/PAUSE/refill discipline are re-expressed from this SoC generation's
// public register layout, cross-checked against the sequence lk2nd
// demonstrably runs on this phone (platform/msm_shared/i2c_qup.c read in
// full on 2026-11-05); bit knowledge only, no code copied — clean room.
// Facts: docs/board/y35a-facts.md Touch section; plan
// docs/superpowers/plans/2026-11-05-y35a-touch-driver.md T1.
//
// Polled, SE-mode, PIO only — no BAM (touch frames are small; PIO keeps the
// coherency surface at zero, the same discipline as SdciCore's PIO phases).
// template<class IO> so the exact code runs in host model tests and in the
// kernel driver.
//
// OUT FIFO slot tags (16-bit each, packed two per 32-bit word, low first):
//   0 NOP | 1 START(addr in byte) | 2 DATA(byte) | 3 WRITE_LAST(byte+STOP)
//   4 READ(count; 0 encodes 256) — the stream after READ is hardware-driven
//   and terminates with NACK+STOP.
// IN FIFO words: [15:0] byte+tag(5), [31:16] next byte+tag; odd tails leave
// the high byte undefined — never consume it.
//
// T1 scope: SE plain mode and read block mode. A write stream that would
// exceed the plain OUT fifo (msg.len >= out_fifo - 1, the generation's own
// block-mode trigger) refuses with E_ARG — the RMI4 traffic this driver
// exists for never builds such writes (register payloads are ≤64 B).
#ifndef QCOMQUPI2C_I2CCORE_H
#define QCOMQUPI2C_I2CCORE_H
#include <stdint.h>
#include "y35a_tfa9897_ro_core.h"

namespace qup {

enum : unsigned {  // SE window (0x78b9000, len 0x600) relative offsets
  SE_CONFIG = 0x000, SE_STATE = 0x004, SE_IO_MODE = 0x008, SE_SW_RESET = 0x00c,
  SE_OPERATIONAL = 0x018, SE_ERROR_FLAGS = 0x01c, SE_ERROR_FLAGS_EN = 0x020,
  SE_MX_WR_CNT = 0x100, SE_OUT_FIFO = 0x110,
  SE_MX_INPUT_CNT = 0x200, SE_MX_READ_CNT = 0x208, SE_IN_FIFO = 0x218,
  SE_I2C_CLK_CTL = 0x400, SE_I2C_STATUS = 0x404, SE_HW_VERSION = 0x030,
};
constexpr uint32_t STATE_RUN = 1, STATE_PAUSE = 3, STATE_VALID = 1U << 2,
                   MASTER_GEN = 1U << 4;
constexpr uint32_t OUT_SVC = 1U << 8, IN_SVC = 1U << 9, IN_DONE = 1U << 11,
                   IN_NOT_EMPTY = 1U << 5;
constexpr uint32_t WR_BUFFER_FULL = 1U << 0, BUS_ACTIVE = 1U << 8,
                   STATUS_ERROR_MASK = 0x38000fcU, NACK = 1U << 3;
constexpr uint32_t WR_BLK = 1U << 10, RD_BLK = 1U << 12, PACK_EN = 1U << 15,
                   UNPACK_EN = 1U << 14;
constexpr uint32_t CONFIG_I2C = (2U << 8) | 0xf;  // I2C mini core, N=15
enum Tag : uint16_t { T_NOP = 0, T_START = 1U << 8, T_DATA = 2U << 8,
                      T_LAST = 3U << 8, T_REC = 4U << 8 };
constexpr uint32_t STATUS_CLEAR = 0xfffffcU, OPER_CLEAR = 0xff0U;

struct Msg {
  uint16_t addr;  // 7-bit
  bool read;
  uint16_t len;
  uint8_t *buf;
};

enum Err : unsigned {
  OK = 0, E_ARG = 1, E_NACK = 2, E_STATUS = 3, E_TIMEOUT_STATE = 4,
  E_TIMEOUT_IN = 5, E_TIMEOUT_BUS = 6,
  // Kernel-shell start() codes (NativeQupI2c), sharing native_qup_i2c_error
  // with the 0x100.. DT-walk codes; the transport core never returns them.
  DtFailGcc = 0x103,    // MSM8916 GCC window map failed or short
  DtFailClock = 0x104,  // QUP5_I2C_APPS_CBCR CLK_OFF (bit 31) never cleared
  DtFailPinmux = 0x105, // TLMM map failed or GPIO18/19 did not read back func 2
};

// Data-byte capacities decoded from the IO_MODE reset fields (block = 16 x
// field-or-1 halved for tag overhead; fifo = block x the 3-bit width shift).
struct Geometry {
  unsigned out_fifo = 16, in_fifo = 16;
  void decode(uint32_t io_mode) {
    unsigned ob = ((io_mode & 3) ? (io_mode & 3) : 1) * 16 / 2;
    unsigned ib = ((io_mode & (3U << 5)) ? (io_mode >> 5) & 3 : 1) * 16 / 2;
    out_fifo = ob * (2U << ((io_mode >> 2) & 7));
    in_fifo = ib * (2U << ((io_mode >> 7) & 7));
  }
};


// ---- TLMM (MSM8916 pinctrl@1000000; mainline pinctrl-msm8916.c, local
// snapshot): per-pin window at base + pin*0x1000, CTL at +0, IN/OUT at +4.
// CTL bit fields: pull[1:0] mux[4:2] drv[8:6] oe[9]; IN_OUT: in[0] out[1].
// blsp_i2c5 is func 2 on GPIO18 (SDA) / GPIO19 (SCL); lk2nd/ABL may leave
// them as plain GPIO, in which case QUP never toggles the bus and the IN FIFO
// stays empty (E_TIMEOUT_IN with no NACK). Reset/IRQ lines are func 0 (GPIO).
namespace tlmm {
constexpr uint32_t BASE = 0x01000000, PIN_STRIDE = 0x1000, WINDOW = 0x300000;
constexpr unsigned PIN_SDA = 18, PIN_SCL = 19, FUNC_I2C5 = 2, FUNC_GPIO = 0;
// Touch control lines from the ADT rmi4 node (DTB synaptics,reset-gpio /
// synaptics,irq-gpio): GPIO13 is input-only (irqInCfg, no drive). GPIO12 is
// driven low for kResetLowUs, then high, by qupReleaseTouchReset().
constexpr unsigned PIN_RESET = 12, PIN_IRQ = 13;
constexpr unsigned PULL_NONE = 0, PULL_DOWN = 1, PULL_KEEPER = 2, PULL_UP = 3;
constexpr unsigned DRV_2MA = 0, DRV_16MA = 7;
constexpr uint32_t CFG_PULL_MASK = 3U, CFG_FUNC_MASK = 7U << 2,
                   CFG_DRV_MASK = 7U << 6, CFG_OE = 1U << 9;
constexpr uint32_t cfgOffset(unsigned pin) { return pin * PIN_STRIDE; }
constexpr uint32_t ioOffset(unsigned pin) { return pin * PIN_STRIDE + 4; }
constexpr uint32_t cfg(unsigned func, unsigned pull, unsigned drv, bool oe) {
  return (pull & 3U) | ((func & 7U) << 2) | ((drv & 7U) << 6) | (oe ? 1U << 9 : 0U);
}
// The vendor DTB's drive-strength is a mA count (pmx_i2c_5: 2), NOT a register
// code: the 3-bit field at [8:6] follows mainline qcom_config_driving_strength
// (2mA->0, 4->1, ... 16->7). Odd/out-of-range inputs clamp to the legal range.
// The direction of the mA->code table is the convention recorded in
// heartbeat-20261109-134x §2.3 ("to be re-checked at T0"); 2 mA -> 0 is the
// only value this driver programs.
constexpr unsigned driveCode(unsigned ma) {
  return ma < 2 ? 0U : (ma > 16 ? 7U : (ma - 2U) / 2U);
}
// DTB pmx_i2c_5 state (i2c_5_active == i2c_5_sleep): func 2, 2 mA, no bias.
constexpr uint32_t kI2cPinCfg = cfg(FUNC_I2C5, PULL_NONE, driveCode(2), false);
constexpr uint32_t gpioOutCfg() { return cfg(FUNC_GPIO, PULL_NONE, DRV_2MA, true); }
// IN_OUT bit0 is the pad level for any pin regardless of mux.
constexpr bool padLevel(uint32_t in_out) { return in_out & 1U; }

// Touch control-line states from the stock DTB (dtb10.dts:2142-2203):
//   pmx_ts_int_active   GPIO13 func 0, 16 mA, bias-pull-up   (attn active-low)
//   pmx_ts_reset_active GPIO12 func 0, 16 mA, bias-pull-up
//   pmx_ts_release      GPIO13+12 2 mA, bias-pull-down (the released/suspend bias
//                       lk2nd leaves behind: cfg 0x001, line reads 0 -> IC in reset)
// The DTB records no reset polarity or pulse width. Active-low is inferred from
// the pull-up active bias paired with an active-low attention line; the timings
// below are conservative superset values (S3202-class parts need >= ~1 ms low
// and >= ~100 ms before the first RMI4 access; we hold 5 ms / 30 ms minimum,
// then let the caller's PDT probe decide).
constexpr uint32_t kResetLowUs = 10000, kResetHighSettleUs = 200000;
constexpr uint32_t kResetPostReleaseUs = 100000;  // first RMI access guard
// GPIO12 as an output pin (drive 16 mA, pull-up kept as DTB active state).
constexpr uint32_t resetOutCfg() { return cfg(FUNC_GPIO, PULL_UP, driveCode(16), true); }
// GPIO12 / GPIO13 as inputs with the DTB active bias.
constexpr uint32_t resetInCfg() { return cfg(FUNC_GPIO, PULL_UP, driveCode(16), false); }
constexpr uint32_t irqInCfg() { return cfg(FUNC_GPIO, PULL_UP, driveCode(16), false); }
// TLMM IN_OUT: output level is bit1, pad level bit0.
constexpr uint32_t outLevel(bool high) { return high ? 2U : 0U; }
// GPIO18/19 as plain GPIO for bus recovery: SCL is an output (open-drain is not
// available on this TLMM, so drive low / release by switching to input), SDA is
// always an input. No pull so the bus pull-ups decide the released level.
constexpr uint32_t gpioInCfg() { return cfg(FUNC_GPIO, PULL_NONE, DRV_2MA, false); }
constexpr unsigned kRecoverClocks = 9;

// Before/after snapshot of the pins the shell touches or observes.
struct PinSnap { uint32_t cfg = 0, io = 0; };
struct PinmuxReport {
  PinSnap sda_before, sda_after, scl_before, scl_after;
  PinSnap reset, irq;  // observed first; written only by qupReleaseTouchReset
  bool applied = false;
};
// Touch reset-release + bus-recovery outcome, for one bounded log line.
struct TouchBringReport {
  PinSnap reset_before, reset_low, reset_high_oe1, reset_after, irq_after;
  PinSnap irq_before;
  // GPIO18 (SDA) / GPIO13 (IRQ) IN_OUT words sampled while GPIO12 is still held
  // LOW (touch IC in reset): tells whether SDA is held by the IC or by the bus.
  uint32_t sda_reset_low = 0;
  uint32_t irq_reset_low = 0;
  PinSnap irq_before_recover, irq_after_recover;  // GPIO13 around qupRecoverBus
  PinSnap reset_before_recover, reset_after_recover;  // GPIO12 around qupRecoverBus
  PinSnap scl_before_recover;
  PinSnap sda_before, sda_after_release, sda_after_recover;
  PinSnap scl_after_release;
  bool reset_driven = false;
  bool sda_low_after_release = false;  // SDA still low once the IC was released
  bool recovered = false;              // 9-clock recovery freed SDA (or not needed)
  unsigned clocks_sent = 0;
};
}  // namespace tlmm

// QUP5 BCR (GCC+0x06018) bit0 is the block reset; QUP5 RCG is GCC+0x06000.
namespace gcc {
constexpr uint32_t QUP5_RCG = 0x06000, QUP5_BCR = 0x06018, QUP5_CBCR = 0x06020;
constexpr uint32_t BLSP1_AHB_VOTE = 0x45004;
constexpr uint32_t RCG_CFG = 0x04;  // CFG_RCGR at cmd+4
}  // namespace gcc

// Snapshot of the engine taken on the first failed transfer (bounded diag).
struct Diag {
  unsigned err = 0;
  uint32_t state = 0, operational = 0, error_flags = 0, i2c_status = 0;
  uint32_t mx_input = 0, mx_read = 0;
  uint32_t clk_ctl = 0;  // SE_I2C_CLK_CTL at the failure (0 = divider never programmed)
  bool valid = false;
  bool nack() const { return i2c_status & NACK; }
  bool arbLost() const { return i2c_status & (1U << 4); }
  unsigned clkState() const { return (i2c_status >> 13) & 7U; }
  unsigned dataState() const { return (i2c_status >> 10) & 7U; }
  // BUS_ACTIVE with SCL high and SDA low and the OUT FIFO never drained is a
  // slave (or a reset-held IC) holding SDA: the master waits for bus-free.
  bool sdaHeldLow() const {
    return (i2c_status & BUS_ACTIVE) && clkState() != 0 && dataState() == 0;
  }
  // E_TIMEOUT_IN with no NACK, no error bits and a bus that never went active
  // is the floating-pad signature: the engine never drove SDA/SCL (pinmux or
  // clock), as opposed to a slave that answered and then stalled.
  bool busNeverActive() const { return !(i2c_status & BUS_ACTIVE); }
  bool floatingPadSignature() const {
    return err == E_TIMEOUT_IN && !nack() && !(i2c_status & STATUS_ERROR_MASK) &&
           busNeverActive();
  }
};

}  // namespace qup

// TLMM pinmux for the QUP5 bus. `T` exposes read32/write32 at TLMM-window
// relative offsets (the kernel shell maps pins 12..19 only). Order is the
// source-pinned one: snapshot -> write SDA/SCL CTL -> readback snapshot. The
// reset/irq lines are only OBSERVED (no polarity/timing evidence exists for
// S3202 reset in this tree, so driving it could strand the IC in reset).
// Returns true when both pads read back the requested function.
template <class T> bool qupConfigI2c5Pins(T &tlmm, qup::tlmm::PinmuxReport &r) {
  using namespace qup::tlmm;
  auto snap = [&](unsigned pin) {
    PinSnap s; s.cfg = tlmm.read32(cfgOffset(pin)); s.io = tlmm.read32(ioOffset(pin));
    return s;
  };
  r.reset = snap(PIN_RESET); r.irq = snap(PIN_IRQ);
  r.sda_before = snap(PIN_SDA); r.scl_before = snap(PIN_SCL);
  // Preserve nothing from the handoff value: the DTB state is func+drive+no
  // bias, a full overwrite (the pad may have been left as pulled GPIO).
  tlmm.write32(cfgOffset(PIN_SDA), kI2cPinCfg);
  tlmm.write32(cfgOffset(PIN_SCL), kI2cPinCfg);
  r.sda_after = snap(PIN_SDA); r.scl_after = snap(PIN_SCL);
  r.applied = ((r.sda_after.cfg & CFG_FUNC_MASK) == (kI2cPinCfg & CFG_FUNC_MASK)) &&
              ((r.scl_after.cfg & CFG_FUNC_MASK) == (kI2cPinCfg & CFG_FUNC_MASK));
  return r.applied;
}

// Touch IC reset release (GPIO12 reset, GPIO13 attention). `D` adds
// delayUs(n) to the TLMM accessor (IOSleep/IODelay in the kernel, a counter in
// the host model). Sequence: IRQ -> input pull-up (DTB ts_int_active), RESET ->
// output LOW for kResetLowUs, then output HIGH, settle, then back to a pulled-up
// input so the pad idles at the DTB active bias. Snapshots before/after go to
// the report; the caller logs them in one line. Polarity is inferred active-low
// (see the constants above); a wrong inference is visible in the after-snapshot
// and the first RMI4 PDT read, never silent.
template <class T> void qupReleaseTouchReset(T &tlmm, qup::tlmm::TouchBringReport &r) {
  using namespace qup::tlmm;
  auto snap = [&](unsigned pin) {
    PinSnap s; s.cfg = tlmm.read32(cfgOffset(pin)); s.io = tlmm.read32(ioOffset(pin));
    return s;
  };
  r.reset_before = snap(PIN_RESET);
  r.irq_before = snap(PIN_IRQ);
  tlmm.write32(cfgOffset(PIN_IRQ), irqInCfg());
  // Level first, direction second: the output latch is set LOW before OE rises
  // so the pad never glitches high at the moment it becomes an output.
  tlmm.write32(ioOffset(PIN_RESET), outLevel(false));
  tlmm.write32(cfgOffset(PIN_RESET), resetOutCfg());
  tlmm.delayUs(kResetLowUs);
  r.reset_low = snap(PIN_RESET);  // proves GPIO_OE (cfg bit 9) is really set
  // Still inside the LOW window (GPIO12 not yet raised): observe-only reads.
  r.sda_reset_low = tlmm.read32(ioOffset(PIN_SDA));
  r.irq_reset_low = tlmm.read32(ioOffset(PIN_IRQ));
  // Hypothesis A: RETAIN the active output-high drive (oe=1, out=1), as the
  // Android synaptics_dsx driver does. v14 tri-stated back to input and the
  // pad read 0 with only the weak internal pull-up; the line stays driven now.
  tlmm.write32(ioOffset(PIN_RESET), outLevel(true));
  tlmm.delayUs(kResetHighSettleUs);
  r.reset_high_oe1 = snap(PIN_RESET);  // IN (io bit0) vs OUT (bit1) with OE=1
  r.reset_driven = true;
  r.reset_after = r.reset_high_oe1;  // no hand-back to input: OE stays 1
  r.irq_after = snap(PIN_IRQ);
}

// I2C bus recovery in GPIO mode. SCL (GPIO19) is toggled as an output (low =
// drive, high = release to input so the bus pull-up decides), SDA (GPIO18) is
// read as a plain GPIO input. Up to kRecoverClocks pulses until SDA reads high,
// then a STOP (SDA low->high while SCL high is generated by letting a slave
// that was mid-byte finish; the master only needs SDA released). Always ends
// by restoring both pads to func 2 (pmx_i2c_5). Returns true when SDA reads high.
template <class T> bool qupRecoverBus(T &tlmm, qup::tlmm::TouchBringReport &r) {
  using namespace qup::tlmm;
  auto snap = [&](unsigned pin) {
    PinSnap s; s.cfg = tlmm.read32(cfgOffset(pin)); s.io = tlmm.read32(ioOffset(pin));
    return s;
  };
  r.sda_before = snap(PIN_SDA);
  r.reset_before_recover = snap(PIN_RESET);
  r.irq_before_recover = snap(PIN_IRQ);
  r.scl_before_recover = snap(PIN_SCL);
  // Both pads to plain GPIO inputs: the pull-ups now decide the idle level.
  tlmm.write32(cfgOffset(PIN_SDA), gpioInCfg());
  tlmm.write32(cfgOffset(PIN_SCL), gpioInCfg());
  tlmm.delayUs(10);
  r.sda_after_release = snap(PIN_SDA);
  r.scl_after_release = snap(PIN_SCL);
  r.sda_low_after_release = !padLevel(r.sda_after_release.io);
  r.clocks_sent = 0;
  while (!padLevel(tlmm.read32(ioOffset(PIN_SDA))) && r.clocks_sent < kRecoverClocks) {
    tlmm.write32(ioOffset(PIN_SCL), outLevel(false));
    tlmm.write32(cfgOffset(PIN_SCL), gpioOutCfg());  // SCL low
    tlmm.delayUs(5);
    tlmm.write32(cfgOffset(PIN_SCL), gpioInCfg());   // SCL released high
    tlmm.delayUs(5);
    ++r.clocks_sent;
  }
  r.sda_after_recover = snap(PIN_SDA);
  r.reset_after_recover = snap(PIN_RESET);
  r.irq_after_recover = snap(PIN_IRQ);
  const bool freed = padLevel(r.sda_after_recover.io);
  // Hand both pads back to the QUP (DTB pmx_i2c_5 state).
  tlmm.write32(cfgOffset(PIN_SDA), kI2cPinCfg);
  tlmm.write32(cfgOffset(PIN_SCL), kI2cPinCfg);
  r.recovered = freed;
  return freed;
}

// W39A: touch bring-up ORDER as a pure, host-testable helper. `Steps` provides
//   void spmiProbe(); bool rpmProbe(); void postL16Log(); void settleUs(uint32_t);
//   void releaseReset(); bool recoverBus(); bool configPins();
// Rail-first (l16_rpm >= 2): the touch IC must see GPIO12 low->high only AFTER
// L16 (2.85 V) is live, so the reset pulse happens post-power-on:
//   spmiProbe -> rpmProbe -> [if L16 changed] spmiProbe + postL16Log -> settle
//   -> releaseReset -> recoverBus -> configPins.
// Legacy (l16_rpm <= 1): releaseReset -> spmiProbe -> rpmProbe [-> spmiProbe +
// postL16Log] -> recoverBus -> configPins (unchanged behaviour).
constexpr uint32_t kL16SettleUs = 20000;  // L16 rail stabilization before the reset pulse
template <class Steps> bool qupTouchBringUp(Steps &s, unsigned l16RpmLevel, bool &pinsOk) {
  bool freed;
  if (l16RpmLevel >= 2) {
    s.spmiProbe();
    if (s.rpmProbe()) { s.spmiProbe(); s.postL16Log(); }
    s.settleUs(kL16SettleUs);
    s.releaseReset();
    freed = s.recoverBus();
  } else {
    s.releaseReset();
    s.spmiProbe();
    if (s.rpmProbe()) { s.spmiProbe(); s.postL16Log(); }
    freed = s.recoverBus();
  }
  pinsOk = s.configPins();
  return freed;
}

template <class IO> class QupI2c {
  IO &io;
  qup::Geometry geo;
  uint32_t clk_ctl = 0;
  unsigned out_slot = 0;
  uint32_t pending = 0, pending_bits = 0;
  unsigned error = qup::OK;
  qup::Diag diagSnap;
  // W39A: pre-W1C copy of the failing SE_I2C_STATUS / SE_ERROR_FLAGS.
  bool rawLatched_ = false;
  uint32_t rawStatus_ = 0, rawErrFlags_ = 0;
  bool scanDone_ = false, scanning_ = false;

  uint32_t op() const { return io.read32(qup::SE_OPERATIONAL); }
  uint32_t status() const { return io.read32(qup::SE_I2C_STATUS); }
  bool pollState(uint32_t want) {
    // Generation semantics (LK parity): the polled bit(s) are exactly
    // VALID|want — works for state bits (RUN/PAUSE/idle) and for the
    // MASTER_GEN bit the init path waits on.
    for (unsigned i = 0; i < 20000; ++i) {
      uint32_t s = io.read32(qup::SE_STATE);
      if ((s & (qup::STATE_VALID | want)) == (qup::STATE_VALID | want)) return true;
      io.delay();
    }
    error = qup::E_TIMEOUT_STATE; return false;
  }
  bool setState(uint32_t want) {
    if (!pollState(0)) return false;  // every transition needs a valid idle point
    io.write32(qup::SE_STATE, want);
    return pollState(want);
  }
  // Status error bits must be cleared by writing back exactly the reported
  // set (W1C), or the next transaction starts already "failed".
  bool checkStatus() {
    const uint32_t full = status();
    uint32_t s = full & qup::STATUS_ERROR_MASK;
    if (!s) return true;
    // W39A: latch the failing words BEFORE the W1C clears below, or
    // captureFailure() would only ever see the post-clear (zeroed) values.
    // First failure of an xfer wins; init() re-arms the latch per transaction.
    if (!rawLatched_) {
      rawLatched_ = true;
      rawStatus_ = full;
      rawErrFlags_ = io.read32(qup::SE_ERROR_FLAGS);
    }
    io.write32(qup::SE_I2C_STATUS, s);
    io.write32(qup::SE_ERROR_FLAGS, io.read32(qup::SE_ERROR_FLAGS) & 0x7f);
    error = (s & qup::NACK) ? qup::E_NACK : qup::E_STATUS;
    return false;
  }
  bool waitBusIdle() {
    for (unsigned i = 0; i < 40000; ++i) {
      if (!checkStatus()) return false;
      if (!(status() & qup::BUS_ACTIVE)) return true;
      io.delay();
    }
    error = qup::E_TIMEOUT_BUS; return false;
  }
  void slot(uint16_t v) {
    pending |= uint32_t(v) << pending_bits;
    pending_bits += 16;
    if (pending_bits == 32) { io.write32(qup::SE_OUT_FIFO, pending); pending = 0; pending_bits = 0; }
    out_slot += 2;
  }
  void flush() {
    if (pending_bits) { io.write32(qup::SE_OUT_FIFO, pending); pending = 0; pending_bits = 0; }
  }

 public:
  explicit QupI2c(IO &port) : io(port) {}
  unsigned lastError() const { return error; }
  // First-failure engine snapshot (only the first failure since clearDiag()).
  const qup::Diag &firstFailure() const { return diagSnap; }
  void clearDiag() { diagSnap = qup::Diag(); }
  void captureFailure() {
    if (diagSnap.valid) return;
    diagSnap.valid = true; diagSnap.err = error;
    diagSnap.state = io.read32(qup::SE_STATE);
    diagSnap.operational = io.read32(qup::SE_OPERATIONAL);
    diagSnap.error_flags = io.read32(qup::SE_ERROR_FLAGS);
    diagSnap.i2c_status = io.read32(qup::SE_I2C_STATUS);
    if (rawLatched_) {  // prefer the true pre-clear failing words (keeps nack=1)
      diagSnap.i2c_status = rawStatus_;
      diagSnap.error_flags = rawErrFlags_;
    }
    diagSnap.mx_input = io.read32(qup::SE_MX_INPUT_CNT);
    diagSnap.mx_read = io.read32(qup::SE_MX_READ_CNT);
    diagSnap.clk_ctl = io.read32(qup::SE_I2C_CLK_CTL);
  }
  uint32_t hwVersion() const { return io.read32(qup::SE_HW_VERSION); }
  uint32_t stateRaw() const { return io.read32(qup::SE_STATE); }
  uint32_t clkCtl() const { return io.read32(qup::SE_I2C_CLK_CTL); }
  const qup::Geometry &geometry() const { return geo; }

  // Standalone session teardown: one SW_RESET write, wait for the idle
  // point, re-decode geometry. Same bring-up the transaction path runs,
  // without starting a transaction (the RMI4 transport's error path:
  // after a failed read the caller resets the engine before re-arming).
  bool reset() {
    error = qup::OK;
    io.write32(qup::SE_SW_RESET, 1);
    if (!pollState(0)) return false;
    geo.decode(io.read32(qup::SE_IO_MODE));
    io.write32(qup::SE_CONFIG, 0);
    io.write32(qup::SE_OPERATIONAL, qup::OPER_CLEAR);
    io.write32(qup::SE_CONFIG, qup::CONFIG_I2C);
    if (!pollState(qup::MASTER_GEN)) return false;
    return true;
  }

  // Legacy FS divider for the master core: fs_div = (src/hz)/2 - 3, hs_div 3
  // — the encoding the boot stack on this SoC generation runs. The DT's
  // fs-clk-div/high-time-clk-div pair belongs to the Linux MTS path, not
  // this register; T0 verifies 400 kHz on the wire.
  void setClock(uint32_t src_hz, uint32_t bus_hz) {
    clk_ctl = (3U << 8) | (((src_hz / bus_hz) / 2 - 3) & 0xffU);
  }

  // A write immediately followed by a same-address read joins into ONE
  // bus transaction with a repeated start (the RMI4 pattern: write register
  // address, Sr, read payload). Other messages run standalone.
  bool xfer(qup::Msg *msgs, unsigned num) {
    const bool ok = xferImpl(msgs, num);
    if (!ok) captureFailure();
    return ok;
  }

  // W39A: ONE bounded diagnostic 7-bit bus scan (0x08..0x77, 1-byte read each),
  // meant to run once after the first E_NACK. It cannot recurse (scanning_) and
  // cannot repeat (scanDone_); it runs xferImpl() directly (never xfer()), and
  // saves/restores diagSnap/error/raw latch so firstFailure() and lastError()
  // still describe the ORIGINAL failure. Hits are the addresses that ACKed.
  struct ScanResult {
    unsigned hits = 0, probed = 0;
    uint8_t addrs[8] = {};  // first 8 ACKing addresses
    bool ran = false;
  };
  bool scanDone() const { return scanDone_; }
  ScanResult scanBus() {
    ScanResult r;
    if (scanDone_ || scanning_) return r;
    scanning_ = true; scanDone_ = true; r.ran = true;
    const qup::Diag savedDiag = diagSnap;
    const unsigned savedErr = error;
    const bool savedLatched = rawLatched_;
    const uint32_t savedRawS = rawStatus_, savedRawE = rawErrFlags_;
    for (unsigned a = 0x08; a <= 0x77; ++a) {
      uint8_t b = 0;
      qup::Msg m{uint16_t(a), true, 1, &b};
      ++r.probed;
      if (xferImpl(&m, 1)) {
        if (r.hits < 8) r.addrs[r.hits] = uint8_t(a);
        ++r.hits;
      }
    }
    // Leave the engine in a clean idle session, then restore the failure record.
    reset();
    diagSnap = savedDiag; error = savedErr;
    rawLatched_ = savedLatched; rawStatus_ = savedRawS; rawErrFlags_ = savedRawE;
    scanning_ = false;
    return r;
  }

 private:
  bool xferImpl(qup::Msg *msgs, unsigned num) {
    if (!num || num > 8) { error = qup::E_ARG; return false; }
    for (unsigned i = 0; i < num; ++i) {
      const qup::Msg &m = msgs[i];
      if (m.addr > 0x7f || !m.len || !m.buf || (m.read && m.len > 256)) {
        error = qup::E_ARG; return false;
      }
    }
    if (!init()) return false;
    for (unsigned i = 0; i < num; ) {
      const bool join = !msgs[i].read && i + 1 < num &&
                        msgs[i + 1].read && msgs[i + 1].addr == msgs[i].addr;
      if (!group(msgs[i], join ? &msgs[i + 1] : nullptr)) return false;
      i += join ? 2 : 1;
    }
    return true;
  }

  // One SW_RESET bring-up per transaction list, like the boot stack:
  // repeated starts ride the same session.
  bool init() {
    error = qup::OK;
    rawLatched_ = false;
    io.write32(qup::SE_SW_RESET, 1);
    if (!pollState(0)) return false;
    geo.decode(io.read32(qup::SE_IO_MODE));
    io.write32(qup::SE_CONFIG, 0);
    io.write32(qup::SE_OPERATIONAL, qup::OPER_CLEAR);
    io.write32(qup::SE_ERROR_FLAGS, 0x7f);
    io.write32(qup::SE_ERROR_FLAGS_EN, 0x7c);
    io.write32(qup::SE_CONFIG, qup::CONFIG_I2C);
    io.write32(qup::SE_I2C_CLK_CTL, 0);
    io.write32(qup::SE_I2C_STATUS, qup::STATUS_CLEAR);
    if (!pollState(qup::MASTER_GEN)) return false;
    return true;
  }

  bool group(qup::Msg &w, qup::Msg *rd) {
    if (rd && rd->len > 256) { error = qup::E_ARG; return false; }
    // Plain-mode capacity: START + write bytes (+START+REC for a read tail).
    unsigned stream = w.read ? 2 : w.len + 1 + (rd ? 2 : 0);
    if (!w.read && w.len >= geo.out_fifo - 1) { error = qup::E_ARG; return false; }  // generation's block-mode trigger
    if (stream > geo.out_fifo) { error = qup::E_ARG; return false; }
    if (rd && w.read && stream != 2) { error = qup::E_ARG; return false; }  // reads are always the group head

    if (!pollState(qup::MASTER_GEN)) return false;
    if (rd) {  // read side first: program mode + count, then the stream
      if (rd->len <= geo.in_fifo) {
        io.write32(qup::SE_IO_MODE, qup::PACK_EN | qup::UNPACK_EN);
        io.write32(qup::SE_MX_READ_CNT, rd->len);
      } else {
        io.write32(qup::SE_IO_MODE, qup::RD_BLK | qup::PACK_EN | qup::UNPACK_EN);
        io.write32(qup::SE_MX_INPUT_CNT, rd->len);
      }
    } else
      io.write32(qup::SE_IO_MODE, qup::PACK_EN | qup::UNPACK_EN);

    if (!setState(qup::STATE_RUN)) return false;
    io.write32(qup::SE_I2C_CLK_CTL, clk_ctl);
    if (!setState(qup::STATE_PAUSE)) return false;
    out_slot = 0; pending = 0; pending_bits = 0;

    if (w.read) {
      slot(uint16_t(qup::T_START | ((w.addr << 1) | 1)));
      slot(uint16_t(qup::T_REC | (w.len == 256 ? 0 : w.len)));
      rd = &w;  // pure read group: the head IS the read tail
    } else {
      slot(uint16_t(qup::T_START | uint16_t(w.addr << 1)));
      for (unsigned b = 0; b < w.len; ++b)
        slot(rd || b + 1 < w.len ? uint16_t(qup::T_DATA | w.buf[b])
                                 : uint16_t(qup::T_LAST | w.buf[b]));
      if (rd) {  // joined: repeated start, stream ends after REC via HW NACK+STOP
        slot(uint16_t(qup::T_START | ((rd->addr << 1) | 1)));
        slot(uint16_t(qup::T_REC | (rd->len == 256 ? 0 : rd->len)));
      }
    }
    flush();
    if (!setState(qup::STATE_RUN)) return false;

    if (rd) return drain(*rd) && waitBusIdle();
    return waitBusIdle();
  }

  // Drain exactly len bytes, word by word; the high byte is real only for
  // even continuation positions and is discarded at an odd tail.
  bool drain(qup::Msg &rd) {
    unsigned want = rd.len, got = 0, idle_polls = 0;
    while (got < want) {
      if (!checkStatus()) return false;
      bool ready = false;
      while (!ready) {
        ready = (op() & qup::IN_NOT_EMPTY) != 0;
        if (ready) break;
        if (!checkStatus()) return false;
        if (++idle_polls > 100000) { error = qup::E_TIMEOUT_IN; return false; }
        io.delay();
      }
      uint32_t word = io.read32(qup::SE_IN_FIFO);
      rd.buf[got++] = uint8_t(word);
      if (got < want) rd.buf[got++] = uint8_t(word >> 16);
      io.write32(qup::SE_OPERATIONAL, qup::IN_SVC);
    }
    return true;
  }
};

// ---- SPMI PMIC arbiter v2 (MSM8916) fixture helpers ------------------------
// Every offset below is [V] against msm8916-mainline drivers/spmi/spmi-pmic-arb.c
// (see wave33/W33B-2/REPORT.md for the historical claims). Core/cnfg lookups
// issue loads only. readByte/readLdo WRITE Observer CMD to initiate PMIC reads;
// no WDATA store does not mean zero MMIO writes. These raw templates do not
// establish power/clock safety or grant command-write permission. The kernel
// shell disables the legacy probe and guards the separate APID metadata path.
namespace spmi {
constexpr uint32_t CORE_BASE = 0x0200f000, CORE_SIZE = 0x1000;
constexpr uint32_t OBSRVR_BASE = 0x02c00000;
constexpr uint32_t PMIC_ARB_VERSION = 0x0000;             // l.25
constexpr uint32_t VERSION_V2_MIN = 0x20010000;           // l.26
constexpr uint32_t VERSION_V3_MIN = 0x30000000;           // l.27 (v2 band is [V2_MIN, V3_MIN))
constexpr uint32_t APID_MAP_BASE = 0x800, APID_MAP_STRIDE = 4;  // l.1715 apid_map_offset_v2
constexpr unsigned PPID_SHIFT = 8, PPID_MASK = 0xfff;     // l.1130 / l.113
constexpr unsigned MAX_PERIPHS = 512;                     // l.106 PMIC_ARB_MAX_PERIPHS
constexpr unsigned kMaxPeriphs = MAX_PERIPHS;             // APID cap for the cnfg owner table (W35B-1)
constexpr uint32_t OBS_EE_STRIDE = 0x1000, OBS_APID_STRIDE = 0x8000;  // l.1302
constexpr uint32_t OBS_CMD = 0x00, OBS_STATUS = 0x08, OBS_RDATA0 = 0x18;  // l.38-44
constexpr uint32_t ST_DONE = 1U << 0, ST_FAILURE = 1U << 1, ST_DENIED = 1U << 2,
                   ST_DROPPED = 1U << 3;                  // l.67-70
constexpr uint32_t OP_EXT_READL = 1;                      // l.79 PMIC_ARB_OP_EXT_READL
constexpr unsigned TIMEOUT_POLLS = 1000;                  // l.109 PMIC_ARB_TIMEOUT_US
constexpr uint32_t EE = 0;                                // DT qcom,pmic-arb-ee = <0>
constexpr unsigned SID_PM8916 = 1;
constexpr unsigned PERIPH_L6 = 0x45, PERIPH_L16 = 0x4f;
// PM8916 LDO register offsets: +0x40/+0x41/+0x46 [V] qcom_spmi-regulator.c l.189-192;
// +0x08 STATUS1 is [U] (not defined in the Linux regulator driver).
constexpr unsigned LDO_STATUS1 = 0x08, LDO_VOLT_RANGE = 0x40, LDO_VOLT_SET = 0x41,
                   LDO_ENABLE = 0x46;
// PM8916 LDO identity bytes read back through EXT_READL (OBSRVR): type at
// +0x04, subtype at +0x05 (PLDO vs NLDO code), W35B-1.
constexpr uint32_t kRegType = 0x04u, kRegSubtype = 0x05u;
// PMIC arbiter cnfg window (DT spmi@200f000 reg-names cnfg 0x200a000/0x1000) and
// the v2 APID ownership table: apid_owner = cnfg + 0x700 + 4*apid, owner EE =
// word & 0x7 (spmi-pmic-arb.c l.1735-1737 / l.63), W35B-1.
constexpr uint32_t kCnfgBase = 0x0200a000u, kCnfgSize = 0x1000u;
constexpr uint32_t kOwnerBase = 0x700u;
constexpr unsigned kLevelNone = 0, kLevelMap = 1, kLevelObsrvr = 2;

enum Err : unsigned {
  OK = 0, E_VERSION = 1, E_NOT_FOUND = 2, E_BOUNDS = 3, E_TIMEOUT = 4,
  E_DENIED = 5, E_FAILURE = 6, E_DROPPED = 7, BadArg = 8,
};

// Returns true when the version word is an arbiter v2 (the band MSM8916 reports).
constexpr bool isV2(uint32_t ver) { return ver >= VERSION_V2_MIN && ver < VERSION_V3_MIN; }
constexpr uint32_t ppid(unsigned sid, unsigned periph) { return (sid << 8) | (periph & 0xff); }
// Byte offset of an APID's channel inside the OBSRVR window for EE `ee`.
constexpr uint32_t obsOffset(unsigned apid, unsigned ee) {
  return OBS_EE_STRIDE * ee + OBS_APID_STRIDE * apid;
}
// EXT_READL command word for a single byte at in-peripheral address `reg`.
constexpr uint32_t readCmd(unsigned reg) { return (OP_EXT_READL << 27) | ((reg & 0xff) << 4); }

// Scan the v2 APID->PPID table in core for `want` (read-only). `C` exposes read32().
// Returns the APID or -1 when absent. Bounded to MAX_PERIPHS and the core window.
template <class C> int findApid(C &core, uint32_t want, unsigned maxApid = MAX_PERIPHS) {
  if (maxApid > MAX_PERIPHS) maxApid = MAX_PERIPHS;
  for (unsigned a = 0; a < maxApid; ++a) {
    const uint32_t off = APID_MAP_BASE + APID_MAP_STRIDE * a;
    if (off + 4 > CORE_SIZE) break;                 // never read past the mapped page
    const uint32_t v = core.read32(off);
    if (!v) continue;                               // unmapped APID
    if (((v >> PPID_SHIFT) & PPID_MASK) == want) return int(a);
  }
  return -1;
}

struct MapResult {
  uint32_t version = 0;
  bool versionOk = false;
  int apidL6 = -1, apidL16 = -1;
  unsigned err = OK;
};
// Level >= 1: read VERSION, require v2, look up SID1 periph 0x45 / 0x4f.
template <class C> MapResult probeMap(C &core) {
  MapResult m;
  m.version = core.read32(PMIC_ARB_VERSION);
  m.versionOk = isV2(m.version);
  if (!m.versionOk) { m.err = E_VERSION; return m; }  // wrong generation: touch nothing else
  m.apidL6 = findApid(core, ppid(SID_PM8916, PERIPH_L6));
  m.apidL16 = findApid(core, ppid(SID_PM8916, PERIPH_L16));
  if (m.apidL6 < 0 || m.apidL16 < 0) m.err = E_NOT_FOUND;
  return m;
}

// Byte offset of an APID's ownership word inside the cnfg window:
// cnfg + 0x700 + 4*apid (spmi-pmic-arb.c l.1735-1737). Bounds-checked against
// the 4 KB cnfg window; an APID beyond it (or past kMaxPeriphs) is refused.
constexpr uint32_t ownerOffset(unsigned apid) { return kOwnerBase + 4u * apid; }
constexpr bool ownerInWindow(unsigned apid) {
  return apid < kMaxPeriphs && ownerOffset(apid) + 4u <= kCnfgSize;
}

// Read one APID's ownership word (raw 32-bit + EE) from the cnfg window.
// Bounds-guarded: apid >= kMaxPeriphs or a word straddling the 4 KB cnfg window
// returns BadArg with the outputs untouched. `C` exposes read32() at
// cnfg-window-relative offsets; the window is READ-ONLY (no write accessor).
template <class C> unsigned readApidOwner(C &cnfg, unsigned apid, uint32_t *rawOut,
                                          unsigned *ownerOut) {
  if (!ownerInWindow(apid)) return BadArg;
  *rawOut = cnfg.read32(ownerOffset(apid));
  *ownerOut = *rawOut & 0x7u;  // EE = bits[2:0] (spmi-pmic-arb.c l.63)
  return OK;
}

struct OwnerResult {
  uint32_t l6_owner_raw = 0, l16_owner_raw = 0;
  unsigned l6_owner = 0, l16_owner = 0;  // EE = raw & 0x7
  unsigned err = OK;
};
// Level >= 1: read the ownership words of the two PM8916 LDO APIDs found by
// probeMap. A missing APID (-1) is skipped with E_NOT_FOUND; an out-of-window
// APID is skipped with BadArg. Both raw words and EE values are recorded.
template <class C> OwnerResult probeOwner(C &cnfg, const MapResult &m) {
  OwnerResult o;
  const int ap[2] = {m.apidL6, m.apidL16};
  uint32_t *raw[2] = {&o.l6_owner_raw, &o.l16_owner_raw};
  unsigned *ee[2] = {&o.l6_owner, &o.l16_owner};
  for (unsigned i = 0; i < 2; ++i) {
    const int a = ap[i];
    if (a < 0) { o.err = E_NOT_FOUND; continue; }  // APID absent from the map
    const unsigned e = readApidOwner(cnfg, unsigned(a), raw[i], ee[i]);
    if (e != OK) o.err = e;
  }
  return o;
}
// One PMIC byte read performs one Observer CMD MMIO STORE, then STATUS/RDATA
// loads. O supplies writeCmd/read32/pollDelay; offsets are observer-relative.
// Poll count is bounded; an individual hardware access can still fail to return.
template <class O> unsigned readByte(O &obs, unsigned apid, unsigned reg, uint8_t &out) {
  const uint32_t base = obsOffset(apid, EE);
  obs.writeCmd(base + OBS_CMD, readCmd(reg));
  uint32_t st = 0;
  for (unsigned i = 0; i < TIMEOUT_POLLS; ++i) {   // bounded iterations only
    st = obs.read32(base + OBS_STATUS);
    if (st & ST_DONE) {
      if (st & ST_DENIED) return E_DENIED;
      if (st & ST_FAILURE) return E_FAILURE;
      if (st & ST_DROPPED) return E_DROPPED;
      out = uint8_t(obs.read32(base + OBS_RDATA0));
      return OK;
    }
    obs.pollDelay();
  }
  return E_TIMEOUT;
}

struct LdoRegs {
  uint8_t status1 = 0, vrange = 0, vset = 0, enable = 0;
  uint8_t type = 0, subtype = 0;  // +0x04/+0x05 identity bytes (W35B-1)
  unsigned err = OK;
};
template <class O> LdoRegs readLdo(O &obs, unsigned apid) {
  LdoRegs r;
  // Level >= 2 read set: identity bytes first (PLDO vs NLDO subtype), then the
  // voltage/enable quartet. All via the same bounded EXT_READL path.
  const unsigned regs[6] = {uint32_t(kRegType), uint32_t(kRegSubtype), LDO_STATUS1,
                            LDO_VOLT_RANGE, LDO_VOLT_SET, LDO_ENABLE};
  uint8_t *dst[6] = {&r.type, &r.subtype, &r.status1, &r.vrange, &r.vset, &r.enable};
  for (unsigned i = 0; i < 6; ++i) {
    const unsigned e = readByte(obs, apid, regs[i], *dst[i]);
    if (e != OK) { r.err = e; return r; }  // stop at the first failure
  }
  return r;
}
}  // namespace spmi

// BEGIN Y35A_SPMI_APID_RO_CORE
// Target PPIDs are independently confirmed by the PD1502 DTB10 audit.
// Standalone J collector/formatter bodies below are retained verbatim.
/* Offline prototype, C11/C++17. No physical addresses or store callbacks.
 * Local layout evidence: I2cCore.h:615-640,664-710 (read-only input).
 * This describes that implementation, NOT a PD1502 register specification.
 * A real caller must verify resources, read side effects, clock availability,
 * and layout first, and provide bounded, synchronous, exclusive RO callbacks.
 * A stable sample is neither an atomic hardware snapshot nor CMD permission.
 */
#ifndef XINGCHI_J_SPMI_APID_RO_PROBE_H
#define XINGCHI_J_SPMI_APID_RO_PROBE_H
#include <stddef.h>
#include <stdint.h>

#ifndef JAP_ENABLE
#define JAP_ENABLE 0
#endif
#if JAP_ENABLE != 0 && JAP_ENABLE != 1
#error "JAP_ENABLE must be exactly zero or one"
#endif

#ifdef __cplusplus
extern "C" {
#endif

enum { JAP_APIDS = 512, JAP_TARGETS = 8, JAP_HOST = 1, JAP_KERNEL_RO = 2 };
enum jap_window { JAP_CORE, JAP_CNFG, JAP_OBSERVER };
enum jap_register { JAP_VERSION, JAP_MAP, JAP_OWNER, JAP_STATUS };
enum jap_error {
    JAP_OK, JAP_BADARG, JAP_GATED, JAP_BACKEND, JAP_BUSY, JAP_USED,
    JAP_CONTRACT, JAP_BOUNDS, JAP_IO, JAP_REVOKED, JAP_CLOCK, JAP_TIMEOUT,
    JAP_VERSION_ERROR, JAP_MAP_SENTINEL, JAP_DUPLICATE, JAP_MISSING,
    JAP_OWNER_MISMATCH, JAP_STATUS_NONZERO, JAP_CHANGED
};

/* arbiter v2 STATUS word (I2cCore.h:626-627): bit0 DONE, bit1 FAILURE,
 * bit2 DENIED, bit3 DROPPED. Linux v6.12 spmi-pmic-arb.c:306-331 tests DONE
 * first, then DENIED, FAILURE, DROPPED. Only the low nibble is defined by v2;
 * a bit above it is not certified by anything and is treated fail-closed:
 * DONE with an unknown bit set is DONE_ERROR, never DONE_OK.
 * IDLE (0) and DONE_OK (DONE, three error bits clear, no unknown bit) accept;
 * DONE_ERROR and NOT_DONE (non-zero without DONE) reject the target. */
#define JAP_STATUS_CLASS_ENUM 1
enum jap_status_class {
    JAP_STATUS_IDLE, JAP_STATUS_DONE_OK, JAP_STATUS_DONE_ERROR,
    JAP_STATUS_NOT_DONE
};

static inline enum jap_status_class jap_status_classify(uint32_t status)
{
    uint32_t word = status & 15u;
    if (status == 0u) return JAP_STATUS_IDLE;
    if ((word & 1u) == 0u) return JAP_STATUS_NOT_DONE;
    if ((word & 14u) != 0u || (status & ~15u) != 0u) return JAP_STATUS_DONE_ERROR;
    return JAP_STATUS_DONE_OK;
}

static inline const char *jap_status_class_name(enum jap_status_class c)
{
    switch (c) {
    case JAP_STATUS_IDLE: return "IDLE";
    case JAP_STATUS_DONE_OK: return "DONE_OK";
    case JAP_STATUS_DONE_ERROR: return "DONE_ERROR";
    case JAP_STATUS_NOT_DONE: return "NOT_DONE";
    }
    return "UNKNOWN";
}

typedef struct { uint32_t ppid; const char *name; } jap_target;
/* Linux v6.12 commit 06090c9b622a7e1f797e775db4c035e0d779b76e,
 * pm8916.dtsi: PON reg, BMS reg, four LBC reg entries; codec f0 reg and
 * f1 IRQ references. PPID = (USID << 8) | (peripheral base >> 8).
 * These are upstream lookup candidates, NOT measured APIDs or identity-read
 * permission. In particular f1 is IRQ-referenced, not an inferred range. */
static inline const jap_target *jap_target_at(unsigned i)
{
    static const jap_target items[JAP_TARGETS] = {
        {0x008u, "PON"}, {0x040u, "VM_BMS"},
        {0x010u, "LBC_CHGR"}, {0x012u, "LBC_BAT_IF"},
        {0x013u, "LBC_USB"}, {0x016u, "LBC_MISC"},
        {0x1f0u, "CODEC_F0"}, {0x1f1u, "CODEC_F1_IRQ_REFERENCED"}
    };
    return i < JAP_TARGETS ? &items[i] : NULL;
}

typedef struct {
    void *ctx;
    unsigned backend, ee, resource_contract, layout_read_contract;
    uint32_t core_length, cnfg_length, observer_length;
    uint64_t run_id, tick_budget;
    int (*authority)(void *, unsigned *, uint64_t *);
    int (*try_lock)(void *);
    void (*unlock)(void *);
    int (*clock_tick)(void *, uint64_t *);
    int (*read32)(void *, enum jap_window, uint32_t, uint32_t *);
} jap_bus;

typedef struct { unsigned active, used; } jap_state;
typedef struct {
    uint32_t ppid, apid, matches, owner_valid, owner_raw;
    uint32_t status_valid, status0, status1, status_class, error;
} jap_row;
typedef struct {
    uint64_t run_id;
    uint32_t backend, ee, core_length, cnfg_length, observer_length;
    uint32_t version, maps_read, reads, stable, valid, error;
    uint32_t map[JAP_APIDS], owner[JAP_APIDS], owner_valid[JAP_APIDS];
    jap_row target[JAP_TARGETS];
    /* Zero for this no-store-callback metadata collector only. Not a counter
     * for the whole driver/device or for legacy Observer CMD writes.
     * These fields never authorize a transaction. */
    uint32_t writes, cmd_authorized;
} jap_snapshot;

static inline void jap_clear(jap_snapshot *s)
{
    size_t n;
    unsigned i;
    unsigned char *p = (unsigned char *)s;
    for (n = 0; n < sizeof(*s); ++n) p[n] = 0;
    s->error = JAP_BADARG;
    for (i = 0; i < JAP_TARGETS; ++i) {
        s->target[i].ppid = jap_target_at(i)->ppid;
        s->target[i].apid = JAP_APIDS;
        s->target[i].error = JAP_MISSING;
    }
}

/* Exact register whitelist; all arithmetic widened BEFORE multiplication.
 * Window lengths are supplied by the caller and never expanded here.
 * Relative evidence caps are conservative, not physical resource proofs. */
static inline enum jap_error jap_location(const jap_bus *b,
    enum jap_register reg, unsigned index, enum jap_window *window, uint32_t *off)
{
    uint64_t address = 0, length = 0;
    enum jap_window w;
    if (b == NULL || window == NULL || off == NULL || b->ee > 7u)
        return JAP_BADARG;
    switch (reg) {
    case JAP_VERSION:
        if (index != 0u) return JAP_BADARG;
        w = JAP_CORE; length = b->core_length; break;
    case JAP_MAP:
        if (index >= JAP_APIDS) return JAP_BOUNDS;
        w = JAP_CORE; length = b->core_length;
        address = UINT64_C(0x800) + UINT64_C(4) * index; break;
    case JAP_OWNER:
        if (index >= JAP_APIDS) return JAP_BOUNDS;
        w = JAP_CNFG; length = b->cnfg_length;
        address = UINT64_C(0x700) + UINT64_C(4) * index; break;
    case JAP_STATUS:
        if (index >= JAP_APIDS) return JAP_BOUNDS;
        w = JAP_OBSERVER; length = b->observer_length;
        address = UINT64_C(0x8000) * index +
                  UINT64_C(0x1000) * b->ee + UINT64_C(8); break;
    default: return JAP_BADARG;
    }
    if ((w == JAP_CORE && length > 0x1000u) ||
        (w == JAP_CNFG && length > 0x1000u) ||
        (w == JAP_OBSERVER && length > 0x400000u) ||
        address + 4u > length) return JAP_BOUNDS; /* MUTATE: bounds */
    *window = w; *off = (uint32_t)address;
    return JAP_OK;
}

typedef struct {
    jap_bus bus;
    uint64_t generation, first_tick, last_tick;
    jap_snapshot *out;
} jap_transaction;

static inline enum jap_error jap_authorized(jap_transaction *t)
{
    unsigned allowed = 0;
    uint64_t generation = 0;
    if (t->bus.authority(t->bus.ctx, &allowed, &generation) != 0 ||
        allowed != 1u || generation != t->generation) return JAP_REVOKED;
    return JAP_OK;
}

static inline enum jap_error jap_guard(jap_transaction *t)
{
    uint64_t now = 0;
    enum jap_error e = jap_authorized(t);
    if (e != JAP_OK) return e;
    if (t->bus.clock_tick(t->bus.ctx, &now) != 0 || now < t->last_tick)
        return JAP_CLOCK;
    t->last_tick = now;
    if (now - t->first_tick >= t->bus.tick_budget) return JAP_TIMEOUT;
    return jap_authorized(t);
}

static inline enum jap_error jap_get(jap_transaction *t, enum jap_register reg,
                                    unsigned index, uint32_t *value)
{
    enum jap_window window = JAP_CORE;
    uint32_t offset = 0, raw = 0;
    enum jap_error e = jap_location(&t->bus, reg, index, &window, &offset);
    if (e != JAP_OK) return e;
    e = jap_guard(t);
    if (e != JAP_OK) return e;
    ++t->out->reads;
    if (t->bus.read32(t->bus.ctx, window, offset, &raw) != 0) return JAP_IO;
    e = jap_guard(t);
    if (e == JAP_OK) *value = raw;
    return e;
}

/* Caller owns snapshot (~6.5 KB) and state; neither is put on kernel stack.
 * No allocation, mapping, retries, sleeps, status clearing or auto-start.
 * The state must persist for this boot. After the first acquired attempt the
 * caller must not reset it to retry. A nonblocking lock covers this caller,
 * not firmware/other EEs. Arguments must be distinct, live objects. Trusted
 * callbacks must not mutate these objects or perform any hardware stores. */
static inline enum jap_error jap_collect(jap_state *state, const jap_bus *binding,
                                        unsigned boot_value, jap_snapshot *s)
{
    jap_transaction t;
    uint64_t generation = 0, first_tick = 0;
    unsigned allowed = 0, i, j, k, locked = 0;
    uint32_t raw = 0;
    enum jap_error e = JAP_BADARG;
    if (s == NULL) return JAP_BADARG;
    jap_clear(s);
    if (JAP_ENABLE != 1 || boot_value != 1u) {
        s->error = JAP_GATED; return JAP_GATED; /* MUTATE: gate */
    }
    if (state == NULL || binding == NULL) return JAP_BADARG;
    if (state->active != 0u) { s->error = JAP_BUSY; return JAP_BUSY; }
    if (state->used != 0u) { s->error = JAP_USED; return JAP_USED; }
    t.bus = *binding; t.out = s;
    s->run_id = t.bus.run_id; s->backend = t.bus.backend; s->ee = t.bus.ee;
    s->core_length = t.bus.core_length; s->cnfg_length = t.bus.cnfg_length;
    s->observer_length = t.bus.observer_length;
    if (t.bus.backend != JAP_HOST && t.bus.backend != JAP_KERNEL_RO) {
        s->error = JAP_BACKEND; return JAP_BACKEND;
    }
    if (t.bus.resource_contract != 1u || t.bus.layout_read_contract != 1u) {
        s->error = JAP_CONTRACT; return JAP_CONTRACT;
    }
    if (t.bus.ee != 0u || t.bus.core_length == 0u ||
        t.bus.core_length > 0x1000u || t.bus.cnfg_length == 0u ||
        t.bus.cnfg_length > 0x1000u || t.bus.observer_length == 0u ||
        t.bus.observer_length > 0x400000u || t.bus.run_id == 0u ||
        t.bus.tick_budget == 0u || t.bus.tick_budget > UINT64_C(1000000) ||
        t.bus.authority == NULL || t.bus.try_lock == NULL ||
        t.bus.unlock == NULL || t.bus.clock_tick == NULL || t.bus.read32 == NULL)
        return JAP_BADARG;
    if (t.bus.authority(t.bus.ctx, &allowed, &generation) != 0 || allowed != 1u) {
        s->error = JAP_REVOKED; return JAP_REVOKED;
    }
    t.generation = generation; state->active = 1u;
    if (t.bus.try_lock(t.bus.ctx) != 1) { e = JAP_BUSY; goto done; }
    locked = 1u; state->used = 1u;
    if (t.bus.clock_tick(t.bus.ctx, &first_tick) != 0) { e = JAP_CLOCK; goto done; }
    t.first_tick = first_tick; t.last_tick = first_tick;

#define JAP_GET(reg_, index_, value_) do { \
    e = jap_get(&t, (reg_), (index_), &(value_)); \
    if (e != JAP_OK) goto done; \
} while (0)

    JAP_GET(JAP_VERSION, 0u, s->version);
    if (s->version < UINT32_C(0x20010000) || s->version >= UINT32_C(0x30000000)) {
        e = JAP_VERSION_ERROR; goto done;
    }
    for (i = 0; i < JAP_APIDS; ++i) {
        JAP_GET(JAP_MAP, i, s->map[i]);
        ++s->maps_read;
        /* Explicit fail-closed sentinel policy, not a reserved-bit definition. */
        if (s->map[i] == UINT32_MAX) { e = JAP_MAP_SENTINEL; goto done; }
    }
    /* Reject duplicates across the ENTIRE table, including non-target PPIDs.
     * Unknown high/low map bits remain opaque and are not invented as flags. */
    for (i = 0; i < JAP_APIDS; ++i) {
        if (s->map[i] == 0u) continue;
        for (j = 0; j < i; ++j)
            if (s->map[j] != 0u &&
                ((s->map[j] >> 8) & 0xfffu) == ((s->map[i] >> 8) & 0xfffu)) {
                e = JAP_DUPLICATE; goto done; /* MUTATE: duplicate */
            }
    }
    for (i = 0; i < JAP_APIDS; ++i) {
        if (s->map[i] == 0u) continue;
        JAP_GET(JAP_OWNER, i, s->owner[i]);
        s->owner_valid[i] = 1u;
        for (k = 0; k < JAP_TARGETS; ++k) {
            jap_row *r = &s->target[k];
            if (((s->map[i] >> 8) & 0xfffu) != r->ppid) continue;
            ++r->matches; r->apid = i; r->owner_valid = 1u; r->owner_raw = s->owner[i];
        }
    }
    /* No read of Observer STATUS for missing/foreign/out-of-window rows. */
    for (k = 0; k < JAP_TARGETS; ++k) {
        jap_row *r = &s->target[k];
        enum jap_window window = JAP_CORE;
        uint32_t off = 0;
        if (r->matches != 1u) continue;
        r->error = JAP_BOUNDS;
        if (jap_location(&t.bus, JAP_STATUS, r->apid, &window, &off) != JAP_OK) continue;
        r->error = JAP_OWNER_MISMATCH;
        if ((r->owner_raw & 7u) != t.bus.ee) continue; /* MUTATE: owner */
        JAP_GET(JAP_STATUS, r->apid, r->status0);
        r->status_valid = 1u;
        r->status_class = (uint32_t)jap_status_classify(r->status0);
        r->error = (r->status_class == JAP_STATUS_IDLE ||
                    r->status_class == JAP_STATUS_DONE_OK)
                       ? JAP_OK : JAP_STATUS_NONZERO;
    }
    /* Two full table/owner passes; a best-effort change detector, not atomicity. */
    JAP_GET(JAP_VERSION, 0u, raw);
    if (raw != s->version) { e = JAP_CHANGED; goto done; }
    for (i = 0; i < JAP_APIDS; ++i) {
        JAP_GET(JAP_MAP, i, raw);
        if (raw != s->map[i]) { e = JAP_CHANGED; goto done; }
        if (s->owner_valid[i] == 0u) continue;
        JAP_GET(JAP_OWNER, i, raw);
        if (raw != s->owner[i]) { e = JAP_CHANGED; goto done; }
    }
    for (k = 0; k < JAP_TARGETS; ++k) {
        jap_row *r = &s->target[k];
        if (r->status_valid == 0u) continue;
        JAP_GET(JAP_STATUS, r->apid, r->status1);
        if (r->status1 != r->status0) { e = JAP_CHANGED; goto done; }
    }
    e = jap_guard(&t);
    if (e != JAP_OK) goto done; /* MUTATE: final guard */
    s->stable = 1u;
    for (k = 0; k < JAP_TARGETS; ++k)
        if (s->target[k].error != JAP_OK) { e = (enum jap_error)s->target[k].error; break; }
    if (e == JAP_OK) s->valid = 1u;
done:
    if (locked != 0u) t.bus.unlock(t.bus.ctx);
    state->active = 0u; s->error = (uint32_t)e;
    if (e != JAP_OK) s->valid = 0u;
    return e;
#undef JAP_GET
}

/* Optional integration entry implemented in spmi_apid_ro_kernel.cpp. */
enum jap_error y35a_spmi_apid_ro_kernel_probe(jap_state *, const jap_bus *, jap_snapshot *);

#ifdef __cplusplus
}
#endif
#endif

#ifndef XINGCHI_J_SPMI_APID_RO_LOG_H
#define XINGCHI_J_SPMI_APID_RO_LOG_H

/* Canonical bounded ASCII records, no printf dependency in the core. */
typedef int (*jap_line_sink)(void *, const char *);
typedef struct { char text[256]; size_t used; unsigned failed; } jap_line;
static inline void jap_text(jap_line *l, const char *text)
{
    while (*text != '\0') {
        if (l->used + 1u >= sizeof(l->text)) { l->failed = 1u; return; }
        l->text[l->used++] = *text++;
    }
    l->text[l->used] = '\0';
}
static inline void jap_field(jap_line *l, const char *name, uint64_t value, unsigned digits)
{
    static const char hex[] = "0123456789abcdef";
    unsigned i;
    jap_text(l, name);
    if (digits != 8u && digits != 16u) { l->failed = 1u; return; }
    for (i = digits; i != 0u; --i) {
        char s[2];
        s[0] = hex[(value >> (4u * (i - 1u))) & 15u]; s[1] = '\0';
        jap_text(l, s);
    }
}
static inline void jap_text_field(jap_line *l, const char *name, const char *text)
{
    jap_text(l, name);
    jap_text(l, text);
}
static inline void jap_line_begin(jap_line *l, const char *type)
{
    l->used = 0u; l->failed = 0u; l->text[0] = '\0';
    jap_text(l, "JAP1 "); jap_text(l, type);
}
static inline int jap_send(jap_line *l, jap_line_sink sink, void *ctx)
{
    return l->failed != 0u ? -1 : sink(ctx, l->text);
}
static inline int jap_emit(const jap_snapshot *s, jap_line_sink sink, void *ctx)
{
    jap_line line;
    unsigned i;
    if (s == NULL || sink == NULL) return -1;
    jap_line_begin(&line, "BEGIN");
    jap_field(&line, " run=", s->run_id, 16u);
    jap_field(&line, " backend=", s->backend, 8u);
    jap_field(&line, " ee=", s->ee, 8u);
    jap_field(&line, " core=", s->core_length, 8u);
    jap_field(&line, " cnfg=", s->cnfg_length, 8u);
    jap_field(&line, " obs=", s->observer_length, 8u);
    jap_field(&line, " version=", s->version, 8u);
    if (jap_send(&line, sink, ctx) != 0) return -1;
    for (i = 0; i < JAP_APIDS; ++i) {
        jap_line_begin(&line, "MAP");
        jap_field(&line, " apid=", i, 8u);
        jap_field(&line, " raw=", s->map[i], 8u);
        jap_field(&line, " owner_valid=", s->owner_valid[i], 8u);
        jap_field(&line, " owner=", s->owner[i], 8u);
        if (jap_send(&line, sink, ctx) != 0) return -1;
    }
    for (i = 0; i < JAP_TARGETS; ++i) {
        const jap_row *r = &s->target[i];
        jap_line_begin(&line, "TARGET");
        jap_field(&line, " index=", i, 8u);
        jap_field(&line, " ppid=", r->ppid, 8u);
        jap_field(&line, " apid=", r->apid, 8u);
        jap_field(&line, " matches=", r->matches, 8u);
        jap_field(&line, " owner_valid=", r->owner_valid, 8u);
        jap_field(&line, " owner=", r->owner_raw, 8u);
        jap_field(&line, " status_valid=", r->status_valid, 8u);
        jap_field(&line, " status0=", r->status0, 8u);
        jap_field(&line, " status1=", r->status1, 8u);
        jap_text_field(&line, " class=",
                       r->status_valid != 0u
                           ? jap_status_class_name(
                                 (enum jap_status_class)r->status_class)
                           : "NOT_READ");
        jap_field(&line, " error=", r->error, 8u);
        if (jap_send(&line, sink, ctx) != 0) return -1;
    }
    jap_line_begin(&line, "END");
    jap_field(&line, " run=", s->run_id, 16u);
    jap_field(&line, " error=", s->error, 8u);
    jap_field(&line, " stable=", s->stable, 8u);
    jap_field(&line, " valid=", s->valid, 8u);
    jap_field(&line, " maps_read=", s->maps_read, 8u);
    jap_field(&line, " reads=", s->reads, 8u);
    jap_field(&line, " writes=", s->writes, 8u);
    jap_field(&line, " cmd_authorized=", s->cmd_authorized, 8u);
    return jap_send(&line, sink, ctx);
}
#endif
// END Y35A_SPMI_APID_RO_CORE

/* Dedicated TFA9897 transport, separate from NativeQupI2c's QUP5 touch
 * readAt()/scan/recovery. The trusted board owner must already hold the bus
 * lock and bind a powered, clocked QUP6 instance at the exact base.
 * live_rev_authorized is a separate authorization for a selector transfer.
 * This performs controller reset/W1C writes inside xfer(), so it is NOT an
 * M0 read-only operation. No caller in this patch binds a live controller.
 * No retries, status read, bus scan, GPIO, RPM or gain write is added.
 * Existing QUP poll loops are bounded; wall-clock timing is UNVERIFIED. */
template <class C> static inline int y35a_tfa9897_pri_read_revision(
    C &core, uint32_t bound_base, const y35a_tfa_pri_config *config,
    unsigned live_rev_authorized, y35a_tfa_result *result)
{
    if (!result) return Y35A_TFA_BAD_ARG;
    *result = y35a_tfa_pri_revision(Y35A_TFA_UNKNOWN, nullptr);
    const int gate = y35a_tfa_pri_config_check(config);
    if (gate != Y35A_TFA_OK) { result->code = gate; return gate; }
    if (bound_base != Y35A_TFA_QUP6_BASE || live_rev_authorized != 1u) {
        result->code = Y35A_PRI_LIVE_NOT_BOUND; return result->code;
    }
    uint8_t reg = Y35A_TFA_REG_REV;
    uint8_t wire[2] = {0xffu, 0xffu};
    qup::Msg messages[2] = {
        {Y35A_TFA_ADDR7, false, 1u, &reg},
        {Y35A_TFA_ADDR7, true, 2u, wire}};
    if (!core.xfer(messages, 2u)) {
        switch (core.lastError()) {
        case qup::E_NACK: result->code = Y35A_TFA_NACK; break;
        case qup::E_TIMEOUT_STATE:
        case qup::E_TIMEOUT_IN:
        case qup::E_TIMEOUT_BUS: result->code = Y35A_TFA_TIMEOUT; break;
        default: result->code = Y35A_TFA_IO; break;
        }
        return result->code;
    }
    *result = y35a_tfa_pri_revision(2, wire);
    return result->code;
}

#endif
