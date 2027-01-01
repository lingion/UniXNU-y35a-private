/* SPDX-License-Identifier: BSD-2-Clause
 * PD1502 peripheral read-only integration wrapper (RTC, vibrator, sensors).
 * Default closed. No hardware backend, callback, MMIO, I2C, SPMI, vibration or
 * sensor-configuration path exists. Production reads are denied because the
 * whitelist is empty. Unconfirmed APID and register facts fail closed.
 * Evidence source: git show deb2a973:drivers/Pd1502RtcVibSensorsRo/.
 */
#ifndef PD1502_PERIPHS_RO_INTEGRATION_H
#define PD1502_PERIPHS_RO_INTEGRATION_H
#include <stddef.h>
#include <stdint.h>
#include "pd1502_stage2_ro_probe.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint32_t gate_open;
    uint32_t apid_confirmed;
} p1_context;

void p1_context_init(p1_context *ctx);
int p1_context_open_gate(p1_context *ctx, const char *literal, size_t length);
uint32_t p1_hardware_verified(void);
size_t p1_production_rule_count(void);
int p1_dry_run(const p1_context *ctx, const s2_request *request);
int p1_replay_copied(const p1_context *ctx, const uint8_t *snapshot,
                     size_t snapshot_length, const s2_offset_rule *rules,
                     size_t count, uint32_t operation, uint32_t offset,
                     uint32_t width, uint32_t *out);

#ifdef __cplusplus
}
#endif
#endif
