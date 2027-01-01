// SPDX-License-Identifier: BSD-2-Clause-Patent
// Host contract test for the PD1502 read-only core. Runs the production core;
// no IOKit replacements and no hardware emulation. C++11/14/17.
#include "Pd1502RtcVibSensorsRoCore.h"
#include <cstdio>
#include <cstring>
#include <limits>

static unsigned checks;
static unsigned failures;
#define CHECK(expr) do { ++checks; if (!(expr)) { \
  ++failures; std::fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #expr); \
} } while (0)

using namespace pd1502_ro;

int main() {
  // Gate is closed by default: no present flag, wrong value, absent flag.
  CHECK(!gateOpen(0, 1));
  CHECK(!gateOpen(1, 0));
  CHECK(gateOpen(1, 1));
  for (uint32_t v = 2; v != 4096; ++v) CHECK(!gateOpen(1, v));
  CHECK(!gateOpen(1, std::numeric_limits<uint32_t>::max()));

  Summary s;
  std::memset(&s, 0xa5, sizeof(s));
  // A closed gate must never read anything, even for a bogus operation.
  CHECK(evaluate(0, 1, kOpRead, &s) == kGateClosed);
  CHECK(s.gate_open == 0 && s.hardware_verified == 0 && s.hardware_ready == 0);
  CHECK(s.rtc_writes == 0 && s.mmio_reads == 0 && s.mmio_writes == 0 && s.sensor_reads == 0);
  CHECK(evaluate(1, 0, kOpRead, &s) == kGateClosed);
  CHECK(evaluate(1, 1, kOpRead, nullptr) == kBadArgument);

  // Open gate: a plain read still touches no hardware and stays unverified.
  CHECK(evaluate(1, 1, kOpRead, &s) == kSuccess);
  CHECK(s.gate_open == 1 && s.hardware_verified == 0 && s.hardware_ready == 0);
  CHECK(s.rtc_writes == 0 && s.vib_writes == 0 && s.sensor_reads == 0);
  CHECK(s.mmio_reads == 0 && s.mmio_writes == 0 && s.selected == kOpRead);

  // RTC write, set-time, set-alarm and vibrator enable are refused.
  for (uint32_t op = kOpWrite; op <= kOpI2cTransfer; ++op) {
    Summary w;
    std::memset(&w, 0xa5, sizeof(w));
    CHECK(evaluate(1, 1, op, &w) == kWriteForbidden);
    CHECK(w.rtc_write_attempts == 1 && w.rtc_writes == 0 && w.vib_writes == 0);
    CHECK(w.hardware_verified == 0 && w.mmio_writes == 0);
    // Same refusal behind a closed gate reports kGateClosed first.
    CHECK(evaluate(0, 1, op, &w) == kGateClosed);
    CHECK(w.rtc_write_attempts == 0);
  }
  CHECK(requestOp(1, 1, kOpRead) == kSuccess);
  CHECK(requestOp(1, 1, kOpWrite) == kWriteForbidden);
  CHECK(requestOp(1, 1, kOpEnableVibrator) == kWriteForbidden);
  CHECK(requestOp(1, 1, kOpSetRtcTime) == kWriteForbidden);
  CHECK(requestOp(1, 1, kOpSetRtcAlarm) == kWriteForbidden);
  CHECK(requestOp(0, 1, kOpRead) == kGateClosed);

  // RTC read returns DTB10 declarations only, with the counter offset unknown.
  RtcSummary r;
  std::memset(&r, 0xa5, sizeof(r));
  CHECK(readRtc(0, 1, kOpRead, &r) == kGateClosed);
  CHECK(r.base_rw == 0 && r.sid_rw == 0 && r.counter_verified == 0);
  CHECK(readRtc(1, 1, kOpWrite, &r) == kWriteForbidden);
  CHECK(readRtc(1, 1, kOpRead, &r) == kSuccess);
  CHECK(r.sid_rw == 0u && r.base_rw == 0x6000u && r.span_rw == 0x100u);
  CHECK(r.sid_alarm == 0u && r.base_alarm == 0x6100u && r.span_alarm == 0x100u);
  CHECK(r.counter_offset == D10_UNKNOWN);
  CHECK(r.write_declared == 0u && r.counter_verified == 0u);
  CHECK(r.alarm_powerup_raw == 1u);
  CHECK(readRtc(1, 1, kOpRead, nullptr) == kBadArgument);

  // Vibrator read is metadata only; no enable, no write.
  VibSummary v;
  std::memset(&v, 0xa5, sizeof(v));
  CHECK(readVib(1, 1, kOpEnableVibrator, &v) == kWriteForbidden);
  CHECK(readVib(0, 1, kOpRead, &v) == kGateClosed);
  CHECK(readVib(1, 1, kOpRead, &v) == kSuccess);
  CHECK(v.sid == 1u && v.base == 0xc000u && v.span == 0x100u);
  CHECK(v.timeout_ms == 15000u && v.level_mv == 3100u && v.verified == 0u);
  CHECK(readVib(1, 1, kOpRead, nullptr) == kBadArgument);

  // Sensors: three I2C7 addresses and the two declared IRQ GPIOs.
  SensorsSummary ss;
  std::memset(&ss, 0xa5, sizeof(ss));
  CHECK(readSensors(0, 1, kOpRead, &ss) == kGateClosed);
  CHECK(readSensors(1, 1, kOpI2cTransfer, &ss) == kWriteForbidden);
  CHECK(readSensors(1, 1, kOpRead, &ss) == kSuccess);
  CHECK(ss.count == 3u);
  CHECK(ss.address7[0] == 0x39u && ss.address7[1] == 0x18u && ss.address7[2] == 0x0cu);
  CHECK(ss.irq_pin[0] == 113u && ss.irq_pin[1] == 21u && ss.irq_pin[2] == D10_UNKNOWN);
  CHECK(ss.sample_format == D10_UNKNOWN && ss.verified == 0u);
  CHECK(readSensors(1, 1, kOpRead, nullptr) == kBadArgument);

  // Virtual keys: five zones in vendor order, both 251 zones kept, Back dropped.
  VkeysSummary vk;
  std::memset(&vk, 0xa5, sizeof(vk));
  CHECK(readVkeys(0, 1, kOpRead, &vk) == kGateClosed);
  CHECK(readVkeys(1, 1, kOpRead, &vk) == kSuccess);
  CHECK(vk.count == 5u);
  CHECK(vk.linux_code[0] == 139u && vk.linux_code[1] == 251u);
  CHECK(vk.linux_code[2] == 172u && vk.linux_code[3] == 251u && vk.linux_code[4] == 158u);
  CHECK(vk.back_dropped == 1u && vk.verified == 0u);
  CHECK(readVkeys(1, 1, kOpRead, nullptr) == kBadArgument);

  // Strict address window checks.
  CHECK(checkRegionOffset(kRegionRtcRw, 0x6000u, 4u) == kSuccess);
  CHECK(checkRegionOffset(kRegionRtcRw, 0x60ffu, 1u) == kSuccess);
  CHECK(checkRegionOffset(kRegionRtcRw, 0x60ffu, 2u) == kAddressOutOfRange);
  CHECK(checkRegionOffset(kRegionRtcRw, 0x5fffu, 1u) == kAddressOutOfRange);
  CHECK(checkRegionOffset(kRegionRtcRw, 0x6100u, 1u) == kAddressOutOfRange);
  CHECK(checkRegionOffset(kRegionRtcRw, 0xffffffffu, 1u) == kAddressOutOfRange);
  CHECK(checkRegionOffset(kRegionRtcRw, 0x6000u, 0u) == kSpanOutOfRange);
  CHECK(checkRegionOffset(kRegionRtcRw, 0x6000u, 0x101u) == kSpanOutOfRange);
  CHECK(checkRegionOffset(kRegionRtcAlarm, 0x6100u, 4u) == kSuccess);
  CHECK(checkRegionOffset(kRegionRtcAlarm, 0x6100u, 0x100u) == kSuccess);
  CHECK(checkRegionOffset(kRegionRtcAlarm, 0x6200u, 1u) == kAddressOutOfRange);
  CHECK(checkRegionOffset(kRegionVibrator, 0xc000u, 4u) == kSuccess);
  CHECK(checkRegionOffset(kRegionVibrator, 0xc0ffu, 2u) == kAddressOutOfRange);
  CHECK(checkRegionOffset(kRegionCount, 0x6000u, 1u) == kUnknownRegion);
  CHECK(checkRegionOffset(kRegionRtcRw, 0u, 4u) == kAddressOutOfRange);
  CHECK(checkReadAddress(0x6000u, 4u) == kSuccess);
  CHECK(checkReadAddress(0xc000u, 4u) == kSuccess);
  CHECK(checkReadAddress(0x6000u, 0u) == kAddressOutOfRange);
  CHECK(checkReadAddress(0x6200u, 1u) == kAddressOutOfRange);
  CHECK(checkReadAddress(0x0000u, 4u) == kAddressOutOfRange);
  CHECK(checkReadAddress(0x01000000u, 4u) == kAddressOutOfRange);
  CHECK(checkReadAddress(0x78b6000u, 1u) == kAddressOutOfRange);
  CHECK(checkReadAddress(0x078b6000u, 1u) == kAddressOutOfRange);
  CHECK(checkReadAddress(0x0800u, 1u) == kAddressOutOfRange);
  CHECK(checkReadAddress(0xa100u, 1u) == kAddressOutOfRange);
  CHECK(checkReadAddress(0xbc00u, 1u) == kAddressOutOfRange);
  CHECK(checkReadAddress(0xffffffffu, 1u) == kAddressOutOfRange);

  // PMIC metadata lookups and the no-grant rule.
  CHECK(d10_pmic_matches(D10_PMIC_RTC_RW, 0u, 0x6000u));
  CHECK(!d10_pmic_matches(D10_PMIC_RTC_RW, 1u, 0x6000u));
  CHECK(d10_pmic_matches(D10_PMIC_VIBRATOR, 1u, 0xc000u));
  CHECK(!d10_pmic_matches(D10_PMIC_VIBRATOR, 0u, 0xc000u));
  CHECK(!d10_pmic_matches(D10_PMIC_COUNT, 0u, 0x6000u));
  CHECK(d10_pmic_at(D10_PMIC_COUNT) == nullptr);
  CHECK(d10_sensor_at(D10_SENSOR_COUNT) == nullptr);
  CHECK(d10_vkey_at(D10_VKEY_COUNT) == nullptr);
  CHECK(d10_rtc_write_declared() == 0);
  CHECK(d10_rtc_write_allowed_by_dts() == 0);
  CHECK(d10_hardware_access_allowed(kOpRead) == 0);
  CHECK(d10_hardware_access_allowed(kOpWrite) == 0);
  CHECK(d10_hardware_access_allowed(kOpSetRtcTime) == 0);

  // Spec invariants: every declared item carries verified=0 and dtb_confirmed=1.
  for (size_t i = 0; i < D10_PMIC_COUNT; ++i) {
    CHECK(d10_pmic_blocks[i].evidence.dtb_confirmed == 1u);
    CHECK(d10_pmic_blocks[i].evidence.verified == 0u);
  }
  for (size_t i = 0; i < D10_SENSOR_COUNT; ++i) {
    CHECK(d10_sensors[i].evidence.dtb_confirmed == 1u);
    CHECK(d10_sensors[i].evidence.verified == 0u);
    CHECK(d10_sensors[i].bus_base == 0x078b6000u);
  }
  for (size_t i = 0; i < D10_VKEY_COUNT; ++i) {
    CHECK(d10_virtual_keys[i].evidence.dtb_confirmed == 1u);
    CHECK(d10_virtual_keys[i].evidence.verified == 0u);
  }
  CHECK(d10_i2c_sensor_bus_base == 0x078b6000u && d10_i2c_sensor_bus_span == 0x600u);
  CHECK(d10_i2c_sensor_bus_irq_spi == 96u && d10_touch_bus_irq_spi == 99u);
  CHECK(d10_rtc_counter_offset == D10_UNKNOWN);
  CHECK(d10_rtc_register_layout == D10_UNKNOWN);
  CHECK(d10_sensor_sample_format == D10_UNKNOWN);
  CHECK(d10_gen_vkey_codes[0] == 158u && d10_gen_vkey_codes[3] == 217u);

  std::printf("checks=%u failures=%u\n", checks, failures);
  return failures == 0 ? 0 : 1;
}
