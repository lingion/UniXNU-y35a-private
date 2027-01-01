/*
 * y35a_a306_userclient_core_v1.h
 *
 * Pure, host-neutral implementation of the v140 QcomGpuA306 UserClient
 * contract (y35a_a306_userclient_contract_v1.h).
 *
 * No IOKit, no libc, no allocation, no MMIO. The core owns a caller-provided
 * state struct (ring words, RAM-only fence word, RO result copy, gates) and
 * answers external-method calls from an IOKit-shaped request. The real
 * UserClient adapter (v140 proposed patch) is a thin wrapper that copies the
 * kernel IOExternalMethodArguments into this request and copies the result
 * back; it adds no logic of its own.
 *
 * Safety invariants:
 *   - Every selector is read-only or RAM-only dry-run. submit dry-run replays
 *     the encoded ring on the host and never issues a command.
 *   - Unknown selectors, hardware selectors (10, 12..15), descriptor-backed
 *     arguments, structure input and oversized scalar arrays are refused
 *     before the device state is touched.
 *   - A refused call never changes ring, fence, token or RO state; only the
 *     per-selector counters move.
 *   - The dry-run gate defaults closed; queries never depend on it.
 */

#ifndef Y35A_A306_USERCLIENT_CORE_V1_H
#define Y35A_A306_USERCLIENT_CORE_V1_H

#include <stddef.h>
#include <stdint.h>

#include "y35a_a306_userclient_contract_v1.h"
#include "y35a_a306_ring_fence_core_v1.h"

#ifdef __cplusplus
extern "C" {
#endif

#define Y35A_A306_UC_MAX_INPUTS 3u
#define Y35A_A306_UC_MAX_OUTPUTS 4u
#define Y35A_A306_UC_COUNTER_COUNT 18u

/* Gate words (u32). */
enum y35a_a306_uc_gate_e {
    Y35A_A306_UC_GATE_STARTED = 0u,       /* device start() succeeded */
    Y35A_A306_UC_GATE_RO_PASS = 1u,       /* RO probe status == OK */
    Y35A_A306_UC_GATE_RO_BOUND = 2u,      /* RO read32 callback bound */
    Y35A_A306_UC_GATE_DRYRUN = 3u,        /* dry-run gate (default closed) */
    Y35A_A306_UC_GATE_CHIP_SRC_DT = 4u,   /* chip id source is devicetree */
    Y35A_A306_UC_GATE_CHIP_SRC_REG = 5u,  /* chip id source is register */
    Y35A_A306_UC_GATE_COUNT = 6u
};

/* Per-selector counters, reset by y35a_a306_uc_core_reset_counters. */
enum y35a_a306_uc_counter_e {
    Y35A_A306_UC_CNT_CALLS = 0u,
    Y35A_A306_UC_CNT_OK_CHIP = 1u,
    Y35A_A306_UC_CNT_OK_INFO = 2u,
    Y35A_A306_UC_CNT_OK_RING_STATUS = 3u,
    Y35A_A306_UC_CNT_OK_FENCE_STATUS = 4u,
    Y35A_A306_UC_CNT_OK_SUBMIT_DRYRUN = 5u,
    Y35A_A306_UC_CNT_OK = 6u,
    Y35A_A306_UC_CNT_REFUSED_UNSUPPORTED = 7u,
    Y35A_A306_UC_CNT_REFUSED_BAD_ARGUMENT = 8u,
    Y35A_A306_UC_CNT_REFUSED_NOT_READY = 9u,
    Y35A_A306_UC_CNT_REFUSED_NOT_ATTACHED = 10u,
    Y35A_A306_UC_CNT_REFUSED_NOT_PERMITTED = 11u,
    Y35A_A306_UC_CNT_REFUSED_DRYRUN_DISABLED = 12u,
    Y35A_A306_UC_CNT_REFUSED_RING = 13u,
    Y35A_A306_UC_CNT_REFUSED_FENCE = 14u,
    Y35A_A306_UC_CNT_REFUSED_NO_OUTPUT = 15u,
    Y35A_A306_UC_CNT_REFUSED_RO_NOT_READY = 16u,
    Y35A_A306_UC_CNT_STRUCTURE_WRITES = 17u /* successful calls that filled structureOutput */
};

typedef struct y35a_a306_uc_state_s {
    y35a_a306_rf_ring ring;
    uint32_t fence_word;       /* RAM-only shadow fence slot */
    uint32_t retired_word;     /* host copy of the last replayed fence word */
    uint32_t expected_chip_id; /* expectation only; never reported as a reading */
    uint32_t chip_id;          /* observed chip id (0 when no source) */
    uint32_t chip_id_source;   /* Y35A_A306_UC_CHIP_SOURCE_* tri-state */
    uint32_t revn;
    uint32_t gates[Y35A_A306_UC_GATE_COUNT];
    uint32_t counters[Y35A_A306_UC_COUNTER_COUNT];
} y35a_a306_uc_state_t;

/* IOKit-shaped request. Null pointers mean "absent", never "unchecked". */
typedef struct y35a_a306_uc_request_s {
    uint32_t selector;
    const uint64_t *scalar_in;
    uint32_t scalar_in_count;
    const void *structure_in;
    uint64_t structure_in_size;
    const void *structure_in_descriptor;
    uint64_t *scalar_out;
    uint32_t scalar_out_count;
    void *structure_out;
    uint64_t structure_out_size;
    const void *structure_out_descriptor;
    uint64_t structure_out_descriptor_size;
} y35a_a306_uc_request_t;

typedef struct y35a_a306_uc_answer_s {
    y35a_a306_uc_result_t code;       /* result code */
    y35a_a306_uc_ioreturn_t io;       /* kIOReturn derived from code */
    uint64_t structure_out_size;      /* bytes written; 0 when none */
    uint32_t scalars_written;         /* scalar output words written; 0 on refusal */
} y35a_a306_uc_answer_t;

/* Initialises geometry, gates and counters. words must hold capacity words
 * (capacity a power of two in [8, 2^30]); ring geometry is validated by the
 * core, so an invalid geometry leaves the ring invalid and every ring call
 * fails closed. Returns 0 on success, -1 on a null pointer. */
int y35a_a306_uc_core_init(y35a_a306_uc_state_t *st, uint32_t *words,
                           size_t capacity, uint64_t ring_base_pa,
                           uint64_t iova_base, uint64_t iova_size,
                           uint32_t hang_limit);

/* Resets counters, gates (all closed) and the RAM fence words; keeps ring
 * geometry and resets the ring state (ring words are untouched). */
void y35a_a306_uc_core_reset_counters(y35a_a306_uc_state_t *st);

void y35a_a306_uc_core_set_gate(y35a_a306_uc_state_t *st, uint32_t gate, int open);
int y35a_a306_uc_core_gate(const y35a_a306_uc_state_t *st, uint32_t gate);

/* Copies the owner's chip reading into the core state. source is the
 * tri-state Y35A_A306_UC_CHIP_SOURCE_*; with NONE the chip id is forced to
 * 0 so the expected constant can never be answered as a device reading. */
void y35a_a306_uc_core_set_chip_id(y35a_a306_uc_state_t *st, uint32_t chip_id,
                                   uint32_t source);

/* Answers one external-method call. attached == 0 simulates a client with
 * no owner (kIOReturnNotAttached before any state is touched). */
void y35a_a306_uc_core_dispatch(y35a_a306_uc_state_t *st, int attached,
                                const y35a_a306_uc_request_t *req,
                                y35a_a306_uc_answer_t *res);

/* Selector classification: 1 when this contract answers it, 0 otherwise. */
int y35a_a306_uc_core_is_contract_selector(uint32_t selector);

/* 1 when the selector is a hardware path this contract refuses. */
int y35a_a306_uc_core_is_refused_selector(uint32_t selector);

uint32_t y35a_a306_uc_core_counter(const y35a_a306_uc_state_t *st, uint32_t index);

const char *y35a_a306_uc_result_name(y35a_a306_uc_result_t code);

#ifdef __cplusplus
}
#endif

#endif /* Y35A_A306_USERCLIENT_CORE_V1_H */
