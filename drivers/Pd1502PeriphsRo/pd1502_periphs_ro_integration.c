/* SPDX-License-Identifier: BSD-2-Clause */
#include "pd1502_periphs_ro_integration.h"

void p1_context_init(p1_context *ctx) {
    if (ctx == NULL) return;
    ctx->gate_open = 0u;
    ctx->apid_confirmed = 0u;
}

int p1_context_open_gate(p1_context *ctx, const char *literal, size_t length) {
    if (ctx == NULL) return S2_BAD_ARGUMENT;
    if (!s2_gate_open(literal, length)) return S2_GATE_CLOSED;
    ctx->gate_open = 1u;
    return S2_OK;
}

uint32_t p1_hardware_verified(void) {
    return s2_hardware_verified();
}

size_t p1_production_rule_count(void) {
    return s2_production_rule_count(0u);
}

int p1_dry_run(const p1_context *ctx, const s2_request *request) {
    int status;
    if (ctx == NULL || request == NULL) return S2_BAD_ARGUMENT;
    if (request->operation != S2_READ) return S2_WRITE_FORBIDDEN;
    if (ctx->gate_open != 1u) return S2_GATE_CLOSED;
    if (ctx->apid_confirmed != 1u) return S2_UNCONFIRMED;
    status = s2_dry_run(S2_GATE_LITERAL, sizeof(S2_GATE_LITERAL) - 1u, request);
    return status;
}

int p1_replay_copied(const p1_context *ctx, const uint8_t *snapshot,
                     size_t snapshot_length, const s2_offset_rule *rules,
                     size_t count, uint32_t operation, uint32_t offset,
                     uint32_t width, uint32_t *out) {
    if (ctx == NULL) return S2_BAD_ARGUMENT;
    if (ctx->gate_open != 1u) return S2_GATE_CLOSED;
    return s2_replay_copied_u32(snapshot, snapshot_length, rules, count,
                                operation, offset, width, out);
}
