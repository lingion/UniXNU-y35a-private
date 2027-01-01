/* SPDX-License-Identifier: BSD-2-Clause
 * PD1502 (XINGCHI-P) DTB10 read-only specification for RTC, vibrator, sensors
 * and Synaptics virtual keys. C11 and C++17 compatible; header-only.
 *
 * Source of truth: XINGCHI-P DTB10 stock declarations as audited in
 *   ../v141-xc-keys-sensors-dtb10-audit/XINGCHI-P-keys-sensors-dtb10-report.md
 *   (DTS SHA-256 4b2a7fda53ab9b4a69aa3bf9c1247feb7f767b577612914b353f076b391a8714).
 * Line numbers in evidence records are vendor DTS lines, never host lines.
 *
 * Contract:
 *   - Every hardware value here is UNVERIFIED on a live device: verified = 0.
 *   - No MMIO, I2C, SPMI or RTC access exists in this header or its companion
 *     implementation. There is no register write API of any kind, so an RTC
 *     write cannot even be expressed; a write request is rejected at runtime.
 *   - PMIC base/span and I2C addresses are bus addresses, never CPU physical
 *     addresses and never read grants.
 *   - A declaration is not a capability. Hardware access stays HOLD.
 *   - Counter offsets, register layouts, sample formats, units of raw vendor
 *     fields, IRQ trigger types and live power states are deliberately UNKNOWN.
 */
#ifndef PD1502_RTC_VIB_SENSORS_RO_SPEC_H
#define PD1502_RTC_VIB_SENSORS_RO_SPEC_H
#include <stddef.h>
#include <stdint.h>

#define D10_UNKNOWN UINT32_MAX
enum { D10_DTB_CONFIRMED = 1, D10_HARDWARE_VERIFIED = 0 };
enum { D10_STATUS_ABSENT = 0, D10_STATUS_OKAY = 1, D10_STATUS_DISABLED = 2 };

/* SID follows the nearest spmi-slave-container reg, never the node name. */
enum { D10_SID_PMIC0 = 0, D10_SID_PMIC1 = 1 };

/* Read-only PMIC blocks relevant to this task. Base is a PMIC bus offset. */
enum { D10_PMIC_RTC_RW = 0, D10_PMIC_RTC_ALARM = 1, D10_PMIC_VIBRATOR = 2,
       D10_PMIC_COUNT = 3 };

/* Sensor order is the vendor DTS order under /soc/i2c@78b6000. */
enum { D10_SENSOR_ALS_PROX = 0, D10_SENSOR_ACCEL = 1, D10_SENSOR_MAGNETOMETER = 2,
       D10_SENSOR_COUNT = 3 };

/* Synaptics virtual key zone order is the vendor ts-virt-key order. */
enum { D10_VKEY_MENU_LEFT = 0, D10_VKEY_UNKNOWN_LOW = 1, D10_VKEY_HOME = 2,
       D10_VKEY_UNKNOWN_HIGH = 3, D10_VKEY_BACK = 4, D10_VKEY_COUNT = 5 };

/* Sensor bus and I2C7 device addresses declared by DTB10. */
static const uint32_t d10_i2c_sensor_bus_base = 0x078b6000u;
static const uint32_t d10_i2c_sensor_bus_span = 0x600u;
static const uint32_t d10_i2c_sensor_bus_irq_spi = 96u;
static const uint32_t d10_i2c_sensor_bus_clock_raw = 0x5cc60u;
static const uint32_t d10_touch_bus_base = 0x078b9000u;
static const uint32_t d10_touch_bus_span = 0x600u;
static const uint32_t d10_touch_bus_irq_spi = 99u;
static const uint32_t d10_touch_address7 = 0x20u;
static const uint32_t d10_touch_reset_gpio = 12u;
static const uint32_t d10_touch_irq_gpio = 13u;

typedef struct {
    uint32_t dtb_confirmed, verified, line;
} d10_evidence;

typedef struct {
    uint32_t sid, base, span, status;
    d10_evidence evidence;
} d10_pmic_block;

/* DTS:7166 rtc_rw@6000, DTS:7170 rtc_alarm@6100, DTS:7735 vibrator@c000. */
static const d10_pmic_block d10_pmic_blocks[D10_PMIC_COUNT] = {
    {D10_SID_PMIC0, 0x6000u, 0x100u, D10_STATUS_ABSENT, {1u, 0u, 7166u}},
    {D10_SID_PMIC0, 0x6100u, 0x100u, D10_STATUS_ABSENT, {1u, 0u, 7170u}},
    {D10_SID_PMIC1, 0xc000u, 0x100u, D10_STATUS_OKAY, {1u, 0u, 7735u}}
};

/* RTC declarations (DTS:7158). rtc-write=0 and alarm-pwrup=1 are vendor
 * configuration only; they never authorize setting the clock or an alarm. */
static const uint32_t d10_rtc_write_declaration = 0u;
static const uint32_t d10_rtc_alarm_powerup_declaration = 1u;
static const uint32_t d10_rtc_alarm_irq_sid = 0u;
static const uint32_t d10_rtc_alarm_irq_page = 0x61u;
static const uint32_t d10_rtc_alarm_irq_bit = 1u;

/* Vibrator declarations (DTS:7735). Values are vendor raw fields; the unit
 * of level 3100 is millivolts as declared, timeout 15000 is milliseconds. */
static const uint32_t d10_vibrator_timeout_ms = 15000u;
static const uint32_t d10_vibrator_level_mv = 3100u;

typedef struct {
    uint32_t kind, bus_base, address7, irq_controller, irq_pin, irq_flags;
    uint32_t vdd, vddio;
    d10_evidence evidence;
} d10_sensor;

/* TMD2771@39 GPIO113, lis3dh_acc@18 GPIO21, akm8963@0c has no IRQ node. */
static const d10_sensor d10_sensors[D10_SENSOR_COUNT] = {
    {D10_SENSOR_ALS_PROX, 0x078b6000u, 0x39u, 0x48u, 113u, 0u,
     0x60u, 0x49u, {1u, 0u, 6793u}},
    {D10_SENSOR_ACCEL, 0x078b6000u, 0x18u, 0x48u, 21u, 0u,
     0x60u, 0x49u, {1u, 0u, 6805u}},
    {D10_SENSOR_MAGNETOMETER, 0x078b6000u, 0x0cu, D10_UNKNOWN, D10_UNKNOWN,
     D10_UNKNOWN, 0x60u, 0x49u, {1u, 0u, 6824u}}
};
static const uint32_t d10_accel_axis_map[3] = {0u, 1u, 2u};
static const uint32_t d10_accel_axis_negate[3] = {0u, 1u, 1u};
static const uint32_t d10_accel_intervals_raw[2] = {10u, 200u};
static const uint32_t d10_accel_g_range_raw = 2u;

typedef struct {
    uint32_t event_type, linux_code, center_x, center_y, width, height;
    d10_evidence evidence;
} d10_virtual_key;

/* Exact five-zone ts-virt-key order (DTS:6879). Both code 251 zones are kept
 * uninterpreted; 139 is the left Menu declaration, Recents is an OS mapping. */
static const d10_virtual_key d10_virtual_keys[D10_VKEY_COUNT] = {
    {1u, 139u, 117u, 1345u, 130u, 100u, {1u, 0u, 6879u}},
    {1u, 251u, 228u, 1345u, 90u, 100u, {1u, 0u, 6879u}},
    {1u, 172u, 360u, 1345u, 140u, 100u, {1u, 0u, 6879u}},
    {1u, 251u, 491u, 1345u, 90u, 100u, {1u, 0u, 6879u}},
    {1u, 158u, 603u, 1345u, 130u, 100u, {1u, 0u, 6879u}}
};
/* Separate gen-vkeys metadata (DTS:8356); it does not replace the above. */
static const uint32_t d10_gen_vkey_codes[4] = {158u, 139u, 172u, 217u};
static const uint32_t d10_gen_vkey_maxima[4] = {1079u, 1919u, 1079u, 2084u};

/* Back handling: the existing bridge drops it. This is a software statement,
 * not a hardware declaration, and it is recorded with verified=0. */
static const uint32_t d10_back_bridge_drops_event = 1u;
static const uint32_t d10_back_bridge_capture_default = 0u;

/* No positive declaration or layout exists in the checked DTS. */
static const uint32_t d10_rtc_counter_offset = D10_UNKNOWN;
static const uint32_t d10_rtc_register_layout = D10_UNKNOWN;
static const uint32_t d10_sensor_sample_format = D10_UNKNOWN;

static inline const d10_pmic_block *d10_pmic_at(size_t index) {
    return index < D10_PMIC_COUNT ? &d10_pmic_blocks[index] : NULL;
}
static inline const d10_sensor *d10_sensor_at(size_t index) {
    return index < D10_SENSOR_COUNT ? &d10_sensors[index] : NULL;
}
static inline const d10_virtual_key *d10_vkey_at(size_t index) {
    return index < D10_VKEY_COUNT ? &d10_virtual_keys[index] : NULL;
}
static inline const d10_pmic_block *d10_rtc_rw_block(void) {
    return &d10_pmic_blocks[D10_PMIC_RTC_RW];
}
static inline const d10_pmic_block *d10_rtc_alarm_block(void) {
    return &d10_pmic_blocks[D10_PMIC_RTC_ALARM];
}
static inline const d10_pmic_block *d10_vibrator_block(void) {
    return &d10_pmic_blocks[D10_PMIC_VIBRATOR];
}
/* Metadata equality is never an access grant. */
static inline int d10_pmic_matches(size_t index, uint32_t sid, uint32_t base) {
    const d10_pmic_block *block = d10_pmic_at(index);
    return block != NULL && block->sid == sid && block->base == base;
}
/* The vendor declaration is rtc-write=0. A declaration never authorizes a
 * clock or alarm write; both helpers below stay false even if the raw field
 * were mutated, because no write capability exists anywhere in this spec. */
static inline int d10_rtc_write_declared(void) {
    return d10_rtc_write_declaration != 0u;
}
static inline int d10_rtc_write_allowed_by_dts(void) {
    return 0;
}
static inline int d10_hardware_access_allowed(uint32_t operation) {
    (void)operation;
    return 0;
}
#endif
