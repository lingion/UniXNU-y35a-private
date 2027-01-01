// SPDX-License-Identifier: BSD-2-Clause-Patent
//
// QcomGpuA306Driver.h -- Adreno 306 (MSM8916, revn=307, chip_id 0x03000600)
// IOKit M1/M2a strictly read-only probe shell + in-memory ring/IB1/fence
// state machine + read-only UserClient skeleton.
//
// Hard safety contract:
//   - Default OFF. Gated strictly by boot-arg y35a_gpu_a306_ro=1.
//     When absent, parse-failed, 0, or any value other than 1, start()
//     returns false immediately with ZERO registration, ZERO allocation,
//     ZERO property publication, ZERO log output, and ZERO MMIO access.
//   - ZERO MMIO WRITES anywhere in this driver (no write callback, no
//     register store, no CP_RB_WPTR publish, no reset, no cache op).
//   - In M1/M2a staging mode, QcomGpuA306Device inherits directly from
//     IOService (NOT IOAccelerator / IOAcceleratorES) so QuartzCore,
//     SpringBoard, and mediaserverd do NOT match an unimplemented 3D
//     accelerator before M2b + Freedreno + EAGL shim are ready.
//   - No raw MMIO pointer is embedded here: bus reads happen solely through
//     an explicitly injected, side-effect-free Read32Ops callback. When
//     unbound (the default kernel staging path until PD1502 offsets are
//     verified), the driver fails closed with 0 bus reads.
//
// Provenance markers (inherited from the accepted v1 headers):
//   - GCC base 0x01800000, OXILI GDSC 0x0185901c, GPU base 0x01c00000
//     size 0x10000, CHIPID expected 0x03000600: PD1502_DT.
//   - GDSC/CBCR bit masks, five CBCR PAs, RBBM_STATUS PA/mask/value,
//     RBBM_CHIP_ID_PA=0: UNVERIFIED_ON_PD1502.
//   - SMMU CB1=0x01f09000, CB2=0x01f0a000, CBAR1=0x01f01004, CBAR2=0x01f01008
//     (GR1 page 0x01f01000 + 4*n, CBNDX-derived when S2CR.TYPE==TRANS):
//     UNVERIFIED_OFFSET until PD1502 dual-read passes.
//   - All PM4 / IB1 opcodes and ring/fence layouts:
//     UNVERIFIED_ON_A306_SILICON.
//   - kShadowRingBasePa / kShadowIovaBase / kShadowIovaSize below are pure
//     in-memory staging sentinels (UNVERIFIED_ON_PD1502), never programmed
//     into any hardware register.

#ifndef QCOM_GPU_A306_DRIVER_H
#define QCOM_GPU_A306_DRIVER_H

#include <IOKit/IOBufferMemoryDescriptor.h>
#include <IOKit/IOLocks.h>
#include <IOKit/IOService.h>
#include <IOKit/IOUserClient.h>

#include "y35a_a306_gpu_gcc_ro_v1.h"
#include "y35a_a306_ring_fence_core_v1.h"
#include "y35a_a306_userclient_core_v1.h"
#include "y35a_cmdline_bitmap_v1.h"

namespace qcom_gpu_a306_driver {

/* Exact boot-arg gate token (18 chars: "y35a_gpu_a306_ro=1"). */
static const char kBootArgGateKey[] = "y35a_gpu_a306_ro";
/* Exact boot-arg gate token (25 chars: "y35a_gpu_a306_uc_dryrun=1"). */
static const char kBootArgUcDryRunKey[] = "y35a_gpu_a306_uc_dryrun";

enum : uint32_t {
  kSnapshotVersion = 1u,
  kUserClientType = 0u,
  kLogLinesPerPhase = 8u,
  kRingWords = Y35A_A306_PM4_RING_WORDS,
  kRingBytes = Y35A_A306_PM4_RING_BYTES,
  kRingAlignment = 4096u,
  kStatusSnapshotBytes = 128u,
  kRingSnapshotBytes = 64u,
  kScalarMax = 4u,

  /* Pure in-memory shadow staging geometry (UNVERIFIED_ON_PD1502).
   * Never programmed into hardware; chosen outside GR0 0x01f00000..0x01f10000
   * and inside the 32-bit address space so y35a_a306_rf_ring validates cleanly. */
  kShadowRingBasePa = 0x90000000u, /* UNVERIFIED_ON_PD1502: shadow only */
  kShadowIovaBase = 0x90100000u,   /* UNVERIFIED_ON_PD1502: shadow only */
  kShadowIovaSize = 0x00100000u,   /* UNVERIFIED_ON_PD1502: shadow only */

  /* Upstream a3xx_catalog.c / freedreno_devices.py facts (NOT PD1502 silicon-proven). */
  kA306Revn = 307u,            /* a305c is revn 306; a306 is revn 307 */
  kA306GmemBytes = 131072u,    /* 128 KiB */
  kA306NumSpCores = 1u,

  /* UserClient selectors. Hardware submit is unconditionally refused. */
  kSelGetStatus = 0u,
  kSelGetProbeLine = 1u,
  kSelGetRingSnapshot = 2u,
  kSelShadowReset = 3u,
  kSelShadowEmitNop = 4u,
  kSelShadowEmitIb1 = 5u,
  kSelShadowFenceArm = 6u,
  kSelShadowFenceObserve = 7u,
  kSelShadowFencePoll = 8u,
  kSelShadowSyncRptr = 9u,
  kSelSubmitHardware = 10u,    /* ALWAYS refused in M1/M2a RO staging */
  kSelRunRoProbe = 11u,        /* Re-runs strictly RO probe via bound Read32Ops */

  /* v140 UserClient contract selectors (y35a_a306_userclient_contract_v1.h).
   * Routed only when y35a_gpu_a306_uc_dryrun=1; otherwise refused with
   * DRYRUN_DISABLED / NOT_PERMITTED before the core is consulted. */
  kSelUcQueryChip = Y35A_A306_UC_SEL_QUERY_CHIP,
  kSelUcQueryInfo = Y35A_A306_UC_SEL_QUERY_INFO,
  kSelUcGetRingStatus = Y35A_A306_UC_SEL_GET_RING_STATUS,
  kSelUcGetFenceStatus = Y35A_A306_UC_SEL_GET_FENCE_STATUS,
  kSelUcSubmitDryRun = Y35A_A306_UC_SEL_SUBMIT_DRYRUN
};

/* Snapshot flags word (StatusSnapshot offset 120). */
enum : uint32_t {
  kFlagRoCallbackBound = 1u << 0,
  kFlagCbCalled = 1u << 1,
  kFlagCbCriteriaPass = 1u << 2,
  kFlagRoProbePassed = 1u << 3,
  kFlagClocksBound = 1u << 4
};

/* Boot-arg parser callback (defaults to PE_parse_boot_argn). boot_args, when
 * set, supplies the raw command line for the compact y35a_g bitmap. */
struct BootArgOps {
  int (*parse)(const char *key, void *value_out, int max_len);
  char *(*boot_args)(void);
};

/* Side-effect-free MMIO read-only binding. There is intentionally NO write
 * function pointer anywhere in this struct or header. */
struct Read32Ops {
  void *cookie;
  y35a_a306_gpu_ro_mmio_read32_fn read32;
  uint32_t gdsc_pa;          /* 0 => preset Y35A_A306_GPU_RO_GDSC_OXILI_PA */
  uint32_t rbbm_status_pa;   /* 0 => preset Y35A_A306_GPU_RO_RBBM_STATUS_PA */
  uint32_t rbbm_idle_mask;   /* 0 => preset UNVERIFIED mask */
  uint32_t rbbm_idle_value;
  uint32_t chip_id_pa;       /* 0 => no register read (default) */
  uint32_t dt_chip_id;       /* 0 => absent DT input; never expected/readback */
  uint32_t expected_chip_id; /* 0 => preset Y35A_A306_GPU_RO_CHIP_ID_EXPECTED */
  unsigned probe_s2cr;       /* retained legacy input; Stage-2 does not probe CB */
  uint32_t gtcu_iface_pa;    /* sixth clock CBCR; 0 => UNBOUND, refuse with 0 reads */
  /* Defaults to all-zero gates; the binder must supply independently reviewed
   * evidence, parent/sixth-clock confirmation and a bounded monotonic clock. */
  y35a_a306_gpu_ro_s2_request stage2;
};

/* Optional pre-start override for the in-memory shadow ring geometry. */
struct ShadowRingConfig {
  uint64_t base_pa;
  uint64_t iova_base;
  uint64_t iova_size;
  uint32_t hang_limit;
};

/* RAM-only shadow fence slot (zero MMIO access). */
struct ShadowFenceSlot {
  uint32_t word;
};

struct DriverStats {
  uint32_t start_calls;
  uint32_t gate_closed;
  uint32_t start_failures;
  uint32_t registered;
  uint32_t stop_calls;
  uint32_t ro_probes;
  uint32_t ro_pass;
  uint32_t ro_fail;
  uint32_t ro_unbound;
  uint32_t ro_clk_unbound;
  uint32_t client_open;
  uint32_t client_open_refused;
  uint32_t client_close;
  uint32_t memory_maps;
  uint32_t memory_refused;
  uint32_t external_calls;
  uint32_t selector_ok;
  uint32_t selector_failed;
  uint32_t hw_submit_refused;
  uint32_t shadow_ops;
  uint32_t notify_ports;
  uint32_t notes_sent;         /* always 0 in M1/M2a RO staging */
  uint32_t logs_written;
  uint32_t logs_suppressed;
};

/* Strict gate check: returns 1 ONLY when y35a_gpu_a306_ro is present and == 1. */
int gateOpenFromBootArg(const BootArgOps *ops);

/* Strict dry-run gate check: returns 1 ONLY when y35a_gpu_a306_uc_dryrun is
 * present and == 1. Default closed; never opens the RO shell gate. */
int ucDryRunOpenFromBootArg(const BootArgOps *ops);

/* Host test only: clears per-boot log budgets. Kernel build never calls it. */
void resetLogBudgetsForTest();

}  // namespace qcom_gpu_a306_driver

class QcomGpuA306UserClient;

/* Inherits directly from IOService (NOT IOAccelerator*) while in M1/M2a RO mode. */
class QcomGpuA306Device : public IOService {
  OSDeclareDefaultStructors(QcomGpuA306Device)

 public:
  bool init(OSDictionary *dictionary = 0) override;
  void free() override;
  bool start(IOService *provider) override;
  void stop(IOService *provider) override;

  IOReturn newUserClient(task_t owningTask, void *securityID, UInt32 type,
                         OSDictionary *properties,
                         IOUserClient **handler) override;
  IOReturn newUserClient(task_t owningTask, void *securityID, UInt32 type,
                         IOUserClient **handler) override;

  /* Bind a side-effect-free read32 callback (must be null or have read32 != null).
   * Safe before start() or while running (serialized by _lock). */
  IOReturn setRead32Ops(const qcom_gpu_a306_driver::Read32Ops *ops);

  /* Configure shadow ring geometry before start(). Returns BadArgument if started. */
  IOReturn setShadowRingConfig(const qcom_gpu_a306_driver::ShadowRingConfig *cfg);

  /* Read-only memory router (clientMemoryForType). Only type 0 is supported,
   * exposing the 128-byte serialized StatusSnapshot with kIOMapReadOnly. */
  IOReturn mapClientMemory(UInt32 type, IOOptionBits *options,
                           IOMemoryDescriptor **memory);

  /* Lock helpers and accessors used by QcomGpuA306UserClient. */
  void lockState();
  void unlockState();
  bool startedLocked() const;

  void runRoProbeLocked();
  void encodeStatusSnapshotLocked(uint8_t out[qcom_gpu_a306_driver::kStatusSnapshotBytes]) const;
  void encodeRingSnapshotLocked(uint8_t out[qcom_gpu_a306_driver::kRingSnapshotBytes]) const;
  void refreshStatusPageLocked();
  size_t formatProbeLineLocked(char out[Y35A_A306_GPU_RO_LINE_CAP]) const;

  y35a_a306_rf_ring *shadowRingLocked() { return &_ring; }
  qcom_gpu_a306_driver::ShadowFenceSlot *shadowFenceSlotLocked() { return &_shadowFence; }
  const y35a_a306_gpu_ro_result *roResultLocked() const { return &_roResult; }
  bool roCallbackBoundLocked() const { return _roBound; }
  const a306_s2_context *stage2ResultLocked() const { return &_stage2Result; }

  /* v140 UserClient contract state (RAM-only, no MMIO). The state owns its
   * own ring copy and fence word; it never shares the RO shell's shadow ring.
   * It is initialised only when start() saw y35a_gpu_a306_uc_dryrun=1; in the
   * default-off configuration it stays zeroed (every gate closed), so a call
   * routed to the core fails closed with NOT_READY. */
  y35a_a306_uc_state_t *ucStateLocked() { return &_ucState; }
  const y35a_a306_uc_state_t *ucStateLocked() const { return &_ucState; }
  uint32_t ucDryRunOpen() const { return _ucDryRunOpen; }
  void refreshUcGatesLocked();

  /* Re-publishes the controlled read-only IORegistry property dictionary. */
  bool publishProperties();

  void noteClientOpen();
  void noteClientClosed();
  uint32_t clients() const { return _clients; }

 private:
  bool failStart(IOService *provider);
  bool clientAllowed();
  void releaseResources();
  bool publishStaticPropertiesLocked();
  bool publishRoSnapshotPropertiesLocked();
  bool publishRingPropertiesLocked();

  IOLock *_lock;
  qcom_gpu_a306_driver::Read32Ops _readOps;
  bool _roBound;
  bool _roProbeAttempted;
  y35a_a306_gpu_ro_result _roResult;
  a306_s2_context _stage2Result;
  char _roLine[Y35A_A306_GPU_RO_LINE_CAP];
  size_t _roLineLen;

  qcom_gpu_a306_driver::ShadowRingConfig _ringCfg;
  IOBufferMemoryDescriptor *_ringMem;
  uint32_t *_ringWords;
  y35a_a306_rf_ring _ring;
  qcom_gpu_a306_driver::ShadowFenceSlot _shadowFence;

  IOBufferMemoryDescriptor *_statusMem;
  uint8_t *_statusBytes;

  y35a_a306_uc_state_t _ucState;
  IOBufferMemoryDescriptor *_ucRingMem;
  uint32_t *_ucRingWords;
  bool _ucStatePresent;
  uint32_t _ucDryRunOpen;

  bool _started;
  uint32_t _clients;
};

class QcomGpuA306UserClient : public IOUserClient {
  OSDeclareDefaultStructors(QcomGpuA306UserClient)

 public:
  bool initWithTask(task_t owningTask, void *securityID, UInt32 type) override;
  bool start(IOService *provider) override;
  void stop(IOService *provider) override;
  void free() override;
  IOReturn clientClose() override;

  IOReturn registerNotificationPort(mach_port_t port, UInt32 type,
                                    io_user_reference_t refCon) override;
#if __LP64__
  IOReturn registerNotificationPort(mach_port_t port, UInt32 type,
                                    UInt32 refCon) override;
#endif
  IOReturn clientMemoryForType(UInt32 type, IOOptionBits *options,
                               IOMemoryDescriptor **memory) override;
  IOReturn externalMethod(uint32_t selector, IOExternalMethodArguments *args,
                          IOExternalMethodDispatch *dispatch, OSObject *target,
                          void *reference) override;

 private:
  void releaseOwner();

  QcomGpuA306Device *_owner;
  bool _closed;
};

extern "C" {
extern qcom_gpu_a306_driver::DriverStats native_qcom_gpu_a306_stats;
}

#endif  // QCOM_GPU_A306_DRIVER_H
