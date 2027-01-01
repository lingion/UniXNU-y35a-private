/* SPDX-License-Identifier: BSD-2-Clause
 * Evidence: git show 42d4b725:drivers/Pd1502RtcVibSensorsRo/
 * pd1502_rtc_vib_sensors_ro_spec.h and the copied vendor DTB10 DTS.
 * No register offsets, APIDs or owner values are inferred from resource ranges.
 */
#include "pd1502_stage2_ro_probe.h"

/* Order is an invariant: RTC rw, RTC alarm, vibrator, ALS/prox, accel, magnet. */
static const s2_target s2_targets[S2_TARGET_COUNT] = {
    {S2_RTC_RW, S2_BUS_SPMI, 0u, 0x6000u, 0x100u,
     S2_UNKNOWN, S2_UNKNOWN, S2_UNKNOWN, S2_UNKNOWN, S2_UNKNOWN, 7166u, 1u, 0u},
    {S2_RTC_ALARM, S2_BUS_SPMI, 0u, 0x6100u, 0x100u,
     S2_UNKNOWN, S2_UNKNOWN, S2_UNKNOWN, S2_UNKNOWN, S2_UNKNOWN, 7170u, 1u, 0u},
    {S2_VIBRATOR, S2_BUS_SPMI, 1u, 0xc000u, 0x100u,
     S2_UNKNOWN, S2_UNKNOWN, S2_UNKNOWN, S2_UNKNOWN, S2_UNKNOWN, 7735u, 1u, 0u},
    {S2_ALS_PROX, S2_BUS_I2C, 0x39u, S2_UNKNOWN, S2_UNKNOWN,
     0x078b6000u, 0x600u, S2_UNKNOWN, S2_UNKNOWN, 113u, 6793u, 1u, 0u},
    {S2_ACCEL, S2_BUS_I2C, 0x18u, S2_UNKNOWN, S2_UNKNOWN,
     0x078b6000u, 0x600u, S2_UNKNOWN, S2_UNKNOWN, 21u, 6805u, 1u, 0u},
    {S2_MAGNETOMETER, S2_BUS_I2C, 0x0cu, S2_UNKNOWN, S2_UNKNOWN,
     0x078b6000u, 0x600u, S2_UNKNOWN, S2_UNKNOWN, S2_UNKNOWN, 6824u, 1u, 0u}
};

const s2_target *s2_target_at(size_t index) {
    return index < S2_TARGET_COUNT ? &s2_targets[index] : NULL;
}

int s2_gate_open(const char *literal, size_t length) {
    static const char expected[] = S2_GATE_LITERAL;
    size_t i;
    if (literal == NULL || length != sizeof(expected) - 1u) return 0;
    for (i = 0u; i < length; ++i) {
        if (literal[i] != expected[i]) return 0;
    }
    return 1;
}

int s2_span_contains(uint32_t span, uint32_t offset, uint32_t width) {
    return width != 0u && width <= span && offset <= span - width;
}

size_t s2_production_rule_count(uint32_t target) {
    (void)target;
    return 0u;
}

uint32_t s2_hardware_verified(void) {
    return 0u;
}

int s2_dry_run(const char *gate, size_t gate_length, const s2_request *request) {
    const s2_target *target;
    if (request == NULL) return S2_BAD_ARGUMENT;
    /* Invariant: write/enable/config/transfer denial is independent of gate. */
    if (request->operation != S2_READ) return S2_WRITE_FORBIDDEN;
    if (!s2_gate_open(gate, gate_length)) return S2_GATE_CLOSED;
    target = s2_target_at(request->target);
    if (target == NULL) return S2_UNKNOWN_TARGET;
    if (request->sid_or_address7 != target->sid_or_address7) return S2_IDENTITY_MISMATCH;
    if (request->width != 1u && request->width != 2u && request->width != 4u)
        return S2_RANGE;
    if (target->resource_span == S2_UNKNOWN) return S2_UNCONFIRMED;
    if (!s2_span_contains(target->resource_span, request->offset, request->width))
        return S2_RANGE;
    /* Empty production whitelist. A resource page never grants register reads. */
    return S2_NOT_WHITELISTED;
}

int s2_match_copied_rules(const s2_offset_rule *rules, size_t count,
                          uint32_t span, uint32_t operation,
                          uint32_t offset, uint32_t width) {
    size_t i;
    int matched = 0;
    if (operation != S2_READ) return S2_WRITE_FORBIDDEN;
    if (count > S2_MAX_RULES || (count != 0u && rules == NULL)) return S2_BAD_ARGUMENT;
    if (width != 1u && width != 2u && width != 4u) return S2_RANGE;
    if (!s2_span_contains(span, offset, width)) return S2_RANGE;
    for (i = 0u; i < count; ++i) {
        const s2_offset_rule *rule = &rules[i];
        if (rule->read_only_confirmed != 1u || rule->side_effect_free_confirmed != 1u)
            return S2_UNCONFIRMED;
        if (rule->width != 1u && rule->width != 2u && rule->width != 4u) return S2_RANGE;
        if (!s2_span_contains(span, rule->offset, rule->width)) return S2_RANGE;
        if (i != 0u && (rule->offset <= rules[i - 1u].offset ||
            rule->offset - rules[i - 1u].offset < rules[i - 1u].width))
            return S2_BAD_ARGUMENT;
        if (offset == rule->offset && width == rule->width) matched = 1;
    }
    return matched != 0 ? S2_OK : S2_NOT_WHITELISTED;
}

int s2_replay_copied_u32(const uint8_t *snapshot, size_t snapshot_length,
                         const s2_offset_rule *rules, size_t count,
                         uint32_t operation, uint32_t offset, uint32_t width,
                         uint32_t *out) {
    uint32_t value = 0u, i;
    int status;
    if (operation != S2_READ) return S2_WRITE_FORBIDDEN;
    if (snapshot == NULL || out == NULL || snapshot_length > UINT32_MAX)
        return S2_BAD_ARGUMENT;
    status = s2_match_copied_rules(rules, count, (uint32_t)snapshot_length,
                                   operation, offset, width);
    if (status != S2_OK) return status;
    for (i = 0u; i < width; ++i) value |= (uint32_t)snapshot[offset + i] << (i * 8u);
    *out = value;
    return S2_OK;
}
