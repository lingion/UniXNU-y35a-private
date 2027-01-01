/*
 * y35a_a306_uc_adapter_v1.inc
 *
 * Kernel-side glue between IOKit's IOExternalMethodArguments and the v140
 * QcomGpuA306 UserClient contract/core (y35a_a306_userclient_core_v1.h).
 * Included from QcomGpuA306Driver.cpp (or any UserClient TU) after
 * <IOKit/IOUserClient.h> and <pexpert/pexpert.h>. Header-only; no allocation,
 * no locks of its own, no MMIO, no device access.
 *
 * Gate: the contract selectors 100..104 are answered only when the boot arg
 * "y35a_gpu_a306_uc_dryrun=1" is present (PE_parse_boot_argn). Without it the
 * adapter never calls the core: contract selectors get DRYRUN_DISABLED (and
 * the packed error word in scalarOutput[0] when the client supplied an output
 * word), every other selector gets NOT_PERMITTED and nothing is written. The
 * RO shell gate "y35a_gpu_a306_ro=1" is the caller's precondition: the
 * device's state (gates[]) must be filled by the owner before dispatch.
 *
 * Not included in this step: any change to the worktree. The patch that would
 * wire it in is proposed in patches-proposed/ and is NOT applied.
 */

#ifndef Y35A_A306_UC_ADAPTER_V1_INC
#define Y35A_A306_UC_ADAPTER_V1_INC

#include <IOKit/IOUserClient.h>
#include <pexpert/pexpert.h>

#include "y35a_a306_userclient_core_v1.h"
#include "y35a_cmdline_bitmap_v1.h"

namespace y35a_a306_uc_adapter {

static const char kBootArgDryRun[] = "y35a_gpu_a306_uc_dryrun";

static inline void uc_zero_bytes(void *dst, size_t n) {
    uint8_t *p = (uint8_t *)dst;
    size_t i;
    for (i = 0u; i < n; ++i) {
        p[i] = 0u;
    }
}

typedef int (*uc_boot_arg_parse_fn)(const char *name, void *value,
                                    int value_size);

struct uc_boot_ops {
    uc_boot_arg_parse_fn parse;
    char *(*boot_args)(void);
};

/* 1 only when the dry-run boot arg parses to exactly 1; anything else
 * (missing, 0, unparseable) keeps the gate closed. When boot_args is set,
 * the compact y35a_g bitmap bit 2 opens the gate unless the legacy key is
 * present; a rejected command line closes every gate. */
static inline int uc_gate_from_boot_arg(const uc_boot_ops *ops) {
    uint32_t value = 0u;
    int present;
    if (ops == NULL || ops->parse == NULL) {
        return 0;
    }
    present = ops->parse(kBootArgDryRun, &value, (int)sizeof(value));
    if (ops->boot_args != NULL) {
        struct y35a_gate_state state;
        if (y35a_gate_parse(ops->boot_args(), Y35A_CMDLINE_FIELD_SIZE, &state) != 0) {
            return 0;
        }
        if (present == 0) {
            return y35a_gate_enabled(&state, Y35A_GATE_GPU_A306_UC_DRYRUN) ? 1 : 0;
        }
    }
    return (present != 0 && value == 1u) ? 1 : 0;
}

/* Fills the gates[] of a state from the owner's knowledge. Every gate is
 * caller-supplied; the adapter never opens one by itself. */
static inline void uc_apply_gates(y35a_a306_uc_state_t *st,
                                  const uint32_t gates[Y35A_A306_UC_GATE_COUNT]) {
    uint32_t i;
    for (i = 0u; i < Y35A_A306_UC_GATE_COUNT; ++i) {
        y35a_a306_uc_core_set_gate(st, i, gates[i] != 0u ? 1 : 0);
    }
}

/* Copies the IOKit argument block into the core request. Pure field mapping;
 * validation (counts, null pointers, structure sizes, selector class) is the
 * core's job. */
static inline void uc_request_from_args(const IOExternalMethodArguments *args,
                                        uint32_t selector,
                                        y35a_a306_uc_request_t *req) {
    uc_zero_bytes(req, sizeof(*req));
    req->selector = selector;
    req->scalar_in = (const uint64_t *)args->scalarInput;
    req->scalar_in_count = args->scalarInputCount;
    req->scalar_out = (uint64_t *)args->scalarOutput;
    req->scalar_out_count = args->scalarOutputCount;
    req->structure_in = (const uint8_t *)args->structureInput;
    req->structure_in_size = (uint64_t)args->structureInputSize;
    req->structure_in_descriptor =
        (const uint8_t *)args->structureInputDescriptor;
    req->structure_out = (uint8_t *)args->structureOutput;
    req->structure_out_size = (uint64_t)args->structureOutputSize;
    req->structure_out_descriptor =
        (const uint8_t *)args->structureOutputDescriptor;
    req->structure_out_descriptor_size =
        (uint64_t)args->structureOutputDescriptorSize;
}

/* Answers one external method. attached is 0 when the client has no owner.
 * Returns the IOKit result code; the contract word (result | version << 32)
 * is in args->scalarOutput[0] whenever the caller supplied an output word. */
static inline y35a_a306_uc_ioreturn_t uc_answer(
    y35a_a306_uc_state_t *st, int attached, uint32_t selector,
    IOExternalMethodArguments *args, const uc_boot_ops *boot) {
    y35a_a306_uc_request_t req;
    y35a_a306_uc_answer_t ans;

    if (!attached) {
        /* No owner: refuse without touching any buffer or state. */
        return y35a_a306_uc_result_to_ioreturn(Y35A_A306_UC_ERR_NOT_ATTACHED);
    }
    if (args == NULL) {
        return y35a_a306_uc_result_to_ioreturn(Y35A_A306_UC_ERR_BAD_ARGUMENT);
    }
    if (uc_gate_from_boot_arg(boot) == 0) {
        /* Closed dry-run gate: the core is never consulted. Contract
         * selectors are refused with DRYRUN_DISABLED and the packed error
         * word in scalarOutput[0] (when the client supplied one); every other
         * selector (hardware selectors, unknown selectors) is NOT_PERMITTED
         * and nothing is written. */
        if (y35a_a306_uc_core_is_contract_selector(selector)) {
            if (args->scalarOutput != NULL && args->scalarOutputCount >= 1u) {
                args->scalarOutput[0] =
                    ((uint64_t)Y35A_A306_UC_CONTRACT_VERSION << 32) |
                    (uint64_t)Y35A_A306_UC_ERR_DRYRUN_DISABLED;
            }
            return y35a_a306_uc_result_to_ioreturn(Y35A_A306_UC_ERR_DRYRUN_DISABLED);
        }
        return y35a_a306_uc_result_to_ioreturn(Y35A_A306_UC_ERR_NOT_PERMITTED);
    }
    uc_request_from_args(args, selector, &req);
    uc_zero_bytes(&ans, sizeof(ans));
    y35a_a306_uc_core_dispatch(st, 1, &req, &ans);
    /* The core owns structureOutSize; reflect what it wrote. */
    args->structureOutputSize = (vm_size_t)ans.structure_out_size;
    return ans.io;
}

/* True when selector belongs to this contract; lets the owner route only the
 * 100..104 range here and keep 0..9 on the RO shell switch. */
static inline int uc_is_contract_selector(uint32_t selector) {
    return y35a_a306_uc_core_is_contract_selector(selector);
}

/* True for the hardware selectors the RO shell already refuses (10, 11..15);
 * the adapter re-asserts NOT_PERMITTED for them even if routed here. */
static inline int uc_is_refused_selector(uint32_t selector) {
    return y35a_a306_uc_core_is_refused_selector(selector);
}

}  /* namespace y35a_a306_uc_adapter */

#endif /* Y35A_A306_UC_ADAPTER_V1_INC */
