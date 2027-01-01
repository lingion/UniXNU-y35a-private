// SPDX-License-Identifier: BSD-2-Clause-Patent
// PD1502 (XINGCHI-P) read-only core for RTC, vibrator, sensors and Synaptics
// virtual keys. Mirrors drivers/QcomWcnssWifi/QcomWcnssRoCore.h: one default-off
// gate, one Summary, and evaluators that read nothing and write nothing.
//
// There is no hardware callback, no volatile access, no MMIO address converted
// to a pointer, no SPMI command, no I2C transfer and no RTC write path. A write
// request cannot be expressed; the runtime evaluator rejects it explicitly.
#ifndef PD1502_RTC_VIB_SENSORS_RO_CORE_H
#define PD1502_RTC_VIB_SENSORS_RO_CORE_H

#include "pd1502_rtc_vib_sensors_ro_spec.h"
#include <stddef.h>
#include <stdint.h>

namespace pd1502_ro {

enum {
  kSuccess = 0,
  kGateClosed = -2901,
  kBadArgument = -2902,
  kWriteForbidden = -2903,
  kAddressOutOfRange = -2904,
  kSpanOutOfRange = -2905,
  kUnknownRegion = -2906,
  kUnknownSensor = -2907,
  kUnknownVkey = -2908
};

// Selectors of the fixed-size, privacy-preserving user client.
enum { kSelectorStatus = 0, kSelectorRtc = 1, kSelectorVib = 2,
       kSelectorSensors = 3, kSelectorVkeys = 4 };

// Scalar counts, one per Summary field group.
enum { kStatusScalars = 12, kRtcScalars = 10, kVibScalars = 6,
       kSensorsScalars = 8, kVkeysScalars = 8 };

// Requested operations. Only kOpRead is ever admissible; kOpWrite and every
// kOpEnable* exist so that the refusal itself is testable.
enum {
  kOpRead = 0,
  kOpWrite = 1,
  kOpEnableVibrator = 2,
  kOpSetRtcTime = 3,
  kOpSetRtcAlarm = 4,
  kOpI2cTransfer = 5
};

// Read-only regions declared by DTB10. Base is a bus offset, never a CPU
// physical address. A region is a metadata window, not a read grant.
enum { kRegionRtcRw = 0, kRegionRtcAlarm = 1, kRegionVibrator = 2,
       kRegionCount = 3 };

struct Region {
  uint32_t sid;
  uint32_t base;
  uint32_t span;
};

static const Region kRegions[kRegionCount] = {
  {D10_SID_PMIC0, 0x6000u, 0x100u},
  {D10_SID_PMIC0, 0x6100u, 0x100u},
  {D10_SID_PMIC1, 0xc000u, 0x100u}
};

struct Summary {
  uint32_t version;
  uint32_t hardware_verified;   // always 0: no live read happened
  uint32_t hardware_ready;      // always 0: hardware access stays HOLD
  uint32_t gate_open;           // 1 only when the caller opened the gate
  uint32_t rtc_write_attempts;  // rejected write requests
  uint32_t rtc_writes;          // always 0
  uint32_t vib_writes;          // always 0
  uint32_t sensor_reads;        // always 0
  uint32_t mmio_reads;          // always 0
  uint32_t mmio_writes;         // always 0
  uint32_t out_of_range_rejects;
  uint32_t selected;
};

struct RtcSummary {
  uint32_t sid_rw, base_rw, span_rw;
  uint32_t sid_alarm, base_alarm, span_alarm;
  uint32_t counter_offset;       // D10_UNKNOWN
  uint32_t write_declared;       // vendor rtc-write declaration, 0
  uint32_t counter_verified;     // always 0
  uint32_t alarm_powerup_raw;
};

struct VibSummary {
  uint32_t sid, base, span;
  uint32_t timeout_ms;
  uint32_t level_mv;
  uint32_t verified;             // always 0
};

struct SensorsSummary {
  uint32_t count;
  uint32_t address7[D10_SENSOR_COUNT];
  uint32_t irq_pin[D10_SENSOR_COUNT];
  uint32_t sample_format;        // D10_UNKNOWN
  uint32_t verified;             // always 0
};

struct VkeysSummary {
  uint32_t count;
  uint32_t linux_code[D10_VKEY_COUNT];
  uint32_t back_dropped;
  uint32_t verified;             // always 0
};

// Gate: default closed. Open only for an exact (present, value) = (1, 1).
inline bool gateOpen(int present, uint32_t value) {
  return present != 0 && value == 1u;
}

// An operation is admissible only when the gate is open and the operation is
// a plain read of a known region. Writes and enables are always refused.
inline int requestOp(int present, uint32_t value, uint32_t operation) {
  if (!gateOpen(present, value)) return kGateClosed;
  if (operation == kOpRead) return kSuccess;
  return kWriteForbidden;
}

inline int checkRegionOffset(size_t region, uint32_t address, uint32_t width) {
  if (region >= kRegionCount) return kUnknownRegion;
  const Region &r = kRegions[region];
  if (width == 0u || width > r.span) return kSpanOutOfRange;
  if (address < r.base) return kAddressOutOfRange;
  const uint64_t end = static_cast<uint64_t>(address) + width;
  const uint64_t limit = static_cast<uint64_t>(r.base) + r.span;
  if (end > limit) return kAddressOutOfRange;
  return kSuccess;
}

// Address check for an arbitrary 32-bit address against the allowed regions.
// Anything outside the declared windows, or any write, is rejected.
inline int checkReadAddress(uint32_t address, uint32_t width) {
  for (size_t i = 0; i < kRegionCount; ++i) {
    if (checkRegionOffset(i, address, width) == kSuccess) return kSuccess;
  }
  return kAddressOutOfRange;
}


// One entry point per target. Each zeroes its output, checks the gate first,
// and never touches hardware. Output is deterministic and contains no pointers.
inline int evaluate(int present, uint32_t value, uint32_t operation, Summary *out) {
  if (out == nullptr) return kBadArgument;
  *out = Summary{};
  out->version = 1;
  out->selected = operation;
  if (!gateOpen(present, value)) return kGateClosed;
  out->gate_open = 1;
  if (operation == kOpRead) return kSuccess;
  if (operation == kOpWrite || operation == kOpSetRtcTime ||
      operation == kOpSetRtcAlarm || operation == kOpEnableVibrator ||
      operation == kOpI2cTransfer) {
    ++out->rtc_write_attempts;
    return kWriteForbidden;
  }
  return kUnknownRegion;
}

inline int readRtc(int present, uint32_t value, uint32_t operation, RtcSummary *out) {
  if (out == nullptr) return kBadArgument;
  *out = RtcSummary{};
  if (!gateOpen(present, value)) return kGateClosed;
  if (operation != kOpRead) return kWriteForbidden;
  const d10_pmic_block *rw = d10_rtc_rw_block();
  const d10_pmic_block *al = d10_rtc_alarm_block();
  if (rw == nullptr || al == nullptr) return kUnknownRegion;
  out->sid_rw = rw->sid;
  out->base_rw = rw->base;
  out->span_rw = rw->span;
  out->sid_alarm = al->sid;
  out->base_alarm = al->base;
  out->span_alarm = al->span;
  out->counter_offset = d10_rtc_counter_offset;
  out->write_declared = d10_rtc_write_declaration;
  out->counter_verified = 0u;
  out->alarm_powerup_raw = d10_rtc_alarm_powerup_declaration;
  return kSuccess;
}

inline int readVib(int present, uint32_t value, uint32_t operation, VibSummary *out) {
  if (out == nullptr) return kBadArgument;
  *out = VibSummary{};
  if (!gateOpen(present, value)) return kGateClosed;
  if (operation != kOpRead) return kWriteForbidden;
  const d10_pmic_block *v = d10_vibrator_block();
  if (v == nullptr) return kUnknownRegion;
  out->sid = v->sid;
  out->base = v->base;
  out->span = v->span;
  out->timeout_ms = d10_vibrator_timeout_ms;
  out->level_mv = d10_vibrator_level_mv;
  out->verified = 0u;
  return kSuccess;
}

inline int readSensors(int present, uint32_t value, uint32_t operation,
                       SensorsSummary *out) {
  if (out == nullptr) return kBadArgument;
  *out = SensorsSummary{};
  if (!gateOpen(present, value)) return kGateClosed;
  if (operation != kOpRead) return kWriteForbidden;
  out->count = D10_SENSOR_COUNT;
  for (size_t i = 0; i < D10_SENSOR_COUNT; ++i) {
    const d10_sensor *s = d10_sensor_at(i);
    if (s == nullptr) return kUnknownSensor;
    out->address7[i] = s->address7;
    out->irq_pin[i] = s->irq_pin;
  }
  out->sample_format = d10_sensor_sample_format;
  out->verified = 0u;
  return kSuccess;
}

inline int readVkeys(int present, uint32_t value, uint32_t operation,
                     VkeysSummary *out) {
  if (out == nullptr) return kBadArgument;
  *out = VkeysSummary{};
  if (!gateOpen(present, value)) return kGateClosed;
  if (operation != kOpRead) return kWriteForbidden;
  out->count = D10_VKEY_COUNT;
  for (size_t i = 0; i < D10_VKEY_COUNT; ++i) {
    const d10_virtual_key *k = d10_vkey_at(i);
    if (k == nullptr) return kUnknownVkey;
    out->linux_code[i] = k->linux_code;
  }
  out->back_dropped = d10_back_bridge_drops_event;
  out->verified = 0u;
  return kSuccess;
}

} // namespace pd1502_ro
#endif
