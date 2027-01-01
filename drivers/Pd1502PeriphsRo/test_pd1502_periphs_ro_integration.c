/* SPDX-License-Identifier: BSD-2-Clause */
#include <stdio.h>
#include "pd1502_periphs_ro_integration.h"

static int checks = 0;
static int failures = 0;

#define CHECK(cond) do { \
    ++checks; \
    if (!(cond)) { \
        ++failures; \
        fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #cond); \
    } \
} while (0)

static const uint32_t target_sid[6] = {0u, 0u, 1u, 0x39u, 0x18u, 0x0cu};
static const uint32_t denied_operations[6] = {
    S2_WRITE, S2_SET_TIME, S2_SET_ALARM, S2_VIBRATE, S2_SENSOR_CONFIG, S2_TRANSFER
};

static s2_request make_request(uint32_t target, uint32_t operation,
                               uint32_t sid, uint32_t offset, uint32_t width) {
    s2_request request;
    request.target = target;
    request.operation = operation;
    request.sid_or_address7 = sid;
    request.offset = offset;
    request.width = width;
    return request;
}

static void check_default_closed(void) {
    p1_context ctx;
    s2_request request;
    uint32_t target_index;
    p1_context_init(&ctx);
    CHECK(ctx.gate_open == 0u);
    CHECK(ctx.apid_confirmed == 0u);
    for (target_index = 0u; target_index < 6u; ++target_index) {
        request = make_request(target_index, S2_READ, target_sid[target_index], 0u, 1u);
        CHECK(p1_dry_run(&ctx, &request) == S2_GATE_CLOSED);
    }
    request = make_request(0u, S2_READ, 0u, 0u, 1u);
    CHECK(p1_dry_run(NULL, &request) == S2_BAD_ARGUMENT);
    CHECK(p1_dry_run(&ctx, NULL) == S2_BAD_ARGUMENT);
    CHECK(p1_context_open_gate(NULL, S2_GATE_LITERAL, sizeof(S2_GATE_LITERAL) - 1u) == S2_BAD_ARGUMENT);
}

static void check_gate_literals(void) {
    p1_context ctx;
    static const char zero_value[] = "y35a_periphs_stage2_ro=0";
    static const char legacy_name[] = "y35a_rtc_vib_ro=1";
    static const char padded[] = "y35a_periphs_stage2_ro=1 ";
    static const char upper_case[] = "Y35A_PERIPHS_STAGE2_RO=1";
    p1_context_init(&ctx);
    CHECK(p1_context_open_gate(&ctx, zero_value, sizeof(zero_value) - 1u) == S2_GATE_CLOSED);
    CHECK(p1_context_open_gate(&ctx, legacy_name, sizeof(legacy_name) - 1u) == S2_GATE_CLOSED);
    CHECK(p1_context_open_gate(&ctx, padded, sizeof(padded) - 1u) == S2_GATE_CLOSED);
    CHECK(p1_context_open_gate(&ctx, upper_case, sizeof(upper_case) - 1u) == S2_GATE_CLOSED);
    CHECK(p1_context_open_gate(&ctx, NULL, 0u) == S2_GATE_CLOSED);
    CHECK(ctx.gate_open == 0u);
    CHECK(p1_context_open_gate(&ctx, S2_GATE_LITERAL, sizeof(S2_GATE_LITERAL) - 1u) == S2_OK);
    CHECK(ctx.gate_open == 1u);
}

static void check_unconfirmed_and_empty_whitelist(void) {
    p1_context ctx;
    s2_request request;
    uint32_t target_index;
    p1_context_init(&ctx);
    CHECK(p1_context_open_gate(&ctx, S2_GATE_LITERAL, sizeof(S2_GATE_LITERAL) - 1u) == S2_OK);
    for (target_index = 0u; target_index < 6u; ++target_index) {
        request = make_request(target_index, S2_READ, target_sid[target_index], 0u, 1u);
        CHECK(p1_dry_run(&ctx, &request) == S2_UNCONFIRMED);
    }
    ctx.apid_confirmed = 1u;
    for (target_index = 0u; target_index < 3u; ++target_index) {
        request = make_request(target_index, S2_READ, target_sid[target_index], 0u, 1u);
        CHECK(p1_dry_run(&ctx, &request) == S2_NOT_WHITELISTED);
    }
    for (target_index = 3u; target_index < 6u; ++target_index) {
        request = make_request(target_index, S2_READ, target_sid[target_index], 0u, 1u);
        CHECK(p1_dry_run(&ctx, &request) == S2_UNCONFIRMED);
    }
    CHECK(p1_production_rule_count() == 0u);
    CHECK(p1_hardware_verified() == 0u);
}

static void check_denied_operations(void) {
    p1_context closed_ctx;
    p1_context open_ctx;
    s2_request request;
    uint32_t operation_index;
    uint32_t target_index;
    p1_context_init(&closed_ctx);
    p1_context_init(&open_ctx);
    CHECK(p1_context_open_gate(&open_ctx, S2_GATE_LITERAL, sizeof(S2_GATE_LITERAL) - 1u) == S2_OK);
    open_ctx.apid_confirmed = 1u;
    for (operation_index = 0u; operation_index < 6u; ++operation_index) {
        for (target_index = 0u; target_index < 6u; ++target_index) {
            request = make_request(target_index, denied_operations[operation_index],
                                   target_sid[target_index], 0u, 1u);
            CHECK(p1_dry_run(&closed_ctx, &request) == S2_WRITE_FORBIDDEN);
            CHECK(p1_dry_run(&open_ctx, &request) == S2_WRITE_FORBIDDEN);
        }
    }
    request = make_request(0u, 99u, 0u, 0u, 1u);
    CHECK(p1_dry_run(&open_ctx, &request) == S2_WRITE_FORBIDDEN);
    request = make_request(2u, S2_VIBRATE, 1u, 0u, 1u);
    CHECK(p1_dry_run(&open_ctx, &request) == S2_WRITE_FORBIDDEN);
    request = make_request(3u, S2_SENSOR_CONFIG, 0x39u, 0u, 1u);
    CHECK(p1_dry_run(&open_ctx, &request) == S2_WRITE_FORBIDDEN);
}

static void check_bounds_and_identity(void) {
    p1_context ctx;
    s2_request request;
    p1_context_init(&ctx);
    CHECK(p1_context_open_gate(&ctx, S2_GATE_LITERAL, sizeof(S2_GATE_LITERAL) - 1u) == S2_OK);
    ctx.apid_confirmed = 1u;
    request = make_request(0u, S2_READ, 0u, 0xfcu, 4u);
    CHECK(p1_dry_run(&ctx, &request) == S2_NOT_WHITELISTED);
    request = make_request(0u, S2_READ, 0u, 0x100u, 1u);
    CHECK(p1_dry_run(&ctx, &request) == S2_RANGE);
    request = make_request(0u, S2_READ, 0u, 0xffu, 2u);
    CHECK(p1_dry_run(&ctx, &request) == S2_RANGE);
    request = make_request(0u, S2_READ, 0u, 0u, 0u);
    CHECK(p1_dry_run(&ctx, &request) == S2_RANGE);
    request = make_request(0u, S2_READ, 0u, 0u, 3u);
    CHECK(p1_dry_run(&ctx, &request) == S2_RANGE);
    request = make_request(0u, S2_READ, 0u, 0xfffffffcu, 4u);
    CHECK(p1_dry_run(&ctx, &request) == S2_RANGE);
    request = make_request(2u, S2_READ, 1u, 0xfcu, 4u);
    CHECK(p1_dry_run(&ctx, &request) == S2_NOT_WHITELISTED);
    request = make_request(2u, S2_READ, 1u, 0x100u, 1u);
    CHECK(p1_dry_run(&ctx, &request) == S2_RANGE);
    request = make_request(0u, S2_READ, 1u, 0u, 1u);
    CHECK(p1_dry_run(&ctx, &request) == S2_IDENTITY_MISMATCH);
    request = make_request(3u, S2_READ, 0x18u, 0u, 1u);
    CHECK(p1_dry_run(&ctx, &request) == S2_IDENTITY_MISMATCH);
    request = make_request(6u, S2_READ, 0u, 0u, 1u);
    CHECK(p1_dry_run(&ctx, &request) == S2_UNKNOWN_TARGET);
}

static void check_copied_replay(void) {
    p1_context closed_ctx;
    p1_context open_ctx;
    uint8_t snapshot[16];
    s2_offset_rule rule_set[1] = {{4u, 4u, 1u, 1u}};
    uint32_t value;
    size_t byte_index;
    p1_context_init(&closed_ctx);
    p1_context_init(&open_ctx);
    CHECK(p1_context_open_gate(&open_ctx, S2_GATE_LITERAL, sizeof(S2_GATE_LITERAL) - 1u) == S2_OK);
    for (byte_index = 0u; byte_index < 16u; ++byte_index) {
        snapshot[byte_index] = (uint8_t)(0x10u + byte_index);
    }
    value = 0xA5A5A5A5u;
    CHECK(p1_replay_copied(&closed_ctx, snapshot, sizeof(snapshot), rule_set, 1u,
                           S2_READ, 4u, 4u, &value) == S2_GATE_CLOSED);
    CHECK(value == 0xA5A5A5A5u);
    CHECK(p1_replay_copied(&open_ctx, snapshot, sizeof(snapshot), rule_set, 1u,
                           S2_READ, 4u, 4u, &value) == S2_OK);
    CHECK(value == 0x17161514u);
    value = 0xA5A5A5A5u;
    CHECK(p1_replay_copied(&open_ctx, snapshot, sizeof(snapshot), rule_set, 1u,
                           S2_READ, 0u, 4u, &value) == S2_NOT_WHITELISTED);
    CHECK(value == 0xA5A5A5A5u);
    CHECK(p1_replay_copied(&open_ctx, snapshot, sizeof(snapshot), rule_set, 1u,
                           S2_READ, 14u, 4u, &value) == S2_RANGE);
    CHECK(p1_replay_copied(&open_ctx, snapshot, sizeof(snapshot), rule_set, 1u,
                           S2_READ, 4u, 3u, &value) == S2_RANGE);
    CHECK(p1_replay_copied(&open_ctx, snapshot, sizeof(snapshot), rule_set, 1u,
                           S2_WRITE, 4u, 4u, &value) == S2_WRITE_FORBIDDEN);
    CHECK(p1_replay_copied(&open_ctx, snapshot, sizeof(snapshot), NULL, 0u,
                           S2_READ, 4u, 4u, &value) == S2_NOT_WHITELISTED);
    CHECK(value == 0xA5A5A5A5u);
    CHECK(p1_replay_copied(NULL, snapshot, sizeof(snapshot), rule_set, 1u,
                           S2_READ, 4u, 4u, &value) == S2_BAD_ARGUMENT);
    rule_set[0].read_only_confirmed = 0u;
    CHECK(p1_replay_copied(&open_ctx, snapshot, sizeof(snapshot), rule_set, 1u,
                           S2_READ, 4u, 4u, &value) == S2_UNCONFIRMED);
    CHECK(value == 0xA5A5A5A5u);
}

int main(void) {
    check_default_closed();
    check_gate_literals();
    check_unconfirmed_and_empty_whitelist();
    check_denied_operations();
    check_bounds_and_identity();
    check_copied_replay();
    if (failures != 0) {
        printf("FAIL checks=%d failures=%d\n", checks, failures);
        return 1;
    }
    printf("PASS checks=%d failures=%d hardware_verified=%u production_rules=%zu\n",
           checks, failures, (unsigned)p1_hardware_verified(),
           p1_production_rule_count());
    return 0;
}
