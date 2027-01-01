/*
 * y35a_a306_userclient_contract_v1.h
 *
 * Minimal read-only / dry-run external-method contract for the QcomGpuA306
 * IOKit UserClient (M2b prep, pure offline).
 *
 * Scope:
 *   - Query chip, query info, ring status, fence status, submit dry-run.
 *   - Every method is read-only or RAM-only dry-run: zero MMIO reads or
 *     writes, zero allocation, zero blocking, zero sleep, zero logging.
 *   - Hardware command submission is never reachable. The existing hardware
 *     selectors of the M1/M2a RO shell are answered with a refusal
 *     (10 = submit, 11 = run RO probe, 12..15 = reserved hardware):
 *     re-running the probe would issue bus reads through the RO callback.
 *   - The contract does not expose an accelerator matching or any GLES
 *     bundle-name property. Those stay closed until a real GPU submit path
 *     exists and is verified on silicon.
 *
 * Versioning:
 *   - Y35A_A306_UC_CONTRACT_VERSION must equal kContractVersion. A mismatched
 *     client fails every method with kIOReturnUnsupported.
 *   - Structs are little-endian wire formats of fixed size; every reserved
 *     field must be zero in requests and is written zero in responses.
 *   - New fields are appended; existing offsets never change.
 *
 * Argument shape: scalar input and scalar output arrays only. Structure
 * input / output and their descriptors are always refused with
 * kIOReturnUnsupported.
 */

#ifndef Y35A_A306_USERCLIENT_CONTRACT_V1_H
#define Y35A_A306_USERCLIENT_CONTRACT_V1_H

#include <stdint.h>

#define Y35A_A306_UC_CONTRACT_VERSION UINT32_C(1)
#define Y35A_A306_UC_FLAG_DEFAULT UINT32_C(0)
#define Y35A_A306_UC_CLIENT_TYPE UINT32_C(0)

/* Shared bounds (same values as the QcomGpuA306Driver.h skeleton). */
#define Y35A_A306_UC_SCALAR_MAX UINT32_C(4)
#define Y35A_A306_UC_STATUS_BYTES UINT32_C(128)
#define Y35A_A306_UC_RING_BYTES UINT32_C(64)
#define Y35A_A306_UC_PROBE_LINE_CAP UINT32_C(160)

/* Shadow staging geometry (UNVERIFIED_ON_PD1502, never programmed).
 * The ring PA is a 32-bit sentinel outside the IOVA window (as in the
 * QcomGpuA306Driver.h skeleton: kShadowRingBasePa 0x90000000,
 * kShadowIovaBase 0x90100000 size 0x00100000). */
#define Y35A_A306_UC_SHADOW_RING_BASE_PA UINT32_C(0x90000000)
#define Y35A_A306_UC_SHADOW_IOVA_BASE UINT64_C(0x90100000)
#define Y35A_A306_UC_SHADOW_IOVA_SIZE UINT64_C(0x00100000)
#define Y35A_A306_UC_RING_WORDS UINT32_C(8192)
#define Y35A_A306_UC_HANG_LIMIT UINT32_C(3)
/* Dry-run fence word and IB1 window inside the shadow IOVA window. The
 * window is the 64 words [0x901f0000, 0x901f0100) at the top of the
 * 0x90100000..0x90200000 window; the fence word sits at the window base
 * (the first word), never inside the IB1 window and never overlapping the
 * ring sentinel. */
#define Y35A_A306_UC_DRYRUN_FENCE_PA UINT64_C(0x90100000)
#define Y35A_A306_UC_DRYRUN_IB_BASE_PA UINT64_C(0x901f0000)
#define Y35A_A306_UC_DRYRUN_IB_WINDOW_WORDS UINT32_C(64)

/* Adreno 306 facts (upstream a3xx catalog; not silicon-proven here). */
#define Y35A_A306_UC_A306_REVN UINT32_C(307)
#define Y35A_A306_UC_A306_CHIP_ID UINT32_C(0x03000600)
#define Y35A_A306_UC_A306_FAMILY_MASK UINT32_C(0xffffff00)
#define Y35A_A306_UC_A306_GMEM_BYTES UINT32_C(131072)
#define Y35A_A306_UC_A306_NUM_SP_CORES UINT32_C(1)

/* Dry-run PM4 constants (UNVERIFIED_ON_A306_SILICON).
 *   Y35A_A306_UC_DRYRUN_DEFAULT_MARKER: CP_NOP marker used when the caller
 *     passes token 0 (the contract accepts any u32 marker).
 *   IB word PA/value: CP_MEM_WRITE payload written by the dry-run frame.
 *   IB opcode: CP_INDIRECT_BUFFER_PFD, the form the a3xx driver uses. */
#define Y35A_A306_UC_DRYRUN_DEFAULT_MARKER UINT32_C(0x5a5a0036)
#define Y35A_A306_UC_DRYRUN_IB_WORD_PA UINT32_C(0x901f0000)
#define Y35A_A306_UC_DRYRUN_IB_WORD_VALUE UINT32_C(0x5a5aa306)
#define Y35A_A306_UC_DRYRUN_IB_OPCODE_PFD UINT32_C(0x37)

/*
 * Method table. Existing hardware selectors that this contract refuses:
 *   10  kSelSubmitHardware    -> kIOReturnNotPermitted
 *   11  kSelRunRoProbe        -> kIOReturnNotPermitted (would read MMIO)
 *   12..15                    -> kIOReturnNotPermitted (reserved hardware)
 * Selectors 0..9 belong to the M1/M2a RO shell and are not answered by
 * this contract (ERR_UNSUPPORTED).
 */
enum y35a_a306_uc_selector_e {
    Y35A_A306_UC_SEL_QUERY_CHIP = 100u,
    Y35A_A306_UC_SEL_QUERY_INFO = 101u,
    Y35A_A306_UC_SEL_GET_RING_STATUS = 102u,
    Y35A_A306_UC_SEL_GET_FENCE_STATUS = 103u,
    Y35A_A306_UC_SEL_SUBMIT_DRYRUN = 104u
};
typedef uint32_t y35a_a306_uc_selector_t;

#define Y35A_A306_UC_SEL_FIRST Y35A_A306_UC_SEL_QUERY_CHIP
#define Y35A_A306_UC_SEL_LAST Y35A_A306_UC_SEL_SUBMIT_DRYRUN

/* Result codes carried in the shared output word 0 (u32, zero extended).
 * The IOKit return value is derived from this code; they never disagree. */
enum y35a_a306_uc_result_e {
    Y35A_A306_UC_OK = 0,
    Y35A_A306_UC_ERR_UNSUPPORTED = 1,      /* unknown selector / contract mismatch */
    Y35A_A306_UC_ERR_BAD_ARGUMENT = 2,     /* bad argument shape or value */
    Y35A_A306_UC_ERR_NOT_READY = 3,        /* device not started */
    Y35A_A306_UC_ERR_NOT_ATTACHED = 4,     /* client has no owner */
    Y35A_A306_UC_ERR_NOT_PERMITTED = 5,    /* hardware path refused */
    Y35A_A306_UC_ERR_DRYRUN_DISABLED = 6,  /* submit dry-run not allowed */
    Y35A_A306_UC_ERR_RING_FULL = 7,        /* ring has no room */
    Y35A_A306_UC_ERR_RING_HUNG = 8,        /* hung latch set */
    Y35A_A306_UC_ERR_FENCE = 9,            /* fence state refused the call */
    Y35A_A306_UC_ERR_RO_NOT_READY = 10,    /* chip query: RO probe not passed */
    Y35A_A306_UC_ERR_RANGE = 11,           /* value outside its domain */
    Y35A_A306_UC_ERR_NO_OUTPUT = 12,       /* scalarOutputCount < 1 */
    Y35A_A306_UC_ERR_INTERNAL = 13         /* core returned an unclassified code */
};
typedef uint32_t y35a_a306_uc_result_t;

/*
 * Output word 0 on success (u64): bits 0..31 = 0 (OK), bits 32..63 = contract
 * version (1). A refusal returns the result code in bits 0..31 and the same
 * version in 32..63. Bits 4..31 are reserved and always zero; flags live in
 * bits 0..3 of the low word so they never overlap the result code.
 */
#define Y35A_A306_UC_OUT_SEL_MATCH UINT64_C(0x00000001)       /* method executed */
#define Y35A_A306_UC_OUT_DRYRUN UINT64_C(0x00000002)          /* dry-run result */
#define Y35A_A306_UC_OUT_STRUCT_WRITTEN UINT64_C(0x00000004)  /* structureOutput filled */
#define Y35A_A306_UC_OUT_MULTIPLE_OUT UINT64_C(0x00000008)    /* scalarOutputCount > 1 */
#define Y35A_A306_UC_OUT_RESERVED_MASK UINT64_C(0xfffffff0)   /* always zero */

/*
 * Chip id source tri-state carried by the state the owner syncs into the
 * core (same numeric values as the RO probe result source). A chip id is
 * only ever reported as a reading when the source is DT or REGISTER; with
 * NONE the core answers chip_id 0 and sets CHIP_ID_UNVERIFIED, so the
 * expected constant can never be mistaken for a device observation.
 */
#define Y35A_A306_UC_CHIP_SOURCE_NONE UINT32_C(0)
#define Y35A_A306_UC_CHIP_SOURCE_DT UINT32_C(1)
#define Y35A_A306_UC_CHIP_SOURCE_REGISTER UINT32_C(2)

/*
 * Query chip: scalarInputCount 0, scalarOutputCount >= 2 (at most 4; out[3]
 * needs 3).
 *   out[0] = result | (contract_version << 32)
 *   out[1] = chip_id
 *   out[2] (optional) = revn
 *   out[3] (optional) = flags (chip flags, zero extended)
 * Success requires the device started (gate STARTED) and the RO probe gate
 * (gate RO_PASS); otherwise ERR_NOT_READY / ERR_RO_NOT_READY. Never depends
 * on the dry-run gate.
 */
enum y35a_a306_uc_chip_flags_e {
    Y35A_A306_UC_CHIP_FLAG_RO_PROBE_OK = 1u << 0,
    Y35A_A306_UC_CHIP_FLAG_CHIP_ID_SOURCE_DT = 1u << 1,
    Y35A_A306_UC_CHIP_FLAG_CHIP_ID_SOURCE_REGISTER = 1u << 2,
    Y35A_A306_UC_CHIP_FLAG_CHIP_ID_UNVERIFIED = 1u << 3,
    Y35A_A306_UC_CHIP_FLAG_DRYRUN_ALLOWED = 1u << 4,
    Y35A_A306_UC_CHIP_FLAG_HW_SUBMIT_ALLOWED = 1u << 5, /* never set */
    Y35A_A306_UC_CHIP_FLAG_MMIO_WRITES_ALLOWED = 1u << 6 /* never set */
};

/*
 * Query info: scalarInputCount 0, scalarOutputCount >= 2 (out[3] needs 3),
 * optional structureOutput of exactly Y35A_A306_UC_INFO_BYTES bytes (the
 * client reads the structure through the IOExternalMethodArguments
 * structureOutput buffer, never through a user-client memory descriptor).
 *   out[0] = result | (contract_version << 32)
 *   out[1] = ring snapshot size in bytes (Y35A_A306_UC_RING_BYTES)
 *   out[2] (optional) = structureOutputSize written (0 or INFO_BYTES)
 *   out[3] (optional) = selector count answered by this contract
 */
#define Y35A_A306_UC_INFO_BYTES UINT32_C(64)
#define Y35A_A306_UC_INFO_MAGIC UINT32_C(0x36303459)

typedef struct y35a_a306_uc_info_s {
    uint32_t magic;              /* Y35A_A306_UC_INFO_MAGIC */
    uint32_t contract_version;   /* Y35A_A306_UC_CONTRACT_VERSION */
    uint32_t size_bytes;         /* Y35A_A306_UC_INFO_BYTES */
    uint32_t chip_id;            /* expected a306 chip id */
    uint32_t revn;               /* expected a306 revn */
    uint32_t family_mask;        /* chip id family mask */
    uint32_t gmem_bytes;
    uint32_t num_sp_cores;
    uint32_t ring_words;
    uint32_t hang_limit;
    uint32_t ib_window_words;
    uint32_t dryrun_allowed;     /* 1 when dry-run gate is open */
    uint32_t hw_submit_allowed;  /* always 0 */
    uint32_t write_ops_allowed;/* always 0 */
    uint32_t selector_first;     /* Y35A_A306_UC_SEL_FIRST */
    uint32_t selector_last;      /* Y35A_A306_UC_SEL_LAST */
} y35a_a306_uc_info_t;

/*
 * Ring status: scalarInputCount 0, scalarOutputCount >= 2 (out[2] needs 3),
 * optional structureOutput of exactly Y35A_A306_UC_RING_BYTES bytes.
 *   out[0] = result | (contract_version << 32)
 *   out[1] = (rptr << 32) | wptr
 *   out[2] = (pending_token << 32) | retired_token
 *   out[3] (optional) = (hung << 1) | pending
 * Layout (little endian):
 */
typedef struct y35a_a306_uc_ring_status_s {
    uint32_t valid;
    uint32_t capacity;
    uint32_t rptr;
    uint32_t wptr;
    uint32_t used_words;
    uint32_t free_words;
    uint32_t pending;
    uint32_t hung;
    uint32_t next_token;
    uint32_t retired_token;
    uint32_t pending_token;
    uint32_t packets;
    uint32_t pad_packets;
    uint32_t wraps;
    uint32_t last_status;
    uint32_t hw_submit_enabled;  /* always 0 */
} y35a_a306_uc_ring_status_t;

/*
 * Fence status: scalarInputCount 1 (token, <= 0xffffffff), scalarOutputCount
 * >= 2 (out[2] needs 3, out[3] needs 4).
 *   out[0] = result | (contract_version << 32)
 *   out[1] = fence word (RAM only)
 *   out[2] = retired token
 *   out[3] (optional) = (retired ? 1 : 0) << 32 | (reached << 8) | (pending << 0)
 * token 0 means "the last retired fence": reached is 1 when retired != 0.
 * reached is 1 when retired != 0 and retired is at or after token in
 * sequence order (token 0 is satisfied by any retired fence).
 */
enum y35a_a306_uc_fence_bits_e {
    Y35A_A306_UC_FENCE_PENDING = 1u,
    Y35A_A306_UC_FENCE_REACHED = 1u << 8
};

/*
 * Submit dry-run: scalarInputCount 1 (nop_marker u32), scalarOutputCount >= 2
 * (out[2] needs 3, out[3] needs 4), structureOutput not accepted.
 *   out[0] = result | (contract_version << 32)
 *   out[1] = fence token retired by this dry-run
 *   out[2] = (fence_word << 32) | (packets << 16) | words_encoded
 *   out[3] (optional) = (wptr << 16) | rptr  (0/0 once the ring drained)
 * The call encodes CP_NOP(marker), CP_WAIT_FOR_IDLE,
 * CP_EVENT_WRITE(HLSQ_FLUSH), CP_INDIRECT_BUFFER_PFD(shadow IB window),
 * CP_MEM_WRITE(shadow IB word) and the core fence sequence (7 words), then
 * replays the ring on the host: validates every packet, applies CP_MEM_WRITE
 * to the RAM fence word, observes the fence and advances rptr to wptr.
 * It never touches hardware.
 */

/*
 * Dry-run gate: submit dry-run is refused with ERR_DRYRUN_DISABLED unless
 * the dry-run gate (gate DRYRUN, default closed) is open. The real adapter
 * opens it from boot-arg y35a_gpu_a306_uc_dryrun=1 (strict value 1, default
 * closed) and refuses every contract selector before the core when the boot
 * arg is absent. Queries do not depend on the core DRYRUN gate.
 */

/* Result -> IOKit return value mapping table (host neutral). The values are
 * the IOReturn constants; they are plain macros because C11 enumerators must
 * fit in int. */
#define Y35A_A306_UC_IO_SUCCESS UINT32_C(0)
#define Y35A_A306_UC_IO_ERROR UINT32_C(0xe00002bc)
#define Y35A_A306_UC_IO_BAD_ARGUMENT UINT32_C(0xe00002c2)
#define Y35A_A306_UC_IO_UNSUPPORTED UINT32_C(0xe00002c7)
#define Y35A_A306_UC_IO_NOT_PERMITTED UINT32_C(0xe00002e2)
#define Y35A_A306_UC_IO_NOT_ATTACHED UINT32_C(0xe00002e3)
#define Y35A_A306_UC_IO_NOT_READY UINT32_C(0xe00002f2)
typedef uint32_t y35a_a306_uc_ioreturn_t;

static inline y35a_a306_uc_ioreturn_t y35a_a306_uc_result_to_ioreturn(
    y35a_a306_uc_result_t r)
{
    switch (r) {
    case Y35A_A306_UC_OK: return Y35A_A306_UC_IO_SUCCESS;
    case Y35A_A306_UC_ERR_BAD_ARGUMENT:
    case Y35A_A306_UC_ERR_NO_OUTPUT:
    case Y35A_A306_UC_ERR_RANGE: return Y35A_A306_UC_IO_BAD_ARGUMENT;
    case Y35A_A306_UC_ERR_UNSUPPORTED: return Y35A_A306_UC_IO_UNSUPPORTED;
    case Y35A_A306_UC_ERR_NOT_PERMITTED:
    case Y35A_A306_UC_ERR_DRYRUN_DISABLED: return Y35A_A306_UC_IO_NOT_PERMITTED;
    case Y35A_A306_UC_ERR_NOT_ATTACHED: return Y35A_A306_UC_IO_NOT_ATTACHED;
    case Y35A_A306_UC_ERR_NOT_READY:
    case Y35A_A306_UC_ERR_RO_NOT_READY: return Y35A_A306_UC_IO_NOT_READY;
    default: return Y35A_A306_UC_IO_ERROR;
    }
}

#endif /* Y35A_A306_USERCLIENT_CONTRACT_V1_H */
