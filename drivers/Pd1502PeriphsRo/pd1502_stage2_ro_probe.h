/* SPDX-License-Identifier: BSD-2-Clause
 * Offline policy and copied-RAM replay only. No hardware backend is present.
 * A successful offline rule match is never permission to access a device.
 */
#ifndef PD1502_STAGE2_RO_PROBE_H
#define PD1502_STAGE2_RO_PROBE_H
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define S2_UNKNOWN UINT32_MAX
#define S2_GATE_LITERAL "y35a_periphs_stage2_ro=1"
enum { S2_TARGET_COUNT = 6, S2_MAX_RULES = 16 };
enum { S2_RTC_RW = 0, S2_RTC_ALARM = 1, S2_VIBRATOR = 2,
       S2_ALS_PROX = 3, S2_ACCEL = 4, S2_MAGNETOMETER = 5 };
enum { S2_BUS_SPMI = 0, S2_BUS_I2C = 1 };
enum { S2_READ = 0, S2_WRITE = 1, S2_SET_TIME = 2, S2_SET_ALARM = 3,
       S2_VIBRATE = 4, S2_SENSOR_CONFIG = 5, S2_TRANSFER = 6 };
enum { S2_OK = 0, S2_BAD_ARGUMENT = -1, S2_WRITE_FORBIDDEN = -2,
       S2_GATE_CLOSED = -3, S2_UNKNOWN_TARGET = -4,
       S2_IDENTITY_MISMATCH = -5, S2_RANGE = -6,
       S2_NOT_WHITELISTED = -7, S2_UNCONFIRMED = -8 };

typedef struct {
    uint32_t id, bus, sid_or_address7;
    uint32_t resource_base, resource_span; /* PMIC bus offsets, not CPU addresses. */
    uint32_t controller_base, controller_span;
    uint32_t apid, owner_ee, irq_pin, dts_line;
    uint32_t dtb_confirmed, hardware_verified;
} s2_target;

typedef struct {
    uint32_t target, operation, sid_or_address7, offset, width;
} s2_request;

/* Only exact offset/width pairs qualify. Flags describe evidence, not wishes.
 * Production has no rules because side effects and register layouts are unknown.
 */
typedef struct {
    uint32_t offset, width, read_only_confirmed, side_effect_free_confirmed;
} s2_offset_rule;

const s2_target *s2_target_at(size_t index);
int s2_gate_open(const char *literal, size_t length);
int s2_span_contains(uint32_t span, uint32_t offset, uint32_t width);
size_t s2_production_rule_count(uint32_t target);
uint32_t s2_hardware_verified(void);

/* No caller-supplied rules, APIDs, callbacks, mappings or I/O are accepted.
 * In this release every production request is denied, including gate-open reads.
 */
int s2_dry_run(const char *gate, size_t gate_length, const s2_request *request);

/* Pure offline helpers for future review and synthetic unit tests.
 * Rules must be sorted, disjoint, fully in bounds, widths 1/2/4, both flags 1.
 * These helpers are not used to grant production access.
 */
int s2_match_copied_rules(const s2_offset_rule *rules, size_t count,
                          uint32_t span, uint32_t operation,
                          uint32_t offset, uint32_t width);

/* snapshot must be an already-copied ordinary RAM buffer of snapshot_length
 * bytes. Never pass an MMIO pointer. This helper never acquires the buffer.
 * Decodes little endian bytes only, without device/time/sample interpretation.
 * On denial the output and snapshot remain unchanged.
 */
int s2_replay_copied_u32(const uint8_t *snapshot, size_t snapshot_length,
                         const s2_offset_rule *rules, size_t count,
                         uint32_t operation, uint32_t offset, uint32_t width,
                         uint32_t *out);

#ifdef __cplusplus
}
#endif
#endif
